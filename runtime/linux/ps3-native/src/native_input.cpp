/*
 * ps3_native_input -- Input handling for PS3 games on Linux
 *
 * Maps SDL2 input events to PS3 cellPad input format.
 * The game reads controller state through cellPad functions which
 * are implemented in ps3recomp's HLE layer; this provides the backend.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <SDL2/SDL.h>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

/* PS3 cellPad data structures */
#define CELL_PAD_MAX_PORT_NUM 7
#define CELL_PAD_MAX_DEVICE_NUM 127
#define CELL_PAD_INFO_INVALID 0xFF
#define CELL_PAD_ERROR_DEVICE_NOT_CONNECTED 0x80121801u

extern "C" {

/* Controller state */
static struct {
    bool connected;
    bool has_data;
    uint32_t buttons;
    uint8_t left_stick_x, left_stick_y;
    uint8_t right_stick_x, right_stick_y;
    uint8_t l2, r2;
} g_pad[CELL_PAD_MAX_PORT_NUM];

static bool g_input_initialized = false;
static uint32_t g_connected_ports = 0;

int32_t ps3_native_input_init(void)
{
    if (g_input_initialized) return CELL_OK;

    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS);
    SDL_GameControllerAddMapping(
        "0300ff0a373500004110000011010000,Zikway HID gamepad,"
        "a:b0,b:b1,x:b3,y:b4,"
        "back:b10,guide:b12,start:b11,leftstick:b13,rightstick:b14,"
        "leftshoulder:b6,rightshoulder:b7,"
        "dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,"
        "leftx:a0,lefty:a1,rightx:a2,righty:a3,"
        "lefttrigger:a5,righttrigger:a4,"
        "platform:Linux,");
    memset(g_pad, 0, sizeof(g_pad));

    /* Open game controllers */
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (SDL_IsGameController(i) && i < CELL_PAD_MAX_PORT_NUM) {
            SDL_GameControllerOpen(i);
            g_pad[i].connected = true;
            g_connected_ports |= (1u << i);
        }
    }

    g_input_initialized = true;
    return CELL_OK;
}

void ps3_native_input_poll(void)
{
    if (!g_input_initialized) return;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_CONTROLLERDEVICEADDED) {
            if (ev.cdevice.which < CELL_PAD_MAX_PORT_NUM) {
                SDL_GameControllerOpen(ev.cdevice.which);
                g_pad[ev.cdevice.which].connected = true;
                g_connected_ports |= (1u << ev.cdevice.which);
            }
        } else if (ev.type == SDL_CONTROLLERDEVICEREMOVED) {
            int idx = SDL_JoystickGetDevicePlayerIndex(ev.cdevice.which);
            if (idx >= 0 && idx < CELL_PAD_MAX_PORT_NUM) {
                g_pad[idx].connected = false;
                g_connected_ports &= ~(1u << idx);
            }
        }
    }

    /* Read current state */
    for (int i = 0; i < CELL_PAD_MAX_PORT_NUM; i++) {
        if (!g_pad[i].connected) continue;

        SDL_GameController* gc = SDL_GameControllerFromInstanceID(i);
        if (!gc) continue;

        g_pad[i].has_data = true;
        /* SDL GameController and cellPad both report stick Y as up = 0,
         * down = 255. Map the SDL range directly and clamp the 256 result. */
        int lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
        int ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        int rx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX);
        int ry = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY);
        const int sticks_u8 = (lx >= 0 && lx <= 255 && ly >= 0 && ly <= 255 &&
                               rx >= 0 && rx <= 255 && ry >= 0 && ry <= 255 &&
                               ((lx >= 64 && lx <= 192) || (ly >= 64 && ly <= 192) ||
                                (rx >= 64 && rx <= 192) || (ry >= 64 && ry <= 192)));
        auto axis_u8 = [sticks_u8](int raw) -> uint8_t {
            int val = sticks_u8 ? raw : ((raw + 32768) >> 8);
            if (val < 0) val = 0;
            if (val > 255) val = 255;
            return (uint8_t)val;
        };
        auto trigger_u8 = [](int raw) -> uint8_t {
            if (raw <= 0) return 0;
            int val = (raw * 255) / 32767;
            if (val > 255) val = 255;
            return (uint8_t)val;
        };
        g_pad[i].left_stick_x = axis_u8(lx);
        g_pad[i].left_stick_y = axis_u8(ly);
        g_pad[i].right_stick_x = axis_u8(rx);
        g_pad[i].right_stick_y = axis_u8(ry);
        g_pad[i].l2 = trigger_u8(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
        g_pad[i].r2 = trigger_u8(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));

        uint32_t buttons = 0;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A)) buttons |= 0x0001;      /* Cross */
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B)) buttons |= 0x0002;      /* Circle */
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_X)) buttons |= 0x0004;      /* Square */
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y)) buttons |= 0x0008;      /* Triangle */
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) buttons |= 0x0010;  /* L1 */
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) buttons |= 0x0020; /* R1 */
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP)) buttons |= 0x0080;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) buttons |= 0x0040;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) buttons |= 0x0100;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) buttons |= 0x0200;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START)) buttons |= 0x0800;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK)) buttons |= 0x1000;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_LEFTSTICK)) buttons |= 0x2000;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) buttons |= 0x4000;

        g_pad[i].buttons = buttons;
    }
}

uint32_t ps3_native_input_get_connected_ports(void)
{
    return g_connected_ports;
}

int32_t ps3_native_input_get_data(uint32_t port, void* data, uint32_t size)
{
    (void)size;
    if (port >= CELL_PAD_MAX_PORT_NUM || !g_pad[port].connected)
        return CELL_PAD_ERROR_DEVICE_NOT_CONNECTED;

    g_pad[port].has_data = true;

    /* Fill in PS3 pad data structure */
    uint32_t* buf = (uint32_t*)data;
    buf[0] = g_pad[port].buttons;
    /* Left stick */
    buf[2] = (g_pad[port].left_stick_x << 24) | (g_pad[port].left_stick_y << 16);
    /* Right stick */
    buf[3] = (g_pad[port].right_stick_x << 24) | (g_pad[port].right_stick_y << 16);

    return CELL_OK;
}

void ps3_native_input_shutdown(void)
{
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        SDL_GameControllerClose(SDL_GameControllerFromInstanceID(i));
    }
    g_input_initialized = false;
}

} /* extern "C */
