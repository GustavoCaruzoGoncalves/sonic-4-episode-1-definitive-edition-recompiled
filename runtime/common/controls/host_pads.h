/* The player's own table of the controller on a PC and on Android: included by glyph_pads.h,
 * after cellPad.c read the devices. On the Switch nx_input.cpp does this for each kind of
 * controller; here every controller is "other", its buttons named by where they are on a
 * Nintendo one (B is the lower one). Without the file, or with the usual settings, nothing
 * that was read is touched. */
#include "pad_map.h"
#include "glyph_pad_map.h"
#include <sys/stat.h>

static struct { pad_profile p; char path[1024]; int on, lost, menu; long long stamp; uint64_t look, again; } s_own;

static void own_pads_load(uint64_t now)
{
    if (!s_own.path[0]) {
        const char* icons = getenv("SONIC4_GLYPHS_CONF");       /* controls.conf lies beside it */
        size_t n = icons ? strlen(icons) : 0;
        while (n && icons[n - 1] != '/' && icons[n - 1] != '\\') n--;
        if (!icons || n + sizeof "controls.conf" > sizeof s_own.path) return;
        memcpy(s_own.path, icons, n);
        strcpy(s_own.path + n, "controls.conf");
    }
    if (now < s_own.look) return;
    s_own.look = now + 500;
    struct stat st;
    const long long stamp = stat(s_own.path, &st) ? -1 : (long long)st.st_mtime * 1000003 + (long long)st.st_size;
    /* The time has whole seconds: what is written again within one is seen by reading on for a while. */
    if (stamp != s_own.stamp) s_own.again = now + 2500;
    else if (now >= s_own.again) return;
    s_own.stamp = stamp;
    pad_config c;
    pad_profile usual, was = s_own.p;
    pad_load(&c, s_own.path);
    pad_profile_defaults(&usual, PAD_OTHER);
    s_own.p = c.kind[PAD_OTHER];
    s_own.lost = c.pause_on_loss;
    s_pad_vibration = s_own.p.vibration;
    usual.vibration = s_own.p.vibration;
    const int on = memcmp(&usual, &s_own.p, sizeof usual) != 0;
    if (on == s_own.on && !memcmp(&was, &s_own.p, sizeof was)) return;
    s_own.on = on;
#if PAD_BACKEND_XINPUT
    s_pad_stick_dead = on ? 0 : 7849;
#endif
    glyph_map icons;
    if (on) glyph_map_of_profile(&s_own.p, PAD_OTHER, 0, icons);
    glyph_set_map(on ? &icons : NULL, -1);
    fprintf(stderr, "[cellPad] controls.conf: %s\n", on ? "the player's own table" : "the usual buttons");
}

/* One controller, as it was read, turned into what the game gets. */
static void own_pads_apply(const pad_profile* p, PadHostState* h)
{
    /* CELL_PAD_CTRL_* bit to PAD_*: SELECT L3 R3 START UP RIGHT DOWN LEFT | L2 R2 L1 R1 TRIANGLE CIRCLE CROSS SQUARE */
    static const uint8_t place[16] = { PAD_MINUS, PAD_L3, PAD_R3, PAD_PLUS, PAD_UP, PAD_RIGHT, PAD_DOWN, PAD_LEFT,
                                       PAD_ZL, PAD_ZR, PAD_L, PAD_R, PAD_X, PAD_A, PAD_B, PAD_Y };
    const int stick[4] = { h->analog_lx - 128, 128 - h->analog_ly, h->analog_rx - 128, 128 - h->analog_ry };
    pad_raw raw = { 0, { stick[0] * 256, stick[2] * 256 }, { stick[1] * 256, stick[3] * 256 } };
    pad_out out;
    for (int b = 0; b < 16; b++) if (h->buttons & 1u << b) raw.buttons |= PAD_BIT(place[b]);
    pad_apply(p, &raw, &out);
    s_own.menu |= out.menu;
    const unsigned was = h->buttons, now = out.buttons;
    h->buttons = (u16)now;
    h->analog_lx = out.lx; h->analog_ly = out.ly;
    /* A trigger that still is one keeps how far it is pressed. */
    const int half_l = h->trigger_l2, half_r = h->trigger_r2;
    h->trigger_l2 = !(now & CELL_PAD_CTRL_L2) ? 0 : was & CELL_PAD_CTRL_L2 ? half_l : 255;
    h->trigger_r2 = !(now & CELL_PAD_CTRL_R2) ? 0 : was & CELL_PAD_CTRL_R2 ? half_r : 255;
    h->press_up       = now & CELL_PAD_CTRL_UP       ? 255 : 0;
    h->press_down     = now & CELL_PAD_CTRL_DOWN     ? 255 : 0;
    h->press_left     = now & CELL_PAD_CTRL_LEFT     ? 255 : 0;
    h->press_right    = now & CELL_PAD_CTRL_RIGHT    ? 255 : 0;
    h->press_triangle = now & CELL_PAD_CTRL_TRIANGLE ? 255 : 0;
    h->press_circle   = now & CELL_PAD_CTRL_CIRCLE   ? 255 : 0;
    h->press_cross    = now & CELL_PAD_CTRL_CROSS    ? 255 : 0;
    h->press_square   = now & CELL_PAD_CTRL_SQUARE   ? 255 : 0;
    h->press_l1       = now & CELL_PAD_CTRL_L1       ? 255 : 0;
    h->press_r1       = now & CELL_PAD_CTRL_R1       ? 255 : 0;
}

static void own_pads(uint64_t now)
{
    own_pads_load(now);
    s_own.menu = 0;
    if (s_own.on)
        for (int i = 0; i < PAD_MAX_HOST_PORTS; i++) if (s_host_state[i].connected) own_pads_apply(&s_own.p, &s_host_state[i]);
}

/* The controller being played with went away: the stage is paused, unless the player said no.
 * A paused stage takes no steps, so Start never goes to a game that is already paused. */
extern volatile unsigned sonic4_stage_steps;            /* ultrawide/guest_hooks.cpp */
static void own_pads_lost(uint64_t now)
{
    static unsigned steps;
    static uint64_t stepped, start_until;
    static int had;
    if (sonic4_stage_steps != steps) { steps = sonic4_stage_steps; stepped = now; }
    int have = 0;
    for (int i = 0; i < PAD_MAX_HOST_PORTS; i++) have |= s_glyph_on[i];
    if (had && !have && s_own.lost && stepped && now - stepped < 100) start_until = now + 120;
    had = have;
    if (have || now >= start_until) return;
    PadHostState* h = &s_host_state[pad_host(0)];
    if (!h->connected) { h->connected = 1; h->analog_lx = h->analog_ly = h->analog_rx = h->analog_ry = 128; }
    h->buttons |= CELL_PAD_CTRL_START;
}

#include "quick_menu_pads.h"    /* runtime/common/quick_menu */
