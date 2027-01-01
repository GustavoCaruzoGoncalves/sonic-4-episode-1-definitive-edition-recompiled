/* classic_rules.h -- how Sonic moves in Sonic Mania, and the same rules with
 * numbers for the acts of this game.
 *
 * Pure functions on whole numbers, so they can be tested without the game. They
 * work in Mania's own units, because the last bit matters: 1/65536 pixel per
 * step, and angles of 256 to the turn.
 *
 * Written from the described behaviour of that game. docs/CLASSIC_PHYSICS.md has
 * the table of numbers, the sources and the comparison.
 */
#ifndef SONIC4_CLASSIC_RULES_H
#define SONIC4_CLASSIC_RULES_H

#include <cmath>
#include <cstdint>

namespace classic {

struct numbers {
    int32_t top, accel, brake;          /* ground */
    int32_t friction, roll_friction;
    int32_t air_accel;
    int32_t gravity, jump, release_cap; /* letting go of jump leaves at most this much upward speed */
    int32_t spin_base;                  /* spin dash without a charge */
    /* Mania's to the last bit: the air takes speed near the top of a jump, and a push
     * against a slow ball turns it round, which can hold it still on a wall. */
    bool exact;
};

struct keys { bool left, right, down, jump_held; };

struct body {
    int32_t g;              /* speed along the ground */
    int32_t vx, vy;         /* speed in the air; on the ground, that of the last step */
    int32_t dx, dy;         /* what this step moves him */
    int32_t spin;           /* charge of the spin dash */
    int32_t lock;           /* steps left without control on a slope */
    uint8_t angle;
    uint8_t side;           /* which side of the ground he runs on */
    bool jumping, no_air_control_once;
};

enum class change { NONE, ROLL, UNROLL, FALL };

constexpr int32_t mag(int32_t v) { return v < 0 ? -v : v; }
constexpr int32_t shr(int32_t v, int n) { return v >> n; }     /* arithmetic */

/* ---- sine ---------------------------------------------------------------- */
struct tables {
    int16_t sine[256];
    tables()
    {
        for (int i = 0; i < 256; i++) {
            const double s = i & 127 ? std::sin(i * 3.14159265358979323846 / 128.0) : 0.0;
            sine[i] = (int16_t)((int)(512.0 * s) >> 1);
        }
    }
};
inline int32_t sine(uint8_t a)   { static const tables t; return t.sine[a]; }
inline int32_t cosine(uint8_t a) { return sine((uint8_t)(a + 64)); }

inline void along_ground(body& b)
{
    b.vx = (int32_t)(((int64_t)b.g * cosine(b.angle)) >> 8);
    b.vy = (int32_t)(((int64_t)b.g * sine(b.angle)) >> 8);
}

/* ---- the tables of numbers ----------------------------------------------- */
/* Mania's rules for the acts of Sonic 4, which are drawn for running at 9 (Super
 * 15): he runs, jumps in water and leaves a spin dash as fast as here, keeps his
 * speed in the air, and stops twice as soon as in Mania. Slopes, the ball and
 * falling off a wall are Mania's, but no push holds the ball still on a slope. */
inline numbers pick_adapted(bool super, bool water, bool shoes)
{
    numbers n = { super ? 0xF0000 : shoes ? 0xC0000 : 0x90000, super ? 0x3000 : shoes ? 0x1800 : 0xC00, super ? 0x10000 : 0x8000,
                  0x1800, 0x600, 0, 0x3800, super ? 0x80000 : 0x68000, -0x40000, super ? 0xB0000 : 0x90000, false };
    if (water) {
        n.top = n.top * 2 / 3; n.accel >>= 1; n.brake >>= 1; n.friction >>= 1; n.roll_friction >>= 1;
        n.gravity = 0x1000; n.jump = 0x40000; n.release_cap = -0x20000;
    }
    n.air_accel = n.accel * 2;
    return n;
}

inline numbers pick(bool adapted, bool super, bool water, bool shoes)
{
    if (adapted) return pick_adapted(super, water, shoes);
    static const int32_t rows[8][6] = {     /* top, accel, brake, roll friction, jump, cap */
        { 0x60000, 0xC00, 0x8000, 0x600, 0x68000, -0x40000 }, { 0x30000, 0x600, 0x4000, 0x300, 0x38000, -0x20000 },
        { 0xA0000, 0x3000, 0x10000, 0x600, 0x80000, -0x40000 }, { 0x50000, 0x1800, 0x8000, 0x300, 0x38000, -0x20000 },
        { 0xC0000, 0x1800, 0x8000, 0x600, 0x68000, -0x40000 }, { 0x60000, 0xC00, 0x4000, 0x300, 0x38000, -0x20000 },
        { 0xC0000, 0x1800, 0x8000, 0x600, 0x80000, -0x40000 }, { 0x60000, 0xC00, 0x4000, 0x300, 0x38000, -0x20000 } };
    const int32_t* r = rows[(water ? 1 : 0) | (super ? 2 : 0) | (shoes ? 4 : 0)];
    return { r[0], r[1], r[2], r[1] >> (shoes ? 1 : super ? 2 : 0), r[3], r[1] * 2,
             water ? 0x1000 : 0x3800, r[4], r[5], super ? 0xB0000 : 0x80000, true };
}

/* ---- the steps ----------------------------------------------------------- */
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

inline int32_t to_zero(int32_t v, int32_t by) { return v > 0 ? (v > by ? v - by : 0) : (v < -by ? v + by : 0); }

inline bool lets_go(body& b)
{
    if (b.side == FLOOR || b.angle < 0x40 || b.angle > 0xC0 || mag(b.g) >= 0x20000) return false;
    along_ground(b);
    b.angle = 0; b.side = FLOOR;
    return true;
}

inline change ground_speed(body& b, const keys& k, const numbers& n)
{
    const int32_t s = sine(b.angle), pull = s * 0x20;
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
            b.g = to_zero(b.g, n.friction);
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
        along_ground(b);
        if (k.down && !k.left && !k.right && mag(b.g) >= ROLL_FROM) c = change::ROLL;
    }
    b.dx = b.vx; b.dy = b.vy;
    return c;
}

inline change roll(body& b, const keys& k, const numbers& n)
{
    const int32_t before = b.g, s = sine(b.angle);
    change c = change::NONE;
    if (k.right && b.g < 0) b.g = n.exact || b.g < -0x2000 ? b.g + 0x2000 : 0;
    if (k.left && b.g > 0)  b.g = n.exact || b.g > 0x2000 ? b.g - 0x2000 : 0;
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
    else along_ground(b);
    b.dx = b.vx; b.dy = b.vy;
    return c;
}

/* After the ground speed of the same step, which `walk` or `roll` worked out. */
inline void jump(body& b, const numbers& n)
{
    const int64_t s = sine(b.angle), c = cosine(b.angle), j = n.gravity + n.jump;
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
    if (n.exact && b.vy > -0x40000 && b.vy < 0) b.vx -= shr(b.vx, 5);
    if (k.left && b.vx > -n.top)  b.vx -= n.air_accel;
    if (k.right && b.vx < n.top)  b.vx += n.air_accel;
}

inline void air(body& b, const keys& k, const numbers& n)
{
    if (!b.no_air_control_once) air_control(b, k, n);
    b.no_air_control_once = false;
    b.vy += n.gravity;
    if (b.jumping && b.vy < n.release_cap && !k.jump_held) {
        if (n.exact) b.vx -= shr(b.vx, 5);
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
    along_ground(b);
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
} // namespace classic
#endif
