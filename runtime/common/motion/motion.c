/* The numbers are those of the PS3 pad (cell/pad: 10 bits, 512 in the middle, 113 counts for
 * 1 g). What the game makes of them is in the game, untouched: docs/MOTION_CONTROLS. */
#include "motion.h"
#include <math.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#endif

#define COUNTS_PER_G    113.0f
#define COUNTS_PER_DPS  (123.0f / 90.0f)
#define MS              1000000ull
#define STALE_NS        (500 * MS)      /* no sample for this long: back to rest */
#define BLEND_NS        (250 * MS)      /* a stream starts from rest, or its first sample is a jump */
#define NOTICE_NS       (2000 * MS)     /* a controller gets this long to turn up */
#define PITCH_TAU_NS    (500.0f * 1e6f) /* how fast MOTION_ANY_PITCH follows the hands */
#define PITCH_MIN_G     0.25f           /* less than this between Y and Z says nothing */
#define SCREEN_GAIN     1.4f            /* MOTION_SCREEN: all of the speed at 46 degrees, not at 90 */
#define SEARCHING       0xFFFFFFFFu

#define LOAD(p)     __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define STORE(p, v) __atomic_store_n(p, v, __ATOMIC_RELEASE)

/* Shared. The four words travel in one, so a reader never sees half a sample. */
static uint64_t s_words, s_time, s_since;
static uint32_t s_wanted, s_source = SEARCHING, s_turn;
static uint32_t s_told;                 /* reader only */

/* The adapter's thread only. */
static struct { uint32_t source, turn; uint64_t start, last; float y, z, sin, cos; } s_in;

uint64_t motion_now(void)
{
#ifdef _WIN32
    static LARGE_INTEGER hz;
    LARGE_INTEGER t;
    if (!hz.QuadPart) QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&t);
    return (uint64_t)(t.QuadPart / hz.QuadPart) * 1000000000ull +
           (uint64_t)(t.QuadPart % hz.QuadPart) * 1000000000ull / (uint64_t)hz.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
#endif
}

void motion_set_wanted(int on)
{
    on = on != 0;
    if ((int)LOAD(&s_wanted) == on) return;
    if (on) {
        STORE(&s_time, 0);
        STORE(&s_source, SEARCHING);
        STORE(&s_since, motion_now());
        __atomic_add_fetch(&s_turn, 1, __ATOMIC_ACQ_REL);
        s_told = 0;
    }
    STORE(&s_wanted, (uint32_t)on);
}

int motion_wanted(void) { return (int)LOAD(&s_wanted); }

void motion_source(uint32_t id)
{
    if (LOAD(&s_source) == id) return;
    STORE(&s_time, 0);
    STORE(&s_source, id);
}

static uint64_t word(float rest, float value, float blend)
{
    float v = rest + (value - rest) * blend;
    v = v < 0.f ? 0.f : v > 1023.f ? 1023.f : v;
    return (uint64_t)(v + 0.5f);
}

int motion_publish(const motion_sample* s)
{
    if (!motion_wanted() || s->source == MOTION_NO_SOURCE || s->source != LOAD(&s_source)) return 0;
    if (!(s->flags & MOTION_ACCEL)) return 0;
    float a[3], yaw = 0.f;
    int zero = 1;
    for (int i = 0; i < 3; i++) {
        if (!isfinite(s->accel[i])) return 0;
        zero &= s->accel[i] == 0.f;
        a[i] = fmaxf(-8.f, fminf(8.f, s->accel[i]));
    }
    if (zero) return 0;         /* a sensor that is not running, not a falling one */
    if ((s->flags & MOTION_GYRO) && isfinite(s->gyro[1])) yaw = fmaxf(-2000.f, fminf(2000.f, s->gyro[1]));

    const uint32_t turn = LOAD(&s_turn);
    const int fresh = s_in.source != s->source || s_in.turn != turn || s->time_ns < s_in.last ||
                      s->time_ns - s_in.last > STALE_NS;
    if (fresh) {
        s_in.source = s->source; s_in.turn = turn; s_in.start = s->time_ns;
        s_in.y = a[1]; s_in.z = a[2]; s_in.sin = 0.f; s_in.cos = 1.f;
    }
    if (s->flags & MOTION_ANY_PITCH) {
        const float dt = fresh ? 0.f : (float)(s->time_ns - s_in.last), k = dt / (dt + PITCH_TAU_NS);
        s_in.y += (a[1] - s_in.y) * k;
        s_in.z += (a[2] - s_in.z) * k;
        const float n = sqrtf(s_in.y * s_in.y + s_in.z * s_in.z);
        if (n > PITCH_MIN_G) { s_in.cos = s_in.y / n; s_in.sin = s_in.z / n; }
        const float y = a[1] * s_in.cos + a[2] * s_in.sin, z = a[2] * s_in.cos - a[1] * s_in.sin;
        a[1] = y; a[2] = z;
    }
    if (s->flags & MOTION_SCREEN) a[0] *= SCREEN_GAIN;
    s_in.last = s->time_ns;

    const uint64_t age = s->time_ns - s_in.start;
    const float blend = age >= BLEND_NS ? 1.f : (float)age / (float)BLEND_NS;
    const uint64_t words = word(MOTION_REST_X, 512.f - COUNTS_PER_G * a[0], blend)
                         | word(MOTION_REST_Y, 512.f - COUNTS_PER_G * a[1], blend) << 16
                         | word(MOTION_REST_Z, 512.f - COUNTS_PER_G * a[2], blend) << 32
                         | word(MOTION_REST_G, 512.f - COUNTS_PER_DPS * yaw, blend) << 48;
    STORE(&s_words, words);
    STORE(&s_time, s->time_ns);
    return 1;
}

static int delivering(uint64_t now)
{
    const uint64_t t = LOAD(&s_time);
    return t && (now < t || now - t <= STALE_NS);
}

void motion_packet(uint64_t now, uint16_t out[4])
{
    out[0] = MOTION_REST_X; out[1] = MOTION_REST_Y; out[2] = MOTION_REST_Z; out[3] = MOTION_REST_G;
    if (!motion_wanted() || !delivering(now)) return;
    const uint64_t w = LOAD(&s_words);
    for (int i = 0; i < 4; i++) out[i] = (uint16_t)(w >> 16 * i);
}

motion_state motion_status(uint64_t now)
{
    if (!motion_wanted()) return MOTION_OFF;
    const uint32_t source = LOAD(&s_source);
    if (source == SEARCHING) return MOTION_SEARCHING;
    if (source == MOTION_NO_SOURCE) return MOTION_UNAVAILABLE;
    return delivering(now) ? MOTION_WORKING : MOTION_WAITING;
}

int motion_notice_due(uint64_t now)
{
    const motion_state st = motion_status(now);
    if (st == MOTION_WORKING) { s_told = 0; STORE(&s_since, now); }     /* said again if it is lost */
    if (st == MOTION_OFF || st == MOTION_SEARCHING || st == MOTION_WORKING || s_told) return 0;
    const uint64_t since = LOAD(&s_since);
    if (now < since || now - since < NOTICE_NS) return 0;
    s_told = 1;
    return 1;
}

void motion_from_screen(int rotation, const float in[3], float out[3])
{
    const float x = in[0], y = in[1], z = in[2];
    float sx, sy;
    switch (rotation & 3) {
    case 1:  sx = -y; sy = x;  break;
    case 2:  sx = -x; sy = -y; break;
    case 3:  sx = y;  sy = -x; break;
    default: sx = x;  sy = y;  break;
    }
    out[0] = sx; out[1] = z; out[2] = -sy;      /* the screen is the face with the buttons */
}
