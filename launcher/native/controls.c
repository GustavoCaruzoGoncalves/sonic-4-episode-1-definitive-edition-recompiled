/* The physical controllers' settings (controls.conf), by the game's own code: the same
 * defaults, limits, file and texts, on every system. Reading and writing is Rust's,
 * and ui/controls.rs draws them. Only numbers and texts cross to Rust, so a change in the
 * game's structures cannot go unnoticed there. */
#include "pad_map.h"
#include "pad_text.h"
#include <string.h>

static pad_config s_conf;

/* In the order of `Field` in ui/controls.rs. */
enum { F_PRESET, F_VERTICAL, F_STICK, F_SENSITIVITY_L, F_SENSITIVITY_R, F_DEAD_L, F_DEAD_R, F_INVERT_X, F_INVERT_Y, F_VIBRATION, F_PAIR, F_ON_LOSS, F_COUNT };

static int* field(int kind, int f)
{
    pad_profile* p = &s_conf.kind[kind];
    int* const all[F_COUNT] = { &p->preset, &p->vertical, &p->stick, &p->sensitivity[0], &p->sensitivity[1], &p->dead_zone[0], &p->dead_zone[1],
                                &p->invert_x, &p->invert_y, &p->vibration, &s_conf.pair, &s_conf.pause_on_loss };
    return all[f];
}
static int valid(int kind, int f) { return kind >= 0 && kind < PAD_KINDS && f >= 0 && f < F_COUNT; }
static int valid_way(int kind, int action, int way) { return kind >= 0 && kind < PAD_KINDS && action >= 0 && action < ACT_COUNT && (way == 0 || way == 1); }

void controls_parse(const char* text) { pad_parse(&s_conf, text); }
/* kind: the only one to write, or -1 for all. Good until the next call; empty when it does not fit. */
const char* controls_print(int kind)
{
    static char text[PAD_TEXT_MAX];
    return pad_print(&s_conf, kind, text, sizeof text) ? text : "";
}
void controls_language(const char* language) { pad_text_language(language); }
int  controls_get(int kind, int f) { return valid(kind, f) ? *field(kind, f) : 0; }
void controls_set(int kind, int f, int value)
{
    if (!valid(kind, f)) return;
    *field(kind, f) = value;
    /* As the game does: a layout that is not the player's own follows how it is held. */
    if (f == F_PRESET || f == F_VERTICAL) pad_preset(&s_conf.kind[kind], kind, s_conf.kind[kind].preset);
}
void controls_reset(int kind) { if (valid(kind, 0)) pad_profile_defaults(&s_conf.kind[kind], kind); }

uint32_t controls_buttons(int kind, int action, int way) { return valid_way(kind, action, way) ? s_conf.kind[kind].map[action][way] : 0; }
void controls_bind(int kind, int action, int way, uint32_t buttons)
{
    if (!valid_way(kind, action, way) || action == ACT_MENU) return;
    s_conf.kind[kind].preset = PRESET_CUSTOM;           /* starts from the table in use */
    s_conf.kind[kind].map[action][way] = buttons;
}
uint32_t controls_available(int kind) { return pad_available(kind); }
int controls_conflict(int kind, int action, int way) { return valid_way(kind, action, way) ? pad_conflict(&s_conf.kind[kind], action, way) : -1; }

/* In the order of `Text` in ui/controls.rs. */
const char* controls_text(int which, int n)
{
    static const char* const plain[] = { "L1", "R1", "L2", "R2", "L3", "R3" };
    static const short id[] = { T_TOUCH_BUTTON, T_TAB_BUTTONS, T_PRESET, T_BY_POSITION, T_HOLD, T_SIDEWAYS, T_STICK, T_LEFT, T_SENSITIVITY_L, T_DEAD_L, T_SENSITIVITY, T_DEAD,
                                T_INVERT_X, T_INVERT_Y, T_VIBRATION, T_PAIR, T_ON_LOSS, T_RESET, T_SAME_AS, T_UNBOUND, T_KIND };
    enum { TEXTS = sizeof id / sizeof *id };
    if (which == TEXTS) return n == ACT_MENU ? pad_text[T_OPEN] : n >= ACT_L1 && n < ACT_MENU ? plain[n - ACT_L1] : n >= 0 && n < ACT_L1 ? pad_text[T_ACTION + n] : "";
    return which >= 0 && which < TEXTS && id[which] + n < T_COUNT ? pad_text[id[which] + n] : "";
}
