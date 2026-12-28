/* The screen as the window of the Vulkan renderer. See include/nx_window.h. */
#include "nx_platform.h"
#include <switch.h>
#define VK_USE_PLATFORM_VI_NN
#include <vulkan/vulkan.h>
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance, const char*) __attribute__((weak));
static AppletOperationMode s_mode;
volatile unsigned nx_target_changes;

/* The game always asks for 1920x1080: twice the pixels the handheld's panel can show. */
unsigned nx_target_height(void)
{
    static int set = -1;
    if (set < 0) { const char* e = getenv("RSX_VK_TARGET_RES"); set = e ? atoi(e) : 0; }
    if (set >= 360) return set >= 1080 ? 0 : (unsigned)set;      /* 0: as the game asks */
    return s_mode == AppletOperationMode_Console ? 0 : 720;
}

int nx_window_init(Uint32 what) { (void)what; s_mode = appletGetOperationMode(); return 0; }

/* The panel is 1280x720; a television gets 1920x1080. */
void nx_window_size(SDL_Window* window, int* w, int* h)
{
    (void)window;
    const int docked = s_mode == AppletOperationMode_Console;
    if (w) *w = docked ? 1920 : 1280;
    if (h) *h = docked ? 1080 : 720;
}
SDL_Window* nx_window_create(const char* title, int x, int y, int w, int h, Uint32 flags)
{
    (void)title; (void)x; (void)y; (void)w; (void)h; (void)flags;
    return (SDL_Window*)nwindowGetDefault();
}
SDL_bool nx_window_extensions(SDL_Window* window, unsigned* count, const char** names)
{
    (void)window;
    if (names) { names[0] = VK_KHR_SURFACE_EXTENSION_NAME; names[1] = VK_NN_VI_SURFACE_EXTENSION_NAME; }
    *count = 2;
    return SDL_TRUE;
}
SDL_bool nx_window_surface(SDL_Window* window, VkInstance instance, VkSurfaceKHR* surface)
{
    int w, h;
    nx_window_size(window, &w, &h);
    nwindowSetDimensions((NWindow*)window, (u32)w, (u32)h);
    const PFN_vkCreateViSurfaceNN create = (PFN_vkCreateViSurfaceNN)vkGetInstanceProcAddr(instance, "vkCreateViSurfaceNN");
    const VkViSurfaceCreateInfoNN info = { .sType = VK_STRUCTURE_TYPE_VI_SURFACE_CREATE_INFO_NN, .window = window };
    const VkResult r = create ? create(instance, &info, NULL, surface) : VK_ERROR_EXTENSION_NOT_PRESENT;
    fprintf(stderr, "[switch] screen %dx%d surface=%d\n", w, h, r);
    return r == VK_SUCCESS ? SDL_TRUE : SDL_FALSE;
}
/* Docked or undocked: the size changed. Polled between frames by the renderer's thread. */
int nx_window_event(SDL_Event* e)
{
    AppletOperationMode now = appletGetOperationMode();
    static int fake = -1;                       /* NX_FAKE_DOCK=<polls>: act docked and back, to test the change */
    static unsigned polls;
    if (fake < 0) { const char* f = getenv("NX_FAKE_DOCK"); fake = f ? atoi(f) : 0; }
    if (fake == 1) now = AppletOperationMode_Console;      /* 1: docked from the start */
    else
    if (fake && ++polls / (unsigned)fake % 2) now = now == AppletOperationMode_Console ? AppletOperationMode_Handheld : AppletOperationMode_Console;
    if (now == s_mode) return 0;
    s_mode = now;
    nx_target_changes++;
    fprintf(stderr, "[switch] now %s\n", now == AppletOperationMode_Console ? "docked" : "handheld");
    memset(e, 0, sizeof *e);
    e->type = SDL_WINDOWEVENT;
    e->window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
    return 1;
}

/* SDL's own video driver is linked with SDL but never started here. Its EGL library would
 * bring a second, older Mesa into the program. */
#define NONE(name) void* name(void) { return NULL; }
NONE(eglBindAPI) NONE(eglChooseConfig) NONE(eglCreateContext) NONE(eglCreatePbufferSurface) NONE(eglCreateWindowSurface) NONE(eglDestroyContext) NONE(eglDestroySurface) NONE(eglGetConfigAttrib) NONE(eglGetDisplay) NONE(eglGetError) NONE(eglGetPlatformDisplay) NONE(eglGetProcAddress) NONE(eglInitialize) NONE(eglMakeCurrent) NONE(eglQueryAPI) NONE(eglQueryString) NONE(eglSwapBuffers) NONE(eglSwapInterval) NONE(eglTerminate) NONE(eglWaitGL) NONE(eglWaitNative)

void ps3_android_adpf_frame(void) {}
