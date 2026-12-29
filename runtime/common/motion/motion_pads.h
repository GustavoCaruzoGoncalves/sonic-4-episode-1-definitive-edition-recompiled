/* Motion controls in cellPad.c: included by it on each platform, after glyph_pads.h.
 * The option of the game decides, the module gives the words, and here is what tells the player
 * that there is nothing to use. The sensors themselves are read by an adapter:
 *   Linux     below, with SDL, from the controller that plays
 *   Windows   windows_pads.c        Android   MotionSensors.java      Switch   nx_motion.c */
#include "motion.h"
#include "../network/trophy_overlay.h"

/* Help & Options > Settings > Special Stage controls: bit 0x200 of the game's flags, set when
 * the player chose the motion sensor. The game loads and saves it with its own settings. */
#define MOTION_GAME_FLAGS 0x003C5688u
#define MOTION_GAME_ON    0x200u

static int motion_option(void)
{
    extern int ps3_native_guest_range_backed(u32, u32);
    static int backed;
    if (!backed) backed = ps3_native_guest_range_backed(MOTION_GAME_FLAGS, 4);
    return backed && (vm_read32(MOTION_GAME_FLAGS) & MOTION_GAME_ON) != 0;
}

/* SENSOR_X, Y, Z, G for a read of this port. The game plays from port 0 alone. */
static void motion_pad_words(u32 port, u16 out[4])
{
    static int was = -1;
    const uint64_t now = motion_now();
    if (port != 0) {
        out[0] = MOTION_REST_X; out[1] = MOTION_REST_Y; out[2] = MOTION_REST_Z; out[3] = MOTION_REST_G;
        return;
    }
    motion_set_wanted(motion_option());
    motion_packet(now, out);
    const int state = (int)motion_status(now);
    if (state != was) {
        static const char* const name[] = { "off", "on, looking for a sensor", "on, no sensor here", "on, the sensor is silent", "on, working" };
        static int told;
        was = state;
        if (told < 60) { ++told; fprintf(stderr, "[motion] %s\n", name[state]); }
    }
    if (motion_notice_due(now)) {
        TrophyOverlayNotice n;
        memset(&n, 0, sizeof n);
        n.message = 1;
        trophy_overlay_enqueue(&n);
    }
}

#if PAD_BACKEND_SDL2 && !defined(__ANDROID__) && !defined(__SWITCH__)
/* After every poll, on the thread that did it: the controller that plays, if it has sensors. */
static void motion_pads_look(void)
{
    static SDL_JoystickID on = -1;
    static int gyro;
    SDL_GameController* gc = s_sdl_controllers[s_play_host];
    const SDL_JoystickID id = gc ? s_sdl_ids[s_play_host] : -1;
    const int wanted = motion_wanted();
    if (on >= 0 && (!wanted || id != on)) {
        const int p = pad_sdl_port_of(on);          /* gone: closed already */
        if (p >= 0) {
            SDL_GameControllerSetSensorEnabled(s_sdl_controllers[p], SDL_SENSOR_ACCEL, SDL_FALSE);
            SDL_GameControllerSetSensorEnabled(s_sdl_controllers[p], SDL_SENSOR_GYRO, SDL_FALSE);
        }
        on = -1;
    }
    if (!wanted) return;
    if (on < 0) {
        static SDL_JoystickID refused = -1;         /* asked once, not at every step */
        if (gc && id != refused) {                  /* Sony over Bluetooth, if SDL drives it itself: its full report */
            SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1");
            SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
        }
        if (!gc || id == refused || !SDL_GameControllerHasSensor(gc, SDL_SENSOR_ACCEL)) { if (gc) refused = id; motion_source(MOTION_NO_SOURCE); return; }
        if (SDL_GameControllerSetSensorEnabled(gc, SDL_SENSOR_ACCEL, SDL_TRUE)) {
            fprintf(stderr, "[motion] the sensors of controller %d do not start: %s\n", s_play_host, SDL_GetError());
            refused = id;
            motion_source(MOTION_NO_SOURCE);
            return;
        }
        gyro = SDL_GameControllerHasSensor(gc, SDL_SENSOR_GYRO) && !SDL_GameControllerSetSensorEnabled(gc, SDL_SENSOR_GYRO, SDL_TRUE);
        on = id;
        const char* name = SDL_GameControllerName(gc);
        fprintf(stderr, "[motion] sensors of controller %d: %s%s\n", s_play_host, name ? name : "?", gyro ? "" : " (no gyroscope)");
    }
    motion_source((uint32_t)on + 1);
    motion_sample s;
    float v[3];
    if (SDL_GameControllerGetSensorData(gc, SDL_SENSOR_ACCEL, v, 3)) return;
    s.time_ns = motion_now();
    s.source = (uint32_t)on + 1;
    s.flags = MOTION_ACCEL;
    for (int i = 0; i < 3; i++) s.accel[i] = v[i] / SDL_STANDARD_GRAVITY;
    if (gyro && !SDL_GameControllerGetSensorData(gc, SDL_SENSOR_GYRO, v, 3)) {
        s.flags |= MOTION_GYRO;
        for (int i = 0; i < 3; i++) s.gyro[i] = v[i] * 57.29578f;
    }
    motion_publish(&s);
}
#endif

#if PAD_BACKEND_XINPUT
/* XInput has no sensors: only the controllers of windows_pads.c do. */
static void motion_pads_look(void)
{
#ifdef SONIC4_WINDOWS_PADS
    windows_pads_play(s_play_host - PAD_XINPUT_PORTS);
#else
    if (motion_wanted()) motion_source(MOTION_NO_SOURCE);
#endif
}
#endif
