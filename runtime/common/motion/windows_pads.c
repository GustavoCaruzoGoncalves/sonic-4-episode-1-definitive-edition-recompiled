/* See windows_pads.h. Everything that talks to a device happens on this thread: opening a
 * controller over Bluetooth takes a while, and the game must not wait for it. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <string.h>
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "motion.h"
#include "windows_pads.h"

#define RUMBLE_HOLD_MS  1000        /* SDL's rumble runs for a time: renewed while it is wanted */
#define RUMBLE_RENEW_MS 400

static SRWLOCK s_lock = SRWLOCK_INIT;
static struct {                     /* under the lock */
    windows_pad pad[WINDOWS_PADS];
    struct { uint16_t low, high; int fresh; } rumble[WINDOWS_PADS];
    int play;
} s = { .play = -1 };

/* Only of the thread. */
static SDL_GameController* s_pad[WINDOWS_PADS];
static SDL_JoystickID s_id[WINDOWS_PADS];

static uint8_t axis_u8(int raw) { return (uint8_t)(((raw + 32768) * 255 + 32767) / 65535); }
static uint8_t trigger_u8(int raw) { return (uint8_t)(raw <= 0 ? 0 : raw * 255 / 32767); }

static int has_sensors(int idx)
{
    switch (SDL_GameControllerTypeForIndex(idx)) {
    case SDL_CONTROLLER_TYPE_PS4:
    case SDL_CONTROLLER_TYPE_PS5:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return 1;
    default: return 0;
    }
}

static void open_new(void)
{
    const int n = SDL_NumJoysticks();
    for (int idx = 0; idx < n; idx++) {
        if (!SDL_IsGameController(idx) || !has_sensors(idx)) continue;
        const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(idx);
        int at = -1, known = 0;
        for (int p = WINDOWS_PADS - 1; p >= 0; p--) {
            if (!s_pad[p]) at = p;
            else if (s_id[p] == id) known = 1;
        }
        if (known) continue;
        if (at < 0) return;
        SDL_GameController* gc = SDL_GameControllerOpen(idx);
        if (!gc) { fprintf(stderr, "[motion] controller %d does not open: %s\n", idx, SDL_GetError()); continue; }
        s_pad[at] = gc;
        s_id[at] = id;
        const char* name = SDL_GameControllerName(gc);
        fprintf(stderr, "[cellPad] SDL controller on port %d: %s\n", 4 + at, name ? name : "?");
    }
}

static void read_pad(SDL_GameController* gc, windows_pad* w)
{
    /* CELL_PAD_CTRL_* */
    static const struct { SDL_GameControllerButton b; uint16_t bit; } map[] = {
        { SDL_CONTROLLER_BUTTON_BACK, 0x0001 }, { SDL_CONTROLLER_BUTTON_LEFTSTICK, 0x0002 },
        { SDL_CONTROLLER_BUTTON_RIGHTSTICK, 0x0004 }, { SDL_CONTROLLER_BUTTON_START, 0x0008 },
        { SDL_CONTROLLER_BUTTON_DPAD_UP, 0x0010 }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0x0020 },
        { SDL_CONTROLLER_BUTTON_DPAD_DOWN, 0x0040 }, { SDL_CONTROLLER_BUTTON_DPAD_LEFT, 0x0080 },
        { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 0x0400 }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0x0800 },
        { SDL_CONTROLLER_BUTTON_Y, 0x1000 }, { SDL_CONTROLLER_BUTTON_B, 0x2000 },
        { SDL_CONTROLLER_BUTTON_A, 0x4000 }, { SDL_CONTROLLER_BUTTON_X, 0x8000 },
    };
    memset(w, 0, sizeof *w);
    w->connected = 1;
    w->sticks = SDL_GameControllerHasAxis(gc, SDL_CONTROLLER_AXIS_LEFTX) && SDL_GameControllerHasAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX);
    w->rumble = SDL_GameControllerHasRumble(gc);
    w->vid = SDL_GameControllerGetVendor(gc);
    w->pid = SDL_GameControllerGetProduct(gc);
    w->type = (int)SDL_GameControllerGetType(gc);
    for (unsigned i = 0; i < sizeof map / sizeof *map; i++)
        if (SDL_GameControllerGetButton(gc, map[i].b)) w->buttons |= map[i].bit;
    const int lt = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    const int rt = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    if (lt > 3000) w->buttons |= 0x0100;
    if (rt > 3000) w->buttons |= 0x0200;
    w->l2 = trigger_u8(lt);
    w->r2 = trigger_u8(rt);
    w->lx = axis_u8(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX));
    w->ly = axis_u8(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY));
    w->rx = axis_u8(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX));
    w->ry = axis_u8(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY));
}

/* The sensors of the controller that plays; the same rule as on Linux (motion_pads.h). */
static void read_sensors(int play)
{
    static SDL_JoystickID on = -1, refused = -1;
    static int gyro;
    static Uint64 last;
    SDL_GameController* gc = play >= 0 ? s_pad[play] : NULL;
    const SDL_JoystickID id = gc ? s_id[play] : -1;
    const int wanted = motion_wanted();
    if (on >= 0 && (!wanted || id != on)) {
        SDL_GameController* old = SDL_GameControllerFromInstanceID(on);     /* NULL: gone already */
        if (old) {
            SDL_GameControllerSetSensorEnabled(old, SDL_SENSOR_ACCEL, SDL_FALSE);
            SDL_GameControllerSetSensorEnabled(old, SDL_SENSOR_GYRO, SDL_FALSE);
        }
        on = -1;
    }
    if (!wanted) { refused = -1; return; }
    if (on < 0) {
        if (gc && id != refused) {
            /* Over Bluetooth a Sony controller has no sensors until it is asked for its full report. */
            SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1");
            SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
        }
        if (!gc || id == refused || !SDL_GameControllerHasSensor(gc, SDL_SENSOR_ACCEL)
            || SDL_GameControllerSetSensorEnabled(gc, SDL_SENSOR_ACCEL, SDL_TRUE)) {
            if (gc && id != refused) {
                fprintf(stderr, "[motion] the sensors of controller %d do not start: %s\n", 4 + play, SDL_GetError());
                refused = id;
            }
            motion_source(MOTION_NO_SOURCE);
            return;
        }
        gyro = SDL_GameControllerHasSensor(gc, SDL_SENSOR_GYRO) && !SDL_GameControllerSetSensorEnabled(gc, SDL_SENSOR_GYRO, SDL_TRUE);
        on = id;
        last = 0;
        fprintf(stderr, "[motion] sensors of controller %d%s\n", 4 + play, gyro ? "" : " (no gyroscope)");
    }
    motion_source((uint32_t)on + 1);
    motion_sample m;
    float v[3];
    Uint64 at = 0;
    if (SDL_GameControllerGetSensorDataWithTimestamp(gc, SDL_SENSOR_ACCEL, &at, v, 3)) return;
    if (at && at == last) return;           /* nothing new came: a silent sensor goes stale by itself */
    last = at;
    m.time_ns = motion_now();
    m.source = (uint32_t)on + 1;
    m.flags = MOTION_ACCEL;
    for (int i = 0; i < 3; i++) m.accel[i] = v[i] / SDL_STANDARD_GRAVITY;
    if (gyro && !SDL_GameControllerGetSensorData(gc, SDL_SENSOR_GYRO, v, 3)) {
        m.flags |= MOTION_GYRO;
        for (int i = 0; i < 3; i++) m.gyro[i] = v[i] * 57.29578f;
    }
    motion_publish(&m);
}

static DWORD WINAPI run(LPVOID arg)
{
    (void)arg;
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    /* These drivers and no other: what XInput serves is never opened here. */
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_JOY_CONS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
    if (SDL_Init(SDL_INIT_GAMECONTROLLER)) {
        fprintf(stderr, "[motion] SDL controllers unavailable: %s\n", SDL_GetError());
        for (;;) { if (motion_wanted()) motion_source(MOTION_NO_SOURCE); Sleep(250); }
    }
    struct { uint16_t low, high; Uint32 sent; } motor[WINDOWS_PADS];
    memset(motor, 0, sizeof motor);
    for (;;) {
        SDL_GameControllerUpdate();
        SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);     /* the state is what is read, not the queue */
        for (int p = 0; p < WINDOWS_PADS; p++)
            if (s_pad[p] && !SDL_GameControllerGetAttached(s_pad[p])) {
                fprintf(stderr, "[cellPad] SDL controller on port %d disconnected\n", 4 + p);
                SDL_GameControllerClose(s_pad[p]);
                s_pad[p] = NULL;
                memset(&motor[p], 0, sizeof motor[p]);
            }
        open_new();
        windows_pad now[WINDOWS_PADS];
        memset(now, 0, sizeof now);
        int any = 0;
        for (int p = 0; p < WINDOWS_PADS; p++) if (s_pad[p]) { read_pad(s_pad[p], &now[p]); any = 1; }
        int fresh[WINDOWS_PADS];
        AcquireSRWLockExclusive(&s_lock);
        memcpy(s.pad, now, sizeof now);
        const int play = s.play;
        for (int p = 0; p < WINDOWS_PADS; p++) {
            fresh[p] = s.rumble[p].fresh;
            s.rumble[p].fresh = 0;
            if (fresh[p]) { motor[p].low = s.rumble[p].low; motor[p].high = s.rumble[p].high; }
        }
        ReleaseSRWLockExclusive(&s_lock);
        const Uint32 ms = SDL_GetTicks();
        for (int p = 0; p < WINDOWS_PADS; p++) {
            const int turning = motor[p].low || motor[p].high;
            if (!s_pad[p] || !(fresh[p] || (turning && ms - motor[p].sent >= RUMBLE_RENEW_MS))) continue;
            SDL_GameControllerRumble(s_pad[p], motor[p].low, motor[p].high, turning ? RUMBLE_HOLD_MS : 0);
            motor[p].sent = ms;
        }
        read_sensors(play);
        Sleep(any ? 4 : 100);
    }
}

void windows_pads_read(windows_pad out[WINDOWS_PADS])
{
    static volatile LONG started;
    if (!InterlockedExchange(&started, 1)) {
        HANDLE t = CreateThread(NULL, 0, run, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    AcquireSRWLockShared(&s_lock);
    memcpy(out, s.pad, sizeof s.pad);
    ReleaseSRWLockShared(&s_lock);
}

void windows_pads_play(int which)
{
    AcquireSRWLockExclusive(&s_lock);
    s.play = which >= 0 && which < WINDOWS_PADS ? which : -1;
    ReleaseSRWLockExclusive(&s_lock);
}

void windows_pads_rumble(int which, uint16_t low, uint16_t high)
{
    if (which < 0 || which >= WINDOWS_PADS) return;
    AcquireSRWLockExclusive(&s_lock);
    s.rumble[which].low = low;
    s.rumble[which].high = high;
    s.rumble[which].fresh = 1;
    ReleaseSRWLockExclusive(&s_lock);
}
