/* classic_rules.h -- how Sonic moves in the Mega Drive games and in Sonic Mania.
 *
 * Pure functions on whole numbers, so they can be tested without the game. Each
 * profile works in the units of its own game, because the last bit matters:
 *
 *   Mega Drive   1/256 pixel per step, angles of 256 to the turn (the rules of
 *                Sonic 3 & Knuckles)
 *   Mania        1/65536 pixel per step, the same angles
 *
 * Written from the described behaviour of both games. docs/CLASSIC_PHYSICS.md
 * has the table of numbers, the sources and the comparison.
 */
#ifndef SONIC4_CLASSIC_RULES_H
#define SONIC4_CLASSIC_RULES_H

#include <cmath>
#include <cstdint>

namespace classic {

enum profile : int { OFF = 0, MEGA_DRIVE = 1, MANIA = 2 };

struct numbers {
    int32_t top, accel, brake;          /* ground; accel is also the ground friction unless said otherwise */
    int32_t friction, roll_friction;
    int32_t air_accel;
    int32_t gravity, jump, release_cap; /* letting go of jump leaves at most this much upward speed */
    int32_t spin_base;                  /* spin dash without a charge */
};

struct keys { bool left, right, down, jump_held; };

struct body {
    int32_t g;              /* speed along the ground */
    int32_t vx, vy;         /* speed in the air; on the ground, that of the last step */
    int32_t dx, dy;         /* what this step moves him */
    int32_t spin;           /* charge of the spin dash */
    int32_t lock;           /* steps left without control on a slope */
    uint8_t angle;
    uint8_t side;           /* Mania: which side of the ground he runs on */
    bool rolling, roll_jump, jumping, no_air_control_once;
};

enum class change { NONE, ROLL, UNROLL, FALL };

constexpr int32_t mag(int32_t v) { return v < 0 ? -v : v; }
constexpr int32_t shr(int32_t v, int n) { return v >> n; }     /* arithmetic, as both games do */

/* ---- sine ---------------------------------------------------------------- */
struct tables {
    int16_t md[256], mania[256];
    tables()
    {
        for (int i = 0; i < 256; i++) {
            const double s = i & 127 ? std::sin(i * 3.14159265358979323846 / 128.0) : 0.0;
            md[i] = (int16_t)(256.0 * s);
            mania[i] = (int16_t)((int)(512.0 * s) >> 1);
        }
        md[147] = md[237] = -117;       /* two entries of the original table are off by two */
    }
};
inline const tables& table() { static const tables t; return t; }
inline int32_t sine(profile p, uint8_t a)   { return p == MANIA ? table().mania[a] : table().md[a]; }
inline int32_t cosine(profile p, uint8_t a) { return sine(p, (uint8_t)(a + 64)); }

inline void along_ground(profile p, body& b)
{
    b.vx = (int32_t)(((int64_t)b.g * cosine(p, b.angle)) >> 8);
    b.vy = (int32_t)(((int64_t)b.g * sine(p, b.angle)) >> 8);
}

/* ---- the tables of numbers ----------------------------------------------- */
inline numbers pick(profile p, bool super, bool water, bool shoes)
{
    if (p == MANIA) {
        static const int32_t rows[8][6] = {     /* top, accel, brake, roll friction, jump, cap */
            { 0x60000, 0xC00, 0x8000, 0x600, 0x68000, -0x40000 }, { 0x30000, 0x600, 0x4000, 0x300, 0x38000, -0x20000 },
            { 0xA0000, 0x3000, 0x10000, 0x600, 0x80000, -0x40000 }, { 0x50000, 0x1800, 0x8000, 0x300, 0x38000, -0x20000 },
            { 0xC0000, 0x1800, 0x8000, 0x600, 0x68000, -0x40000 }, { 0x60000, 0xC00, 0x4000, 0x300, 0x38000, -0x20000 },
            { 0xC0000, 0x1800, 0x8000, 0x600, 0x80000, -0x40000 }, { 0x60000, 0xC00, 0x4000, 0x300, 0x38000, -0x20000 } };
        const int32_t* r = rows[(water ? 1 : 0) | (super ? 2 : 0) | (shoes ? 4 : 0)];
        return { r[0], r[1], r[2], r[1] >> (shoes ? 1 : super ? 2 : 0), r[3], r[1] * 2,
                 water ? 0x1000 : 0x3800, r[4], r[5], super ? 0xB0000 : 0x80000 };
    }
    numbers n = { 0x600, 0xC, 0x80, 0, 0, 0, 0x38, 0x680, -0x400, 0x800 };
    if (super) { n.top = 0xA00; n.accel = 0x30; n.brake = 0x100; n.jump = 0x800; n.spin_base = 0xB00; }
    if (water) {
        n.top = super ? 0x500 : 0x300; n.accel = super ? 0x18 : 6; n.brake = super ? 0x80 : 0x40;
        n.gravity = 0x10; n.jump = 0x380; n.release_cap = -0x200;
    } else if (shoes) { n.top = 0xC00; n.accel = 0x18; n.brake = 0x80; }
    n.friction = super ? 0xC : n.accel;
    n.roll_friction = super ? 6 : n.accel >> 1;
    n.air_accel = n.accel * 2;
    return n;
}

/* ---- Mega Drive ---------------------------------------------------------- */
namespace md {
constexpr profile P = MEGA_DRIVE;
constexpr int32_t ROLL_MAX_X = 0x1000, LAND_MAX = 0xFC0, RISE_MAX = -0xFC0;
constexpr int32_t ROLL_FROM = 0x100, UNROLL_UNDER = 0x80, CROUCH_UNDER = 0x100;

constexpr bool on_ceiling(uint8_t a) { return (uint8_t)(a + 0x60) >= 0xC0; }

inline int32_t to_zero(int32_t v, int32_t by) { return v > 0 ? (v > by ? v - by : 0) : (v < -by ? v + by : 0); }

/* Pushing in the direction `s`. Speed above the top is kept, never added to. */
inline int32_t push(int32_t v, int32_t s, int32_t by, int32_t top)
{
    const int32_t forward = v * s;
    if (forward + by < top) return v + s * by;
    return forward >= top ? v : s * top;
}

inline change walk(body& b, const keys& k, const numbers& n)
{
    if (!on_ceiling(b.angle)) {
        const int32_t pull = shr(sine(P, b.angle) * 0x20, 8);
        if (b.g || mag(pull) >= 0xD) b.g += pull;
    }
    if (!b.lock) {
        if (k.left)  b.g = b.g > 0 ? (b.g >= n.brake ? b.g - n.brake : -0x80) : push(b.g, -1, n.accel, n.top);
        if (k.right) b.g = b.g < 0 ? (b.g < -n.brake ? b.g + n.brake : 0x80) : push(b.g, 1, n.accel, n.top);
    }
    if (!k.left && !k.right) b.g = to_zero(b.g, n.friction);
    along_ground(P, b);
    b.dx = b.vx; b.dy = b.vy;
    return k.down && !k.left && !k.right && mag(b.g) >= ROLL_FROM ? change::ROLL : change::NONE;
}

inline change roll(body& b, const keys& k, const numbers& n)
{
    if (!on_ceiling(b.angle)) {
        int32_t pull = shr(sine(P, b.angle) * 0x50, 8);
        if (b.g < 0 ? pull >= 0 : pull < 0) pull = shr(pull, 2);        /* uphill */
        b.g += pull;
    }
    if (!b.lock) {
        if (k.left && b.g > 0)  b.g = b.g >= 0x20 ? b.g - 0x20 : -0x80;
        if (k.right && b.g < 0) b.g = b.g < -0x20 ? b.g + 0x20 : 0x80;
    }
    b.g = to_zero(b.g, n.roll_friction);
    along_ground(P, b);
    if (b.vx > ROLL_MAX_X) b.vx = ROLL_MAX_X;
    if (b.vx < -ROLL_MAX_X) b.vx = -ROLL_MAX_X;
    b.dx = b.vx; b.dy = b.vy;
    return mag(b.g) < UNROLL_UNDER ? change::UNROLL : change::NONE;
}

/* Adds to the speed of the step before, and the rest of the step is skipped. */
inline void jump(body& b, const numbers& n)
{
    b.vx += shr(n.jump * sine(P, b.angle), 8);
    b.vy += shr(n.jump * sine(P, (uint8_t)(b.angle - 0x40)), 8);
    b.dx = b.dy = 0;
}

inline void air_control(body& b, const keys& k, const numbers& n)
{
    if (!b.roll_jump) {
        /* Not the ground's rule: here turning round is not braking. */
        if (k.left)  b.vx = push(b.vx, -1, n.air_accel, n.top);
        if (k.right) b.vx = push(b.vx, 1, n.air_accel, n.top);
    }
    if (b.vy >= -0x400 && b.vy < 0) b.vx -= shr(b.vx, 5);
}

inline void air(body& b, const keys& k, const numbers& n)
{
    if (b.jumping) { if (b.vy < n.release_cap && !k.jump_held) b.vy = n.release_cap; }
    else if (b.vy < RISE_MAX) b.vy = RISE_MAX;
    air_control(b, k, n);
    b.dx = b.vx; b.dy = b.vy;       /* the pull of this step shows on the next one */
    b.vy += n.gravity;
}

/* Which way he is going, in quarters centred on down, left, up and right. */
enum { DOWN, LEFT, UP, RIGHT };
inline int heading(int32_t vx, int32_t vy)
{
    if (!vx && !vy) return DOWN;
    const uint32_t x = (uint32_t)mag(vx), y = (uint32_t)mag(vy);
    const auto turn = [](uint32_t r) { return (int)(std::atan(r / 256.0) * 128.0 / 3.14159265358979323846 + 0.5); };
    int a = y < x ? turn((y << 8) / x) : 0x40 - turn((x << 8) / y);
    if (vx < 0) a = 0x80 - a;
    if (vy < 0) a = 0x100 - a;
    return ((a - 0x20) & 0xC0) >> 6;
}

/* `fall`: the speed before anything was hit. */
inline void land(body& b, int32_t fall_x, int32_t fall_y)
{
    const uint8_t a = b.angle;
    if (heading(fall_x, fall_y) != DOWN) b.vy = 0, b.g = b.vx;
    else if ((uint8_t)(a + 0x20) & 0x40) {
        b.vx = 0;
        if (b.vy > LAND_MAX) b.vy = LAND_MAX;
        b.g = a & 0x80 ? -b.vy : b.vy;
    } else if ((uint8_t)(a + 0x10) & 0x20) {
        b.vy = shr(b.vy, 1);
        b.g = a & 0x80 ? -b.vy : b.vy;
    } else b.vy = 0, b.g = b.vx;
}

/* After the step: too slow for the slope he is on. True when he comes off it. */
inline bool slip(body& b)
{
    if (b.lock) { b.lock--; return false; }
    if ((uint8_t)(b.angle + 0x18) < 0x30 || mag(b.g) >= 0x280) return false;
    b.lock = 30;
    const uint8_t a = (uint8_t)(b.angle + 0x30);
    if (a >= 0x60) return true;
    b.g += a >= 0x30 ? 0x80 : -0x80;
    return false;
}

inline int32_t spin_step(int32_t spin, bool pressed)
{
    spin -= spin >> 5;
    if (pressed) spin += 0x200;
    return spin > 0x800 ? 0x800 : spin;
}
inline int32_t spin_speed(int32_t spin, const numbers& n) { return n.spin_base + 0x80 * (spin >> 8); }

inline void water(body& b, bool in)
{
    if (in) { b.vx = shr(b.vx, 1); b.vy = shr(b.vy, 2); return; }
    if (b.vy >= -0x400) b.vy *= 2;
    if (b.vy < -0x1000) b.vy = -0x1000;
}
} // namespace md

/* ---- Mania --------------------------------------------------------------- */
namespace mania {
constexpr profile P = MANIA;
constexpr int32_t ROLL_FROM = 0x8800, ROLL_MAX = 0x120000, LAND_MAX = 0x180000, LEAVE_MAX_Y = 0x100000;

/* The side changes a little past the angle at which it changes back. */
enum : uint8_t { FLOOR, LEFT_WALL, ROOF, RIGHT_WALL };
inline void turn_side(body& b)
{
    const uint8_t a = b.angle;
    switch (b.side) {
    case FLOOR:      if (a > 0x80 && a < 0xDE) b.side = LEFT_WALL;
                     else if (a > 0x22 && a < 0x80) b.side = RIGHT_WALL;
                     break;
    case LEFT_WALL:  if (a > 0xE2) b.side = FLOOR; else if (a < 0x9E) b.side = ROOF; break;
    case ROOF:       if (a > 0xA2) b.side = LEFT_WALL; else if (a < 0x5E) b.side = RIGHT_WALL; break;
    case RIGHT_WALL: if (a < 0x1E) b.side = FLOOR; else if (a > 0x62) b.side = ROOF; break;
    }
}

inline bool lets_go(body& b)
{
    if (b.side == FLOOR || b.angle < 0x40 || b.angle > 0xC0 || mag(b.g) >= 0x20000) return false;
    along_ground(P, b);
    b.angle = 0; b.side = FLOOR;
    return true;
}

inline change ground_speed(body& b, const keys& k, const numbers& n)
{
    const int32_t s = sine(P, b.angle), pull = s * 0x20;
    const uint8_t a = b.angle;
    const bool rising_right = a > 0xC0 && a < 0xE4, rising_left = a > 0x1C && a < 0x40;
    if (b.lock > 0) {
        b.lock--;
        b.g += pull;
    } else {
        if (k.left && b.g > -n.top)
            b.g = b.g <= 0 ? b.g - n.accel : b.g < n.brake ? -n.brake : b.g - n.brake;
        if (k.right && b.g < n.top)
            b.g = b.g >= 0 ? b.g + n.accel : b.g > -n.brake ? n.brake : b.g + n.brake;
        if (k.left || k.right) {
            b.g += pull;
            if (k.right) {
                if (!k.left && rising_right && b.g > -0x20000 && b.g < 0x28000) b.lock = 30;
            } else if (rising_left && b.g > -0x28000 && b.g < 0x20000) b.lock = 30;
        } else {
            b.g = md::to_zero(b.g, n.friction);
            if (mag(b.g) > 0x2000) b.g += pull;
            if ((rising_right || rising_left) && mag(b.g) < 0x10000) b.lock = 30;
        }
    }
    return lets_go(b) ? change::FALL : change::NONE;
}

inline change walk(body& b, const keys& k, const numbers& n)
{
    change c = ground_speed(b, k, n);
    if (c == change::NONE) {
        along_ground(P, b);
        if (k.down && !k.left && !k.right && mag(b.g) >= ROLL_FROM) c = change::ROLL;
    }
    b.dx = b.vx; b.dy = b.vy;
    return c;
}

inline change roll(body& b, const keys& k, const numbers& n)
{
    const int32_t before = b.g, s = sine(P, b.angle);
    change c = change::NONE;
    if (k.right && b.g < 0) b.g += 0x2000;
    if (k.left && b.g > 0)  b.g -= 0x2000;
    if (b.g < 0) {
        b.g += n.roll_friction + s * (s >= 0 ? 0x14 : 0x50);
        if (b.g < -ROLL_MAX) b.g = -ROLL_MAX;
    } else if (b.g > 0) {
        b.g += s * (s <= 0 ? 0x14 : 0x50) - n.roll_friction;
        if (b.g > ROLL_MAX) b.g = ROLL_MAX;
    } else b.g += s * 0x50;
    if (b.side == FLOOR) {
        if ((b.g >= 0 && before <= 0) || (b.g <= 0 && before >= 0)) { b.g = 0; c = change::UNROLL; }
    } else if (lets_go(b)) c = change::FALL;
    if (c == change::FALL) b.vy += n.gravity;       /* letting go of a wall as a ball, he falls at once */
    else along_ground(P, b);
    b.dx = b.vx; b.dy = b.vy;
    return c;
}

/* After the ground speed of the same step, which `walk` or `roll` worked out. */
inline void jump(body& b, const numbers& n)
{
    const int64_t s = sine(P, b.angle), c = cosine(P, b.angle), j = n.gravity + n.jump;
    b.vx = (int32_t)((b.g * c + j * s) >> 8);
    b.vy = (int32_t)((b.g * s - j * c) >> 8);
    b.dx = b.vx; b.dy = b.vy;
    b.lock = 0;
    b.angle = 0; b.side = FLOOR;
}

/* The step on which he jumps: the ground speed of the step first. A ball too slow
 * for the wall it is on falls instead, and that is the answer. */
inline bool jump_step(body& b, const keys& k, const numbers& n, bool rolling)
{
    if (rolling) { if (roll(b, k, n) == change::FALL) return false; }
    else ground_speed(b, k, n);
    jump(b, n);
    return true;
}

/* The ground ended under him. */
inline void leave(body& b)
{
    if (b.vy < -LEAVE_MAX_Y) b.vy = -LEAVE_MAX_Y;
    if (b.vy > LEAVE_MAX_Y) b.vy = LEAVE_MAX_Y;
    b.side = FLOOR;
}

inline void air_control(body& b, const keys& k, const numbers& n)
{
    if (b.vy > -0x40000 && b.vy < 0) b.vx -= shr(b.vx, 5);
    if (k.left && b.vx > -n.top)  b.vx -= n.air_accel;
    if (k.right && b.vx < n.top)  b.vx += n.air_accel;
}

inline void air(body& b, const keys& k, const numbers& n)
{
    if (!b.no_air_control_once) air_control(b, k, n);
    b.no_air_control_once = false;
    b.vy += n.gravity;
    if (b.jumping && b.vy < n.release_cap && !k.jump_held) {
        b.vx -= shr(b.vx, 5);
        b.vy = n.release_cap;
    }
    b.dx = b.vx; b.dy = b.vy;
}

inline void land(body& b)
{
    const uint8_t a = b.angle;
    b.side = a > 0xA0 && a < 0xDE ? LEFT_WALL : a > 0x22 && a < 0x60 ? RIGHT_WALL : FLOOR;
    const int32_t half = shr(b.vy, 1);
    const int32_t fall = a < 0x80 ? (a < 0x10 ? 0 : a < 0x20 ? half : b.vy)
                                  : (a > 0xF0 ? 0 : a > 0xE0 ? -half : -b.vy);
    b.g = mag(b.vx) <= mag(fall) ? fall : b.vx;
    if (b.g > LAND_MAX) b.g = LAND_MAX;
    if (b.g < -LAND_MAX) b.g = -LAND_MAX;
    along_ground(P, b);
}

inline int32_t spin_step(int32_t spin, bool pressed)
{
    if (!pressed) return spin - (spin >> 5);
    spin += 0x20000;
    return spin > 0x90000 ? 0x90000 : spin;
}
inline int32_t spin_speed(int32_t spin, const numbers& n) { return n.spin_base + ((spin >> 1) & 0x7FFF8000); }

inline void water(body& b, bool in)
{
    if (in) {
        if (b.side == FLOOR) b.g = shr(b.g, 1);
        b.vx = shr(b.vx, 1); b.vy = shr(b.vy, 2);
        return;
    }
    if (b.vy >= -0x40000) b.vy *= 2;
    if (b.vy < -0x100000) b.vy = -0x100000;
}
} // namespace mania

} // namespace classic
#endif
