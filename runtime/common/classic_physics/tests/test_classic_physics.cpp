/* test_classic_physics.cpp -- the choice and the rules, without the game.
 *
 *   test_classic_physics off|megadrive|mania|wrong|bench
 *   test_classic_physics batch < cases       one step per line, for test_reference.py
 */
#include "../classic_physics.h"
#include "../classic_rules.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace classic;

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void set(const char* name, const char* value)
{
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1); else unsetenv(name);
#endif
}

/* What anyone can look up about the classics. */
static void known(profile p)
{
    const int32_t px = p == MANIA ? 0x10000 : 0x100;
    const numbers n = pick(p, false, false, false);
    body b{};
    keys right{}; right.right = true;
    int steps = 0;
    const auto walk = [&](const keys& k) { return p == MANIA ? mania::walk(b, k, n) : md::walk(b, k, n); };
    while (b.g < 6 * px && steps < 1000) { walk(right); steps++; }
    CHECK(steps == 128 && b.g == 6 * px);           /* 6 px/step after 128 steps, and no more */
    for (int i = 0; i < 100; i++) walk(right);
    CHECK(b.g == 6 * px);
    b.g = 9 * px;                                   /* faster than that is kept while he runs */
    for (int i = 0; i < 100; i++) walk(right);
    CHECK(b.g == 9 * px);
    for (steps = 0; b.g && steps < 1000; steps++) walk(keys{});
    CHECK(steps == 192);                            /* and lost at 12/256 per step when he lets go */

    b = {};
    if (p == MANIA) mania::jump(b, n); else md::jump(b, n);
    b.jumping = true;
    keys held{}; held.jump_held = true;
    int64_t y = b.dy, top = y;
    for (steps = 1; steps < 200; steps++) {
        if (p == MANIA) mania::air(b, held, n); else md::air(b, held, n);
        y += b.dy;
        if (y < top) top = y;
        if (y >= 0) break;
    }
    /* 106.6 pixels: Mania's own jump begins with a step of gravity on top and moves at once. 99.8 on the Mega Drive. */
    CHECK(-top * 64 == (p == MANIA ? 6820 : 6390) * (int64_t)px);
    for (int a = 0; a < 256; a++) {                 /* a straight line stays straight */
        const int32_t s = sine(p, (uint8_t)a), c = cosine(p, (uint8_t)a);
        CHECK(s * s + c * c > 64000 && s * s + c * c <= 65536 + 300);
    }
}

static int batch()
{
    char op[16];
    int p, super, water, shoes, held, pushed;
    body b{};
    while (scanf("%15s %d %d %d %d %d %d", op, &p, &super, &water, &shoes, &held, &pushed) == 7) {
        int angle, side, rolling, roll_jump, jumping, once, fx, fy;
        if (scanf("%d %d %d %d %d %d %d %d %d %d %d %d %d", &b.g, &b.vx, &b.vy, &angle, &side, &b.lock, &b.spin,
                  &rolling, &roll_jump, &jumping, &once, &fx, &fy) != 13) return 1;
        b.angle = (uint8_t)angle; b.side = (uint8_t)side; b.dx = b.dy = 0;
        b.roll_jump = roll_jump; b.jumping = jumping; b.no_air_control_once = once;
        const profile m = (profile)p;
        const numbers n = pick(m, super, water, shoes);
        const keys k = { (held & 1) != 0, (held & 2) != 0, (held & 4) != 0, (held & 8) != 0 };
        int r = 0;
        const auto is = [&](const char* s) { return !strcmp(op, s); };
        if (is("walk")) r = (int)(m == MANIA ? mania::walk(b, k, n) : md::walk(b, k, n));
        else if (is("roll")) r = (int)(m == MANIA ? mania::roll(b, k, n) : md::roll(b, k, n));
        else if (is("air")) { if (m == MANIA) mania::air(b, k, n); else md::air(b, k, n); }
        else if (is("jump")) {
            if (m == MANIA) mania::jump_step(b, k, n, rolling);
            else md::jump(b, n);
        }
        else if (is("land")) { if (m == MANIA) mania::land(b); else md::land(b, fx, fy); }
        else if (is("slip")) r = md::slip(b);
        else if (is("side")) mania::turn_side(b);
        else if (is("leave")) mania::leave(b);
        else if (is("spin")) b.spin = m == MANIA ? mania::spin_step(b.spin, pushed) : md::spin_step(b.spin, pushed);
        else if (is("release")) b.g = m == MANIA ? mania::spin_speed(b.spin, n) : md::spin_speed(b.spin, n);
        else if (is("water")) { if (m == MANIA) mania::water(b, pushed); else md::water(b, pushed); }
        else return 1;
        printf("%d %d %d %d %d %d %d %d %d %d\n", r, b.g, b.vx, b.vy, b.dx, b.dy, b.angle, b.side, b.lock, b.spin);
    }
    return 0;
}

int main(int argc, char** argv)
{
    const char* mode = argc > 1 ? argv[1] : "off";
    const auto is = [&](const char* m) { return !strcmp(mode, m); };
    if (is("batch")) return batch();
    set("PS3RECOMP_AUTO_BENCH", nullptr);
    if (is("off")) { set("SONIC4_PHYSICS", nullptr); CHECK(sonic4_classic_physics() == 0); }
    else if (is("megadrive")) { set("SONIC4_PHYSICS", "megadrive"); CHECK(sonic4_classic_physics() == 1); known(MEGA_DRIVE); }
    else if (is("mania")) {
        set("SONIC4_PHYSICS", "mania"); CHECK(sonic4_classic_physics() == 2); known(MANIA);
        set("SONIC4_PHYSICS", "megadrive");
        CHECK(sonic4_classic_physics() == 2);           /* until the menu says so */
        sonic4_classic_physics_reload();
        CHECK(sonic4_classic_physics() == 1);
    }
    else if (is("wrong")) { set("SONIC4_PHYSICS", "Mania"); CHECK(sonic4_classic_physics() == 0); }
    else if (is("bench")) { set("SONIC4_PHYSICS", "mania"); set("PS3RECOMP_AUTO_BENCH", "1"); CHECK(sonic4_classic_physics() == 0); }
    else CHECK(!"unknown mode");
    CHECK(!sonic4_classic_physics_used());
    sonic4_classic_physics_mark_used();
    CHECK(sonic4_classic_physics_used());
    sonic4_classic_physics_reset_used();
    CHECK(!sonic4_classic_physics_used());
    printf("test_classic_physics %s: %s\n", mode, failures ? "FAILED" : "ok");
    return failures != 0;
}
