/* run_pose.h -- the run with the hands thrown behind, as numbers.
 *
 * Pure functions, so they can be tested without the game. The game evaluates an
 * animation into one rotation per bone, relative to the bone before it; this gives
 * other rotations for the arms, and everything else stays the animation's: legs,
 * body, head and the pace are those of the game's own run.
 *
 * The directions are those of the model: X to its left, Y up, Z forward. They do not
 * lean with the chest, so one pose serves the three animations of the run.
 */
#ifndef SONIC4_RUN_POSE_H
#define SONIC4_RUN_POSE_H

#include <cmath>

namespace run_pose {

struct quat { float x, y, z, w; };

constexpr quat IDENTITY = { 0, 0, 0, 1 };

inline quat operator*(const quat& a, const quat& b)     /* first b, then a */
{
    return { a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
             a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
             a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
             a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}
constexpr quat inverse(const quat& q) { return { -q.x, -q.y, -q.z, q.w }; }
/* The same turn seen in a mirror that swaps left and right. */
constexpr quat mirrored(const quat& q) { return { q.x, -q.y, -q.z, q.w }; }

inline quat turn_x(float a) { return { std::sin(a / 2), 0, 0, std::cos(a / 2) }; }
inline quat turn_y(float a) { return { 0, std::sin(a / 2), 0, std::cos(a / 2) }; }
inline quat turn_z(float a) { return { 0, 0, std::sin(a / 2), std::cos(a / 2) }; }
/* The library's own order for a bone at rest: X, then Y, then Z. */
inline quat turn_xyz(float x, float y, float z) { return turn_z(z) * turn_y(y) * turn_x(x); }

inline quat blend(const quat& a, quat b, float t)
{
    float c = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (c < 0) { b = { -b.x, -b.y, -b.z, -b.w }; c = -c; }      /* the short way round */
    float p = 1 - t, q = t;
    if (c < 0.9995f) {
        const float angle = std::acos(c), s = std::sin(angle);
        p = std::sin(p * angle) / s; q = std::sin(q * angle) / s;
    }
    const quat r = { p * a.x + q * b.x, p * a.y + q * b.y, p * a.z + q * b.z, p * a.w + q * b.w };
    const float n = 1 / std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
    return { r.x * n, r.y * n, r.z * n, r.w * n };
}

/* ---- when ----------------------------------------------------------------- */

/* Steps from the game's arms to these and back. */
constexpr float FADE_STEP = 1.0f / 10;

/* How much of the pose there is on the next step. `cut` is the game going to
 * another animation at once, without a passage between the two, as it does for
 * the ball: the arms may not stay behind then. */
constexpr float next_weight(float now, bool wanted, bool cut)
{
    if (wanted) return now + FADE_STEP > 1 ? 1 : now + FADE_STEP;
    return cut || now < FADE_STEP ? 0 : now - FADE_STEP;
}
/* Starts and ends gently. */
constexpr float eased(float weight) { return weight * weight * (3 - 2 * weight); }

/* ---- where ---------------------------------------------------------------- */

/* One arm, from the arm held straight out to the side with the palm down: how far
 * it swings back (90 is straight behind), how far up, and how the palm turns. */
struct aim { float back, up, palm; };
constexpr float DEGREE = 3.14159265f / 180;
constexpr aim UPPER_ARM = { 70, 2, 110 }, FOREARM = { 80, 8, 115 }, HAND = { 82, 14, 120 };
constexpr float SWAY = 2.5f;            /* degrees, one arm up while the other is down */
constexpr float SWAY_FRAMES = 20;       /* of the animation: each of the three lasts a multiple of it */

inline quat aimed(const aim& a, float sway, bool right)
{
    const quat q = turn_y(a.back * DEGREE) * turn_z((a.up + sway) * DEGREE) * turn_x(a.palm * DEGREE);
    return right ? mirrored(q) : q;
}

/* The bones of an arm as they are at rest, relative to the bone before, and what is
 * to be. The two joints are bones that take part of the bend, for the skin. */
struct rest { quat shoulder, upper, fore, hand; };
struct arm { quat upper, elbow_joint, fore, wrist_joint, hand; };

/* `shoulder` is the turn of the bone before the arm in the model, as animated. */
inline arm behind(const quat& shoulder, const rest& r, float frame, bool right)
{
    const float sway = SWAY * std::sin(frame * (360 / SWAY_FRAMES) * DEGREE) * (right ? -1.0f : 1.0f);
    const quat upper_rest = r.shoulder * r.upper, fore_rest = upper_rest * r.fore, hand_rest = fore_rest * r.hand;
    const quat upper = aimed(UPPER_ARM, sway, right) * upper_rest;
    const quat fore = aimed(FOREARM, sway, right) * fore_rest;
    const quat hand = aimed(HAND, sway, right) * hand_rest;
    arm a;
    a.upper = inverse(shoulder) * upper;
    a.fore = inverse(upper) * fore;
    a.hand = inverse(fore) * hand;
    a.elbow_joint = blend(IDENTITY, a.fore * inverse(r.fore), 0.5f);
    a.wrist_joint = blend(IDENTITY, a.hand * inverse(r.hand), 0.5f);
    return a;
}

} // namespace run_pose
#endif
