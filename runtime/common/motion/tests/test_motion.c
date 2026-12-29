/* The shared motion module: no controller, no game. */
#include "motion.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <pthread.h>
#endif

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
#define MS 1000000ull
static uint64_t t;
static uint16_t w[4];

static int put(uint32_t src, uint32_t flags, float x, float y, float z, float yaw)
{
    motion_sample s = { t, src, flags | MOTION_ACCEL, { x, y, z }, { 0, yaw, 0 } };
    return motion_publish(&s);
}
static void run(int ms, uint32_t src, uint32_t flags, float x, float y, float z, float yaw)
{
    for (int i = 0; i < ms; i += 5) { t += 5 * MS; put(src, flags, x, y, z, yaw); }
    motion_packet(t, w);
}
static int is(int x, int y, int z, int g) { return w[0] == x && w[1] == y && w[2] == z && w[3] == g; }
static int rest(void) { motion_packet(t, w); return is(512, 399, 512, 512); }
static void restart(uint32_t src) { motion_set_wanted(0); motion_set_wanted(1); motion_source(src); }

static void option_and_sources(void)
{
    /* Off: nothing gets in, whatever the sensors say. */
    motion_source(1);
    CHECK(motion_status(t) == MOTION_OFF && !motion_wanted());
    CHECK(!put(1, 0, 1, 0, 0, 0) && rest());
    /* On, no adapter yet; then nothing with sensors: said once, after a while. */
    motion_set_wanted(1);
    t = motion_now();
    CHECK(motion_status(t) == MOTION_SEARCHING && !motion_notice_due(t + 60000 * MS));
    motion_source(MOTION_NO_SOURCE);
    CHECK(motion_status(t) == MOTION_UNAVAILABLE && rest());
    CHECK(!put(MOTION_NO_SOURCE, 0, 1, 0, 0, 0) && rest());
    CHECK(!motion_notice_due(t + 100 * MS));
    CHECK(motion_notice_due(t + 3000 * MS));
    for (int i = 0; i < 1000; i++) CHECK(!motion_notice_due(t + (uint64_t)(4000 + i) * MS));
    /* A controller turns up. */
    motion_source(7);
    CHECK(motion_status(t) == MOTION_WAITING && rest());
    run(400, 7, 0, 0, 1, 0, 0);
    CHECK(motion_status(t) == MOTION_WORKING && rest() && !motion_notice_due(t));
    CHECK(!put(8, 0, 1, 0, 0, 0));                  /* another one does not mix in */
    run(400, 7, 0, -0.5f, 1, 0, 0);
    CHECK(w[0] == 569);
    /* Unplugged: rest at once. Plugged in again: slides in from rest. */
    motion_source(MOTION_NO_SOURCE);
    CHECK(motion_status(t) == MOTION_UNAVAILABLE && rest());
    CHECK(!motion_notice_due(t + 100 * MS) && motion_notice_due(t + 3000 * MS) && !motion_notice_due(t + 9000 * MS));
    motion_source(7);
    t += 1000 * MS;
    CHECK(put(7, 0, -0.5f, 1, 0, 0) && rest());
    run(400, 7, 0, -0.5f, 1, 0, 0);
    CHECK(w[0] == 569);
    /* Silent: rest, and it says so. */
    t += 600 * MS;
    CHECK(motion_status(t) == MOTION_WAITING && rest());
    run(400, 7, 0, -0.5f, 1, 0, 0);
    /* Turned off in the middle, and on again. */
    motion_set_wanted(0);
    CHECK(rest() && motion_status(t) == MOTION_OFF && !put(7, 0, 1, 0, 0, 0));
    motion_set_wanted(1);
    CHECK(rest());
    motion_source(7);
    CHECK(rest());
    t += 5 * MS;
    CHECK(put(7, 0, -1, 0, 0, 0) && rest());
}

static void values(void)
{
    restart(1);
    run(400, 1, 0, 0, 1, 0, 0);  CHECK(is(512, 399, 512, 512));
    run(400, 1, 0, -1, 0, 0, 0); CHECK(is(625, 512, 512, 512));     /* right side down = right */
    run(400, 1, 0, 1, 0, 0, 0);  CHECK(is(399, 512, 512, 512));
    run(400, 1, 0, 0, 0, 1, 0);  CHECK(is(512, 512, 399, 512));
    run(400, 1, 0, 0, 0, -1, 0); CHECK(is(512, 512, 625, 512));
    run(400, 1, MOTION_GYRO, 0, 1, 0, 90);  CHECK(w[3] == 389);
    run(400, 1, MOTION_GYRO, 0, 1, 0, -90); CHECK(w[3] == 635);
    run(400, 1, 0, 0, 1, 0, 90);            CHECK(w[3] == 512);     /* no gyroscope */
    run(400, 1, MOTION_GYRO, 0, 1, 0, NAN); CHECK(is(512, 399, 512, 512));
    run(50, 1, MOTION_GYRO, 1e30f, -1e30f, 100, -1e30f); CHECK(is(0, 1023, 0, 1023));
    /* Invalid: the last good one stays, and only until it is stale. */
    run(400, 1, 0, -0.5f, 1, 0, 0);
    run(100, 1, 0, NAN, 1, 0, 0);          CHECK(w[0] == 569);
    run(100, 1, 0, 0, INFINITY, 0, 0);     CHECK(w[0] == 569);
    run(100, 1, 0, 0, 0, 0, 0);            CHECK(w[0] == 569);
    run(600, 1, 0, 0, 0, 0, 0);            CHECK(rest() && motion_status(t) == MOTION_WAITING);
    motion_sample none = { t, 1, MOTION_GYRO, { 0, 1, 0 }, { 0, 0, 0 } };
    CHECK(!motion_publish(&none));
}

/* The jump of the special stage: 160 counts between two steps of the game. */
static int biggest_step(int ms, float (*y)(int), uint32_t flags)
{
    int most = 0, last;
    motion_packet(t, w);
    last = w[1];
    for (int i = 0; i < ms; i++) {
        t += MS;
        if (i % 5 == 0) put(1, flags, 0, y(i), 0, 0);
        if (i % 17 == 0) {
            motion_packet(t, w);
            const int d = abs(w[1] - last);
            most = d > most ? d : most;
            last = w[1];
        }
    }
    return most;
}
static float upside_down(int i) { (void)i; return -1.f; }
static float shake(int i) { return i > 500 && i < 540 ? 3.2f : 1.f; }
static float walk(int i) { return 1.f + 0.3f * sinf((float)i * 0.0628f); }

static void jumps(void)
{
    restart(1);
    CHECK(biggest_step(600, upside_down, 0) < 60);      /* a stream that starts is no jump */
    restart(1);
    CHECK(biggest_step(1000, shake, 0) > 160);
    restart(1);
    CHECK(biggest_step(1000, shake, MOTION_ANY_PITCH) > 160);
    restart(1);
    CHECK(biggest_step(1000, walk, MOTION_ANY_PITCH) < 100);
}

static void any_pitch(void)
{
    /* Held at any angle, tilted to the right by 30 degrees: always the same words. */
    for (int deg = -170; deg <= 170; deg += 10) {
        const float p = (float)deg * 0.01745329f, r = 0.8660254f;
        restart(1);
        run(400, 1, MOTION_ANY_PITCH, -0.5f, r * cosf(p), r * sinf(p), 0);
        CHECK(w[0] == 569 && abs(w[1] - 414) <= 1 && abs(w[2] - 512) <= 1);
    }
    /* Gravity all on X: the angle says nothing and nothing jumps about. */
    restart(1);
    run(400, 1, MOTION_SCREEN, 0.5f, 0.8f, 0, 0);           /* more to the sides, a jump as it was */
    CHECK(is(433, 422, 512, 512));
    run(400, 1, MOTION_ANY_PITCH, 0, 1, 0, 0);
    run(4000, 1, MOTION_ANY_PITCH, -1, 0.001f, -0.002f, 0);
    CHECK(w[0] == 625 && abs(w[1] - 512) <= 1 && abs(w[2] - 512) <= 1);
}

static void screens(void)
{
    /* Upright in front of the player, picture upright, for each way of turning the phone. */
    static const float up[4][3] = { { 0, 1, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { -1, 0, 0 } };
    /* The right edge of the picture down. */
    static const float right[4][3] = { { -1, 0, 0 }, { 0, 1, 0 }, { 1, 0, 0 }, { 0, -1, 0 } };
    float o[3];
    for (int r = 0; r < 4; r++) {
        motion_from_screen(r, up[r], o);
        CHECK(o[0] == 0 && o[1] == 0 && o[2] == -1);
        motion_from_screen(r, right[r], o);
        CHECK(o[0] == -1 && o[1] == 0 && o[2] == 0);
        const float flat[3] = { 0, 0, 1 };
        motion_from_screen(r, flat, o);
        CHECK(o[0] == 0 && o[1] == 1 && o[2] == 0);
    }
}

#ifndef _WIN32
static int s_stop;
static void* writer(void* arg)
{
    (void)arg;
    for (unsigned i = 0; !__atomic_load_n(&s_stop, __ATOMIC_RELAXED); i++) {
        const float v = i & 1 ? 1.f : -1.f;
        motion_sample s = { motion_now(), 1, MOTION_ACCEL | MOTION_GYRO, { v, v, v }, { 0, v * 90, 0 } };
        motion_publish(&s);
    }
    return NULL;
}
static void threads(void)
{
    restart(1);
    pthread_t th;
    CHECK(!pthread_create(&th, NULL, writer, NULL));
    const uint64_t from = motion_now();
    while (motion_now() - from < 300 * MS) ;
    int seen[2] = { 0, 0 };
    for (int i = 0; i < 2000000; i++) {
        motion_packet(motion_now(), w);
        const int a = is(399, 399, 399, 389), b = is(625, 625, 625, 635);
        CHECK(a || b);
        seen[b]++;
    }
    __atomic_store_n(&s_stop, 1, __ATOMIC_RELAXED);
    pthread_join(th, NULL);
    CHECK(seen[0] && seen[1]);
}
#endif

int main(void)
{
    t = motion_now();
    option_and_sources();
    values();
    jumps();
    any_pitch();
    screens();
#ifndef _WIN32
    threads();
#endif
    restart(1);
    const uint64_t a = motion_now();
    for (int i = 0; i < 1000000; i++) { t += MS; put(1, MOTION_GYRO | MOTION_ANY_PITCH, 0.1f, 1, 0.1f, 3); }
    const uint64_t b = motion_now();
    for (int i = 0; i < 1000000; i++) motion_packet(t, w);
    const uint64_t c = motion_now();
    printf("motion: ok (publish %.0f ns, packet %.0f ns)\n", (double)(b - a) / 1e6, (double)(c - b) / 1e6);
    return 0;
}
