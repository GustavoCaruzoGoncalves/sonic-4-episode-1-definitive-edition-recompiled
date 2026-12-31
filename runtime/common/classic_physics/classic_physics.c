/* classic_physics.c -- what the player chose. No game knowledge here. */
#include "classic_physics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_choice = -1, s_used;       /* one word each: the menu may reload while the game reads */

void sonic4_classic_physics_reload(void)
{
    const char* v = getenv("SONIC4_PHYSICS");
    int choice = 0;
    if (v && *v && !getenv("PS3RECOMP_AUTO_BENCH")) {
        if (!strcmp(v, "megadrive")) choice = 1;
        else if (!strcmp(v, "mania")) choice = 2;
        else if (strcmp(v, "original")) fprintf(stderr, "[physics] SONIC4_PHYSICS: 'original', 'megadrive' or 'mania', not '%s'\n", v);
    }
    __atomic_store_n(&s_choice, choice, __ATOMIC_RELAXED);
    if (choice) fprintf(stderr, "[physics] %s\n", choice == 1 ? "Mega Drive" : "Sonic Mania");
}

int sonic4_classic_physics(void)
{
    if (__atomic_load_n(&s_choice, __ATOMIC_RELAXED) < 0) sonic4_classic_physics_reload();
    return __atomic_load_n(&s_choice, __ATOMIC_RELAXED);
}

int  sonic4_classic_physics_used(void) { return __atomic_load_n(&s_used, __ATOMIC_RELAXED); }
void sonic4_classic_physics_mark_used(void) { __atomic_store_n(&s_used, 1, __ATOMIC_RELAXED); }
void sonic4_classic_physics_reset_used(void) { __atomic_store_n(&s_used, 0, __ATOMIC_RELAXED); }
