/* online_text_host.h -- what a keyboard writes, for the accounts panel. Included by the video
 * backends after their windows.h or SDL.h, as perf_overlay_host.h is. */
#ifndef SONIC4_ONLINE_TEXT_HOST_H
#define SONIC4_ONLINE_TEXT_HOST_H
#include "online_ranking.h"

#ifdef _WIN32
/* 1: the panel took it, nobody else should. */
static int online_text_win32(UINT msg, WPARAM wp)
{
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) return online_panel_typed("\x1b");
        return online_panel_types() && wp != VK_F11;     /* its letter comes as WM_CHAR */
    }
    if (msg != WM_CHAR || !online_panel_types()) return 0;
    if (wp == 0x1b) return 1;
    const char typed = (char)wp;
    wchar_t wide[2];
    char utf8[8] = {0};
    const int n = MultiByteToWideChar(CP_ACP, 0, &typed, 1, wide, 2);
    if (n > 0 && WideCharToMultiByte(CP_UTF8, 0, wide, n, utf8, sizeof utf8 - 1, NULL, NULL) > 0) online_panel_typed(utf8);
    return 1;
}
#else
static int online_text_sdl_event(const SDL_Event* e)
{
    if (e->type == SDL_TEXTINPUT) return online_panel_types() && online_panel_typed(e->text.text);
    if (e->type != SDL_KEYDOWN) return 0;
    switch (e->key.keysym.sym) {
        case SDLK_ESCAPE:    return online_panel_typed("\x1b");
        case SDLK_BACKSPACE: return online_panel_types() && online_panel_typed("\b");
        case SDLK_RETURN:
        case SDLK_KP_ENTER:  return online_panel_types() && online_panel_typed("\n");
        case SDLK_F11:       return 0;
        default:             return online_panel_types();
    }
}
#endif
#endif
