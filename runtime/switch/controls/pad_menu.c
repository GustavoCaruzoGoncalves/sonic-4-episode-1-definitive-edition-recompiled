#include "pad_menu.h"
#include "pad_text.h"
#include "glyphs.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#define B(x) PAD_BIT(PAD_##x)
#define DEEP   0x090D1A
#define CARD   0x12192E
#define ROW    0x1A2340
#define BORDER 0x2B3759
#define BLUE   0x1C5CEC
#define LIGHT  0x78AEFF
#define TEXT   0xF1F4FC
#define DIM    0xABB7D4
#define GOLD   0xFFD740
#define RED    0xFF6B6B
enum { BUTTONS, SETTINGS, DEVICES, TABS };
enum { S_PRESET, S_HOLD, S_STICK, S_SENS_L, S_SENS_R, S_DEAD_L, S_DEAD_R, S_INVERT_X, S_INVERT_Y, S_VIBRATION, S_PAIR, S_LOSS, S_ICONS, S_TOUCH, S_TEST, S_RESET, S_ALL };
enum { VISIBLE = 10, CAPTURE_MS = 6000, NOTE_MS = 2500, LEAVE_MS = 1000 };
#define ROW_H 48.0f
#define LIST_Y 146.0f
static const nx_area LEFT_CARD = { 40, 96, 520, 552 }, RIGHT_CARD = { 580, 96, 660, 552 };
enum { ROOM = 1400 };
static nx_touch_sprite s_list[ROOM], s_shown[ROOM];
static int s_count;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    int open, tab, row[TABS], top[TABS], slot, kind;
    int capture, waiting, testing;      /* waiting: first let go of what opened it */
    uint32_t got, held, was; uint64_t since, repeat, leave;
    int warn; uint64_t warn_until;
    int down; float x, y, from_y; int from_top, dragged;
} m;
static char s_note[96];
static uint64_t s_note_until;
static int s_note_drawn;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int single(int kind) { return kind == PAD_ONLY_LEFT || kind == PAD_ONLY_RIGHT; }

void pad_menu_open(void)
{
    const int tab = m.tab;
    memset(&m, 0, sizeof m);
    m.open = m.waiting = 1; m.tab = tab; m.kind = -1;
}
int pad_menu_is_open(void) { return m.open; }
static void publish(const nx_draw* d)
{
    pthread_mutex_lock(&s_lock);
    memcpy(s_shown, s_list, (size_t)d->count * sizeof *s_list);
    s_count = d->count;
    pthread_mutex_unlock(&s_lock);
}
void pad_menu_close(void) { const nx_draw none = { 0 }; m.open = 0; s_note_drawn = 0; publish(&none); }
int pad_menu_sprites(nx_touch_sprite* out, int room)
{
    pthread_mutex_lock(&s_lock);
    const int n = s_count < room ? s_count : room;
    memcpy(out, s_shown, (size_t)n * sizeof *out);
    pthread_mutex_unlock(&s_lock);
    return n;
}
void pad_menu_notice(const char* text, uint64_t until_ms)
{
    snprintf(s_note, sizeof s_note, "%s", text);
    s_note_until = until_ms; s_note_drawn = 0;
}
void pad_menu_tick(uint64_t ms)
{
    if (m.open) return;
    const int show = s_note[0] && ms < s_note_until;
    if (show == s_note_drawn) return;
    nx_draw d = { s_list, 0, ROOM };
    if (show) {
        const float w = nx_draw_width(s_note, 22) + 48;
        const nx_area b = { 640 - w / 2, 20, w, 44 };
        nx_draw_box(&d, b, 22, DEEP, 215);
        nx_draw_centred(&d, s_note, b, 22, TEXT);
    }
    publish(&d);
    s_note_drawn = show;
}

/* ---- names -------------------------------------------------------------------------*/
static const char* action_name(int a)
{
    static const char* const plain[] = { "L1", "R1", "L2", "R2", "L3", "R3" };
    return a == ACT_MENU ? pad_text[T_OPEN] : a >= ACT_L1 ? plain[a - ACT_L1] : pad_text[T_ACTION + a];
}
/* What is seen on the button. The arrows of a left Joy-Con on its side point elsewhere. */
static const char* button_name(int b, int kind, int vertical)
{
    static const char* const arrow[] = { "←", "↑", "→", "↓" };
    static const char* const stick[] = { "L←", "L↑", "L→", "L↓", "R←", "R↑", "R→", "R↓" };
    if (b >= PAD_LEFT && b <= PAD_DOWN) return arrow[(b - PAD_LEFT + (kind == PAD_ONLY_LEFT && !vertical ? 3 : 0)) % 4];
    if (b >= PAD_LS_LEFT) return single(kind) ? stick[b - PAD_LS_LEFT] + 1 : stick[b - PAD_LS_LEFT];
    if (b == PAD_PLUS) return "+";
    if (b == PAD_MINUS) return "-";
    if (single(kind) && (b == PAD_L3 || b == PAD_R3)) return "L3";
    return pad_button_name[b];
}
static float badge(nx_draw* d, const char* t, float x, float middle, unsigned fill, unsigned ink)
{
    const float w = fmaxf(30, nx_draw_width(t, 18) + 14);
    nx_draw_box(d, (nx_area){ x, middle - 15, w, 30 }, 15, fill, 255);
    nx_draw_centred(d, t, (nx_area){ x, middle - 15, w, 30 }, 18, ink);
    return x + w;
}
static float combo_width(uint32_t b, int kind, int vertical)
{
    float w = 0;
    for (int i = 0; i < PAD_BUTTONS; ++i) if (b & PAD_BIT(i)) w += (w > 0 ? 6 : 0) + fmaxf(30, nx_draw_width(button_name(i, kind, vertical), 18) + 14);
    return w;
}
static float combo(nx_draw* d, uint32_t b, float x, float middle, int kind, int vertical, unsigned fill, unsigned ink)
{
    int first = 1;
    for (int i = 0; i < PAD_BUTTONS; ++i) if (b & PAD_BIT(i)) { if (!first) x += 6; first = 0; x = badge(d, button_name(i, kind, vertical), x, middle, fill, ink); }
    return x;
}

/* ---- the picture of the controller --------------------------------------------------*/
typedef struct { signed char button; short x, y, w, h; } part;
static const part LEFT_PARTS[] = { {PAD_ZL, -4, -166, 76, 16}, {PAD_L, -4, -147, 84, 16}, {PAD_MINUS, 24, -116, 22, 22}, {PAD_L3, 0, -64, 58, 58}, {PAD_UP, 0, 4, 26, 26},
    {PAD_LEFT, -26, 30, 26, 26}, {PAD_RIGHT, 26, 30, 26, 26}, {PAD_DOWN, 0, 56, 26, 26}, {PAD_SL, 58, -44, 14, 46}, {PAD_SR, 58, 56, 14, 46} };
static const part RIGHT_PARTS[] = { {PAD_ZR, 4, -166, 76, 16}, {PAD_R, 4, -147, 84, 16}, {PAD_PLUS, -24, -116, 22, 22}, {PAD_X, 0, -92, 26, 26}, {PAD_Y, -26, -66, 26, 26},
    {PAD_A, 26, -66, 26, 26}, {PAD_B, 0, -40, 26, 26}, {PAD_R3, 0, 24, 58, 58}, {PAD_SR, -58, -44, 14, 46}, {PAD_SL, -58, 56, 14, 46} };
static const part PRO_PARTS[] = { {PAD_ZL, -112, -132, 84, 16}, {PAD_ZR, 112, -132, 84, 16}, {PAD_L, -112, -113, 100, 16}, {PAD_R, 112, -113, 100, 16}, {PAD_MINUS, -42, -72, 24, 24},
    {PAD_PLUS, 42, -72, 24, 24}, {PAD_L3, -112, -38, 64, 64}, {PAD_R3, 58, 36, 64, 64}, {PAD_UP, -58, 10, 28, 28}, {PAD_LEFT, -86, 36, 28, 28}, {PAD_RIGHT, -30, 36, 28, 28},
    {PAD_DOWN, -58, 62, 28, 28}, {PAD_X, 112, -68, 30, 30}, {PAD_Y, 82, -38, 30, 30}, {PAD_A, 142, -38, 30, 30}, {PAD_B, 112, -8, 30, 30} };
typedef struct { nx_draw* d; const pad_view* v; float cx, cy, k; int turn; uint32_t held, mark; int vertical; unsigned key; } sketch;     /* turn: -1 left on its side, 1 right */
static nx_area place(const sketch* s, float x, float y, float w, float h)
{
    if (s->turn) { const float t = x; x = s->turn < 0 ? y : -y; y = s->turn < 0 ? -t : t; const float o = w; w = h; h = o; }
    return (nx_area){ s->cx + (x - w / 2) * s->k, s->cy + (y - h / 2) * s->k, w * s->k, h * s->k };
}
static nx_area grow(nx_area a, float by) { return (nx_area){ a.x - by, a.y - by, a.w + 2 * by, a.h + 2 * by }; }
static void solid(const sketch* s, float x, float y, float w, float h, float r, unsigned rgb)
{
    const nx_area a = place(s, x, y, w, h);
    nx_draw_box(s->d, grow(a, 2.5f), r * s->k + 2.5f, 0x8290B4, 255);
    nx_draw_box(s->d, a, r * s->k, rgb, 255);
}
static void parts(const sketch* s, const part* p, int n)
{
    for (int i = 0; i < n; ++i, ++p) {
        const int on = s->held >> p->button & 1, stick = p->button == PAD_L3 || p->button == PAD_R3, right = p->button == PAD_R3;
        nx_area a = place(s, p->x, p->y, p->w, p->h);
        const float r = fminf(a.w, a.h) / 2;
        if (s->mark >> p->button & 1) nx_draw_box(s->d, grow(a, 4), r + 4, LIGHT, 255);
        nx_draw_box(s->d, a, r, stick ? 0x05070D : on ? GOLD : s->key, 255);
        if (stick) {
            float x = (float)s->v->raw.x[right] / 32767, y = -(float)s->v->raw.y[right] / 32767;
            if (s->turn) { const float t = x; x = s->turn < 0 ? y : -y; y = s->turn < 0 ? -t : t; }
            a = grow(a, -a.w * 0.16f);
            a.x += x * a.w * 0.26f; a.y += y * a.w * 0.26f;
            const int far = fabsf(x) > 0.35f || fabsf(y) > 0.35f;
            nx_draw_box(s->d, a, a.w / 2, on ? GOLD : far ? BLUE : 0x3A4560, 255);
            continue;
        }
        const char* t = button_name(p->button, s->v->kind, s->vertical);
        if (fminf(a.w, a.h) >= 12) nx_draw_centred(s->d, t, a, fminf(fminf(a.w, a.h) * 0.8f, 17), on ? DEEP : TEXT);
    }
}
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
static void picture(nx_draw* d, const pad_view* v, const pad_profile* p, uint32_t mark)
{
    sketch s = { d, v, LEFT_CARD.x + LEFT_CARD.w / 2, LEFT_CARD.y + 190, 0.98f, 0, v->raw.buttons, mark, p->vertical, 0x232B3D };
    const float cx = s.cx;
    const int one = single(v->kind);
    if (v->kind == PAD_PRO || v->kind == PAD_OTHER) {
        const unsigned c = v->body[0];
        s.k = 1.15f;
        if ((c >> 16) + (c >> 8 & 255) + (c & 255) < 240) s.key = 0x56627F;         /* on a dark body */
        solid(&s, -130, 52, 84, 140, 40, v->body[0]); solid(&s, 130, 52, 84, 140, 40, v->body[0]);
        solid(&s, 0, -16, 344, 176, 70, v->body[0]);
        parts(&s, PRO_PARTS, COUNT(PRO_PARTS));
        return;
    }
    if (v->kind == PAD_HANDHELD) { s.k = 0.92f; solid(&s, 0, 0, 316, 292, 6, 0x1B1E26); solid(&s, 0, 0, 280, 168, 4, 0x33405F); }
    if (one && !p->vertical) { s.turn = v->kind == PAD_ONLY_LEFT ? -1 : 1; s.k = 1.3f; }
    for (int right = 0; right < 2; ++right) {
        if (one && right != (v->kind == PAD_ONLY_RIGHT)) continue;
        if (v->missing >> right & 1) continue;
        s.cx = cx + (one ? 0 : (right ? 1 : -1) * (v->kind == PAD_HANDHELD ? 214 * s.k : 90));
        /* round outside, straight at the rail */
        const nx_area flat = place(&s, right ? -29 : 29, 0, 50, 292);
        nx_draw_box(d, grow(flat, 2.5f), 6, 0x8290B4, 255);
        solid(&s, 0, 0, 108, 292, 46, v->body[right]);
        nx_draw_box(d, flat, 4, v->body[right], 255);
        parts(&s, right ? RIGHT_PARTS : LEFT_PARTS, (int)COUNT(LEFT_PARTS) - (v->kind == PAD_HANDHELD ? 2 : 0));
    }
}

/* ---- rows --------------------------------------------------------------------------*/
static int setting_rows(int kind, int* out)
{
    int n = 0;
    for (int i = 0; i < S_ALL; ++i) {
        if (i == S_HOLD && !single(kind)) continue;
        if (single(kind) && (i == S_STICK || i == S_SENS_R || i == S_DEAD_R)) continue;
        out[n++] = i;
    }
    return n;
}
static void warn(int text, uint64_t ms) { m.warn = text; m.warn_until = ms + NOTE_MS; }
/* step: -1 or 1 to the side, 0 chosen */
static int set(pad_config* c, int kind, int what, int step, uint64_t ms)
{
    pad_profile* p = &c->kind[kind];
    const int by = step ? step : 1;
#define NUMBER(field, unit, lo, hi) do { if (!step) return 0; const int v = clampi((field) + step * (unit), lo, hi); if (v == (field)) return 0; (field) = v; } while (0)
    switch (what) {
    case S_PRESET:
        if (p->preset == PRESET_CUSTOM) pad_preset(p, kind, by > 0 ? PRESET_POSITION : PRESET_LETTERS);
        else pad_preset(p, kind, p->preset == PRESET_POSITION ? PRESET_LETTERS : PRESET_POSITION);
        break;
    case S_HOLD: p->vertical = !p->vertical; pad_preset(p, kind, p->preset); break;
    case S_STICK: p->stick = (p->stick + by + 3) % 3; break;
    case S_SENS_L: NUMBER(p->sensitivity[0], 5, 50, 200); break;
    case S_SENS_R: NUMBER(p->sensitivity[1], 5, 50, 200); break;
    case S_DEAD_L: NUMBER(p->dead_zone[0], 2, 0, 60); break;
    case S_DEAD_R: NUMBER(p->dead_zone[1], 2, 0, 60); break;
    case S_INVERT_X: p->invert_x = !p->invert_x; break;
    case S_INVERT_Y: p->invert_y = !p->invert_y; break;
    case S_VIBRATION: NUMBER(p->vibration, 10, 0, 100); return PAD_MENU_CHANGED | PAD_MENU_PULSE;
    case S_PAIR: c->pair = !c->pair; break;
    case S_LOSS: c->pause_on_loss = !c->pause_on_loss; break;
    /* Not of this controller: glyphs.conf, which nx_input.cpp writes with the rest. */
    case S_ICONS: case S_TOUCH: {
        int style, touch;
        glyph_get_prefs(&style, &touch);
        if (what == S_ICONS) style = (style + by + GSTYLE_COUNT) % GSTYLE_COUNT;
        else touch = (touch + by + GTOUCH_COUNT) % GTOUCH_COUNT;
        glyph_set_prefs(style, touch, 0);
        break;
    }
    case S_TEST: if (!step) { m.testing = m.waiting = 1; m.leave = 0; } return 0;
    case S_RESET: if (step) return 0; pad_profile_defaults(p, kind); warn(T_RESET_DONE, ms); break;
    }
    return PAD_MENU_CHANGED;
}
static const char* style_name(int style, char out[40])
{
    static const char* const brand[GSTYLE_COUNT] = { NULL, "Nintendo Switch", "Xbox 360", "Xbox One", "Xbox Series X|S", "Xbox", "PlayStation 3", "PlayStation 4", "PlayStation 5", "PlayStation" };
    if (style == GSTYLE_AUTO) return pad_text[T_AUTO];
    if (style == GSTYLE_GENERIC) return pad_text[T_GENERIC_PAD];
    if (style == GSTYLE_LETTERS) return pad_text[T_LETTERS];
    if (style != GSTYLE_XBOX && style != GSTYLE_PLAYSTATION) return brand[style];
    snprintf(out, 40, "%s (%s)", brand[style], pad_text[T_GENERIC]);
    return out;
}
static const char* value_of(const pad_config* c, int kind, int what, char out[40])
{
    const pad_profile* p = &c->kind[kind];
    int n = -1;
    switch (what) {
    case S_PRESET: return pad_text[T_BY_POSITION + p->preset];
    case S_HOLD: return pad_text[p->vertical ? T_UPRIGHT : T_SIDEWAYS];
    case S_STICK: return pad_text[T_LEFT + p->stick];
    case S_SENS_L: n = p->sensitivity[0]; break;
    case S_SENS_R: n = p->sensitivity[1]; break;
    case S_DEAD_L: n = p->dead_zone[0]; break;
    case S_DEAD_R: n = p->dead_zone[1]; break;
    case S_VIBRATION: n = p->vibration; break;
    case S_INVERT_X: return pad_text[p->invert_x ? T_YES : T_NO];
    case S_INVERT_Y: return pad_text[p->invert_y ? T_YES : T_NO];
    case S_PAIR: return pad_text[c->pair ? T_YES : T_NO];
    case S_LOSS: return pad_text[c->pause_on_loss ? T_YES : T_NO];
    case S_ICONS: case S_TOUCH: {
        static const char* const look[GTOUCH_COUNT] = { NULL, "Nintendo", "Xbox", "PlayStation" };
        int style, touch;
        glyph_get_prefs(&style, &touch);
        return what == S_ICONS ? style_name(style, out) : touch == GTOUCH_CLASSIC ? pad_text[T_CLASSIC] : touch == GTOUCH_GENERIC ? pad_text[T_GENERIC] : look[touch];
    }
    default: return NULL;
    }
    snprintf(out, 16, "%d%%", n);
    return out;
}
static int captured(pad_config* c, int kind, uint64_t ms)
{
    const int a = m.row[BUTTONS];
    pad_profile* p = &c->kind[kind];
    const uint32_t b = m.got;
    int n = 0;
    for (int i = 0; i < PAD_BUTTONS; ++i) n += b >> i & 1;
    m.capture = 0;
    for (int at = PAD_LEFT; at <= PAD_RS_LEFT; at = at == PAD_LEFT ? PAD_LS_LEFT : at + 4)
        if (((b >> at & 5) == 5) || ((b >> (at + 1) & 5) == 5)) { warn(T_OPPOSITE, ms); return 0; }
    if (n > PAD_COMBO_MAX) { warn(T_TOO_MANY, ms); return 0; }
    if (a == ACT_MENU && n < 2) { warn(T_NEED_TWO, ms); return 0; }
    p->preset = PRESET_CUSTOM;
    if (p->map[a][!m.slot] == b) p->map[a][!m.slot] = 0;
    p->map[a][m.slot] = b;
    return PAD_MENU_CHANGED;
}
static int clear(pad_config* c, int kind, uint64_t ms)
{
    const int a = m.row[BUTTONS];
    pad_profile* p = &c->kind[kind];
    if (!p->map[a][m.slot]) return 0;
    if (a == ACT_MENU && !p->map[a][!m.slot]) { warn(T_KEEP, ms); return 0; }
    p->preset = PRESET_CUSTOM;
    p->map[a][m.slot] = 0;
    return PAD_MENU_CHANGED;
}

/* ---- what the player does -----------------------------------------------------------*/
/* These never change, so no mapping can lock anyone out: by place, the right one of the four
 * chooses, the lower one goes back, the upper one clears. */
static uint32_t choose_button(int kind, int vertical)
{ return kind == PAD_ONLY_LEFT ? vertical ? B(RIGHT) : B(DOWN) : kind == PAD_ONLY_RIGHT && !vertical ? B(X) : B(A); }
static uint32_t back_button(int kind, int vertical)
{ return kind == PAD_ONLY_LEFT ? vertical ? B(DOWN) : B(LEFT) : kind == PAD_ONLY_RIGHT && !vertical ? B(A) : B(B); }
static uint32_t clear_button(int kind, int vertical)
{ return kind == PAD_ONLY_LEFT ? vertical ? B(UP) : B(RIGHT) : kind == PAD_ONLY_RIGHT && !vertical ? B(Y) : B(X); }
static uint32_t tab_button(int kind, int next)
{ return single(kind) ? next ? B(SR) : B(SL) : next ? B(R) : B(L); }

unsigned pad_menu_keys(const pad_config* c, const pad_view* v)
{
    const pad_profile* p = &c->kind[v->kind];
    const int one = single(v->kind);
    pad_raw turned = v->raw;
    pad_turn(p, v->kind, &turned);
    const uint32_t held = pad_with_sticks(&turned);
    return (held & (B(LS_UP) | (one ? 0 : B(UP))) ? 1u << 4 : 0) | (held & (B(LS_DOWN) | (one ? 0 : B(DOWN))) ? 1u << 6 : 0)
         | (held & back_button(v->kind, p->vertical) ? 1u << 13 : 0) | (held & choose_button(v->kind, p->vertical) ? 1u << 14 : 0);
}
static int rows_of(int kind, int count)
{
    int what[S_ALL];
    return m.tab == BUTTONS ? ACT_COUNT : m.tab == SETTINGS ? setting_rows(kind, what) : count;
}
static void go(int row, int rows)
{
    m.row[m.tab] = rows ? (row + rows) % rows : 0;
    m.top[m.tab] = clampi(m.top[m.tab], m.row[m.tab] - VISIBLE + 1, m.row[m.tab]);
    m.top[m.tab] = clampi(m.top[m.tab], 0, rows > VISIBLE ? rows - VISIBLE : 0);
}
static int act(pad_config* c, int kind, uint64_t ms)
{
    int what[S_ALL];
    if (m.tab == BUTTONS) { m.capture = m.waiting = 1; m.got = 0; m.since = ms; return 0; }
    if (m.tab != SETTINGS) return 0;
    setting_rows(kind, what);
    return set(c, kind, what[m.row[SETTINGS]], 0, ms);
}
static int side(pad_config* c, int kind, int step, uint64_t ms)
{
    int what[S_ALL];
    if (m.tab == BUTTONS) m.slot = step > 0;
    if (m.tab != SETTINGS) return 0;
    setting_rows(kind, what);
    return set(c, kind, what[m.row[SETTINGS]], step, ms);
}
static const nx_area CLOSE = { 1184, 28, 56, 52 };
static nx_area tab_at(int i) { return (nx_area){ 580 + (float)i * 196, 28, 188, 52 }; }
static int in_area(nx_area a, float x, float y) { return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h; }
static int tapped(pad_config* c, int kind, int rows, float x, float y, uint64_t ms)
{
    if (in_area(CLOSE, x, y)) return PAD_MENU_CLOSED;
    for (int i = 0; i < TABS; ++i) if (in_area(tab_at(i), x, y)) { m.tab = i; return 0; }
    if (kind < 0 || x < RIGHT_CARD.x || x > RIGHT_CARD.x + RIGHT_CARD.w || y < LIST_Y) return 0;
    const int row = m.top[m.tab] + (int)((y - LIST_Y) / ROW_H);
    if (row >= rows || row >= m.top[m.tab] + VISIBLE) return 0;
    m.row[m.tab] = row;
    if (m.tab == BUTTONS) { if (x < 900) return 0; m.slot = x > 1064; return act(c, kind, ms); }
    if (m.tab == SETTINGS) {
        int what[S_ALL];
        setting_rows(kind, what);
        if (what[row] == S_TEST || what[row] == S_RESET) return act(c, kind, ms);
        if (x > 960) return side(c, kind, x > 1090 ? 1 : -1, ms);
    }
    return 0;
}

static void draw(const pad_config* c, const pad_menu_input* in, const pad_view* v, const pad_raw* turned)
{
    nx_draw d = { s_list, 0, ROOM };
    char number[40];
    const int kind = v ? v->kind : -1;
    const pad_profile* p = v ? &c->kind[kind] : NULL;
    const int rows = v ? rows_of(kind, in->count) : 0;
    nx_draw_box(&d, (nx_area){ 0, 0, 1280, 720 }, 0, DEEP, 244);
    nx_draw_text(&d, pad_text[T_TITLE], 44, 54, 34, 500, TEXT);
    for (int i = 0; i < TABS; ++i) {
        const nx_area t = tab_at(i);
        nx_draw_box(&d, t, 14, i == m.tab ? BLUE : CARD, 255);
        nx_draw_centred(&d, pad_text[T_TAB_BUTTONS + i], t, 22, i == m.tab ? TEXT : DIM);
    }
    if (!in->docked) { nx_draw_box(&d, CLOSE, 14, CARD, 255); nx_draw_centred(&d, "×", CLOSE, 30, DIM); }
    nx_draw_box(&d, LEFT_CARD, 18, CARD, 255);
    nx_draw_box(&d, RIGHT_CARD, 18, CARD, 255);
    if (!v) { nx_draw_centred(&d, pad_text[T_NONE], LEFT_CARD, 26, DIM); publish(&d); return; }

    /* the controller in use */
    const uint32_t mark = m.capture ? m.got : m.tab == BUTTONS ? p->map[m.row[BUTTONS]][m.slot] : 0;
    picture(&d, v, p, mark);
    const float x = LEFT_CARD.x + 28;
    nx_draw_text(&d, pad_text[T_KIND + kind], x, 502, 28, 460, TEXT);
    static const char* const via[] = { "", "Bluetooth", NULL, "USB" };
    float at = nx_draw_text(&d, v->via == PAD_VIA_RAIL ? pad_text[T_RAIL] : via[v->via & 3], x, 536, 19, 200, DIM);
    if (v->battery >= 0) {
        if (at > x) at += 18;
        at = nx_draw_text(&d, pad_text[T_BATTERY], at, 536, 19, 160, DIM) + 10;
        for (int i = 0; i < 4; ++i) nx_draw_box(&d, (nx_area){ at + (float)i * 13, 529, 10, 14 }, 2, i < v->battery ? v->battery > 1 ? 0x57D68D : RED : BORDER, 255);
    }
    pad_out live;
    pad_apply(p, turned, &live);
    at = nx_draw_text(&d, pad_text[T_IN_GAME], x, 574, 20, 200, DIM) + 10;
    static const unsigned bit[ACT_MENU] = { 1u << 14, 1u << 15, 1u << 13, 1u << 12, 1u << 3, 1u << 0, 1u << 4, 1u << 6, 1u << 7, 1u << 5, 1u << 10, 1u << 11, 1u << 8, 1u << 9, 1u << 1, 1u << 2 };
    for (int a = 0; a < ACT_MENU; ++a) if (live.buttons & bit[a] && at < 480) at = nx_draw_text(&d, action_name(a), at, 574, 20, 540 - at, GOLD) + 14;
    if (live.lx != 128 || live.ly != 128) { snprintf(number, sizeof number, "%+d %+d", live.lx - 128, 128 - live.ly); if (at < 460) nx_draw_text(&d, number, at, 574, 20, 0, LIGHT); }

    /* what there is to say */
    int message = 0;
    const char* extra = NULL;
    if (in->ms < m.warn_until) message = m.warn;
    else if (m.tab == BUTTONS) {
        const int a = m.row[BUTTONS], other = pad_conflict(p, a, m.slot);
        if (pad_missing(p, kind, a, m.slot)) message = T_MISSING;
        else if (other >= 0) { message = T_SAME_AS; extra = action_name(other); }
    }
    if (message) {
        at = nx_draw_text(&d, pad_text[message], x, 616, 20, extra ? 260 : 464, message == T_RESET_DONE ? 0x57D68D : GOLD);
        if (extra) nx_draw_text(&d, extra, at + 8, 616, 20, 540 - at, TEXT);
    }

    /* the list */
    if (m.tab == BUTTONS) {
        nx_draw_centred(&d, pad_text[T_MAIN], (nx_area){ 900, 106, 160, 36 }, 18, DIM);
        nx_draw_centred(&d, pad_text[T_OTHER_WAY], (nx_area){ 1068, 106, 160, 36 }, 18, DIM);
    } else nx_draw_text(&d, pad_text[T_KIND + kind], 612, 122, 20, 560, DIM);
    int what[S_ALL];
    setting_rows(kind, what);
    for (int i = m.top[m.tab]; i < rows && i < m.top[m.tab] + VISIBLE; ++i) {
        const float y = LIST_Y + (float)(i - m.top[m.tab]) * ROW_H, mid = y + ROW_H / 2;
        const int here = i == m.row[m.tab];
        if (here) { nx_draw_box(&d, (nx_area){ 592, y + 1, 636, ROW_H - 2 }, 12, m.tab == BUTTONS ? ROW : BLUE, 255); }
        if (m.tab == BUTTONS) {
            nx_draw_text(&d, action_name(i), 612, mid, 21, 280, TEXT);
            for (int s = 0; s < 2; ++s) {
                const nx_area cell = { 900 + (float)s * 168, y + 4, 160, ROW_H - 8 };
                const uint32_t b = p->map[i][s];
                const int wrong = b && (pad_conflict(p, i, s) >= 0 || pad_missing(p, kind, i, s));
                if (here && s == m.slot) nx_draw_box(&d, cell, 12, BLUE, 255);
                if (b) {
                    const float w = combo_width(b, kind, p->vertical);
                    combo(&d, b, cell.x + (cell.w - w) / 2, mid, kind, p->vertical, wrong ? RED : here && s == m.slot ? TEXT : 0x33405F, wrong || (here && s == m.slot) ? DEEP : TEXT);
                } else if (!s && !p->map[i][1] && i <= ACT_PAUSE) nx_draw_centred(&d, pad_text[T_UNBOUND], cell, 17, GOLD);
                else nx_draw_centred(&d, "-", cell, 20, here ? TEXT : BORDER);
            }
        } else if (m.tab == SETTINGS) {
            const int w = what[i];
            static const short name[S_ALL] = { T_PRESET, T_HOLD, T_STICK, T_SENSITIVITY_L, T_SENSITIVITY_R, T_DEAD_L, T_DEAD_R, T_INVERT_X, T_INVERT_Y, T_VIBRATION, T_PAIR, T_ON_LOSS, T_ICONS, T_TOUCH_LOOK, T_TEST, T_RESET };
            const int t = single(kind) && w == S_SENS_L ? T_SENSITIVITY : single(kind) && w == S_DEAD_L ? T_DEAD : name[w];
            const char* value = value_of(c, kind, w, number);
            nx_draw_text(&d, pad_text[t], 612, mid, 21, value ? 340 : 600, TEXT);
            if (!value) continue;
            nx_draw_text(&d, "<", 968, mid, 24, 0, here ? TEXT : LIGHT);
            nx_draw_text(&d, ">", 1200, mid, 24, 0, here ? TEXT : LIGHT);
            nx_draw_centred(&d, value, (nx_area){ 988, y, 206, ROW_H }, 21, here ? TEXT : LIGHT);
        } else {
            const pad_view* o = &in->pads[i];
            nx_draw_text(&d, pad_text[T_KIND + o->kind], 612, mid, 21, 300, TEXT);
            nx_draw_text(&d, o->via == PAD_VIA_RAIL ? pad_text[T_RAIL] : via[o->via & 3], 930, mid, 19, 130, here ? TEXT : DIM);
            if (i == in->active) nx_draw_text(&d, pad_text[T_ACTIVE], 1090, mid, 19, 130, GOLD);
        }
    }
    if (rows > VISIBLE) {
        const float h = VISIBLE * ROW_H, part = h * VISIBLE / (float)rows;
        nx_draw_box(&d, (nx_area){ 1231, LIST_Y + (h - part) * (float)m.top[m.tab] / (float)(rows - VISIBLE), 4, part }, 2, 0x4A5C8C, 255);
    }

    /* the buttons of this screen */
    if (!m.capture && !m.testing) {
        const struct { uint32_t b; int text; } hint[] = { { choose_button(kind, p->vertical), T_CHOOSE }, { back_button(kind, p->vertical), T_BACK },
            { m.tab == BUTTONS ? clear_button(kind, p->vertical) : 0, T_CLEAR } };
        at = 44;
        for (int i = 0; i < COUNT(hint); ++i) if (hint[i].b) at = nx_draw_text(&d, pad_text[hint[i].text], combo(&d, hint[i].b, at, 684, kind, p->vertical, TEXT, DEEP) + 10, 684, 20, 0, DIM) + 32;
        if (m.tab == SETTINGS) { at = badge(&d, "←", at, 684, TEXT, DEEP); at = badge(&d, "→", at + 4, 684, TEXT, DEEP); at = nx_draw_text(&d, pad_text[T_ADJUST], at + 10, 684, 20, 0, DIM) + 32; }
        badge(&d, button_name(single(kind) ? PAD_SL : PAD_L, kind, 0), 540, 54, TEXT, DEEP);
        if (in->docked) badge(&d, button_name(single(kind) ? PAD_SR : PAD_R, kind, 0), 1172, 54, TEXT, DEEP);
    } else {
        const nx_area b = { 592, LIST_Y + 120, 636, 190 };
        nx_draw_box(&d, grow(b, 2), 20, LIGHT, 255);
        nx_draw_box(&d, b, 18, CARD, 255);
        if (m.testing) {
            nx_draw_text(&d, pad_text[T_TEST], b.x + 28, b.y + 40, 26, 580, TEXT);
            nx_draw_text(&d, pad_text[T_TESTING], b.x + 28, b.y + 84, 20, 580, DIM);
            combo(&d, back_button(kind, p->vertical), b.x + 28, b.y + 134, kind, p->vertical, TEXT, DEEP);
            if (m.leave) nx_draw_box(&d, (nx_area){ b.x + 80, b.y + 131, 500 * fminf(1, (float)(in->ms - m.leave) / LEAVE_MS), 6 }, 3, GOLD, 255);
        } else {
            at = nx_draw_text(&d, pad_text[T_PRESS_FOR], b.x + 28, b.y + 40, 24, 320, TEXT);
            nx_draw_text(&d, action_name(m.row[BUTTONS]), at + 10, b.y + 40, 24, b.x + 610 - at, GOLD);
            at = nx_draw_text(&d, pad_text[T_PRESS_HOW], b.x + 28, b.y + 84, 19, 540, DIM);
            snprintf(number, sizeof number, "%d", (int)((CAPTURE_MS - (in->ms - m.since) + 999) / 1000));
            if (!m.got) nx_draw_text(&d, number, at + 8, b.y + 84, 19, 0, TEXT);
            combo(&d, m.got, b.x + 28, b.y + 138, kind, p->vertical, GOLD, DEEP);
        }
    }
    publish(&d);
}

int pad_menu_update(pad_config* c, const pad_menu_input* in)
{
    int did = 0;
    const pad_view* v = in->active >= 0 && in->active < in->count ? &in->pads[in->active] : NULL;
    const int kind = v ? v->kind : -1;
    pad_raw turned = { 0 };
    if (!m.open) return 0;
    if (kind != m.kind) {               /* another controller: its own settings, and nothing half done */
        m.kind = kind; m.capture = m.testing = 0; m.waiting = 1; m.leave = 0; m.was = ~0u;
        if (v) go(m.row[m.tab] < rows_of(kind, in->count) ? m.row[m.tab] : 0, rows_of(kind, in->count));
    }
    if (v) { turned = v->raw; pad_turn(&c->kind[kind], kind, &turned); }
    const uint32_t held = pad_with_sticks(&turned), fresh = held & ~m.was;
    m.was = held;
    if (m.waiting) { if (!held) m.waiting = 0; if (m.capture) m.since = in->ms; }
    else if (m.capture) {
        m.got |= held;
        if (m.got && !held) did |= captured(c, kind, in->ms);
        else if (!m.got && in->ms - m.since >= CAPTURE_MS) m.capture = 0;
        if (!m.capture) m.waiting = 1;
    } else if (m.testing) {
        if (held != back_button(kind, c->kind[kind].vertical)) m.leave = 0;
        else if (!m.leave) m.leave = in->ms;
        else if (in->ms - m.leave >= LEAVE_MS) { m.testing = 0; m.waiting = 1; m.leave = 0; }
    } else if (v) {
        const int vertical = c->kind[kind].vertical, rows = rows_of(kind, in->count), one = single(kind);
        const uint32_t up = B(LS_UP) | (one ? 0 : B(UP)), down = B(LS_DOWN) | (one ? 0 : B(DOWN)), left = B(LS_LEFT) | (one ? 0 : B(LEFT)), right = B(LS_RIGHT) | (one ? 0 : B(RIGHT));
        uint32_t press = fresh;
        if (fresh & (up | down | left | right)) m.repeat = in->ms + 420;
        else if (held & (up | down | left | right) && in->ms >= m.repeat) { m.repeat = in->ms + 90; press |= held & (up | down | left | right); }
        if (press & up) go(m.row[m.tab] - 1, rows);
        else if (press & down) go(m.row[m.tab] + 1, rows);
        else if (press & left) did |= side(c, kind, -1, in->ms);
        else if (press & right) did |= side(c, kind, 1, in->ms);
        if (fresh & (tab_button(kind, 0) | tab_button(kind, 1))) {
            m.tab = (m.tab + (fresh & tab_button(kind, 1) ? 1 : TABS - 1)) % TABS;
            go(m.row[m.tab] < rows_of(kind, in->count) ? m.row[m.tab] : 0, rows_of(kind, in->count));
        }
        else if (fresh & choose_button(kind, vertical)) did |= act(c, kind, in->ms);
        else if (fresh & clear_button(kind, vertical) && m.tab == BUTTONS) did |= clear(c, kind, in->ms);
        else if (fresh & (back_button(kind, vertical) | B(PLUS) | B(MINUS))) did |= PAD_MENU_CLOSED;
    }
    /* fingers: a tap chooses, a drag scrolls */
    if (in->fingers) {
        const float x = in->finger[0].x, y = in->finger[0].y;
        if (!m.down) { m.down = 1; m.from_y = y; m.from_top = m.top[m.tab]; m.dragged = 0; }
        m.x = x; m.y = y;
        if (fabsf(y - m.from_y) > 14) m.dragged = 1;
        const int rows = v ? rows_of(kind, in->count) : 0;
        if (m.dragged && rows > VISIBLE) m.top[m.tab] = clampi(m.from_top + (int)lroundf((m.from_y - y) / ROW_H), 0, rows - VISIBLE);
    } else if (m.down) {
        m.down = 0;
        if (m.capture || m.testing) { m.capture = m.testing = 0; m.waiting = 1; }
        else if (!m.dragged) did |= tapped(c, kind, v ? rows_of(kind, in->count) : 0, m.x, m.y, in->ms);
    }
    if (m.row[DEVICES] >= in->count) m.row[DEVICES] = 0;
    if (did & PAD_MENU_CLOSED) pad_menu_close(); else draw(c, in, v, &turned);
    return did;
}
