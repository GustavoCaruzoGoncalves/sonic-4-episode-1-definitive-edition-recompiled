/*
 * ps3recomp - OpenGL 3.3 Core RSX Backend (Windows desktop)
 *
 * Host-facing entry points mirror rsx_vulkan_backend.h. When guest GLSL
 * translation is available and PS3RECOMP_GL_GUEST_PROGRAMS opts in (default
 * ON), the shared register-file draw engine (rsx_draw_engine.h) drives
 * rendering through rsx_draw_backend; otherwise init fails early until a
 * path exists.
 *
 * Environment (PS3RECOMP_GL_* unless noted):
 *   PS3RECOMP_GL_WINDOW=1          optional Win32 window (default on)
 *   PS3RECOMP_GL_WIDTH/HEIGHT        fallback PS3RECOMP_VK_WIDTH/HEIGHT
 *   PS3RECOMP_GL_GUEST_PROGRAMS      guest HLSL programs (unset: on if translator;
 *                                    else PS3RECOMP_VK_GUEST_PROGRAMS)
 *   PS3RECOMP_GL_DUMP=<path>         binary PPM each present
 *   PS3RECOMP_GL_ANISO               forced anisotropy 2..16 (0/auto=guest, 1/off=1x)
 *   PS3RECOMP_GL_MSAA                0|auto|2|4|8 (unset: PS3RECOMP_VK_MSAA)
 *   PS3RECOMP_GL_FPS=1               present-rate line once a second
 *   PS3RECOMP_FULLSCREEN=1           borderless fullscreen with window
 *   PS3RECOMP_GLSL_CACHE             GLSL disk cache (rsx_shader_glsl)
 *
 * Build with PS3RECOMP_RSX_OPENGL defined; links opengl32 (CMake).
 */

#ifndef PS3RECOMP_RSX_OPENGL_BACKEND_H
#define PS3RECOMP_RSX_OPENGL_BACKEND_H

#include "rsx_commands.h"

#ifdef __cplusplus
extern "C" {
#endif

int  rsx_opengl_backend_init(u32 width, u32 height, const char* title);
void rsx_opengl_backend_shutdown(void);

int  rsx_opengl_backend_pump_messages(void);

void rsx_opengl_backend_present(void);
void rsx_opengl_backend_present_begin(void);
void rsx_opengl_backend_present_finish(void);

u32  rsx_opengl_backend_presented_center(void);
u32  rsx_opengl_backend_readback_center(void);
u32  rsx_opengl_backend_guest_draws(void);
int  rsx_opengl_backend_guest_programs(void);

#ifdef __cplusplus
}
#endif
#endif /* PS3RECOMP_RSX_OPENGL_BACKEND_H */