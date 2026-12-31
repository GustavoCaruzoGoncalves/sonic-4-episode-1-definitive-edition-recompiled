/* test_abilities.cpp -- the choices and the numbers, without the game. */
#include "../abilities.h"
#include "../ability_rules.h"
#include "../run_pose.h"

#include <cmath>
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

/* The run with the arms behind. */
static void pose()
{
    using namespace run_pose;
    /* In: a step of 1/10 to all of it. Out: the same way, or at once when the game cuts. */
    float w = 0;
    for (int i = 0; i < 11; i++) { const float n = next_weight(w, true, false); CHECK(n >= w && n - w <= FADE_STEP + 1e-5f); w = n; }
    CHECK(w == 1 && next_weight(1, true, true) == 1 && next_weight(w, false, true) == 0);
    for (int i = 0; i < 11; i++) { const float n = next_weight(w, false, false); CHECK(n <= w && w - n <= FADE_STEP + 1e-5f); w = n; }
    CHECK(w == 0 && eased(0) == 0 && eased(1) == 1);

    const auto along = [](const quat& q, float v[3]) {      /* where a bone, which lies along its X, points */
        v[0] = 1 - 2 * (q.y * q.y + q.z * q.z); v[1] = 2 * (q.x * q.y + q.w * q.z); v[2] = 2 * (q.x * q.z - q.w * q.y);
    };
    const auto unit = [](const quat& q) { return std::fabs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < 1e-4f; };
    /* Shoulders that look out to each side, and a chest that leans and twists as in a run. */
    const rest left = { turn_x(-90 * DEGREE), IDENTITY, IDENTITY, turn_x(-90 * DEGREE) };
    const rest right = { turn_z(180 * DEGREE) * turn_x(90 * DEGREE), IDENTITY, IDENTITY, turn_x(90 * DEGREE) };
    for (float frame = 0; frame < 60; frame += 5)
        for (float lean = -40; lean <= 40; lean += 20) {
            const quat chest = turn_x(lean * DEGREE) * turn_y(lean / 2 * DEGREE);
            float z[2];
            for (int side = 0; side < 2; side++) {
                const rest& r = side ? right : left;
                const quat shoulder = chest * r.shoulder;
                const arm a = behind(shoulder, r, frame, side == 1);
                CHECK(unit(a.upper) && unit(a.fore) && unit(a.hand) && unit(a.elbow_joint) && unit(a.wrist_joint));
                float upper[3], fore[3], hand[3];
                along(shoulder * a.upper, upper);
                along(shoulder * a.upper * a.fore, fore);
                along(shoulder * a.upper * a.fore * a.hand, hand);
                CHECK(upper[2] < -0.9f && fore[2] < -0.9f && hand[2] < -0.9f);      /* behind, however he leans */
                CHECK((side ? -1 : 1) * upper[0] > 0 && (side ? -1 : 1) * fore[0] > 0);   /* each on its side */
                CHECK(std::fabs(fore[1]) < 0.3f);
                z[side] = fore[2];
            }
            CHECK(std::fabs(z[0] - z[1]) < 0.05f);
        }
    /* A blend stays a turn, and ends where it should. */
    const quat a = turn_y(1), b = turn_z(2);
    for (float t = 0; t <= 1; t += 0.1f) CHECK(unit(blend(a, b, t)));
    CHECK(std::fabs(blend(a, b, 1).z - b.z) < 1e-5f && std::fabs(blend(a, b, 0).y - a.y) < 1e-5f);
}

static void run_style(const char* value, int expected)
{
    set("SONIC4_RUN_STYLE", value);
    sonic4_abilities_reload();
    CHECK(sonic4_run_style() == expected);
}

int main(int argc, char** argv)
{
    const char* mode = argc > 1 ? argv[1] : "on";
    const auto is = [&](const char* m) { return !strcmp(mode, m); };
    const unsigned both = SONIC4_ABILITY_DROP_DASH | SONIC4_ABILITY_PEEL_OUT;
    rules();
    pose();
    if (is("on")) {
        choose("square", "1", "stage", nullptr);
        CHECK(sonic4_abilities_enabled() == both && !sonic4_drop_dash_on_jump() && sonic4_keep_stage_music());
        choose(nullptr, "1", nullptr, nullptr);         /* the menu inside the game */
        CHECK(sonic4_abilities_enabled() == both);
        sonic4_abilities_reload();
        CHECK(sonic4_abilities_enabled() == SONIC4_ABILITY_PEEL_OUT && !sonic4_keep_stage_music());
        run_style("top", SONIC4_RUN_BACK_AT_TOP_SPEED);
        run_style("always", SONIC4_RUN_BACK_ALWAYS);
        CHECK(sonic4_abilities_enabled() == SONIC4_ABILITY_PEEL_OUT);
        run_style("1", SONIC4_RUN_ORIGINAL);
        run_style(nullptr, SONIC4_RUN_ORIGINAL);
    } else if (is("jump")) {
        choose("jump", nullptr, nullptr, nullptr);
        CHECK(sonic4_abilities_enabled() == SONIC4_ABILITY_DROP_DASH && sonic4_drop_dash_on_jump());
    } else if (is("off")) {
        choose(nullptr, nullptr, nullptr, nullptr);
        CHECK(!sonic4_abilities_enabled() && !sonic4_drop_dash_on_jump() && !sonic4_keep_stage_music());
    } else if (is("bench")) {
        choose("jump", "1", nullptr, "1");
        CHECK(!sonic4_abilities_enabled() && !sonic4_drop_dash_on_jump());
        run_style("always", SONIC4_RUN_ORIGINAL);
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
