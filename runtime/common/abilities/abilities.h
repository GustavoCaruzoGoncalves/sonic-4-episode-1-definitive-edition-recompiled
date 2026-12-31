/* abilities.h -- Drop Dash, Peel Out, the arms of the run and the Super Sonic music option.
 *
 * Configuration comes from the environment, written by the launcher or by the
 * settings menu inside the game:
 *
 *   SONIC4_DROP_DASH=square     Drop Dash on Square, homing attack on Cross
 *   SONIC4_DROP_DASH=jump       Drop Dash on Cross, homing attack on Square
 *   SONIC4_PEEL_OUT=1           look up and press the jump button
 *   SONIC4_RUN_STYLE=top        at top speed Sonic runs with his hands thrown behind
 *   SONIC4_RUN_STYLE=always     so he does whenever he runs
 *   SONIC4_SUPER_MUSIC=stage    keep the stage music while Super Sonic
 *
 * Without a variable the original game is what runs. The commands are the
 * game's own buttons, so any controller or keyboard that plays it can do them.
 * The benchmark (PS3RECOMP_AUTO_BENCH) always runs without the abilities
 * and with the original run.
 */
#ifndef SONIC4_ABILITIES_H
#define SONIC4_ABILITIES_H

#ifdef __cplusplus
extern "C" {
#endif

#define SONIC4_ABILITY_DROP_DASH 1u
#define SONIC4_ABILITY_PEEL_OUT  2u

/* Abilities that are on, as a mask. */
unsigned sonic4_abilities_enabled(void);
/* Drop Dash on the jump button; the homing attack is then on Square. */
int      sonic4_drop_dash_on_jump(void);
int      sonic4_keep_stage_music(void);
/* How Sonic holds his arms when he runs. Only a look: it moves nothing. */
enum { SONIC4_RUN_ORIGINAL, SONIC4_RUN_BACK_AT_TOP_SPEED, SONIC4_RUN_BACK_ALWAYS };
int      sonic4_run_style(void);
/* The variables changed: read them again. */
void     sonic4_abilities_reload(void);

/* Abilities that moved the player since the act started, as a mask. */
unsigned sonic4_abilities_used(void);
void     sonic4_abilities_mark_used(unsigned abilities);
void     sonic4_abilities_reset_used(void);

#ifdef __cplusplus
}
#endif
#endif
