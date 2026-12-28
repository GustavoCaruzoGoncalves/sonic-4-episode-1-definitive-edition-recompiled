/* test_abilities.cpp -- the choices and the numbers, without the game. */
#include "../abilities.h"
#include "../ability_rules.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace ability;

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

static void choose(const char* drop, const char* peel, const char* music, const char* bench)
{
    set("SONIC4_DROP_DASH", drop); set("SONIC4_PEEL_OUT", peel);
    set("SONIC4_SUPER_MUSIC", music); set("PS3RECOMP_AUTO_BENCH", bench);
}

static void rules()
{
    /* Drop Dash: the numbers of Sonic Mania. */
    CHECK(drop_dash_speed(0, false, false, SONIC) == 0x8000);
    CHECK(drop_dash_speed(0, true, false, SONIC) == -0x8000);
    CHECK(drop_dash_speed(0x4000, false, false, SONIC) == 0x9000);
    CHECK(drop_dash_speed(0x14000, false, false, SONIC) == 0x14000);    /* never slower */
    CHECK(drop_dash_speed(-0x4000, false, false, SONIC) == 0x8000);     /* turned round */
    CHECK(drop_dash_speed(-0x4000, false, true, SONIC) == 0x6000);      /* on a slope */
    CHECK(drop_dash_speed(-0x20000, false, true, SONIC) == 0x4000);
    CHECK(drop_dash_speed(0, false, false, SUPER) == 0xC000);
    CHECK(drop_dash_spin(DROP_CHARGE_STEPS) == DROP_SPIN_FIRST);
    for (int i = DROP_CHARGE_STEPS; i < 200; i++) CHECK(drop_dash_spin(i + 1) >= drop_dash_spin(i));
    CHECK(drop_dash_spin(10000) == DROP_SPIN_LAST);

    /* Peel Out: the pace of Sonic CD. */
    CHECK(peel_out_speed(0, SONIC) == 0 && peel_out_speed(PEEL_MIN_STEPS - 1, SONIC) == 0);
    for (int i = PEEL_MIN_STEPS; i <= PEEL_FULL_STEPS; i++) CHECK(peel_out_speed(i, SONIC) == i * 0x600);
    CHECK(peel_out_speed(100000, SONIC) == 0xC000 && peel_out_speed(100000, SUPER) == 0xF000);
    CHECK(PEEL_WALK_UNTIL < PEEL_RUN_UNTIL && PEEL_RUN_UNTIL < PEEL_FULL_STEPS);
}

int main(int argc, char** argv)
{
    const char* mode = argc > 1 ? argv[1] : "on";
    const auto is = [&](const char* m) { return !strcmp(mode, m); };
    const unsigned both = SONIC4_ABILITY_DROP_DASH | SONIC4_ABILITY_PEEL_OUT;
    rules();
    if (is("on")) {
        choose("square", "1", "stage", nullptr);
        CHECK(sonic4_abilities_enabled() == both && !sonic4_drop_dash_on_jump() && sonic4_keep_stage_music());
        choose(nullptr, "1", nullptr, nullptr);         /* the menu inside the game */
        CHECK(sonic4_abilities_enabled() == both);
        sonic4_abilities_reload();
        CHECK(sonic4_abilities_enabled() == SONIC4_ABILITY_PEEL_OUT && !sonic4_keep_stage_music());
    } else if (is("jump")) {
        choose("jump", nullptr, nullptr, nullptr);
        CHECK(sonic4_abilities_enabled() == SONIC4_ABILITY_DROP_DASH && sonic4_drop_dash_on_jump());
    } else if (is("off")) {
        choose(nullptr, nullptr, nullptr, nullptr);
        CHECK(!sonic4_abilities_enabled() && !sonic4_drop_dash_on_jump() && !sonic4_keep_stage_music());
    } else if (is("bench")) {
        choose("jump", "1", nullptr, "1");
        CHECK(!sonic4_abilities_enabled() && !sonic4_drop_dash_on_jump());
    } else if (is("wrong")) {
        choose("C,R1", "0", "special", nullptr);
        CHECK(!sonic4_abilities_enabled() && !sonic4_keep_stage_music());
    } else CHECK(!"unknown mode");
    CHECK(sonic4_abilities_used() == 0);
    sonic4_abilities_mark_used(SONIC4_ABILITY_PEEL_OUT);
    CHECK(sonic4_abilities_used() == SONIC4_ABILITY_PEEL_OUT);
    sonic4_abilities_reset_used();
    CHECK(sonic4_abilities_used() == 0);
    printf("test_abilities %s: %s\n", mode, failures ? "FAILED" : "ok");
    return failures != 0;
}
