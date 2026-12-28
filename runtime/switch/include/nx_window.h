/* The window calls rsx_vulkan_backend.c makes to SDL, answered with the console's screen
 * (src/nx_window.c). SDL for Switch has no Vulkan windows. Force-included for that file. */
#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>
#ifdef __cplusplus
extern "C" {
#endif
int         nx_window_init(Uint32 what);
SDL_Window* nx_window_create(const char* title, int x, int y, int w, int h, Uint32 flags);
SDL_bool    nx_window_extensions(SDL_Window*, unsigned* count, const char** names);
SDL_bool    nx_window_surface(SDL_Window*, VkInstance, VkSurfaceKHR*);
void        nx_window_size(SDL_Window*, int* w, int* h);
int         nx_window_event(SDL_Event*);
#ifdef __cplusplus
}
#endif
#define SDL_InitSubSystem(what) nx_window_init(what)
#define SDL_QuitSubSystem(what) ((void)0)
#define SDL_CreateWindow nx_window_create
#define SDL_DestroyWindow(w) ((void)(w))
#define SDL_SetWindowMinimumSize(w, x, y) ((void)0)
#define SDL_SetWindowFullscreen(w, f) (0)
#define SDL_GetWindowFlags(w) ((Uint32)SDL_WINDOW_FULLSCREEN_DESKTOP)
#define SDL_ShowCursor(on) (0)
#define SDL_GetCurrentVideoDriver() "switch"
#define SDL_Vulkan_GetInstanceExtensions nx_window_extensions
#define SDL_Vulkan_CreateSurface nx_window_surface
#define SDL_Vulkan_GetDrawableSize nx_window_size
#define SDL_PollEvent nx_window_event
