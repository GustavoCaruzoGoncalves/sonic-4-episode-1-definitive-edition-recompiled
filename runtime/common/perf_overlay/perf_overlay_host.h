/* perf_overlay_host.h -- shortcut and refresh rate for the window system the
 * including backend uses. Include after its windows.h or SDL.h. */
#ifndef SONIC4_PERF_OVERLAY_HOST_H
#define SONIC4_PERF_OVERLAY_HOST_H

#include "perf_overlay.h"
#include "perf_panel.h"
#include <stdlib.h>

#ifdef _WIN32
/* For WM_KEYDOWN and WM_SYSKEYDOWN (Alt and F10 arrive as the latter). */
static int perf_overlay_win32_key(WPARAM wp, LPARAM lp)
{
    int key = PERF_KEY_NONE, mods = 0;
    if (lp & (1 << 30)) return 0;                  /* auto-repeat */
    if ((wp >= 'A' && wp <= 'Z') || (wp >= '0' && wp <= '9')) key = (int)wp;
    else if (wp >= VK_F1 && wp <= VK_F12) key = PERF_KEY_F1 + (int)(wp - VK_F1);
    else switch (wp) {
        case VK_INSERT: key = PERF_KEY_INSERT; break;
        case VK_DELETE: key = PERF_KEY_DELETE; break;
        case VK_HOME:   key = PERF_KEY_HOME; break;
        case VK_END:    key = PERF_KEY_END; break;
        case VK_PRIOR:  key = PERF_KEY_PAGEUP; break;
        case VK_NEXT:   key = PERF_KEY_PAGEDOWN; break;
        default: return 0;
    }
    if (GetKeyState(VK_CONTROL) < 0) mods |= PERF_MOD_CTRL;
    if (GetKeyState(VK_SHIFT) < 0) mods |= PERF_MOD_SHIFT;
    if (GetKeyState(VK_MENU) < 0) mods |= PERF_MOD_ALT;
    return perf_overlay_key(key, mods);
}

static float perf_overlay_window_hz(HWND window)
{
    MONITORINFOEXA mi;
    DEVMODEA dm;
    mi.cbSize = sizeof mi;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (!window || !GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), (MONITORINFO*)&mi) ||
        !EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) return 0.0f;
    return dm.dmDisplayFrequency > 1 ? (float)dm.dmDisplayFrequency : 0.0f;   /* 0 and 1: "default" */
}
#else
static int perf_overlay_sdl_event(const SDL_Event* e)
{
    const SDL_Keycode k = e->key.keysym.sym;
    const int m = e->key.keysym.mod;
    int key, mods = 0;
    if (e->type != SDL_KEYDOWN || e->key.repeat) return 0;
    if (k >= SDLK_a && k <= SDLK_z) key = 'A' + (int)(k - SDLK_a);
    else if (k >= SDLK_0 && k <= SDLK_9) key = '0' + (int)(k - SDLK_0);
    else if (k >= SDLK_F1 && k <= SDLK_F12) key = PERF_KEY_F1 + (int)(k - SDLK_F1);
    else switch (k) {
        case SDLK_INSERT:   key = PERF_KEY_INSERT; break;
        case SDLK_DELETE:   key = PERF_KEY_DELETE; break;
        case SDLK_HOME:     key = PERF_KEY_HOME; break;
        case SDLK_END:      key = PERF_KEY_END; break;
        case SDLK_PAGEUP:   key = PERF_KEY_PAGEUP; break;
        case SDLK_PAGEDOWN: key = PERF_KEY_PAGEDOWN; break;
        default: return 0;
    }
    if (m & KMOD_CTRL) mods |= PERF_MOD_CTRL;
    if (m & KMOD_SHIFT) mods |= PERF_MOD_SHIFT;
    if (m & KMOD_ALT) mods |= PERF_MOD_ALT;
    return perf_overlay_key(key, mods);
}

static float perf_overlay_window_hz(SDL_Window* window)
{
    const char* given = getenv("PS3RECOMP_DISPLAY_HZ");   /* Android's own answer */
    SDL_DisplayMode mode;
    const int display = window ? SDL_GetWindowDisplayIndex(window) : -1;
    if (given && atof(given) > 1.0) return (float)atof(given);
    return display >= 0 && SDL_GetCurrentDisplayMode(display, &mode) == 0 ? (float)mode.refresh_rate : 0.0f;
}
#endif
#endif
