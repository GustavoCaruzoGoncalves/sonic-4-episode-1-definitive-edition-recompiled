/* What the game is given for a touch, a key and a stick, with the real cellPad.c of Android.
 * cc -DPS3_NATIVE_STRICT -I. -I../glyphs -I../motion -I../quick_menu -I../perf_overlay -I$P/include -I$P/libs/input $(sdl2-config --cflags) test_pad_packets.c pad_map.c ../quick_menu/quick_menu.c ../glyphs/glyph*.c ../motion/motion.c -lm && ./a.out
 * with P=../../android/ps3-native/external/ps3recomp. No controller and no window: the SDL calls are the ones below. */
#ifndef CELLPAD
#define CELLPAD "../../android/ps3-native/external/ps3recomp/libs/input/cellPad.c"
#endif
#include CELLPAD
#include <assert.h>
#include <sys/mman.h>
#include <unistd.h>
uint8_t* vm_base;
uint32_t ppu_vm_size, g_ww_lo, g_ww_hi, g_ps3_sdk_version;
int g_resv_store_active;
volatile unsigned sonic4_stage_steps;
void ppu_resv_break_store(uint64_t ea) { (void)ea; }
void ps3_ww_report_inline(uint32_t a, uint64_t v, int w) { (void)a; (void)v; (void)w; }
int spu_coh_is_reserved(uint32_t a) { (void)a; return 0; }
void spu_coh_notify_write(uint32_t a) { (void)a; }
void spu_lockline_lock(void) {}
void spu_lockline_unlock(void) {}
u32 cellGcm_flip_request_count(void) { return 0; }
int ps3_native_guest_range_backed(u32 a, u32 n) { (void)a; (void)n; return 1; }
_Noreturn void ps3_native_stop(void) { abort(); }
static int notices;
void trophy_overlay_enqueue(const TrophyOverlayNotice* n) { notices += n->message == 1; }

static u16 touch; static u8 touch_x = 128, touch_y = 128;
void ps3_touch_pad_state(u16* b, u8* x, u8* y, int* on) { *b = touch; *x = touch_x; *y = touch_y; *on = touch || touch_x != 128 || touch_y != 128; }

static Uint8 keys[SDL_NUM_SCANCODES];
static int controller;                      /* one that is connected and lies on the table */
static Sint16 axis_y;
#define GC ((SDL_GameController*)keys)
int SDL_NumJoysticks(void) { return controller; }
int SDL_PeepEvents(SDL_Event* e, int n, SDL_eventaction a, Uint32 lo, Uint32 hi) { (void)e; (void)n; (void)a; (void)lo; (void)hi; return 0; }
Uint32 SDL_WasInit(Uint32 f) { return f; }
int SDL_InitSubSystem(Uint32 f) { (void)f; return 0; }
SDL_bool SDL_SetHint(const char* n, const char* v) { (void)n; (void)v; return SDL_TRUE; }
const char* SDL_GetError(void) { return ""; }
void SDL_GameControllerUpdate(void) {}
const Uint8* SDL_GetKeyboardState(int* n) { if (n) *n = SDL_NUM_SCANCODES; return keys; }
SDL_Window* SDL_GetKeyboardFocus(void) { return (SDL_Window*)keys; }
SDL_bool SDL_IsGameController(int i) { (void)i; return SDL_TRUE; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int i) { return i + 1; }
SDL_JoystickGUID SDL_JoystickGetDeviceGUID(int i) { SDL_JoystickGUID g = {{0}}; (void)i; return g; }
SDL_GameController* SDL_GameControllerOpen(int i) { (void)i; return GC; }
void SDL_GameControllerClose(SDL_GameController* g) { (void)g; }
SDL_bool SDL_GameControllerGetAttached(SDL_GameController* g) { (void)g; return controller ? SDL_TRUE : SDL_FALSE; }
const char* SDL_GameControllerName(SDL_GameController* g) { (void)g; return "test"; }
Uint16 SDL_GameControllerGetVendor(SDL_GameController* g) { (void)g; return 0; }
Uint16 SDL_GameControllerGetProduct(SDL_GameController* g) { (void)g; return 0; }
SDL_GameControllerType SDL_GameControllerGetType(SDL_GameController* g) { (void)g; return SDL_CONTROLLER_TYPE_UNKNOWN; }
SDL_bool SDL_GameControllerHasAxis(SDL_GameController* g, SDL_GameControllerAxis a) { (void)g; (void)a; return SDL_TRUE; }
SDL_bool SDL_GameControllerHasRumble(SDL_GameController* g) { (void)g; return SDL_FALSE; }
int SDL_GameControllerRumble(SDL_GameController* g, Uint16 l, Uint16 h, Uint32 m) { (void)g; (void)l; (void)h; (void)m; return -1; }
Uint8 SDL_GameControllerGetButton(SDL_GameController* g, SDL_GameControllerButton b) { (void)g; (void)b; return 0; }
static int sensor; static float leaning;      /* the controller's accelerometer, in g to the right */
SDL_bool SDL_GameControllerHasSensor(SDL_GameController* g, SDL_SensorType t) { (void)g; return sensor && t == SDL_SENSOR_ACCEL ? SDL_TRUE : SDL_FALSE; }
int SDL_GameControllerSetSensorEnabled(SDL_GameController* g, SDL_SensorType t, SDL_bool on) { (void)g; (void)t; (void)on; return sensor ? 0 : -1; }
int SDL_GameControllerGetSensorData(SDL_GameController* g, SDL_SensorType t, float* v, int n) { (void)g; (void)t; (void)n; v[0] = leaning * SDL_STANDARD_GRAVITY; v[1] = 0.8f * SDL_STANDARD_GRAVITY; v[2] = 0; return 0; }
Sint16 SDL_GameControllerGetAxis(SDL_GameController* g, SDL_GameControllerAxis a) { (void)g; return a == SDL_CONTROLLER_AXIS_LEFTY ? axis_y : 0; }

/* One step of the game, as at 00142114: it reads once, and a packet of length 0 changes nothing. */
static unsigned held, lx, ly, packets, tilt[4];
static void step(void)
{
    const uint32_t ea = 0x2000;
    usleep((PAD_POLL_INTERVAL_MS + 2) * 1000);
    motion_pads_look();                     /* on a phone MotionSensors.java does this */
    assert(cellPadGetData(0, (CellPadData*)(uintptr_t)ea) == CELL_OK);
    const uint8_t* b = vm_base + ea;
    if (!(b[0] | b[1] | b[2] | b[3])) return;
    ++packets;
    held = b[4 + 5] | (unsigned)b[4 + 7] << 8;
    lx = b[4 + 13]; ly = b[4 + 15];
    for (int i = 0; i < 4; ++i) tilt[i] = (unsigned)b[4 + 40 + 2 * i] << 8 | b[4 + 41 + 2 * i];
}
static int bad;
#define IS(b, x, y) do { step(); if (held != (b) || lx != (x) || ly != (y)) { \
    printf("line %d (%s): the game has %04x %u,%u and should have %04x %u,%u\n", __LINE__, when, held, lx, ly, (unsigned)(b), x, y); bad = 1; } } while (0)
static void fingers(const char* when)
{
    step();
    for (int i = 0; i < 3; ++i) {
        touch = CELL_PAD_CTRL_RIGHT; IS(CELL_PAD_CTRL_RIGHT, 128u, 128u);
        touch |= CELL_PAD_CTRL_CROSS; IS(CELL_PAD_CTRL_RIGHT | CELL_PAD_CTRL_CROSS, 128u, 128u);
        touch = 0; IS(0u, 128u, 128u);
        touch_x = 255; touch_y = 90; IS(0u, 255u, 90u);
        touch_x = touch_y = 128; IS(0u, 128u, 128u);
    }
}
/* The option of the game, a sensor, and the four words; nothing pressed meanwhile. */
static void option(int on) { vm_base[0x3C5688 + 2] = on ? 0x02 : 0; }
#define TILT(x, y, z, g) do { step(); if (tilt[0] != (x) || tilt[1] != (y) || tilt[2] != (z) || tilt[3] != (g)) { \
    printf("line %d: the sensor words are %u %u %u %u\n", __LINE__, tilt[0], tilt[1], tilt[2], tilt[3]); bad = 1; } } while (0)
static void motion(void)
{
    sensor = 1; leaning = 0.5f;
    controller = 0; step(); controller = 1; usleep(1100 * 1000); step();
    TILT(512, 399, 512, 512);                       /* off: the sensor is not heard */
    option(1);
    for (int i = 0; i < 60; ++i) step();
    TILT(456, 422, 512, 512);                       /* 113 counts to a g */
    packets = 0; step(); step();
    if (packets) { puts("a still sensor has news"); bad = 1; }
    leaning = -0.5f; step();
    if (packets != 1 || tilt[0] != 512 + 57) { printf("the tilt did not reach the game: %u, %u\n", packets, tilt[0]); bad = 1; }
    option(0); TILT(512, 399, 512, 512);            /* at once */
    option(1); step();
    controller = 0; TILT(512, 399, 512, 512);       /* pulled out */
    if (notices) { puts("told too early"); bad = 1; }
    usleep(2100 * 1000); step(); step();
    if (notices != 1) { printf("%d notices\n", notices); bad = 1; }
    option(0); step();
}
void quick_menu_start(void) {}
int perf_overlay_toggle(void) { return 0; }
void ps3_host_quit(const char* why) { (void)why; }

int main(void)
{
    const char* when = "keys";
    vm_base = mmap(NULL, 1u << 23, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ppu_vm_size = 1u << 23;
    setenv("PAD_NO_HOST", "1", 1);
    assert(cellPadInit(7) == CELL_OK);
    fingers("keyboard on");
    keys[SDL_SCANCODE_LEFT] = 1; IS(CELL_PAD_CTRL_LEFT, 0u, 128u);
    touch = CELL_PAD_CTRL_CROSS; IS(CELL_PAD_CTRL_LEFT | CELL_PAD_CTRL_CROSS, 0u, 128u);
    touch = 0; IS(CELL_PAD_CTRL_LEFT, 0u, 128u);
    keys[SDL_SCANCODE_LEFT] = 0; IS(0u, 128u, 128u);
    packets = 0; step(); step();
    if (packets) { puts("an idle pad has news"); bad = 1; }
    setenv("PAD_NO_KEYBOARD", "1", 1);
    fingers("keyboard off");
    unsetenv("PAD_NO_KEYBOARD");
    controller = 1; usleep(1100 * 1000); step();
    fingers("a controller at rest");
    when = "stick";
    axis_y = -32768; IS(0u, 128u, 0u);      /* up */
    axis_y = -30000; step(); if (ly > 30) { printf("almost up is %u\n", ly); bad = 1; }
    axis_y = 32767; IS(0u, 128u, 255u);
    axis_y = 0; IS(0u, 128u, 128u);
    motion();
    puts(bad ? "FAILED" : "pad_packets: all good");
    return bad;
}
