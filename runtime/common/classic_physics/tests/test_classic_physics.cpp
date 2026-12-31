/* test_classic_physics.cpp -- the choice and the rules, without the game.
 *
 *   test_classic_physics off|mania|adapted|wrong|bench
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
static void known()
{
    const int32_t px = 0x10000;
    const numbers n = pick(false, false, false, false);
    body b{};
    keys right{}; right.right = true;
    int steps = 0;
    while (b.g < 6 * px && steps < 1000) { walk(b, right, n); steps++; }
    CHECK(steps == 128 && b.g == 6 * px);           /* 6 px/step after 128 steps, and no more */
    for (int i = 0; i < 100; i++) walk(b, right, n);
    CHECK(b.g == 6 * px);
    b.g = 9 * px;                                   /* faster than that is kept while he runs */
    for (int i = 0; i < 100; i++) walk(b, right, n);
    CHECK(b.g == 9 * px);
    for (steps = 0; b.g && steps < 1000; steps++) walk(b, keys{}, n);
    CHECK(steps == 192);                            /* and lost at 12/256 per step when he lets go */

    b = {};
    jump(b, n);
    b.jumping = true;
    keys held{}; held.jump_held = true;
    int64_t y = b.dy, top = y;
    for (steps = 1; steps < 200; steps++) {
        air(b, held, n);
        y += b.dy;
        if (y < top) top = y;
        if (y >= 0) break;
    }
    /* 106.6 pixels: the jump begins with a step of gravity on top and moves at once. */
    CHECK(-top * 64 == 6820 * (int64_t)px);
    for (int a = 0; a < 256; a++) {                 /* a straight line stays straight */
        const int32_t s = sine((uint8_t)a), c = cosine((uint8_t)a);
        CHECK(s * s + c * c > 64000 && s * s + c * c <= 65536 + 300);
    }
}

static int batch()
{
    char op[16];
    int adapted, super, water, shoes, held, pushed;
    body b{};
    while (scanf("%15s %d %d %d %d %d %d", op, &adapted, &super, &water, &shoes, &held, &pushed) == 7) {
        int angle, side, rolling, jumping, once;
        if (scanf("%d %d %d %d %d %d %d %d %d %d", &b.g, &b.vx, &b.vy, &angle, &side, &b.lock, &b.spin,
                  &rolling, &jumping, &once) != 10) return 1;
        b.angle = (uint8_t)angle; b.side = (uint8_t)side; b.dx = b.dy = 0;
        b.jumping = jumping; b.no_air_control_once = once;
        const numbers n = pick(adapted, super, water, shoes);
        const keys k = { (held & 1) != 0, (held & 2) != 0, (held & 4) != 0, (held & 8) != 0 };
        int r = 0;
        const auto is = [&](const char* s) { return !strcmp(op, s); };
        if (is("walk")) r = (int)walk(b, k, n);
        else if (is("roll")) r = (int)roll(b, k, n);
        else if (is("air")) air(b, k, n);
        else if (is("jump")) jump_step(b, k, n, rolling);
        else if (is("land")) land(b);
        else if (is("side")) turn_side(b);
        else if (is("leave")) leave(b);
        else if (is("spin")) b.spin = spin_step(b.spin, pushed);
        else if (is("release")) b.g = spin_speed(b.spin, n);
        else if (is("water")) classic::water(b, pushed);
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
    else if (is("mania")) {
        set("SONIC4_PHYSICS", "mania"); CHECK(sonic4_classic_physics() == 1); known();
        set("SONIC4_PHYSICS", "original");
        CHECK(sonic4_classic_physics() == 1);           /* until the menu says so */
        sonic4_classic_physics_reload();
        CHECK(sonic4_classic_physics() == 0);
    }
    else if (is("adapted")) {
        set("SONIC4_PHYSICS", "adapted"); CHECK(sonic4_classic_physics() == 2);
        const numbers n = pick(true, false, false, false);
        body b{};
        for (int i = 0; i < 400; i++) walk(b, keys{ false, true, false, false }, n);
        CHECK(b.g == 0x90000);                          /* the 9 of this game */
        b.g = 0x1FFFF; b.angle = 0x80; b.side = ROOF;    /* upside down under 2 px/step he falls, at 2 he does not */
        CHECK(walk(b, keys{}, n) == change::FALL);
        b.g = 0x22000; b.angle = 0x80; b.side = ROOF;
        CHECK(walk(b, keys{}, n) != change::FALL);
        b = {}; b.angle = 0x2E; b.side = RIGHT_WALL; b.g = 0x1200;   /* a ball pushed uphill rolls down all the same */
        for (int i = 0; i < 60; i++) roll(b, keys{ true, false, false, false }, n);
        CHECK(b.g > 0x30000);
        b = {};
        b.vx = 0x90000; b.vy = -0x20000;                 /* the air keeps his speed */
        air(b, keys{}, n);
        CHECK(b.vx == 0x90000);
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
