/* guest_hooks.cpp -- tells the online client about every finished act of Sonic 4 Episode I
 * (NPEB00153, EBOOT 01.00).
 *
 * 000B3EB8 runs once on the results screen and moves the result into the save's records. The
 * original runs unchanged; the values it used are only read. Nothing here waits: the result is
 * handed to another thread.
 */
#include "ppu_recomp.h"
#include "online_ranking.h"
#ifdef SONIC4_BETA_LEVELS
#include "../beta_levels/beta_levels.h"
#endif
#ifdef SONIC4_ABILITIES
#include "abilities.h"
#endif
#ifdef SONIC4_CLASSIC_PHYSICS
#include "classic_physics.h"
#endif

#include <cstdlib>

typedef void (*guest_fn)(ppu_context*);
#define SONIC4_UW_HOOK(address) \
    extern "C" void sonic4_uw_##address(ppu_context* ctx, guest_fn original)

namespace {

constexpr uint32_t GAME_FLAGS = 0x003C3E5C;
constexpr uint32_t GAME_STATE = 0x003C5684;
constexpr uint32_t FLAG_SUPER_SONIC = 1u << 19, FLAG_CLEARED = 1u << 16;
constexpr uint32_t TAG_KIND = 0x00330A48, TAG_SUBKIND = 0x003C55DC;

/* The number the game sends beside a record, as 00128D78 works it out. */
uint32_t record_tag()
{
    const uint32_t kind = vm_read32(TAG_KIND);
    if (kind == 1u) return vm_read32(TAG_SUBKIND) ? 3u : 1u;
    return kind <= 2u ? kind : 3u;
}

constexpr uint32_t STAGE_ID = GAME_STATE + 0x18;

struct Install { Install() { online_ranking_install(); } } install;

}  // namespace

extern "C" { extern volatile unsigned sonic4_stage_steps; }   /* ultrawide/guest_hooks.cpp */

volatile int online_at_title;                       /* set by the title, title_hooks.cpp */

/* The stage counts as being played until it has stood still for two minutes: a pause. */
int online_stage_now(void)
{
    static unsigned steps;
    static int still = 1000;
    const unsigned now = sonic4_stage_steps;
    if (online_at_title) { online_at_title = 0; steps = now; still = 1000; }
    if (now != steps) { steps = now; still = 0; }
    else if (still < 1000) still++;
    if (still > 120) return -1;
    const uint32_t id = vm_read16(STAGE_ID);
    return id < 16 ? (int)id : id <= 20 ? 16 : id <= 27 ? (int)id - 4 : -1;
}

SONIC4_UW_HOOK(000B3EB8)
{
    const uint32_t results = (uint32_t)ctx->gpr[3];
    const uint32_t flags = vm_read32(GAME_FLAGS);
    online_act_end end = {};
    end.stage_id = vm_read16(results + 0x1F8);
    end.mode = vm_read32(GAME_STATE + 0x14);
    end.frames = vm_read32(GAME_STATE + 0x28);
    end.time_bonus = vm_read32(results + 0x1A0);
    end.ring_bonus = vm_read32(results + 0x1A8);
    end.score = vm_read32(results + 0x1AC);
    end.base = vm_read32(results + 0x1B0);
    end.super_sonic = (flags & FLAG_SUPER_SONIC) != 0;
    end.cleared = (flags & FLAG_CLEARED) != 0;
    end.tag = record_tag();
#ifdef SONIC4_ABILITIES
    end.abilities = (uint32_t)sonic4_abilities_used() & 3u;
#endif
    online_adopt_achievements();
    original(ctx);
    bool unranked = false;
#ifdef SONIC4_BETA_LEVELS
    unranked = unranked || sonic4_beta_act(end.stage_id);           /* another map: not the act of the rankings */
#endif
    /* Mods with scripts, patches or other levels: not comparable. The launcher says so. */
    static const bool mods = getenv("SONIC4_MODS_PLAY") != nullptr;
    unranked = unranked || mods;
#ifdef SONIC4_CLASSIC_PHYSICS
    unranked = unranked || sonic4_classic_physics_used();           /* other rules of movement: not comparable */
#endif
    if (unranked) { online_ranking_act_unranked(&end); return; }
    online_ranking_act_end(&end);
}
