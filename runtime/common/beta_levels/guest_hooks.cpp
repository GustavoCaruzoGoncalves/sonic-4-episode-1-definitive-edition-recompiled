/* guest_hooks.cpp -- rules of the prototype's second acts of Casino Street and
 * Lost Labyrinth (docs/BETA_LEVELS.md).
 *
 * Their maps come from the player's own copy of the prototype. Everything the
 * maps place is still in the retail game; what changed is how the drawing treats
 * those acts:
 *  - Lost Labyrinth is dark around the torch and Casino Street lights the card
 *    road. The prototype's acts have neither, so while one of them is played those
 *    two passes see the first act of the same zone.
 *  - the scenery behind Lost Labyrinth is skipped on the stretches of each retail
 *    act where walls hide it. They mean nothing on another map: always draw it.
 *  - each act loads only the objects its retail map places. The prototype's Casino
 *    Street act has no cards, but it has stoppers and slots, as the third act does.
 */
#include "ppu_recomp.h"
#include "beta_levels.h"
#include "../abilities/guest_run.h"
#include "ps3emu/../../runtime/memory/vm.h"     /* vm_commit */

#include <cstdio>
#include <cstring>

namespace {
constexpr uint32_t STAGE_ID = 0x003C5684 + 0x18;    /* u16 */
constexpr uint32_t PLACING_SCENERY = 0x000BE294;    /* the call made by 000BE244 */

/* The player. */
constexpr uint32_t P_MOVE = 0x38, P_DISPLAY = 0x3C, P_CHARACTER = 0x1660, P_FLAGS = 0x1678;
constexpr uint32_t FLAG_SUPER = 0x4000, FLAG_PINBALL = 0x20000, MOVE_ON_FOOT = 0x40000;

bool pinball_act()
{
    const uint16_t stage = vm_read16(STAGE_ID);
    return stage == SONIC4_BETA_CASINO && sonic4_beta_act(stage);
}

void as_first_act(ppu_context* ctx, guest_fn original)
{
    const uint16_t stage = vm_read16(STAGE_ID);
    if (!sonic4_beta_act(stage)) return original(ctx);
    vm_write16(STAGE_ID, (uint16_t)(stage - 1));
    original(ctx);
    vm_write16(STAGE_ID, stage);
}
}

/* ---- the files ----------------------------------------------------------- */
/* The game has a list of files per act: {path, ...} of 20 bytes. The launcher
 * adds the prototype's maps to the archive as G_BETA2/MAP and G_BETA3/MAP, beside
 * the retail G_ZONE2/MAP and G_ZONE3/MAP that the other acts keep using. */
constexpr uint32_t ACT_FILES = 0x00300470;          /* {list, count} per act */
constexpr uint32_t ACT_OBJECTS = 0x00300658;        /* {list, count} per act: the archives of its objects */
constexpr uint32_t FREE_MODELS = 0x00305CFC, MAKE_MODELS = 0x00305D74;  /* a function per act */
constexpr uint32_t GUEST_NAMES = 0x5A010000, GUEST_NAMES_SIZE = 0x1000;

/* The object lists of the third act in place of the retail second act's. With the
 * latter, placing event 141, 142 or 172 reads a model that was never made. */
static void use_prototype_objects()
{
    constexpr uint32_t act = SONIC4_BETA_CASINO, like = act + 1;
    vm_write32(ACT_OBJECTS + 8 * act, vm_read32(ACT_OBJECTS + 8 * like));
    vm_write32(ACT_OBJECTS + 8 * act + 4, vm_read32(ACT_OBJECTS + 8 * like + 4));
    vm_write32(FREE_MODELS + 4 * act, vm_read32(FREE_MODELS + 4 * like));
    vm_write32(MAKE_MODELS + 4 * act, vm_read32(MAKE_MODELS + 4 * like));
}

static void use_prototype_maps()
{
    static bool done;
    if (done || !sonic4_beta_act(SONIC4_BETA_CASINO)) return;
    done = true;
    if (vm_commit(GUEST_NAMES, GUEST_NAMES_SIZE) != 0) {
        fprintf(stderr, "[beta] no guest memory: the retail acts stay\n");
        sonic4_beta_unavailable();
        return;
    }
    use_prototype_objects();
    uint32_t to = GUEST_NAMES, changed = 0;
    constexpr uint32_t acts[] = { SONIC4_BETA_CASINO, SONIC4_BETA_LABYRINTH };
    for (const uint32_t act : acts) {
        const uint32_t list = vm_read32(ACT_FILES + 8 * act), count = vm_read32(ACT_FILES + 8 * act + 4);
        for (uint32_t i = 0; i < count && i < 32; i++) {
            const uint32_t entry = list + 20 * i;
            char path[64];
            unsigned n = 0;
            const uint32_t from = vm_read32(entry);
            while (n < sizeof path - 1 && (path[n] = (char)vm_read8(from + n))) n++;
            path[n] = 0;
            if (strncmp(path, "G_ZONE", 6) || strncmp(path + 7, "/MAP/", 5)) continue;
            memcpy(path + 2, "BETA", 4);
            for (unsigned k = 0; k <= n; k++) vm_write8(to + k, (uint8_t)path[k]);
            vm_write32(entry, to);
            to += (n + 4) & ~3u;
            changed++;
        }
    }
    if (changed == 12) fprintf(stderr, "[beta] prototype acts in place\n");
    else fprintf(stderr, "[beta] ERROR: %u of 12 files found\n", changed);
}

SONIC4_UW_HOOK(00052640) { use_prototype_maps(); original(ctx); }   /* the files of an act are asked for */

/* ---- the drawing --------------------------------------------------------- */
SONIC4_UW_HOOK(00094954) { as_first_act(ctx, original); }   /* the picture that holds the light */
SONIC4_UW_HOOK(000957E4) { as_first_act(ctx, original); }   /* laying it over the act */

SONIC4_UW_HOOK(000BB964)                                    /* the scenery asks "which act is this?" */
{
    const uint32_t from = (uint32_t)ctx->lr;
    original(ctx);
    if (from == PLACING_SCENERY && sonic4_beta_act(vm_read16(STAGE_ID)))
        ctx->gpr[3] = 0xFFFF;                               /* one without hidden stretches */
}

/* Casino Street's act is a pinball table and Sonic is the ball from the start. The
 * retail game kept what such a player does and lost the two calls that begin and
 * end it; these are the prototype's. */
SONIC4_UW_HOOK(0008E500)                                    /* a player is created */
{
    finish(original, ctx);
    const uint32_t p = (uint32_t)ctx->gpr[3];
    if (!p || !pinball_act()) return;
    const uint32_t flags = vm_read32(p + P_FLAGS);
    vm_write8(p + P_CHARACTER, flags & FLAG_SUPER ? 4 : 3);
    vm_write32(p + P_FLAGS, flags | FLAG_PINBALL);
    vm_write32(p + P_MOVE, vm_read32(p + P_MOVE) & ~MOVE_ON_FOOT);
    {
        guest_call call(ctx);
        call(func_000962D8, p);                             /* what each sequence allows */
        call(func_0008B198, p);                             /* speeds */
        call(func_0008C704, p, 39);                         /* curled up */
    }
    vm_write32(p + P_DISPLAY, vm_read32(p + P_DISPLAY) | 4);
}

static void end_pinball(ppu_context* ctx)
{
    const uint32_t p = (uint32_t)ctx->gpr[3], flags = vm_read32(p + P_FLAGS);
    if (!pinball_act() || !(flags & FLAG_PINBALL)) return;
    vm_write8(p + P_CHARACTER, flags & FLAG_SUPER ? 1 : 0);
    vm_write32(p + P_FLAGS, flags & ~FLAG_PINBALL);
    vm_write32(p + P_MOVE, vm_read32(p + P_MOVE) | MOVE_ON_FOOT);
    guest_call call(ctx);
    call(func_000962D8, p);
    call(func_0008B198, p);
}
SONIC4_UW_HOOK(0008DED0) { end_pinball(ctx); original(ctx); }   /* he passes the goal */
SONIC4_UW_HOOK(00099B54) { end_pinball(ctx); original(ctx); }   /* he starts the act again */

SONIC4_UW_HOOK(0008DD3C)                                    /* Super Sonic runs out of rings */
{
    const uint32_t p = (uint32_t)ctx->gpr[3];
    finish(original, ctx);
    if (!pinball_act() || !(vm_read32(p + P_FLAGS) & FLAG_PINBALL)) return;
    vm_write8(p + P_CHARACTER, 3);                          /* the original only knows Sonic on foot or in a cart */
    guest_call call(ctx);
    call(func_000962D8, p);
    call(func_0008B198, p);
}
