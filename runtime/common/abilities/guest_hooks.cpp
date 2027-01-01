/* guest_hooks.cpp -- Drop Dash, Peel Out, the run with the arms behind and the
 * Super Sonic music option in Sonic 4 Episode I (NPEB00153, EBOOT 01.00).
 *
 * The player is a state machine: a sequence number (P+0x166C), a table that
 * says what each sequence allows, and a function per sequence. The abilities
 * are written on top of it with the game's own functions -- landing, roll,
 * attack box, effects, sounds -- so slopes, walls, objects and damage keep
 * working as they do for the Spin Dash. docs/NEW_SONIC_ABILITIES/.
 *
 *   Drop Dash   a layer over the jump; on landing it enters the game's roll.
 *   Peel Out    one new sequence, the preparation; then it is the game's run.
 *   Arms        the game's run, with other rotations for the arms (run_pose.h).
 *
 * The animations are the game's: its rolling ball turning faster, as in Sonic
 * Mania, and its walk, run and figure-eight dash on the spot, as in Sonic CD.
 *
 * ultrawide/apply_guest_hooks.py reads the SONIC4_UW_HOOK lines.
 */
#include "ppu_recomp.h"
#include "guest_run.h"
#include "ps3emu/../../runtime/memory/vm.h"     /* vm_commit */
#include "abilities.h"
#include "ability_rules.h"
#include "run_pose.h"
#ifdef SONIC4_CLASSIC_PHYSICS
#include "classic_guest.h"
#include "../beta_levels/beta_levels.h"
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

/* ---- the player structure ---------------------------------------------- */
enum : uint32_t {
    P_MOVE_FLAGS = 0x38, P_DISP_FLAGS = 0x3C, P_ANGLE = 0x58,
    P_SPEED_X = 0xB0, P_GROUND_SPEED = 0xE0, P_OBJ3D = 0x164,
    P_HIT_FLAGS = 0x15F8, P_CHARACTER = 0x1660, P_PLAYER_ID = 0x1661,
    P_ACT = 0x1664, P_SEQ = 0x166C, P_FLAGS = 0x1678,
    P_SEQ_FUNC = 0x168C, P_SEQ_ATTR = 0x1694, P_COAST_TIMER = 0x16E4,
    P_LANDING_CAP = 0x1720, P_DASH_FROM = 0x1758, P_INVINCIBLE = 0x1778, P_INPUT_LOCK = 0x1788,
    P_CAMERA_LAG = 0x17A8, P_GIMMICK = 0x17E4, P_KEY_HELD = 0x18AE,
    P_KEY_PUSH = 0x18B0,
};
enum : uint32_t {
    MOVE_GROUND = 0x1, MOVE_KEEP_SPEED = 0x4000,
    DISP_LEFT = 0x1, DISP_LOOP = 0x4,
    HIT_ATTACK = 0x4,
    FLAG_DEAD = 0x400, FLAG_SUPER = 0x4000, FLAG_FORCED_RUN = 0x8000,
    FLAG_PINBALL = 0x20000, FLAG_TRUCK = 0x40000, FLAG_CUTSCENE = 0x300000,
    FLAG_INPUT_OFF = 0x400000,
    FLAG_INCOMPATIBLE = FLAG_DEAD | FLAG_PINBALL | FLAG_TRUCK | FLAG_CUTSCENE | FLAG_INPUT_OFF,
};
/* The game's buttons, after its own assignment: Cross and Circle jump and, in
 * the air, attack; Square and Triangle become Super Sonic. */
enum : uint16_t { KEY_UP = 0x10, KEY_SIDES = 0xA0, KEY_JUMP = 0x6000, KEY_SQUARE = 0x8000 };
constexpr uint32_t ACCEPT_AIR_ACTION = 0x10;   /* the sequence allows the homing attack */

enum : uint32_t {
    SEQ_STAND = 0, SEQ_WALK = 1, SEQ_LOOK_UP = 3, SEQ_LOOK_UP_END = 5,
    SEQ_ROLL = 0x0A, SEQ_FALL = 0x10, SEQ_JUMP = 0x11, SEQ_HOMING_BOUNCE = 0x14,
    SEQ_GIMMICKS = 0x1D,                       /* from here on, what the stages do with him */
    SEQ_COUNT = 71,                            /* sequences the game has */
    SEQ_PEEL_PREPARE = SEQ_COUNT, SEQ_TOTAL,
};
enum : uint32_t { ACT_WALK = 0x13, ACT_JOG = 0x14, ACT_RUN = 0x15, ACT_DASH = 0x16, ACT_ROLL = 0x1B, ACT_JUMP_BALL = 0x27 };

/* ---- data of the game --------------------------------------------------- */
constexpr uint32_t SEQ_INIT         = 0x003BFDD4;  /* function pointers per character */
constexpr uint32_t SEQ_ATTR         = 0x002510B8;  /* {attributes, accepted}[71] per character */
constexpr uint32_t SEQ_ATTR_STRIDE  = SEQ_COUNT * 8;
constexpr uint32_t CUE_DASH1        = 0x00295F08, CUE_DASH2 = 0x00295F10;
constexpr uint32_t MUSIC_STATE      = 0x003C49A4;
constexpr uint32_t MUSIC_FLAGS      = MUSIC_STATE + 0x10;
constexpr uint32_t MUSIC_INVINCIBLE = 0x4;

/* Guest memory of ours, in a range no one else uses. */
constexpr uint32_t GUEST_BASE   = 0x5A000000;
constexpr uint32_t GUEST_SIZE   = 0x00010000;
constexpr uint32_t GUEST_INIT   = GUEST_BASE;              /* [2][0x200] */
constexpr uint32_t GUEST_ATTR   = GUEST_BASE + 0x1000;     /* [2][0x400] */
constexpr int      CHARACTERS   = 2;                       /* 0 Sonic, 1 Super Sonic */

struct player {
    uint32_t at;
    uint32_t u32(uint32_t f) const { return vm_read32(at + f); }
    int32_t  s32(uint32_t f) const { return (int32_t)vm_read32(at + f); }
    uint16_t u16(uint32_t f) const { return vm_read16(at + f); }
    void set(uint32_t f, uint32_t v) const { vm_write32(at + f, v); }
    void set_u16(uint32_t f, uint32_t v) const { vm_write16(at + f, (uint16_t)v); }
    void add(uint32_t f, uint32_t bits) const { set(f, u32(f) | bits); }

    bool on_ground() const { return (u32(P_MOVE_FLAGS) & MOVE_GROUND) != 0; }
    bool faces_left() const { return (u32(P_DISP_FLAGS) & DISP_LEFT) != 0; }
    bool super() const { return vm_read8(at + P_CHARACTER) == 1; }
    uint32_t seq() const { return u32(P_SEQ); }
    /* The two abilities belong to Sonic and Super Sonic on foot, in control. */
    bool can_use_abilities() const
    {
        return vm_read8(at + P_CHARACTER) < CHARACTERS && !(u32(P_FLAGS) & FLAG_INCOMPATIBLE)
            && u32(P_INPUT_LOCK) == 0;
    }
    const ability::params& numbers() const { return super() ? ability::SUPER : ability::SONIC; }
};

/* ---- one more entry in the game's tables --------------------------------- */
/* Copies with room for our sequence; the game's own entries are the same, so
 * they stay in use whatever is on. False when there is no memory for them. */
bool install_tables()
{
    static bool tried, ready;
    if (tried) return ready;
    tried = true;
    if (vm_commit(GUEST_BASE, GUEST_SIZE) != 0) {
        fprintf(stderr, "[abilities] no guest memory: abilities unavailable\n");
        return false;
    }
    for (uint32_t c = 0; c < CHARACTERS; c++) {
        const uint32_t init = vm_read32(SEQ_INIT + 4 * c), new_init = GUEST_INIT + c * 0x200;
        const uint32_t attr = SEQ_ATTR + c * SEQ_ATTR_STRIDE, new_attr = GUEST_ATTR + c * 0x400;
        for (uint32_t s = 0; s < SEQ_COUNT; s++) vm_write32(new_init + 4 * s, vm_read32(init + 4 * s));
        vm_write32(new_init + 4 * SEQ_PEEL_PREPARE, 0);
        for (uint32_t s = 0; s < SEQ_COUNT * 2; s++) vm_write32(new_attr + 4 * s, vm_read32(attr + 4 * s));
        /* Preparing: he falls if the floor goes, and no button does anything. */
        vm_write32(new_attr + 8 * SEQ_PEEL_PREPARE, 0x8);
        vm_write32(new_attr + 8 * SEQ_PEEL_PREPARE + 4, 0);
        vm_write32(SEQ_INIT + 4 * c, new_init);
    }
    return ready = true;
}

bool g_ready;       /* the tables are in place */

/* ---- what is going on ---------------------------------------------------- */
struct {
    bool drop_held;         /* the command on the previous step                    */
    bool drop_armed;        /* it has been held since a press nobody used          */
    bool drop_in_air;       /* that press was made off the ground                  */
    bool late_jump;         /* the jump button came on the step of the landing     */
    int  drop_steps;        /* held in the air so far; 0 is not charging           */
    int  peel_steps;        /* preparation so far                                  */
    float rate;             /* of the animation on this step; 0 leaves the game's  */
} g_now;

void set_act(guest_call& call, player p, uint32_t act)
{
    call(func_0008C704, p.at, act);
    p.add(P_DISP_FLAGS, DISP_LOOP);
}

void set_rate(player p, float rate)
{
    uint32_t bits;
    memcpy(&bits, &rate, 4);
    vm_write32(p.u32(P_OBJ3D) + 0x78, bits);
}

/* The push the game gives with the Spin Dash: dust, trail, camera and rumble. */
void impulse_effects(guest_call& call, player p)
{
    p.set(P_CAMERA_LAG, (uint32_t)ability::CAMERA_LAG_STEPS << 12);
    call(func_00093918, p.at);
    call(func_00091134, p.at);
    ppu_context* const ctx = call.ctx;
    ctx->fpr[1] = 20.0;
    ctx->fpr[2] = ctx->fpr[3] = ctx->fpr[4] = 0.0;
    ctx->gpr[5] = ctx->gpr[6] = ctx->gpr[10] = 0x2000;
    ctx->gpr[3] = 1;
    finish(func_000C86A4, ctx);
}

/* ---- Drop Dash ----------------------------------------------------------- */

/* The state is one in which the game itself takes the homing attack: jumping,
 * falling, bouncing off an enemy, thrown by a spring or by one of the flippers,
 * poles and cannons, which have sequences and functions of their own. It lasts
 * until the game deals with the landing, one step after the feet touch. */
bool air_action_accepted(player p)
{
    const uint32_t seq = p.seq();
    return vm_read8(p.at + P_CHARACTER) < CHARACTERS && !(p.u32(P_FLAGS) & FLAG_INCOMPATIBLE) && seq < SEQ_COUNT
        && (vm_read32(p.u32(P_SEQ_ATTR) + 8 * seq + 4) & ACCEPT_AIR_ACTION);
}

bool air_action_possible(player p)
{
    return !p.on_ground() && p.can_use_abilities() && air_action_accepted(p);
}

/* The press that starts it has to be made in the air when the button is also the
 * one that jumped, or when Sonic only fell: running off a ledge does nothing. */
bool drop_dash_possible(player p)
{
    return air_action_possible(p)
        && (g_now.drop_in_air || (p.seq() != SEQ_FALL && !sonic4_drop_dash_on_jump()));
}

void drop_dash_cancel(guest_call& call, player p)
{
    const bool ours = g_now.drop_steps >= ability::DROP_CHARGE_STEPS && p.u32(P_ACT) == ACT_ROLL && !p.on_ground();
    g_now.drop_steps = 0;
    if (!ours) return;      /* the ordinary ball, or the game already moved on */
    set_act(call, p, ACT_JUMP_BALL);
    call(func_00091BCC, p.at);
}

void drop_dash_release(guest_call& call, player p)
{
    call(func_000982CC, p.at, 0u);      /* land: ground speed from the fall and the slope */
    const int32_t before = p.s32(P_GROUND_SPEED);
    const int32_t speed = ability::drop_dash_speed(before, p.faces_left(), p.u16(P_ANGLE) != 0, p.numbers());
    p.set(P_GROUND_SPEED, (uint32_t)speed);
    p.set(P_COAST_TIMER, 0x48);
    p.add(P_MOVE_FLAGS, MOVE_KEEP_SPEED);
    call(func_0009ADDC, p.at, (uint32_t)SEQ_ROLL);
    call(func_000CBB98, CUE_DASH2, 0u);
    impulse_effects(call, p);
    g_now.drop_steps = 0;
    g_now.drop_armed = false;
    sonic4_abilities_mark_used(SONIC4_ABILITY_DROP_DASH);
}

/* The ball hurts what it touches. A spring or a gimmick changes the sequence, and
 * that takes the attack away: a charge that goes on through one needs it back. */
void keep_attack(guest_call& call, player p)
{
    if (!(p.u32(P_HIT_FLAGS) & HIT_ATTACK)) call(func_0008E0B0, p.at);
}

void drop_dash_step(guest_call& call, player p, bool held)
{
    const bool attacks = (p.u16(P_KEY_PUSH) & KEY_JUMP) != 0;   /* the homing attack, whatever its button */
    if (g_now.drop_steps) {
        /* First valid contact with the ground: loops and springs can change the
         * sequence on the landing step, so the jump function is not required. */
        if (p.on_ground() && held && p.can_use_abilities()
            && g_now.drop_steps >= ability::DROP_CHARGE_STEPS) {
            drop_dash_release(call, p);
            return;
        }
        if (!held || attacks || !drop_dash_possible(p)) {
            drop_dash_cancel(call, p);
            g_now.drop_armed = false;
            return;
        }
        if (++g_now.drop_steps == ability::DROP_CHARGE_STEPS)
            call(func_000CBB98, CUE_DASH1, 0u);
        if (g_now.drop_steps >= ability::DROP_CHARGE_STEPS) {
            if (p.u32(P_ACT) != ACT_ROLL) {
                set_act(call, p, ACT_ROLL);
                call(func_00091E00, p.at, 1u);      /* the glowing shell of the roll, two layers */
                call(func_00091FC8, p.at);
            }
            g_now.rate = ability::drop_dash_spin(g_now.drop_steps);
        } else if (p.u32(P_ACT) != ACT_JUMP_BALL) set_act(call, p, ACT_JUMP_BALL);
        keep_attack(call, p);
        return;
    }
    if (held && g_now.drop_armed && !attacks && drop_dash_possible(p)) {
        g_now.drop_steps = 1;
        if (p.u32(P_ACT) != ACT_JUMP_BALL) set_act(call, p, ACT_JUMP_BALL);     /* he was only falling */
        keep_attack(call, p);
    }
}

/* ---- Peel Out ------------------------------------------------------------ */

bool peel_out_possible(player p)
{
    const uint32_t seq = p.seq();
    return p.can_use_abilities() && p.on_ground() && p.s32(P_GROUND_SPEED) == 0
        && !(p.u32(P_FLAGS) & FLAG_FORCED_RUN) && p.u32(P_GIMMICK) == 0
        && (seq == SEQ_STAND || (seq >= SEQ_LOOK_UP && seq <= SEQ_LOOK_UP_END));
}

void peel_out_start(guest_call& call, player p)
{
    call(func_0009AD20, p.at, (uint32_t)SEQ_PEEL_PREPARE);
    p.set(P_SEQ_FUNC, 0);
    set_act(call, p, ACT_WALK);
    call(func_000CBB98, CUE_DASH1, 0u);
    g_now.peel_steps = 1;
}

void peel_out_launch(guest_call& call, player p, int32_t speed)
{
    call(func_0009ADDC, p.at, (uint32_t)SEQ_WALK);
    p.set(P_GROUND_SPEED, (uint32_t)(p.faces_left() ? -speed : speed));
    /* The run keeps a speed above its own maximum while it is under this, as
     * after a fast landing, and lets it fade from there. */
    p.set(P_LANDING_CAP, (uint32_t)speed);
    p.set(P_COAST_TIMER, (uint32_t)ability::PEEL_COAST_STEPS << 12);
    p.add(P_MOVE_FLAGS, MOVE_KEEP_SPEED);
    set_act(call, p, speed >= p.s32(P_DASH_FROM) ? ACT_DASH : ACT_RUN);
    call(func_000CBB98, CUE_DASH2, 0u);
    impulse_effects(call, p);
    sonic4_abilities_mark_used(SONIC4_ABILITY_PEEL_OUT);
}

/* The feet of a run that has got this far, without leaving the place. */
void peel_out_feet(guest_call& call, player p, int steps)
{
    const uint32_t act = steps < ability::PEEL_WALK_UNTIL ? ACT_WALK : steps < ability::PEEL_RUN_UNTIL ? ACT_RUN : ACT_DASH;
    if (p.u32(P_ACT) != act) {
        set_act(call, p, act);
        if (act == ACT_DASH) call(func_00094054, p.at);     /* the blur of the feet, while this lasts */
    }
    const float done = (float)(steps < ability::PEEL_FULL_STEPS ? steps : ability::PEEL_FULL_STEPS) / ability::PEEL_FULL_STEPS;
    g_now.rate = act == ACT_DASH ? 2.0f : 1.0f + 3.0f * done;
}

void peel_out_step(guest_call& call, player p, bool on, uint16_t held)
{
    if (g_now.peel_steps) {
        if (p.seq() != SEQ_PEEL_PREPARE) {      /* hurt, fell, was grabbed */
            g_now.peel_steps = 0;
            return;
        }
        if (!p.can_use_abilities() || !on) {
            g_now.peel_steps = 0;
            call(func_0009ADDC, p.at, (uint32_t)SEQ_STAND);
            return;
        }
        p.set(P_GROUND_SPEED, 0);
        if (!(held & KEY_UP)) {
            const int32_t speed = ability::peel_out_speed(g_now.peel_steps, p.numbers());
            g_now.peel_steps = 0;
            if (speed) peel_out_launch(call, p, speed);
            else call(func_0009ADDC, p.at, (uint32_t)SEQ_STAND);
            return;
        }
        if (g_now.peel_steps < ability::PEEL_FULL_STEPS) ++g_now.peel_steps;    /* full: it waits */
        peel_out_feet(call, p, g_now.peel_steps);
        return;
    }
    if (on && (held & KEY_UP) && !(held & KEY_SIDES) && (p.u16(P_KEY_PUSH) & KEY_JUMP) && peel_out_possible(p)) {
        p.set_u16(P_KEY_PUSH, p.u16(P_KEY_PUSH) & ~KEY_JUMP);   /* instead of the jump */
        peel_out_start(call, p);
    }
}

/* With the Drop Dash one of its two buttons is Square, so Square no longer turns
 * him into Super Sonic (Triangle does), and in the air each button gets the
 * action that was chosen for it. */
void assign_buttons(player p, uint16_t drop_button)
{
    const uint16_t push = p.u16(P_KEY_PUSH);
    uint16_t now = push & ~KEY_SQUARE;
    const bool late = g_now.late_jump && p.on_ground();
    g_now.late_jump = false;
    if (air_action_accepted(p)) {
        now &= ~KEY_JUMP;
        if (push & ((KEY_JUMP | KEY_SQUARE) & ~drop_button)) now |= 0x4000;
        /* Pressed as he touches the ground: too late for the air, so it is a jump. */
        else if (p.on_ground() && (push & KEY_JUMP)) g_now.late_jump = true;
    } else if (late) now |= 0x4000;
    if (now != push) p.set_u16(P_KEY_PUSH, now);
}

void abilities_step(ppu_context* ctx, player p)
{
    const unsigned on = sonic4_abilities_enabled();
    if (!on && !g_now.drop_steps && !g_now.peel_steps) return;
    const uint16_t held = p.u16(P_KEY_HELD);
    guest_call call(ctx);
    g_now.rate = 0.0f;

    const uint16_t button = !(on & SONIC4_ABILITY_DROP_DASH) ? 0 : sonic4_drop_dash_on_jump() ? KEY_JUMP : KEY_SQUARE;
    const bool drop = (held & button) != 0;
    if (drop && !g_now.drop_held) {
        g_now.drop_armed = true;
        /* The press that leaves a pole or a cannon is spent on that. */
        g_now.drop_in_air = !p.on_ground() && (p.seq() < SEQ_GIMMICKS || air_action_accepted(p));
    }
    if (!drop) g_now.drop_armed = false;
    g_now.drop_held = drop;
    if (button) assign_buttons(p, button);
    drop_dash_step(call, p, drop);
    peel_out_step(call, p, (on & SONIC4_ABILITY_PEEL_OUT) != 0, held);
}

/* ---- the run with the arms behind ---------------------------------------- */

/* An object of the game, as it draws one with a skeleton. */
enum : uint32_t { OBJ_MOTION = 0xC, OBJ_BLENDING = 0x5C, OBJ_BLEND = 0x60, OBJ_FRAME = 0x70 };
/* Its motion: the model, how many bones, and for each a place, a turn and a size of
 * four floats, evaluated again every time the object is drawn. */
enum : uint32_t { MOTION_MODEL = 0x0, MOTION_BONES = 0x4, MOTION_POSE = 0x40, POSE_SIZE = 0x30, POSE_TURN = 0x10 };
enum : uint32_t { MODEL_BONES = 0x28, MODEL_BONE_LIST = 0x30, BONE_SIZE = 0x90, BONE_PARENT = 0x6, BONE_TURN = 0x18 };

struct arm_bones { uint8_t shoulder, upper, elbow_joint, fore, wrist_joint, hand, fingers, fingers_end; };
constexpr arm_bones ARMS[2] = { { 57, 58, 59, 60, 61, 62, 63, 77 }, { 78, 79, 98, 80, 97, 81, 82, 96 } };
constexpr uint32_t CHEST = 18, SONIC_BONES = 106;

struct {
    uint32_t object;        /* the player's, while there is something to change */
    float weight;           /* 0 is the game's animation, 1 is ours */
#ifdef SONIC4_ABILITIES_LAB
    float reach[2];         /* how far behind the shoulder each hand was drawn */
#endif
} g_arms;

float read_float(uint32_t at)
{
    const uint32_t bits = vm_read32(at);
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

struct skeleton {
    uint32_t bones, pose;
    uint32_t parent(uint32_t b) const { return vm_read16(bones + b * BONE_SIZE + BONE_PARENT); }
    run_pose::quat rest(uint32_t b) const
    {
        const auto angle = [&](uint32_t i) { return (float)(int32_t)vm_read32(bones + b * BONE_SIZE + BONE_TURN + 4 * i) * (6.2831853f / 65536); };
        return run_pose::turn_xyz(angle(0), angle(1), angle(2));
    }
    run_pose::quat turn(uint32_t b) const
    {
        const uint32_t at = pose + b * POSE_SIZE + POSE_TURN;
        return { read_float(at), read_float(at + 4), read_float(at + 8), read_float(at + 12) };
    }
    void mix(uint32_t b, const run_pose::quat& to, float weight) const
    {
        const run_pose::quat q = run_pose::blend(turn(b), to, weight);
        const uint32_t at = pose + b * POSE_SIZE + POSE_TURN;
        write_float(at, q.x); write_float(at + 4, q.y); write_float(at + 8, q.z); write_float(at + 12, q.w);
    }
    /* A bone's turn in the model: as animated, or as it is at rest. */
    run_pose::quat in_model(uint32_t b, bool at_rest) const
    {
        run_pose::quat q = at_rest ? rest(b) : turn(b);
        int depth = 0;
        for (uint32_t p = parent(b); p < SONIC_BONES && depth < 16; p = parent(p), depth++) q = (at_rest ? rest(p) : turn(p)) * q;
        return q;
    }
    /* The bones are numbered as in the game's Sonic: a mod may bring another. */
    bool is_sonic() const
    {
        for (const arm_bones& a : ARMS)
            if (parent(a.shoulder) != CHEST || parent(a.upper) != a.shoulder || parent(a.elbow_joint) != a.upper
                || parent(a.fore) != a.upper || parent(a.wrist_joint) != a.fore || parent(a.hand) != a.fore
                || parent(a.fingers) != a.hand) return false;
        return true;
    }
};

/* Once per step: whether he runs with the arms behind. Super Sonic has a flight of
 * his own at these speeds and keeps it. */
void arms_step(player p)
{
    const int style = sonic4_run_style();
    if (style == SONIC4_RUN_ORIGINAL && g_arms.weight == 0) return;
    const uint32_t act = p.u32(P_ACT), object = p.u32(P_OBJ3D);
    const bool sonic = vm_read8(p.at + P_CHARACTER) == 0 && !(p.u32(P_FLAGS) & FLAG_SUPER);
    const bool wanted = sonic && (style == SONIC4_RUN_BACK_ALWAYS ? act >= ACT_JOG && act <= ACT_DASH
                                  : style == SONIC4_RUN_BACK_AT_TOP_SPEED && act == ACT_DASH);
    const bool cut = !sonic || object != g_arms.object
        || (!(act >= ACT_WALK && act <= ACT_DASH) && !(vm_read32(object + OBJ_BLENDING) & 1));
    g_arms.weight = run_pose::next_weight(g_arms.weight, wanted, cut);
    g_arms.object = object;
}

/* The animation has just been evaluated for this picture. */
bool put_arms_behind(uint32_t object)
{
    const uint32_t motion = vm_read32(object + OBJ_MOTION);
    if (!motion || vm_read32(motion + MOTION_BONES) != SONIC_BONES) return false;
    const uint32_t model = vm_read32(motion + MOTION_MODEL);
    if (!model || vm_read32(model + MODEL_BONES) != SONIC_BONES) return false;
    const skeleton s = { vm_read32(model + MODEL_BONE_LIST), vm_read32(motion + MOTION_POSE) };
    if (!s.bones || !s.pose || !s.is_sonic()) return false;
    const float weight = run_pose::eased(g_arms.weight), frame = read_float(object + OBJ_FRAME);
    for (int side = 0; side < 2; side++) {
        const arm_bones& b = ARMS[side];
        const run_pose::rest rest = { s.in_model(b.shoulder, true), s.rest(b.upper), s.rest(b.fore), s.rest(b.hand) };
        const run_pose::arm arm = run_pose::behind(s.in_model(b.shoulder, false), rest, frame, side == 1);
        s.mix(b.upper, arm.upper, weight);
        s.mix(b.elbow_joint, arm.elbow_joint, weight);
        s.mix(b.fore, arm.fore, weight);
        s.mix(b.wrist_joint, arm.wrist_joint, weight);
        s.mix(b.hand, arm.hand, weight);
        for (uint32_t f = b.fingers; f <= b.fingers_end; f++) s.mix(f, s.rest(f), weight);     /* an open hand */
#ifdef SONIC4_ABILITIES_LAB
        const auto forward = [&](uint32_t bone, uint32_t next) {    /* the bones lie along their X */
            const run_pose::quat q = s.in_model(bone, false);
            return 2 * (q.x * q.z - q.w * q.y) * read_float(s.pose + next * POSE_SIZE);
        };
        g_arms.reach[side] = -forward(b.upper, b.fore) - forward(b.fore, b.hand);
#endif
    }
    return true;
}

} // namespace

extern "C" int sonic4_drop_dash_charging(void) { return g_now.drop_steps != 0; }

#ifdef SONIC4_ABILITIES_LAB     /* tests/lab_hooks.cpp */
extern "C" void sonic4_lab_created(void);
extern "C" void sonic4_lab_step(ppu_context* ctx, uint32_t player);
extern "C" void sonic4_lab_state(int* drop, int* peel) { *drop = g_now.drop_steps; *peel = g_now.peel_steps; }
extern "C" void sonic4_lab_arms(float* weight, float reach[2]) { *weight = g_arms.weight; reach[0] = g_arms.reach[0]; reach[1] = g_arms.reach[1]; }
#endif

/* A player is created: a new act, a retry, a checkpoint. */
SONIC4_UW_HOOK(0008E354)
{
    if (vm_read8((uint32_t)ctx->gpr[3] + P_PLAYER_ID) == 0) {
        g_ready = install_tables();
        g_now = {};
        g_arms = {};
        sonic4_abilities_reset_used();
#ifdef SONIC4_CLASSIC_PHYSICS
        sonic4_classic_created();
#endif
    }
#ifdef SONIC4_ABILITIES_LAB
    if (vm_read8((uint32_t)ctx->gpr[3] + P_PLAYER_ID) == 0) sonic4_lab_created();
#endif
    original(ctx);
}

/* The rules of each sequence, chosen by character. */
SONIC4_UW_HOOK(000962D8)
{
    const uint32_t at = (uint32_t)ctx->gpr[3];
    finish(original, ctx);
    if (g_ready && vm_read8(at + P_CHARACTER) < CHARACTERS)
        vm_write32(at + P_SEQ_ATTR, GUEST_ATTR + vm_read8(at + P_CHARACTER) * 0x400u);
}

/* The player, once per step, before the game decides what he does. */
SONIC4_UW_HOOK(0009D3BC)
{
    const player p{ (uint32_t)ctx->gpr[3] };
#ifdef SONIC4_ABILITIES_LAB
    if (vm_read8(p.at + P_PLAYER_ID) == 0) sonic4_lab_step(ctx, p.at);
#endif
    const bool first = g_ready && vm_read8(p.at + P_PLAYER_ID) == 0;
    if (first) abilities_step(ctx, p);
#ifdef SONIC4_CLASSIC_PHYSICS
    if (first) sonic4_classic_before_decide(ctx, p.at);
#endif
    finish(original, ctx);
    /* The game sets the rate of every animation in this function. */
    if (first && g_now.rate != 0.0f && (g_now.drop_steps || p.seq() == SEQ_PEEL_PREPARE)) set_rate(p, g_now.rate);
    if (vm_read8(p.at + P_PLAYER_ID) == 0) arms_step(p);
}

/* An object with a skeleton is drawn. While its animation changes, the game sends
 * the bones it has evaluated; otherwise only the name of the animation, which would
 * leave our arms out. So for the length of this call it is in the middle of a change. */
static struct { bool drawing, changed; uint32_t blend; } g_picture;
SONIC4_UW_HOOK(000D88DC)
{
    const uint32_t object = (uint32_t)ctx->gpr[3];
    if (g_arms.weight == 0 || object != g_arms.object) { original(ctx); return; }
    g_picture = { true, false, 0 };
    finish(original, ctx);
    if (g_picture.changed) vm_write32(object + OBJ_BLEND, g_picture.blend);
    g_picture.drawing = false;
}

/* Within it: the animation is moved on and evaluated. */
SONIC4_UW_HOOK(000D8558)
{
    const uint32_t object = (uint32_t)ctx->gpr[3];
    if (!g_picture.drawing || object != g_arms.object) { original(ctx); return; }
    finish(original, ctx);
    if (!put_arms_behind(object)) return;
    g_picture.changed = true;
    g_picture.blend = vm_read32(object + OBJ_BLEND);
    write_float(object + OBJ_BLEND, 0.5f);
}

/* What goes with the ball looks at the sequence: the shell of the roll ends when
 * he is not rolling, the ghost of the jump when he is not jumping. During a
 * charged Drop Dash they see a roll, so the shell shows and the ghost goes. */
static void ball_effect_step(ppu_context* ctx, guest_fn original)
{
    const uint32_t owner = vm_read32((uint32_t)ctx->gpr[3] + 0x154), seq = vm_read32(owner + P_SEQ);
    const bool ours = vm_read8(owner + P_PLAYER_ID) == 0 && g_now.drop_steps >= ability::DROP_CHARGE_STEPS;
    if (ours) vm_write32(owner + P_SEQ, SEQ_ROLL);
    finish(original, ctx);
    if (ours) vm_write32(owner + P_SEQ, seq);
}
SONIC4_UW_HOOK(00092354) { ball_effect_step(ctx, original); }
SONIC4_UW_HOOK(00092560) { ball_effect_step(ctx, original); }
SONIC4_UW_HOOK(0009273C) { ball_effect_step(ctx, original); }

/* Sonic becomes Super Sonic: silence the stage and play his theme. Without
 * this call nothing is paused or restarted, and its counterpart at the end of
 * the transformation does nothing, because it acts only on what this did. */
SONIC4_UW_HOOK(000CC2DC)
{
    if (!sonic4_keep_stage_music()) original(ctx);
}

/* Player timers. The invincibility jingle normally gives way to the Super
 * Sonic theme; when that theme does not play, end it with its own power-up. */
SONIC4_UW_HOOK(0008F824)
{
    const player p{ (uint32_t)ctx->gpr[3] };
    sonic4_beta_cart_step(ctx, original);
    if (sonic4_keep_stage_music() && (p.u32(P_FLAGS) & FLAG_SUPER) && p.u32(P_INVINCIBLE) == 0
        && (vm_read32(MUSIC_FLAGS) & MUSIC_INVINCIBLE)) {
        guest_call call(ctx);
        call(func_000CC920);
    }
}
