/* settings_menu_host.h -- keyboard, mouse and touch for the window system. */
#ifndef SONIC4_SETTINGS_MENU_HOST_H
#define SONIC4_SETTINGS_MENU_HOST_H

#include "settings_menu.h"

#ifdef _WIN32
static int settings_menu_win32_key(WPARAM wp, LPARAM lp, int down)
{
    if (down && (lp & (1 << 30))) return settings_menu_open(); /* repeat: still eat if open */
    if (wp == VK_F1 && down && !(lp & (1 << 30))) { settings_menu_toggle(); return 1; }
    if (!settings_menu_open()) return 0;
    settings_menu_key((int)wp, down);
    return 1;
}
#else
static int settings_menu_sdl_event(const SDL_Event* e)
{
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_F1 && !e->key.repeat) {
        settings_menu_toggle();
        return 1;
    }
    if (!settings_menu_open()) {
        if (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) return 0;
        if (e->type != SDL_FINGERDOWN && e->type != SDL_FINGERUP &&
            e->type != SDL_MOUSEBUTTONDOWN && e->type != SDL_MOUSEBUTTONUP)
            return 0;
    }
    if (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) {
        settings_menu_key((int)e->key.keysym.scancode, e->type == SDL_KEYDOWN);
        return 1;
    }
    if (e->type == SDL_FINGERDOWN || e->type == SDL_FINGERUP) {
        int w = 0, h = 0;
        SDL_Window* win = SDL_GetKeyboardFocus();
        if (win) SDL_GetWindowSize(win, &w, &h);
        settings_menu_pointer((int)(e->tfinger.x * (float)w), (int)(e->tfinger.y * (float)h),
                              e->type == SDL_FINGERDOWN);
        return settings_menu_open();
    }
    if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
        settings_menu_pointer(e->button.x, e->button.y, e->type == SDL_MOUSEBUTTONDOWN);
        return settings_menu_open();
    }
    return settings_menu_open();
}
#endif
#endif
