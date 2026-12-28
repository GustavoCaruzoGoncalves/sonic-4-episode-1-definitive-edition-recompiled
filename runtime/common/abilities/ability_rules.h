/* ability_rules.h -- the numbers and decisions of the two abilities.
 *
 * Pure functions on the game's own units, so they can be tested without the
 * game: speeds are 20.12 fixed point pixels per step (0x1000 = 1 px/step, the
 * scale of the classic games) and times are simulation steps (59.94 Hz).
 */
#ifndef SONIC4_ABILITY_RULES_H
#define SONIC4_ABILITY_RULES_H

#include <cstdint>

namespace ability {

/* Steps the command must be held in the air before the Drop Dash is ready. */
constexpr int DROP_CHARGE_STEPS = 20;
/* Ready: the ball turns faster and faster, from the first rate to the last. For
 * scale, it turns at 3.0 rolling at 8 px/step and at 4.9 after a full Spin Dash. */
constexpr float DROP_SPIN_FIRST = 2.5f, DROP_SPIN_LAST = 5.5f, DROP_SPIN_STEP = 0.1f;
constexpr float drop_dash_spin(int steps)
{
    const float rate = DROP_SPIN_FIRST + DROP_SPIN_STEP * (float)(steps - DROP_CHARGE_STEPS);
    return rate > DROP_SPIN_LAST ? DROP_SPIN_LAST : rate;
}

/* Peel Out, at the pace of Sonic CD: 0.375 px/step more on every step up to
 * 12, and letting go under 6 only stops. */
constexpr int PEEL_MIN_STEPS  = 16;
constexpr int PEEL_FULL_STEPS = 32;
constexpr int PEEL_WALK_UNTIL = 16;     /* feet walking, then running up to 10 px/step, */
constexpr int PEEL_RUN_UNTIL  = 27;     /* then the figure eight                        */
/* Steps after the launch during which the ground does not brake Sonic. */
constexpr int PEEL_COAST_STEPS = 40;

/* Steps the camera waits after either impulse, as after the Spin Dash. */
constexpr int CAMERA_LAG_STEPS = 8;

struct params {
    int32_t drop_speed;     /* added to what is left of the landing speed  */
    int32_t drop_max;
    int32_t peel_min;       /* launch speed at PEEL_MIN_STEPS              */
    int32_t peel_max;       /* launch speed from PEEL_FULL_STEPS on        */
};

/* For scale: the game runs at 9.0 (Super 15.0) and a full Spin Dash leaves at
 * 13.0 (Super 15.5); nothing here goes past those. */
constexpr params SONIC = { 0x8000, 0xC000, 0x6000, 0xC000 };
constexpr params SUPER = { 0xC000, 0xD000, 0x9000, 0xF000 };

constexpr int32_t magnitude(int32_t v) { return v < 0 ? -v : v; }

/* Ground speed right after a Drop Dash landing. `ground` is the speed the
 * landing itself gives (signed, right is positive); `sloped` is whether the
 * floor is inclined. An impulse never slows Sonic down, and never turns out
 * weaker than half its own speed however fast he was falling back. */
constexpr int32_t drop_dash_speed(int32_t ground, bool left, bool sloped, const params& p)
{
    const int32_t forward = left ? -ground : ground;
    int32_t speed = p.drop_speed;
    if (forward >= 0) speed += forward >> 2;        /* going that way already */
    else if (sloped)  speed += forward >> 1;        /* the slope still weighs */
    if (speed < p.drop_speed / 2) speed = p.drop_speed / 2;
    if (speed > p.drop_max) speed = p.drop_max;
    if (forward > speed) speed = forward;
    return left ? -speed : speed;
}

/* Speed stored after `steps` of preparation; 0 while a release would only stop. */
constexpr int32_t peel_out_speed(int steps, const params& p)
{
    if (steps < PEEL_MIN_STEPS) return 0;
    if (steps >= PEEL_FULL_STEPS) return p.peel_max;
    return p.peel_min + (p.peel_max - p.peel_min) * (steps - PEEL_MIN_STEPS)
                        / (PEEL_FULL_STEPS - PEEL_MIN_STEPS);
}

} // namespace ability
#endif
