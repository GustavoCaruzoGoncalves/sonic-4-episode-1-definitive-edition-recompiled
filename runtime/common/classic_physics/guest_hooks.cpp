/* guest_hooks.cpp -- classic physics in Sonic 4 Episode I (NPEB00153, EBOOT 01.00).
 *
 * On each step the game decides what the player does (0009D3BC), moves him
 * (0009AE60) and deals with what he touched (000D183C). Its table of sequences
 * says which of its own movers each state uses: ground, air, roll. Where one of
 * those would run, the classic rule runs instead, on whole numbers of its own
 * that are written back to the game every step; everything else -- states of
 * objects, pinball, the mine cart, scripted walks, the homing attack, damage --
 * stays the game's. So do the shape of the ground and what counts as touching
 * it. docs/CLASSIC_PHYSICS.md.
 *
 * ultrawide/apply_guest_hooks.py reads the SONIC4_UW_HOOK lines. The step before
 * the game decides is called by abilities/guest_hooks.cpp, which owns that hook.
 */
#include "ppu_recomp.h"
#include "guest_run.h"
#include "classic_guest.h"
#include "classic_physics.h"
#include "classic_rules.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace classic;

namespace {

enum : uint32_t {
    P_PAUSE = 0x20, P_MOVE_FLAGS = 0x38, P_DISP_FLAGS = 0x3C, P_ANGLE = 0x58,
    P_POS_X = 0x68, P_POS_Y = 0x6C, P_SPEED_X = 0xB0, P_SPEED_Y = 0xB4,
    P_CARRY_X = 0xC8, P_CARRY_Y = 0xCC, P_MOVED_X = 0xD4, P_MOVED_Y = 0xD8, P_GROUND_SPEED = 0xE0, P_GRAVITY_TURN = 0xE6,
    P_CHARACTER = 0x1660, P_PLAYER_ID = 0x1661, P_SEQ = 0x166C, P_SEQ_BEFORE = 0x1670,
    P_FLAGS = 0x1678, P_SEQ_ATTR = 0x1694, P_SHOES_TIMER = 0x1790, P_NO_SLIP_TIMER = 0x1798,
    P_GIMMICK = 0x17E4, P_KEY_HELD = 0x18AE, P_KEY_PUSH = 0x18B0,
};
enum : uint32_t {
    MOVE_GROUND = 0x1, MOVE_GRAVITY = 0x80, MOVE_NO_GROUND_SPEED = 0x8000, MOVE_SLOPE = 0x20000,
    DISP_LEFT = 0x1,
    FLAG_NO_CUT = 0x1, FLAG_CUT = 0x4, FLAG_NO_AIR_CONTROL = 0x20, FLAG_WATER = 0x4000000,
    /* dead, forced run, pinball, mine cart, scenes, input taken away, walk to the goal */
    FLAG_NOT_HIS_OWN = 0x400 | 0x8000 | 0x20000 | 0x40000 | 0x300000 | 0x400000 | 0x40000000,
};
enum : uint16_t { KEY_DOWN = 0x40, KEY_JUMP = 0x6000 };
enum : uint32_t {
    SEQ_STAND = 0, SEQ_WALK = 1, SEQ_LOOK_UP = 3, SEQ_LOOK_UP_END = 5, SEQ_CROUCH = 6, SEQ_CROUCHED = 7, SEQ_CROUCH_END = 8,
    SEQ_SKID = 9, SEQ_ROLL = 10, SEQ_SPIN = 11, SEQ_SPIN_LOOP = 12, SEQ_BALANCE_END = 15,
    SEQ_FALL = 16, SEQ_JUMP = 17, SEQ_PUSH = 18, SEQ_COUNT = 71,
};
/* The table of what each sequence does and accepts; the copy is the abilities'. */
constexpr uint32_t GAME_STATE = 0x003C5684;     /* +0x28: the steps on the clock of the act */
constexpr uint32_t ATTR_GAME = 0x002510B8, ATTR_COPY = 0x5A001000, ATTR_COPY_STRIDE = 0x400;
enum : uint32_t {
    ATTR_GROUND = 0x80000000, ATTR_AIR = 0x40000000, ATTR_ROLL = 0x20000000, ATTR_ANGLE = 0x10000000,
    ATTR_ROLL_SLOPE = 0x08000000, ATTR_ROLL_ENDS = 0x80,
    ACCEPT_ROLL = 0x100 | 0x1000, ACCEPT_CROUCH = 0x80,
};

enum kind { OTHER, WALK, ROLL, SPIN, AIR, THROWN };

struct {
    profile mode;           /* of this step: the menu may change it at any moment */
    bool active;            /* he is on foot and in control: the classic rules apply */
    bool moved;             /* and this step used them; what he touches comes next   */
    bool jumped;
    bool know_ground, know_air;
    bool hidden;            /* the ground speed is not in the game until he moves */
    uint32_t at;            /* the player */
    kind was;               /* before the game decided */
    int  masked;            /* whose rules the table of sequences follows */
    int  water, shoes_lost;
    uint32_t g, x, y;       /* what was last written to the game */
    int32_t rest_x, rest_y; /* below the game's smallest unit: Mania has four bits more */
    numbers n;
    keys k;
    body b;
} g_c;

struct player {
    uint32_t at;
    uint32_t u32(uint32_t f) const { return vm_read32(at + f); }
    int32_t  s32(uint32_t f) const { return (int32_t)vm_read32(at + f); }
    uint16_t u16(uint32_t f) const { return vm_read16(at + f); }
    void set(uint32_t f, uint32_t v) const { vm_write32(at + f, v); }
    bool ground() const { return (u32(P_MOVE_FLAGS) & MOVE_GROUND) != 0; }
    uint8_t angle() const { return (uint8_t)(u16(P_ANGLE) >> 8); }
};

int32_t from_guest(profile p, int32_t v) { return p == MANIA ? v * 16 : v >> 4; }
int32_t to_guest(profile p, int32_t v)   { return p == MANIA ? v >> 4 : v * 16; }

profile mode() { return g_c.mode; }

kind kind_of(player p)
{
    const uint32_t seq = p.u32(P_SEQ);
    if (seq == SEQ_ROLL) return ROLL;
    if (seq == SEQ_SPIN || seq == SEQ_SPIN_LOOP) return SPIN;
    if (seq <= SEQ_BALANCE_END || seq == SEQ_PUSH) return WALK;
    if (seq == SEQ_FALL || seq == SEQ_JUMP) return AIR;
    /* Thrown by a spring and the like: he steers as in the classics, but how high
     * he goes is what the act was built for. */
    return seq < SEQ_COUNT && (vm_read32(ATTR_GAME + 8 * seq) & ATTR_AIR) ? THROWN : OTHER;
}

/* Rolling, stopping to roll and crouching are decided here, not by the game's
 * own thresholds. The rows are put back when the rules are the game's again. */
void rules_of_sequences(player p, int who)
{
    const uint32_t c = vm_read8(p.at + P_CHARACTER);
    if (g_c.masked == who || c > 1 || p.u32(P_SEQ_ATTR) != ATTR_COPY + c * ATTR_COPY_STRIDE) return;
    g_c.masked = who;
    for (uint32_t i = 0; i < 2; i++)
        for (uint32_t s = 0; s <= SEQ_ROLL; s++) {
            const uint32_t from = ATTR_GAME + (i * SEQ_COUNT + s) * 8, to = ATTR_COPY + i * ATTR_COPY_STRIDE + s * 8;
            uint32_t attr = vm_read32(from), accept = vm_read32(from + 4);
            if (who != OFF) {
                if (s == SEQ_ROLL) attr &= ~ATTR_ROLL_ENDS;
                accept &= ~ACCEPT_ROLL;
                if (s < SEQ_LOOK_UP) accept &= ~ACCEPT_CROUCH;
            }
            vm_write32(to, attr);
            vm_write32(to + 4, accept);
        }
}

void write_ground(player p) { g_c.g = (uint32_t)to_guest(mode(), g_c.b.g); p.set(P_GROUND_SPEED, g_c.g); }
void write_air_x(player p)  { g_c.x = (uint32_t)to_guest(mode(), g_c.b.vx); p.set(P_SPEED_X, g_c.x); }
void write_air(player p)
{
    write_air_x(p);
    g_c.y = (uint32_t)to_guest(mode(), g_c.b.vy);
    p.set(P_SPEED_Y, g_c.y);
}

unsigned g_taken;           /* for the trace: speeds that came from the game */

/* What the game itself did to his speed counts: an object, an impulse, a wall. */
void read_ground(player p)
{
    if (g_c.know_ground && p.u32(P_GROUND_SPEED) == g_c.g) return;
    g_taken |= 1;
    g_c.b.g = from_guest(mode(), p.s32(P_GROUND_SPEED));
    g_c.g = p.u32(P_GROUND_SPEED);
    along_ground(mode(), g_c.b);
    g_c.know_ground = true;
}

void read_air(player p, bool only_x)
{
    if (!g_c.know_air || p.u32(P_SPEED_X) != g_c.x) {
        g_taken |= 2;
        g_c.b.vx = from_guest(mode(), p.s32(P_SPEED_X));
        g_c.x = p.u32(P_SPEED_X);
    }
    if (only_x || !g_c.know_air || p.u32(P_SPEED_Y) != g_c.y) {
        if (!only_x) g_taken |= 4;
        g_c.b.vy = from_guest(mode(), p.s32(P_SPEED_Y));
        g_c.y = p.u32(P_SPEED_Y);
    }
    if (!g_c.know_air) {
        g_c.b.jumping = p.u32(P_SEQ) == SEQ_JUMP;
        g_c.b.roll_jump = false;
    }
    g_c.know_air = !only_x;
}

void read_speed(player p, kind k)
{
    if (k == WALK || k == ROLL || k == SPIN) {
        read_ground(p);
        g_c.know_air = false;
    } else if (k == AIR || k == THROWN) {
        read_air(p, k == THROWN);
        g_c.know_ground = false;
    } else g_c.know_ground = g_c.know_air = false;
}

void choose_numbers(player p)
{
    const bool water = (p.u32(P_FLAGS) & FLAG_WATER) != 0, shoes = p.u32(P_SHOES_TIMER) != 0;
    if (!shoes) g_c.shoes_lost = 0;
    if (g_c.water >= 0 && g_c.water != (int)water && (g_c.know_ground || g_c.know_air)) {
        if (mode() == MANIA) mania::water(g_c.b, water); else md::water(g_c.b, water);
        if (g_c.know_ground) write_ground(p); else write_air(p);
        g_c.shoes_lost = 1;                 /* the Mega Drive forgets the shoes at the surface */
    }
    g_c.water = water;
    g_c.n = pick(mode(), vm_read8(p.at + P_CHARACTER) == 1, water, shoes && !(mode() == MEGA_DRIVE && g_c.shoes_lost));
}

void set_sequence(guest_call& call, player p, uint32_t seq) { call(func_0009ADDC, p.at, seq); }

/* At the end of a step on foot: does he crouch? A press on the next one charges a spin dash. */
void crouch(guest_call& call, player p)
{
    const uint32_t seq = p.u32(P_SEQ);
    const bool sides = g_c.k.left || g_c.k.right;
    const int32_t g = g_c.b.g;
    if (mode() == MEGA_DRIVE) {
        if (seq >= SEQ_LOOK_UP && seq <= SEQ_CROUCH_END && (sides || mag(g) >= md::CROUCH_UNDER)) set_sequence(call, p, SEQ_STAND);
        else if ((seq <= SEQ_WALK || seq == SEQ_CROUCH_END) && g_c.k.down && !sides && mag(g) < md::CROUCH_UNDER) set_sequence(call, p, SEQ_CROUCHED);
        else return;
    } else {
        if (seq == SEQ_LOOK_UP_END && sides) set_sequence(call, p, SEQ_STAND);
        else if (seq <= SEQ_WALK && !g && g_c.k.down && g_c.b.side == mania::FLOOR && (g_c.b.angle < 0x20 || g_c.b.angle > 0xE0)) set_sequence(call, p, SEQ_CROUCHED);
        else return;
    }
    write_ground(p);
}

/* ---- what the trace of the tests reads ------------------------------------ */
#ifdef SONIC4_ABILITIES_LAB
struct { int kind, seq[3], angle, steps, wall, ceiling, had_ground; unsigned taken; int32_t start[3], carry[2], before; bool open; } g_row;
FILE* lab()
{
    static FILE* f;
    static bool tried;
    if (tried) return f;
    tried = true;
    const char* name = getenv("SONIC4_LAB_PHYSICS");
    f = name ? fopen(name, "w") : nullptr;
    if (f) fprintf(f, "step,profile,kind,seq0,seq1,seq2,keys,push,super,water,shoes,taken,g0,x0,y0,angle0,angle1,had_ground,"
                      "ground,wall,ceiling,dx,dy,g,vx,vy,x,y,carry_x,carry_y\n");
    return f;
}
void lab_close(player p)
{
    FILE* f = lab();
    if (!f || !g_row.open) return;
    g_row.open = false;
    fprintf(f, "%d,%d,%d,%d,%d,%u,%d,%d,%d,%d,%d,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n",
            g_row.steps, sonic4_classic_physics(), g_row.kind, g_row.seq[0], g_row.seq[1], p.u32(P_SEQ),
            g_c.k.left | g_c.k.right << 1 | g_c.k.down << 2 | g_c.k.jump_held << 3, (p.u16(P_KEY_PUSH) & KEY_JUMP) != 0,
            vm_read8(p.at + P_CHARACTER) == 1, g_c.water, p.u32(P_SHOES_TIMER) != 0, g_row.taken,
            g_row.start[0], g_row.start[1], g_row.start[2], g_row.angle, (int)p.u16(P_ANGLE), g_row.had_ground,
            p.ground(), g_row.wall, g_row.ceiling, p.s32(P_MOVED_X), p.s32(P_MOVED_Y),
            p.s32(P_GROUND_SPEED), p.s32(P_SPEED_X), p.s32(P_SPEED_Y), p.s32(P_POS_X), p.s32(P_POS_Y), g_row.carry[0], g_row.carry[1]);
}
#define LAB(...) __VA_ARGS__
#else
#define LAB(...)
#endif

/* The game moves him by what is in his air speed, and nothing else of its own. */
void move_by(ppu_context* ctx, guest_fn original, player p, int32_t dx, int32_t dy, bool turn)
{
    const uint32_t row = p.u32(P_SEQ_ATTR) + 8 * p.u32(P_SEQ), attr = vm_read32(row);
    constexpr uint32_t OURS = MOVE_GRAVITY | MOVE_SLOPE | MOVE_NO_GROUND_SPEED;
    const uint32_t flags = p.u32(P_MOVE_FLAGS);
    if (mode() == MANIA) {
        dx += g_c.rest_x; dy += g_c.rest_y;
        g_c.rest_x = dx & 15; g_c.rest_y = dy & 15;
    }
    p.set(P_SPEED_X, (uint32_t)to_guest(mode(), dx));
    p.set(P_SPEED_Y, (uint32_t)to_guest(mode(), dy));
    p.set(P_MOVE_FLAGS, (flags & ~OURS) | MOVE_NO_GROUND_SPEED);
    vm_write32(row, attr & (turn ? ATTR_ANGLE : 0u));
    LAB(g_row.carry[0] = p.s32(P_CARRY_X); g_row.carry[1] = p.s32(P_CARRY_Y);)
    finish(original, ctx);
    vm_write32(row, attr);
    p.set(P_MOVE_FLAGS, (p.u32(P_MOVE_FLAGS) & ~OURS) | (flags & OURS));
}

void fall(guest_call& call, player p, bool from_roll)
{
    set_sequence(call, p, SEQ_FALL);
    g_c.b.jumping = g_c.b.roll_jump = false;
    g_c.b.no_air_control_once = from_roll && mode() == MANIA;
    write_air(p);
    g_c.know_air = true;
    g_c.know_ground = false;
}

/* The end of a step on the ground or of a fall: what he touched, and with it the
 * landing, the edge and the slope that is too steep for his speed. */
void touched(ppu_context* ctx, player p, bool ground_before, int32_t fall_x, int32_t fall_y)
{
    guest_call call(ctx);
    const profile m = mode();
    const kind k = kind_of(p);
    body& b = g_c.b;
    if (!ground_before) {
        const bool wall = p.u32(P_SPEED_X) != g_c.x;
        if (wall) b.vx = from_guest(m, p.s32(P_SPEED_X));
        if (p.ground()) {
            call(func_000982CC, p.at, 0u);          /* the game's landing, for all that is not speed */
            b.angle = p.angle();
            if (m == MANIA) mania::land(b); else md::land(b, fall_x, fall_y);
            b.jumping = b.roll_jump = b.no_air_control_once = false;
            write_ground(p);
            g_c.know_ground = true;
            g_c.know_air = false;
            /* A charged Drop Dash and the states of springs have a landing of their own. */
            if (k == AIR && !sonic4_drop_dash_charging()) { set_sequence(call, p, SEQ_STAND); write_ground(p); }
            return;
        }
        if (k == AIR && p.u32(P_SPEED_Y) != g_c.y) b.vy = from_guest(m, p.s32(P_SPEED_Y));      /* a ceiling */
        g_c.x = p.u32(P_SPEED_X);
        if (k == AIR) g_c.y = p.u32(P_SPEED_Y);
        return;
    }
    if (p.u32(P_GROUND_SPEED) != g_c.g) {           /* a wall */
        g_c.g = p.u32(P_GROUND_SPEED);
        b.g = from_guest(m, p.s32(P_GROUND_SPEED));
        along_ground(m, b);
    }
    const uint8_t last = b.angle;
    b.angle = p.angle();
    bool off = !p.ground();
    if (m == MEGA_DRIVE) { if (k != SPIN && md::slip(b)) off = true; }
    else if (!off) mania::turn_side(b);
    if (off) {
        if (m == MANIA) { b.angle = last; along_ground(m, b); mania::leave(b); }
        fall(call, p, k == ROLL);
    } else write_ground(p);
}

/* 000DB594 is the game's own way to move in short pieces; fast falls need it. */
void collide(ppu_context* ctx, guest_fn original, bool in_pieces)
{
    const player p{ (uint32_t)ctx->gpr[3] };
    if (!g_c.moved || p.at != g_c.at) { finish(original, ctx); return; }
    g_c.moved = false;                              /* the calls inside this one are not another step */
    const bool ground = p.ground();
    const int32_t fall_x = g_c.b.vx, fall_y = g_c.b.vy;
    const uint32_t flags = p.u32(P_MOVE_FLAGS), x = p.u32(P_SPEED_X), y = p.u32(P_SPEED_Y), g = p.u32(P_GROUND_SPEED);
    p.set(P_MOVE_FLAGS, flags & ~MOVE_SLOPE);       /* or landing on a slope would change the speed here */
    const bool far = mag(p.s32(P_MOVED_X)) > 14 << 12 || mag(p.s32(P_MOVED_Y)) > 14 << 12;
    {
        const uint64_t sp = ctx->gpr[1], lr = ctx->lr;
        finish(!in_pieces && !ground && far ? func_000DB594 : original, ctx);
        ctx->gpr[1] = sp; ctx->lr = lr; ctx->gpr[3] = p.at;
    }
    p.set(P_MOVE_FLAGS, p.u32(P_MOVE_FLAGS) | (flags & MOVE_SLOPE));
    LAB(g_row.wall = p.u32(P_SPEED_X) != x || (ground && p.u32(P_GROUND_SPEED) != g);
        g_row.ceiling = !p.ground() && p.u32(P_SPEED_Y) != y;)
    (void)x; (void)y; (void)g;
    touched(ctx, p, ground, fall_x, fall_y);
    LAB(lab_close(p);)
}

} // namespace

extern "C" void sonic4_classic_created(void)
{
    g_c = {};
    g_c.masked = -1;
    g_c.water = -1;
}

extern "C" void sonic4_classic_before_decide(ppu_context* ctx, uint32_t at)
{
    const player p{ at };
    const profile m = (profile)sonic4_classic_physics();
    /* A new attempt starts its clock at zero; one that goes on from a checkpoint is still the same result. */
    if (vm_read32(GAME_STATE + 0x28) == 0) sonic4_classic_physics_reset_used();
    if (m != g_c.mode) {
        g_c.mode = m;
        g_c.know_ground = g_c.know_air = false;
        g_c.rest_x = g_c.rest_y = 0;
    }
    g_c.moved = g_c.jumped = false;
    g_c.at = at;
    LAB(g_row.steps++; g_row.open = false; g_row.carry[0] = g_row.carry[1] = 0; g_taken = 0;)
    g_c.active = m != OFF && vm_read8(at + P_CHARACTER) < 2 && !(p.u32(P_FLAGS) & FLAG_NOT_HIS_OWN)
              && p.u32(P_GIMMICK) == 0 && p.u16(P_GRAVITY_TURN) == 0;
    rules_of_sequences(p, g_c.active ? m : OFF);
    if (!g_c.active) { g_c.know_ground = g_c.know_air = false; g_c.b.lock = 0; g_c.water = -1; return; }
    sonic4_classic_physics_mark_used();

    guest_call call(ctx);
    const uint16_t held = p.u16(P_KEY_HELD);
    g_c.k = { call(func_0008BB98, at) != 0, call(func_0008BC18, at) != 0, (held & KEY_DOWN) != 0, (held & KEY_JUMP) != 0 };
    g_c.was = kind_of(p);
    if (p.ground() && (g_c.was == AIR || g_c.was == THROWN)) {      /* landed on the last step */
        g_c.was = WALK;
        if ((p.u16(P_KEY_PUSH) & KEY_JUMP) && !sonic4_drop_dash_charging()) {
            const uint32_t g = p.u32(P_GROUND_SPEED);
            set_sequence(call, p, SEQ_STAND);       /* what the acts throw him with does not take a jump there */
            p.set(P_GROUND_SPEED, g);
        }
    }
    if (p.ground()) {
        g_c.b.angle = p.angle();
        if (!g_c.know_ground) { g_c.b.side = mania::FLOOR; mania::turn_side(g_c.b); }
    }
    read_speed(p, g_c.was);
    choose_numbers(p);
    LAB(g_row.seq[0] = (int)p.u32(P_SEQ); g_row.angle = p.u16(P_ANGLE); g_row.had_ground = p.ground();
        g_row.before = p.s32(P_GROUND_SPEED);)
    if (g_c.was == SPIN && (m == MANIA || g_c.k.down))      /* the Mega Drive lets go before the charge fades */
        g_c.b.spin = (m == MANIA ? mania::spin_step : md::spin_step)(g_c.b.spin, (p.u16(P_KEY_PUSH) & KEY_JUMP) != 0);
    /* The Mega Drive looks at how he was drawn: a press as he lets go of down still charges. */
    if (m == MEGA_DRIVE && p.ground() && p.u32(P_SEQ) == SEQ_CROUCHED && !g_c.k.down && (p.u16(P_KEY_PUSH) & KEY_JUMP)) set_sequence(call, p, SEQ_SPIN);
    g_c.hidden = p.ground() && p.u32(P_SEQ) == SEQ_CROUCHED;
    if (g_c.hidden) p.set(P_GROUND_SPEED, 0);       /* crouched with any speed at all, the game would roll */
    if (g_c.was == WALK || g_c.was == ROLL || g_c.was == SPIN) p.set(P_NO_SLIP_TIMER, 0x2000);
    if (p.u32(P_SEQ) == SEQ_JUMP) p.set(P_FLAGS, (p.u32(P_FLAGS) & ~FLAG_CUT) | FLAG_NO_CUT);
}

/* A jump begins. */
SONIC4_UW_HOOK(0009A50C)
{
    const player p{ (uint32_t)ctx->gpr[3] };
    const bool ours = vm_read8(p.at + P_PLAYER_ID) == 0 && g_c.active && p.ground() && (g_c.was == WALK || g_c.was == ROLL);
    const profile m = mode();
    finish(original, ctx);
    if (!ours) return;
    body& b = g_c.b;
    if (m == MANIA) {
        keys k = g_c.k;
        const uint32_t from = p.u32(P_SEQ_BEFORE);
        if (from >= SEQ_LOOK_UP && from <= SEQ_CROUCH_END && from != SEQ_LOOK_UP_END) k.left = k.right = false;
        b.jumping = mania::jump_step(b, k, g_c.n, g_c.was == ROLL);
    } else {
        md::jump(b, g_c.n);
        b.jumping = true;
    }
    b.roll_jump = m == MEGA_DRIVE && g_c.was == ROLL;
    b.no_air_control_once = false;
    p.set(P_FLAGS, p.u32(P_FLAGS) | FLAG_NO_CUT);
    write_air(p);
    g_c.know_air = true;
    g_c.know_ground = false;
    g_c.jumped = true;
}

/* The player moves. */
SONIC4_UW_HOOK(0009AE60)
{
    const player p{ (uint32_t)ctx->gpr[3] };
    if (vm_read8(p.at + P_PLAYER_ID) == 0 && g_c.hidden) {
        g_c.hidden = false;
        p.set(P_GROUND_SPEED, g_c.g);
    }
    if (vm_read8(p.at + P_PLAYER_ID) != 0 || !g_c.active || (p.u32(P_FLAGS) & FLAG_NOT_HIS_OWN) || p.u32(P_GIMMICK) != 0) {
        finish(original, ctx);
        if (vm_read8(p.at + P_PLAYER_ID) == 0) g_c.know_ground = g_c.know_air = false;
        return;
    }
    const profile m = mode();
    const kind k = kind_of(p);
    body& b = g_c.b;
    const bool released = g_c.was == SPIN && k == ROLL;
    if (k == OTHER || (k == THROWN && (p.u32(P_FLAGS) & FLAG_NO_AIR_CONTROL))) {
        finish(original, ctx);
        g_c.know_ground = g_c.know_air = false;
        return;
    }
    if (!released) read_speed(p, k);
    LAB(g_row.kind = g_c.jumped ? 7 : released ? 6 : k; g_row.seq[1] = (int)p.u32(P_SEQ); g_row.taken = g_taken; g_row.open = true;
        g_row.start[0] = g_c.jumped ? g_row.before : p.s32(P_GROUND_SPEED); g_row.start[1] = p.s32(P_SPEED_X); g_row.start[2] = p.s32(P_SPEED_Y);
        g_row.wall = g_row.ceiling = 0;)
    if (p.u32(P_PAUSE)) {
        const uint32_t x = p.u32(P_SPEED_X), y = p.u32(P_SPEED_Y);
        move_by(ctx, original, p, 0, 0, false);
        p.set(P_SPEED_X, x);
        p.set(P_SPEED_Y, y);
        return;
    }

    guest_call call(ctx);
    if (g_c.jumped) {
        move_by(ctx, original, p, b.dx, b.dy, m == MANIA);
        write_air(p);
        g_c.moved = m == MANIA;         /* the Mega Drive leaves this step at that */
        LAB(if (m != MANIA) lab_close(p);)
        return;
    }
    if (k == THROWN) {
        if (m == MANIA) mania::air_control(b, g_c.k, g_c.n); else md::air_control(b, g_c.k, g_c.n);
        write_air_x(p);
        const uint32_t row = p.u32(P_SEQ_ATTR) + 8 * p.u32(P_SEQ), attr = vm_read32(row);
        vm_write32(row, attr & ~ATTR_AIR);
        finish(original, ctx);
        vm_write32(row, attr);
        b.vy = from_guest(m, p.s32(P_SPEED_Y));
        g_c.moved = true;
        return;
    }
    if (k == AIR) {
        if (m == MANIA) mania::air(b, g_c.k, g_c.n); else md::air(b, g_c.k, g_c.n);
        move_by(ctx, original, p, b.dx, b.dy, true);
        write_air(p);
        g_c.moved = true;
        return;
    }
    change next = change::NONE;
    if (k == SPIN) {
        if (g_c.was != SPIN) b.spin = 0;
        b.g = b.vx = b.vy = b.dx = b.dy = 0;
    } else if (released) {
        const int32_t v = m == MANIA ? mania::spin_speed(b.spin, g_c.n) : md::spin_speed(b.spin, g_c.n);
        b.g = p.u32(P_DISP_FLAGS) & DISP_LEFT ? -v : v;
        b.dx = b.dy = 0;
        if (m == MANIA) { along_ground(m, b); b.dx = b.vx; b.dy = b.vy; }
    } else if (k == ROLL) next = m == MANIA ? mania::roll(b, g_c.k, g_c.n) : md::roll(b, g_c.k, g_c.n);
    else {
        keys held = g_c.k;
        const uint32_t seq = p.u32(P_SEQ);
        if (m == MANIA && seq >= SEQ_LOOK_UP && seq <= SEQ_CROUCH_END && seq != SEQ_LOOK_UP_END) held.left = held.right = held.down = false;
        next = m == MANIA ? mania::walk(b, held, g_c.n) : md::walk(b, held, g_c.n);
    }
    g_c.know_ground = true;
    write_ground(p);
    move_by(ctx, original, p, b.dx, b.dy, false);
    p.set(P_SPEED_X, 0);
    p.set(P_SPEED_Y, 0);
    if (next == change::FALL) fall(call, p, false);
    else if (next != change::NONE) {
        set_sequence(call, p, next == change::ROLL ? SEQ_ROLL : SEQ_STAND);
        write_ground(p);
    } else if (k == WALK) crouch(call, p);
    g_c.moved = true;
}

SONIC4_UW_HOOK(000D183C) { collide(ctx, original, false); }
SONIC4_UW_HOOK(000DB594) { collide(ctx, original, true); }
