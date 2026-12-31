/* classic_guest.h -- between the two modules that work on the player: the
 * abilities own his hooks and call the physics from them. */
#ifndef SONIC4_CLASSIC_GUEST_H
#define SONIC4_CLASSIC_GUEST_H
#include <cstdint>

extern "C" {
void sonic4_classic_created(void);
/* After the abilities took their step, before the game decides. */
void sonic4_classic_before_decide(ppu_context* ctx, uint32_t player);
int  sonic4_drop_dash_charging(void);           /* abilities/guest_hooks.cpp */
}
#endif
