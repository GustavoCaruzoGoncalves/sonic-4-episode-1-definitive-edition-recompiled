/* From the buttons of a controller to the ones the game knows, by a table the player can
 * change. No platform here: whoever reads the devices says what kind of controller it is
 * and what is held, and gets PS3 buttons and a stick back. Each kind has its own settings. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Buttons by what is printed on them, so they mean the same however the controller is held. */
enum { PAD_A, PAD_B, PAD_X, PAD_Y, PAD_L3, PAD_R3, PAD_L, PAD_R, PAD_ZL, PAD_ZR, PAD_PLUS, PAD_MINUS, PAD_LEFT, PAD_UP, PAD_RIGHT, PAD_DOWN,
       PAD_SL, PAD_SR, PAD_LS_LEFT, PAD_LS_UP, PAD_LS_RIGHT, PAD_LS_DOWN, PAD_RS_LEFT, PAD_RS_UP, PAD_RS_RIGHT, PAD_RS_DOWN, PAD_BUTTONS };
#define PAD_BIT(b) (1u << (b))
#define PAD_REAL   (PAD_BIT(PAD_LS_LEFT) - 1u)          /* without the directions of the sticks */
enum { PAD_HANDHELD, PAD_PAIR, PAD_ONLY_LEFT, PAD_ONLY_RIGHT, PAD_PRO, PAD_OTHER, PAD_KINDS };
/* What the game does. The first sixteen are buttons of the PS3 controller, the last opens the options. */
enum { ACT_JUMP, ACT_ACTION, ACT_BACK, ACT_SUPER, ACT_PAUSE, ACT_SELECT, ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_L1, ACT_R1, ACT_L2, ACT_R2, ACT_L3, ACT_R3,
       ACT_MENU, ACT_COUNT };
enum { PRESET_POSITION, PRESET_LETTERS, PRESET_CUSTOM };  /* jump on the lower button; on the one marked A; the player's own */
enum { STICK_LEFT, STICK_RIGHT, STICK_BOTH };
enum { PAD_COMBO_MAX = 3 };
typedef struct {
    uint32_t map[ACT_COUNT][2];         /* all of these held together; 0: nothing. Two ways to do each thing */
    int preset, vertical;               /* vertical: a single Joy-Con held upright */
    int stick, sensitivity[2], dead_zone[2], invert_x, invert_y, vibration;     /* percent */
} pad_profile;
typedef struct { pad_profile kind[PAD_KINDS]; int pair, pause_on_loss; } pad_config;
typedef struct { uint32_t buttons; int x[2], y[2]; } pad_raw;    /* sticks -32767..32767 as the device says, up is positive */
typedef struct { unsigned buttons; uint8_t lx, ly; int menu, moved; } pad_out;       /* CELL_PAD_CTRL_* bits */

void     pad_defaults(pad_config* c);
void     pad_profile_defaults(pad_profile* p, int kind);
void     pad_preset(pad_profile* p, int kind, int preset);          /* the table only */
uint32_t pad_available(int kind);                                   /* buttons this kind has */
/* The sticks as the player sees them: a single Joy-Con on its side is turned. */
void     pad_turn(const pad_profile* p, int kind, pad_raw* raw);
uint32_t pad_with_sticks(const pad_raw* turned);                    /* the buttons, and the sticks pushed far as buttons */
void     pad_apply(const pad_profile* p, const pad_raw* turned, pad_out* out);
int      pad_conflict(const pad_profile* p, int action, int slot);  /* another action with the same buttons, or -1 */
int      pad_missing(const pad_profile* p, int kind, int action, int slot);       /* asks for a button this kind lacks */
enum { PAD_TEXT_MAX = 16384 };                                      /* a whole file */
void     pad_parse(pad_config* c, const char* text);                /* over the defaults */
int      pad_print(const pad_config* c, int kind, char* out, size_t size);       /* kind: only that one, or -1 for all. 0: no room */
int      pad_load(pad_config* c, const char* path);                 /* 0: no file, defaults */
int      pad_save(const pad_config* c, const char* path);           /* 1: saved */
extern const char* const pad_button_name[PAD_BUTTONS];
extern const char* const pad_kind_name[PAD_KINDS];
extern const char* const pad_action_name[ACT_COUNT];
#ifdef __cplusplus
}
#endif
