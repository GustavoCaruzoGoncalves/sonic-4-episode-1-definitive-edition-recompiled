/* The Windows adapter with a pretended SDL: the ports, the buttons, the motors, and the sensors of
 * the controller that plays alone. Needs Windows or Wine, no controller. Built by CMake (WIN32). */
#include "../windows_pads.c"
#include <stdlib.h>

static struct fake { int here, type, asked, sensors_on, accel; Uint16 low, high; float x; Uint8 a; Sint16 ly; } f[4];
static int full_report, times_opened, stamp;
#define OF(g) ((struct fake*)(void*)(g))
void SDL_SetMainReady(void) {}
int SDL_Init(Uint32 x) { (void)x; return 0; }
SDL_bool SDL_SetHint(const char* n, const char* v)
{
    if (!strcmp(n, SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE) && *v == '1') full_report = 1;
    return SDL_TRUE;
}
const char* SDL_GetError(void) { return "none"; }
Uint32 SDL_GetTicks(void) { return GetTickCount(); }
void SDL_FlushEvents(Uint32 a, Uint32 b) { (void)a; (void)b; }
void SDL_GameControllerUpdate(void) { stamp++; }
static int at(int idx) { for (int i = 0; i < 4; i++) if (f[i].here && !idx--) return i; return -1; }
int SDL_NumJoysticks(void) { int n = 0; for (int i = 0; i < 4; i++) n += f[i].here; return n; }
SDL_bool SDL_IsGameController(int i) { (void)i; return SDL_TRUE; }
SDL_GameControllerType SDL_GameControllerTypeForIndex(int i) { return (SDL_GameControllerType)f[at(i)].type; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int i) { return at(i); }
SDL_GameController* SDL_GameControllerOpen(int i) { times_opened++; return (SDL_GameController*)(void*)&f[at(i)]; }
void SDL_GameControllerClose(SDL_GameController* g) { OF(g)->sensors_on = 0; }
SDL_GameController* SDL_GameControllerFromInstanceID(SDL_JoystickID i) { return f[i].here ? (SDL_GameController*)(void*)&f[i] : NULL; }
SDL_bool SDL_GameControllerGetAttached(SDL_GameController* g) { return OF(g)->here ? SDL_TRUE : SDL_FALSE; }
const char* SDL_GameControllerName(SDL_GameController* g) { (void)g; return "test"; }
Uint16 SDL_GameControllerGetVendor(SDL_GameController* g) { (void)g; return 0x054c; }
Uint16 SDL_GameControllerGetProduct(SDL_GameController* g) { (void)g; return 0x09cc; }
SDL_GameControllerType SDL_GameControllerGetType(SDL_GameController* g) { return (SDL_GameControllerType)OF(g)->type; }
SDL_bool SDL_GameControllerHasAxis(SDL_GameController* g, SDL_GameControllerAxis a) { (void)g; (void)a; return SDL_TRUE; }
SDL_bool SDL_GameControllerHasRumble(SDL_GameController* g) { (void)g; return SDL_TRUE; }
int SDL_GameControllerRumble(SDL_GameController* g, Uint16 l, Uint16 h, Uint32 m) { (void)m; OF(g)->low = l; OF(g)->high = h; OF(g)->asked++; return 0; }
Uint8 SDL_GameControllerGetButton(SDL_GameController* g, SDL_GameControllerButton b) { return b == SDL_CONTROLLER_BUTTON_A && OF(g)->a; }
Sint16 SDL_GameControllerGetAxis(SDL_GameController* g, SDL_GameControllerAxis a) { return a == SDL_CONTROLLER_AXIS_LEFTY ? OF(g)->ly : 0; }
SDL_bool SDL_GameControllerHasSensor(SDL_GameController* g, SDL_SensorType t) { return OF(g)->accel && full_report && t == SDL_SENSOR_ACCEL ? SDL_TRUE : SDL_FALSE; }
int SDL_GameControllerSetSensorEnabled(SDL_GameController* g, SDL_SensorType t, SDL_bool on) { if (t == SDL_SENSOR_ACCEL) OF(g)->sensors_on = on; return 0; }
int SDL_GameControllerGetSensorDataWithTimestamp(SDL_GameController* g, SDL_SensorType t, Uint64* at, float* v, int n)
{ (void)t; (void)n; *at = (Uint64)stamp; v[0] = OF(g)->x * SDL_STANDARD_GRAVITY; v[1] = 0.8f * SDL_STANDARD_GRAVITY; v[2] = 0; return 0; }
int SDL_GameControllerGetSensorData(SDL_GameController* g, SDL_SensorType t, float* v, int n) { (void)g; (void)t; (void)v; (void)n; return -1; }

static int bad;
#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
int main(void)
{
    windows_pad p[WINDOWS_PADS];
    uint16_t w[4];
    f[0] = (struct fake){ .here = 1, .type = SDL_CONTROLLER_TYPE_XBOXONE, .accel = 1 };
    f[1] = (struct fake){ .here = 1, .type = SDL_CONTROLLER_TYPE_PS4, .accel = 1, .x = 0.5f, .a = 1, .ly = -32768 };
    windows_pads_read(p); Sleep(300); windows_pads_read(p);
    CHECK(times_opened == 1);                               /* an Xbox controller is left to XInput */
    CHECK(p[0].connected && !p[1].connected && p[0].buttons == 0x4000 && p[0].lx == 128 && p[0].ly == 0 && p[0].rumble);
    windows_pads_play(0); Sleep(100);
    CHECK(!f[1].sensors_on && !full_report);                /* option off: nothing is asked of the controller */
    motion_set_wanted(1); Sleep(700);
    motion_packet(motion_now(), w);
    CHECK(f[1].sensors_on && w[0] == 456 && w[1] == 422 && motion_status(motion_now()) == MOTION_WORKING);
    windows_pads_play(-1); Sleep(100);                      /* a controller of XInput plays now */
    motion_packet(motion_now(), w);
    CHECK(!f[1].sensors_on && w[0] == 512 && motion_status(motion_now()) == MOTION_UNAVAILABLE);
    windows_pads_play(0); Sleep(500);
    CHECK(f[1].sensors_on);
    motion_set_wanted(0); Sleep(100);
    CHECK(!f[1].sensors_on);
    windows_pads_rumble(0, 1000, 65535); Sleep(1000);
    CHECK(f[1].low == 1000 && f[1].high == 65535 && f[1].asked >= 2 && f[1].asked <= 4);
    windows_pads_rumble(0, 0, 0); Sleep(100);
    CHECK(!f[1].low && !f[1].high);
    f[1].here = 0; Sleep(300); windows_pads_read(p); CHECK(!p[0].connected);
    f[2] = (struct fake){ .here = 1, .type = SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO }; Sleep(400);
    windows_pads_read(p); CHECK(p[0].connected && !p[0].buttons);
    motion_set_wanted(1); Sleep(200);
    CHECK(motion_status(motion_now()) == MOTION_UNAVAILABLE);       /* its sensors never start */
    puts(bad ? "FAILED" : "windows_pads: all good");
    return bad;
}
