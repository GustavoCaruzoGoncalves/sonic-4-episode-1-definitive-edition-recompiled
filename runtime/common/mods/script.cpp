/* script.cpp -- the scripts of mods: Lua, on every platform the same. docs/MOD_SDK.md
 *
 * SONIC4_MODS_RUN names a file that the launcher's preparation writes (l10n/src/sdk.rs): a
 * Lua table with the scripts and patches of the mods that are on. Without it nothing here
 * runs, and each function of functions.txt costs one load and one branch.
 *
 * Two ways to hook a function of the game:
 *   - those of functions.txt have a test in front (ultrawide/apply_guest_hooks.py);
 *   - any other that the game reaches through a pointer has its entry in the runtime's table
 *     of functions replaced.
 *
 * Scripts run in the thread of the main loop only. What the game does in others passes by.
 * prelude.inc is the half that is written in Lua: the interface that a script sees.
 */
#include "ppu_recomp.h"
#include "../abilities/guest_run.h"
#include "ps3emu/../../runtime/memory/vm.h"     /* vm_commit */

extern "C" {
#include "lua/lua.h"
#include "lua/lauxlib.h"
#include "lua/lualib.h"
void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
}

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__SWITCH__)
/* Both have types of 128 bits with these names. */
#define u128 nx_u128
#define s128 nx_s128
#include <switch.h>
#undef u128
#undef s128
#else
#include <fcntl.h>
#include <unistd.h>
#endif

struct script_function { uint32_t address; const char* name; };
extern "C" const script_function sonic4_script_functions[];    /* functions.txt, by the tool; ends with 0 */
extern "C" { unsigned char sonic4_script_on[256]; }

namespace {

/* Guest memory of ours: descriptors of callbacks, then what scripts ask for. */
constexpr uint32_t GUEST_BASE = 0x5B000000, GUEST_MOST = 0x01000000, CODE_BASE = 0x5F000000;
constexpr uint32_t DESCRIPTORS = 0x2000;
constexpr int      POINTERS = 768;                      /* hooks through pointers, and callbacks */
constexpr size_t   MOST_MEMORY = 192u << 20;
constexpr int64_t  PATIENCE_NS = 2000000000;            /* a script that takes longer is stopped */

lua_State* L;
int        g_dispatch;                                  /* the prelude's function that runs the hooks */
uint64_t   g_thread = ~0ull;
int64_t    g_deadline;
size_t     g_memory;
uint32_t   g_guest_used, g_guest_ready;
FILE*      g_log;

struct frame { ppu_context* ctx; guest_fn original; frame* below; };
frame* g_top;
int    g_level;

std::unordered_map<uint32_t, guest_fn> g_functions;     /* those of the game, by address */
struct pointer { uint32_t address; guest_fn original; } g_pointers[POINTERS];
int g_pointer_count;

std::atomic<uint32_t> g_pad_seen, g_pad_press, g_pad_block;

int64_t now_ns()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

void say(const char* who, const char* text)
{
    fprintf(stderr, "[mod] %s: %s\n", who, text);
    if (g_log) { fprintf(g_log, "%s\t", who); for (; *text; text++) fputc(*text == '\n' ? ' ' : *text, g_log); fputc('\n', g_log); fflush(g_log); }
}

/* ---- files --------------------------------------------------------------- */

FILE* open_utf8(const char* path, const char* mode)
{
#if defined(_WIN32)
    wchar_t p[2048], m[8];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, p, 2048)) return nullptr;
    MultiByteToWideChar(CP_UTF8, 0, mode, -1, m, 8);
    return _wfopen(p, m);
#else
    return fopen(path, mode);
#endif
}

std::string run_file()
{
#if defined(_WIN32)
    const wchar_t* w = _wgetenv(L"SONIC4_MODS_RUN");
    char out[4096];
    return w && WideCharToMultiByte(CP_UTF8, 0, w, -1, out, sizeof out, nullptr, nullptr) ? out : "";
#else
    const char* p = getenv("SONIC4_MODS_RUN");
    return p ? p : "";
#endif
}

bool read_file(const char* path, std::string& out)
{
    FILE* f = open_utf8(path, "rb");
    if (!f) return false;
    char b[16384];
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0 && out.size() < (64u << 20); ) out.append(b, n);
    fclose(f);
    return true;
}

/* ---- memory of the game -------------------------------------------------- */

/* Whether the game itself could touch the address. Asked once per 64 KB: what is there stays. */
bool reachable(uint32_t at)
{
    static uint32_t known[65536 / 32];
    const uint32_t page = at >> 16;
    if (known[page / 32] >> (page % 32) & 1) return true;
    if (!page) return false;
    uint8_t* const host = vm_base + (page << 16);
    bool ok = false;
#if defined(_WIN32)
    MEMORY_BASIC_INFORMATION m;
    ok = VirtualQuery(host, &m, sizeof m) && m.State == MEM_COMMIT && (m.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE))
        && !(m.Protect & PAGE_GUARD);
#elif defined(__SWITCH__)
    MemoryInfo m; u32 unused;
    ok = R_SUCCEEDED(svcQueryMemory(&m, &unused, (u64)host)) && (m.perm & Perm_Rw) == Perm_Rw;
#else
    /* The system reads the byte for us and says so when it cannot. */
    static int pipes[2] = { -1, -1 };
    if (pipes[0] < 0 && pipe(pipes) != 0) return false;
    char b;
    ok = write(pipes[1], host, 1) == 1 && read(pipes[0], &b, 1) == 1;
#endif
    if (ok) known[page / 32] |= 1u << (page % 32);
    return ok;
}

uint32_t address(lua_State* s, int i, uint32_t size)
{
    const lua_Integer a = luaL_checkinteger(s, i);
    if (a < 0x10000 || a > 0xFFFFFFFFll - size || !reachable((uint32_t)a) || !reachable((uint32_t)a + size - 1)) {
        char text[24];
        snprintf(text, sizeof text, "%llX", (unsigned long long)a);
        luaL_error(s, "there is no memory of the game at 0x%s", text);
    }
    return (uint32_t)a;
}

template <int N> int load(lua_State* s)
{
    const uint32_t a = address(s, 1, N < 0 ? -N : N);
    lua_Integer v = 0;
    switch (N) {
    case 1:  v = vm_read8(a); break;
    case -1: v = (int8_t)vm_read8(a); break;
    case 2:  v = vm_read16(a); break;
    case -2: v = (int16_t)vm_read16(a); break;
    case 4:  v = vm_read32(a); break;
    case -4: v = (int32_t)vm_read32(a); break;
    case 8:  v = (lua_Integer)vm_read64(a); break;
    }
    lua_pushinteger(s, v);
    return 1;
}

lua_Integer whole(lua_State* s, int i)
{
    int is;
    const lua_Integer v = lua_tointegerx(s, i, &is);
    return is ? v : (lua_Integer)luaL_checknumber(s, i);         /* 1.5 where a whole number goes: 1 */
}

template <int N> int store(lua_State* s)
{
    const uint32_t a = address(s, 1, N);
    const lua_Integer v = whole(s, 2);
    switch (N) {
    case 1: vm_write8(a, (uint8_t)v); break;
    case 2: vm_write16(a, (uint16_t)v); break;
    case 4: vm_write32(a, (uint32_t)v); break;
    case 8: vm_write64(a, (uint64_t)v); break;
    }
    return 0;
}

int load_float(lua_State* s)
{
    const uint32_t v = vm_read32(address(s, 1, 4));
    float f;
    memcpy(&f, &v, 4);
    lua_pushnumber(s, f);
    return 1;
}
int store_float(lua_State* s) { write_float(address(s, 1, 4), (float)luaL_checknumber(s, 2)); return 0; }

int load_bytes(lua_State* s)
{
    const lua_Integer n = luaL_checkinteger(s, 2);
    luaL_argcheck(s, n >= 0 && n <= (16 << 20), 2, "too many bytes");
    luaL_Buffer b;
    luaL_buffinit(s, &b);
    for (lua_Integer i = 0; i < n; i++) {
        const uint32_t a = (uint32_t)luaL_checkinteger(s, 1) + (uint32_t)i;
        if ((i == 0 || !(a & 0xFFFF)) && !reachable(a)) return luaL_error(s, "there is no memory of the game there");
        luaL_addchar(&b, (char)vm_read8(a));
    }
    luaL_pushresult(&b);
    return 1;
}
int store_bytes(lua_State* s)
{
    size_t n;
    const char* p = luaL_checklstring(s, 2, &n);
    const uint32_t at = (uint32_t)luaL_checkinteger(s, 1);
    for (size_t i = 0; i < n; i += 0x1000) if (!reachable(at + (uint32_t)i)) return luaL_error(s, "there is no memory of the game there");
    if (n && !reachable(at + (uint32_t)n - 1)) return luaL_error(s, "there is no memory of the game there");
    for (size_t i = 0; i < n; i++) vm_write8(at + (uint32_t)i, (uint8_t)p[i]);
    return 0;
}

uint32_t guest_room(uint32_t size)
{
    size = (size + 15) & ~15u;
    if (size > GUEST_MOST - DESCRIPTORS || g_guest_used + size > GUEST_MOST) return 0;
    while (g_guest_used + size > g_guest_ready) {
        if (vm_commit(GUEST_BASE + g_guest_ready, 0x100000) != 0) return 0;
        g_guest_ready += 0x100000;
    }
    const uint32_t at = GUEST_BASE + g_guest_used;
    g_guest_used += size;
    return at;
}
int reserve(lua_State* s)
{
    const lua_Integer n = luaL_checkinteger(s, 1);
    const uint32_t at = n > 0 && n <= GUEST_MOST ? guest_room((uint32_t)n) : 0;
    if (!at) return luaL_error(s, "no room for %I bytes (16 MB for all mods)", n);
    lua_pushinteger(s, at);
    return 1;
}

/* ---- registers ----------------------------------------------------------- */

frame* current(lua_State* s)
{
    if (!g_top) luaL_error(s, "only while a function of the game runs");
    return g_top;
}
int reg(lua_State* s)
{
    ppu_context* c = current(s)->ctx;
    const lua_Integer i = luaL_checkinteger(s, 1);
    luaL_argcheck(s, i >= 0 && i < 32, 1, "no such register");
    if (lua_gettop(s) < 2) { lua_pushinteger(s, (uint32_t)c->gpr[i]); return 1; }
    luaL_argcheck(s, i >= 3 && i <= 10, 1, "only 3 to 10 can be changed");
    c->gpr[i] = (uint64_t)whole(s, 2);
    return 0;
}
int freg(lua_State* s)
{
    ppu_context* c = current(s)->ctx;
    const lua_Integer i = luaL_checkinteger(s, 1);
    luaL_argcheck(s, i >= 0 && i < 14, 1, "no such register");
    if (lua_gettop(s) < 2) { lua_pushnumber(s, c->fpr[i]); return 1; }
    c->fpr[i] = luaL_checknumber(s, 2);
    return 0;
}

/* The time that the game takes is not the script's. */
void run_guest(guest_fn fn, ppu_context* ctx)
{
    const int64_t before = now_ns();
    finish(fn, ctx);
    g_deadline += now_ns() - before;
}

int original(lua_State* s)
{
    frame* f = current(s);
    if (!f->original) return luaL_error(s, "there is no original here");
    run_guest(f->original, f->ctx);
    lua_pushinteger(s, (uint32_t)f->ctx->gpr[3]);
    return 1;
}

extern const guest_fn* const g_entries;

/* As the game would reach it: with its hooks. */
guest_fn function_at(uint32_t a)
{
    for (int i = 0; i < g_pointer_count; i++) if (g_pointers[i].address == a) return g_entries[i];
    const auto f = g_functions.find(a);
    return f == g_functions.end() ? nullptr : f->second;
}

/* call(address, ...): whole numbers go to r3..., others to f1..., as the console's compiler
 * passes them. The address is that of the code or of a descriptor. Gives r3 and f1. */
int call(lua_State* s)
{
    ppu_context* c = current(s)->ctx;
    const uint32_t at = address(s, 1, 4);
    guest_fn fn = function_at(at);
    uint64_t toc = 0x0032D5B0;
    if (!fn && (fn = function_at(vm_read32(at)))) toc = vm_read32(at + 4);
    if (!fn) return luaL_error(s, "no function of the game there");
    if (g_level > 40) return luaL_error(s, "calls too deep");
    const int n = lua_gettop(s) - 1;
    luaL_argcheck(s, n <= 8, 9, "too many arguments");
    const ppu_context saved = *c;
    c->gpr[1] = saved.gpr[1] - 0x200;
    c->gpr[2] = toc;
    vm_write64((uint32_t)c->gpr[1], saved.gpr[1]);
    for (int i = 0, f = 1; i < n; i++) {
        switch (lua_type(s, i + 2)) {
        case LUA_TBOOLEAN: c->gpr[3 + i] = (uint64_t)lua_toboolean(s, i + 2); break;
        case LUA_TNIL: c->gpr[3 + i] = 0; break;
        case LUA_TNUMBER:
            if (lua_isinteger(s, i + 2)) c->gpr[3 + i] = (uint64_t)lua_tointeger(s, i + 2);
            else c->fpr[f++] = lua_tonumber(s, i + 2);
            break;
        default: *c = saved; return luaL_argerror(s, i + 2, "a number is needed");
        }
    }
    run_guest(fn, c);
    const uint32_t r3 = (uint32_t)c->gpr[3];
    const double f1 = c->fpr[1];
    memcpy(c->gpr, saved.gpr, sizeof c->gpr);
    memcpy(c->fpr, saved.fpr, sizeof c->fpr);
    memcpy(c->vr, saved.vr, sizeof c->vr);
    c->cr = saved.cr; c->lr = saved.lr; c->ctr = saved.ctr; c->xer = saved.xer;
    lua_pushinteger(s, r3);
    lua_pushnumber(s, f1);
    return 2;
}

/* ---- running the hooks --------------------------------------------------- */

void run_hooks(uint32_t a, ppu_context* ctx, guest_fn fn)
{
    if (ctx->thread_id != g_thread || !L) return finish(fn, ctx);
    frame f = { ctx, fn, g_top };
    if (!g_top) g_deadline = now_ns() + PATIENCE_NS;
    g_top = &f; g_level++;
    const int base = lua_gettop(L);
    bool ran = false;
    if (lua_checkstack(L, 16)) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, g_dispatch);
        lua_pushinteger(L, a);
        lua_pushboolean(L, fn != nullptr);
        ran = lua_pcall(L, 2, 0, 0) == LUA_OK;
        if (!ran) say("*", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
    }
    lua_settop(L, base);
    g_level--; g_top = f.below;
    if (!ran && fn) finish(fn, ctx);
}

template <int I> void through_pointer(ppu_context* ctx) { run_hooks(g_pointers[I].address, ctx, g_pointers[I].original); }
template <size_t... I> constexpr const guest_fn* entries(std::index_sequence<I...>)
{
    static constexpr guest_fn all[] = { through_pointer<(int)I>... };
    return all;
}
const guest_fn* const g_entries = entries(std::make_index_sequence<POINTERS>{});

int hook(lua_State* s)
{
    uint32_t a = 0;
    if (lua_type(s, 1) == LUA_TSTRING && !lua_isinteger(s, 1)) {
        const char* name = lua_tostring(s, 1);
        for (int i = 0; sonic4_script_functions[i].address && i < 256; i++)
            if (!strcmp(sonic4_script_functions[i].name, name)) a = sonic4_script_functions[i].address;
        if (!a) return luaL_error(s, "no function with the name %s", name);
    } else a = (uint32_t)luaL_checkinteger(s, 1);
    lua_pushinteger(s, a);
    for (int i = 0; sonic4_script_functions[i].address && i < 256; i++)
        if (sonic4_script_functions[i].address == a) { sonic4_script_on[i] = 1; lua_pushboolean(s, 1); return 2; }
    lua_pushboolean(s, 0);
    for (int i = 0; i < g_pointer_count; i++) if (g_pointers[i].address == a) return 2;
    guest_fn fn = function_at(a);
    if (!fn && a % 4 == 0 && a >= 0x10000 && reachable(a)) {     /* a descriptor */
        a = vm_read32(a);
        lua_pushinteger(s, a);
        lua_replace(s, -3);
        fn = function_at(a);
    }
    if (!fn) return luaL_error(s, "no function of the game starts there");
    for (int i = 0; i < g_pointer_count; i++) if (g_pointers[i].address == a) return 2;
    if (g_pointer_count == POINTERS) return luaL_error(s, "too many hooks");
    g_pointers[g_pointer_count] = { a, fn };
    ppu_register_function(a, g_entries[g_pointer_count++]);
    return 2;
}

/* A function of the script that the game can call: the address of its descriptor, and the
 * one that its hooks go by. */
int callback(lua_State* s)
{
    if (g_pointer_count == POINTERS) return luaL_error(s, "too many hooks");
    static uint32_t made;
    if (8 * (made + 1) > DESCRIPTORS) return luaL_error(s, "too many callbacks");
    const uint32_t code = CODE_BASE + 8 * made, at = GUEST_BASE + 8 * made++;
    vm_write32(at, code);
    vm_write32(at + 4, 0x0032D5B0);
    g_pointers[g_pointer_count] = { code, nullptr };
    ppu_register_function(code, g_entries[g_pointer_count++]);
    lua_pushinteger(s, at);
    lua_pushinteger(s, code);
    return 2;
}

/* ---- the rest ------------------------------------------------------------ */

int log_line(lua_State* s) { say(luaL_checkstring(s, 1), luaL_checkstring(s, 2)); return 0; }
int file_load(lua_State* s)
{
    std::string out;
    if (!read_file(luaL_checkstring(s, 1), out)) return 0;
    lua_pushlstring(s, out.data(), out.size());
    return 1;
}
/* Complete or not at all. */
int file_save(lua_State* s)
{
    size_t n;
    const std::string to = luaL_checkstring(s, 1), tmp = to + ".tmp";
    const char* text = luaL_checklstring(s, 2, &n);
    luaL_argcheck(s, n <= (4u << 20), 2, "too large");
    FILE* f = open_utf8(tmp.c_str(), "wb");
    bool ok = f && fwrite(text, 1, n, f) == n;
    if (f) ok = fclose(f) == 0 && ok;
#if defined(_WIN32)
    wchar_t a[2048], b[2048];
    ok = ok && MultiByteToWideChar(CP_UTF8, 0, tmp.c_str(), -1, a, 2048) && MultiByteToWideChar(CP_UTF8, 0, to.c_str(), -1, b, 2048)
        && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
#else
#if defined(__SWITCH__)
    if (ok) remove(to.c_str());                         /* its file system does not replace */
#endif
    ok = ok && rename(tmp.c_str(), to.c_str()) == 0;
#endif
    lua_pushboolean(s, ok);
    return 1;
}
int pad(lua_State* s)
{
    if (lua_gettop(s) >= 2) {
        g_pad_press = (uint32_t)whole(s, 1);
        g_pad_block = (uint32_t)whole(s, 2);
    }
    lua_pushinteger(s, g_pad_seen);
    return 1;
}
#ifdef SONIC4_OTHER_REGION
/* Mods name the addresses of the European program (docs/REGIONS.md). Nothing when this one has no such place. */
int place(lua_State* s)
{
    static const struct { uint32_t start, end; int32_t move; } kMoves[] = {
#include "region_moves.inc"
    };
    const uint32_t at = (uint32_t)whole(s, 1);
    size_t low = 0, high = sizeof kMoves / sizeof *kMoves;
    while (low < high) {
        const size_t middle = (low + high) / 2;
        if (at >= kMoves[middle].end) low = middle + 1; else high = middle;
    }
    if (low == sizeof kMoves / sizeof *kMoves || at < kMoves[low].start) return 0;
    lua_pushinteger(s, (lua_Integer)at + kMoves[low].move);
    return 1;
}
#endif
int seconds(lua_State* s) { lua_pushnumber(s, (double)now_ns() / 1e9); return 1; }

void watch(lua_State* s, lua_Debug*)
{
    const int64_t now = now_ns();
    if (now < g_deadline) return;
    g_deadline = now + PATIENCE_NS / 4;                 /* for whoever comes after the error */
    luaL_error(s, "stopped: it took more than two seconds");
}

void* room(void*, void* p, size_t old, size_t size)
{
    if (!p) old = 0;
    if (!size) { free(p); g_memory -= old; return nullptr; }
    if (size > old && g_memory + (size - old) > MOST_MEMORY) return nullptr;
    void* n = realloc(p, size);
    if (n) g_memory += size - old;
    return n;
}

const char PRELUDE[] =
#include "prelude.inc"
;

void start(const std::string& path)
{
    std::string run;
    if (!read_file(path.c_str(), run)) return say("*", "the list of mods cannot be read");
    if (!(L = lua_newstate(room, nullptr))) return;
    for (uint64_t i = 0; i < function_table_count; i++) g_functions.emplace((uint32_t)function_table[i].addr, function_table[i].func);
    if (!guest_room(DESCRIPTORS)) { lua_close(L); L = nullptr; return say("*", "no memory of the game for scripts"); }
    const luaL_Reg libraries[] = { { LUA_GNAME, luaopen_base }, { LUA_COLIBNAME, luaopen_coroutine }, { LUA_TABLIBNAME, luaopen_table },
        { LUA_STRLIBNAME, luaopen_string }, { LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 } };
    for (const luaL_Reg& l : libraries) { luaL_requiref(L, l.name, l.func, 1); lua_pop(L, 1); }
    const luaL_Reg own[] = {
        { "r8", load<1> }, { "s8", load<-1> }, { "r16", load<2> }, { "s16", load<-2> }, { "r32", load<4> }, { "s32", load<-4> },
        { "r64", load<8> }, { "rf", load_float }, { "w8", store<1> }, { "w16", store<2> }, { "w32", store<4> }, { "w64", store<8> },
        { "wf", store_float }, { "bytes", load_bytes }, { "write", store_bytes }, { "alloc", reserve }, { "reg", reg }, { "freg", freg },
        { "original", original }, { "call", call }, { "hook", hook }, { "callback", callback }, { "log", log_line },
        { "file_load", file_load }, { "file_save", file_save }, { "pad", pad }, { "seconds", seconds }, { nullptr, nullptr } };
    const std::string log = path + ".log";
    g_log = open_utf8(log.c_str(), "wb");
    g_deadline = now_ns() + 5 * PATIENCE_NS;
    lua_sethook(L, watch, LUA_MASKCOUNT, 100000);
    const char* step = "prelude";
    int bad = luaL_loadbufferx(L, PRELUDE, sizeof PRELUDE - 1, "=sdk", "t");
    if (!bad) {
        luaL_newlib(L, own);
#ifdef SONIC4_OTHER_REGION
        lua_pushcfunction(L, place);
        lua_setfield(L, -2, "place");
#endif
        step = "list";
        bad = luaL_loadbufferx(L, run.data(), run.size(), "=mods", "t") || lua_pcall(L, 0, 1, 0);
        if (!bad) bad = lua_pcall(L, 2, 1, 0);
    }
    if (bad) {
        say("*", lua_tostring(L, -1) ? lua_tostring(L, -1) : step);
        memset(sonic4_script_on, 0, sizeof sonic4_script_on);
        lua_close(L);
        L = nullptr;
        return;
    }
    g_dispatch = luaL_ref(L, LUA_REGISTRYINDEX);
}

} // namespace

/* Once, from the main thread, when the game's image is in memory and nothing of it has run. */
extern "C" void sonic4_script_start(ppu_context* ctx)
{
    static bool done;
    if (done) return;
    done = true;
    const std::string path = run_file();
    if (path.empty()) return;
    g_thread = ctx->thread_id;
    frame f = { ctx, nullptr, nullptr };
    g_top = &f;
    start(path);
    g_top = nullptr;
}

/* From the test in front of function i of functions.txt. */
extern "C" void sonic4_script_run(int i, ppu_context* ctx, void (*inner)(ppu_context*))
{
    run_hooks(sonic4_script_functions[i].address, ctx, inner);
}

/* The buttons that the game is about to read: low byte the first word, high byte the second. */
extern "C" void sonic4_script_pad(uint16_t* buttons)
{
    g_pad_seen.store(*buttons, std::memory_order_relaxed);
    *buttons = (uint16_t)((*buttons & ~g_pad_block.load(std::memory_order_relaxed)) | g_pad_press.load(std::memory_order_relaxed));
}
