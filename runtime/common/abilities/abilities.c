/* abilities.c -- what the player chose. No game knowledge here. */
#include "abilities.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LOADED = 1u << 8, ON_JUMP = 1u << 9, STAGE_MUSIC = 1u << 10, RUN_SHIFT = 11 };
static unsigned s_cfg, s_used;      /* one word: the menu may reload while the game reads */

void sonic4_abilities_reload(void)
{
    const char* drop = getenv("SONIC4_DROP_DASH");
    const char* peel = getenv("SONIC4_PEEL_OUT");
    const char* run = getenv("SONIC4_RUN_STYLE");
    const char* music = getenv("SONIC4_SUPER_MUSIC");
    unsigned c = LOADED;
    if (music && !strcmp(music, "stage")) c |= STAGE_MUSIC;
    if (!getenv("PS3RECOMP_AUTO_BENCH")) {
        if (drop && !strcmp(drop, "square")) c |= SONIC4_ABILITY_DROP_DASH;
        else if (drop && !strcmp(drop, "jump")) c |= SONIC4_ABILITY_DROP_DASH | ON_JUMP;
        else if (drop && *drop) fprintf(stderr, "[abilities] SONIC4_DROP_DASH: 'square' or 'jump', not '%s'\n", drop);
        if (peel && !strcmp(peel, "1")) c |= SONIC4_ABILITY_PEEL_OUT;
        if (run && !strcmp(run, "top")) c |= (unsigned)SONIC4_RUN_BACK_AT_TOP_SPEED << RUN_SHIFT;
        else if (run && !strcmp(run, "always")) c |= (unsigned)SONIC4_RUN_BACK_ALWAYS << RUN_SHIFT;
        else if (run && *run) fprintf(stderr, "[abilities] SONIC4_RUN_STYLE: 'top' or 'always', not '%s'\n", run);
    }
    __atomic_store_n(&s_cfg, c, __ATOMIC_RELAXED);
    if (c != LOADED)
        fprintf(stderr, "[abilities] drop dash %s, peel out %s, arms behind: %s, super sonic music: %s\n",
                !(c & SONIC4_ABILITY_DROP_DASH) ? "off" : c & ON_JUMP ? "on jump" : "on square",
                c & SONIC4_ABILITY_PEEL_OUT ? "on" : "off",
                !(c >> RUN_SHIFT) ? "never" : c >> RUN_SHIFT == SONIC4_RUN_BACK_ALWAYS ? "when he runs" : "at top speed", c & STAGE_MUSIC ? "stage" : "special");
}

static unsigned config(void)
{
    if (!(__atomic_load_n(&s_cfg, __ATOMIC_RELAXED) & LOADED)) sonic4_abilities_reload();
    return __atomic_load_n(&s_cfg, __ATOMIC_RELAXED);
}

unsigned sonic4_abilities_enabled(void) { return config() & (SONIC4_ABILITY_DROP_DASH | SONIC4_ABILITY_PEEL_OUT); }
int sonic4_drop_dash_on_jump(void) { return (config() & ON_JUMP) != 0; }
int sonic4_keep_stage_music(void) { return (config() & STAGE_MUSIC) != 0; }
int sonic4_run_style(void) { return (int)(config() >> RUN_SHIFT); }

unsigned sonic4_abilities_used(void) { return __atomic_load_n(&s_used, __ATOMIC_RELAXED); }
void sonic4_abilities_mark_used(unsigned a) { __atomic_fetch_or(&s_used, a, __ATOMIC_RELAXED); }
void sonic4_abilities_reset_used(void) { __atomic_store_n(&s_used, 0u, __ATOMIC_RELAXED); }
