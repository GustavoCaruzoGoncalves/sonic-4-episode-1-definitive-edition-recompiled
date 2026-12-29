/* guest_hooks.cpp -- "Recomp Options", one more entry of the game's own "Help & Options"
 * screen (NPEB00153, EBOOT 01.00), which the main menu and the pause menu both open.
 *
 * Nothing is drawn over the game: the screen is made of the game's sprites. The background,
 * the title tab, the band with the help and the Back button are drawn by the game itself;
 * the buttons, the green window, the blue bar, the meter and the plus and minus signs are
 * the pieces of its Settings screen (D_OPTION.AMB), put in place by the numbers below and
 * drawn by its sprite functions. Only the letters are new: one texture, loaded by the
 * game's loader, which receives the pictures the launcher drew with the lettering of the
 * game's own textures. Sounds, the volume of the music and the buttons that confirm and
 * cancel are the game's too.
 *
 * What the options are, and what they change, is in menu_model.h.
 * ultrawide/apply_guest_hooks.py reads the SONIC4_UW_HOOK lines.
 */
#include "ppu_recomp.h"
#include "../abilities/guest_run.h"
#include "../ultrawide/ultrawide_state.h"
#include "ps3emu/../../runtime/memory/vm.h"     /* vm_commit */
#include "menu_model.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
using namespace recomp_menu;

/* ---- the option screen's object ------------------------------------------ */
enum : uint32_t {
    S_TEX_OPTION = 312,         /* D_OPTION.AMB */
    S_TEX_LANGUAGE = 344,       /* the same screen's texts in the player's language */
    S_ACTIONS = 408,
    S_INPUT = 696, S_STATE = 700, S_DECIDE_FRAME = 716, S_FLAGS = 748,
    S_INDEX = 792, S_FADE = 892, S_CUE_PLAYER = 920,
};
constexpr uint32_t FLAG_FLASH = 0x10;
enum : uint32_t { ACTION_TITLE = 572, ACTION_HELP_1 = 576, ACTION_HELP_2 = 580 };
constexpr uint32_t SCREEN        = 0x003C63CC;  /* +40: 0 when the pause menu opened it */
constexpr uint32_t STATE_LIST    = 0x00318D90;  /* the function that runs the four entries */
constexpr uint32_t LABEL_ACTIONS = 0x00256DA4 + 356;    /* which action is the text of each entry */
constexpr uint32_t PAD_CONFIRM = 0x00330A54, PAD_CANCEL = 0x00330A56, PAD_UP = 0x00330A58, PAD_DOWN = 0x00330A5A,
                   PAD_LEFT = 0x00330A5C, PAD_RIGHT = 0x00330A5E;
constexpr uint32_t CUE_CURSOR = 0x002970B0, CUE_OK = 0x002970A8, CUE_CANCEL = 0x002970A0;
constexpr uint32_t DRAW_STATE = 0x00462EF0;     /* +28: sprites registered, +24: room for them */
constexpr int GAME_ENTRIES = 4;

/* Textures of D_OPTION.AMB. */
enum { TEX_SIGNS = 0, TEX_METER = 1, TEX_WINDOW = 3, TEX_LINE = 5, TEX_BAR = 6, TEX_SCROLL = 8, TEX_BUTTON_ON = 10,
       TEX_BUTTON_OFF = 11, TEX_CHOICE = 13 };

/* Guest memory of ours: 5A000000 belongs to the abilities. */
constexpr uint32_t GUEST = 0x5B000000;
constexpr uint32_t G_LIST = GUEST, G_ENTRY = GUEST + 0x10, G_NAME_ROW = GUEST + 0x40, G_NAME = GUEST + 0x60,
                   G_RECORDS = GUEST + 0x100, G_DDS = GUEST + 0x10000;
constexpr uint32_t RECORD = 112, RECORDS = 400;
constexpr int ATLAS = 1024;
constexpr uint32_t DDS_SIZE = 128 + ATLAS * ATLAS * 4;

/* ---- calling the game ---------------------------------------------------- */
class guest_call {
public:
    explicit guest_call(ppu_context* c) : ctx(c), sp(c->gpr[1]), lr(c->lr), r3(c->gpr[3])
    {
        ctx->gpr[1] = sp - 0x100;
        vm_write64((uint32_t)ctx->gpr[1], sp);
    }
    ~guest_call() { ctx->gpr[1] = sp; ctx->lr = lr; ctx->gpr[3] = r3; }
    template <class... T> uint32_t operator()(guest_fn fn, T... args)
    {
        const uint64_t values[] = { (uint64_t)args..., 0 };
        for (unsigned i = 0; i < sizeof...(args); i++) ctx->gpr[3 + i] = values[i];
        finish(fn, ctx);
        return (uint32_t)ctx->gpr[3];
    }
    uint32_t with(guest_fn fn, uint32_t r3_value, double f1, double f2 = 0, double f3 = 0)
    {
        ctx->fpr[1] = f1; ctx->fpr[2] = f2; ctx->fpr[3] = f3;
        return (*this)(fn, r3_value);
    }
    ppu_context* const ctx;
private:
    const uint64_t sp, lr, r3;
};

void write_float(uint32_t at, float f)
{
    uint32_t bits;
    memcpy(&bits, &f, 4);
    vm_write32(at, bits);
}

void cue(guest_call& call, uint32_t s, uint32_t name)
{
    if (vm_read32(SCREEN + 40) == 0) call(func_00107F20, name);
    else call(func_000E7124, name, vm_read32(s + S_CUE_PLAYER), 0u);
}

/* Music and sound volume: the save file's, as in the game's Settings screen. */
class volumes : public game_values {
public:
    explicit volumes(guest_call& c) : call(c) {}
    int get(const std::string& key) override
    {
        const uint32_t word = vm_read32(call(func_000EA520));
        return key == "music" ? word >> 27 & 15 : word >> 23 & 15;
    }
    void set(const std::string& key, int v) override
    {
        v = v < 0 ? 0 : v > 10 ? 10 : v;
        const uint32_t save = call(func_000EA520);
        const bool music = key == "music";
        call(music ? func_000EA58C : func_000EA4A4, save, (uint32_t)v * 10);
        call.with(music ? func_00107CA8 : func_00108188, 0, v);
    }
private:
    guest_call& call;
};

/* ---- letters ------------------------------------------------------------- */
/* A texture with rows of 57 pixels. A picture is copied in when it is first shown and stays
 * until its row is needed; pictures longer than the texture lie in it in pieces. */
class letters {
public:
    void load(guest_call& call)
    {
        if (state != NONE) return;
        if (!committed && vm_commit(GUEST, 0x10000 + DDS_SIZE + 0x1000) != 0) {
            fprintf(stderr, "[menu] no guest memory for the texts\n");
            state = FAILED;
            return;
        }
        committed = true;
        uint32_t head[32] = { 0x20534444, 124, 0x100F, ATLAS, ATLAS, ATLAS * 4 };
        head[19] = 32; head[20] = 0x41; head[22] = 32;
        head[23] = 0xFF0000; head[24] = 0xFF00; head[25] = 0xFF; head[26] = 0xFF000000u; head[27] = 0x1000;
        for (uint32_t i = 0; i < 128; i++) vm_write8(G_DDS + i, (uint8_t)(head[i / 4] >> 8 * (i % 4)));
        for (uint32_t i = 0; i < ATLAS * ATLAS * 4; i += 4) vm_write32(G_DDS + 128 + i, 0);
        const char name[] = "S4MENU.DDS";
        for (uint32_t i = 0; i < sizeof name; i++) vm_write8(G_NAME + i, (uint8_t)name[i]);
        for (uint32_t i = 0; i < 0x40; i += 4) vm_write32(GUEST + i, 0);
        vm_write32(G_LIST, 1);
        vm_write32(G_LIST + 4, G_ENTRY);
        vm_write32(G_ENTRY + 4, 0xFFFFFFFFu);
        vm_write32(G_NAME_ROW, 0);
        vm_write32(G_NAME_ROW + 4, G_NAME);
        vm_write32(G_NAME_ROW + 8, 0x00010001);
        vm_write32(G_NAME_ROW + 12, 0);
        vm_write32(G_NAME_ROW + 16, 0);
        job = call(func_00148630, G_ENTRY, G_NAME_ROW, 0u, G_DDS, DDS_SIZE);
        state = LOADING;
        for (row& r : rows) r = row();
    }
    bool ready(guest_call& call)
    {
        if (state == LOADING && call(func_0012E4B8, job)) {
            const uint32_t object = vm_read32(G_ENTRY);
            pixels = object ? vm_read32(object + 4) : 0;
            /* What the loader made of our file: 32 bits per pixel, rows without padding. */
            const bool as_expected = pixels && vm_read32(object + 8) == ATLAS * ATLAS * 4 && vm_read32(object + 20) == ATLAS * 4;
            state = as_expected ? READY : FAILED;
            if (!as_expected) fprintf(stderr, "[menu] the text texture was refused\n");
        }
        return state == READY;
    }
    bool waiting() const { return state == LOADING; }
    void release(guest_call& call)
    {
        if (state == READY || state == FAILED) if (vm_read32(G_ENTRY)) call(func_001485E0, G_LIST);
        state = NONE;
    }
    struct piece { int x, y, w; };
    /* Where `part` of the picture is; false while there is no room or no texture. */
    bool find(const model& m, int id, int part, piece& out)
    {
        for (int r = 0; r < ROWS; r++)
            for (cell& c : rows[r].cells)
                if (c.id == id && c.part == part) { c.used = frame; out = {c.x, TOP + r * PITCH, c.w}; return true; }
        const picture& p = m.pictures[id];
        const int from = part * MAX_W, w = p.w - from < MAX_W ? p.w - from : MAX_W;
        int at = -1, oldest = -1;
        for (int r = 0; r < ROWS && at < 0; r++) {
            if (rows[r].end + w + 1 <= ATLAS) { at = r; break; }
            unsigned used = 0;
            for (const cell& c : rows[r].cells) if (c.used > used) used = c.used;
            if (used + 4 > frame) continue;             /* a frame still on its way may show it */
            if (oldest < 0 || used < last_use(oldest)) oldest = r;
        }
        if (at < 0) {
            if (oldest < 0) return false;
            at = oldest;
            rows[at] = row();
        }
        if (p.w != wide || id != unpacked) {
            if (!p.unpack(argb)) return false;
            unpacked = id; wide = p.w;
        }
        cell c = {id, part, rows[at].end, w, frame};
        rows[at].end += w + 1;
        const int y0 = TOP + at * PITCH;
        for (int y = 0; y < PITCH; y++) {
            const uint32_t line = pixels + (uint32_t)((y0 + y) * ATLAS + c.x) * 4;
            for (int x = 0; x <= w && c.x + x < ATLAS; x++)
                vm_write32(line + (uint32_t)x * 4, y < p.h && x < w ? argb[(size_t)y * p.w + from + x] : 0x00FFFFFF);
        }
        /* The renderer looks at the first bytes of a texture in every frame and at all of it
         * now and then: a change there, which nobody sees, makes it look at once. */
        for (int x = 0; x < 16; x++) vm_write32(pixels + (uint32_t)x * 4, ++stamp & 0xFFFFFF);
        rows[at].cells.push_back(c);
        out = {c.x, y0, w};
        return true;
    }
    void next_frame() { frame++; }
    /* On a picture wider than 16:9, ultrawide/guest_hooks.cpp moves whatever is longer than
     * 512 units inside the help band: the pieces of a long line stay below that. */
    static constexpr int MAX_W = 760;
private:
    enum { NONE, LOADING, READY, FAILED } state = NONE;
    static constexpr int TOP = 2, PITCH = PICTURE_MAX_H + 1, ROWS = (ATLAS - TOP) / PITCH;
    struct cell { int id, part, x, w; unsigned used; };
    struct row { int end = 0; std::vector<cell> cells; };
    unsigned last_use(int r) const
    {
        unsigned used = 0;
        for (const cell& c : rows[r].cells) if (c.used > used) used = c.used;
        return used;
    }
    row rows[ROWS];
    std::vector<uint32_t> argb;
    int unpacked = -1, wide = 0;
    unsigned frame = 8;
    uint32_t job = 0, pixels = 0, stamp = 0;
    bool committed = false;
};

/* ---- what is on the screen ----------------------------------------------- */
model g_model;
letters g_letters;
struct {
    bool known;             /* the launcher's description was read, or there is none */
    bool shown;             /* our screen, instead of the game's four entries */
    uint32_t hide_until;    /* the game's title and help are skipped inside its drawing */
    int page;               /* -1: the categories */
    int category, item, top;
    int open;               /* frames since the page opened, up to OPEN */
    int flash;              /* frames of the button that was confirmed */
    int nudge, nudge_side;  /* the plus or minus sign that was just used */
    int help, help_wait;
    float help_x;
    int ask, ask_to, ask_on;    /* a change that waits for its answer (option, value), or ask = -1 */
    int idle;               /* frames since the last change that is not in the files yet */
    unsigned time;
} g;
constexpr int OPEN = 8, FLASH = 14, NUDGE = 12, ROWS_SHOWN = 7;
constexpr float ROW_H = 55, LIST_TOP = 152;
/* The game's sprites take their colour as alpha, blue, green, red. */
constexpr uint32_t tint(uint32_t rgb, uint32_t alpha = 0xFE)
{
    return alpha << 24 | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | rgb >> 16;
}
constexpr uint32_t WHITE = 0xFEFEFEFE, OFF = tint(0xB8C4BE), YELLOW = tint(0xFFE400), DARK = tint(0x181818);
/* The canvas is 960 units wide in the middle of a 16:9 picture: that one begins at -160. */
constexpr float EDGE = -160;
/* What a wider picture gains on each side, and how far the title and the help go with its
 * left edge, as the game's own do. */
float beyond() { return ultrawide_layout().ui_extra; }
float to_left()
{
    const dl_layout l = ultrawide_layout();
    return l.ui_extra > 0 ? l.ui_inset_l - l.ui_extra : 0;
}

bool available()
{
    if (!g.known) {
        g.known = true;
        std::string path;
#ifdef _WIN32
        wchar_t name[1024];
        const DWORD n = GetEnvironmentVariableW(L"SONIC4_MENU_FILE", name, 1024);
        if (n && n < 1024) {
            char utf8[4096];
            if (WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, sizeof utf8, nullptr, nullptr)) path = utf8;
        }
#else
        const char* e = getenv("SONIC4_MENU_FILE");
        if (e) path = e;
#endif
        if (g_model.load(path))
            fprintf(stderr, "[menu] recomp options: %u options in %u categories\n",
                    (unsigned)g_model.options.size(), (unsigned)g_model.categories.size());
    }
    return !g_model.options.empty();
}

/* ---- drawing ------------------------------------------------------------- */
class painter {
public:
    painter(guest_call& c, uint32_t screen) : call(c), s(screen) {}

    /* A piece of a texture: `x0..y1` around the point, on the 960x720 canvas. */
    void sprite(uint32_t list, int tex, float x, float y, float z, const float (&box)[4], const float (&uv)[4],
                uint32_t colour = WHITE, uint32_t fade = 0)
    {
        if (count >= RECORDS || !list) return;
        const uint32_t r = G_RECORDS + RECORD * count++;
        for (uint32_t i = 0; i < RECORD; i += 4) vm_write32(r + i, 0);
        vm_write32(r, 9);
        vm_write32(r + 4, 1);
        vm_write32(r + 8, colour);
        vm_write32(r + 12, fade);
        write_float(r + 16, x);
        write_float(r + 20, y);
        write_float(r + 24, z);
        for (uint32_t i = 0; i < 4; i++) {
            write_float(r + 32 + 4 * i, box[i]);
            write_float(r + 64 + 4 * i, uv[i]);
        }
        vm_write32(r + 52, list);
        vm_write32(r + 56, (uint32_t)tex);
        vm_write32(r + 60, 3);
        vm_write32(r + 84, 3);
        call(func_001ED130, r);
    }
    void piece(int tex, float x, float y, float z, const float (&box)[4], const float (&uv)[4], uint32_t colour = WHITE,
               uint32_t fade = 0)
    {
        sprite(options(), tex, x, y, z, box, uv, colour, fade);
    }

    float width(int id) const { return id < 0 ? 0 : g_model.pictures[id].w / PICTURE_SCALE; }

    enum align { LEFT, CENTRE, RIGHT };
    /* `y` is the middle of the line. A text wider than `room` is narrowed. */
    void text(int id, float x, float y, float z, align a, uint32_t colour = WHITE, float room = 0, uint32_t fade = 0,
              float grow = 1)
    {
        if (id < 0) return;
        const picture& p = g_model.pictures[id];
        const float k = (room > 0 && width(id) > room ? room / width(id) : 1) / PICTURE_SCALE * grow, h = p.h / PICTURE_SCALE * grow / 2;
        x -= a == LEFT ? 0 : p.w * k / (a == CENTRE ? 2 : 1);
        for (int part = 0; part * letters::MAX_W < p.w; part++) {
            letters::piece at;
            if (!g_letters.find(g_model, id, part, at)) continue;
            const float from = part * letters::MAX_W * k;
            if (x + from > 1400 || x + from + at.w * k < -440) continue;
            const float e = 1.0f / ATLAS;
            sprite(G_LIST, 0, x, y, z, { from, -h, from + at.w * k, h },
                   { at.x * e, at.y * e, (at.x + at.w) * e, (at.y + p.h) * e }, colour, fade);
        }
    }

    /* The window of the Settings screen: one corner, turned to the four sides. */
    void window(float x, float y, float w, float h, float z)
    {
        const float c = w < 32 || h < 32 ? 0 : 16;
        const float xs[4] = { -w / 2, -w / 2 + c, w / 2 - c, w / 2 }, ys[4] = { -h / 2, -h / 2 + c, h / 2 - c, h / 2 };
        const float in = 0.97f, at[4] = { 0, in, in, 0 };
        for (int j = 0; j < 3; j++)
            for (int i = 0; i < 3; i++)
                piece(TEX_WINDOW, x, y, z, { xs[i], ys[j], xs[i + 1], ys[j + 1] }, { at[i], at[j], at[i + 1], at[j + 1] });
    }

    void button(float x, float y, bool on, uint32_t fade, float z = 0)
    {
        piece(on ? TEX_BUTTON_ON : TEX_BUTTON_OFF, x, y, z, { -207, -32, 207, 32 }, { 0, 0, 0.8086f, 1 }, WHITE, on ? fade : 0);
    }

    void sign(bool plus, float x, float y, bool used, bool possible)
    {
        const float r = used ? 22 : 17;
        piece(TEX_SIGNS, x, y, -260, { -r, -r, r, r }, { plus ? 0.5f : 0, 0, plus ? 0.7969f : 0.2969f, 0.5938f },
              possible ? WHITE : tint(0xFEFEFE, 0x50));
    }

    void begin(uint32_t priority) { call(func_001ECFEC, priority); }
    void end()
    {
        call(func_001ED1E8);
        call(func_001F3068);
        call(func_001ED1D8);
        count = 0;
    }
    guest_call& call;
    const uint32_t s;
private:
    uint32_t options()
    {
        if (!option_list) option_list = call(func_001F7BFC, s + S_TEX_OPTION);
        return option_list;
    }
    uint32_t option_list = 0, count = 0;
};

uint32_t flash_fade()
{
    /* Two pulses, as when one of the game's own entries is chosen. */
    if (!g.flash) return 0;
    const float t = (float)(FLASH - g.flash) / FLASH;
    return (uint32_t)(200 * std::fabs(std::sin(t * 6.2832f)));
}

/* The game's list with one more entry; the first four are its own actions. */
void draw_entries(painter& p)
{
    guest_call& call = p.call;
    const uint32_t s = p.s;
    const int index = (int)vm_read32(s + S_INDEX);
    const uint32_t fade = vm_read32(s + S_FLAGS) & FLAG_FLASH ? vm_read8(s + S_FADE) : 0;
    p.begin(8192);
    for (int i = 0; i <= GAME_ENTRIES; i++) {
        const float y = 184 + 82.0f * i;
        p.button(480, y, i == index, fade);
        if (i == GAME_ENTRIES) {
            p.text(g_model.text(i == index ? "entry_on" : "entry_off"), 514, y - 2, -50, painter::CENTRE,
                   WHITE, 264, i == index ? fade : 0);
            p.end();
            break;
        }
        p.end();
        const uint32_t label = vm_read32(s + S_ACTIONS + 4 * vm_read32(LABEL_ACTIONS + 4 * i));
        call(func_001ED098, call(func_001F7BFC, s + S_TEX_LANGUAGE));
        call(func_001ED17C, label);
        call.with(func_001ED0B0, label, i == index ? 0 : 1);
        call(func_001ED304, 0u);
        call(func_001ED29C, 0u);
        call.with(func_001ED498, 0, 480, y);
        if (i == index && fade) call(func_001ED544, fade);
        call.with(func_001F1280, label, 0);
        call(func_001ED3B8, 1u);
        p.end();
    }
}

void draw_categories(painter& p)
{
    const int n = (int)g_model.categories.size(), rows = (n + 1) / 2;
    const float pitch = 86, y0 = 356 - pitch * (rows - 1) / 2;
    /* The buttons come in from the sides, one pair after the other. */
    for (int i = 0; i < n; i++) {
        const float t = std::fmin(1.0f, std::fmax(0.0f, (g.open + 2 - i / 2) / 5.0f));
        const float slide = (1 - t) * (1 - t) * 420 * (i % 2 ? 1 : -1);
        const bool alone = i == n - 1 && n % 2;
        const float x = (alone ? 480 : i % 2 ? 700 : 260) + (alone ? 0 : slide), y = y0 + pitch * (i / 2);
        const bool on = i == g.category;
        const uint32_t fade = on ? flash_fade() : 0;
        const category& c = g_model.categories[i];
        p.button(x, y, on, fade);
        p.text(on ? c.on : c.off, x + 34, y - 2, -50, painter::CENTRE, WHITE, 264, fade);
    }
}

constexpr float LABEL_X = 84, SIGN_L = 560, SIGN_R = 868, VALUE_X = 714;

void draw_value(painter& p, const option& o, float y, bool on)
{
    const uint32_t colour = o.pending() ? YELLOW : WHITE;
    if (o.kind == TOGGLE) {
        for (int i = 0; i < 2; i++) {
            const bool set = o.now == i;
            const float x = i ? 792 : 636;
            p.piece(TEX_CHOICE, x, y, 0, { -76, -25, 76, 25 }, { 0, set ? 0 : 0.5f, 1, set ? 0.5f : 1 });
            p.text(o.values[i].label, x, y, -100, painter::CENTRE, set ? colour : OFF, 128);
        }
        return;
    }
    const int n = (int)o.values.size();
    p.sign(false, SIGN_L, y, on && g.nudge && g.nudge_side < 0, n > 1 && (o.kind == LIST || o.now > 0));
    p.sign(true, SIGN_R, y, on && g.nudge && g.nudge_side > 0, n > 1 && (o.kind == LIST || o.now < n - 1));
    const int label = o.now >= 0 ? o.values[o.now].label : g_model.text("custom");
    if (o.kind == LEVEL) {
        const int bars = o.now < 0 ? 0 : (int)std::lround(10.0f * o.now / (n - 1));
        for (int i = 0; i < 10; i++) {
            const float v = i < bars ? 0 : 0.5f;
            p.piece(TEX_METER, 716 + 12.0f * i, y + 2, -300, { 0, -26, 16, 26 }, { i / 16.0f, v, (i + 1) / 16.0f, v + 0.5f });
        }
        p.text(label, 642, y, -210, painter::CENTRE, colour, 124);
        return;
    }
    p.text(label, VALUE_X, y, -210, painter::CENTRE, colour, 252);
}

/* One more row than there are options: back to the standard values. */
int rows_of(const category& c) { return (int)c.options.size() + 1; }

void draw_options(painter& p)
{
    const category& c = g_model.categories[g.page];
    const int n = rows_of(c), shown = n < ROWS_SHOWN ? n : ROWS_SHOWN;
    const float t = (float)g.open / OPEN, h = ROW_H * shown + 26, middle = LIST_TOP - 13 + h / 2;
    p.window(480, middle, 872 * t, h * t, 100);
    if (g.open < OPEN) return;
    for (int i = 0; i <= shown; i++)
        p.piece(TEX_LINE, 480, LIST_TOP + ROW_H * i, 0, { -430, -4, 430, 4 }, { 0, 0.1875f, 1, 0.6875f });
    for (int i = 0; i < shown; i++) {
        const int at = g.top + i;
        const float y = LIST_TOP + ROW_H * (i + 0.5f);
        const bool on = at == g.item;
        if (on) {
            const uint32_t fade = flash_fade();
            p.piece(TEX_BAR, 480, y, 50, { -430, ROW_H / 2 - 1, 0, 1 - ROW_H / 2 }, { 0, 0.5f, 0.9961f, 0.5f }, WHITE, fade);
            p.piece(TEX_BAR, 480, y, 50, { 430, ROW_H / 2 - 1, 0, 1 - ROW_H / 2 }, { 0, 0.5f, 0.9961f, 0.5f }, WHITE, fade);
        }
        if (at == n - 1) {
            p.text(g_model.text("restore"), 480, y, -240, painter::CENTRE, WHITE, 700);
            continue;
        }
        const option& o = g_model.options[c.options[at]];
        p.text(o.label, LABEL_X, y, -240, painter::LEFT, WHITE, o.kind == TOGGLE ? 460 : 440);
        draw_value(p, o, y, on);
    }
    if (n > shown) {
        /* The track is the upright bar of the game's controls screen; the light part is the view. */
        const float top = LIST_TOP + 4, all = ROW_H * shown - 8, part = all * shown / n, from = all * g.top / n;
        p.piece(TEX_SCROLL, 903, top, -20, { -5, 0, 5, all }, { 0.25f, 0.03f, 0.75f, 0.97f }, tint(0x506060));
        p.piece(TEX_BAR, 903, top + from, -30, { -3, 2, 3, part - 2 }, { 0.98f, 0.5f, 0.98f, 0.5f });
    }
}

/* The question before the first graphics option leaves the standard values. */
void draw_question(painter& p)
{
    static const char* const body[] = { "defaults_body_1", "defaults_body_2", "defaults_body_3", "defaults_body_4", "defaults_body_5" };
    int lines = 0;
    while (lines < 5 && g_model.text(body[lines]) >= 0) lines++;
    p.piece(TEX_BAR, 480, 360, -390, { -1200, -360, 1200, 360 }, { 0.98f, 0.5f, 0.98f, 0.5f }, tint(0, 0xB8));
    const float h = 170 + 30.0f * lines, top = 340 - h / 2;
    for (int i = 0; i < 2; i++) p.window(480, 340, 940, h, -400 - 2.0f * i);     /* twice: the texture is translucent */
    p.text(g_model.text("defaults_title"), 480, top + 36, -450, painter::CENTRE, YELLOW, 640);
    for (int i = 0; i < lines; i++) p.text(g_model.text(body[i]), 480, top + 78 + 30 * i, -450, painter::CENTRE, WHITE, 650);
    for (int i = 0; i < 2; i++) {
        const bool on = g.ask_on == i;
        const float x = i ? 700 : 260, y = top + h - 52;
        p.button(x, y, on, 0, -420);
        p.text(g_model.text(i ? (on ? "defaults_change_on" : "defaults_change_off") : (on ? "defaults_keep_on" : "defaults_keep_off")),
               x + 24, y - 2, -460, painter::CENTRE, WHITE, 250);
    }
}

int help_picture()
{
    if (g.page < 0) return g_model.categories[g.category].help;
    const category& c = g_model.categories[g.page];
    if (g.item == rows_of(c) - 1) return g_model.text("restore_help");
    const option& o = g_model.options[c.options[g.item]];
    return o.now >= 0 && o.values[o.now].help >= 0 ? o.values[o.now].help : o.help;
}

/* The band under the screen. The game's help runs from right to left all the time; ours
 * waits until it can be read and runs only when it is longer than the band. */
constexpr float HELP_LEFT = -50, HELP_RIGHT = 1010;
void draw_help(painter& p, int id)
{
    if (id != g.help) { g.help = id; g.help_wait = 0; g.help_x = 0; }
    if (id < 0) return;
    const float w = p.width(id), left = HELP_LEFT + to_left(), side = beyond();
    if (++g.help_wait > 100 && w > HELP_RIGHT + side - left) {
        g.help_x -= 2.6f;                       /* from its place at the left */
        if (left + g.help_x < EDGE - side - w) g.help_x = 960 - EDGE + side - left;
        if (g.help_x < 2.6f && g.help_x >= 0) g.help_wait = 0;
    }
    p.text(id, left + g.help_x, 636, -20, painter::LEFT);
}

void draw_status(painter& p)
{
    int id = -1;
    if (g.page >= 0) {
        const category& c = g_model.categories[g.page];
        if (g.item < rows_of(c) - 1) {
            const option& o = g_model.options[c.options[g.item]];
            id = g_model.text(o.pending() ? "restart_pending" : o.live ? "applies_now" : "applies_restart");
        }
    }
    if (g_model.asks() && !g_model.standard() && (g.page < 0 || g.time / 180 % 2)) id = g_model.text("defaults_note");
    if (id < 0 && g_model.pending()) id = g_model.text("restart_pending");
    if (id >= 0 && g.open == OPEN) p.text(id, 48, 576, -90, painter::LEFT, DARK, 690);
}

/* ---- running it ---------------------------------------------------------- */
void open_page(int page)
{
    g.page = page;
    g.open = g.flash = g.nudge = 0;
    g.ask = -1;
    if (page >= 0) g.item = g.top = 0;
}

void keep_in_view(int n)
{
    if (g.item < g.top) g.top = g.item;
    if (g.item >= g.top + ROWS_SHOWN) g.top = g.item - ROWS_SHOWN + 1;
    if (g.top > n - ROWS_SHOWN) g.top = n > ROWS_SHOWN ? n - ROWS_SHOWN : 0;
}

/* The next place, going round only when the button was pressed anew. */
int step(int at, int by, int n, bool fresh)
{
    const int to = at + by;
    if (to >= 0 && to < n) return to;
    return fresh ? (to < 0 ? n - 1 : 0) : at;
}

void accept(int at, int to, int by, volumes& v)
{
    const option& o = g_model.options[at];
    g_model.choose(at, to, &v);
    fprintf(stderr, "[menu] %s = %d%s\n", o.id.c_str(), to, o.live ? "" : " (next start)");
    g.idle = 0;
    g.nudge = NUDGE;
    g.nudge_side = by;
}

bool change(guest_call& call, int at, int by, bool round)
{
    const option& o = g_model.options[at];
    const int n = (int)o.values.size();
    int to = o.now < 0 ? (by > 0 ? 0 : n - 1) : o.now + by;
    if (round && (o.kind != LEVEL || by == 0)) to = (to + n) % n;
    if (to < 0 || to >= n || to == o.now) return false;
    volumes v(call);
    if (g_model.leaves_standard(at, to, &v)) {
        g.ask = at; g.ask_to = to; g.ask_on = 0;
        g.nudge_side = by;
        return true;
    }
    accept(at, to, by, v);
    return true;
}

void answer(guest_call& call, uint32_t s, uint32_t pressed, uint32_t held)
{
    const auto on = [](uint32_t mask, uint32_t button) { return (mask & vm_read16(button)) != 0; };
    if (on(pressed, PAD_CANCEL)) { cue(call, s, CUE_CANCEL); g.ask = -1; return; }
    if (on(pressed, PAD_CONFIRM)) {
        cue(call, s, g.ask_on ? CUE_OK : CUE_CANCEL);
        volumes v(call);
        if (g.ask_on) accept(g.ask, g.ask_to, g.nudge_side, v);
        g.ask = -1;
        return;
    }
    const int to = on(held, PAD_RIGHT) ? 1 : on(held, PAD_LEFT) ? 0 : g.ask_on;
    if (to != g.ask_on) { g.ask_on = to; cue(call, s, CUE_CURSOR); }
}

void leave(guest_call& call, uint32_t s)
{
    cue(call, s, CUE_CANCEL);
    g_model.save();
    if (g.page >= 0) open_page(-1);
    else g.shown = false;
}

void run(guest_call& call, uint32_t s)
{
    if (g.open < OPEN) { g.open++; return; }
    if (g.nudge) g.nudge--;
    if (g_model.dirty() && ++g.idle > 40) { g_model.save(); g.idle = 0; }
    if (g.flash) {
        if (--g.flash == 0 && g.page < 0) {
            volumes v(call);
            g_model.refresh(&v);
            open_page(g.category);
        }
        return;
    }
    const uint32_t pressed = call(func_001F50AC), held = call(func_001F4D34), fresh = call(func_001F4DB8);
    const auto on = [](uint32_t mask, uint32_t button) { return (mask & vm_read16(button)) != 0; };
    if (on(pressed, PAD_CANCEL) && g.ask < 0) return leave(call, s);
    if (g.ask >= 0) return answer(call, s, pressed, held);
    const int y = on(held, PAD_DOWN) - on(held, PAD_UP), x = on(held, PAD_RIGHT) - on(held, PAD_LEFT);
    const bool new_y = on(fresh, y > 0 ? PAD_DOWN : PAD_UP), new_x = on(fresh, x > 0 ? PAD_RIGHT : PAD_LEFT);

    if (g.page < 0) {
        const int n = (int)g_model.categories.size(), was = g.category;
        if (on(pressed, PAD_CONFIRM)) { cue(call, s, CUE_OK); g.flash = FLASH; return; }
        if (y) {
            int to = g.category + 2 * y;
            if (to >= n && g.category / 2 < (n - 1) / 2) to = n - 1;    /* the last one stands alone */
            else if (to < 0 || to >= n) to = !new_y ? was : y > 0 ? g.category % 2 : (n - 1) / 2 * 2 + g.category % 2;
            g.category = to >= n ? n - 1 : to;
        } else if (x && (g.category ^ 1) < n) {
            g.category ^= 1;
        }
        if (g.category != was) cue(call, s, CUE_CURSOR);
        return;
    }
    const category& c = g_model.categories[g.page];
    const int n = rows_of(c);
    const bool last = g.item == n - 1;
    if (y) {
        const int was = g.item;
        g.item = step(g.item, y, n, new_y);
        keep_in_view(n);
        if (g.item != was) { g.nudge = 0; cue(call, s, CUE_CURSOR); }
        return;
    }
    if (last) {
        if (!on(pressed, PAD_CONFIRM)) return;
        volumes v(call);
        g_model.restore(c, &v);
        g.idle = 0;
        g.flash = FLASH;
        cue(call, s, CUE_OK);
        return;
    }
    const option& o = g_model.options[c.options[g.item]];
    bool changed = false;
    if (on(pressed, PAD_CONFIRM)) {
        changed = o.kind != LEVEL && change(call, c.options[g.item], 1, true);
        if (changed) { cue(call, s, CUE_OK); return; }
    } else if (x) {
        changed = change(call, c.options[g.item], x, o.kind == LIST && new_x);
    }
    if (changed) cue(call, s, CUE_CURSOR);
}

} // namespace

/* ---- where the game comes by --------------------------------------------- */

/* The screen's task is made: from the main menu or from the pause menu. */
SONIC4_UW_HOOK(000F6AE0)
{
    original(ctx);
    g.shown = false;
    g.page = -1;
    g.category = 0;
    g.help = -1;
    available();
}

/* Its textures: ours joins them, and leaves with them. */
SONIC4_UW_HOOK(000F6EB0)
{
    const uint32_t s = (uint32_t)ctx->gpr[3], before = vm_read32(s + S_STATE);
    original(ctx);
    if (!available() || vm_read32(s + S_STATE) == before) return;
    guest_call call(ctx);
    g_letters.load(call);
}
SONIC4_UW_HOOK(000F7160)
{
    if (g_letters.waiting()) {
        guest_call call(ctx);
        if (!g_letters.ready(call) && g_letters.waiting()) return;
    }
    original(ctx);
}
SONIC4_UW_HOOK(000F92C8)
{
    {
        guest_call call(ctx);
        g_letters.release(call);
        g_model.save();
    }
    original(ctx);
}

/* The four entries: moving over them, and the end of the list. */
SONIC4_UW_HOOK(000F6A48)
{
    if (!available()) return original(ctx);
    const int n = GAME_ENTRIES + 1;
    ctx->gpr[3] = (uint64_t)(((int)ctx->gpr[3] + (int)ctx->gpr[4] + n) % n);
}
SONIC4_UW_HOOK(000F8954)
{
    const uint32_t s = (uint32_t)ctx->gpr[3];
    const uint32_t index = vm_read32(s + S_INDEX);
    /* It asks only whether this is the first entry or the last. */
    if (available() && index >= (uint32_t)GAME_ENTRIES - 1) vm_write32(s + S_INDEX, index - 1);
    original(ctx);
    vm_write32(s + S_INDEX, index);
}
SONIC4_UW_HOOK(000F7794)
{
    if (!g.shown) return original(ctx);
    guest_call call(ctx);
    run(call, (uint32_t)ctx->gpr[3]);
}

/* An entry was chosen: 28 frames of light, then the game goes to its screen; ours it does not know. */
SONIC4_UW_HOOK(000F7A48)
{
    const uint32_t s = (uint32_t)ctx->gpr[3];
    original(ctx);
    if (vm_read32(s + S_INDEX) != (uint32_t)GAME_ENTRIES || vm_read32(s + S_FLAGS) & FLAG_FLASH) return;
    vm_write32(s + S_STATE, STATE_LIST);
    g.shown = true;
    open_page(-1);
    guest_call call(ctx);
    volumes v(call);
    g_model.refresh(&v);
}

/* The whole screen, and what stands in the middle of it. */
SONIC4_UW_HOOK(000F9884)
{
    const uint32_t s = (uint32_t)ctx->gpr[3];
    if (!available()) return original(ctx);
    const uint32_t index = vm_read32(s + S_INDEX);
    const bool ours = g.shown || index == (uint32_t)GAME_ENTRIES;
    g.hide_until = ours ? s : 0;
    if (g.shown) g.time++;
    original(ctx);
    g.hide_until = 0;
    if (!ours) return;
    guest_call call(ctx);
    if (!g_letters.ready(call)) return;
    painter p(call, s);
    p.begin(12288);
    if (g.shown) {
        p.text(g.page < 0 ? g_model.text("title") : g_model.categories[g.page].title, -50 + to_left(), 83, -85, painter::LEFT, WHITE, 262);
        draw_help(p, help_picture());
        draw_status(p);
    } else {
        draw_help(p, g_model.text("entry_help"));
    }
    p.end();
}
SONIC4_UW_HOOK(000F95D4)
{
    if (!available()) return original(ctx);
    const uint32_t s = (uint32_t)ctx->gpr[3];
    guest_call call(ctx);
    if (!g_letters.ready(call)) return;
    g_letters.next_frame();
    painter p(call, s);
    if (!g.shown) return draw_entries(p);
    p.begin(8192);
    if (g.page < 0) draw_categories(p);
    else draw_options(p);
    if (g.ask >= 0) draw_question(p);
    p.end();
}

/* A sprite of the game asks to be drawn: its title and its help stay out while ours are shown. */
SONIC4_UW_HOOK(001ED17C)
{
    if (g.hide_until) {
        const uint32_t action = (uint32_t)ctx->gpr[3], s = g.hide_until;
        if (action == vm_read32(s + ACTION_HELP_1) || action == vm_read32(s + ACTION_HELP_2)) return;
        if (g.shown && action == vm_read32(s + ACTION_TITLE)) return;
    }
    original(ctx);
}
