/* beta_levels.h -- the prototype's second acts of Casino Street and Lost Labyrinth. */
#ifndef SONIC4_BETA_LEVELS_H
#define SONIC4_BETA_LEVELS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { SONIC4_BETA_CASINO = 5, SONIC4_BETA_LABYRINTH = 9 };     /* the game's stage numbers */
/* Nonzero when `stage` is played with the prototype's map. SONIC4_BETA_LEVELS=1 is
 * set by the launcher only when the maps are really there. */
int sonic4_beta_act(unsigned stage);
void sonic4_beta_unavailable(void);     /* turns both off for this session */
#ifdef __cplusplus
}
/* The prototype's cart (guest_hooks.cpp), for the modules that hook the same functions. */
struct ppu_context;
void sonic4_beta_cart_step(ppu_context* ctx, void (*original)(ppu_context*));
bool sonic4_beta_cart_stopped(uint32_t player);
#endif
#endif
