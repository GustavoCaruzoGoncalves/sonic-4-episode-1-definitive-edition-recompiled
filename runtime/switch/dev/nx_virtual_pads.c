/* Controllers that exist only for tests: the console's own service for them attaches a
 * Joy-Con or a Pro Controller that the whole system sees as real. Nothing is installed,
 * and they are gone when the program ends. */
#include "nx_devlink.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
volatile uint32_t nx_virtual_rail;          /* SL and SR, which that service drops: added when the controllers are read */
static HiddbgHdlsSessionId s_session;
static HiddbgHdlsHandle s_handle[4];
static int s_used[4], s_open;
static void* s_memory;
static int s_keys;
/* "keys 29,79": these keys of a USB keyboard are down (HidKeyboardKey); "keys" alone lets go. */
static int keys(const char* arg, char* out, size_t size)
{
    HiddbgKeyboardAutoPilotState k = {0};
    Result r = s_keys ? 0 : hiddbgInitialize();
    if (R_FAILED(r)) { snprintf(out, size, "service: %x", r); return -1; }
    s_keys = 1;
    for (char* end; *arg; arg = *end ? end + 1 : end) {
        const unsigned long key = strtoul(arg, &end, 10);
        if (end == arg || key > 255) { snprintf(out, size, "what?"); return -1; }
        k.keys[key / 64] |= 1ull << key % 64;
    }
    r = hiddbgSetKeyboardAutoPilotState(&k);
    snprintf(out, size, "keys: %x", r);
    return R_FAILED(r) ? -1 : 0;
}
/* "add left|right|pro" -> its number, "set N BUTTONS LX LY RX RY", "remove N", "keys ..." */
int nx_virtual_pad(const char* arg, char* out, size_t size)
{
    char what[16] = "";
    int n = -1, lx = 0, ly = 0, rx = 0, ry = 0;
    unsigned long long buttons = 0;
    if (!strncmp(arg, "keys", 4)) return keys(arg + 4 + (arg[4] == ' '), out, size);
    if (!s_open) {
        Result r = hiddbgInitialize();
        if (R_FAILED(r)) { snprintf(out, size, "service: %x", r); return -1; }
        s_memory = memalign(0x1000, 0x1000);
        r = s_memory ? hiddbgAttachHdlsWorkBuffer(&s_session, s_memory, 0x1000) : 1;
        if (R_FAILED(r)) { snprintf(out, size, "buffer: %x", r); free(s_memory); hiddbgExit(); return -1; }
        s_open = 1;
    }
    if (sscanf(arg, "add %15s", what) == 1) {
        HiddbgHdlsDeviceInfo d = { .npadInterfaceType = HidNpadInterfaceType_Bluetooth, .singleColorBody = RGBA8_MAXALPHA(120, 80, 200), .singleColorButtons = RGBA8_MAXALPHA(255, 255, 255),
                                   .colorLeftGrip = RGBA8_MAXALPHA(90, 60, 160), .colorRightGrip = RGBA8_MAXALPHA(90, 60, 160) };
        d.deviceType = !strcmp(what, "left") ? HidDeviceType_JoyLeft2 : !strcmp(what, "right") ? HidDeviceType_JoyRight1 : HidDeviceType_FullKey3;
        for (n = 0; n < 4 && s_used[n]; ++n) {}
        if (n == 4) { snprintf(out, size, "four at most"); return -1; }
        const Result r = hiddbgAttachHdlsVirtualDevice(&s_handle[n], &d);
        if (R_FAILED(r)) { snprintf(out, size, "attach: %x", r); return -1; }
        s_used[n] = 1;
        buttons = 0;
    } else if (sscanf(arg, "remove %d", &n) == 1) {
        if (n < 0 || n > 3 || !s_used[n]) { snprintf(out, size, "no such controller"); return -1; }
        s_used[n] = 0;
        const Result r = hiddbgDetachHdlsVirtualDevice(s_handle[n]);
        snprintf(out, size, "removed: %x", r);
        return 0;
    } else if (sscanf(arg, "set %d %llx %d %d %d %d", &n, &buttons, &lx, &ly, &rx, &ry) < 2 || n < 0 || n > 3 || !s_used[n]) { snprintf(out, size, "what?"); return -1; }
    nx_virtual_rail = (uint32_t)(buttons & (HidNpadButton_LeftSL | HidNpadButton_LeftSR | HidNpadButton_RightSL | HidNpadButton_RightSR));
    HiddbgHdlsState s = { .battery_level = 4, .flags = BIT(0), .buttons = buttons, .analog_stick_l = { lx, ly }, .analog_stick_r = { rx, ry } };
    const Result r = hiddbgSetHdlsState(s_handle[n], &s);
    snprintf(out, size, "%d", n);
    if (R_FAILED(r)) { snprintf(out, size, "state: %x", r); return -1; }
    return 0;
}
void nx_virtual_pads_close(void)
{
    if (s_keys) { hiddbgUnsetKeyboardAutoPilotState(); hiddbgExit(); s_keys = 0; }
    if (!s_open) return;
    for (int i = 0; i < 4; ++i) if (s_used[i]) hiddbgDetachHdlsVirtualDevice(s_handle[i]);
    const Result r = hiddbgReleaseHdlsWorkBuffer(s_session);
    hiddbgExit();
    s_open = 0;
    fprintf(stderr, "[switch-pads] virtual controllers closed: %x\n", r);
}
