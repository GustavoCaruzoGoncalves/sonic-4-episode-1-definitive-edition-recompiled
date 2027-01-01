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

/* ---- the cart of Lost Labyrinth ------------------------------------------ */
/* In the prototype the cart has no engine: leaning the controller turns the way
 * down for it, and it rolls. The retail game kept everything that follows that
 * angle and lost the three places that made the ride: what turns it (0008F824), and
 * the speed on the rails (00096A70) and in the air (00096FF4), which became a cart
 * that only runs to the right. These are the prototype's rules. It only listened to
 * the motion sensor; here left and right also lean, all the way. */
namespace {
constexpr uint32_t CAMERA = 0x003C3E5C, C_PLAYER = 0x14, C_DOWN = 0x6A;    /* down: 65536 to a turn */
constexpr uint32_t CAMERA_KEEPS_LEVEL = 0x100000;
constexpr uint32_t SPEED_ON_SLOPE = 0x0009B92C;         /* the call made by 0009AE60 */
constexpr uint32_t P_DIRECTION = 0x58, P_FALL_X = 0xB0, P_SPEED = 0xE0, P_STILL = 0xE4, P_QUADRANT = 0xE6;
constexpr uint32_t P_HITS = 0x1C, P_SEQUENCE = 0x166C, P_FLAGS2 = 0x167C, P_TOUCH = 0x1680;
constexpr uint32_t P_COASTING = 0x16E4, P_GAIN = 0x16E8, P_TOP = 0x16EC, P_LOSS = 0x16F0, P_SLOPE_TOP = 0x1718;
constexpr uint32_t P_OVER_TOP = 0x1720, P_AIR_GAIN = 0x1724, P_AIR_TOP = 0x1728, P_AIR_LOSS = 0x172C;
constexpr uint32_t P_AIR_EASE = 0x174C, P_EASE = 0x1750, P_SPIN = 0x1768, P_OLD_QUADRANT = 0x1810;
constexpr uint32_t P_DOWN = 0x1818, P_LAST_DOWN = 0x181C, P_TIP_ARG = 0x1828, P_OLD_DIRECTION = 0x182C;
constexpr uint32_t P_HELD = 0x18AE, P_LEAN = 0x18B8, P_STICK = 0x18BC;
constexpr uint32_t FLAG_TRUCK = 0x40000, FLAG_LEVEL = 0x1000000, FLAG_HALF = 0x4000000, FLAG_FREE = 0x8000000;
constexpr uint32_t TIPPED = 0x40000, TIPPED_SIDE = 0x40000000, TIPPED_OVER = 0x80000000;
constexpr uint32_t ON_GROUND = 1, HELD_RIGHT = 0x20, HELD_LEFT = 0x80;
constexpr int FULL_LEAN = 0x2000, NO_LEAN = 0x400, TURN_PER_STEP = 0x200;

uint16_t g_tip_side;                                    /* which way it was turned when it tipped */

int32_t word(uint32_t at) { return (int32_t)vm_read32(at); }
int32_t size_of(int32_t v) { return v < 0 ? -v : v; }
int32_t within(int32_t v, int32_t top) { return v < -top ? -top : v > top ? top : v; }

bool in_cart(uint32_t p)
{
    const uint16_t stage = vm_read16(STAGE_ID);
    return p && stage == SONIC4_BETA_LABYRINTH && sonic4_beta_act(stage) && vm_read32(p + P_FLAGS) & FLAG_TRUCK;
}

/* The game's own arithmetic, 4096 = 1. */
struct cart_math {
    explicit cart_math(ppu_context* c) : call(c) {}
    int32_t run(guest_fn f, int32_t a, int32_t b) { return (int32_t)call(f, (int64_t)a, (int64_t)b); }
    int32_t times(int32_t a, int32_t b) { return run(func_00126CC0, a, b); }
    int32_t slower(int32_t v, int32_t by) { return run(func_000E33B0, v, by); }
    int32_t faster(int32_t v, int32_t by, int32_t top) { return (int32_t)call(func_000E3464, (int64_t)v, (int64_t)by, (int64_t)top); }
    int32_t sine(uint16_t angle) { return (int32_t)call(func_00126DA8, (uint64_t)angle); }
    /* What is left of a gain as `v` goes from `from` to `top`. */
    int32_t eased(int32_t gain, int32_t v, int32_t from, int32_t top)
    {
        int32_t lost = 0;
        if (v > from) {
            const int32_t part = top == from ? 0x1001 : run(func_00126CE8, v - from, top - from);
            lost = part > 0x1000 ? 0xF80 : (part * 0xF80) >> 12;
        }
        return gain - times(gain, lost);
    }
    guest_call call;
};

uint16_t cart_tilt(uint32_t p)                          /* of the cart, as seen with "down" down */
{
    return (uint16_t)(vm_read16(p + P_QUADRANT) - vm_read16(CAMERA + C_DOWN) + vm_read16(p + P_DIRECTION));
}

bool keeps_level(uint32_t p)
{
    return vm_read32(CAMERA) & CAMERA_KEEPS_LEVEL || vm_read32(p + P_FLAGS) & FLAG_LEVEL;
}

int32_t lean_of(uint32_t p)                             /* to the right is positive */
{
    const int32_t stick = vm_read32(STAGE_ID - 0x14) & 1 ? word(p + P_STICK) / 4 : 0;   /* or the buttons: all the way */
    if (stick) return within(stick, FULL_LEAN);
    const int32_t sensor = word(p + P_LEAN);
    return size_of(sensor) > NO_LEAN ? within(sensor, FULL_LEAN) : 0;
}

void turn_down(uint32_t p)
{
    const int32_t lean = lean_of(p);
    const float slowness = 131072.0f / ((float)size_of(word(p + P_SPEED)) * (1.0f / 32768) + 1.0f);
    int32_t turn = (size_of(lean) >> 1) * size_of(lean) / (int32_t)slowness;
    if (lean > 0) turn = -turn;

    const uint32_t flags2 = vm_read32(p + P_FLAGS2);
    if (flags2 & TIPPED) {                              /* on its back: only the way that puts it up again */
        if (!(flags2 & TIPPED_SIDE)) turn = 0;
        else if (g_tip_side > 0x4000 && g_tip_side < 0x8000 && turn < 0) turn = 0;
        else if (g_tip_side > 0x8000 && g_tip_side < 0xC000 && turn > 0) turn = 0;
    }
    if (keeps_level(p)) turn = (int16_t)cart_tilt(p);
    turn = within(turn, TURN_PER_STEP);
    const uint32_t down = vm_read32(p + P_DOWN) + (uint32_t)turn;
    vm_write32(p + P_DOWN, down);
    vm_write16(CAMERA + C_DOWN, (uint16_t)down);
}

bool upside_down(uint16_t tilt) { return tilt > 0x6B00 && tilt < 0x9500; }
}

/* 0008F824, a player's step before he moves. abilities/guest_hooks.cpp has its hook. */
void sonic4_beta_cart_step(ppu_context* ctx, void (*original)(ppu_context*))
{
    const uint32_t p = (uint32_t)ctx->gpr[3];
    if (!in_cart(p)) return finish(original, ctx);
    const uint16_t before = vm_read16(p + P_OLD_QUADRANT);
    vm_write16(p + P_OLD_QUADRANT, 1);                      /* never a quadrant: did it get to the cart? */
    finish(original, ctx);
    if (vm_read16(p + P_OLD_QUADRANT) == 1) {
        vm_write16(p + P_OLD_QUADRANT, before);
        return;
    }
    if (!in_cart(p)) return;

    const uint16_t quadrant = vm_read16(p + P_OLD_QUADRANT), direction = vm_read16(p + P_OLD_DIRECTION);
    vm_write16(p + P_QUADRANT, quadrant);                   /* undo the retail game's choice of quadrant */
    vm_write16(p + P_DIRECTION, direction);
    const bool ground = vm_read32(p + P_MOVE) & ON_GROUND;
    if (vm_read32(p + P_SEQUENCE) != 39 && (ground || !(vm_read32(p + P_TOUCH) & 0x100))) turn_down(p);

    const uint16_t down = ground ? vm_read16(CAMERA + C_DOWN) : vm_read16(p + P_LAST_DOWN);
    const uint16_t now = (uint16_t)((down + 0x2000) & 0xC000);
    vm_write16(p + P_QUADRANT, now);
    vm_write16(p + P_DIRECTION, (uint16_t)(direction - (now - quadrant)));

    const uint16_t tilt = cart_tilt(p);
    uint32_t flags2 = vm_read32(p + P_FLAGS2);
    guest_call call(ctx);
    if (ground) {
        if (vm_read32(p + P_TOUCH) & 0x18 || !upside_down(tilt)) {
            if (!(flags2 & TIPPED)) g_tip_side = tilt;
        } else if (vm_read16(p + P_DIRECTION) == direction) {
            vm_write32(p + P_SPEED, 0);
            if (!(flags2 & TIPPED)) {
                vm_write32(p + P_FLAGS2, flags2 | TIPPED);
                call(func_000A0DA4, p, vm_read32(p + P_TIP_ARG));
                call(func_0008B198, p);
                flags2 = vm_read32(p + P_FLAGS2);
            }
        }
    }
    if ((flags2 & (TIPPED | TIPPED_SIDE)) == (TIPPED | TIPPED_SIDE) && (!ground || !upside_down(tilt))) {
        vm_write32(p + P_FLAGS, vm_read32(p + P_FLAGS) | 1);
        call(func_0008B198, p);
        flags2 = vm_read32(p + P_FLAGS2);
    }
    if (flags2 & TIPPED_OVER) {
        vm_write32(p + P_HITS, 0);
        vm_write32(p + P_FLAGS2, flags2 & ~(TIPPED | TIPPED_SIDE | TIPPED_OVER));
        vm_write16(p + 0x15CE, 0);
        call(func_0008B198, p);
    }
}

/* 0009AE60, he moves: not with the cart on its back. classic_physics/guest_hooks.cpp has its hook. */
bool sonic4_beta_cart_stopped(uint32_t p)
{
    return in_cart(p) && vm_read32(p + P_MOVE) & ON_GROUND && vm_read32(p + P_FLAGS2) & TIPPED;
}

SONIC4_UW_HOOK(00096A70)                                    /* the cart's speed on the rails */
{
    const uint32_t p = (uint32_t)ctx->gpr[3];
    if (!in_cart(p)) return original(ctx);
    if (vm_read32(p + P_FLAGS2) & TIPPED) return;
    cart_math m(ctx);
    const uint16_t tilt = cart_tilt(p);
    int32_t gain = word(p + P_GAIN), top = word(p + P_TOP), loss = word(p + P_LOSS);
    int32_t speed = word(p + P_SPEED);
    if (tilt) {
        const int32_t more = m.times(word(p + P_SLOPE_TOP), m.sine(tilt));
        if (more > 0) top += more;
    }
    if (vm_read32(p + P_COASTING)) loss = 0;
    else gain = m.eased(gain, size_of(speed), word(p + P_EASE), top);
    const uint32_t flags = vm_read32(p + P_FLAGS);
    if (flags & FLAG_HALF) { gain >>= 1; loss >>= 1; }
    int32_t over = word(p + P_OVER_TOP);
    if (top <= over && top <= size_of(speed)) {             /* something threw it: it may keep that */
        if (over > size_of(speed)) vm_write32(p + P_OVER_TOP, (uint32_t)(over = size_of(speed)));
        top = over;
    }
    const uint16_t held = vm_read16(p + P_HELD);
    if (keeps_level(p) && held & (HELD_LEFT | HELD_RIGHT)) {
        const bool right = held & HELD_RIGHT;
        if (right ? speed < 0 : speed > 0) speed = m.slower(speed, loss);
        vm_write32(p + P_SPEED, (uint32_t)m.faster(speed, right ? gain : -gain, top));
        return;
    }
    const uint32_t still = vm_read16(p + P_STILL);
    if ((uint16_t)(tilt + still) >= 2 * still) return;      /* steep: it just rolls */
    vm_write16(p + P_SPIN, 0);
    vm_write32(p + P_FALL_X, (uint32_t)within(word(p + P_FALL_X), top));
    speed = within(speed, top);
    vm_write32(p + P_SPEED, (uint32_t)speed);
    if (((tilt + 0x800) & 0xFF00) > 0x1000) return;
    if (flags & FLAG_FREE) vm_write32(p + P_FLAGS, flags & ~FLAG_FREE);
    else vm_write32(p + P_SPEED, (uint32_t)m.slower(speed, loss));
}

SONIC4_UW_HOOK(00096FF4)                                    /* and in the air */
{
    const uint32_t p = (uint32_t)ctx->gpr[3];
    if (!in_cart(p)) return original(ctx);
    cart_math m(ctx);
    vm_write32(p + P_OVER_TOP, 0);
    const uint16_t direction = vm_read16(p + P_DIRECTION), held = vm_read16(p + P_HELD);
    const int32_t top = word(p + P_AIR_TOP);
    int32_t gain = word(p + P_AIR_GAIN), loss = word(p + P_AIR_LOSS), loss_x = loss;
    if ((direction + 0x2000) & 0xC000 || direction == 0xE000) loss_x >>= 2;
    int32_t x = word(p + P_FALL_X), speed = word(p + P_SPEED);
    if (vm_read32(p + P_COASTING)) { gain >>= 2; loss_x = 0; }
    else gain = m.eased(gain, size_of(x), word(p + P_AIR_EASE), top);
    if (vm_read32(p + P_FLAGS) & FLAG_HALF) { gain >>= 1; loss_x >>= 1; }

    const bool slow = vm_read32(p + P_TOUCH) & 1;
    if (slow || !(held & (HELD_LEFT | HELD_RIGHT))) {
        vm_write16(p + P_SPIN, 0);
        x = m.slower(within(x, top), slow ? m.times(loss_x, 0xC00) : loss_x);
        speed = m.slower(within(speed, top), slow ? m.times(loss, 0xC00) : loss);
    } else {
        const bool right = held & HELD_RIGHT;
        if (right ? x < 0 : x > 0) x = m.slower(x, loss_x);
        if (right ? speed < 0 : speed > 0) speed = m.slower(speed, loss);
        x = m.faster(x, right ? gain : -gain, top);
    }
    vm_write32(p + P_FALL_X, (uint32_t)x);
    vm_write32(p + P_SPEED, (uint32_t)speed);
}

/* On a slope (0009AE60) the retail cart that loses speed gets its 10 pixels a step
 * back at once: it never rolls the other way. The code asks whether the speed from
 * before, in r23, was higher than what this call returns. */
SONIC4_UW_HOOK(000E3464)
{
    const bool slope = (uint32_t)ctx->lr == SPEED_ON_SLOPE;
    original(ctx);
    if (slope && in_cart(vm_read32(CAMERA + C_PLAYER))) ctx->gpr[23] = ctx->gpr[3];
}

/* The camera. The prototype gives the player in the cart one that turns with him;
 * it is still in the retail game, which never picks it. */
SONIC4_UW_HOOK(000C3728)
{
    const uint32_t p = vm_read32(CAMERA + C_PLAYER);
    if (in_cart(p)) func_000C2FF0(ctx);
    else original(ctx);
}
