/* The sensors of each way to hold the controllers, with a pretended hid service: which one is
 * read and that "the right side goes down" is the same for the game in all of them. Built by run.sh. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../nx_motion.h"
#include "motion.h"
#include <switch.h>
const char* const pad_kind_name[PAD_KINDS] = { "handheld", "pair", "left", "right", "pro", "other" };
static u32 style; static int started, refuse, connected = 3; static u64 number; static HidSixAxisSensorState state;
static int read_half = -1;
u32 hidGetNpadStyleSet(HidNpadIdType id) { (void)id; return style; }
Result hidGetSixAxisSensorHandles(HidSixAxisSensorHandle* h, s32 n, HidNpadIdType id, HidNpadStyleTag s)
{ (void)id; if (refuse || (n == 2) != (s == HidNpadStyleTag_NpadJoyDual)) return 1; for (int i = 0; i < n; ++i) h[i].type_value = (u32)i; return 0; }
Result hidStartSixAxisSensor(HidSixAxisSensorHandle h) { (void)h; ++started; return 0; }
Result hidStopSixAxisSensor(HidSixAxisSensorHandle h) { (void)h; --started; return 0; }
size_t hidGetSixAxisSensorStates(HidSixAxisSensorHandle h, HidSixAxisSensorState* s, size_t n)
{ (void)n; *s = state; s->sampling_number = ++number; s->attributes = connected >> h.type_value & 1; if (s->attributes) read_half = (int)h.type_value; return 1; }

static int bad;
#define CHECK(c) do { if (!(c)) { printf("line %d (%s): %s\n", __LINE__, name, #c); bad = 1; } } while (0)
static void rest(int ms) { nanosleep(&(struct timespec){ 0, ms * 1000000L }, NULL); }
/* side: how far the right side is down, degrees; pitch: the far edge up; as the player holds it. */
static void hold(int kind, int upright, float side, float pitch)
{
    const float a = side * 0.0174533f, p = pitch * 0.0174533f;
    float x = sinf(a), y = -cosf(a) * sinf(p), z = -cosf(a) * cosf(p);      /* gravity: X right, Y away, Z out of the face */
    if (!upright && kind == PAD_ONLY_LEFT) { const float t = x; x = y; y = -t; }
    if (!upright && kind == PAD_ONLY_RIGHT) { const float t = x; x = -y; y = t; }
    state.acceleration.x = x; state.acceleration.y = y; state.acceleration.z = z;
}
int main(void)
{
    static const struct { const char* name; int kind; u32 style; int upright; } way[] = {
        { "handheld", PAD_HANDHELD, HidNpadStyleTag_NpadHandheld, 0 }, { "pair", PAD_PAIR, HidNpadStyleTag_NpadJoyDual, 0 },
        { "left on its side", PAD_ONLY_LEFT, HidNpadStyleTag_NpadJoyLeft, 0 }, { "left upright", PAD_ONLY_LEFT, HidNpadStyleTag_NpadJoyLeft, 1 },
        { "right on its side", PAD_ONLY_RIGHT, HidNpadStyleTag_NpadJoyRight, 0 }, { "right upright", PAD_ONLY_RIGHT, HidNpadStyleTag_NpadJoyRight, 1 },
        { "pro", PAD_PRO, HidNpadStyleTag_NpadFullKey, 0 } };
    const char* name = "off";
    nx_pads p; uint64_t ms = 1000; uint16_t w[4];
    memset(&p, 0, sizeof p); p.count = 1;
    style = way[0].style; nx_motion_read(&p, 0, 1, ms);
    CHECK(started == 0);
    motion_set_wanted(1);
    for (unsigned i = 0; i < sizeof way / sizeof *way; ++i) {
        name = way[i].name; style = way[i].style;
        p.pad[0].kind = way[i].kind; p.pad[0].id = way[i].kind == PAD_HANDHELD ? HidNpadIdType_Handheld : HidNpadIdType_No1;
        for (int s = -30; s <= 30; s += 30) for (int t = 0; t <= (way[i].kind == PAD_PRO ? 0 : 40); t += 40) {
            hold(way[i].kind, way[i].upright, (float)s, (float)t);
            for (int k = 0; k < 40; ++k) { nx_motion_read(&p, way[i].upright, 1, ms += 8); rest(8); }
            motion_packet(motion_now(), w);
            const int want = 512 + (int)lroundf((way[i].kind == PAD_HANDHELD ? 1.4f : 1.0f) * 113 * sinf((float)s * 0.0174533f));
            if (abs(w[0] - want) > 1) { printf("%s, %d down, %d up: X is %u, not %d\n", name, s, t, w[0], want); bad = 1; }
        }
        CHECK(started == (way[i].kind == PAD_PAIR ? 2 : 1));
        if (way[i].kind == PAD_PAIR) {
            CHECK(read_half == 1);
            connected = 1; nx_motion_read(&p, 0, 1, ms += 8); CHECK(read_half == 0);
            connected = 3;
        }
    }
    connected = 0; nx_motion_read(&p, 0, 1, ms += 100); CHECK(motion_status(motion_now()) == MOTION_WORKING);
    nx_motion_read(&p, 0, 1, ms += 1600); CHECK(motion_status(motion_now()) == MOTION_UNAVAILABLE);
    connected = 3; nx_motion_read(&p, 0, 1, ms += 8); CHECK(motion_status(motion_now()) != MOTION_UNAVAILABLE);
    nx_motion_read(&p, 0, 0, ms += 8); CHECK(started == 0);                 /* HOME */
    refuse = 1; nx_motion_read(&p, 0, 1, ms += 8); CHECK(motion_status(motion_now()) == MOTION_UNAVAILABLE);
    refuse = 0; nx_motion_read(&p, 0, 1, ms += 8); CHECK(started == 0); nx_motion_read(&p, 0, 1, ms += 3100); CHECK(started == 1);
    motion_set_wanted(0); nx_motion_read(&p, 0, 1, ms += 8); CHECK(started == 0);
    p.active = -1; motion_set_wanted(1); nx_motion_read(&p, 0, 1, ms += 8); CHECK(started == 0);
    puts(bad ? "FAILED" : "nx_motion: all good");
    return bad;
}
