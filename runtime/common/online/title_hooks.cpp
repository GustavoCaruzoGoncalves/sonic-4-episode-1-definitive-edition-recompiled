/* title_hooks.cpp -- the player's account on the title screen of Sonic 4 Episode I
 * (NPEB00153, EBOOT 01.00): a badge with the name, and the panel to sign in, create an account
 * or change to another one. The Leaderboards offer it too when nobody is signed in.
 *
 * The online library paints both into one picture. Here it becomes a texture of the game,
 * loaded by its loader and drawn by its sprite functions; the panel gets the buttons, and the
 * title waits below it. The save and the achievements only change place at PRESS START, where
 * the game holds neither: it reads the save again after START.
 */
#include "ppu_recomp.h"
#include "../abilities/guest_run.h"
#include "../ultrawide/ultrawide_state.h"
#include "../perf_overlay/perf_overlay.h"
#include "ps3emu/../../runtime/memory/vm.h"     /* vm_commit */
#include "online_ranking.h"
#include "glyphs.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" {
void savedata_switch_root(const char* path);                    /* cellSaveData.h */
void np_trophy_switch_storage(const char* path);                /* sceNpTrophy.h */
int  np_trophy_adopt(int id, uint64_t unix_time);
extern volatile int pad_keyboard_busy;                          /* cellPad.c */
void online_text_input(int wanted);                             /* online_text.c */
}

namespace {

/* ---- TITLE_MAIN ---- */
enum : uint32_t { T_INPUT = 548, T_STATE = 552, T_TIMER = 568, T_FLAGS = 584, T_INDEX = 600, T_ENTRIES = 660 };
constexpr uint32_t FLAG_CANCEL = 2;
constexpr uint32_t STATE_MENU = 0x00319DD0, STATE_LEAVE = 0x00319E08;
constexpr uint32_t PAD_CONFIRM = 0x00330A54, PAD_CANCEL = 0x00330A56;
constexpr uint32_t CUE_CURSOR = 0x002970B0, CUE_OK = 0x002970A8, CUE_CANCEL = 0x002970A0;
constexpr uint32_t START = 1u << 3, UP = 1u << 4, RIGHT = 1u << 5, DOWN = 1u << 6, LEFT = 1u << 7, TRIANGLE = 1u << 12,
                   CROSS = 1u << 14, SQUARE = 1u << 15;

/* Guest memory of ours: 5A000000 belongs to the abilities, 5B000000 to the options. */
constexpr uint32_t GUEST = 0x5C000000;
constexpr uint32_t G_LIST = GUEST, G_ENTRY = GUEST + 0x10, G_NAME_ROW = GUEST + 0x40, G_NAME = GUEST + 0x60,
                   G_RECORDS = GUEST + 0x100, G_DDS = GUEST + 0x10000;
constexpr uint32_t W = S4ON_SHEET_W, H = S4ON_SHEET_H, PIXELS = W * H * 4, RECORD = 112;

static uint8_t* host(uint32_t at) { return vm_base + at; }

/* ---- the picture ---- */
/* The library changes only what is new in it, so it stays here; the game's texture is a copy that
 * lives as long as the title. The game's loader works on the file in place: nothing to keep. */
alignas(4) uint32_t picture[W * H];
struct {
    enum { NONE, LOADING, READY, FAILED } state;
    bool committed, fresh;
    uint32_t job, pixels, stamp;
} sheet;

void sheet_load(guest_call& call)
{
    if (sheet.state != sheet.NONE) return;
    if (!sheet.committed && vm_commit(GUEST, 0x10000 + 128 + PIXELS + 0x1000) != 0) {
        fprintf(stderr, "[accounts] no guest memory for the panel\n");
        sheet.state = sheet.FAILED;
        return;
    }
    sheet.committed = true;
    uint32_t head[32] = { 0x20534444, 124, 0x100F, H, W, W * 4 };
    head[19] = 32; head[20] = 0x41; head[22] = 32;
    head[23] = 0xFF0000; head[24] = 0xFF00; head[25] = 0xFF; head[26] = 0xFF000000u; head[27] = 0x1000;
    for (uint32_t i = 0; i < 128; i++) vm_write8(G_DDS + i, (uint8_t)(head[i / 4] >> 8 * (i % 4)));
    const char name[] = "S4ACCOUNT.DDS";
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
    sheet.job = call(func_00148630, G_ENTRY, G_NAME_ROW, 0u, G_DDS, 128 + PIXELS);
    sheet.state = sheet.LOADING;
}

bool sheet_ready(guest_call& call, const online_panel_api* panel)
{
    if (sheet.state == sheet.LOADING && call(func_0012E4B8, sheet.job)) {
        const uint32_t object = vm_read32(G_ENTRY);
        sheet.pixels = object ? vm_read32(object + 4) : 0;
        /* What the loader made of our file: 32 bits per pixel, rows without padding. */
        const bool as_expected = sheet.pixels && vm_read32(object + 8) == PIXELS && vm_read32(object + 20) == W * 4;
        sheet.state = as_expected ? sheet.READY : sheet.FAILED;
        sheet.fresh = true;
        if (!as_expected) fprintf(stderr, "[accounts] the panel's texture was refused\n");
    }
    if (sheet.state != sheet.READY) return false;
    if (panel->sheet(picture) || sheet.fresh) {
        sheet.fresh = false;
        memcpy(host(sheet.pixels), picture, PIXELS);
        /* The renderer looks at the first bytes of a texture in every frame and at all of it
         * now and then: a change there, which nobody sees, makes it look at once. */
        for (uint32_t x = 0; x < 16; x++) vm_write32(sheet.pixels + x * 4, ++sheet.stamp & 0xFFFFFF);
    }
    return true;
}

void sheet_release(guest_call& call)
{
    if (sheet.state >= sheet.READY && sheet.committed && vm_read32(G_ENTRY)) call(func_001485E0, G_LIST);
    sheet.state = sheet.NONE;
}

/* A piece of the sheet, in its pixels, on the 960x720 canvas. The game's sprites take their
 * colour as alpha, blue, green, red. */
void sprite(guest_call& call, int slot, float x, float y, float w, float h, float u, float v, float uw, float vh, uint32_t colour,
            float z = -400)
{
    const uint32_t r = G_RECORDS + RECORD * (uint32_t)slot;
    for (uint32_t i = 0; i < RECORD; i += 4) vm_write32(r + i, 0);
    vm_write32(r, 9);
    vm_write32(r + 4, 1);
    vm_write32(r + 8, colour);
    write_float(r + 16, x);
    write_float(r + 20, y);
    write_float(r + 24, z);
    write_float(r + 40, w);
    write_float(r + 44, h);
    write_float(r + 64, u / W);
    write_float(r + 68, v / H);
    write_float(r + 72, (u + uw) / W);
    write_float(r + 76, (v + vh) / H);
    vm_write32(r + 52, G_LIST);
    vm_write32(r + 60, 3);
    vm_write32(r + 84, 3);
    call(func_001ED130, r);
}

/* ---- who plays ---- */
struct {
    uint32_t epoch;
    std::string save, trophies;     /* where the game has them now, below the game data */
    bool known;
    bool bring;                     /* something changed while the save could not */
    bool wanted;                    /* the panel, once PRESS START is back */
    uint32_t pad;                   /* the controller that asked for it */
    int  open;                      /* frames since the panel opened */
    int  asked;                     /* the Leaderboards already offered it this time */
    int  quiet;                     /* frames the keyboard still belongs to the panel */
    uint32_t icons;
} g;

std::string text_of(int (*get)(char*, uint32_t))
{
    char path[1024] = "";
    return get(path, sizeof path) ? path : "";
}

/* True when the active profile or its save is not the one the game reads. */
bool moved(const online_panel_api* panel, std::string* save, std::string* trophies)
{
    char below[256] = "";
    panel->profile(below, sizeof below);
    *trophies = below;
    *save = text_of(panel->save_path);
    return !save->empty() && (*save != g.save || *trophies != g.trophies);
}

/* At PRESS START, with the panel closed. */
void follow_player(const online_panel_api* panel)
{
    char below[256];
    const uint32_t epoch = panel->profile(below, sizeof below);
    if (!epoch || epoch == g.epoch) return;
    g.epoch = epoch;
    std::string save, trophies;
    const char* root = getenv("PS3_GAMEDATA_ROOT");
    if ((moved(panel, &save, &trophies) || !g.known) && !save.empty() && root) {
        g.known = true;
        g.save = save;
        g.trophies = trophies;
        savedata_switch_root((std::string(root) + "/" + save).c_str());
        np_trophy_switch_storage((std::string(root) + "/" + (trophies.empty() ? "" : trophies + "/") + "trophies").c_str());
        fprintf(stderr, "[accounts] playing %s\n", save.c_str());
    }
    online_adopt_achievements();
}

void tell_icons(const online_panel_api* panel)
{
    const uint32_t epoch = glyph_epoch();
    if (epoch == g.icons) return;
    g.icons = epoch;
    glyph_view view;
    glyph_current(&view);
    const bool cross = vm_read16(PAD_CONFIRM) & CROSS;
    const int buttons[6] = { GLYPH_NORTH, cross ? GLYPH_SOUTH : GLYPH_EAST, cross ? GLYPH_EAST : GLYPH_SOUTH, GLYPH_WEST,
                             GLYPH_NORTH, GLYPH_START };
    static uint8_t rgba[96 * 96 * 4];
    for (uint32_t i = 0; i < 6; i++) {
        const int there = view.remapped && view.map[buttons[i]][0] != GLYPH_NONE ? view.map[buttons[i]][0] : buttons[i];
        panel->panel_icon(i, glyph_icon(view.set, there, rgba) ? rgba : nullptr);
    }
}

void open_panel(guest_call& call, const online_panel_api* panel, uint32_t reason)
{
    if (reason != S4ON_AFTER_CHANGE) call(func_00107F20, CUE_OK);
    panel->panel_open(reason);
    g.open = 0;
}

/* The buttons, while it is open. */
void drive_panel(guest_call& call, const online_panel_api* panel, uint32_t state)
{
    const bool typing = state & S4ON_PANEL_TYPING;
    if (g.open++ < 2) return;                       /* the press that opened it */
    const uint32_t pressed = call(func_001F50AC) & 0xFFFF, repeated = call(func_001F4D34) & 0xFFFF;
    const uint32_t confirm = vm_read16(PAD_CONFIRM), cancel = vm_read16(PAD_CANCEL);
    const auto key = [&](uint32_t k, uint32_t cue) { panel->panel_key(k); call(func_00107F20, cue); };
    if (repeated & UP) key(S4ON_KEY_UP, CUE_CURSOR);
    else if (repeated & DOWN) key(S4ON_KEY_DOWN, CUE_CURSOR);
    else if (repeated & LEFT) key(S4ON_KEY_LEFT, CUE_CURSOR);
    else if (repeated & RIGHT) key(S4ON_KEY_RIGHT, CUE_CURSOR);
    if (pressed & cancel) key(S4ON_KEY_BACK, CUE_CANCEL);
    else if (pressed & confirm) key(S4ON_KEY_CONFIRM, CUE_OK);
    else if (typing && pressed & START) key(S4ON_KEY_DONE, CUE_OK);
    else if (typing && pressed & TRIANGLE) key(S4ON_KEY_SHIFT, CUE_CURSOR);
    if (typing && repeated & SQUARE) key(S4ON_KEY_DELETE, CUE_CURSOR);
}

/* One look per frame from whichever state of the title runs. True: the panel is open, and the
 * title stands still. */
bool panel_holds(guest_call& call, const online_panel_api* panel)
{
    const uint32_t state = panel->panel_state();
    const bool open = state & S4ON_PANEL_OPEN, typing = open && state & S4ON_PANEL_TYPING;
    if (typing) g.quiet = 20;                       /* the key that ends it is still down */
    else if (g.quiet) g.quiet--;
    pad_keyboard_busy = g.quiet > 0;
    online_text_input(typing);
    if (open) drive_panel(call, panel, state);
    return open;
}

const online_panel_api* there()
{
    const online_panel_api* panel = online_panel();
    return panel && panel->panel_state() & S4ON_PANEL_THERE ? panel : nullptr;
}

}  // namespace

/* What the account earned elsewhere counts as earned here, before the game asks. */
extern "C" void online_adopt_achievements(void)
{
    static uint32_t looked;
    const online_panel_api* panel = online_panel();
    std::string save, trophies;
    if (!panel || !g.known || moved(panel, &save, &trophies)) return;
    char below[256];
    const uint32_t epoch = panel->profile(below, sizeof below);
    if (epoch == looked) return;
    looked = epoch;
    uint32_t id;
    uint64_t when;
    int news = 0;
    for (uint32_t i = 0; panel->unlocked(i, &id, &when); i++) news += np_trophy_adopt((int)id, when);
    if (news) fprintf(stderr, "[accounts] %d achievement(s) from other devices\n", news);
}

/* The title draws itself. */
SONIC4_UW_HOOK(00117A64)
{
    const uint32_t s = (uint32_t)ctx->gpr[3];
    finish(original, ctx);
    online_at_title = 1;
    const online_panel_api* panel = there();
    if (!panel || vm_read32(s + T_STATE) == STATE_LEAVE) return;
    guest_call call(ctx);
    sheet_load(call);
    if (!sheet_ready(call, panel)) return;
    tell_icons(panel);
    const bool open = panel->panel_state() & S4ON_PANEL_OPEN;
    const float k = S4ON_SHEET_SCALE, side = ultrawide_layout().ui_extra, width = (float)panel->badge_width();
    call(func_001ECFEC, 0x8000u);
    if (open) {
        sprite(call, 0, -170 - side, -10, 1300 + 2 * side, 740, 4, S4ON_SOLID_Y, 8, 0.01f, 0x90000000u);
        sprite(call, 1, 480 - W / k / 2, 360 - S4ON_PANEL_H / k / 2, W / k, S4ON_PANEL_H / k, 0, S4ON_PANEL_Y, W, S4ON_PANEL_H, 0xFEFEFEFEu);
    } else if (width > 0) {
        /* Below the performance panel, when it is in that corner. */
        const dl_rect view = ultrawide_layout().viewport;
        const int panel_y = perf_overlay_top_right();
        const float below = panel_y > 0 && view.h > 0 ? (float)(panel_y - view.y) * 720 / (float)view.h + 8 : 0;
        const float y = below > 14 && below < 500 ? below : 14;
        sprite(call, 0, 1108 + side - width / k, y, width / k, S4ON_BADGE_H / k, 0, S4ON_BADGE_Y, width, S4ON_BADGE_H, 0xFEFEFEFEu);
    }
    call(func_001ED1E8);
    call(func_001F3068);
    call(func_001ED1D8);
}

/* PRESS START: the one moment in which the game holds nobody's progress. */
SONIC4_UW_HOOK(0011912C)
{
    if (const online_panel_api* panel = there()) {
        guest_call call(ctx);
        if (panel_holds(call, panel)) return;
        follow_player(panel);
        if (g.bring) {
            g.bring = false;
            return open_panel(call, panel, S4ON_AFTER_CHANGE);
        }
        g.asked = 0;
        /* No controller is the player's before START: the one that asks is, as with START. */
        if (g.wanted) {
            g.wanted = false;
            call(func_001F9870, g.pad);
            return open_panel(call, panel, S4ON_AT_TITLE);
        }
        const uint32_t pad = call(func_001F4018, TRIANGLE);
        if ((int32_t)pad >= 0) {
            call(func_001F9870, pad & 0xFFFF);
            return open_panel(call, panel, S4ON_AT_TITLE);
        }
    }
    finish(original, ctx);
}

/* The main menu: the save is in memory, so another player means going back first. */
SONIC4_UW_HOOK(00118864)
{
    const uint32_t s = (uint32_t)ctx->gpr[3];
    if (const online_panel_api* panel = there()) {
        guest_call call(ctx);
        if (panel_holds(call, panel)) return;
        std::string save, trophies;
        if (!g.wanted && call(func_001F50AC) & TRIANGLE) {
            g.wanted = true;
            g.pad = call(func_001F9884) & 0xFFFF;
        }
        g.bring = g.bring || (g.known && moved(panel, &save, &trophies));
        if (g.wanted || g.bring) {
            vm_write32(s + T_FLAGS, vm_read32(s + T_FLAGS) | FLAG_CANCEL);
        }
    }
    finish(original, ctx);
}

/* An entry was chosen. Leaderboards, the last one, first offers the account. */
SONIC4_UW_HOOK(00118F28)
{
    const uint32_t s = (uint32_t)ctx->gpr[3];
    const online_panel_api* panel = there();
    if (panel && vm_read32(s + T_INDEX) + 1 == vm_read32(s + T_ENTRIES)) {
        guest_call call(ctx);
        if (panel_holds(call, panel)) return;
        const bool in = panel->panel_state() & S4ON_PANEL_SIGNED_IN;
        if (!g.asked && !in && panel->panel_state() & S4ON_PANEL_ONLINE) {
            g.asked = 1;
            return open_panel(call, panel, S4ON_FOR_RANKINGS);
        }
        if (g.asked == 1 && in) g.bring = true;     /* their save waits for PRESS START */
        g.asked = 2;
        std::string save, trophies;
        if (g.known && moved(panel, &save, &trophies)) {
            /* Somebody with a save of their own: the menu, which goes back by itself. */
            vm_write32(s + T_STATE, STATE_MENU);
            vm_write32(s + T_INPUT, 0);
            write_float(s + T_TIMER, 0);
            return;
        }
    }
    finish(original, ctx);
}

/* The title ends and gives its textures back. */
SONIC4_UW_HOOK(00119314)
{
    const uint32_t s = (uint32_t)ctx->gpr[3];
    finish(original, ctx);
    if (vm_read32(s + T_STATE) == STATE_LEAVE) return;
    guest_call call(ctx);
    sheet_release(call);
    g.asked = 0;
}
