// Controllers, touch controls and vibration. One thread reads them all and publishes one
// word for the game, so neither source can cancel or half-update the other.
#include "nx_platform.h"
#include "nx_input.h"
#include "nx_touch_text.h"
#include "nx_pads.h"
#include "nx_motion.h"
#include "pad_text.h"
#include "nx_quick_menu.h"
#include "quick_menu.h"
#include "press_latch.h"
#include "perf_overlay.h"
#include "glyph_pad_map.h"
#include <switch.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <sys/stat.h>

static constexpr u64 REST = 128u << 16 | 128u << 24;            // buttons | lx << 16 | ly << 24
static volatile u64 s_state = REST;
static press_latch s_presses = PRESS_LATCH_INIT;
static bool s_play, s_touch;

// ---- sent by the PC ------------------------------------------------------------------
static std::mutex s_dev_lock;
static struct { unsigned buttons, x, y; u64 until; } s_key;
static struct { float path[16][4]; int fingers; u64 from, until; unsigned serial; } s_fingers;
int nx_input_key(unsigned buttons, unsigned x, unsigned y, unsigned ms)
{
    if (x > 255 || y > 255 || ms > 60000) return -1;
    std::lock_guard<std::mutex> hold(s_dev_lock);
    s_key = {buttons, x, y, nx_now_ns() + ms * 1000000ull};
    return 0;
}
int nx_input_touch(unsigned ms, const float (*path)[4], int fingers)
{
    if (!s_touch) return -1;
    std::lock_guard<std::mutex> hold(s_dev_lock);
    memcpy(s_fingers.path, path, sizeof *path * (size_t)fingers);
    s_fingers.fingers = fingers;
    s_fingers.from = nx_now_ns();
    s_fingers.until = s_fingers.from + ms * 1000000ull;
    ++s_fingers.serial;
    return 0;
}

// ---- vibration -----------------------------------------------------------------------
static volatile unsigned s_rumble;                              // low | high << 16, as the game asked
extern "C" void nx_rumble(unsigned low, unsigned high)
{
    const unsigned now = (low & 0xffff) | high << 16;
    static unsigned told;
    if (now != s_rumble && told < 40) { ++told; fprintf(stderr, "[switch-input] vibration asked: low=%u high=%u\n", low, high); }
    s_rumble = now;
}
static nx_pads s_pads;
static pad_config s_config;
static void vibrate(int pulse, bool focus, u64 now)
{
    static u64 pulse_until;
    static float pulse_power;
    if (pulse > 0) { pulse_until = now + 25000000; pulse_power = (float)pulse / 100.0f * 0.6f; }
    const float level = s_pads.active >= 0 ? (float)s_config.kind[s_pads.pad[s_pads.active].kind].vibration / 100.0f : 0;
    const unsigned asked = focus && s_play && !pad_menu_is_open() ? s_rumble : 0;
    float low = (float)(asked & 0xffff) / 65535.0f * level, high = (float)(asked >> 16) / 65535.0f * 0.5f * level;
    if (focus && now < pulse_until) high = fmaxf(high, pulse_power);
    nx_pads_vibrate(&s_pads, low, high, now / 1000000);
}

#ifdef NX_GPU
// The console's own fonts, for the texts of the touch options.
extern "C" int nx_touch_fonts(nx_font* out, int room, const char** language)
{
    static const PlSharedFontType types[] = {PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified, PlSharedFontType_ExtChineseSimplified,
                                             PlSharedFontType_ChineseTraditional, PlSharedFontType_KO};
    static char system[9];                                      // opened without the launcher: the console's
    const char* l = getenv("SONIC4_LANG");
    if (!l || !*l) l = getenv("PS3_LANG");
    if ((!l || !*l) && R_SUCCEEDED(setInitialize())) {
        u64 code = 0;
        if (R_SUCCEEDED(setGetSystemLanguage(&code))) { memcpy(system, &code, 8); l = system; }
        setExit();
    }
    *language = l;
    if (R_FAILED(plInitialize(PlServiceType_User))) return 0;
    int n = 0;
    for (const auto t : types) {
        PlFontData f;
        if (n < room && R_SUCCEEDED(plGetSharedFontByType(&f, t))) out[n++] = {f.address, f.size};
    }
    return n;                                   // stays open: the fonts are used in place
}
#endif

// ---- touch ---------------------------------------------------------------------------
struct settings_file {                                          // someone else may write it: the launcher, the PC
    std::string path;
    time_t seen = 0;
    bool changed()
    {
        struct stat st;
        const time_t t = stat(path.c_str(), &st) ? 0 : st.st_mtime;
        const bool other = t != seen;
        seen = t;
        return other;
    }
};
static settings_file s_touch_file, s_pads_file;
static void load()
{
    nx_touch_config c;
    const int found = nx_touch_load(&c, s_touch_file.path.c_str());
    nx_touch_start(&c);
    fprintf(stderr, "[switch-touch] mode=%d hide=%d reappear=%d/%ds shortcut=%d %s edit=%d (%s)\n", c.mode, c.hide_on_pad, c.reappear,
            c.reappear_seconds, c.shortcut, c.analog ? "analog" : "dpad", c.edit, found ? "touch.conf" : "defaults");
}
static void save(u64 now)
{
    // Written once the player has stopped changing it: not at every step of a drag.
    static u64 due;
    if (nx_touch_changed()) due = now + 700000000;
    if (!due || now < due) return;
    due = 0;
    nx_touch_config c = *nx_touch_current();
    c.edit = 0;                                                 // arranging is for this session only
    const int ok = nx_touch_save(&c, s_touch_file.path.c_str());
    s_touch_file.changed();
    fprintf(stderr, "[switch-touch] saved mode=%d edit=%d: %s\n", c.mode, nx_touch_current()->edit, ok ? "ok" : "FAILED");
}
// Two quick taps with two fingers away from the controls: the performance panel, as on Android.
static void two_finger_taps(const nx_touch_input& in, const nx_touch_output& out)
{
    static bool possible, down;
    static int most;
    static u64 began, first;
    static nx_finger start[2];
    if (in.fingers && !down) { down = true; possible = perf_overlay_gesture() && !nx_touch_current()->edit; most = 0; began = in.ms; }
    if (in.fingers > most) {
        if (in.fingers > 2 || in.ms - began > 120) possible = false;
        else for (int i = most; i < in.fingers; ++i) start[i] = in.finger[i];
        most = in.fingers;
    }
    if (out.buttons || out.lx != 128 || out.ly != 128) possible = false;
    for (int i = 0; i < in.fingers && possible; ++i) {
        bool near = false;
        for (int k = 0; k < most; ++k) near |= hypotf(in.finger[i].x - start[k].x, in.finger[i].y - start[k].y) < 40;
        possible = near;
    }
    if (in.fingers || !down) return;
    down = false;
    const bool tap = possible && most == 2 && in.ms - began <= 300;
    if (tap && first && began - first <= 350) { first = 0; fprintf(stderr, "[switch-touch] performance panel: %d\n", perf_overlay_toggle()); }
    else first = tap ? in.ms : 0;
}

// ---- controllers ---------------------------------------------------------------------
extern "C" void ps3_host_quit(const char* why);                 // cellSysutil.c
extern "C" volatile unsigned nx_stage_steps;                    // bench/rsx_count_backend.c
enum : unsigned { SELECT = 1u << 0, START = 1u << 3 };
static void load_pads()
{
    const int found = pad_load(&s_config, s_pads_file.path.c_str());
    fprintf(stderr, "[switch-pads] settings: %s\n", found ? "controls.conf" : "defaults");
}
static void save_pads(u64 now, bool changed, bool at_once)
{
    static u64 due;
    if (changed) due = now + 700000000;
    if (!due || (now < due && !at_once)) return;
    due = 0;
    const int ok = pad_save(&s_config, s_pads_file.path.c_str());
    int style, touch;
    glyph_get_prefs(&style, &touch);
    glyph_set_prefs(style, touch, 1);
    s_pads_file.changed();
    fprintf(stderr, "[switch-pads] saved: %s\n", ok ? "ok" : "FAILED");
}
// What the icons of the game follow: the controller that plays, its table, and the screen.
// NX_NO_TOUCH=1: the screen is not read, so that a finger on it does nothing (recordings).
static bool ignore_touch() { static const char* e = getenv("NX_NO_TOUCH"); static const bool no = e && *e == '1'; return no; }
static bool s_lite;                                             // the handheld controls have a one-piece d-pad
static void icons(const pad_view* v, bool moved, const nx_touch_output* touch, u64 now)
{
    static struct { int kind, printed; pad_profile p; } was = {-1, 0, {}};
    const u64 ms = now / 1000000;
    if (!v) {
        if (was.kind >= 0) { was.kind = -1; glyph_pad_gone(0); }
    } else {
        int style;
        glyph_get_prefs(&style, nullptr);
        const int printed = style == GSTYLE_AUTO || style == GSTYLE_SWITCH;
        const pad_profile& p = s_config.kind[v->kind];
        if (was.kind != v->kind || was.printed != printed || memcmp(&was.p, &p, sizeof p)) {
            glyph_map map;
            const int body = glyph_map_of_profile(&p, v->kind, printed, map);
            glyph_set_map(&map, body);
            if (was.kind != v->kind) glyph_pad_connected(0, glyph_set_of_kind(v->kind, s_lite), ms);
            was.kind = v->kind; was.printed = printed; was.p = p;
        }
        glyph_input(0, v->raw.buttons, moved, ms);
    }
    if (touch) glyph_input(GSRC_TOUCH, touch->buttons, touch->lx != 128 || touch->ly != 128, ms);
}
struct held { unsigned buttons = 0, lx = 128, ly = 128; bool moved = false; };

// ---- a USB keyboard ------------------------------------------------------------------
// The keys of the PC (cellPad.c). Here it plays beside the controllers: the handheld ones
// never go away. Read on every pass, because the game's menu switches it at any time.
static unsigned keyboard()
{
    static const struct { u8 key; u16 button; } map[] = {
        {HidKeyboardKey_UpArrow, 0x10},  {HidKeyboardKey_RightArrow, 0x20}, {HidKeyboardKey_DownArrow, 0x40}, {HidKeyboardKey_LeftArrow, 0x80},
        {HidKeyboardKey_Z, 0x4000},      {HidKeyboardKey_X, 0x2000},        {HidKeyboardKey_A, 0x8000},       {HidKeyboardKey_S, 0x1000},
        {HidKeyboardKey_Q, 0x400},       {HidKeyboardKey_W, 0x800},         {HidKeyboardKey_D1, 0x100},       {HidKeyboardKey_D2, 0x200},
        {HidKeyboardKey_Return, START},  {HidKeyboardKey_Tab, SELECT}};
    HidKeyboardState k = {};
    static bool escape;
    if (!hidGetKeyboardStates(&k, 1) || !(k.keys[0] | k.keys[1]) || getenv("PAD_NO_KEYBOARD")) { escape = false; return 0; }
    const bool esc = hidKeyboardStateGetKey(&k, HidKeyboardKey_Escape);
    if (esc && !escape && !pad_menu_is_open()) quick_menu_toggle();
    escape = esc;
    unsigned out = 0;
    for (const auto& m : map) if (hidKeyboardStateGetKey(&k, (HidKeyboardKey)m.key)) out |= m.button;
    static bool said;
    if (out && !said) { said = true; fprintf(stderr, "[switch-input] a keyboard plays\n"); }
    return out;
}
// Everything of the controllers: who plays, its table, and the options on top of the game.
static held controllers(bool focus, const nx_finger* finger, int fingers, bool docked, unsigned keys, u64 now, int* pulse)
{
    static constexpr u64 SHORT = 120000000;
    static u64 stage_seen, press_until, try_at;
    static int tries;                                           // left to pause a stage that is running
    static unsigned stage;
    static bool let_go;                                         // what closed the options is not also the game's
    static unsigned n;
    const u64 ms = now / 1000000;
    held out;
    if (n++ % 256 == 0 && s_pads_file.changed()) load_pads();
    if (nx_stage_steps != stage) { stage = nx_stage_steps; stage_seen = now; }
    const int did = nx_pads_read(&s_pads, s_config.pair, ms);
    // A paused stage takes no steps. So Start is given only while one is still running, and
    // never to a game that is already paused, whoever paused it.
    const auto pause = [&](u64 after) { tries = 3; try_at = now + after; };
    if (did & NX_PADS_LOST && s_config.pause_on_loss && !pad_menu_is_open()) pause(0);
    if (tries && now >= try_at) {
        if (stage_seen && now - stage_seen < 100000000) { press_until = now + SHORT; --tries; try_at = now + 1000000000; }
        else tries = 0;
    }
    if (did & NX_PADS_LOST && s_pads.active < 0) pad_menu_notice(pad_text[T_LOST], ms + 4000);
    else if (did & NX_PADS_NEW) pad_menu_notice(pad_text[T_KIND + s_pads.pad[s_pads.active].kind], ms + 2000);
    const pad_view* v = s_pads.active >= 0 ? &s_pads.pad[s_pads.active] : nullptr;
    nx_motion_read(&s_pads, v && s_config.kind[v->kind].vertical, focus, ms);
    if (!focus) return out;

    pad_out mapped = {0, 128, 128, 0, 0};
    if (v) {
        pad_raw raw = v->raw;
        pad_turn(&s_config.kind[v->kind], v->kind, &raw);
        pad_apply(&s_config.kind[v->kind], &raw, &mapped);
    }
    // The quick menu: + and -, the HUD button of the touch controls, or Esc.
    static bool shortcut;                                       // it closed the options: not a new one until let go
    shortcut = mapped.menu && (shortcut || pad_menu_is_open());
    if (nx_touch_wants_menu() && !pad_menu_is_open()) quick_menu_toggle();
    unsigned held_keys = v ? pad_menu_keys(&s_config, v) : 0;
    held_keys |= keys | (mapped.buttons & START);
    const int chosen = pad_menu_is_open() ? QM_NONE : quick_menu_update(held_keys, mapped.menu && !shortcut, nx_stage_steps, ms);
    nx_quick_menu(finger, fingers, docked, perf_overlay_enabled());
    if (chosen) fprintf(stderr, "[switch-menu] chosen: %d\n", chosen);
    if (chosen == QM_OVERLAY) perf_overlay_toggle();
    if (chosen == QM_TOUCH) nx_touch_open();
    if (chosen == QM_LAUNCHER) ps3_host_quit("back to the launcher");
    bool open = nx_touch_wants_pads() || chosen == QM_CONTROLLERS;
    if (open && !pad_menu_is_open()) { pause(250000000); pad_menu_open(); fprintf(stderr, "[switch-pads] options opened\n"); }
    if (pad_menu_is_open()) {
        pad_menu_input in = {s_pads.pad, s_pads.count, s_pads.active, finger, fingers, docked, ms};
        const int r = pad_menu_update(&s_config, &in);
        if (r & PAD_MENU_PULSE) *pulse = s_config.kind[v ? v->kind : 0].vibration;
        save_pads(now, r & PAD_MENU_CHANGED, r & PAD_MENU_CLOSED);
        if (r & PAD_MENU_CLOSED) { let_go = true; fprintf(stderr, "[switch-pads] options closed\n"); }
    } else {
        save_pads(now, false, false);
        if (let_go && !mapped.buttons && !mapped.moved && !mapped.menu) let_go = false;
        if (!let_go && !quick_menu_blocks()) {
            out.buttons = mapped.buttons; out.lx = mapped.lx; out.ly = mapped.ly; out.moved = mapped.moved;
        }
    }
    pad_menu_tick(ms);
    if (now < press_until || quick_menu_pressing()) out.buttons |= START;
    return out;
}

void nx_input_start(const char* folder, bool play)
{
    s_play = play;
    s_touch = play || getenv("NX_TOUCH");                       // NX_TOUCH: drawn during a recording, to measure it
    s_touch_file.path = std::string(folder) + "/touch.conf";
    s_pads_file.path = std::string(folder) + "/controls.conf";
    if (play) { nx_pads_start(); hidInitializeKeyboard(); } else padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    pad_defaults(&s_config);
    glyph_init((std::string(folder) + "/glyphs.conf").c_str(), GSRC_TOUCH);
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysProductModel model = SetSysProductModel_Invalid;
        s_lite = R_SUCCEEDED(setsysGetProductModel(&model)) && model == SetSysProductModel_Hoag;
        setsysExit();
    }
    if (const char* overlay = getenv("SONIC4_L10N_PATCH")) {    // <language>.glyphs beside <language>.s4lp
        std::string path = overlay;
        if (path.size() > 5) glyph_prompts_load((path.substr(0, path.size() - 5) + ".glyphs").c_str());
    }
    hidInitializeTouchScreen();
    s_touch_file.changed();
    load();
}

void nx_input_update(void)
{
    static bool was_focus = true;
    static unsigned n;
    const u64 now = nx_now_ns();
    const bool focus = appletGetFocusState() == AppletFocusState_InFocus;
    const bool docked = appletGetOperationMode() != AppletOperationMode_Handheld;
    int pulse = 0;
    nx_touch_input in = {};
    held pad;
    unsigned sent = 0, sent_x = 128, sent_y = 128;
    if (s_touch) {
        HidTouchScreenState t = {};
        if (!ignore_touch() && hidGetTouchScreenStates(&t, 1))
            for (int i = 0; i < t.count && in.fingers < 16; ++i) in.finger[in.fingers++] = {t.touches[i].finger_id, (float)t.touches[i].x, (float)t.touches[i].y};
    }
    {
        std::lock_guard<std::mutex> hold(s_dev_lock);
        if (now < s_key.until) { sent = s_key.buttons; sent_x = s_key.x; sent_y = s_key.y; }
        if (now < s_fingers.until) {
            const float t = (float)(now - s_fingers.from) / (float)(s_fingers.until - s_fingers.from);
            for (int i = 0; i < s_fingers.fingers && in.fingers < 16; ++i) {
                const float* p = s_fingers.path[i];
                in.finger[in.fingers++] = {0x80000000u + s_fingers.serial * 16 + (unsigned)i, p[0] + (p[2] - p[0]) * t, p[1] + (p[3] - p[1]) * t};
            }
        }
    }
    if (!focus || docked) in.fingers = 0;
    unsigned keys = s_play && focus ? keyboard() : 0;
    if (s_play) pad = controllers(focus, in.finger, in.fingers, docked, keys, now, &pulse);
    // What closes a menu with a key still down is not also the game's.
    static bool keys_wait;
    if (pad_menu_is_open() || quick_menu_blocks()) keys_wait = true; else if (!keys) keys_wait = false;
    if (keys_wait) keys = 0;
    unsigned buttons = pad.buttons | sent | keys, lx = pad.lx, ly = pad.ly;
    if (keys & 0xa0) lx = keys & 0x80 ? 0 : 255;
    if (keys & 0x50) ly = keys & 0x10 ? 0 : 255;
    if (sent_x != 128) lx = sent_x;
    if (sent_y != 128) ly = sent_y;
    nx_touch_output out = {0, 128, 128, 0, 0};
    const nx_touch_output* touched = nullptr;
    if (s_touch) {
        if (focus && (!was_focus || n % 256 == 0) && s_touch_file.changed()) load();     // the launcher or the PC wrote it
        ++n;
        in.available = focus && !docked && !pad_menu_is_open() && !quick_menu_is_open() && !ignore_touch();
        if (!in.available) in.fingers = 0;
        // Minus alone is the shortcut of the touch controls; with Plus it opens the options.
        in.pad_buttons = (buttons & (SELECT | START)) == (SELECT | START) ? buttons & ~SELECT : buttons;
        in.pad_moved = pad.moved || lx != 128 || ly != 128; in.ms = now / 1000000;
        in.shoulders = glyph_shoulders_wanted();
        out = nx_touch_update(&in);
        two_finger_taps(in, out);
        touched = &out;
        save(now);
        if (out.swallow_pad) { buttons = 0; lx = ly = 128; }
    }
    if (s_play && focus) icons(s_pads.active >= 0 ? &s_pads.pad[s_pads.active] : nullptr, pad.moved, touched, now);
    if (s_play && focus) glyph_input(GSRC_KEYBOARD, keys, 0, now / 1000000);
    buttons |= out.buttons;
    if (out.lx != 128 || out.ly != 128) { lx = out.lx; ly = out.ly; }
    s_state = focus ? (buttons & 0xffff) | (u64)lx << 16 | (u64)ly << 24 : REST;
    if (focus) press_latch_set(&s_presses, buttons & 0xffff, now / 1000000); else press_latch_clear(&s_presses);
    static u64 told = REST;
    static const bool trace = getenv("NX_INPUT_LOG");
    if (trace && s_state != told) { told = s_state; fprintf(stderr, "[switch-input] buttons=%04x stick=%u,%u\n", (unsigned)told & 0xffff, (unsigned)(told >> 16) & 255, (unsigned)(told >> 24)); }
    vibrate(pulse ? pulse : out.pulse, focus, now);
    if (trace) {                                                // what all of this costs
        static u64 spent, most; static unsigned times;
        const u64 took = nx_now_ns() - now;
        spent += took; if (took > most) most = took;
        if (++times == 2500) { fprintf(stderr, "[switch-input] update: %.1f us on average, %.1f at most\n", (double)spent / times / 1000, (double)most / 1000); spent = most = times = 0; }
    }
    was_focus = focus;
}

extern "C" void ps3_touch_pad_state(uint16_t* buttons, uint8_t* lx, uint8_t* ly, int* active)
{
    const u64 now = (s_state & ~0xffffull) | press_latch_get(&s_presses, nx_now_ns() / 1000000);
    const bool on = s_play || now != REST;                      // in a recording only what the PC sends
    if (buttons) *buttons = on ? (uint16_t)now : 0;
    if (lx) *lx = on ? (uint8_t)(now >> 16) : 128;
    if (ly) *ly = on ? (uint8_t)(now >> 24) : 128;
    if (active) *active = on;
}
