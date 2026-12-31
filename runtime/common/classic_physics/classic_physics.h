/* classic_physics.h -- the player may choose to run and jump as in
 * Sonic Mania. Off unless asked for. docs/CLASSIC_PHYSICS.md.
 *
 *   SONIC4_PHYSICS=mania      its rules and its numbers
 *   SONIC4_PHYSICS=adapted    its rules with numbers for the acts of this game
 *                             anything else is the game's own
 */
#ifndef SONIC4_CLASSIC_PHYSICS_H
#define SONIC4_CLASSIC_PHYSICS_H
#ifdef __cplusplus
extern "C" {
#endif

/* 0 the game's own, 1 Mania, 2 adapted. */
int  sonic4_classic_physics(void);
/* Reads the choice again: the settings menu inside the game changed it. */
void sonic4_classic_physics_reload(void);

/* Whether any step of this act was played with it: such a result is not
 * comparable with the others and does not go to the rankings. */
int  sonic4_classic_physics_used(void);
void sonic4_classic_physics_mark_used(void);
void sonic4_classic_physics_reset_used(void);

#ifdef __cplusplus
}
#endif
#endif
