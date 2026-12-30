#include "nx_touch.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SELECT = 1 << 0, L3 = 1 << 1, R3 = 1 << 2, START = 1 << 3, UP = 1 << 4, RIGHT = 1 << 5, DOWN = 1 << 6, LEFT = 1 << 7,
       L1 = 1 << 10, R1 = 1 << 11,
       TRIANGLE = 1 << 12, CIRCLE = 1 << 13, CROSS = 1 << 14, SQUARE = 1 << 15 };
#define W 1280.0f
#define H 720.0f
#define HOLD_MS 600u            /* shortcut: on or off */
#define LONG_MS 500u            /* HUD button: arrange the controls */
#define MAX_SPRITES 192
enum { HUD = 100, PANEL };      /* what a finger holds, besides a control */

static const char* const NAME[NX_TOUCH_CONTROLS] = { "dpad", "analog", "jump", "action", "b", "pause", "super", "l1", "r1" };
static const unsigned BUTTON[NX_TOUCH_CONTROLS] = { 0, 0, CROSS, SQUARE, CIRCLE, START, TRIANGLE, L1, R1 };
static const char* const MODE[] = { "auto", "always", "off", NULL };
static const char* const REAPPEAR[] = { "touch", "time", "manual", NULL };
static const char* const SHORTCUT[] = { "minus", "l3r3", "minus_r3", "none", NULL };
static const unsigned COMBO[] = { SELECT, L3 | R3, SELECT | R3, 0 };

static nx_touch_config s_c;
static struct {
    struct { int used; uint32_t id; int control; float x, y, from_x, from_y; } finger[16];   /* control -1: this touch does nothing */
    int hidden, changed, combo_done;
    uint64_t pad_ms, combo_ms;
    int combo_held, ignore_pad, tapped;     /* the shortcut itself is not "using the controller" */
    float base_x, base_y;           /* floating stick: where the finger came down */
    float pinch, pinch_scale; int pinched;
    int shoulders;                  /* the screen of the game has a use for L1/R1 */
    unsigned was;                   /* buttons of the last update, for the vibration */
    int panel, widget, one, swallow, held_done, wants_pads, wants_menu;      /* options: open, what the finger is on, the control chosen */
    uint64_t hud_ms;
} s;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static nx_touch_sprite s_list[MAX_SPRITES];
static int s_count;

static float clampf(float v, float lo, float hi) { return !(v >= lo) ? lo : v > hi ? hi : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- settings ----------------------------------------------------------------------*/
void nx_touch_defaults(nx_touch_config* c)
{
    static const nx_touch_control at[NX_TOUCH_CONTROLS] = {
        {0.14f, 0.72f, 1.0f, 255, 1}, {0.14f, 0.72f, 1.0f, 255, 1}, {0.88f, 0.72f, 1.0f, 255, 1}, {0.79f, 0.84f, 1.0f, 255, 1},
        {0.96f, 0.57f, 1.0f, 255, 1}, {0.95f, 0.12f, 0.8f, 255, 1}, {0.79f, 0.48f, 0.9f, 255, 1},
        {0.14f, 0.34f, 0.9f, 255, 1}, {0.88f, 0.34f, 0.9f, 255, 1} };
    memset(c, 0, sizeof *c);
    c->hide_on_pad = 1; c->reappear_seconds = 5; c->dead_zone = 18; c->opacity = 200; c->haptic = 0; c->haptic_strength = 40;
    memcpy(c->control, at, sizeof at);
}

static int word(const char* const* list, const char* v, int now)
{
    for (int i = 0; list[i]; ++i) if (!strcmp(list[i], v)) return i;
    return now;
}

int nx_touch_load(nx_touch_config* c, const char* path)
{
    char line[256];
    FILE* f = fopen(path, "r");
    nx_touch_defaults(c);
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char* v = strchr(line, '=');
        if (line[0] == '#' || !v) continue;
        *v++ = 0;
        const int n = atoi(v);
        if (!strcmp(line, "mode")) c->mode = word(MODE, v, c->mode);
        else if (!strcmp(line, "hide_on_pad")) c->hide_on_pad = n != 0;
        else if (!strcmp(line, "reappear")) c->reappear = word(REAPPEAR, v, c->reappear);
        else if (!strcmp(line, "reappear_seconds")) c->reappear_seconds = clampi(n, 1, 60);
        else if (!strcmp(line, "shortcut")) c->shortcut = word(SHORTCUT, v, c->shortcut);
        else if (!strcmp(line, "layout")) c->analog = !strcmp(v, "analog");
        else if (!strcmp(line, "stick")) c->floating = !strcmp(v, "floating");
        else if (!strcmp(line, "dead_zone")) c->dead_zone = clampi(n, 0, 60);
        else if (!strcmp(line, "opacity")) c->opacity = clampi(n, 0, 255);
        else if (!strcmp(line, "haptic")) c->haptic = n != 0;
        else if (!strcmp(line, "haptic_strength")) c->haptic_strength = clampi(n, 0, 100);
        else if (!strcmp(line, "edit")) c->edit = n != 0;
        else for (int i = 0; i < NX_TOUCH_CONTROLS; ++i) if (!strcmp(line, NAME[i])) {
            nx_touch_control k = c->control[i];
            if (sscanf(v, "%f %f %f %d %d", &k.x, &k.y, &k.scale, &k.opacity, &k.visible) != 5) break;
            k.x = clampf(k.x, 0, 1); k.y = clampf(k.y, 0, 1); k.scale = clampf(k.scale, 0.25f, 3.0f);
            k.opacity = clampi(k.opacity, 0, 255); k.visible = k.visible != 0;
            c->control[i] = k;
        }
    }
    fclose(f);
    /* Off with no shortcut could not be undone in the game. */
    if (c->mode == NX_TOUCH_OFF && c->shortcut == NX_TOUCH_NONE) c->shortcut = NX_TOUCH_MINUS;
    return 1;
}

int nx_touch_save(const nx_touch_config* c, const char* path)
{
    char part[512];
    if (snprintf(part, sizeof part, "%s.part", path) >= (int)sizeof part) return 0;
    FILE* f = fopen(part, "w");
    if (!f) return 0;
    fprintf(f, "mode=%s\nhide_on_pad=%d\nreappear=%s\nreappear_seconds=%d\nshortcut=%s\nlayout=%s\nstick=%s\ndead_zone=%d\nopacity=%d\nhaptic=%d\nhaptic_strength=%d\nedit=%d\n",
            MODE[c->mode], c->hide_on_pad, REAPPEAR[c->reappear], c->reappear_seconds, SHORTCUT[c->shortcut], c->analog ? "analog" : "dpad",
            c->floating ? "floating" : "fixed", c->dead_zone, c->opacity, c->haptic, c->haptic_strength, c->edit);
    for (int i = 0; i < NX_TOUCH_CONTROLS; ++i)
        fprintf(f, "%s=%.4f %.4f %.3f %d %d\n", NAME[i], c->control[i].x, c->control[i].y, c->control[i].scale, c->control[i].opacity, c->control[i].visible);
    const int bad = ferror(f);
    if (fclose(f) || bad) { remove(part); return 0; }
    return rename(part, path) == 0;
}

/* ---- places, as in the Android elements ---------------------------------------------*/
static int stick_like(int i) { return i == NX_TOUCH_DPAD || i == NX_TOUCH_ANALOG; }
static int shoulder(int i) { return i == NX_TOUCH_L1 || i == NX_TOUCH_R1; }
static int shown(int i) { return s_c.control[i].visible && (!shoulder(i) || s.shoulders || s_c.edit) && (!stick_like(i) || i == (s_c.analog ? NX_TOUCH_ANALOG : NX_TOUCH_DPAD)); }
static float radius(int i) { return H * (stick_like(i) ? 0.16f : 0.095f) * s_c.control[i].scale; }
static float reach(int i) { return radius(i) * (i == NX_TOUCH_DPAD ? 1.15f : 1.25f); }
static void centre(int i, float* x, float* y)
{
    const float r = reach(i), mx = fminf(0.5f, r / W), my = fminf(0.5f, r / H);
    *x = clampf(s_c.control[i].x, mx, 1 - mx) * W;
    *y = clampf(s_c.control[i].y, my, 1 - my) * H;
}
static int hit(int i, float x, float y)
{
    float cx, cy;
    centre(i, &cx, &cy);
    const float r = reach(i), dx = x - cx, dy = y - cy;
    return stick_like(i) ? dx * dx + dy * dy <= r * r : fabsf(dx) <= r && fabsf(dy) <= r;
}
static int control_at(float x, float y)
{
    for (int i = 0; i < NX_TOUCH_CONTROLS; ++i) if (shown(i) && hit(i, x, y)) return i;
    /* A floating stick starts anywhere in the left half that nothing else uses. */
    if (s_c.floating && !s_c.edit && x < W * 0.45f && y > H * 0.25f)
        for (int i = 0; i <= NX_TOUCH_ANALOG; ++i) if (shown(i)) return i;
    return -1;
}

/* ---- update ------------------------------------------------------------------------*/
void nx_touch_start(const nx_touch_config* c)
{
    pthread_mutex_lock(&s_lock);
    s_c = *c;
    memset(&s, 0, sizeof s);
    s_count = 0;
    pthread_mutex_unlock(&s_lock);
}
const nx_touch_config* nx_touch_current(void) { return &s_c; }
int nx_touch_wants_menu(void) { const int w = s.wants_menu; s.wants_menu = 0; return w; }
void nx_touch_open(void)
{
    pthread_mutex_lock(&s_lock);
    if (s_c.mode == NX_TOUCH_OFF) { s_c.mode = NX_TOUCH_AUTO; s.changed = 1; }
    s.hidden = 0; s.panel = 1;
    pthread_mutex_unlock(&s_lock);
}
int nx_touch_wants_pads(void) { const int w = s.wants_pads; s.wants_pads = 0; return w; }
int nx_touch_changed(void) { const int c = s.changed; s.changed = 0; return c; }

static void put(int image, float x, float y, float w, float h, int r, int g, int b, int a)
{
    if (s_count < MAX_SPRITES && a > 0)
        s_list[s_count++] = (nx_touch_sprite){ x, y, w, h, (uint8_t)image, (uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)clampi(a, 0, 255), 0, 0, 0, 0 };
}

static void shortcut(const nx_touch_input* in)
{
    const unsigned combo = COMBO[s_c.shortcut];
    const int held = combo && (in->pad_buttons & combo) == combo;
    if (held && !s.combo_held) s.combo_ms = in->ms;
    s.combo_held = held;
    /* Part of the shortcut, or what is still held after it, is not yet use of the
     * controller. Let go too early to be the shortcut, it was. */
    s.tapped = 0;
    if (in->pad_buttons && !(in->pad_buttons & ~combo)) s.ignore_pad = 1;
    else if (!in->pad_buttons) { s.tapped = s.ignore_pad && !s.combo_done; s.ignore_pad = 0; s.combo_done = 0; }
    else if (!s.combo_done) s.ignore_pad = 0;
    if (!held) return;
    const uint64_t t = in->ms - s.combo_ms;
    if (!s.combo_done && t >= HOLD_MS) {
        s.combo_done = 1;
        if (s_c.edit) s_c.edit = 0;
        else if (s_c.mode == NX_TOUCH_OFF || s.hidden) { if (s_c.mode == NX_TOUCH_OFF) s_c.mode = NX_TOUCH_AUTO; s.hidden = 0; }
        else s_c.mode = NX_TOUCH_OFF;
        s.changed = 1;
    }
}

/* ---- HUD button and options: Android's button and TouchControlsSettingsActivity ------*/
static nx_touch_label s_label[NX_L_ROOM];
void nx_touch_labels(const nx_touch_label labels[NX_L_ROOM])
{
    pthread_mutex_lock(&s_lock);
    memcpy(s_label, labels, sizeof s_label);
    pthread_mutex_unlock(&s_lock);
}
void nx_touch_picture(uint8_t* rg, const uint8_t* atlas)
{
    enum { ROW = NX_TOUCH_ATLAS_W * 2, U = NX_TOUCH_ICONS, HUDS = 2 * NX_TOUCH_HUD };
    for (int y = 0; y < U; ++y, atlas += U * 2) memcpy(rg + y * ROW, atlas, U * 2);
    for (int y = 0; y < 3 * NX_TOUCH_HUD; ++y, atlas += HUDS * 2) memcpy(rg + (NX_TOUCH_DISC + y) * ROW + U * 2, atlas, HUDS * 2);
}
static int s_hud_look;
void nx_touch_hud_look(int look)
{
    pthread_mutex_lock(&s_lock);
    s_hud_look = look;
    pthread_mutex_unlock(&s_lock);
}
enum { NOTHING, LAYOUT, ALL, ONE_LESS, ONE_MORE, ONE, EDIT, RESET, DONE, PADS };
typedef struct { float x, y, w, h; } area;
static const area HUD_AT = { 14, 40, 76, 76 }, PANEL_AT = { 320, 14, 640, 692 };
static const area AT[] = { {0, 0, 0, 0}, {350, 118, 580, 50}, {350, 208, 580, 44}, {350, 298, 290, 50}, {640, 298, 290, 50}, {350, 356, 580, 44},
                           {350, 416, 580, 50}, {350, 580, 280, 50}, {650, 580, 280, 50}, {350, 640, 580, 50} };
static int in_area(area a, float x, float y) { return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h; }
#define DEEP   0x090D1A
#define CARD   0x12192E
#define BORDER 0x222C4A
#define BLUE   0x1C5CEC
#define LIGHT  0x78AEFF
#define TEXT   0xF1F4FC
#define DIM    0xABB7D4

static void piece(float x, float y, float w, float h, unsigned rgb, int a, nx_touch_label p)
{
    if (s_count == MAX_SPRITES || w <= 0 || h <= 0) return;
    s_list[s_count++] = (nx_touch_sprite){ x + w / 2, y + h / 2, w, h, NX_TOUCH_PIECE, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, (uint8_t)a, p.u, p.v, p.w, p.h };
}
static void box(area b, float r, unsigned rgb, int a)
{
    enum { D = NX_TOUCH_DISC, U = NX_TOUCH_ICONS };
    const nx_touch_label solid = { U + D / 2 - 2, D / 2 - 2, 4, 4 };
    for (int i = 0; i < 4 && r > 0; ++i) {
        const int right = i & 1, low = i >> 1;
        piece(right ? b.x + b.w - r : b.x, low ? b.y + b.h - r : b.y, r, r, rgb, a, (nx_touch_label){ (uint16_t)(U + right * D / 2), (uint16_t)(low * D / 2), D / 2, D / 2 });
    }
    piece(b.x + r, b.y, b.w - 2 * r, b.h, rgb, a, solid);
    piece(b.x, b.y + r, r, b.h - 2 * r, rgb, a, solid);
    piece(b.x + b.w - r, b.y + r, r, b.h - 2 * r, rgb, a, solid);
}
static float text(int label, float x, float y, unsigned rgb)               /* y: middle */
{
    const nx_touch_label l = s_label[label];
    piece(x, roundf(y - l.h / 2.0f), l.w, l.h, rgb, 255, l);
    return x + l.w;
}
static void middle(int label, float x, float y, float scale, unsigned rgb, int a)
{
    const nx_touch_label l = s_label[label];
    piece(x - l.w * scale / 2, y - l.h * scale / 2, l.w * scale, l.h * scale, rgb, a, l);
}
/* L and R: a wide key, dark with a light edge as the drawn back button. */
static void key(int i, float x, float y, float r, int a)
{
    const float h = r * 0.62f, t = fmaxf(2, r * 0.06f);
    const area b = { x - r, y - h, 2 * r, 2 * h };
    box(b, h * 0.6f, 0xEEF4FF, a);
    box((area){ b.x + t, b.y + t, b.w - 2 * t, b.h - 2 * t }, h * 0.6f - t, 0x0C1322, a);
    middle(NX_L_L1 + i - NX_TOUCH_L1, x, y, r / 58, 0xFFFFFF, a);
}
static int name(int i) { return shoulder(i) ? NX_L_L1 + i - NX_TOUCH_L1 : NX_L_DPAD + i; }
static void centred(int label, area b, unsigned rgb) { text(label, roundf(b.x + (b.w - s_label[label].w) / 2), b.y + b.h / 2, rgb); }
static void percent(int label, int value, float y)
{
    char digits[16];
    float x = text(label, 350, y, DIM);
    snprintf(digits, sizeof digits, "%d", (value * 100 + 127) / 255);
    for (const char* d = digits; *d; ++d) x = text(NX_L_DIGIT + *d - '0', x - 2, y, DIM);
    text(label + 1, x - 2, y, DIM);
}
static void button(area b, int main) { box(b, 14, main ? LIGHT : BORDER, 255); box((area){ b.x + 1.5f, b.y + 1.5f, b.w - 3, b.h - 3 }, 12.5f, main ? BLUE : DEEP, 255); }
static void slider(area b, int value)
{
    const float x = b.x + 14, w = b.w - 28, y = b.y + b.h / 2, at = x + w * (float)value / 255.0f;
    box((area){ x, y - 3, w, 6 }, 3, BORDER, 255);
    box((area){ x, y - 3, at - x, 6 }, 3, LIGHT, 255);
    box((area){ at - 12, y - 12, 24, 24 }, 12, LIGHT, 255);
}
static void hud(void)
{
    enum { C = NX_TOUCH_HUD, FAINT = 90 };              /* never too faint to be found again */
    if (!s_label[NX_L_HUD].w || s.panel) return;
    int held = 0;
    for (int i = 0; i < 16; ++i) held |= s.finger[i].used && s.finger[i].control == HUD;
    const float size = HUD_AT.w * (held ? 0.94f : 1.0f), off = (HUD_AT.w - size) / 2;
    piece(HUD_AT.x + off, HUD_AT.y + off, size, size, s_c.edit ? 0xFFE664 : 0xFFFFFF, s_c.edit ? 255 : s_c.opacity < FAINT ? FAINT : s_c.opacity,
          (nx_touch_label){ (uint16_t)(NX_TOUCH_ICONS + (s_c.edit ? C : 0)), (uint16_t)(NX_TOUCH_DISC + s_hud_look * C), C, C });
}
static void panel(void)
{
    const int all = NX_L_ALL, one = NX_L_ONE;
    box((area){ 0, 0, W, H }, 0, 0, 110);
    box(PANEL_AT, 18, BORDER, 255);
    box((area){ PANEL_AT.x + 1.5f, PANEL_AT.y + 1.5f, PANEL_AT.w - 3, PANEL_AT.h - 3 }, 16.5f, CARD, 255);
    text(NX_L_TITLE, 350, 48, TEXT);
    text(NX_L_LAYOUT, 350, 98, DIM);
    button(AT[LAYOUT], 0); centred(s_c.analog ? NX_L_ANALOG : NX_L_DPAD, AT[LAYOUT], TEXT);
    percent(all, s_c.opacity, 192); slider(AT[ALL], s_c.opacity);
    percent(one, s_c.control[s.one].opacity, 278);
    const area pick = { AT[ONE_LESS].x, AT[ONE_LESS].y, AT[ONE_LESS].w * 2, AT[ONE_LESS].h };
    button(pick, 0); centred(name(s.one), pick, TEXT);
    text(NX_L_LESS, pick.x + 20, pick.y + pick.h / 2, LIGHT); text(NX_L_MORE, pick.x + pick.w - 20 - s_label[NX_L_MORE].w, pick.y + pick.h / 2, LIGHT);
    slider(AT[ONE], s_c.control[s.one].opacity);
    text(NX_L_EDIT, 350, AT[EDIT].y + AT[EDIT].h / 2, TEXT);
    box((area){ 866, AT[EDIT].y + 9, 64, 32 }, 16, s_c.edit ? BLUE : BORDER, 255);
    box((area){ s_c.edit ? 901 : 869, AT[EDIT].y + 12, 26, 26 }, 13, TEXT, 255);
    text(NX_L_HINT, 350, 470 + s_label[NX_L_HINT].h / 2.0f, DIM);
    button(AT[RESET], 0); centred(NX_L_RESET, AT[RESET], TEXT);
    if (s_label[NX_L_PADS].w) { button(AT[PADS], 0); centred(NX_L_PADS, AT[PADS], TEXT); }
    button(AT[DONE], 1); centred(NX_L_DONE, AT[DONE], TEXT);
}
static int grab(float x, float y, uint64_t ms)
{
    if (s.panel) {
        for (int i = 0; i < 16; ++i) if (s.finger[i].used && s.finger[i].control == PANEL) return -1;       /* one at a time */
        s.widget = NOTHING;
        for (int i = LAYOUT; i <= PADS; ++i) if (in_area(AT[i], x, y)) s.widget = i;
        return PANEL;
    }
    if (s_label[NX_L_HUD].w && in_area(HUD_AT, x, y)) { s.hud_ms = ms; s.held_done = 0; return HUD; }
    return control_at(x, y);
}
/* A finger still down: sliders follow it, and the HUD button counts the time. */
static void hold(uint64_t ms)
{
    for (int i = 0; i < 16; ++i) if (s.finger[i].used) {
        if (s.finger[i].control == HUD && !s.held_done && ms - s.hud_ms >= LONG_MS && in_area(HUD_AT, s.finger[i].x, s.finger[i].y)) {
            s.held_done = 1; s_c.edit = !s_c.edit; s.changed = 1;
        }
        if (s.finger[i].control != PANEL || (s.widget != ALL && s.widget != ONE)) continue;
        int* value = s.widget == ALL ? &s_c.opacity : &s_c.control[s.one].opacity;
        const int now = clampi((int)lroundf((s.finger[i].x - AT[s.widget].x - 14) / (AT[s.widget].w - 28) * 255), 0, 255);
        if (now != *value) { *value = now; s.changed = 1; }
    }
}
static void released(int what, float x, float y)
{
    if (what == HUD && !s.held_done && in_area(HUD_AT, x, y)) {
        if (s_c.edit) { s_c.edit = 0; s.changed = 1; } else s.wants_menu = 1;
    }
    if (what != PANEL || !s.panel || !in_area(AT[s.widget], x, y)) return;
    switch (s.widget) {
    case LAYOUT: s_c.analog = !s_c.analog; break;
    case ONE_LESS: s.one = (s.one + NX_TOUCH_CONTROLS - 1) % NX_TOUCH_CONTROLS; return;
    case ONE_MORE: s.one = (s.one + 1) % NX_TOUCH_CONTROLS; return;
    case EDIT: s_c.edit = !s_c.edit; break;
    case RESET: nx_touch_defaults(&s_c); break;
    case DONE: s.panel = 0; return;
    case PADS: s.panel = 0; s.wants_pads = 1; return;
    default: return;
    }
    s.changed = 1;
}

/* One finger moves a control, a second one on the same control resizes it. */
static void edit(void)
{
    int a = -1, b = -1;
    for (int i = 0; i < 16; ++i) if (s.finger[i].used && s.finger[i].control >= 0 && s.finger[i].control < HUD) {
        if (a < 0) a = i; else if (b < 0 && s.finger[i].control == s.finger[a].control) b = i;
    }
    if (a < 0) { s.pinched = 0; return; }
    nx_touch_control* k = &s_c.control[s.finger[a].control];
    if (b >= 0) {
        const float d = hypotf(s.finger[a].x - s.finger[b].x, s.finger[a].y - s.finger[b].y);
        if (!s.pinched) { s.pinched = 1; s.pinch = fmaxf(d, 1); s.pinch_scale = k->scale; }
        k->scale = clampf(s.pinch_scale * d / s.pinch, 0.25f, 3.0f);
    } else if (!s.pinched) {
        k->x = clampf(k->x + (s.finger[a].x - s.finger[a].from_x) / W, 0, 1);
        k->y = clampf(k->y + (s.finger[a].y - s.finger[a].from_y) / H, 0, 1);
    }
    for (int i = 0; i < 16; ++i) if (s.finger[i].used) {
        if (s.finger[i].x != s.finger[i].from_x || s.finger[i].y != s.finger[i].from_y) s.changed = 1;
        s.finger[i].from_x = s.finger[i].x; s.finger[i].from_y = s.finger[i].y;
    }
}

nx_touch_output nx_touch_update(const nx_touch_input* in)
{
    nx_touch_output out = { 0, 128, 128, 0, 0 };
    pthread_mutex_lock(&s_lock);
    shortcut(in);
    s.shoulders = in->shoulders;
    const int pad = ((in->pad_buttons || s.tapped) && !s.ignore_pad) || in->pad_moved;
    if (pad) s.pad_ms = in->ms;
    const int usable = in->available && s_c.mode != NX_TOUCH_OFF;
    /* A controller button closes the options, and is not also the game's. */
    if (s.panel && (in->pad_buttons || !usable)) { s.panel = 0; s.swallow = in->pad_buttons != 0; }
    if (!in->pad_buttons) s.swallow = 0;
    if (usable && pad && s_c.hide_on_pad && s_c.mode == NX_TOUCH_AUTO && !s_c.edit) s.hidden = 1;
    if (s.hidden && !pad && s_c.reappear == NX_TOUCH_ON_TIME && in->ms - s.pad_ms >= (uint64_t)s_c.reappear_seconds * 1000u) s.hidden = 0;

    /* Who is still down, and who is new. */
    int fresh = 0;
    for (int i = 0; i < 16; ++i) if (s.finger[i].used) {
        int k = 0;
        while (k < in->fingers && in->finger[k].id != s.finger[i].id) ++k;
        if (!usable || k == in->fingers) {
            s.finger[i].used = 0;
            if (usable && !s.hidden) released(s.finger[i].control, s.finger[i].x, s.finger[i].y);
            continue;
        }
        s.finger[i].x = in->finger[k].x; s.finger[i].y = in->finger[k].y;
        if (s.hidden) s.finger[i].control = -1;
    }
    if (usable) for (int k = 0; k < in->fingers && k < 16; ++k) {
        int known = 0, slot = -1;
        for (int i = 0; i < 16; ++i) { if (s.finger[i].used && s.finger[i].id == in->finger[k].id) known = 1; else if (!s.finger[i].used && slot < 0) slot = i; }
        if (known || slot < 0) continue;
        fresh = 1;
        s.finger[slot].used = 1; s.finger[slot].control = -1; s.finger[slot].id = in->finger[k].id;
        s.finger[slot].x = s.finger[slot].from_x = in->finger[k].x;
        s.finger[slot].y = s.finger[slot].from_y = in->finger[k].y;
        s.finger[slot].control = s.hidden ? -1 : grab(in->finger[k].x, in->finger[k].y, in->ms);
        /* One finger for each control, two while arranging. */
        if (!s_c.edit && s.finger[slot].control < HUD) for (int i = 0; i < 16; ++i) if (i != slot && s.finger[i].used && s.finger[slot].control >= 0 && s.finger[i].control == s.finger[slot].control) s.finger[slot].control = -1;
        if (s.finger[slot].control >= 0 && s.finger[slot].control < HUD && stick_like(s.finger[slot].control)) {
            centre(s.finger[slot].control, &s.base_x, &s.base_y);
            if (s_c.floating && !s_c.edit) { s.base_x = s.finger[slot].x; s.base_y = s.finger[slot].y; }
        }
    }
    /* The touch that brings the controls back does not press one it could not see. */
    if (fresh && s.hidden && !pad && s_c.reappear == NX_TOUCH_ON_TOUCH) s.hidden = 0;

    const int visible = usable && !s.hidden;
    s_count = 0;
    if (visible) hold(in->ms);
    if (visible && s_c.edit && !s.panel) edit();
    out.swallow_pad = s.swallow || (visible && (s_c.edit || s.panel));
    if (visible) for (int i = 0; i < NX_TOUCH_CONTROLS; ++i) {
        if (!shown(i)) continue;
        const float r = radius(i);
        const int alpha = s_c.control[i].opacity * s_c.opacity / 255;
        float cx, cy, kx = 0, ky = 0;
        unsigned pressed = 0;
        int moved = 0;
        centre(i, &cx, &cy);
        for (int f = 0; f < 16 && !s_c.edit && !s.panel; ++f) {
            if (!s.finger[f].used || s.finger[f].control != i) continue;
            if (!stick_like(i)) { if (hit(i, s.finger[f].x, s.finger[f].y)) pressed = BUTTON[i]; continue; }
            if (s_c.floating) { cx = s.base_x; cy = s.base_y; }
            const float dx = s.finger[f].x - cx, dy = s.finger[f].y - cy, d = hypotf(dx, dy), dead = r * (float)s_c.dead_zone / 100.0f;
            if (i == NX_TOUCH_DPAD) {
                const float k = d > r ? r / d : 1;
                if (d >= dead) pressed = (dy * k < -r * 0.35f ? UP : 0u) | (dy * k > r * 0.35f ? DOWN : 0u) | (dx * k < -r * 0.35f ? LEFT : 0u) | (dx * k > r * 0.35f ? RIGHT : 0u);
            } else {
                const float travel = r * 0.52f, k = d > 0 ? fminf(d, travel) / d : 0;
                kx = dx * k; ky = dy * k;
                if (d >= dead) { moved = 1; out.lx = (uint8_t)clampi(128 + (int)lroundf(kx / travel * 127), 0, 255); out.ly = (uint8_t)clampi(128 + (int)lroundf(ky / travel * 127), 0, 255); }
            }
        }
        out.buttons |= pressed;
        const int on = pressed || moved;
        const float size = 2 * r * (on && i != NX_TOUCH_ANALOG ? 0.94f : 1.0f);
        const int lit = on && alpha ? alpha + 24 : alpha;
        if (i == NX_TOUCH_ANALOG) {
            put(NX_TOUCH_TRACK, cx, cy, 2 * r, 2 * r, 255, 255, 255, alpha);
            put(i, cx + kx, cy + ky, 1.25f * r, 1.25f * r, 255, 255, 255, lit);
        } else if (shoulder(i)) key(i, cx, cy, size / 2, clampi(lit, 0, 255));
        else put(i, cx, cy, size, size, 255, 255, 255, lit);
        if (s_c.edit) put(NX_TOUCH_RING, cx, cy, 2.3f * r, 2.3f * r, 255, 200, 50, 220);
        else if (on && i != NX_TOUCH_ANALOG) put(NX_TOUCH_RING, cx, cy, 2.16f * r, 2.16f * r, 255, 255, 255, alpha);
    }
    if (visible) { hud(); if (s.panel) panel(); }
    out.pulse = s_c.haptic && (out.buttons & ~s.was) ? s_c.haptic_strength : 0;
    s.was = out.buttons;
    pthread_mutex_unlock(&s_lock);
    return out;
}

int nx_touch_sprites(nx_touch_sprite* out, int room)
{
    pthread_mutex_lock(&s_lock);
    const int n = s_count < room ? s_count : room;
    memcpy(out, s_list, (size_t)n * sizeof *out);
    pthread_mutex_unlock(&s_lock);
    return n;
}
