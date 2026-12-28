/* guest_hooks.cpp -- tells the online client about every finished act of Sonic 4 Episode I
 * (NPEB00153, EBOOT 01.00).
 *
 * 000B3EB8 runs once on the results screen and moves the result into the save's records. The
 * original runs unchanged; the values it used are only read. Nothing here waits: the result is
 * handed to another thread.
 */
#include "ppu_recomp.h"
#include "online_ranking.h"
#ifdef SONIC4_ABILITIES
#include "abilities.h"
#endif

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

struct Install { Install() { online_ranking_install(); } } install;

}  // namespace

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
    original(ctx);
    online_ranking_act_end(&end);
}
