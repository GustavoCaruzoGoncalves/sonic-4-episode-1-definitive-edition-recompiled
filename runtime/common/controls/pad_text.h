/* The texts of the controller options, in the languages of the launcher. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
enum { T_TITLE, T_TAB_BUTTONS, T_TAB_SETTINGS, T_TAB_DEVICES,
       T_KIND, T_ACTION = T_KIND + 6, T_OPEN = T_ACTION + 10,       /* the kinds, the actions with a name, opening this */
       T_PRESET, T_BY_POSITION, T_BY_LETTER, T_CUSTOM, T_HOLD, T_SIDEWAYS, T_UPRIGHT, T_STICK, T_LEFT, T_RIGHT, T_BOTH,
       T_SENSITIVITY_L, T_SENSITIVITY_R, T_DEAD_L, T_DEAD_R, T_SENSITIVITY, T_DEAD, T_INVERT_X, T_INVERT_Y, T_VIBRATION, T_PAIR, T_ON_LOSS, T_TEST, T_RESET, T_RESET_DONE,
       T_YES, T_NO, T_PRESS_FOR, T_PRESS_HOW, T_SAME_AS, T_MISSING, T_UNBOUND, T_TOO_MANY, T_OPPOSITE, T_NEED_TWO, T_KEEP, T_TESTING,
       T_ACTIVE, T_BATTERY, T_RAIL, T_NONE, T_IN_GAME, T_MAIN, T_OTHER_WAY, T_CHOOSE, T_BACK, T_CLEAR, T_ADJUST, T_LOST, T_TOUCH_BUTTON,
       T_ICONS, T_TOUCH_LOOK, T_AUTO, T_GENERIC, T_GENERIC_PAD, T_LETTERS, T_CLASSIC,
       T_RESUME, T_TOUCH, T_PANEL_SHOW, T_PANEL_HIDE, T_LAUNCHER, T_LEAVING,        /* the quick menu */
       T_COUNT };
extern const char* const* pad_text;             /* the chosen language */
void pad_text_language(const char* code);       /* "pt", "pt-BR", "zh_TW"; English if there is none */
#ifdef __cplusplus
}
#endif
