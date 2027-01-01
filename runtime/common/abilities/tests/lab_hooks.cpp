/* lab_hooks.cpp -- scripted play for the ability tests. Not part of any build
 * unless CMake runs with -DSONIC4_ABILITIES_LAB=ON.
 *
 *   SONIC4_LAB_SCRIPT=<file>   "<step> <command> [arguments]", one per line, in
 *                              order; steps count from the start of the act
 *   SONIC4_LAB_SCRIPT_AGAIN=<file>   another one for when he comes back after dying
 *   SONIC4_LAB_TRACE=<file>    one CSV line per simulation step
 *   SONIC4_LAB_PLAY=1          in the act the keyboard and the pads work as always
 *   SONIC4_LAB_STAGE=<number>  act to enter from the menus
 *   SONIC4_LAB_STAY=1          the bot leaves him at the goal instead of ending the game
 *
 * Commands: hold <mask> <steps>, pos <x> <y>, speed <px/step>, fall <px/step>,
 * rings <n>, hurt, face <l|r>, objects <radius>, emeralds (all seven), on, off (both abilities, as
 * the settings menu does it), arms <0|1|2> (original, at top speed, always), checkpoint [n] (as if he passed that one; without a number, prints the last one), bot <seed> (plays on its own until the goal), shoes <steps>, physics <0 the game's, 1 Mania, 2 adapted>, tilted <px/step> <degrees> (his speed, once, when the ground is next that steep), motion <0|1> (the game's own option for the special stages), lean <n> (the pad's tilt to the sides, 113 for 1 g; 0 is flat), quit.
 * In the menus the input goes in where a pad's would. In the act it goes in where
 * the player reads it, step by step, so that two runs of a script are the same
 * however busy the computer is; everything else the game does by itself.
 */
#include "ppu_recomp.h"
#include "guest_run.h"
#include "abilities.h"
#include "classic_physics.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#ifdef _WIN32
#include <process.h>
static void setenv(const char* name, const char* value, int) { _putenv_s(name, value); }
static void unsetenv(const char* name) { _putenv_s(name, ""); }
#else
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/prctl.h>
#endif

extern "C" uint32_t cellGcm_flip_request_count(void);
extern "C" void sonic4_lab_state(int* drop, int* peel);
extern "C" void sonic4_lab_arms(float* weight, float reach[2]);

namespace {
struct command { int step; char name[16]; double a, b; };
std::vector<command> g_script;
size_t g_next;
int g_step = -1;                    /* -1: still in the menus */
struct hold { unsigned mask; int until; };
std::vector<hold> g_holds;
FILE* g_trace;
int g_lean;                         /* added to the tilt the game reads */

void read_script(const char* p)
{
    g_script.clear();
    FILE* f = p ? fopen(p, "r") : nullptr;
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        command c{};
        char a[32] = "0", b[32] = "0";
        if (sscanf(line, "%d %15s %31s %31s", &c.step, c.name, a, b) < 2) continue;
        c.a = (a[0] == 'l') ? 1 : strtod(a, nullptr);
        if (!strncmp(a, "0x", 2)) c.a = (double)strtoul(a, nullptr, 16);
        c.b = strtod(b, nullptr);
        g_script.push_back(c);
    }
    fclose(f);
}

void load()
{
    static bool done;
    if (done) return;
    done = true;
#ifdef __linux__
    prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);     /* a debugger may attach */
#endif
    if (const char* p = getenv("SONIC4_LAB_TRACE")) g_trace = fopen(p, "w");
    if (g_trace) setvbuf(g_trace, nullptr, _IOLBF, 1024);
    if (g_trace) fprintf(g_trace, "step,seq,act,frame,x,y,ground,vx,vy,angle,move,disp,flags,hit,rings,blink,invincible,"
                                  "lock,music,bgm,drop,peel,held,used,hash,arms,left,right,cam_x,cam_y,flip\n");
    read_script(getenv("SONIC4_LAB_SCRIPT"));
}

float camera(uint32_t at);
double g_tilted = -1, g_tilt;
struct { unsigned seed, mask, way; int until, seen, lap, turn; double far; } g_bot;
float f32(uint32_t a) { uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }

float camera(uint32_t at)               /* where the picture looks */
{
    const uint32_t all = vm_read32(0x003C49FC), one = all ? vm_read32(all) : 0;
    return one ? f32(one + at) : 0.0f;
}
void objects(ppu_context* ctx, uint32_t p, double radius)
{
    const uint64_t sp = ctx->gpr[1], lr = ctx->lr;
    ctx->gpr[1] = sp - 0x100;
    uint32_t o = 0;
    do {
        ctx->gpr[3] = o; ctx->gpr[4] = 0xFFFF;
        finish(func_000DAC2C, ctx);
        o = (uint32_t)ctx->gpr[3];
        if (!o) break;
        const int x = (int32_t)vm_read32(o + 0x68) >> 12, y = (int32_t)vm_read32(o + 0x6C) >> 12;
        const int dx = x - ((int32_t)vm_read32(p + 0x68) >> 12);
        const int kind = (int16_t)vm_read16(o + 0x18);
        if ((kind == 2 || kind == 3) && dx < radius && dx > -radius)
            fprintf(stderr, "[lab] object kind=%d id=%d x=%d y=%d\n", kind,
                    vm_read32(o + 0x2BC) ? vm_read16(vm_read32(o + 0x2BC) + 2) : -1, x, y);
    } while (o);
    ctx->gpr[1] = sp; ctx->lr = lr; ctx->gpr[3] = p;
}

/* What the game calls when something touches Sonic: two contact boxes, each
 * naming its owner at +0x1C. The other one is an enemy (kind 2) of our own. */
void hurt(ppu_context* ctx, uint32_t p)
{
    const uint64_t sp = ctx->gpr[1], lr = ctx->lr;
    const uint32_t at = (uint32_t)sp - 0x200, enemy = at + 0x80;
    for (uint32_t i = 0; i < 0x100; i += 4) vm_write32(at + i, 0);
    vm_write32(at + 0x1C, p);
    vm_write32(at + 0x40 + 0x1C, enemy);
    vm_write16(enemy + 0x18, 2);
    ctx->gpr[1] = sp - 0x300;
    ctx->gpr[3] = at; ctx->gpr[4] = at + 0x40;
    finish(func_0008ED44, ctx);
    ctx->gpr[1] = sp; ctx->lr = lr; ctx->gpr[3] = p;
}

void run(ppu_context* ctx, uint32_t p, const command& c)
{
    const uint64_t sp = ctx->gpr[1], lr = ctx->lr;
    const auto is = [&](const char* n) { return !strcmp(c.name, n); };
    if (is("hold")) g_holds.push_back({ (unsigned)c.a, g_step + 1 + (int)c.b });
    else if (is("pos")) { vm_write32(p + 0x68, (uint32_t)(int32_t)(c.a * 4096)); vm_write32(p + 0x6C, (uint32_t)(int32_t)(c.b * 4096)); }
    else if (is("speed")) vm_write32(p + (vm_read32(p + 0x38) & 1 ? 0xE0 : 0xB0), (uint32_t)(int32_t)(c.a * 4096));
    else if (is("fall")) vm_write32(p + 0xB4, (uint32_t)(int32_t)(c.a * 4096));
    else if (is("emeralds")) vm_write32(0x003C5688, (vm_read32(0x003C5688) & ~0x80u) | 0x20u);
    else if (is("motion")) vm_write32(0x003C5688, (vm_read32(0x003C5688) & ~0x200u) | (c.a ? 0x200u : 0u));
    else if (is("lean")) g_lean = (int)c.a;
    else if (is("rings")) vm_write16(p + 0x176A, (uint16_t)c.a);
    else if (is("face")) vm_write32(p + 0x3C, (vm_read32(p + 0x3C) & ~1u) | (c.a ? 1u : 0u));
    else if (is("objects")) objects(ctx, p, c.a);
    else if (is("hurt")) hurt(ctx, p);
    else if (is("on")) { setenv("SONIC4_DROP_DASH", "square", 1); setenv("SONIC4_PEEL_OUT", "1", 1); sonic4_abilities_reload(); }
    else if (is("off")) { unsetenv("SONIC4_DROP_DASH"); unsetenv("SONIC4_PEEL_OUT"); sonic4_abilities_reload(); }
    else if (is("arms")) {
        if (c.a) setenv("SONIC4_RUN_STYLE", c.a == 1 ? "top" : "always", 1); else unsetenv("SONIC4_RUN_STYLE");
        sonic4_abilities_reload();
    }
    else if (is("tilted")) { g_tilted = c.a; g_tilt = c.b; }
    else if (is("checkpoint") && c.a) {             /* what passing one leaves; the next life goes on from there */
        vm_write32(0x003C3E74, (uint32_t)c.a);
        vm_write32(0x003C3E78, vm_read32(0x003C3E68));
    }
    else if (is("checkpoint")) fprintf(stderr, "[lab] checkpoint %u, clock %u, kept clock %u\n", vm_read32(0x003C3E74), vm_read32(0x003C3E68), vm_read32(0x003C3E78));
    else if (is("bot")) g_bot.seed = (unsigned)c.a;
    else if (is("shoes")) vm_write32(p + 0x1790, (uint32_t)(int32_t)(c.a * 4096));
    else if (is("physics")) {
        setenv("SONIC4_PHYSICS", c.a == 2 ? "adapted" : c.a ? "mania" : "original", 1);
        sonic4_classic_physics_reload();
    }
    else if (is("quit")) { if (g_trace) fclose(g_trace); fflush(stderr); _exit(0); }
    ctx->gpr[1] = sp; ctx->lr = lr; ctx->gpr[3] = p;
}

uint32_t player_hash(uint32_t p)
{
    uint32_t h = 2166136261u;               /* the part of the player that is simulation */
    for (uint32_t a = 0x34; a < 0x15C; a += 4) h = (h ^ vm_read32(p + a)) * 16777619u;
    for (uint32_t a = 0x166C; a < 0x1690; a += 4) h = (h ^ vm_read32(p + a)) * 16777619u;
    for (uint32_t a = 0x16E4; a < 0x17C0; a += 4) h = (h ^ vm_read32(p + a)) * 16777619u;
    return h;
}

const bool g_play = getenv("SONIC4_LAB_PLAY") != nullptr;

unsigned scripted()
{
    unsigned mask = g_bot.mask;
    for (const hold& h : g_holds) if (g_step < h.until) mask |= h.mask;
    return mask;
}
/* Runs to the right, jumps when that does not take him further, and now and then
 * goes back for a run-up or a spin dash. Rings keep enemies from ending the try. */
void bot(uint32_t p)
{
    constexpr unsigned LEFT = 0x80, DOWN = 0x40, RIGHT = 0x20, JUMP = 0x4000;
    if (!g_bot.seed) return;
    const auto random = [](unsigned n) { g_bot.seed = g_bot.seed * 1103515245u + 12345u; return (g_bot.seed >> 16) % n; };
    if (vm_read32(p + 0x1678) & 0x00500000) {       /* past the goal */
        fprintf(stderr, "[lab] goal at step %d, x=%d\n", g_step, (int32_t)vm_read32(p + 0x68) >> 12);
        if (getenv("SONIC4_LAB_STAY")) { g_bot = {}; fflush(stderr); return; }
        if (g_trace) fclose(g_trace);
        fflush(stderr); _exit(0);
    }
    vm_write16(p + 0x176A, 50);
    const double x = (int32_t)vm_read32(p + 0x68) / 4096.0;
    if (g_step == 0 || x > g_bot.far + 8 || g_step < g_bot.seen) { g_bot.far = x; g_bot.seen = g_step; g_bot.lap = 0; }
    if (g_step < g_bot.until && g_step) return;
    const int stuck = g_step - g_bot.seen;
    const auto next = [](unsigned mask, int steps) { g_bot.mask = mask; g_bot.until = g_step + steps; };
    if (g_bot.lap > 0) {                            /* in the middle of a spin dash or a run-up */
        const int n = g_bot.lap--;
        if (n > 12) next(LEFT, 20 + (int)random(60));
        else if (n > 1) next(n & 1 ? DOWN | JUMP : DOWN, n == 12 ? 30 : 4);
        else next(RIGHT, 60 + (int)random(180));
    } else if (stuck > 300) {                       /* the way on may be back and up: looks for it */
        if (g_step >= g_bot.turn) { g_bot.way = random(5) < 3 ? RIGHT : LEFT; g_bot.turn = g_step + 40 + (int)random(200); }
        if (g_bot.mask & JUMP) next(g_bot.way, 3 + (int)random(12));
        else next(g_bot.way | (random(4) ? JUMP : 0), 8 + (int)random(24));
    } else if (stuck > 120 && random(3) == 0) { g_bot.lap = 13; next(0, 5); }
    else if (stuck > 30 ? random(3) : random(30) == 0) {
        if (g_bot.mask & JUMP) next(RIGHT, 4 + (int)random(30));
        else next(RIGHT | JUMP, 6 + (int)random(24));
    } else next(RIGHT, 15);
}
} // namespace

extern "C" void sonic4_lab_created(void) 
{
    load();
    fprintf(stderr, "[lab] player created\n");
    static bool again;
    if (const char* p = again ? getenv("SONIC4_LAB_SCRIPT_AGAIN") : nullptr) read_script(p);
    again = true;
    g_step = 0; g_next = 0; g_holds.clear();
}

extern "C" void sonic4_lab_step(ppu_context* ctx, uint32_t p)
{
    load();
    while (g_next < g_script.size() && g_script[g_next].step <= g_step) run(ctx, p, g_script[g_next++]);
    bot(p);
    if (g_tilted >= 0 && (vm_read32(p + 0x38) & 1) && abs((int16_t)vm_read16(p + 0x58)) * 360.0 / 65536 >= g_tilt) {
        const int32_t v = (int32_t)(g_tilted * 4096);
        vm_write32(p + 0xE0, (uint32_t)((int32_t)vm_read32(p + 0xE0) < 0 ? -v : v));
        g_tilted = -1;
    }
    if (g_trace) {
        int drop, peel;
        sonic4_lab_state(&drop, &peel);
        float arms, reach[2];
        sonic4_lab_arms(&arms, reach);
        const auto fx = [&](uint32_t o) { return (int32_t)vm_read32(p + o) / 4096.0; };
        const uint32_t bgm = vm_read32(0x003C49A4 + 0xC);
        fprintf(g_trace, "%d,%u,%u,%.1f,%.2f,%.2f,%.3f,%.3f,%.3f,%d,%X,%X,%X,%X,%d,%d,%d,%d,%X,%X,%d,%d,%u,%u,%08X,%.3f,%.3f,%.3f,%.2f,%.2f,%u\n",
                g_step, vm_read32(p + 0x166C), vm_read32(p + 0x1664), f32(vm_read32(p + 0x164) + 0x70),
                fx(0x68), fx(0x6C), fx(0xE0), fx(0xB0), fx(0xB4), (int16_t)vm_read16(p + 0x58),
                vm_read32(p + 0x38), vm_read32(p + 0x3C), vm_read32(p + 0x1678), vm_read32(p + 0x15F8),
                (int16_t)vm_read16(p + 0x176A), (int)vm_read32(p + 0x1774) >> 12, (int)vm_read32(p + 0x1778) >> 12,
                (int)vm_read32(p + 0x1788) >> 12, vm_read32(0x003C49A4 + 0x10), bgm ? vm_read32(bgm) : 0,
                drop, peel, vm_read16(p + 0x18AE), sonic4_abilities_used(), player_hash(p), arms, reach[0], reach[1], camera(4), camera(8), cellGcm_flip_request_count());
    }
    g_step++;
}

/* The two readings of the pad that the player takes on each step: directions, buttons. */
SONIC4_UW_HOOK(001F4FB8) { finish(original, ctx); if (g_step >= 0 && !g_play) ctx->gpr[3] = scripted() & 0xF0; }
SONIC4_UW_HOOK(001F50FC) { finish(original, ctx); if (g_step >= 0 && !g_play) ctx->gpr[3] = scripted() & 0xF0F0; }

SONIC4_UW_HOOK(001F4A50) { finish(original, ctx); if (g_step >= 0 && g_lean) ctx->gpr[3] = (uint64_t)(512 + g_lean); }

/* Port 0, before the game and the abilities read it. */
extern "C" void sonic4_lab_pad(uint16_t* buttons)
{
    load();
    if (g_step < 0) {                       /* menus: confirm, now and then Start */
        const uint32_t flip = cellGcm_flip_request_count(), turn = flip / 24;
        *buttons = flip % 24 < 5 && flip > 300 ? (turn % 6 == 5 ? 0x0008 : 0x4000) : 0;
        return;
    }
    if (g_play) return;
    *buttons = (uint16_t)scripted();
    static int step; static uint32_t since;  /* the act waits for an answer, as the special stages do before they begin */
    const uint32_t flip = cellGcm_flip_request_count();
    if (step != g_step) { step = g_step; since = flip; }
    else if (flip - since > 120 && flip % 24 < 5) *buttons |= 0x4000;
}

/* The act about to be loaded. */
SONIC4_UW_HOOK(000B0038)
{
    static const char* wanted = getenv("SONIC4_LAB_STAGE");
    const uint32_t stage = 0x003C5684 + 0x18;
    fprintf(stderr, "[lab] loading stage %u\n", vm_read16(stage));
    if (wanted && vm_read16(stage) != 0x1C) vm_write16(stage, (uint16_t)strtoul(wanted, nullptr, 0));
    original(ctx);
}
