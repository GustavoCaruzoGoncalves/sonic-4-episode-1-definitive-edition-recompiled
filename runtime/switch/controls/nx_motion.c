#include "nx_motion.h"
#include "motion.h"
#include <stdio.h>
#include <switch.h>
enum { SILENT_MS = 1500, TRY_AGAIN_MS = 3000 };
static HidSixAxisSensorHandle s_sensor[2];
static int s_count, s_id = -1, s_kind = -1;
static u32 s_style, s_source;
static u64 s_last[2];                           /* sampling number already used */
static uint64_t s_heard, s_tried;

static void stop(void)
{
    for (int i = 0; i < s_count; ++i) hidStopSixAxisSensor(s_sensor[i]);
    s_count = 0; s_id = s_kind = -1; s_style = 0;
}
static void start(int id, int kind, u32 style, uint64_t ms)
{
    const int again = id == s_id && kind == s_kind && style == s_style;
    const int n = style & HidNpadStyleTag_NpadJoyDual ? 2 : 1;
    stop();
    s_id = id; s_kind = kind; s_style = style; s_tried = s_heard = ms;
    s_last[0] = s_last[1] = 0;
    Result r = style ? hidGetSixAxisSensorHandles(s_sensor, n, (HidNpadIdType)id, (HidNpadStyleTag)style) : (Result)-1;
    while (R_SUCCEEDED(r) && s_count < n) if (R_SUCCEEDED(r = hidStartSixAxisSensor(s_sensor[s_count]))) ++s_count;
    if (R_FAILED(r)) {
        while (s_count) hidStopSixAxisSensor(s_sensor[--s_count]);
        if (!again) fprintf(stderr, "[switch-motion] %s: no sensors (%x)\n", pad_kind_name[kind], r);
        return;
    }
    if (++s_source == MOTION_NO_SOURCE) ++s_source;
    fprintf(stderr, "[switch-motion] sensors of %s\n", pad_kind_name[kind]);
}

void nx_motion_read(const nx_pads* p, int upright, int focus, uint64_t ms)
{
    const pad_view* v = p->active >= 0 ? &p->pad[p->active] : NULL;
    if (!motion_wanted() || !focus) { if (s_id >= 0) stop(); return; }
    if (!v) { if (s_id >= 0) stop(); motion_source(MOTION_NO_SOURCE); return; }
    /* One style only: a controller in a slot never has two. */
    u32 style = hidGetNpadStyleSet((HidNpadIdType)v->id);
    if (style & HidNpadStyleTag_NpadHandheldLark) style = HidNpadStyleTag_NpadHandheld;
    style &= HidNpadStyleSet_NpadStandard;
    if (v->id != s_id || v->kind != s_kind || style != s_style || (!s_count && ms - s_tried >= TRY_AGAIN_MS))
        start(v->id, v->kind, style, ms);
    if (!s_count) { motion_source(MOTION_NO_SOURCE); return; }

    /* A pair: the right half, as games of this console do; the left one if it is alone. */
    HidSixAxisSensorState s;
    int half = -1;
    for (int i = s_count - 1; i >= 0 && half < 0; --i)
        if (hidGetSixAxisSensorStates(s_sensor[i], &s, 1) && (s.attributes & HidSixAxisSensorAttribute_IsConnected)) half = i;
    if (half < 0) { if (ms - s_heard >= SILENT_MS) motion_source(MOTION_NO_SOURCE); return; }
    s_heard = ms;
    motion_source(s_source);
    if (s.sampling_number == s_last[half]) return;
    s_last[half] = s.sampling_number;

    /* The console: X right, Y away from the player, Z out of the face; acceleration is the pull
     * of gravity (flat: 0, 0, -1), turning in turns per second. */
    motion_sample m = { motion_now(), s_source, MOTION_ACCEL | MOTION_GYRO,
        { -s.acceleration.x, -s.acceleration.z, s.acceleration.y },
        { s.angular_velocity.x * 360.0f, s.angular_velocity.z * 360.0f, -s.angular_velocity.y * 360.0f } };
    /* A single Joy-Con on its side, the rail up: its axes stay those of the upright one. */
    if (!upright && (v->kind == PAD_ONLY_LEFT || v->kind == PAD_ONLY_RIGHT)) {
        const float sign = v->kind == PAD_ONLY_LEFT ? 1.0f : -1.0f;
        float* const two[2] = { m.accel, m.gyro };
        for (int i = 0; i < 2; ++i) {
            const float x = two[i][0], z = two[i][2];
            two[i][0] = sign * z; two[i][2] = -sign * x;
        }
    }
    if (v->kind != PAD_PRO) m.flags |= MOTION_ANY_PITCH;
    if (v->kind == PAD_HANDHELD) m.flags |= MOTION_SCREEN;
    motion_publish(&m);
}
