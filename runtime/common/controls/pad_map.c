#include "pad_map.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char* const pad_button_name[PAD_BUTTONS] = { "A", "B", "X", "Y", "L3", "R3", "L", "R", "ZL", "ZR", "PLUS", "MINUS", "LEFT", "UP", "RIGHT", "DOWN", "SL", "SR",
    "LS_LEFT", "LS_UP", "LS_RIGHT", "LS_DOWN", "RS_LEFT", "RS_UP", "RS_RIGHT", "RS_DOWN" };
const char* const pad_kind_name[PAD_KINDS] = { "handheld", "pair", "left", "right", "pro", "other" };
const char* const pad_action_name[ACT_COUNT] = { "jump", "action", "back", "super", "pause", "select", "up", "down", "left", "right", "l1", "r1", "l2", "r2", "l3", "r3", "menu" };
static const char* const PRESET[] = { "position", "letters", "custom", NULL };
static const char* const STICK[] = { "left", "right", "both", NULL };
/* CELL_PAD_CTRL_*: SELECT L3 R3 START UP RIGHT DOWN LEFT | L2 R2 L1 R1 TRIANGLE CIRCLE CROSS SQUARE */
static const unsigned PS3[ACT_MENU] = { 1u << 14, 1u << 15, 1u << 13, 1u << 12, 1u << 3, 1u << 0, 1u << 4, 1u << 6, 1u << 7, 1u << 5,
                                        1u << 10, 1u << 11, 1u << 8, 1u << 9, 1u << 1, 1u << 2 };
#define B(x) PAD_BIT(PAD_##x)
/* Percent; on each system what it was before it could be changed. */
#ifndef PAD_USUAL_DEAD_ZONE
#  if defined(__SWITCH__)
#    define PAD_USUAL_DEAD_ZONE 12
#  elif defined(_WIN32)
#    define PAD_USUAL_DEAD_ZONE 24                      /* XInput's own */
#  else
#    define PAD_USUAL_DEAD_ZONE 0
#  endif
#endif

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

uint32_t pad_available(int kind)
{
    const uint32_t left = B(L3) | B(L) | B(ZL) | B(MINUS) | B(LEFT) | B(UP) | B(RIGHT) | B(DOWN) | B(LS_LEFT) | B(LS_UP) | B(LS_RIGHT) | B(LS_DOWN);
    const uint32_t right = B(R3) | B(R) | B(ZR) | B(PLUS) | B(A) | B(B) | B(X) | B(Y) | B(RS_LEFT) | B(RS_UP) | B(RS_RIGHT) | B(RS_DOWN);
    switch (kind) {
    case PAD_ONLY_LEFT:  return left | B(SL) | B(SR);
    /* A single Joy-Con has one stick; it is the left one of the game whichever side it is. */
    case PAD_ONLY_RIGHT: return (right & ~(B(RS_LEFT) | B(RS_UP) | B(RS_RIGHT) | B(RS_DOWN))) | B(LS_LEFT) | B(LS_UP) | B(LS_RIGHT) | B(LS_DOWN) | B(SL) | B(SR);
    case PAD_PAIR:       return left | right | B(SL) | B(SR);
    default:             return left | right;
    }
}

void pad_preset(pad_profile* p, int kind, int preset)
{
    p->preset = preset;
    if (preset == PRESET_CUSTOM) return;
    memset(p->map, 0, sizeof p->map);
#define SET(action, one, two) do { p->map[ACT_##action][0] = (one); p->map[ACT_##action][1] = (two); } while (0)
    if (kind == PAD_ONLY_LEFT || kind == PAD_ONLY_RIGHT) {
        /* On its side: the lower, right, left and upper button of the four, by their print. */
        const int l = kind == PAD_ONLY_LEFT;
        uint32_t low = l ? B(LEFT) : B(A), right = l ? B(DOWN) : B(X), left = l ? B(UP) : B(B), top = l ? B(RIGHT) : B(Y);
        if (p->vertical) { low = l ? B(DOWN) : B(B); right = l ? B(RIGHT) : B(A); left = l ? B(LEFT) : B(Y); top = l ? B(UP) : B(X); }
        const int swap = preset == PRESET_LETTERS;      /* the button in the place of A jumps */
        SET(JUMP, swap ? right : low, p->vertical ? l ? B(ZL) : B(ZR) : 0);
        SET(BACK, swap ? low : right, 0);
        SET(ACTION, swap ? top : left, 0);
        SET(SUPER, swap ? left : top, 0);
        SET(PAUSE, l ? B(MINUS) : B(PLUS), 0);
        SET(SELECT, l ? B(L3) : B(R3), 0);
        SET(L1, B(SL), 0); SET(R1, B(SR), 0);
        SET(L2, l ? B(L) : 0, 0); SET(R2, l ? 0 : B(R), 0);
        SET(MENU, B(SL) | B(SR), 0);
        return;
    }
    const int swap = preset == PRESET_LETTERS;
    SET(JUMP, swap ? B(A) : B(B), 0); SET(BACK, swap ? B(B) : B(A), 0);
    SET(ACTION, swap ? B(X) : B(Y), 0); SET(SUPER, swap ? B(Y) : B(X), 0);
    SET(PAUSE, B(PLUS), 0); SET(SELECT, B(MINUS), 0);
    SET(UP, B(UP), 0); SET(DOWN, B(DOWN), 0); SET(LEFT, B(LEFT), 0); SET(RIGHT, B(RIGHT), 0);
    SET(L1, B(L), 0); SET(R1, B(R), 0); SET(L2, B(ZL), 0); SET(R2, B(ZR), 0); SET(L3, B(L3), 0); SET(R3, B(R3), 0);
    SET(MENU, B(PLUS) | B(MINUS), 0);
#undef SET
}

void pad_profile_defaults(pad_profile* p, int kind)
{
    memset(p, 0, sizeof *p);
    pad_preset(p, kind, PRESET_POSITION);
    p->sensitivity[0] = p->sensitivity[1] = 100;
    p->dead_zone[0] = p->dead_zone[1] = PAD_USUAL_DEAD_ZONE;
    p->vibration = 100;
}
void pad_defaults(pad_config* c)
{
    for (int k = 0; k < PAD_KINDS; ++k) pad_profile_defaults(&c->kind[k], k);
    c->pair = c->pause_on_loss = 1;
}

void pad_turn(const pad_profile* p, int kind, pad_raw* raw)
{
    if (kind != PAD_ONLY_LEFT && kind != PAD_ONLY_RIGHT) return;
    const int right = kind == PAD_ONLY_RIGHT;
    const int x = raw->x[right], y = raw->y[right];
    /* The rail is up: the left one was turned to the left, the right one to the right. */
    raw->x[0] = p->vertical ? x : right ? y : -y;
    raw->y[0] = p->vertical ? y : right ? -x : x;
    raw->x[1] = raw->y[1] = 0;
}

uint32_t pad_with_sticks(const pad_raw* r)
{
    enum { FAR = 20000 };
    uint32_t b = r->buttons & PAD_REAL;
    for (int i = 0; i < 2; ++i) {
        const int at = i ? PAD_RS_LEFT : PAD_LS_LEFT;
        if (r->x[i] < -FAR) b |= PAD_BIT(at);
        if (r->y[i] > FAR) b |= PAD_BIT(at + 1);
        if (r->x[i] > FAR) b |= PAD_BIT(at + 2);
        if (r->y[i] < -FAR) b |= PAD_BIT(at + 3);
    }
    return b;
}

static int axis(int v, int dead_percent, int sensitivity)
{
    const int dead = 32767 * dead_percent / 100;
    v = v > dead ? v - dead : v < -dead ? v + dead : 0;
    return clampi((int)((int64_t)v * 128 * sensitivity / 100 / (32767 - dead)), -128, 127);
}

void pad_apply(const pad_profile* p, const pad_raw* r, pad_out* out)
{
    const uint32_t held = pad_with_sticks(r);
    memset(out, 0, sizeof *out);
    for (int a = 0; a < ACT_COUNT; ++a) for (int s = 0; s < 2; ++s) {
        const uint32_t want = p->map[a][s];
        if (!want || (held & want) != want) continue;
        /* L+A held: what is on A alone does not happen too. Opening the options is the
         * exception: it takes a while, and until then its buttons are themselves. */
        int covered = 0;
        for (int b = 0; b < ACT_MENU && !covered; ++b) for (int t = 0; t < 2; ++t) {
            const uint32_t other = p->map[b][t];
            if (other != want && (other & want) == want && (held & other) == other) covered = 1;
        }
        if (covered) continue;
        if (a == ACT_MENU) out->menu = 1; else out->buttons |= PS3[a];
    }
    int x = 0, y = 0, moved = 0;
    for (int i = 0; i < 2; ++i) {
        const int ax = axis(r->x[i], p->dead_zone[i], p->sensitivity[i]), ay = axis(-r->y[i], p->dead_zone[i], p->sensitivity[i]);
        moved |= ax || ay;
        if (p->stick != STICK_BOTH && i != (p->stick == STICK_RIGHT)) continue;
        if (abs(ax) > abs(x)) x = ax;
        if (abs(ay) > abs(y)) y = ay;
    }
    if (p->invert_x) x = -x;
    if (p->invert_y) y = -y;
    out->lx = (uint8_t)clampi(128 + x, 0, 255);
    out->ly = (uint8_t)clampi(128 + y, 0, 255);
    out->moved = moved;
}

int pad_conflict(const pad_profile* p, int action, int slot)
{
    const uint32_t want = p->map[action][slot];
    if (want) for (int a = 0; a < ACT_COUNT; ++a) if (a != action && (p->map[a][0] == want || p->map[a][1] == want)) return a;
    return -1;
}
int pad_missing(const pad_profile* p, int kind, int action, int slot) { return (p->map[action][slot] & ~pad_available(kind)) != 0; }

/* ---- the file ----------------------------------------------------------------------*/
static int word(const char* const* list, const char* v, int now)
{
    for (int i = 0; list[i]; ++i) if (!strcmp(list[i], v)) return i;
    return now;
}
static int buttons_of(const char* v, uint32_t* out)     /* "L+A"; empty: nothing */
{
    uint32_t bits = 0;
    int n = 0;
    while (*v) {
        const size_t len = strcspn(v, "+");
        int found = -1;
        for (int b = 0; b < PAD_BUTTONS; ++b) if (strlen(pad_button_name[b]) == len && !strncmp(pad_button_name[b], v, len)) found = b;
        if (found < 0) return 0;
        bits |= PAD_BIT(found); ++n;
        v += len;
        if (*v == '+' && !*++v) return 0;
    }
    if (n > PAD_COMBO_MAX) return 0;
    *out = bits;
    return 1;
}
static void two(const char* v, int* out, int lo, int hi)
{
    int a, b;
    if (sscanf(v, "%d %d", &a, &b) == 2) { out[0] = clampi(a, lo, hi); out[1] = clampi(b, lo, hi); }
}
void pad_parse(pad_config* c, const char* text)
{
    char line[256];
    pad_profile* p = NULL;
    pad_defaults(c);
    for (const char* next; *text; text = next) {
        const size_t whole = strcspn(text, "\r\n"), len = whole < sizeof line ? whole : sizeof line - 1;
        memcpy(line, text, len);
        line[len] = 0;
        next = text + whole + (text[whole] != 0);
        if (line[0] == '[') {
            char* end = strchr(line, ']');
            p = NULL;
            if (end) *end = 0;
            for (int k = 0; k < PAD_KINDS; ++k) if (!strcmp(line + 1, pad_kind_name[k])) p = &c->kind[k];
            continue;
        }
        char* v = strchr(line, '=');
        if (line[0] == '#' || !v) continue;
        *v++ = 0;
        const int n = atoi(v);
        if (!p) {
            if (!strcmp(line, "pair")) c->pair = n != 0;
            else if (!strcmp(line, "pause_on_loss")) c->pause_on_loss = n != 0;
        }
        else if (!strcmp(line, "hold")) { p->vertical = !strcmp(v, "vertical"); pad_preset(p, (int)(p - c->kind), p->preset); }
        else if (!strcmp(line, "preset")) pad_preset(p, (int)(p - c->kind), word(PRESET, v, p->preset));
        else if (!strcmp(line, "stick")) p->stick = word(STICK, v, p->stick);
        else if (!strcmp(line, "sensitivity")) two(v, p->sensitivity, 50, 200);
        else if (!strcmp(line, "dead_zone")) two(v, p->dead_zone, 0, 60);
        else if (!strcmp(line, "invert_x")) p->invert_x = n != 0;
        else if (!strcmp(line, "invert_y")) p->invert_y = n != 0;
        else if (!strcmp(line, "vibration")) p->vibration = clampi(n, 0, 100);
        else if (p->preset == PRESET_CUSTOM) for (int a = 0; a < ACT_COUNT; ++a) {
            char* second = strchr(v, ',');
            uint32_t one = 0, other = 0;
            if (strcmp(line, pad_action_name[a])) continue;
            if (second) *second++ = 0;
            if (buttons_of(v, &one) && (!second || buttons_of(second, &other))) { p->map[a][0] = one; p->map[a][1] = other; }
            break;
        }
    }
    /* Without a way in, the options could not undo that. */
    for (int k = 0; k < PAD_KINDS; ++k) {
        pad_profile* q = &c->kind[k];
        const uint32_t has = pad_available(k);
        if ((!q->map[ACT_MENU][0] || (q->map[ACT_MENU][0] & ~has)) && (!q->map[ACT_MENU][1] || (q->map[ACT_MENU][1] & ~has))) {
            pad_profile d;
            pad_profile_defaults(&d, k);
            q->map[ACT_MENU][0] = d.map[ACT_MENU][0];
        }
    }
}
int pad_load(pad_config* c, const char* path)
{
    static char text[PAD_TEXT_MAX];                     /* one thread reads the controllers */
    FILE* f = fopen(path, "rb");
    text[f ? fread(text, 1, sizeof text - 1, f) : 0] = 0;
    pad_parse(c, text);
    if (f) fclose(f);
    return f != NULL;
}
typedef struct { char* at; size_t left; } printer;
static void say(printer* o, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(o->at, o->left, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= o->left) { o->left = 0; return; }     /* the caller sees that it did not fit */
    o->at += n; o->left -= (size_t)n;
}
static void say_buttons(printer* o, uint32_t b)
{
    const char* plus = "";
    for (int i = 0; i < PAD_BUTTONS; ++i) if (b & PAD_BIT(i)) { say(o, "%s%s", plus, pad_button_name[i]); plus = "+"; }
}
int pad_print(const pad_config* c, int kind, char* out, size_t size)
{
    printer o = { out, size };
    say(&o, "version=1\npair=%d\npause_on_loss=%d\n", c->pair, c->pause_on_loss);
    for (int k = 0; k < PAD_KINDS; ++k) {
        const pad_profile* p = &c->kind[k];
        if (kind >= 0 && k != kind) continue;
        say(&o, "\n[%s]\nhold=%s\npreset=%s\nstick=%s\nsensitivity=%d %d\ndead_zone=%d %d\ninvert_x=%d\ninvert_y=%d\nvibration=%d\n", pad_kind_name[k],
            p->vertical ? "vertical" : "horizontal", PRESET[p->preset], STICK[p->stick], p->sensitivity[0], p->sensitivity[1],
            p->dead_zone[0], p->dead_zone[1], p->invert_x, p->invert_y, p->vibration);
        if (p->preset == PRESET_CUSTOM) for (int a = 0; a < ACT_COUNT; ++a) {
            say(&o, "%s=", pad_action_name[a]);
            say_buttons(&o, p->map[a][0]); say(&o, ","); say_buttons(&o, p->map[a][1]); say(&o, "\n");
        }
    }
    return o.left > 0;
}
int pad_save(const pad_config* c, const char* path)
{
    static char text[PAD_TEXT_MAX];
    char part[512];
    if (!pad_print(c, -1, text, sizeof text) || snprintf(part, sizeof part, "%s.part", path) >= (int)sizeof part) return 0;
    FILE* f = fopen(part, "w");
    if (!f) return 0;
    const int bad = fputs(text, f) < 0;
    if (fclose(f) || bad) { remove(part); return 0; }
    return rename(part, path) == 0;
}
