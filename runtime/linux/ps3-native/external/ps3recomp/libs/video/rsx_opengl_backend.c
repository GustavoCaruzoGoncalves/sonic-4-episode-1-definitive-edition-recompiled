/*
 * ps3recomp - OpenGL 3.3 Core RSX draw-engine backend. See rsx_opengl_backend.h.
 *
 * Draws, uploads and clears rely on OpenGL command order in this context.
 * glFinish stays only in gl_eng_submit_and_wait, the engine barrier for the
 * guest reference, guest readback and shutdown. texture_upload_ordered is that
 * command order, not a CPU wait.
 */

#if (defined(_WIN32) || defined(__linux__)) && defined(PS3RECOMP_RSX_OPENGL)

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>
#else
#include <SDL.h>
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#endif
#include "rsx_opengl_pfn.h"

#include "rsx_opengl_backend.h"
#include "ultrawide.h"
#include "rsx_draw_engine.h"
#include "rsx_shader_glsl.h"
#include "rsx_fp_decompiler.h"
#include "rsx_texture_layout.h"
#include "cellGcmSys.h"
#include "rsx_prep.h"
#include "metal_frame_rate.h"
#include "perf_overlay_host.h"
#include "settings_menu_host.h"
#include "../network/trophy_overlay.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

/* ---- WGL / ARB constants (not always in gl.h) --------------------------- */
#ifndef WGL_CONTEXT_MAJOR_VERSION_ARB
#define WGL_CONTEXT_MAJOR_VERSION_ARB          0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB          0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB           0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB       0x00000001
#endif
#ifndef WGL_DRAW_TO_WINDOW_ARB
#define WGL_DRAW_TO_WINDOW_ARB                 0x2001
#define WGL_SUPPORT_OPENGL_ARB                 0x2010
#define WGL_DOUBLE_BUFFER_ARB                  0x2011
#define WGL_PIXEL_TYPE_ARB                     0x2013
#define WGL_TYPE_RGBA_ARB                      0x202B
#define WGL_COLOR_BITS_ARB                     0x2014
#define WGL_DEPTH_BITS_ARB                     0x2022
#define WGL_STENCIL_BITS_ARB                   0x2023
#endif
#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT        0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT       0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT       0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT       0x83F3
#endif
#ifndef GL_DEPTH_STENCIL_ATTACHMENT
#define GL_DEPTH_STENCIL_ATTACHMENT            0x821A
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT          0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT      0x84FF
#endif
#ifndef GL_DEPTH_COMPONENT32F
#define GL_DEPTH_COMPONENT32F                  0x81A7
#endif
#ifndef GL_DEPTH32F_STENCIL8
#define GL_DEPTH32F_STENCIL8                   0x8CAD
#endif
#ifndef GL_RGBA32F
#define GL_RGBA32F                             0x8814
#endif
#ifndef GL_RG32F
#define GL_RG32F                               0x8230
#endif
#ifndef GL_R16F
#define GL_R16F                                0x822D
#endif
#ifndef GL_RG16F
#define GL_RG16F                               0x822F
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F                             0x881A
#endif
#ifndef GL_R32F
#define GL_R32F                                0x822E
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT                          0x140B
#endif
#ifndef GL_R8
#define GL_R8                                  0x8229
#define GL_RG8                                 0x822B
#define GL_RGBA8                               0x8058
#define GL_R16                                 0x822A
#define GL_RG16                                0x822C
#define GL_RED                                 0x1903
#define GL_RG                                  0x8227
#define GL_RGBA                                0x1908
#define GL_TEXTURE_SWIZZLE_R                   0x8E42
#define GL_TEXTURE_SWIZZLE_G                   0x8E43
#define GL_TEXTURE_SWIZZLE_B                   0x8E44
#define GL_TEXTURE_SWIZZLE_A                   0x8E45
#define GL_TEXTURE_2D                          0x0DE1
#define GL_TEXTURE_CUBE_MAP                    0x8513
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X         0x8515
#define GL_READ_FRAMEBUFFER                    0x8CA8
#define GL_DRAW_FRAMEBUFFER                    0x8CA9
#define GL_FRAMEBUFFER                         0x8D40
#define GL_COLOR_ATTACHMENT0                   0x8CE0
#define GL_DEPTH_ATTACHMENT                    0x8D00
#define GL_DEPTH_STENCIL_ATTACHMENT            0x821A
#define GL_FRAMEBUFFER_COMPLETE                0x8CD5
#define GL_ARRAY_BUFFER                        0x8892
#define GL_ELEMENT_ARRAY_BUFFER                0x8893
#define GL_UNIFORM_BUFFER                      0x8A11
#define GL_VERTEX_SHADER                       0x8B31
#define GL_FRAGMENT_SHADER                     0x8B30
#define GL_COMPILE_STATUS                      0x8B81
#define GL_LINK_STATUS                         0x8B82
#define GL_INFO_LOG_LENGTH                     0x8B84
#define GL_INVALID_INDEX                       0xFFFFFFFFu
#define GL_CLAMP_TO_EDGE                       0x812F
#define GL_REPEAT                              0x2901
#define GL_MIRRORED_REPEAT                     0x8370
#define GL_LINEAR                              0x2601
#define GL_NEAREST                             0x2600
#define GL_TEXTURE0                            0x84C0
#define GL_NUM_EXTENSIONS                      0x821D
#endif
#ifndef GL_DEPTH_CLAMP
#define GL_DEPTH_CLAMP                         0x864F
#endif
#ifndef GL_DEPTH_BOUNDS_TEST_EXT
#define GL_DEPTH_BOUNDS_TEST_EXT               0x8890
#define GL_DEPTH_BOUNDS_EXT                    0x8891
#endif
#ifndef GL_SHADING_LANGUAGE_VERSION
#define GL_SHADING_LANGUAGE_VERSION            0x8B8C
#endif
#ifndef GL_CONSTANT_COLOR
#define GL_CONSTANT_COLOR                      0x8001
#define GL_ONE_MINUS_CONSTANT_COLOR            0x8002
#define GL_CONSTANT_ALPHA                      0x8003
#define GL_ONE_MINUS_CONSTANT_ALPHA            0x8004
#endif
#ifndef GL_FUNC_ADD
#define GL_FUNC_ADD                            0x8006
#define GL_MIN                                 0x8007
#define GL_MAX                                 0x8008
#define GL_FUNC_SUBTRACT                       0x800A
#define GL_FUNC_REVERSE_SUBTRACT               0x800B
#endif
#ifndef GL_INCR_WRAP
#define GL_INCR_WRAP                           0x8507
#define GL_DECR_WRAP                           0x8508
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW                        0x88E8
#define GL_STREAM_DRAW                         0x88E0
#define GL_STATIC_DRAW                         0x88E4
#endif
#ifndef GL_DEPTH_STENCIL
#define GL_DEPTH_STENCIL                       0x84F9
#define GL_UNSIGNED_INT_24_8                   0x84FA
#define GL_FLOAT_32_UNSIGNED_INT_24_8_REV      0x8DAD
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE                0x8CD5
#endif

extern u32 cellGcmResolveLocated(int local, u32 offset);

/* GL 1.1 entry points come from opengl32.dll / system gl.h. Only load
 * 1.5+ / 2.0+ / 3.x symbols through wglGetProcAddress. */
#define GL_PROC_LIST(X) \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) \
    X(PFNGLBINDBUFFERPROC, glBindBuffer) \
    X(PFNGLBUFFERDATAPROC, glBufferData) \
    X(PFNGLBUFFERSUBDATAPROC, glBufferSubData) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray) \
    X(PFNGLCREATESHADERPROC, glCreateShader) \
    X(PFNGLDELETESHADERPROC, glDeleteShader) \
    X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLUNIFORM1IPROC, glUniform1i) \
    X(PFNGLUNIFORM4FVPROC, glUniform4fv) \
    X(PFNGLGETUNIFORMBLOCKINDEXPROC, glGetUniformBlockIndex) \
    X(PFNGLUNIFORMBLOCKBINDINGPROC, glUniformBlockBinding) \
    X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) \
    X(PFNGLBINDBUFFERRANGEPROC, glBindBufferRange) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) \
    X(PFNGLDRAWBUFFERSPROC, glDrawBuffers) \
    X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
    X(PFNGLCOMPRESSEDTEXSUBIMAGE2DPROC, glCompressedTexSubImage2D) \
    X(PFNGLTEXIMAGE3DPROC, glTexImage3D) \
    X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
    X(PFNGLGENSAMPLERSPROC, glGenSamplers) \
    X(PFNGLDELETESAMPLERSPROC, glDeleteSamplers) \
    X(PFNGLBINDSAMPLERPROC, glBindSampler) \
    X(PFNGLSAMPLERPARAMETERIPROC, glSamplerParameteri) \
    X(PFNGLSAMPLERPARAMETERFPROC, glSamplerParameterf) \
    X(PFNGLUNIFORM1IVPROC, glUniform1iv) \
    X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate) \
    X(PFNGLBLENDEQUATIONPROC, glBlendEquation) \
    X(PFNGLBLENDEQUATIONSEPARATEPROC, glBlendEquationSeparate) \
    X(PFNGLBLENDCOLORPROC, glBlendColor) \
    X(PFNGLGETSTRINGIPROC, glGetStringi)

#ifndef __linux__
#define DECL_GL(type, name) static type name;
GL_PROC_LIST(DECL_GL)
#undef DECL_GL
#endif

#ifdef _WIN32
typedef HGLRC (WINAPI *PFN_wglCreateContextAttribsARB)(HDC, HGLRC, const int*);
typedef BOOL  (WINAPI *PFN_wglChoosePixelFormatARB)(HDC, const int*, const float*, UINT, int*, UINT*);
typedef PROC  (WINAPI *PFN_wglGetProcAddress)(LPCSTR);

static PFN_wglCreateContextAttribsARB pwglCreateContextAttribsARB;
static PFN_wglChoosePixelFormatARB    pwglChoosePixelFormatARB;
static PFN_wglGetProcAddress          pwglGetProcAddress;
#endif

static PFNGLTEXTUREVIEWPROC pglTextureView;
static PFNGLTEXSTORAGE2DPROC pglTexStorage2D;
static PFNGLCLIPCONTROLPROC pglClipControl;
static PFNGLGENSAMPLERSPROC pglGenSamplers;
static PFNGLDELETESAMPLERSPROC pglDeleteSamplers;
static PFNGLSAMPLERPARAMETERIPROC pglSamplerParameteri;
static PFNGLSAMPLERPARAMETERFPROC pglSamplerParameterf;
static PFNGLBINDSAMPLERPROC pglBindSampler;
typedef void (APIENTRY *PFNGLSAMPLERPARAMETERFVPROC)(GLuint sampler, GLenum pname, const GLfloat *params);
static PFNGLSAMPLERPARAMETERFVPROC pglSamplerParameterfv;
typedef void (APIENTRY *PFNGLDEPTHBOUNDSEXTPROC)(GLclampd, GLclampd);
static PFNGLDEPTHBOUNDSEXTPROC pglDepthBoundsEXT;

#ifndef GL_UPPER_LEFT
#define GL_UPPER_LEFT 0x8CA2
#endif
#ifndef GL_ZERO_TO_ONE
#define GL_ZERO_TO_ONE 0x935F
#endif
#ifndef GL_NEGATIVE_ONE_TO_ONE
#define GL_NEGATIVE_ONE_TO_ONE 0x935E
#endif
#ifndef GL_LOWER_LEFT
#define GL_LOWER_LEFT 0x8CA1
#endif
#ifndef GL_CLIP_ORIGIN
#define GL_CLIP_ORIGIN 0x935C
#endif
#ifndef GL_UNPACK_ALIGNMENT
#define GL_UNPACK_ALIGNMENT 0x0CF5
#endif
#ifndef GL_TEXTURE_MIN_LOD
#define GL_TEXTURE_MIN_LOD 0x813A
#define GL_TEXTURE_MAX_LOD 0x813B
#define GL_TEXTURE_BORDER_COLOR 0x1004
#define GL_CLAMP_TO_BORDER 0x812D
#endif
#ifndef GL_TEXTURE_WRAP_R
#define GL_TEXTURE_WRAP_R 0x8072
#endif
#ifndef GL_TEXTURE_BASE_LEVEL
#define GL_TEXTURE_BASE_LEVEL 0x813C
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_MAX_SAMPLES
#define GL_MAX_SAMPLES 0x8D57
#endif
#ifndef GL_TEXTURE_LOD_BIAS
#define GL_TEXTURE_LOD_BIAS 0x8501
#endif

#define GL_LOG(...)  fprintf(stderr, "[RSX opengl] " __VA_ARGS__)

static void gl_log_errors(const char* where)
{
    for (;;) {
        GLenum e = glGetError();
        if (e == GL_NO_ERROR) break;
        GL_LOG("GL error 0x%X at %s\n", (unsigned)e, where ? where : "?");
    }
}

typedef struct gl_rect { u32 x, y, w, h; } gl_rect;

typedef struct gl_state {
    u32 width, height;
#ifdef _WIN32
    HWND window;
    HDC  hdc;
    HGLRC ctx;
#else
    SDL_Window* window;
    SDL_GLContext ctx;
#endif
    int  windowed;
    int  window_closed;
    int  fullscreen;
#ifdef _WIN32
    WINDOWPLACEMENT restore;
#endif
    int  eng_active;
    int  s3tc_ok;
    int  aniso_ok;
    int  depth_bounds_ok;
    float aniso_hw_max;
    float aniso_applied;
    int  aniso_req;              /* 0=guest, 1=forced 1x, >=2 forced       */
    u32  aniso_linear_binds;
    int  msaa_samples;           /* 1, 2, 4 or 8                            */
    int  msaa_req;
    int  msaa_auto;
    int  msaa_cap;
    u32  msaa_resolves;
    int  shader_quality;        /* 0 auto, 1 low, 2 high, 3 ultra          */
    int  output_nearest;
    int  aspect_mode;            /* 0 auto, 1 4:3, 2 16:9, 3 stretch        */
    int  swap_interval;
    u32  max_tex_size;
    const char* dump_path;
    u32  dump_every;
    int  fps_on;
    MetalFrameRate fps;
    u32  clear_argb;
    u32  last_center;
    u32  presented;
    u32  present_readback_count;
    int  present_split;
    GLuint display_tex;          /* RGBA8 frame for readback + window      */
    GLuint display_fbo;
    u32    guest_draws, last_guest_draws;
} gl_state;

static gl_state s_gl;

#define GL_ENG_MAX_OBJ 2048
enum { GL_ENG_FREE = 0, GL_ENG_COLOR, GL_ENG_DEPTH, GL_ENG_TEXTURE, GL_ENG_VIEW };

typedef struct gl_eng_obj {
    u8   kind;
    GLenum internal;
    GLenum format;
    GLenum type;
    u32  bpp;
    u32  w, h;
    GLuint tex;
    u32  block;
    u32  surface, remap, rsx_fmt;
    u8   cube;
    u8   snapshot;
    u8   immutable;              /* allocated with glTexStorage2D; required for TextureView */
    u32  mips;
    u32  mip_max_loaded;         /* one past the highest mip the guest uploaded */
    u32  depth_snap;             /* TEXTURE handle reused for depth snap */
    GLuint msaa_rb;              /* multisample color or depth, 0 when 1x */
    GLuint msaa_src_fbo;         /* renderbuffer side of the resolve      */
    GLuint msaa_dst_fbo;         /* single-sample texture side             */
    u8   msaa_dirty;
} gl_eng_obj;

static gl_eng_obj s_eobj[GL_ENG_MAX_OBJ];

#define GL_GLSL_BYTES    (256u * 1024u)
#define GL_VPCONST_BYTES ((RSX_MAX_VERTEX_CONSTANTS + 2u) * 16u)
#define GL_GUEST_ATTRS   16u
#define GL_ENG_MAX_PIPE  8192

static struct {
    int  guest_on;
    char log[4096];
    GLuint ubo;
    u32    ps_off;
    u32    ubo_bytes;
} s_g;

static struct {
    u32 rt[RSX_BE_MAX_COLOR_TARGETS], nrt, depth;
} s_eng_bound;

#define GL_ENG_FB_CACHE 64
static struct {
    u32 key[RSX_BE_MAX_COLOR_TARGETS + 1];
    GLuint fb;
    u32 w, h, nrt;
} s_fbc[GL_ENG_FB_CACHE];
static u32 s_fbc_count;

typedef struct gl_eng_pipe {
    int  used;
    GLuint prog;
    rsx_be_render_state rs;
    u32 nslots, stride, rt_count;
    GLenum rt_internal;
    u32 cube_mask;
    GLint tex_loc[RSX_MAX_TEXTURES];
    GLint samp_loc[RSX_MAX_TEXTURES];
    u8 warmed;
    volatile int async_state; /* 0=ready, 1=compiling, 2=failed */
    char* async_vs_hlsl;
    char* async_ps_hlsl;
} gl_eng_pipe;

static gl_eng_pipe s_epipe[GL_ENG_MAX_PIPE];

static struct {
    u32 pipeline;
    u32 vs_bytes, ps_bytes;
    u8* ucpu;
    u32 tex[RSX_BE_MAX_TEXTURES];
    rsx_be_sampler_desc samp[RSX_BE_MAX_TEXTURES];
    u32 tex_mask;
    float vp[4];
    u32 sc[4];
    int have_vp, have_sc;
    u32 stencil_ref;
    float depth_bounds[2];
    float depth_bias[2];
    float blend_color[4];
    GLuint vao, vbo, ibo;
    GLuint scratch_depth;
    GLuint scratch_msaa;
    u32 scratch_w, scratch_h;
    u32 scratch_msaa_w, scratch_msaa_h;
    u32 warned;
} s_e2;

static GLuint s_cur_fbo;
static GLuint s_bound_prog;
static GLint s_bound_vp[4];
static GLint s_bound_sc[4];
static int s_bound_scissor;
static u32 s_attr_pipe, s_attr_nslots, s_attr_stride;

static void gl_invalidate_draw_cache(void)
{
    s_cur_fbo = 0;
    s_bound_prog = 0;
    memset(s_bound_vp, 0xFF, sizeof s_bound_vp);
    memset(s_bound_sc, 0xFF, sizeof s_bound_sc);
    s_bound_scissor = 0;
    s_attr_pipe = 0;
}
static CellGcmTileInfo s_experimental_linear_tiles[CELL_GCM_MAX_TILE_COUNT];
static u8 s_experimental_linear_tile_bound[CELL_GCM_MAX_TILE_COUNT];

static int gl_env_on(const char* name)
{
    const char* v = getenv(name);
    return v && v[0] && v[0] != '0';
}

static int gl_window_wanted(void)
{
    const char* v = getenv("PS3RECOMP_GL_WINDOW");
    if (!v || !v[0]) return 1;
    return v[0] != '0';
}

static u32 gl_env_u32(const char* gl_name, const char* vk_name, u32 fallback)
{
    const char* e = getenv(gl_name);
    if (!e || !e[0]) e = getenv(vk_name);
    if (e && e[0] && atoi(e) > 0) return (u32)atoi(e);
    return fallback;
}

int rsx_opengl_backend_guest_programs(void)
{
    if (!rsx_hlsl_to_glsl_available()) return 0;
    const char* v = getenv("PS3RECOMP_GL_GUEST_PROGRAMS");
    if (v && v[0]) return v[0] != '0';
    v = getenv("PS3RECOMP_VK_GUEST_PROGRAMS");
    if (v && v[0]) return v[0] != '0';
    return 1;
}

static void* gl_get_proc(const char* name)
{
#ifdef _WIN32
    void* p = pwglGetProcAddress ? (void*)pwglGetProcAddress(name) : NULL;
    if (!p) p = (void*)GetProcAddress(GetModuleHandleA("opengl32.dll"), name);
    return p;
#else
    return SDL_GL_GetProcAddress(name);
#endif
}

static int gl_load_entry_points(void)
{
#ifdef _WIN32
    pwglGetProcAddress = (PFN_wglGetProcAddress)GetProcAddress(
        GetModuleHandleA("opengl32.dll"), "wglGetProcAddress");
    if (!pwglGetProcAddress) return -1;
#endif

#define LOAD(type, name) \
    do { \
        name = (type)gl_get_proc(#name); \
        if (!name) { GL_LOG("missing GL function " #name "\n"); return -1; } \
    } while (0);
#ifndef __linux__
    GL_PROC_LIST(LOAD)
#endif
#undef LOAD

#ifdef _WIN32
    pwglCreateContextAttribsARB = (PFN_wglCreateContextAttribsARB)gl_get_proc(
        "wglCreateContextAttribsARB");
    pwglChoosePixelFormatARB = (PFN_wglChoosePixelFormatARB)gl_get_proc(
        "wglChoosePixelFormatARB");
#endif
    pglTextureView = (PFNGLTEXTUREVIEWPROC)gl_get_proc("glTextureView");
    if (!pglTextureView)
        pglTextureView = (PFNGLTEXTUREVIEWPROC)gl_get_proc("glTextureViewOES");
    pglTexStorage2D = (PFNGLTEXSTORAGE2DPROC)gl_get_proc("glTexStorage2D");
    pglClipControl = (PFNGLCLIPCONTROLPROC)gl_get_proc("glClipControl");
    pglDepthBoundsEXT = (PFNGLDEPTHBOUNDSEXTPROC)gl_get_proc("glDepthBoundsEXT");

    /* Sampler object functions (GL 3.3 core + ARB_sampler_objects) */
    pglGenSamplers = (PFNGLGENSAMPLERSPROC)gl_get_proc("glGenSamplers");
    pglDeleteSamplers = (PFNGLDELETESAMPLERSPROC)gl_get_proc("glDeleteSamplers");
    pglSamplerParameteri = (PFNGLSAMPLERPARAMETERIPROC)gl_get_proc("glSamplerParameteri");
    pglSamplerParameterf = (PFNGLSAMPLERPARAMETERFPROC)gl_get_proc("glSamplerParameterf");
    pglBindSampler = (PFNGLBINDSAMPLERPROC)gl_get_proc("glBindSampler");

#ifdef _WIN32
    return pwglCreateContextAttribsARB && pwglChoosePixelFormatARB ? 0 : -1;
#else
    return 0;
#endif
}

#ifdef _WIN32
static LRESULT CALLBACK gl_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CLOSE:
        s_gl.window_closed = 1;
        return 0;
    case WM_KEYDOWN:
        if (settings_menu_win32_key(wp, lp, 1)) return 0;
        if (wp == VK_ESCAPE) { s_gl.window_closed = 1; return 0; }
        if (perf_overlay_win32_key(wp, lp)) return 0;
        break;
    case WM_SYSKEYDOWN:   /* a shortcut with Alt, or F10 */
        if (perf_overlay_win32_key(wp, lp)) return 0;
        break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}
#endif

static void gl_window_drop(const char* why)
{
    if (why && why[0]) GL_LOG("window disabled, continuing headless: %s\n", why);
#ifdef _WIN32
    if (s_gl.ctx) { wglMakeCurrent(NULL, NULL); wglDeleteContext(s_gl.ctx); s_gl.ctx = NULL; }
    if (s_gl.hdc && s_gl.window) ReleaseDC(s_gl.window, s_gl.hdc);
    if (s_gl.window) DestroyWindow(s_gl.window);
    s_gl.hdc = NULL;
#else
    if (s_gl.ctx) { SDL_GL_DeleteContext(s_gl.ctx); s_gl.ctx = NULL; }
    if (s_gl.window) { SDL_DestroyWindow(s_gl.window); }
#endif
    s_gl.window = NULL;
    s_gl.windowed = 0;
}

static void gl_window_open(const char* title)
{
    if (!gl_window_wanted()) return;
#ifndef _WIN32
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        gl_window_drop(SDL_GetError());
        return;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
    if (gl_env_on("PS3RECOMP_FULLSCREEN")) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    s_gl.window_closed = 0;
    s_gl.window = SDL_CreateWindow(title && title[0] ? title : "ps3recomp",
                                   SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                   (int)s_gl.width, (int)s_gl.height, flags);
    if (!s_gl.window) { gl_window_drop(SDL_GetError()); return; }
    s_gl.ctx = SDL_GL_CreateContext(s_gl.window);
    if (!s_gl.ctx) { gl_window_drop(SDL_GetError()); return; }
    if (SDL_GL_MakeCurrent(s_gl.window, s_gl.ctx) != 0) { gl_window_drop(SDL_GetError()); return; }
    if (gl_load_entry_points()) { gl_window_drop("GL entry points missing"); return; }
    s_gl.windowed = 1;
    s_gl.fullscreen = gl_env_on("PS3RECOMP_FULLSCREEN");
    {
        const char* pm = getenv("RSX_VK_PRESENT_MODE");
        int interval = 0;
        const char* mode = "mailbox";
        if (pm && (pm[0] == 'i' || pm[0] == 'I')) { interval = 0; mode = "immediate"; }
        else if (pm && (pm[0] == 'f' || pm[0] == 'F')) { interval = 1; mode = "fifo"; }
        else if (!pm || !pm[0]) mode = "default";
        const char* ov = getenv("PS3RECOMP_GL_SWAP_INTERVAL");
        if (ov && *ov) interval = atoi(ov);
        const int ok = SDL_GL_SetSwapInterval(interval) == 0;
        s_gl.swap_interval = interval;
        GL_LOG("present: mode=%s swap_interval=%d applied=%d\n", mode, interval, ok);
    }
    return;
#endif

#ifdef _WIN32

    WNDCLASSEXA wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    /* CS_OWNDC: RTSS/Afterburner sizes its OpenGL OSD from this window's DC.
     * Without it the overlay window can extend past the client area. */
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = gl_wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "ps3recomp_opengl";
    RegisterClassExA(&wc);

    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    RECT wr = { 0, 0, (LONG)s_gl.width, (LONG)s_gl.height };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    s_gl.window_closed = 0;
    s_gl.window = CreateWindowExA(0, "ps3recomp_opengl",
                                  title && title[0] ? title : "ps3recomp",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                  CW_USEDEFAULT, CW_USEDEFAULT,
                                  wr.right - wr.left, wr.bottom - wr.top,
                                  NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!s_gl.window) {
        char why[128];
        snprintf(why, sizeof why, "CreateWindowEx failed (error %lu)", GetLastError());
        gl_window_drop(why);
        return;
    }
    s_gl.hdc = GetDC(s_gl.window);
    if (!s_gl.hdc) { gl_window_drop("GetDC failed"); return; }

    /* Bootstrap: legacy pixel format + temp context, THEN load ARB procs.
     * Calling wglChoosePixelFormatARB before a current context is a null deref. */
    PIXELFORMATDESCRIPTOR pfd;
    memset(&pfd, 0, sizeof pfd);
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    const int legacy_fmt = ChoosePixelFormat(s_gl.hdc, &pfd);
    if (!legacy_fmt || !SetPixelFormat(s_gl.hdc, legacy_fmt, &pfd)) {
        gl_window_drop("legacy ChoosePixelFormat/SetPixelFormat failed");
        return;
    }
    HGLRC tmp = wglCreateContext(s_gl.hdc);
    if (!tmp || !wglMakeCurrent(s_gl.hdc, tmp)) {
        if (tmp) wglDeleteContext(tmp);
        gl_window_drop("temporary WGL context failed");
        return;
    }
    if (gl_load_entry_points()) {
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(tmp);
        gl_window_drop("GL entry points missing");
        return;
    }
    /* Prefer an ARB pixel format when available (same DC; SetPixelFormat once
     * only — Windows forbids changing it, so we keep the legacy format). */
    /* Highest core context this GPU actually creates. The shader translator
     * then emits that GLSL version, so a 4.3 part never sees #version 450. */
    static const int kVersions[][2] = {
        {4, 6}, {4, 5}, {4, 4}, {4, 3}, {4, 2}, {4, 1}, {3, 3}
    };
    s_gl.ctx = NULL;
    for (int vi = 0; vi < (int)(sizeof kVersions / sizeof kVersions[0]) && !s_gl.ctx; vi++) {
        const int ctx_attribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, kVersions[vi][0],
            WGL_CONTEXT_MINOR_VERSION_ARB, kVersions[vi][1],
            WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0
        };
        s_gl.ctx = pwglCreateContextAttribsARB(s_gl.hdc, 0, ctx_attribs);
    }
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(tmp);
    if (!s_gl.ctx || !wglMakeCurrent(s_gl.hdc, s_gl.ctx)) {
        if (s_gl.ctx) { wglDeleteContext(s_gl.ctx); s_gl.ctx = NULL; }
        gl_window_drop("OpenGL Core context failed (tried 4.6 down to 3.3)");
        return;
    }
    /* Reload entry points against the final core context (ICD may differ). */
    if (gl_load_entry_points()) {
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(s_gl.ctx);
        s_gl.ctx = NULL;
        gl_window_drop("GL entry points missing on core context");
        return;
    }
    s_gl.windowed = 1;
    if (gl_env_on("PS3RECOMP_FULLSCREEN")) {
        s_gl.fullscreen = 1;
        SetWindowLongPtrA(s_gl.window, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(s_gl.window, HWND_TOP, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                     GetSystemMetrics(SM_CYSCREEN), SWP_FRAMECHANGED);
    }
    /* WGL has no mailbox queue. FIFO waits in SwapBuffers; mailbox and
     * immediate stay at interval 0 so they do not stack on the shared
     * 59.94 Hz frame clock. PS3RECOMP_GL_SWAP_INTERVAL overrides. */
    {
        typedef BOOL (WINAPI *PFN_wglSwapIntervalEXT)(int);
        PFN_wglSwapIntervalEXT swap = pwglGetProcAddress
            ? (PFN_wglSwapIntervalEXT)pwglGetProcAddress("wglSwapIntervalEXT") : NULL;
        const char* pm = getenv("RSX_VK_PRESENT_MODE");
        int interval = 0;
        const char* mode = "mailbox";
        if (pm && (pm[0] == 'i' || pm[0] == 'I')) { interval = 0; mode = "immediate"; }
        else if (pm && (pm[0] == 'f' || pm[0] == 'F')) { interval = 1; mode = "fifo"; }
        else if (!pm || !pm[0]) mode = "default";
        const char* ov = getenv("PS3RECOMP_GL_SWAP_INTERVAL");
        if (ov && *ov) interval = atoi(ov);
        const int ok = (swap && swap(interval)) ? 1 : 0;
        s_gl.swap_interval = interval;
        GL_LOG("present: mode=%s swap_interval=%d applied=%d\n", mode, interval, ok);
    }
#endif
}

static void gl_log_caps(void)
{
    fprintf(stderr, "Graphics backend requested: OpenGL\n");
    {
        const char* ver = (const char*)glGetString(GL_VERSION);
        fprintf(stderr, "Graphics backend initialized: OpenGL Core (%s)\n",
                ver ? ver : "unknown");
    }
    const char* vendor   = (const char*)glGetString(GL_VENDOR);
    const char* renderer = (const char*)glGetString(GL_RENDERER);
    const char* version  = (const char*)glGetString(GL_VERSION);
    const char* glsl     = (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION);
    GLint max_tex = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
    s_gl.max_tex_size = (u32)max_tex;
    fprintf(stderr, "  GL_VENDOR=%s\n  GL_RENDERER=%s\n  GL_VERSION=%s\n  GLSL=%s\n"
                    "  MAX_TEXTURE_SIZE=%d\n",
            vendor ? vendor : "?", renderer ? renderer : "?", version ? version : "?",
            glsl ? glsl : "?", max_tex);
    /* #version 450 is illegal on a 4.3 context. Intel HD 5500 reports
     * "4.30" and rejects every guest shader, so the present stays white. */
    {
        int gmaj = 4, gmin = 50;
        if (glsl) sscanf(glsl, "%d.%d", &gmaj, &gmin);
        if (gmin < 10) gmin *= 10;
        const int packed = gmaj * 100 + gmin;
        /* Never emit a #version newer than this device. 4.5 and above stay
         * on 450, which is what the known-good desktop path compiles. */
        unsigned target = 450u;
        if (packed < 450) target = (packed >= 400) ? (unsigned)packed : 330u;
        rsx_hlsl_set_glsl_version(target);
        fprintf(stderr, "  GLSL target=#version %u\n", target);
    }

    s_gl.s3tc_ok = 0;
    s_gl.aniso_ok = 0;
    s_gl.depth_bounds_ok = 0;
    s_gl.aniso_hw_max = 1.0f;

    GLint next = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &next);
    for (GLint i = 0; i < next; i++) {
        const char* e = (const char*)glGetStringi(GL_EXTENSIONS, (GLuint)i);
        if (!e) continue;
        if (strstr(e, "texture_compression_s3tc")) s_gl.s3tc_ok = 1;
        if (strstr(e, "texture_filter_anisotropic")) s_gl.aniso_ok = 1;
        if (strstr(e, "depth_bounds")) s_gl.depth_bounds_ok = 1;
    }
    /* Guest GLSL is OpenGL clip-space. A full UPPER_LEFT clip_control pass
     * fought the present path on this title; keep classic GL origin and flip
     * once at window present instead. */
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    fprintf(stderr, "  extensions used: s3tc=%d aniso=%d depth_bounds=%d texture_view=%d\n",
            s_gl.s3tc_ok, s_gl.aniso_ok, s_gl.depth_bounds_ok, pglTextureView ? 1 : 0);

    if (s_gl.aniso_ok) {
        GLfloat am = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &am);
        s_gl.aniso_hw_max = am;
        fprintf(stderr, "  max anisotropy=%.0f\n", (double)am);
    }

    const char* an = getenv("PS3RECOMP_GL_ANISO");
    if (!an || !an[0]) an = getenv("PS3RECOMP_VK_ANISO");
    s_gl.aniso_req = 0;
    s_gl.aniso_applied = 1.0f;
    if (an && *an && strcmp(an, "auto") != 0 && strcmp(an, "0") != 0) {
        if (strcmp(an, "off") == 0 || strcmp(an, "1") == 0)
            s_gl.aniso_req = 1;
        else {
            int req = atoi(an);
            if (req >= 2) {
                if (req > 16) req = 16;
                s_gl.aniso_req = req;
                s_gl.aniso_applied = (float)req;
                if (s_gl.aniso_applied > s_gl.aniso_hw_max) s_gl.aniso_applied = s_gl.aniso_hw_max;
                if (!s_gl.aniso_ok) s_gl.aniso_applied = 1.0f;
            }
        }
    }
    if (s_gl.aniso_req >= 2)
        GL_LOG("anisotropic filtering: mode=forced requested=%dx applied=%.0fx (hw_supported=%d hw_max=%.0fx)\n",
               s_gl.aniso_req, s_gl.aniso_applied, s_gl.aniso_ok, s_gl.aniso_hw_max);
    else if (s_gl.aniso_req == 1)
        GL_LOG("anisotropic filtering: mode=off applied=1x (hw_supported=%d hw_max=%.0fx)\n",
               s_gl.aniso_ok, s_gl.aniso_hw_max);
    else
        GL_LOG("anisotropic filtering: mode=auto (game default, hw_supported=%d hw_max=%.0fx)\n",
               s_gl.aniso_ok, s_gl.aniso_hw_max);

    {
        GLint cap = 1;
        glGetIntegerv(GL_MAX_SAMPLES, &cap);
        if (cap < 1) cap = 1;
        s_gl.msaa_cap = (int)cap;
        s_gl.msaa_samples = 1;
        s_gl.msaa_req = 0;
        s_gl.msaa_auto = 0;
        const char* me = getenv("PS3RECOMP_GL_MSAA");
        if (!me || !me[0]) me = getenv("PS3RECOMP_VK_MSAA");
        if (me && *me) {
            if (!strcmp(me, "auto") || !strcmp(me, "AUTO"))
                s_gl.msaa_auto = 1;
            else if (strcmp(me, "0") && strcmp(me, "off") && strcmp(me, "disabled") && strcmp(me, "none")) {
                int req = atoi(me);
                if (req >= 2) {
                    if (req != 2 && req != 4 && req != 8)
                        req = (req >= 8) ? 8 : (req >= 4) ? 4 : 2;
                    s_gl.msaa_req = req;
                    int applied = 1;
                    for (int s = req; s >= 2; s >>= 1)
                        if (s <= s_gl.msaa_cap) { applied = s; break; }
                    s_gl.msaa_samples = applied;
                    if (applied != req)
                        GL_LOG("anti-aliasing: WARNING requested MSAA %dx unsupported (max_samples=%d), fallback %dx\n",
                               req, s_gl.msaa_cap, applied);
                }
            }
        }
        GL_LOG("anti-aliasing: mode=%s applied=%dx (max_samples=%d)\n",
               s_gl.msaa_auto ? "auto(native)" : (s_gl.msaa_req >= 2 ? "msaa" : "disabled"),
               s_gl.msaa_samples, s_gl.msaa_cap);
    }
    {
        const char* sq = getenv("PS3RECOMP_GL_SHADER_QUALITY");
        if (!sq || !sq[0]) sq = getenv("PS3RECOMP_VK_SHADER_QUALITY");
        s_gl.shader_quality = 0;
        if (sq && *sq) {
            if (!strcmp(sq, "low") || !strcmp(sq, "1")) s_gl.shader_quality = 1;
            else if (!strcmp(sq, "high") || !strcmp(sq, "2")) s_gl.shader_quality = 2;
            else if (!strcmp(sq, "ultra") || !strcmp(sq, "3")) s_gl.shader_quality = 3;
        }
        GL_LOG("shader quality: %s (mip/LOD on samplers; sample shading stays on Vulkan)\n",
               s_gl.shader_quality == 1 ? "low" : s_gl.shader_quality == 2 ? "high" :
               s_gl.shader_quality == 3 ? "ultra" : "auto");
    }
    {
        const char* of = getenv("PS3RECOMP_VK_OUTPUT_FILTER");
        s_gl.output_nearest = (of && (of[0] == 'n' || of[0] == 'N')) ? 1 : 0;
        const char* ar = getenv("PS3RECOMP_ASPECT_RATIO");
        s_gl.aspect_mode = 0;
        if (ar && strstr(ar, "4:3")) s_gl.aspect_mode = 1;
        else if (ar && strstr(ar, "16:9")) s_gl.aspect_mode = 2;
        else if (ar && (ar[0] == 's' || ar[0] == 'S')) s_gl.aspect_mode = 3;
        GL_LOG("output: filter=%s aspect=%s\n",
               s_gl.output_nearest ? "nearest" : "linear",
               s_gl.aspect_mode == 1 ? "4:3" : s_gl.aspect_mode == 2 ? "16:9" :
               s_gl.aspect_mode == 3 ? "stretch" : "auto");
    }
    gl_log_errors("init caps");
}

/* CPU wait for GPU completion. Only the engine's submit_and_wait uses this.
 * A draw, upload or clear does not: the next command in this context already
 * happens after it, and glTexSubImage2D / glBufferData copy their source
 * before they return. */
static void gl_cpu_finish(u32 reason)
{
    static int stats = -1;
    static unsigned n;
    static double ms;
#ifdef _WIN32
    LARGE_INTEGER freq, t0, t1;
#else
    struct timespec t0, t1;
#endif
    if (stats < 0) {
        const char* e = getenv("PS3RECOMP_GL_SYNC_STATS");
        stats = (e && e[0] == '1') ? 1 : 0;
    }
#ifdef _WIN32
    if (stats) QueryPerformanceCounter(&t0);
#else
    if (stats) clock_gettime(CLOCK_MONOTONIC, &t0);
#endif
    glFinish();
    n++;
    if (!stats) return;
    double last_ms = 0.0;
#ifdef _WIN32
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t1);
    if (freq.QuadPart)
        last_ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
#else
    clock_gettime(CLOCK_MONOTONIC, &t1);
    last_ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
#endif
    ms += last_ms;
    if (last_ms >= 8.0)
        GL_LOG("sync finish slow %.2f ms reason=%u n=%u\n", last_ms, reason, n);
    if ((n % 120u) == 0u)
        GL_LOG("sync finish_n=%u cpu_ms=%.2f last_reason=%u\n", n, ms, reason);
}

static int gl_format(rsx_be_format f, GLenum* internal, GLenum* format, GLenum* type, u32* bpp, u32* block)
{
    *block = 0;
    switch (f) {
    case RSX_BE_FMT_R8:
        *internal = GL_R8; *format = GL_RED; *type = GL_UNSIGNED_BYTE; *bpp = 1; return 0;
    case RSX_BE_FMT_R8G8:
        *internal = GL_RG8; *format = GL_RG; *type = GL_UNSIGNED_BYTE; *bpp = 2; return 0;
    case RSX_BE_FMT_R8G8B8A8:
        *internal = GL_RGBA8; *format = GL_RGBA; *type = GL_UNSIGNED_BYTE; *bpp = 4; return 0;
    case RSX_BE_FMT_R16:
        *internal = GL_R16; *format = GL_RED; *type = GL_UNSIGNED_SHORT; *bpp = 2; return 0;
    case RSX_BE_FMT_R16G16:
        *internal = GL_RG16; *format = GL_RG; *type = GL_UNSIGNED_SHORT; *bpp = 4; return 0;
    case RSX_BE_FMT_R16G16F:
        *internal = GL_RG16F; *format = GL_RG; *type = GL_HALF_FLOAT; *bpp = 4; return 0;
    case RSX_BE_FMT_R16G16B16A16F:
        *internal = GL_RGBA16F; *format = GL_RGBA; *type = GL_HALF_FLOAT; *bpp = 8; return 0;
    case RSX_BE_FMT_R32F:
        *internal = GL_R32F; *format = GL_RED; *type = GL_FLOAT; *bpp = 4; return 0;
    case RSX_BE_FMT_R32G32B32A32F:
        *internal = GL_RGBA32F; *format = GL_RGBA; *type = GL_FLOAT; *bpp = 16; return 0;
    case RSX_BE_FMT_BC1:
        if (!s_gl.s3tc_ok) return -1;
        *internal = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT; *format = GL_RGBA; *type = GL_UNSIGNED_BYTE;
        *bpp = 8; *block = 8; return 0;
    case RSX_BE_FMT_BC2:
        if (!s_gl.s3tc_ok) return -1;
        *internal = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT; *format = GL_RGBA; *type = GL_UNSIGNED_BYTE;
        *bpp = 16; *block = 16; return 0;
    case RSX_BE_FMT_BC3:
        if (!s_gl.s3tc_ok) return -1;
        *internal = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT; *format = GL_RGBA; *type = GL_UNSIGNED_BYTE;
        *bpp = 16; *block = 16; return 0;
    default:
        return -1;
    }
}

static int gl_rt_index(GLenum internal)
{
    switch (internal) {
    case GL_RGBA8:        return 0;
    case GL_RGBA16F:      return 1;
    case GL_R32F:         return 2;
    case GL_RGBA32F:      return 3;
    default:              return -1;
    }
}

static u32 gl_max_dim(void) { return s_gl.max_tex_size ? s_gl.max_tex_size : 4096u; }

static u32 gl_eng_alloc(void)
{
    static u32 cursor;
    for (u32 step = 0; step < GL_ENG_MAX_OBJ - 1; step++) {
        const u32 i = 1 + (cursor + step) % (GL_ENG_MAX_OBJ - 1);
        if (s_eobj[i].kind == GL_ENG_FREE) {
            cursor = i % (GL_ENG_MAX_OBJ - 1);
            return i;
        }
    }
    GL_LOG("engine: object table full (%d)\n", GL_ENG_MAX_OBJ);
    return 0;
}

static gl_eng_obj* gl_eng_get(u32 handle, int kind)
{
    if (!handle || handle >= GL_ENG_MAX_OBJ) return NULL;
    gl_eng_obj* o = &s_eobj[handle];
    return o->kind == kind ? o : NULL;
}

static GLenum gl_gcm_blend_factor(u32 f)
{
    switch (f) {
    case 0x0000: return GL_ZERO;
    case 0x0001: return GL_ONE;
    case 0x0300: return GL_SRC_COLOR;
    case 0x0301: return GL_ONE_MINUS_SRC_COLOR;
    case 0x0302: return GL_SRC_ALPHA;
    case 0x0303: return GL_ONE_MINUS_SRC_ALPHA;
    case 0x0304: return GL_DST_ALPHA;
    case 0x0305: return GL_ONE_MINUS_DST_ALPHA;
    case 0x0306: return GL_DST_COLOR;
    case 0x0307: return GL_ONE_MINUS_DST_COLOR;
    case 0x0308: return GL_SRC_ALPHA_SATURATE;
    case 0x8001: return GL_CONSTANT_COLOR;
    case 0x8002: return GL_ONE_MINUS_CONSTANT_COLOR;
    case 0x8003: return GL_CONSTANT_ALPHA;
    case 0x8004: return GL_ONE_MINUS_CONSTANT_ALPHA;
    default:     return GL_ONE;
    }
}
static GLenum gl_gcm_blend_eq(u32 e)
{
    switch (e) {
    case 0x8007: return GL_MIN;
    case 0x8008: return GL_MAX;
    case 0x800A: return GL_FUNC_SUBTRACT;
    case 0x800B: return GL_FUNC_REVERSE_SUBTRACT;
    default:     return GL_FUNC_ADD;
    }
}
static GLenum gl_gcm_compare(u32 f)
{
    return (f >= 0x0200u && f <= 0x0206u) ? (GLenum)(f - 0x0200u + GL_NEVER) : GL_ALWAYS;
}
static GLenum gl_gcm_stencil_op(u32 op)
{
    switch (op) {
    case 0x0000: return GL_ZERO;
    case 0x1E01: return GL_REPLACE;
    case 0x1E02: return GL_INCR;
    case 0x1E03: return GL_DECR;
    case 0x150A: return GL_INVERT;
    case 0x8507: return GL_INCR_WRAP;
    case 0x8508: return GL_DECR_WRAP;
    default:     return GL_KEEP;
    }
}
/* Same NV4097 address table as the Vulkan backend: 1 wrap, 2 mirror,
 * 4 border, everything else (3 clamp-to-edge, 5 clamp, 6..8 mirror-once,
 * unset) clamps to the edge. The previous default of GL_REPEAT tiled
 * title-screen backgrounds that Vulkan clamps. */
static GLenum gl_gcm_wrap(u32 w, u8 border)
{
    switch (w & 0xFu) {
    case 1: return GL_REPEAT;
    case 2: return GL_MIRRORED_REPEAT;
    case 4: return border == 3u ? GL_CLAMP_TO_EDGE : GL_CLAMP_TO_BORDER;
    default: return GL_CLAMP_TO_EDGE;
    }
}

static GLenum gl_remap_swizzle(u8 sel)
{
    switch (sel) {
    case 0: return GL_RED;
    case 1: return GL_GREEN;
    case 2: return GL_BLUE;
    case 3: return GL_ALPHA;
    case RSX_REMAP_ONE: return GL_ONE;
    default: return GL_ZERO;
    }
}

static void gl_apply_swizzle(GLenum target, GLuint tex, u32 remap, u32 rsx_fmt)
{
    u8 sel[4];
    rsx_texture_component_remap(remap, rsx_fmt & 0x9Fu, sel);
    glBindTexture(target, tex);
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_R, (GLint)gl_remap_swizzle(sel[1]));
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_G, (GLint)gl_remap_swizzle(sel[2]));
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_B, (GLint)gl_remap_swizzle(sel[3]));
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_A, (GLint)gl_remap_swizzle(sel[0]));
}

static void gl_del_tex(GLuint* t)
{
    if (t && *t) { glDeleteTextures(1, t); *t = 0; }
}

static void gl_drop_fbcache(void)
{
    for (u32 i = 0; i < s_fbc_count; i++)
        if (s_fbc[i].fb) glDeleteFramebuffers(1, &s_fbc[i].fb);
    s_fbc_count = 0;
}

static void gl_drop_samplers(void);
static u32 gl_read_tex_center_rgb(GLuint tex, u32 w, u32 h);

static u32 gl_eng_cube_units(const char* ps_hlsl)
{
    u32 mask = 0;
    char decl[40];
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
        snprintf(decl, sizeof decl, "TextureCube rsx_tex%u ", u);
        if (strstr(ps_hlsl, decl)) mask |= 1u << u;
    }
    return mask;
}

static double gl_now_ms(void)
{
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return freq.QuadPart ? (double)now.QuadPart * 1000.0 / (double)freq.QuadPart : 0.0;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
#endif
}

static int gl_prof_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("PS3RECOMP_GL_SYNC_STATS");
        on = (e && e[0] == '1') ? 1 : 0;
    }
    return on;
}

static int gl_compile_stage(GLenum type, const char* src, GLuint* out)
{
    const double t0 = gl_prof_on() ? gl_now_ms() : 0.0;
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (gl_prof_on()) {
        const double dt = gl_now_ms() - t0;
        if (dt >= 2.0)
            GL_LOG("shader compile %s %.2f ms ok=%d\n",
                   type == GL_VERTEX_SHADER ? "VS" : "FS", dt, ok);
    }
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetShaderInfoLog(sh, (GLsizei)sizeof log, &n, log);
        GL_LOG("shader compile (%s): %s\n",
               type == GL_VERTEX_SHADER ? "VS" : "FS", log);
        if (src) {
            const char* dump = getenv("PS3RECOMP_GL_DUMP_GLSL");
            if (dump && dump[0] && dump[0] != '0') {
                FILE* f = fopen(dump, "wb");
                if (f) { fputs(src, f); fclose(f); GL_LOG("dumped GLSL to %s\n", dump); }
            } else {
                /* Always print a short head so failures are diagnosable. */
                char head[512];
                snprintf(head, sizeof head, "%.480s", src);
                GL_LOG("GLSL head:\n%s\n", head);
            }
        }
        glDeleteShader(sh);
        gl_log_errors("compile");
        return -1;
    }
    *out = sh;
    return 0;
}

static int gl_link_program(GLuint vs, GLuint fs, GLuint* prog)
{
    while (glGetError() != GL_NO_ERROR) {}
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    const double t0 = gl_prof_on() ? gl_now_ms() : 0.0;
    glLinkProgram(p);
    if (gl_prof_on()) {
        const double dt = gl_now_ms() - t0;
        if (dt >= 2.0)
            GL_LOG("program link %.2f ms\n", dt);
    }
    GLint ok = 0, log_len = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glGetProgramiv(p, GL_INFO_LOG_LENGTH, &log_len);
    if (!ok) {
        char log[4096];
        GLsizei n = 0;
        glGetProgramInfoLog(p, (GLsizei)sizeof log, &n, log);
        GL_LOG("program link (log_len=%d): %s\n", log_len, n > 0 ? log : "(empty)");
        GLint vs_ok = 0, fs_ok = 0;
        glGetShaderiv(vs, GL_COMPILE_STATUS, &vs_ok);
        glGetShaderiv(fs, GL_COMPILE_STATUS, &fs_ok);
        GL_LOG("  attached VS compile=%d FS compile=%d\n", vs_ok, fs_ok);
        glDeleteProgram(p);
        gl_log_errors("link");
        return -1;
    }
    *prog = p;
    return 0;
}

static void gl_bind_ubo_blocks(GLuint prog)
{
    GLuint vp = glGetUniformBlockIndex(prog, "VPConst");
    if (vp == GL_INVALID_INDEX) vp = glGetUniformBlockIndex(prog, "UniformBuffer");
    if (vp != GL_INVALID_INDEX) glUniformBlockBinding(prog, vp, 0);
    GLuint ps = glGetUniformBlockIndex(prog, "PSConstants");
    if (ps == GL_INVALID_INDEX) ps = glGetUniformBlockIndex(prog, "PSConst");
    if (ps != GL_INVALID_INDEX) glUniformBlockBinding(prog, ps, 1);
}

static void gl_cache_tex_locs(gl_eng_pipe* P)
{
    char name[40];
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
        snprintf(name, sizeof name, "rsx_tex[%u]", u);
        P->tex_loc[u] = glGetUniformLocation(P->prog, name);
        if (P->tex_loc[u] < 0) {
            snprintf(name, sizeof name, "rsx_tex%u", u);
            P->tex_loc[u] = glGetUniformLocation(P->prog, name);
        }
        if (P->tex_loc[u] < 0) {
            snprintf(name, sizeof name, "u_tex%u", u);
            P->tex_loc[u] = glGetUniformLocation(P->prog, name);
        }
        snprintf(name, sizeof name, "rsx_samp[%u]", u);
        P->samp_loc[u] = glGetUniformLocation(P->prog, name);
        if (P->samp_loc[u] < 0) {
            snprintf(name, sizeof name, "rsx_samp%u", u);
            P->samp_loc[u] = glGetUniformLocation(P->prog, name);
        }
    }
}

#ifndef _WIN32
#define GL_ASYNC_MAX_WORKERS 4

typedef struct {
    int inited;
    int stop;
    int shader_async_on;
    u32 worker_count;
    pthread_t threads[GL_ASYNC_MAX_WORKERS];
    SDL_GLContext ctx[GL_ASYNC_MAX_WORKERS];
    pthread_mutex_t mu;
    pthread_cond_t cv_job;
    pthread_cond_t cv_done;
    u32 queue[GL_ENG_MAX_PIPE];
    u32 q_head, q_tail, q_count;
    u32 in_flight;
    u64 queued, completed, failed, skipped_draws, worker_compile_us;
} gl_async_shader_state;

static gl_async_shader_state s_glas;

static int gl_eng_pipeline_build(gl_eng_pipe* P, const char* vs_hlsl, const char* ps_hlsl)
{
    char* vs_glsl = (char*)malloc(GL_GLSL_BYTES);
    char* ps_glsl = (char*)malloc(GL_GLSL_BYTES);
    char log[1024];
    if (!vs_glsl || !ps_glsl) { free(vs_glsl); free(ps_glsl); return -1; }
    if (rsx_hlsl_to_glsl(vs_hlsl, RSX_SHADER_STAGE_VERTEX, vs_glsl, GL_GLSL_BYTES, log, sizeof log) ||
        rsx_hlsl_to_glsl(ps_hlsl, RSX_SHADER_STAGE_FRAGMENT, ps_glsl, GL_GLSL_BYTES, log, sizeof log)) {
        GL_LOG("engine: GLSL translation: %s\n", log);
        free(vs_glsl); free(ps_glsl);
        return -1;
    }
    GLuint vsh = 0, fsh = 0, prog = 0;
    if (gl_compile_stage(GL_VERTEX_SHADER, vs_glsl, &vsh) ||
        gl_compile_stage(GL_FRAGMENT_SHADER, ps_glsl, &fsh) ||
        gl_link_program(vsh, fsh, &prog)) {
        if (vsh) glDeleteShader(vsh);
        if (fsh) glDeleteShader(fsh);
        free(vs_glsl); free(ps_glsl);
        return -1;
    }
    free(vs_glsl); free(ps_glsl);
    glDeleteShader(vsh);
    glDeleteShader(fsh);
    gl_bind_ubo_blocks(prog);
    P->prog = prog;
    gl_cache_tex_locs(P);
    return 0;
}

static void* gl_async_shader_worker(void* arg)
{
    const u32 wid = (u32)(uintptr_t)arg;
    for (;;) {
        u32 slot = GL_ENG_MAX_PIPE;
        pthread_mutex_lock(&s_glas.mu);
        while (!s_glas.stop && s_glas.q_count == 0)
            pthread_cond_wait(&s_glas.cv_job, &s_glas.mu);
        if (s_glas.q_count > 0) {
            slot = s_glas.queue[s_glas.q_head];
            s_glas.q_head = (s_glas.q_head + 1u) % GL_ENG_MAX_PIPE;
            s_glas.q_count--;
        } else if (s_glas.stop) {
            pthread_mutex_unlock(&s_glas.mu);
            break;
        }
        pthread_mutex_unlock(&s_glas.mu);

        if (slot < GL_ENG_MAX_PIPE) {
            gl_eng_pipe* P = &s_epipe[slot];
            const uint64_t t0 = rsx_prep_now_us();
            int ok = 0;
            if (s_glas.ctx[wid] &&
                SDL_GL_MakeCurrent(s_gl.window, s_glas.ctx[wid]) == 0 &&
                P->async_vs_hlsl && P->async_ps_hlsl &&
                gl_eng_pipeline_build(P, P->async_vs_hlsl, P->async_ps_hlsl) == 0)
                ok = 1;
            SDL_GL_MakeCurrent(s_gl.window, NULL);
            free(P->async_vs_hlsl); P->async_vs_hlsl = NULL;
            free(P->async_ps_hlsl); P->async_ps_hlsl = NULL;
            __atomic_store_n(&P->async_state, ok ? 0 : 2, __ATOMIC_RELEASE);
            const uint64_t dt = rsx_prep_now_us() - t0;
            pthread_mutex_lock(&s_glas.mu);
            s_glas.worker_compile_us += dt;
            if (ok) s_glas.completed++; else s_glas.failed++;
            if (s_glas.in_flight > 0) s_glas.in_flight--;
            pthread_cond_broadcast(&s_glas.cv_done);
            const u64 done_now = s_glas.completed;
            const u64 skipped_now = s_glas.skipped_draws;
            pthread_mutex_unlock(&s_glas.mu);
            if (ok && (done_now == 1 || done_now == 8 || done_now == 24))
                GL_LOG("shader mode(async): compiled=%llu skipped_draws=%llu worker_ms=%.1f\n",
                       (unsigned long long)done_now, (unsigned long long)skipped_now, dt / 1000.0);
        }
    }
    return NULL;
}

static void gl_async_shader_init(void)
{
    if (!s_glas.shader_async_on || s_glas.inited || !s_gl.window || !s_gl.ctx) return;
    memset(&s_glas, 0, sizeof s_glas);
    s_glas.shader_async_on = 1;
    pthread_mutex_init(&s_glas.mu, NULL);
    pthread_cond_init(&s_glas.cv_job, NULL);
    pthread_cond_init(&s_glas.cv_done, NULL);
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    u32 nw = ncpu >= 8 ? 4u : (ncpu >= 4 ? 2u : 1u);
    if (nw > GL_ASYNC_MAX_WORKERS) nw = GL_ASYNC_MAX_WORKERS;
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    for (u32 i = 0; i < nw; i++) {
        SDL_GL_MakeCurrent(s_gl.window, s_gl.ctx);
        s_glas.ctx[i] = SDL_GL_CreateContext(s_gl.window);
        if (!s_glas.ctx[i]) break;
        if (pthread_create(&s_glas.threads[i], NULL, gl_async_shader_worker, (void*)(uintptr_t)i) != 0) {
            SDL_GL_DeleteContext(s_glas.ctx[i]);
            s_glas.ctx[i] = NULL;
            break;
        }
        s_glas.worker_count++;
    }
    SDL_GL_MakeCurrent(s_gl.window, s_gl.ctx);
    if (s_glas.worker_count == 0) {
        s_glas.shader_async_on = 0;
        GL_LOG("shader mode: failed to start OpenGL async workers; falling back to sync\n");
        return;
    }
    s_glas.inited = 1;
    GL_LOG("shader mode: async multi-threaded active (%u worker thread(s))\n", s_glas.worker_count);
}

static void gl_async_shader_wait_pipe(gl_eng_pipe* P)
{
    if (!s_glas.inited || !P) return;
    if (__atomic_load_n(&P->async_state, __ATOMIC_ACQUIRE) != 1) return;
    pthread_mutex_lock(&s_glas.mu);
    while (__atomic_load_n(&P->async_state, __ATOMIC_ACQUIRE) == 1)
        pthread_cond_wait(&s_glas.cv_done, &s_glas.mu);
    pthread_mutex_unlock(&s_glas.mu);
}

static void gl_async_shader_shutdown(void)
{
    if (!s_glas.inited) return;
    pthread_mutex_lock(&s_glas.mu);
    s_glas.stop = 1;
    pthread_cond_broadcast(&s_glas.cv_job);
    pthread_mutex_unlock(&s_glas.mu);
    for (u32 i = 0; i < s_glas.worker_count; i++)
        pthread_join(s_glas.threads[i], NULL);
    SDL_GL_MakeCurrent(s_gl.window, s_gl.ctx);
    for (u32 i = 0; i < s_glas.worker_count; i++) {
        if (s_glas.ctx[i]) SDL_GL_DeleteContext(s_glas.ctx[i]);
    }
    GL_LOG("shader mode summary: mode=async workers=%u queued=%llu completed=%llu failed=%llu skipped_draws=%llu worker_compile_ms=%.1f\n",
           s_glas.worker_count,
           (unsigned long long)s_glas.queued,
           (unsigned long long)s_glas.completed,
           (unsigned long long)s_glas.failed,
           (unsigned long long)s_glas.skipped_draws,
           (double)s_glas.worker_compile_us / 1000.0);
    pthread_mutex_destroy(&s_glas.mu);
    pthread_cond_destroy(&s_glas.cv_job);
    pthread_cond_destroy(&s_glas.cv_done);
    memset(&s_glas, 0, sizeof s_glas);
}

static int gl_shader_async_wanted(void)
{
    const char* sm = getenv("PS3RECOMP_GL_SHADER_MODE");
    if (!sm || !*sm) sm = getenv("PS3RECOMP_VK_SHADER_MODE");
    if (!sm || !*sm) return 1;
    if (!strcmp(sm, "sync") || !strcmp(sm, "0")) return 0;
    return 1;
}
#endif

static int gl_guest_ubo_init(void)
{
    if (!rsx_opengl_backend_guest_programs()) return 0;
    s_g.guest_on = 1;
    s_g.ps_off = (GL_VPCONST_BYTES + 255u) & ~255u;
    s_g.ubo_bytes = s_g.ps_off + (RSX_FP_MAX_INLINE_CONSTANTS + 1u) * 16u;
    glGenBuffers(1, &s_g.ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, s_g.ubo);
    glBufferData(GL_UNIFORM_BUFFER, s_g.ubo_bytes, NULL, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    return 0;
}

static u8* gl_eng_ucpu(void)
{
    if (!s_e2.ucpu && s_g.ubo_bytes)
        s_e2.ucpu = (u8*)calloc(1, s_g.ubo_bytes);
    return s_e2.ucpu;
}

static int gl_eng_init(void* user, u32 width, u32 height)
{
    (void)user; (void)width; (void)height;
    memset(s_eobj, 0, sizeof s_eobj);
    memset(&s_eng_bound, 0, sizeof s_eng_bound);
    glGenVertexArrays(1, &s_e2.vao);
    glGenBuffers(1, &s_e2.vbo);
    glGenBuffers(1, &s_e2.ibo);
    return 0;
}

static void gl_eng_pipe_release_all(void)
{
    for (u32 i = 0; i < GL_ENG_MAX_PIPE; i++) {
        if (!s_epipe[i].used) continue;
#ifndef _WIN32
        gl_async_shader_wait_pipe(&s_epipe[i]);
        free(s_epipe[i].async_vs_hlsl);
        free(s_epipe[i].async_ps_hlsl);
#endif
        if (s_epipe[i].prog) glDeleteProgram(s_epipe[i].prog);
        memset(&s_epipe[i], 0, sizeof s_epipe[i]);
    }
}

static void gl_eng_release_obj(void* user, u32 handle)
{
    (void)user;
    if (!handle || handle >= GL_ENG_MAX_OBJ || s_eobj[handle].kind == GL_ENG_FREE) return;
    if (s_eobj[handle].kind == GL_ENG_COLOR)
        for (u32 i = 1; i < GL_ENG_MAX_OBJ; i++)
            if (s_eobj[i].kind == GL_ENG_VIEW && s_eobj[i].surface == handle) {
                gl_del_tex(&s_eobj[i].tex);
                memset(&s_eobj[i], 0, sizeof s_eobj[i]);
            }
    if (s_eobj[handle].kind == GL_ENG_DEPTH && s_eobj[handle].depth_snap) {
        u32 snap = s_eobj[handle].depth_snap;
        s_eobj[handle].depth_snap = 0;
        if (gl_eng_get(snap, GL_ENG_TEXTURE)) gl_eng_release_obj(user, snap);
    }
    if (s_eobj[handle].kind == GL_ENG_COLOR || s_eobj[handle].kind == GL_ENG_DEPTH)
        gl_drop_fbcache();
    if (s_eobj[handle].msaa_src_fbo) glDeleteFramebuffers(1, &s_eobj[handle].msaa_src_fbo);
    if (s_eobj[handle].msaa_dst_fbo) glDeleteFramebuffers(1, &s_eobj[handle].msaa_dst_fbo);
    if (s_eobj[handle].msaa_rb) glDeleteRenderbuffers(1, &s_eobj[handle].msaa_rb);
    if (s_eobj[handle].kind == GL_ENG_VIEW) {
        if (pglTextureView) gl_del_tex(&s_eobj[handle].tex);
    } else
        gl_del_tex(&s_eobj[handle].tex);
    memset(&s_eobj[handle], 0, sizeof s_eobj[handle]);
}

static void gl_eng_shutdown(void* user)
{
    (void)user;
#ifndef _WIN32
    gl_async_shader_shutdown();
#endif
    gl_eng_pipe_release_all();
    gl_drop_fbcache();
    gl_drop_samplers();
    for (u32 i = 1; i < GL_ENG_MAX_OBJ; i++) gl_eng_release_obj(user, i);
    if (s_e2.vao) glDeleteVertexArrays(1, &s_e2.vao);
    if (s_e2.vbo) glDeleteBuffers(1, &s_e2.vbo);
    if (s_e2.ibo) glDeleteBuffers(1, &s_e2.ibo);
    gl_del_tex(&s_e2.scratch_depth);
    if (s_e2.scratch_msaa) { glDeleteRenderbuffers(1, &s_e2.scratch_msaa); s_e2.scratch_msaa = 0; }
    free(s_e2.ucpu);
    memset(&s_e2, 0, sizeof s_e2);
    if (s_g.ubo) glDeleteBuffers(1, &s_g.ubo);
    memset(&s_g, 0, sizeof s_g);
}

static void gl_eng_submit_and_wait(void* user, u32 reason)
{
    (void)user;
    const uint64_t t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    gl_cpu_finish(reason);
    if (t0) rsx_drain_prof_add(RSX_DPROF_WAIT, rsx_prep_now_us() - t0);
}

static u32 gl_eng_texture_create(void* user, rsx_be_format fmt, u32 w, u32 h,
                                 u32 mips, u32 faces, u32 remap, u32 rsx_fmt)
{
    (void)user;
    GLenum internal, format, type;
    u32 bpp, block;
    if (gl_format(fmt, &internal, &format, &type, &bpp, &block)) return 0;
    const int cube = (faces == 6);
    if ((faces != 1 && !cube) || (cube && w != h) || !w || !h || w > gl_max_dim() || h > gl_max_dim())
        return 0;
    if (!mips) mips = 1;
    const u32 hd = gl_eng_alloc();
    if (!hd) return 0;
    gl_eng_obj* o = &s_eobj[hd];
    glGenTextures(1, &o->tex);
    const GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    glBindTexture(target, o->tex);
    if (cube) {
        for (u32 f = 0; f < 6; f++)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, (GLint)internal, (GLsizei)w, (GLsizei)h,
                         0, format, type, NULL);
    } else {
        for (u32 m = 0; m < mips; m++)
            glTexImage2D(GL_TEXTURE_2D, (GLint)m, (GLint)internal,
                         (GLsizei)(w >> m ? w >> m : 1), (GLsizei)(h >> m ? h >> m : 1),
                         0, format, type, NULL);
    }
    /* Do not invent mip levels. Vulkan only samples levels the guest uploaded;
     * a GenerateMipmap of the still-empty base level left white/dither mips
     * that the title-screen sky (minified) actually displayed. */
    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 0);
    gl_apply_swizzle(target, o->tex, remap, rsx_fmt);
    o->kind = GL_ENG_TEXTURE;
    o->internal = internal; o->format = format; o->type = type;
    o->bpp = block ? 0 : bpp; o->block = block; o->w = w; o->h = h;
    o->cube = (u8)cube; o->mips = mips;
    return hd;
}

static void gl_upload_uncompressed_rows(GLenum face_target, GLint mip, GLsizei w, GLsizei rows,
                                       GLenum format, GLenum type, u32 bpp,
                                       const void* src, u32 row_bytes)
{
    const size_t tight = (size_t)w * (bpp ? bpp : 1u);
    if (row_bytes == tight) {
        glTexSubImage2D(face_target, mip, 0, 0, w, rows, format, type, src);
        return;
    }
    if (bpp && (row_bytes % bpp) == 0u) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)(row_bytes / bpp));
        glTexSubImage2D(face_target, mip, 0, 0, w, rows, format, type, src);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        return;
    }
    for (GLsizei y = 0; y < rows; y++)
        glTexSubImage2D(face_target, mip, 0, y, w, 1, format, type,
                        (const u8*)src + (size_t)y * row_bytes);
}

static void gl_eng_texture_upload(void* user, u32 texture, u32 face, u32 mip,
                                  u32 w, u32 h, const void* src, u32 row_bytes, u32 rows)
{
    (void)user;
    gl_eng_obj* o = gl_eng_get(texture, GL_ENG_TEXTURE);
    if (!o || !src || !row_bytes || !rows || face >= (o->cube ? 6u : 1u) || mip >= o->mips) return;
    const uint64_t t0 = rsx_prep_now_us();
    const GLenum target = o->cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    const GLenum face_target = o->cube ? (GLenum)(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face) : GL_TEXTURE_2D;
    size_t tight = o->block ? (size_t)((w + 3u) / 4u) * o->block : (size_t)w * o->bpp;
    if (tight > row_bytes) tight = row_bytes;
    glBindTexture(target, o->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (mip + 1u > o->mip_max_loaded) {
        o->mip_max_loaded = mip + 1u;
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, (GLint)mip);
    }
    if (o->block) {
        /* Guest pitch may pad each block-row; upload one block-row at a time. */
        if (row_bytes == tight) {
            glCompressedTexSubImage2D(face_target, (GLint)mip, 0, 0, (GLsizei)w, (GLsizei)h,
                                      o->internal, (GLsizei)(tight * rows), src);
        } else {
            for (u32 y = 0; y < rows; y++) {
                glCompressedTexSubImage2D(face_target, (GLint)mip, 0, (GLint)(y * 4u),
                                          (GLsizei)w, 4, o->internal, (GLsizei)tight,
                                          (const u8*)src + (size_t)y * row_bytes);
            }
        }
    } else {
        gl_upload_uncompressed_rows(face_target, (GLint)mip, (GLsizei)w, (GLsizei)rows,
                                    o->format, o->type, o->bpp, src, row_bytes);
    }
    {
        const uint64_t dt = rsx_prep_now_us() - t0;
        if (rsx_drain_prof_on()) rsx_drain_prof_add(RSX_DPROF_TEXUP, dt);
        if (dt >= 4000ull)
            GL_LOG("texture upload slow %.2f ms %ux%u mip=%u rows=%u pitch=%u\n",
                   dt / 1000.0, w, h, mip, rows, row_bytes);
    }
}

static void gl_eng_texture_release(void* user, u32 texture)
{
    gl_eng_release_obj(user, texture);
}

/* Host MSAA draws into a renderbuffer and resolves into the single-sample
 * texture the rest of the backend already samples, reads and presents.
 * samples==1 leaves that texture as the draw attachment. */
static void gl_msaa_disable(const char* why)
{
    if (s_gl.msaa_samples <= 1) return;
    GL_LOG("anti-aliasing: disabling MSAA (%s)\n", why ? why : "?");
    s_gl.msaa_samples = 1;
}

static int gl_msaa_alloc(gl_eng_obj* o, GLenum internal, int depth)
{
    GLenum att, st_src, st_dst;
    if (!o || s_gl.msaa_samples <= 1) return 0;
    while (glGetError() != GL_NO_ERROR) {}
    glGenRenderbuffers(1, &o->msaa_rb);
    glBindRenderbuffer(GL_RENDERBUFFER, o->msaa_rb);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, s_gl.msaa_samples, internal,
                                     (GLsizei)o->w, (GLsizei)o->h);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    if (!o->msaa_rb || glGetError() != GL_NO_ERROR) {
        gl_msaa_disable("renderbuffer storage failed");
        if (o->msaa_rb) glDeleteRenderbuffers(1, &o->msaa_rb);
        o->msaa_rb = 0;
        return -1;
    }
    att = depth ? GL_DEPTH_STENCIL_ATTACHMENT : GL_COLOR_ATTACHMENT0;
    glGenFramebuffers(1, &o->msaa_src_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, o->msaa_src_fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, att, GL_RENDERBUFFER, o->msaa_rb);
    if (!depth) glDrawBuffers(1, &att);
    st_src = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glGenFramebuffers(1, &o->msaa_dst_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, o->msaa_dst_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, att, GL_TEXTURE_2D, o->tex, 0);
    if (!depth) glDrawBuffers(1, &att);
    st_dst = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, s_cur_fbo);
    if (st_src != GL_FRAMEBUFFER_COMPLETE || st_dst != GL_FRAMEBUFFER_COMPLETE) {
        GL_LOG("anti-aliasing: resolve FBO incomplete src=0x%X dst=0x%X depth=%d\n",
               (unsigned)st_src, (unsigned)st_dst, depth);
        gl_msaa_disable("resolve framebuffer incomplete");
        if (o->msaa_src_fbo) glDeleteFramebuffers(1, &o->msaa_src_fbo);
        if (o->msaa_dst_fbo) glDeleteFramebuffers(1, &o->msaa_dst_fbo);
        if (o->msaa_rb) glDeleteRenderbuffers(1, &o->msaa_rb);
        o->msaa_src_fbo = o->msaa_dst_fbo = o->msaa_rb = 0;
        return -1;
    }
    return 0;
}

static void gl_msaa_resolve_color(gl_eng_obj* o)
{
    if (!o || !o->msaa_rb || !o->msaa_dirty || s_gl.msaa_samples <= 1) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, o->msaa_src_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, o->msaa_dst_fbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glBlitFramebuffer(0, 0, (GLint)o->w, (GLint)o->h, 0, 0, (GLint)o->w, (GLint)o->h,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    o->msaa_dirty = 0;
    s_gl.msaa_resolves++;
    glBindFramebuffer(GL_FRAMEBUFFER, s_cur_fbo);
}

static void gl_msaa_load_color(gl_eng_obj* o)
{
    if (!o || !o->msaa_rb || s_gl.msaa_samples <= 1) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, o->msaa_dst_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, o->msaa_src_fbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glBlitFramebuffer(0, 0, (GLint)o->w, (GLint)o->h, 0, 0, (GLint)o->w, (GLint)o->h,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    o->msaa_dirty = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, s_cur_fbo);
}

static void gl_msaa_resolve_depth(gl_eng_obj* o)
{
    if (!o || !o->msaa_rb || !o->msaa_dirty || s_gl.msaa_samples <= 1) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, o->msaa_src_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, o->msaa_dst_fbo);
    glBlitFramebuffer(0, 0, (GLint)o->w, (GLint)o->h, 0, 0, (GLint)o->w, (GLint)o->h,
                      GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
    o->msaa_dirty = 0;
    s_gl.msaa_resolves++;
    glBindFramebuffer(GL_FRAMEBUFFER, s_cur_fbo);
}

/* Colour/depth RTs have a single mip; default MIN_FILTER is mipmapped and
 * makes the texture incomplete → FBO incomplete → silent black draws. */
static void gl_rt_tex_params(GLenum target)
{
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static u32 gl_eng_color_target_create(void* user, rsx_be_format fmt, u32 w, u32 h,
                                    const void* seed, u32 seed_row_bytes)
{
    (void)user;
    GLenum internal, format, type;
    u32 bpp, block;
    if (gl_format(fmt, &internal, &format, &type, &bpp, &block) || gl_rt_index(internal) < 0 ||
        !w || !h || w > gl_max_dim() || h > gl_max_dim())
        return 0;
    const u32 hd = gl_eng_alloc();
    if (!hd) return 0;
    gl_eng_obj* o = &s_eobj[hd];
    glGenTextures(1, &o->tex);
    glBindTexture(GL_TEXTURE_2D, o->tex);
    /* Immutable storage so glTextureView (surface remap) is legal on GL 4.3+. */
    if (pglTexStorage2D) {
        pglTexStorage2D(GL_TEXTURE_2D, 1, internal, (GLsizei)w, (GLsizei)h);
        o->immutable = 1;
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, (GLsizei)w, (GLsizei)h, 0, format, type, NULL);
    }
    gl_rt_tex_params(GL_TEXTURE_2D);
    o->kind = GL_ENG_COLOR;
    o->internal = internal; o->format = format; o->type = type;
    o->bpp = bpp; o->w = w; o->h = h;
    gl_msaa_alloc(o, internal, 0);
    /* Opt-in diagnostic seed (PS3RECOMP_GL_RT_SEED=1): never-drawn present surfaces
     * show green instead of black. Off by default for normal gameplay. */
    if (getenv("PS3RECOMP_GL_RT_SEED") && getenv("PS3RECOMP_GL_RT_SEED")[0] == '1') {
        GLuint fbo = 0;
        glGenFramebuffers(1, &fbo);
        GLenum att = GL_COLOR_ATTACHMENT0;
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o->tex, 0);
        glDrawBuffers(1, &att);
        glClearColor(0.0f, 0.35f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
    }
    if (seed && seed_row_bytes) {
        glBindTexture(GL_TEXTURE_2D, o->tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl_upload_uncompressed_rows(GL_TEXTURE_2D, 0, (GLsizei)w, (GLsizei)h,
                                    GL_RGBA, GL_UNSIGNED_BYTE, 4u, seed, seed_row_bytes);
        gl_msaa_load_color(o);
    }
    return hd;
}

static void gl_eng_color_target_release(void* user, u32 surface)
{
    gl_eng_release_obj(user, surface);
}

static void gl_eng_color_target_write(void* user, u32 surface, u32 x, u32 y,
                                      u32 w, u32 h, const void* rows, u32 row_bytes)
{
    (void)user;
    gl_eng_obj* o = gl_eng_get(surface, GL_ENG_COLOR);
    if (!o || o->internal != GL_RGBA8 || !rows || !w || !h || x + w > o->w || y + h > o->h) return;
    gl_msaa_resolve_color(o);
    glBindTexture(GL_TEXTURE_2D, o->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (x == 0 && row_bytes == w * 4u) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)y, (GLsizei)w, (GLsizei)h,
                        GL_RGBA, GL_UNSIGNED_BYTE, rows);
    } else if ((row_bytes % 4u) == 0u) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)(row_bytes / 4u));
        glTexSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h,
                        GL_RGBA, GL_UNSIGNED_BYTE, rows);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    } else {
        for (u32 r = 0; r < h; r++)
            glTexSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)(y + r), (GLsizei)w, 1,
                            GL_RGBA, GL_UNSIGNED_BYTE, (const u8*)rows + (size_t)r * row_bytes);
    }
    gl_msaa_load_color(o);
}

static u32 gl_eng_surface_view(void* user, u32 surface, u32 remap, u32 rsx_format)
{
    (void)user;
    gl_eng_obj* t = gl_eng_get(surface, GL_ENG_COLOR);
    if (!t) return 0;
    for (u32 i = 1; i < GL_ENG_MAX_OBJ; i++)
        if (s_eobj[i].kind == GL_ENG_VIEW && s_eobj[i].surface == surface &&
            s_eobj[i].remap == remap && s_eobj[i].rsx_fmt == rsx_format)
            return i;
    const u32 hd = gl_eng_alloc();
    if (!hd) return 0;
    gl_eng_obj* o = &s_eobj[hd];
    o->kind = GL_ENG_VIEW;
    o->internal = t->internal; o->format = t->format; o->type = t->type;
    o->w = t->w; o->h = t->h;
    o->surface = surface; o->remap = remap; o->rsx_fmt = rsx_format;
    /* glTextureView(texture, target, origtexture, internalformat, ...).
     * An earlier bug swapped target/internalformat → incomplete views → black
     * display-buffer composites while offscreen RTs still looked fine.
     * TextureView also requires an immutable parent (glTexStorage2D). */
    if (pglTextureView && t->immutable) {
        GLuint view_tex = 0;
        glGenTextures(1, &view_tex);
        while (glGetError() != GL_NO_ERROR) {}
        pglTextureView(view_tex, GL_TEXTURE_2D, t->tex, t->internal, 0, 1, 0, 1);
        const GLenum err = glGetError();
        if (err != GL_NO_ERROR) {
            static u32 nfail;
            if (nfail < 8u) {
                GL_LOG("surface_view: glTextureView failed err=0x%X parent=%u %ux%u fmt=0x%X; aliasing\n",
                       (unsigned)err, t->tex, t->w, t->h, (unsigned)t->internal);
                nfail++;
            }
            gl_del_tex(&view_tex);
            o->tex = t->tex; /* do not swizzle the live colour attachment */
        } else {
            o->tex = view_tex;
            gl_apply_swizzle(GL_TEXTURE_2D, o->tex, remap, rsx_format);
        }
    } else {
        static int warned;
        if (!warned) {
            GL_LOG("engine: surface_view aliases parent (texStorage=%d textureView=%d)\n",
                   pglTexStorage2D ? 1 : 0, pglTextureView ? 1 : 0);
            warned = 1;
        }
        o->tex = t->tex;
    }
    return hd;
}

static u32 gl_eng_depth_target_create(void* user, u32 w, u32 h)
{
    (void)user;
    if (!w || !h || w > gl_max_dim() || h > gl_max_dim()) return 0;
    const u32 hd = gl_eng_alloc();
    if (!hd) return 0;
    gl_eng_obj* o = &s_eobj[hd];
    glGenTextures(1, &o->tex);
    glBindTexture(GL_TEXTURE_2D, o->tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8, (GLsizei)w, (GLsizei)h, 0,
                  GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, NULL);
    gl_rt_tex_params(GL_TEXTURE_2D);
    o->kind = GL_ENG_DEPTH;
    o->w = w; o->h = h;
    gl_msaa_alloc(o, GL_DEPTH32F_STENCIL8, 1);
    return hd;
}

static void gl_eng_depth_target_release(void* user, u32 depth)
{
    gl_eng_release_obj(user, depth);
}

static u32 gl_eng_depth_snapshot(void* user, u32 depth, u32 w, u32 h)
{
    (void)user;
    gl_eng_obj* z = gl_eng_get(depth, GL_ENG_DEPTH);
    if (!z || !w || !h) return 0;
    gl_msaa_resolve_depth(z);
    if (w > z->w) w = z->w;
    if (h > z->h) h = z->h;
    u32 snap = z->depth_snap;
    gl_eng_obj* t = gl_eng_get(snap, GL_ENG_TEXTURE);
    if (!t || t->w != w || t->h != h) {
        if (t) gl_eng_release_obj(user, snap);
        snap = gl_eng_texture_create(user, RSX_BE_FMT_R32F, w, h, 1, 1, 0xAAE4u, 0x85u);
        if (!snap) return 0;
        z = gl_eng_get(depth, GL_ENG_DEPTH);
        z->depth_snap = snap;
        t = gl_eng_get(snap, GL_ENG_TEXTURE);
    }
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, z->tex, 0);
    float* tmp = (float*)malloc((size_t)w * h * sizeof(float));
    if (tmp) {
        glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_DEPTH_COMPONENT, GL_FLOAT, tmp);
        glBindTexture(GL_TEXTURE_2D, t->tex);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)w, (GLsizei)h, GL_RED, GL_FLOAT, tmp);
        free(tmp);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return snap;
}

static int gl_eng_depth_readback(void* user, u32 depth, u32 x, u32 y, u32 w, u32 h,
                                 float* out, u32 out_pitch)
{
    (void)user;
    gl_eng_obj* z = gl_eng_get(depth, GL_ENG_DEPTH);
    if (!z || !out || !w || !h || x + w > z->w || y + h > z->h || out_pitch < w * 4u) return -1;
    gl_msaa_resolve_depth(z);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, z->tex, 0);
    for (u32 row = 0; row < h; row++)
        glReadPixels((GLint)(x), (GLint)(y + row), (GLsizei)w, 1, GL_DEPTH_COMPONENT, GL_FLOAT,
                     (u8*)out + (size_t)row * out_pitch);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return 0;
}

__attribute__((unused)) static int gl_eng_depth_target_write(void* user, u32 depth, u32 x, u32 y, u32 w, u32 h,
                                     const float* rows, u32 row_bytes)
{
    (void)user;
    gl_eng_obj* z = gl_eng_get(depth, GL_ENG_DEPTH);
    if (!z || !rows || !w || !h || x + w > z->w || y + h > z->h || row_bytes < w * 4u) return -1;
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, z->tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    (void)rows;
    glDeleteFramebuffers(1, &fbo);
    return -1; /* depth upload via glTexSubImage on depth not portable; stub fail */
}

static u32 gl_eng_color_snapshot(void* user, u32 surface)
{
    (void)user;
    gl_eng_obj* t = gl_eng_get(surface, GL_ENG_COLOR);
    if (!t) return 0;
    gl_msaa_resolve_color(t);
    const u32 hd = gl_eng_alloc();
    if (!hd) return 0;
    gl_eng_obj* o = &s_eobj[hd];
    glGenTextures(1, &o->tex);
    glBindTexture(GL_TEXTURE_2D, o->tex);
    if (pglTexStorage2D) {
        pglTexStorage2D(GL_TEXTURE_2D, 1, t->internal, (GLsizei)t->w, (GLsizei)t->h);
        o->immutable = 1;
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)t->internal, (GLsizei)t->w, (GLsizei)t->h, 0,
                      t->format, t->type, NULL);
    }
    gl_rt_tex_params(GL_TEXTURE_2D);
    GLuint rf = 0, wf = 0;
    glGenFramebuffers(1, &rf);
    glGenFramebuffers(1, &wf);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, rf);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, wf);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o->tex, 0);
    glBlitFramebuffer(0, 0, (GLint)t->w, (GLint)t->h, 0, 0, (GLint)t->w, (GLint)t->h,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &rf);
    glDeleteFramebuffers(1, &wf);
    o->kind = GL_ENG_COLOR; o->snapshot = 1;
    o->internal = t->internal; o->format = t->format; o->type = t->type;
    o->bpp = t->bpp; o->w = t->w; o->h = t->h;
    return hd;
}

__attribute__((unused)) static int gl_eng_tile_transition(void* user, u32 index,
                                    const CellGcmTileInfo* previous,
                                    const CellGcmTileInfo* next,
                                    u32 local_address, u32 local_size)
{
    (void)user;
    const char* enabled7 = getenv("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILES");
    const char* enabled10 = getenv("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE10");
    const char* enabled9 = getenv("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE9");
    const char* enabled5 = getenv("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE5");
    const char* enabled7b = getenv("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE7");
    if (index >= CELL_GCM_MAX_TILE_COUNT || !previous || !next) return 0;
    const int allow9 = (enabled9 && !strcmp(enabled9, "1")) ||
                       (enabled5 && !strcmp(enabled5, "1")) ||
                       (enabled7b && !strcmp(enabled7b, "1"));
    const int previous_mode7 = previous->bound && previous->format == 7 && !(previous->tile & 1u) &&
                               enabled7 && !strcmp(enabled7, "1");
    const int next_mode7 = next->bound && next->format == 7 && !(next->tile & 1u) &&
                           enabled7 && !strcmp(enabled7, "1");
    const int previous_mode10 = previous->bound && previous->format == 10 && !(previous->tile & 1u) &&
                                enabled10 && !strcmp(enabled10, "1");
    const int next_mode10 = next->bound && next->format == 10 && !(next->tile & 1u) &&
                            enabled10 && !strcmp(enabled10, "1");
    const int previous_mode9 = previous->bound && previous->format == 9 && !(previous->tile & 1u) && allow9;
    const int next_mode9 = next->bound && next->format == 9 && !(next->tile & 1u) && allow9;
    const int previous_linear = previous_mode7 || previous_mode10 || previous_mode9;
    const int next_linear = next_mode7 || next_mode10 || next_mode9;
    if ((previous->bound && !previous_linear) || (next->bound && !next_linear)) return 0;
    if (previous_linear && (!s_experimental_linear_tile_bound[index] ||
        memcmp(&s_experimental_linear_tiles[index], previous, sizeof *previous))) return 0;
    if (next_linear) {
        const u64 end = (u64)next->offset + next->size;
        const u64 guest_start = (u64)local_address + next->offset;
        const u64 guest_end = guest_start + next->size;
        extern u32 ppu_vm_size;
        const u32 resolved = cellGcmResolveLocated(1, next->offset);
        if (!next->size || !next->pitch || (next->pitch & 0xFFu) || next->pitch > next->size ||
            !local_size || end > local_size || guest_start > UINT32_MAX ||
            guest_end > (u64)UINT32_MAX + 1u ||
            (ppu_vm_size && guest_end > ppu_vm_size) || resolved != (u32)guest_start ||
            (ppu_vm_size && (u64)resolved + next->size > ppu_vm_size)) return 0;
    }
    gl_eng_submit_and_wait(NULL, 0);
    if (next_linear) {
        s_experimental_linear_tiles[index] = *next;
        s_experimental_linear_tile_bound[index] = 1;
    } else {
        memset(&s_experimental_linear_tiles[index], 0, sizeof s_experimental_linear_tiles[index]);
        s_experimental_linear_tile_bound[index] = 0;
    }
    const CellGcmTileInfo* shown = next_linear ? next : previous;
    fprintf(stderr, "[rsx-opengl-experiment] tile=%u transition=%s layout=linear-approx local=[0x%08llX,0x%08llX) pitch=0x%X comp=%u base=%u bank=%u\n",
            index, next_linear ? "bind" : "unbind",
            (unsigned long long)((u64)local_address + shown->offset),
            (unsigned long long)((u64)local_address + shown->offset + shown->size),
            shown->pitch, shown->format, shown->base, shown->bank);
    return 1;
}

static u32 gl_eng_pipeline_create(void* user, const char* vs_hlsl, const char* ps_hlsl,
                                  const rsx_be_render_state* rs,
                                  const rsx_vertex_layout_plan* layout,
                                  u32 vertex_stride, rsx_be_format rt_fmt, u32 rt_count)
{
    (void)user;
    if (!s_g.guest_on || !vs_hlsl || !ps_hlsl || !rs || !layout || !vertex_stride) return 0;
    const uint64_t pipe_t0 = rsx_prep_now_us();
    GLenum internal, format, type;
    u32 bpp, block;
    if (gl_format(rt_fmt, &internal, &format, &type, &bpp, &block) || gl_rt_index(internal) < 0) {
        if (!(s_e2.warned & 1u)) { GL_LOG("engine: colour format %d not supported\n", (int)rt_fmt); s_e2.warned |= 1u; }
        return 0;
    }
    if (!rt_count) rt_count = 1;
    u32 slot = GL_ENG_MAX_PIPE;
    for (u32 i = 0; i < GL_ENG_MAX_PIPE; i++) if (!s_epipe[i].used) { slot = i; break; }
    if (slot == GL_ENG_MAX_PIPE) return 0;

    gl_eng_pipe* P = &s_epipe[slot];
    memset(P, 0, sizeof *P);
    P->rs = *rs;
    P->nslots = layout->count;
    P->stride = vertex_stride;
    P->rt_count = rt_count;
    P->rt_internal = internal;
    P->cube_mask = gl_eng_cube_units(ps_hlsl);

#ifndef _WIN32
    if (s_glas.shader_async_on && s_glas.inited) {
        char* vs_dup = strdup(vs_hlsl);
        char* ps_dup = strdup(ps_hlsl);
        if (vs_dup && ps_dup) {
            P->async_vs_hlsl = vs_dup;
            P->async_ps_hlsl = ps_dup;
            P->used = 1;
            __atomic_store_n(&P->async_state, 1, __ATOMIC_RELEASE);
            pthread_mutex_lock(&s_glas.mu);
            if (s_glas.q_count < GL_ENG_MAX_PIPE) {
                s_glas.queue[s_glas.q_tail] = slot;
                s_glas.q_tail = (s_glas.q_tail + 1u) % GL_ENG_MAX_PIPE;
                s_glas.q_count++;
                s_glas.in_flight++;
                s_glas.queued++;
                pthread_cond_signal(&s_glas.cv_job);
                pthread_mutex_unlock(&s_glas.mu);
                const uint64_t dt = rsx_prep_now_us() - pipe_t0;
                if (rsx_drain_prof_on()) rsx_drain_prof_add(RSX_DPROF_CMD, dt);
                return slot + 1u;
            }
            pthread_mutex_unlock(&s_glas.mu);
            free(P->async_vs_hlsl); P->async_vs_hlsl = NULL;
            free(P->async_ps_hlsl); P->async_ps_hlsl = NULL;
            __atomic_store_n(&P->async_state, 0, __ATOMIC_RELEASE);
            P->used = 0;
        } else {
            free(vs_dup); free(ps_dup);
        }
    }
    if (gl_eng_pipeline_build(P, vs_hlsl, ps_hlsl)) {
        memset(P, 0, sizeof *P);
        return 0;
    }
#else
    char* vs_glsl = (char*)malloc(GL_GLSL_BYTES);
    char* ps_glsl = (char*)malloc(GL_GLSL_BYTES);
    if (!vs_glsl || !ps_glsl) { free(vs_glsl); free(ps_glsl); return 0; }
  if (rsx_hlsl_to_glsl(vs_hlsl, RSX_SHADER_STAGE_VERTEX, vs_glsl, GL_GLSL_BYTES, s_g.log, sizeof s_g.log) ||
        rsx_hlsl_to_glsl(ps_hlsl, RSX_SHADER_STAGE_FRAGMENT, ps_glsl, GL_GLSL_BYTES, s_g.log, sizeof s_g.log)) {
        GL_LOG("engine: GLSL translation: %s\n", s_g.log);
        free(vs_glsl); free(ps_glsl);
        gl_log_errors("pipeline translate");
        return 0;
    }
    GLuint vsh = 0, fsh = 0, prog = 0;
    if (gl_compile_stage(GL_VERTEX_SHADER, vs_glsl, &vsh) ||
        gl_compile_stage(GL_FRAGMENT_SHADER, ps_glsl, &fsh) ||
        gl_link_program(vsh, fsh, &prog)) {
        const char* dump = getenv("PS3RECOMP_GL_DUMP_GLSL");
        if (dump && dump[0] && dump[0] != '0') {
            char path[512];
            snprintf(path, sizeof path, "%s.vs", dump);
            FILE* f = fopen(path, "wb");
            if (f) { fputs(vs_glsl, f); fclose(f); }
            snprintf(path, sizeof path, "%s.fs", dump);
            f = fopen(path, "wb");
            if (f) { fputs(ps_glsl, f); fclose(f); }
            GL_LOG("dumped failing GLSL to %s.vs/.fs\n", dump);
        }
        if (vsh) glDeleteShader(vsh);
        if (fsh) glDeleteShader(fsh);
        free(vs_glsl); free(ps_glsl);
        return 0;
    }
    free(vs_glsl); free(ps_glsl);
    glDeleteShader(vsh);
    glDeleteShader(fsh);
    gl_bind_ubo_blocks(prog);
    P->prog = prog;
    gl_cache_tex_locs(P);
#endif
    P->used = 1;
    {
        const uint64_t dt = rsx_prep_now_us() - pipe_t0;
        if (rsx_drain_prof_on()) rsx_drain_prof_add(RSX_DPROF_CMD, dt);
        if (dt >= 4000ull)
            GL_LOG("pipeline create slow %.2f ms slot=%u\n", dt / 1000.0, slot + 1u);
    }
    return slot + 1u;
}

static void gl_eng_pipeline_release(void* user, u32 pipeline)
{
    (void)user;
    if (!pipeline || pipeline > GL_ENG_MAX_PIPE || !s_epipe[pipeline - 1].used) return;
    gl_eng_pipe* P = &s_epipe[pipeline - 1];
#ifndef _WIN32
    gl_async_shader_wait_pipe(P);
    free(P->async_vs_hlsl);
    free(P->async_ps_hlsl);
#endif
    if (P->prog) glDeleteProgram(P->prog);
    memset(P, 0, sizeof *P);
    if (s_e2.pipeline == pipeline) s_e2.pipeline = 0;
}

static GLuint gl_eng_scratch_depth(u32 w, u32 h)
{
    if (s_e2.scratch_depth && s_e2.scratch_w >= w && s_e2.scratch_h >= h)
        return s_e2.scratch_depth;
    gl_drop_fbcache();
    gl_del_tex(&s_e2.scratch_depth);
    glGenTextures(1, &s_e2.scratch_depth);
    glBindTexture(GL_TEXTURE_2D, s_e2.scratch_depth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8, (GLsizei)w, (GLsizei)h, 0,
                  GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, NULL);
    gl_rt_tex_params(GL_TEXTURE_2D);
    s_e2.scratch_w = w;
    s_e2.scratch_h = h;
    return s_e2.scratch_depth;
}

static GLuint gl_eng_scratch_msaa(u32 w, u32 h)
{
    if (s_e2.scratch_msaa && s_e2.scratch_msaa_w >= w && s_e2.scratch_msaa_h >= h)
        return s_e2.scratch_msaa;
    gl_drop_fbcache();
    if (s_e2.scratch_msaa) { glDeleteRenderbuffers(1, &s_e2.scratch_msaa); s_e2.scratch_msaa = 0; }
    glGenRenderbuffers(1, &s_e2.scratch_msaa);
    glBindRenderbuffer(GL_RENDERBUFFER, s_e2.scratch_msaa);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, s_gl.msaa_samples, GL_DEPTH32F_STENCIL8,
                                     (GLsizei)w, (GLsizei)h);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    s_e2.scratch_msaa_w = w;
    s_e2.scratch_msaa_h = h;
    return s_e2.scratch_msaa;
}

/* 1x: depth texture. MSAA: matching renderbuffer. `depth_attach` in the FBO
 * cache is whichever of those ids the draw will bind. */
static GLuint gl_eng_depth_attachment(gl_eng_obj* zo, u32 w, u32 h)
{
    if (s_gl.msaa_samples > 1) {
        if (zo && zo->msaa_rb && zo->w >= w && zo->h >= h) return zo->msaa_rb;
        return gl_eng_scratch_msaa(w, h);
    }
    if (zo && zo->w >= w && zo->h >= h) return zo->tex;
    return gl_eng_scratch_depth(w, h);
}

static GLuint gl_eng_fbo(const u32* rt, u32 n, GLuint depth_attach, u32 w, u32 h)
{
    u32 key[RSX_BE_MAX_COLOR_TARGETS + 1] = { 0 };
    for (u32 i = 0; i < n; i++) key[i] = rt[i];
    key[RSX_BE_MAX_COLOR_TARGETS] = depth_attach;
    for (u32 i = 0; i < s_fbc_count; i++)
        if (s_fbc[i].nrt == n && s_fbc[i].w == w && s_fbc[i].h == h &&
            !memcmp(s_fbc[i].key, key, sizeof key))
            return s_fbc[i].fb;
    if (s_fbc_count >= GL_ENG_FB_CACHE) gl_drop_fbcache();
    GLuint fb = 0;
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    GLenum bufs[RSX_BE_MAX_COLOR_TARGETS];
    const int msaa = s_gl.msaa_samples > 1;
    for (u32 i = 0; i < n; i++) {
        if (msaa) {
            if (!s_eobj[rt[i]].msaa_rb) {
                glBindFramebuffer(GL_FRAMEBUFFER, s_cur_fbo);
                glDeleteFramebuffers(1, &fb);
                return 0;
            }
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, (GLenum)(GL_COLOR_ATTACHMENT0 + i),
                                      GL_RENDERBUFFER, s_eobj[rt[i]].msaa_rb);
        } else {
            glFramebufferTexture2D(GL_FRAMEBUFFER, (GLenum)(GL_COLOR_ATTACHMENT0 + i),
                                   GL_TEXTURE_2D, s_eobj[rt[i]].tex, 0);
        }
        bufs[i] = (GLenum)(GL_COLOR_ATTACHMENT0 + i);
    }
    if (msaa)
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                  GL_RENDERBUFFER, depth_attach);
    else
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, depth_attach, 0);
    glDrawBuffers((GLsizei)n, bufs);
    {
        const GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE) {
            static u32 nwarn;
            if (nwarn < 8u) {
                GL_LOG("engine: FBO incomplete status=0x%X nrt=%u %ux%u depth_attach=%u msaa=%d\n",
                       (unsigned)st, n, w, h, (unsigned)depth_attach, msaa);
                nwarn++;
            }
            glBindFramebuffer(GL_FRAMEBUFFER, s_cur_fbo);
            glDeleteFramebuffers(1, &fb);
            return 0;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s_cur_fbo);
    memcpy(s_fbc[s_fbc_count].key, key, sizeof key);
    s_fbc[s_fbc_count].fb = fb;
    s_fbc[s_fbc_count].w = w;
    s_fbc[s_fbc_count].h = h;
    s_fbc[s_fbc_count].nrt = n;
    s_fbc_count++;
    return fb;
}

static void gl_apply_rs(const rsx_be_render_state* rs)
{
    if (rs->blend_enable) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(gl_gcm_blend_factor(rs->sf_rgb), gl_gcm_blend_factor(rs->df_rgb),
                            gl_gcm_blend_factor(rs->sf_a), gl_gcm_blend_factor(rs->df_a));
        glBlendEquationSeparate(gl_gcm_blend_eq(rs->eq_rgb), gl_gcm_blend_eq(rs->eq_a));
    } else glDisable(GL_BLEND);
    GLboolean cm[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
    if (!((rs->color_mask >> 16) & 0xFF)) cm[0] = GL_FALSE;
    if (!((rs->color_mask >> 8) & 0xFF)) cm[1] = GL_FALSE;
    if (!(rs->color_mask & 0xFF)) cm[2] = GL_FALSE;
    if (!((rs->color_mask >> 24) & 0xFF)) cm[3] = GL_FALSE;
    glColorMask(cm[0], cm[1], cm[2], cm[3]);
    if (rs->depth_test) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(gl_gcm_compare(rs->depth_func));
        glDepthMask(rs->depth_write ? GL_TRUE : GL_FALSE);
    } else glDisable(GL_DEPTH_TEST);
    if (rs->stencil_enable) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(gl_gcm_compare(rs->s_func), (GLint)(s_e2.stencil_ref & 0xFFu), rs->s_func_mask & 0xFFu);
        glStencilOp(gl_gcm_stencil_op(rs->s_fail), gl_gcm_stencil_op(rs->s_zfail),
                    gl_gcm_stencil_op(rs->s_zpass));
        glStencilMask(rs->s_write_mask & 0xFFu);
    } else glDisable(GL_STENCIL_TEST);
    if (rs->cull_enable) {
        glEnable(GL_CULL_FACE);
        glCullFace((rs->cull_face == 0x0404u || rs->cull_face == 0x0408u) ? GL_FRONT : GL_BACK);
    } else glDisable(GL_CULL_FACE);
    glFrontFace(rs->front_face == 0x0901u ? GL_CCW : GL_CW);
    if (s_e2.depth_bias[0] != 0.0f || s_e2.depth_bias[1] != 0.0f) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(s_e2.depth_bias[1], s_e2.depth_bias[0]);
    } else glDisable(GL_POLYGON_OFFSET_FILL);
    glBlendColor(s_e2.blend_color[0], s_e2.blend_color[1], s_e2.blend_color[2], s_e2.blend_color[3]);
    if (rs->depth_bounds_test && s_gl.depth_bounds_ok)
        glEnable(GL_DEPTH_BOUNDS_TEST_EXT);
    else if (s_gl.depth_bounds_ok)
        glDisable(GL_DEPTH_BOUNDS_TEST_EXT);
}

static GLenum gl_topology(rsx_topology t)
{
    switch (t) {
    case RSX_TOPOLOGY_POINTS: return GL_POINTS;
    case RSX_TOPOLOGY_LINES: return GL_LINES;
    case RSX_TOPOLOGY_LINE_STRIP: return GL_LINE_STRIP;
    case RSX_TOPOLOGY_TRIANGLE_STRIP: return GL_TRIANGLE_STRIP;
    default: return GL_TRIANGLES;
    }
}

static GLuint gl_eng_sample_tex(u32 handle)
{
    if (!handle || handle >= GL_ENG_MAX_OBJ) return 0;
    gl_eng_obj* o = &s_eobj[handle];
    /* The 1x texture is stale while draws accumulate in the multisample
     * buffer. Resolve once here, the same moment Vulkan ends the open render
     * pass before the image is sampled. A view shares the parent's storage. */
    if (o->kind == GL_ENG_VIEW) {
        gl_eng_obj* parent = gl_eng_get(o->surface, GL_ENG_COLOR);
        if (parent) gl_msaa_resolve_color(parent);
        return o->tex;
    }
    if (o->kind == GL_ENG_COLOR) {
        gl_msaa_resolve_color(o);
        return o->tex;
    }
    if (o->kind == GL_ENG_TEXTURE) return o->tex;
    return 0;
}

/* Separate-texture GLSL pairs texture unit U with sampler object on unit U. */
static GLuint s_gl_samplers[RSX_MAX_TEXTURES];
static int s_gl_samplers_ready;
static rsx_be_sampler_desc s_samp_applied[RSX_MAX_TEXTURES];
static u8 s_samp_applied_ok[RSX_MAX_TEXTURES];
static int s_samp_applied_quality = -1;
static int s_samp_applied_aniso = -1;

static int gl_present_diag_on(void)
{
    return s_gl.dump_path || gl_env_on("PS3RECOMP_GL_DRAW_DIAG") ||
           gl_env_on("PS3RECOMP_GL_PRESENT_DIAG");
}

static void gl_ensure_samplers(void)
{
    if (s_gl_samplers_ready || !pglGenSamplers) return;
    pglGenSamplers((GLsizei)RSX_MAX_TEXTURES, s_gl_samplers);
    s_gl_samplers_ready = 1;
}

static void gl_drop_samplers(void)
{
    if (!s_gl_samplers_ready || !pglDeleteSamplers) return;
    pglDeleteSamplers((GLsizei)RSX_MAX_TEXTURES, s_gl_samplers);
    memset(s_gl_samplers, 0, sizeof s_gl_samplers);
    memset(s_samp_applied_ok, 0, sizeof s_samp_applied_ok);
    s_samp_applied_quality = -1;
    s_samp_applied_aniso = -1;
    s_gl_samplers_ready = 0;
}

static void gl_bind_tex_unit(u32 unit, GLuint tex, GLenum target, const rsx_be_sampler_desc* d)
{
    glActiveTexture((GLenum)(GL_TEXTURE0 + unit));
    glBindTexture(target, tex);
    gl_ensure_samplers();
    const int sampler_cached = d && s_samp_applied_ok[unit] &&
        s_samp_applied_quality == s_gl.shader_quality &&
        s_samp_applied_aniso == s_gl.aniso_req &&
        memcmp(&s_samp_applied[unit], d, sizeof *d) == 0;
    if (!sampler_cached && d && s_gl_samplers[unit] && pglSamplerParameteri) {
        GLenum minf = d->min_linear ? GL_LINEAR : GL_NEAREST;
        float lod_bias = 0.0f;
        if (d->mip_present) {
            if (d->min_linear && d->mip_linear) minf = GL_LINEAR_MIPMAP_LINEAR;
            else if (d->min_linear)             minf = GL_LINEAR_MIPMAP_NEAREST;
            else if (d->mip_linear)             minf = GL_NEAREST_MIPMAP_LINEAR;
            else                                minf = GL_NEAREST_MIPMAP_NEAREST;
        }
        if (s_gl.shader_quality == 1 && d->mip_present) {
            if (minf == GL_LINEAR_MIPMAP_LINEAR) minf = GL_LINEAR_MIPMAP_NEAREST;
            else if (minf == GL_NEAREST_MIPMAP_LINEAR) minf = GL_NEAREST_MIPMAP_NEAREST;
            lod_bias = 0.5f;
        } else if ((s_gl.shader_quality == 2 || s_gl.shader_quality == 3) &&
                   d->mip_present && (d->min_linear || d->mag_linear)) {
            if (d->min_linear) minf = GL_LINEAR_MIPMAP_LINEAR;
            lod_bias = (s_gl.shader_quality == 3) ? -0.5f : -0.25f;
        }
        pglSamplerParameteri(s_gl_samplers[unit], GL_TEXTURE_MIN_FILTER, (GLint)minf);
        pglSamplerParameteri(s_gl_samplers[unit], GL_TEXTURE_MAG_FILTER,
                            d->mag_linear ? GL_LINEAR : GL_NEAREST);
        pglSamplerParameteri(s_gl_samplers[unit], GL_TEXTURE_WRAP_S, (GLint)gl_gcm_wrap(d->wrap_s, d->border));
        pglSamplerParameteri(s_gl_samplers[unit], GL_TEXTURE_WRAP_T, (GLint)gl_gcm_wrap(d->wrap_t, d->border));
        pglSamplerParameteri(s_gl_samplers[unit], GL_TEXTURE_WRAP_R, (GLint)gl_gcm_wrap(d->wrap_r, d->border));
        if (pglSamplerParameterf) {
            const float max_lod = d->mip_present ? d->max_lod : d->min_lod;
            pglSamplerParameterf(s_gl_samplers[unit], GL_TEXTURE_MIN_LOD, d->min_lod);
            pglSamplerParameterf(s_gl_samplers[unit], GL_TEXTURE_MAX_LOD, max_lod);
            pglSamplerParameterf(s_gl_samplers[unit], GL_TEXTURE_LOD_BIAS, lod_bias);
        }
        if (gl_gcm_wrap(d->wrap_s, d->border) == GL_CLAMP_TO_BORDER ||
            gl_gcm_wrap(d->wrap_t, d->border) == GL_CLAMP_TO_BORDER) {
            static int border_tried;
            if (!border_tried) {
                border_tried = 1;
                pglSamplerParameterfv = (PFNGLSAMPLERPARAMETERFVPROC)gl_get_proc("glSamplerParameterfv");
            }
            if (pglSamplerParameterfv) {
                float bc[4] = { 0, 0, 0, 0 };
                if (d->border == 1u) bc[3] = 1.0f;
                else if (d->border == 2u) { bc[0] = bc[1] = bc[2] = bc[3] = 1.0f; }
                pglSamplerParameterfv(s_gl_samplers[unit], GL_TEXTURE_BORDER_COLOR, bc);
            }
        }
        if (s_gl.aniso_ok && pglSamplerParameterf) {
            float an = 1.0f;
            if (s_gl.aniso_req >= 2 && (d->min_linear || d->mag_linear))
                an = s_gl.aniso_applied;
            else if (s_gl.aniso_req != 1 && d->max_aniso >= 2u)
                an = (float)d->max_aniso < s_gl.aniso_hw_max ? (float)d->max_aniso : s_gl.aniso_hw_max;
            pglSamplerParameterf(s_gl_samplers[unit], GL_TEXTURE_MAX_ANISOTROPY_EXT, an);
            if (an >= 2.0f) {
                s_gl.aniso_linear_binds++;
                if (s_gl.aniso_linear_binds == 1u)
                    GL_LOG("anisotropic filtering: first linear sampler %.0fx (req=%d game=%u)\n",
                           an, s_gl.aniso_req, (unsigned)d->max_aniso);
            }
        }
        s_samp_applied[unit] = *d;
        s_samp_applied_ok[unit] = 1;
        s_samp_applied_quality = s_gl.shader_quality;
        s_samp_applied_aniso = s_gl.aniso_req;
    }
    if (pglBindSampler && s_gl_samplers[unit])
        pglBindSampler(unit, s_gl_samplers[unit]);
}

static void gl_eng_bind_targets(void* user, const u32* surfaces, u32 count, u32 depth)
{
    (void)user;
    if (count > RSX_BE_MAX_COLOR_TARGETS) count = RSX_BE_MAX_COLOR_TARGETS;
    for (u32 i = 0; i < RSX_BE_MAX_COLOR_TARGETS; i++)
        s_eng_bound.rt[i] = (i < count && surfaces) ? surfaces[i] : 0;
    s_eng_bound.nrt = count;
    s_eng_bound.depth = depth;
}

static void gl_eng_bind_pipeline(void* user, u32 pipeline) { (void)user; s_e2.pipeline = pipeline; }

static void gl_eng_bind_vs_constants(void* user, const void* data, u32 bytes)
{
    (void)user;
    if (!data || !gl_eng_ucpu()) { s_e2.vs_bytes = 0; return; }
    if (bytes > GL_VPCONST_BYTES) bytes = GL_VPCONST_BYTES;
    memcpy(s_e2.ucpu, data, bytes);
    s_e2.vs_bytes = bytes;
}

static void gl_eng_bind_ps_constants(void* user, const void* data, u32 bytes)
{
    (void)user;
    if (!data || !gl_eng_ucpu()) { s_e2.ps_bytes = 0; return; }
    const u32 cap = s_g.ubo_bytes > s_g.ps_off ? s_g.ubo_bytes - s_g.ps_off : 0;
    if (bytes > cap) bytes = cap;
    memcpy(s_e2.ucpu + s_g.ps_off, data, bytes);
    s_e2.ps_bytes = bytes;
}

static void gl_eng_bind_textures(void* user, const u32* textures,
                                 const rsx_be_sampler_desc* samplers, u32 mask)
{
    (void)user;
    for (u32 u = 0; u < RSX_BE_MAX_TEXTURES; u++) {
        const int on = (mask >> u) & 1u;
        s_e2.tex[u] = on ? textures[u] : 0;
        if (on && samplers) s_e2.samp[u] = samplers[u];
    }
    s_e2.tex_mask = mask;
}

static void gl_eng_bind_vertex_textures(void* user, const u32* textures,
                                        const rsx_be_sampler_desc* samplers, u32 mask)
{
    (void)user; (void)textures; (void)samplers; (void)mask;
    if (mask && !(s_e2.warned & 8u)) { GL_LOG("engine: vertex textures not supported yet\n"); s_e2.warned |= 8u; }
}

static void gl_eng_set_viewport(void* user, float x, float y, float w, float h)
{
    (void)user;
    s_e2.vp[0] = x; s_e2.vp[1] = y; s_e2.vp[2] = w; s_e2.vp[3] = h; s_e2.have_vp = 1;
}
static void gl_eng_set_scissor(void* user, u32 x, u32 y, u32 w, u32 h)
{
    (void)user;
    s_e2.sc[0] = x; s_e2.sc[1] = y; s_e2.sc[2] = w; s_e2.sc[3] = h; s_e2.have_sc = 1;
}
static void gl_eng_set_stencil_ref(void* user, u32 ref) { (void)user; s_e2.stencil_ref = ref; }
static void gl_eng_set_blend_color(void* user, const float rgba[4])
{
    (void)user;
    memcpy(s_e2.blend_color, rgba, sizeof s_e2.blend_color);
}
static void gl_eng_set_depth_bounds(void* user, float minv, float maxv)
{
    (void)user;
    s_e2.depth_bounds[0] = minv;
    s_e2.depth_bounds[1] = maxv;
    if (s_gl.depth_bounds_ok && pglDepthBoundsEXT)
        pglDepthBoundsEXT(s_e2.depth_bounds[0], s_e2.depth_bounds[1]);
}
static void gl_eng_set_depth_bias(void* user, float slope, float units, u32 depth_bits)
{
    (void)user;
    s_e2.depth_bias[0] = depth_bits == 16u ? units * 256.0f : units;
    s_e2.depth_bias[1] = slope;
}

static void gl_eng_draw(void* user, rsx_topology topology, const void* vertices,
                        u32 vertex_count, u32 stride, const u32* indices, u32 index_count)
{
    (void)user;
    if (!s_e2.pipeline || !vertices || !vertex_count || !stride) return;
    gl_eng_pipe* P = &s_epipe[s_e2.pipeline - 1];
    if (!P->used || stride != P->stride) return;
#ifndef _WIN32
    {
        const int ast = __atomic_load_n(&P->async_state, __ATOMIC_ACQUIRE);
        if (ast != 0) {
            if (ast == 1) {
                pthread_mutex_lock(&s_glas.mu);
                s_glas.skipped_draws++;
                pthread_mutex_unlock(&s_glas.mu);
            }
            return;
        }
    }
#endif
    const uint64_t draw_t0 = (rsx_drain_prof_on() || !P->warmed) ? rsx_prep_now_us() : 0;
    const u32 n = s_eng_bound.nrt;
    if (n < 1 || n != P->rt_count) return;
    gl_eng_obj* rt0 = gl_eng_get(s_eng_bound.rt[0], GL_ENG_COLOR);
    if (!rt0 || rt0->internal != P->rt_internal) return;
    const u32 w = rt0->w, h = rt0->h;
    gl_eng_obj* zo = gl_eng_get(s_eng_bound.depth, GL_ENG_DEPTH);
    GLuint dtex = gl_eng_depth_attachment(zo, w, h);
    GLuint fb = gl_eng_fbo(s_eng_bound.rt, n, dtex, w, h);
    if (!fb) return;
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    s_cur_fbo = fb;
    const int prog_changed = s_bound_prog != P->prog;
    if (prog_changed) {
        glUseProgram(P->prog);
        s_bound_prog = P->prog;
    }
    gl_apply_rs(&P->rs);
    float vx = 0, vy = 0, vw = (float)w, vh = (float)h;
    if (s_e2.have_vp && s_e2.vp[2] > 0 && s_e2.vp[3] > 0) {
        vx = s_e2.vp[0]; vy = s_e2.vp[1]; vw = s_e2.vp[2]; vh = s_e2.vp[3];
    }
    const GLint ivp[4] = { (GLint)vx, (GLint)vy, (GLsizei)vw, (GLsizei)vh };
    if (memcmp(s_bound_vp, ivp, sizeof ivp) != 0) {
        glViewport(ivp[0], ivp[1], ivp[2], ivp[3]);
        memcpy(s_bound_vp, ivp, sizeof ivp);
    }
    u32 sx = 0, sy = 0, sw = w, sh = h;
    if (s_e2.have_sc) {
        sx = s_e2.sc[0] < w ? s_e2.sc[0] : w;
        sy = s_e2.sc[1] < h ? s_e2.sc[1] : h;
        u32 x1 = s_e2.sc[0] + s_e2.sc[2], y1 = s_e2.sc[1] + s_e2.sc[3];
        if (x1 > w) x1 = w;
        if (y1 > h) y1 = h;
        sw = x1 > sx ? x1 - sx : 0;
        sh = y1 > sy ? y1 - sy : 0;
    }
    const GLint isc[4] = { (GLint)sx, (GLint)sy, (GLsizei)sw, (GLsizei)sh };
    if (!s_bound_scissor) {
        glEnable(GL_SCISSOR_TEST);
        s_bound_scissor = 1;
    }
    if (memcmp(s_bound_sc, isc, sizeof isc) != 0) {
        glScissor(isc[0], isc[1], isc[2], isc[3]);
        memcpy(s_bound_sc, isc, sizeof isc);
    }
    const u32 vsb = s_e2.vs_bytes ? s_e2.vs_bytes : 16u;
    const u32 psb = s_e2.ps_bytes ? s_e2.ps_bytes : 16u;
    glBindBuffer(GL_UNIFORM_BUFFER, s_g.ubo);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, vsb, s_e2.ucpu);
    glBufferSubData(GL_UNIFORM_BUFFER, s_g.ps_off, psb, s_e2.ucpu + s_g.ps_off);
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, s_g.ubo, 0, vsb);
    glBindBufferRange(GL_UNIFORM_BUFFER, 1, s_g.ubo, s_g.ps_off, psb);
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
        const int shader_uses = P->tex_loc[u] >= 0 || P->samp_loc[u] >= 0;
        if (!shader_uses && !((s_e2.tex_mask >> u) & 1u)) continue;
        GLuint tex = 0;
        GLenum target = GL_TEXTURE_2D;
        if ((s_e2.tex_mask >> u) & 1u) {
            const u32 handle = s_e2.tex[u];
            tex = gl_eng_sample_tex(handle);
            if (handle && handle < GL_ENG_MAX_OBJ && s_eobj[handle].cube) target = GL_TEXTURE_CUBE_MAP;
        }
        if (!tex) {
            static GLuint dummy;
            if (!dummy) {
                dummy = gl_eng_texture_create(NULL, RSX_BE_FMT_R8G8B8A8, 1, 1, 1, 1, 0xAAE4u, 0x85u);
                const u8 z[4] = { 0, 0, 0, 0 };
                gl_eng_texture_upload(NULL, dummy, 0, 0, 1, 1, z, 4, 1);
                tex = gl_eng_sample_tex(dummy);
            } else tex = gl_eng_sample_tex(dummy);
            target = GL_TEXTURE_2D;
        }
        gl_bind_tex_unit(u, tex, target, &s_e2.samp[u]);
        /* Separate texture/sampler GLSL: both uniforms share texture unit u. */
        if (prog_changed) {
            if (P->tex_loc[u] >= 0) glUniform1i(P->tex_loc[u], (GLint)u);
            if (P->samp_loc[u] >= 0) glUniform1i(P->samp_loc[u], (GLint)u);
        }
    }
    glBindVertexArray(s_e2.vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_e2.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)vertex_count * stride), vertices, GL_STREAM_DRAW);
    if (s_attr_pipe != s_e2.pipeline || s_attr_nslots != P->nslots || s_attr_stride != stride) {
        for (u32 s = 0; s < P->nslots && s < GL_GUEST_ATTRS; s++) {
            glEnableVertexAttribArray(s);
            glVertexAttribPointer(s, 4, GL_FLOAT, GL_FALSE, (GLint)stride, (const void*)(uintptr_t)(s * 16u));
        }
        for (u32 s = P->nslots; s < s_attr_nslots && s < GL_GUEST_ATTRS; s++)
            glDisableVertexAttribArray(s);
        s_attr_pipe = s_e2.pipeline;
        s_attr_nslots = P->nslots;
        s_attr_stride = stride;
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indices && index_count ? s_e2.ibo : 0);
    if (indices && index_count) {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)index_count * 4u),
                     indices, GL_STREAM_DRAW);
        glDrawElements(gl_topology(topology), (GLsizei)index_count, GL_UNSIGNED_INT, NULL);
    } else
        glDrawArrays(gl_topology(topology), 0, (GLsizei)vertex_count);
    if (s_gl.msaa_samples > 1) {
        /* Leave the samples in the renderbuffer. A blit of the whole 1080p
         * 8x target after every draw was ~150 resolves/frame on Splash Hill
         * and saturated the GPU. Vulkan resolves when the render pass ends. */
        for (u32 i = 0; i < n; i++) {
            gl_eng_obj* c = gl_eng_get(s_eng_bound.rt[i], GL_ENG_COLOR);
            if (c) c->msaa_dirty = 1;
        }
        if (zo && zo->msaa_rb) zo->msaa_dirty = 1;
    }
    if (draw_t0) {
        const uint64_t dt = rsx_prep_now_us() - draw_t0;
        if (rsx_drain_prof_on()) rsx_drain_prof_add(RSX_DPROF_DRAW, dt);
        if (!P->warmed) {
            P->warmed = 1;
            if (dt >= 4000ull)
                GL_LOG("first draw slow %.2f ms pipeline=%u\n", dt / 1000.0, s_e2.pipeline);
        }
    }
    s_gl.guest_draws++;
    if (gl_env_on("PS3RECOMP_GL_DRAW_DIAG") &&
        (s_gl.guest_draws <= 8u || (s_gl.guest_draws % 2000u) == 0u)) {
        gl_msaa_resolve_color(rt0);
        const u32 c = gl_read_tex_center_rgb(rt0->tex, w, h);
        GL_LOG("draw #%u rt=%u %ux%u nrt=%u topo=%d verts=%u idx=%u center=0x%06X depth_test=%u\n",
               s_gl.guest_draws, s_eng_bound.rt[0], w, h, n, (int)topology,
               vertex_count, index_count, c & 0xFFFFFFu, P->rs.depth_test);
    }
}

static void gl_eng_clear_color(void* user, u32 surface, const float rgba[4])
{
    (void)user;
    s_gl.clear_argb = ((u32)(rgba[3] * 255.0f + 0.5f) << 24) |
                      ((u32)(rgba[0] * 255.0f + 0.5f) << 16) |
                      ((u32)(rgba[1] * 255.0f + 0.5f) << 8) |
                      (u32)(rgba[2] * 255.0f + 0.5f);
    gl_eng_obj* o = gl_eng_get(surface, GL_ENG_COLOR);
    if (!o) return;
    u32 rt0 = surface;
    GLuint fb = gl_eng_fbo(&rt0, 1, gl_eng_depth_attachment(NULL, o->w, o->h), o->w, o->h);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
    glClear(GL_COLOR_BUFFER_BIT);
    o->msaa_dirty = 1;
    gl_invalidate_draw_cache();
}

static void gl_eng_clear_depth_stencil(void* user, u32 depth, u32 flags,
                                       float depth_value, u8 stencil)
{
    (void)user;
    gl_eng_obj* o = gl_eng_get(depth, GL_ENG_DEPTH);
    if (!o) return;
    GLbitfield mask = 0;
    if (flags & RSX_BE_CLEAR_DEPTH) mask |= GL_DEPTH_BUFFER_BIT;
    if (flags & RSX_BE_CLEAR_STENCIL) mask |= GL_STENCIL_BUFFER_BIT;
    if (!mask) return;
    GLuint fb = 0;
    if (o->msaa_rb) {
        glBindFramebuffer(GL_FRAMEBUFFER, o->msaa_src_fbo);
        glDisable(GL_SCISSOR_TEST);
        glDepthMask(GL_TRUE);
        glStencilMask(0xFFu);
        glClearDepth(depth_value);
        glClearStencil(stencil);
        glClear(mask);
        o->msaa_dirty = 1;
        gl_invalidate_draw_cache();
        return;
    }
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, o->tex, 0);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glStencilMask(0xFFu);
    glClearDepth(depth_value);
    glClearStencil(stencil);
    glClear(mask);
    glDeleteFramebuffers(1, &fb);
    gl_invalidate_draw_cache();
}

static void gl_eng_clear_color_rect(void* user, u32 surface, const float rgba[4],
                                    u32 x, u32 y, u32 w, u32 h)
{
    (void)user;
    gl_eng_obj* o = gl_eng_get(surface, GL_ENG_COLOR);
    if (!o || !w || !h || x + w > o->w || y + h > o->h) return;
    u32 rt0 = surface;
    GLuint fb = gl_eng_fbo(&rt0, 1, gl_eng_depth_attachment(NULL, o->w, o->h), o->w, o->h);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_SCISSOR_TEST);
    glScissor((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h);
    glClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    o->msaa_dirty = 1;
    gl_invalidate_draw_cache();
}

static void gl_eng_clear_depth_stencil_rect(void* user, u32 depth, u32 flags,
                                            float depth_value, u8 stencil,
                                            u32 x, u32 y, u32 w, u32 h)
{
    (void)user;
    gl_eng_obj* o = gl_eng_get(depth, GL_ENG_DEPTH);
    if (!o || !w || !h || x + w > o->w || y + h > o->h) return;
    GLbitfield mask = 0;
    if (flags & RSX_BE_CLEAR_DEPTH) mask |= GL_DEPTH_BUFFER_BIT;
    if (flags & RSX_BE_CLEAR_STENCIL) mask |= GL_STENCIL_BUFFER_BIT;
    GLuint fb = 0;
    if (o->msaa_rb) {
        glBindFramebuffer(GL_FRAMEBUFFER, o->msaa_src_fbo);
        glDepthMask(GL_TRUE);
        glStencilMask(0xFFu);
        glEnable(GL_SCISSOR_TEST);
        glScissor((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h);
        glClearDepth(depth_value);
        glClearStencil(stencil);
        glClear(mask);
        glDisable(GL_SCISSOR_TEST);
        o->msaa_dirty = 1;
        gl_invalidate_draw_cache();
        return;
    }
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, o->tex, 0);
    glDepthMask(GL_TRUE);
    glStencilMask(0xFFu);
    glEnable(GL_SCISSOR_TEST);
    glScissor((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h);
    glClearDepth(depth_value);
    glClearStencil(stencil);
    glClear(mask);
    glDisable(GL_SCISSOR_TEST);
    glDeleteFramebuffers(1, &fb);
    gl_invalidate_draw_cache();
}

static gl_rect gl_window_fit(void)
{
    u32 dw = 0, dh = 0;
#ifdef _WIN32
    RECT r = { 0, 0, 0, 0 };
    if (s_gl.window) GetClientRect(s_gl.window, &r);
    dw = (u32)(r.right - r.left);
    dh = (u32)(r.bottom - r.top);
#else
    if (s_gl.window) {
        int cw = 0, ch = 0;
        SDL_GL_GetDrawableSize(s_gl.window, &cw, &ch);
        if (cw > 0) dw = (u32)cw;
        if (ch > 0) dh = (u32)ch;
    }
#endif
    gl_rect fit = { 0, 0, dw, dh };
    if (!dw || !dh) return fit;
    /* Called once per present, so a resized window is noticed here. */
    ultrawide_set_output((int)dw, (int)dh);
    const dl_rect f = ultrawide_present_rect((int)dw, (int)dh);
    fit.x = (u32)f.x; fit.y = (u32)f.y; fit.w = (u32)f.w; fit.h = (u32)f.h;
    return fit;
}

static GLenum gl_output_filter(void)
{
    return s_gl.output_nearest ? GL_NEAREST : GL_LINEAR;
}

static void gl_dump_ppm(const unsigned char* rgba)
{
    FILE* f = fopen(s_gl.dump_path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%u %u\n255\n", s_gl.width, s_gl.height);
    for (size_t i = 0; i < (size_t)s_gl.width * s_gl.height; i++)
        fwrite(rgba + i * 4, 1, 3, f);
    fclose(f);
}

static void gl_blit_to_display(GLuint src_tex, u32 sw, u32 sh)
{
    if (!s_gl.display_tex) return;
    GLuint rf = 0, wf = 0;
    glGenFramebuffers(1, &rf);
    glGenFramebuffers(1, &wf);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, rf);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, src_tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, wf);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_gl.display_tex, 0);
    glBlitFramebuffer(0, 0, (GLint)sw, (GLint)sh, 0, 0, (GLint)s_gl.width, (GLint)s_gl.height,
                      GL_COLOR_BUFFER_BIT, gl_output_filter());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &rf);
    glDeleteFramebuffers(1, &wf);
}

#include "perf_overlay_gl.h"

static GLuint s_trophy_prog, s_trophy_tex, s_trophy_vao, s_trophy_vbo;
static int s_trophy_gl_ready;

static GLuint gl_trophy_compile(GLenum type, const char* src)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) { glDeleteShader(sh); return 0; }
    return sh;
}

static void gl_trophy_overlay_draw(int cw, int ch, int fx, int fy, int fw, int fh)
{
    static unsigned char pixels[TROPHY_OVERLAY_W * TROPHY_OVERLAY_H * 4];
    int slide = 0;
    float alpha = 1.f;
    float x0, y0, x1, y1;
    float verts[16];
    int dw = TROPHY_OVERLAY_W, dh = TROPHY_OVERLAY_H;
    if (cw <= 0 || ch <= 0) return;
    if (!trophy_overlay_raster(pixels, TROPHY_OVERLAY_W, TROPHY_OVERLAY_H, &slide, &alpha))
        return;
    if (!s_trophy_gl_ready) {
        static const char* vs =
            "#version 330 core\n"
            "layout(location=0) in vec2 p; layout(location=1) in vec2 uv;\n"
            "out vec2 vuv; void main(){ vuv=uv; gl_Position=vec4(p,0,1); }\n";
        static const char* fs =
            "#version 330 core\n"
            "in vec2 vuv; uniform sampler2D tex; uniform float alpha;\n"
            "out vec4 c; void main(){ vec4 t=texture(tex,vuv); c=vec4(t.rgb, t.a*alpha); }\n";
        GLuint v = gl_trophy_compile(GL_VERTEX_SHADER, vs);
        GLuint f = gl_trophy_compile(GL_FRAGMENT_SHADER, fs);
        if (!v || !f) return;
        s_trophy_prog = glCreateProgram();
        glAttachShader(s_trophy_prog, v);
        glAttachShader(s_trophy_prog, f);
        glLinkProgram(s_trophy_prog);
        glDeleteShader(v); glDeleteShader(f);
        glGenTextures(1, &s_trophy_tex);
        glGenVertexArrays(1, &s_trophy_vao);
        glGenBuffers(1, &s_trophy_vbo);
        s_trophy_gl_ready = 1;
    }
    dw = (int)((float)fw * 0.38f);
    if (dw < 360) dw = 360;
    if (dw > 680) dw = 680;
    if (dw > fw - 24) dw = fw - 24;
    dh = (int)((float)dw * (float)TROPHY_OVERLAY_H / (float)TROPHY_OVERLAY_W);
    if (dh > fh - 24) {
        dh = fh - 24;
        dw = (int)((float)dh * (float)TROPHY_OVERLAY_W / (float)TROPHY_OVERLAY_H);
    }
    x0 = (float)(fx + fw - dw - 20 + slide);
    y0 = (float)(fy + 20);
    x1 = x0 + (float)dw;
    y1 = y0 + (float)dh;
    /* Window pixels to clip space; GL origin is bottom-left. */
    verts[0] = (x0 / cw) * 2.f - 1.f; verts[1] = 1.f - (y1 / ch) * 2.f; verts[2] = 0.f; verts[3] = 1.f;
    verts[4] = (x1 / cw) * 2.f - 1.f; verts[5] = 1.f - (y1 / ch) * 2.f; verts[6] = 1.f; verts[7] = 1.f;
    verts[8] = (x0 / cw) * 2.f - 1.f; verts[9] = 1.f - (y0 / ch) * 2.f; verts[10] = 0.f; verts[11] = 0.f;
    verts[12] = (x1 / cw) * 2.f - 1.f; verts[13] = 1.f - (y0 / ch) * 2.f; verts[14] = 1.f; verts[15] = 0.f;

    glBindTexture(GL_TEXTURE_2D, s_trophy_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TROPHY_OVERLAY_W, TROPHY_OVERLAY_H, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glBindVertexArray(s_trophy_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_trophy_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(s_trophy_prog);
    glUniform1i(glGetUniformLocation(s_trophy_prog, "tex"), 0);
    glUniform1f(glGetUniformLocation(s_trophy_prog, "alpha"), alpha);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glUseProgram(0);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

static void gl_present_window(void)
{
    if (!s_gl.windowed || !s_gl.ctx) return;
#ifdef _WIN32
    wglMakeCurrent(s_gl.hdc, s_gl.ctx);
#else
    SDL_GL_MakeCurrent(s_gl.window, s_gl.ctx);
#endif
    const gl_rect fit = gl_window_fit();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    int cw = 0, ch = 0;
#ifdef _WIN32
    RECT client;
    GetClientRect(s_gl.window, &client);
    cw = client.right - client.left;
    ch = client.bottom - client.top;
#else
    SDL_GL_GetDrawableSize(s_gl.window, &cw, &ch);
#endif
    if (cw > 0 && ch > 0) {
        /* RTSS reads GL_VIEWPORT at SwapBuffers. Leaving the last guest
         * render-target viewport (often 1920x1080) makes the OSD larger than
         * this window. Match the drawable, which is what Vulkan's swapchain does. */
        glViewport(0, 0, cw, ch);
        glDisable(GL_SCISSOR_TEST);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_gl.display_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_gl.display_tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    /* Guest image is top-left in logical space; classic GL FBO is bottom-up. */
    glBlitFramebuffer(0, 0, (GLint)s_gl.width, (GLint)s_gl.height,
                      (GLint)fit.x, (GLint)(fit.y + fit.h), (GLint)(fit.x + fit.w), (GLint)fit.y,
                      GL_COLOR_BUFFER_BIT, gl_output_filter());
    {
        static int hz_w, hz_h;
        static float hz;
        if (cw != hz_w || ch != hz_h) { hz_w = cw; hz_h = ch; hz = perf_overlay_window_hz(s_gl.window); }
        perf_overlay_gl_draw(cw, ch, (int)s_gl.width, (int)s_gl.height, hz);
    }
    gl_trophy_overlay_draw(cw, ch, fit.x, fit.y, fit.w, fit.h);
#ifdef _WIN32
    SwapBuffers(s_gl.hdc);
#else
    SDL_GL_SwapWindow(s_gl.window);
#endif
    perf_overlay_presented();
    gl_invalidate_draw_cache();
}

static void gl_readback_display_center(void)
{
    if (!s_gl.display_tex) return;
    const double t0 = gl_prof_on() ? gl_now_ms() : 0.0;
    unsigned char* px = NULL;
    if (gl_present_diag_on()) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, s_gl.display_fbo);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_gl.display_tex, 0);
        if (s_gl.dump_path) {
            /* Full-frame readback is only required when a dump was requested. */
            px = (unsigned char*)malloc((size_t)s_gl.width * s_gl.height * 4);
            if (!px) return;
            glReadPixels(0, 0, (GLsizei)s_gl.width, (GLsizei)s_gl.height, GL_RGBA, GL_UNSIGNED_BYTE, px);
            const size_t c = ((size_t)(s_gl.height / 2) * s_gl.width + s_gl.width / 2) * 4;
            s_gl.last_center = ((u32)px[c] << 16) | ((u32)px[c + 1] << 8) | (u32)px[c + 2];
        } else {
            unsigned char centre[4] = {0, 0, 0, 0};
            glReadPixels((GLint)(s_gl.width / 2u), (GLint)(s_gl.height / 2u), 1, 1,
                         GL_RGBA, GL_UNSIGNED_BYTE, centre);
            s_gl.last_center = ((u32)centre[0] << 16) | ((u32)centre[1] << 8) | (u32)centre[2];
        }
        s_gl.present_readback_count++;
    }
    s_gl.presented++;
    if (s_gl.dump_path && px) {
        const u32 every = s_gl.dump_every ? s_gl.dump_every : 1u;
        static u32 dumped_nonblack, dumped_splash;
        const u32 center = s_gl.last_center & 0xFFFFFFu;
        const int due = (s_gl.presented % every) == 0u && center != 0u;
        const int first_colour = center && !dumped_nonblack;
        /* Splash Hill sky/water (~0x1D2CA4): blue-dominant, low red/green. */
        const u32 cr = (center >> 16) & 0xFFu, cg = (center >> 8) & 0xFFu, cb = center & 0xFFu;
        const int splash = !dumped_splash && cb >= 0x80u && cb > cr + 0x40u && cb > cg + 0x40u &&
                           cr < 0x40u && cg < 0x50u;
        if (first_colour || splash) {
            char keep[1024];
            snprintf(keep, sizeof keep, "%s", s_gl.dump_path);
            size_t n = strlen(keep);
            if (n > 4 && keep[n - 4] == '.') keep[n - 4] = 0;
            strncat(keep, splash ? ".splash.ppm" : ".first_colour.ppm",
                    sizeof keep - strlen(keep) - 1);
            if (first_colour) dumped_nonblack = 1;
            if (splash) dumped_splash = 1;
            const char* prev = s_gl.dump_path;
            s_gl.dump_path = keep;
            gl_dump_ppm(px);
            s_gl.dump_path = prev;
            GL_LOG("dumped present artefact %s (center=0x%06X present=#%u)\n",
                   keep, center, s_gl.presented);
        }
        if (due || first_colour) gl_dump_ppm(px);
    }
    free(px);
    if (gl_prof_on()) {
        const double dt = gl_now_ms() - t0;
        if (dt >= 8.0)
            GL_LOG("present readback slow %.2f ms dump=%d\n", dt, s_gl.dump_path ? 1 : 0);
    }
    gl_present_window();
}

static u32 gl_read_tex_center_rgb(GLuint tex, u32 w, u32 h)
{
    if (!tex || !w || !h) return 0;
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    unsigned char px[4] = {0, 0, 0, 0};
    glReadPixels((GLint)(w / 2u), (GLint)(h / 2u), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return ((u32)px[0] << 16) | ((u32)px[1] << 8) | (u32)px[2];
}

static void gl_eng_present(void* user, u32 surface)
{
    (void)user;
    gl_eng_obj* o = gl_eng_get(surface, GL_ENG_COLOR);
    u32 src_center = 0;
    if (o) {
        gl_msaa_resolve_color(o);
        if (gl_present_diag_on())
            src_center = gl_read_tex_center_rgb(o->tex, o->w, o->h);
        gl_blit_to_display(o->tex, o->w, o->h);
    } else {
        static u32 nmiss;
        if (nmiss < 4u) {
            GL_LOG("present: missing colour surface handle=%u\n", surface);
            nmiss++;
        }
    }
    s_gl.last_guest_draws = s_gl.guest_draws;
    if (!s_gl.present_split) gl_readback_display_center();
    {
        static u32 saw_nonblack;
        const int interesting = ((s_gl.presented % 60u) == 1u) ||
                                (gl_present_diag_on() && src_center && !saw_nonblack) ||
                                (gl_present_diag_on() && s_gl.last_center && saw_nonblack < 2u);
        if (src_center) saw_nonblack = 1;
        if (s_gl.last_center && saw_nonblack) saw_nonblack = 2;
        if (interesting) {
            GL_LOG("present #%u surface=%u %ux%u fmt=0x%X draws=%u src_center=0x%06X disp_center=0x%06X msaa=%d resolves=%u aniso_binds=%u\n",
                   s_gl.presented, surface, o ? o->w : 0u, o ? o->h : 0u,
                   o ? (unsigned)o->internal : 0u, s_gl.last_guest_draws,
                   src_center & 0xFFFFFFu, s_gl.last_center & 0xFFFFFFu,
                   s_gl.msaa_samples, s_gl.msaa_resolves, s_gl.aniso_linear_binds);
        }
    }
    if (rsx_drain_prof_on()) rsx_drain_prof_frame();
}

static void gl_eng_readback(void* user, u32 surface, u32 x, u32 y, u32 w, u32 h,
                            void* out, u32 out_pitch)
{
    (void)user;
    gl_eng_obj* o = gl_eng_get(surface, GL_ENG_COLOR);
    if (!o || !out || !w || !h || x + w > o->w || y + h > o->h) return;
    gl_msaa_resolve_color(o);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o->tex, 0);
    for (u32 row = 0; row < h; row++)
        glReadPixels((GLint)x, (GLint)(y + row), (GLsizei)w, 1, o->format, o->type,
                     (u8*)out + (size_t)row * out_pitch);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

static const rsx_draw_backend s_gl_engine_backend = {
    .init                 = gl_eng_init,
    .shutdown             = gl_eng_shutdown,
    .submit_and_wait      = gl_eng_submit_and_wait,
    .texture_create       = gl_eng_texture_create,
    .texture_upload       = gl_eng_texture_upload,
    .texture_release      = gl_eng_texture_release,
    .color_target_create  = gl_eng_color_target_create,
    .color_target_release = gl_eng_color_target_release,
    .color_target_write   = gl_eng_color_target_write,
    .surface_view         = gl_eng_surface_view,
    .depth_target_create  = gl_eng_depth_target_create,
    .depth_target_release = gl_eng_depth_target_release,
    .depth_snapshot       = gl_eng_depth_snapshot,
    .color_snapshot       = gl_eng_color_snapshot,
    .pipeline_create      = gl_eng_pipeline_create,
    .pipeline_release     = gl_eng_pipeline_release,
    .bind_targets         = gl_eng_bind_targets,
    .bind_pipeline        = gl_eng_bind_pipeline,
    .bind_vs_constants    = gl_eng_bind_vs_constants,
    .bind_ps_constants    = gl_eng_bind_ps_constants,
    .bind_textures        = gl_eng_bind_textures,
    .bind_vertex_textures = gl_eng_bind_vertex_textures,
    .set_viewport         = gl_eng_set_viewport,
    .set_scissor          = gl_eng_set_scissor,
    .set_stencil_ref      = gl_eng_set_stencil_ref,
    .set_depth_bounds     = gl_eng_set_depth_bounds,
    .set_blend_color      = gl_eng_set_blend_color,
    .set_depth_bias       = gl_eng_set_depth_bias,
    .draw                 = gl_eng_draw,
    .clear_color          = gl_eng_clear_color,
    .clear_depth_stencil  = gl_eng_clear_depth_stencil,
    .clear_color_rect     = gl_eng_clear_color_rect,
    .clear_depth_stencil_rect = gl_eng_clear_depth_stencil_rect,
    .present              = gl_eng_present,
    .readback             = gl_eng_readback,
    .depth_readback       = gl_eng_depth_readback,
    .texture_upload_ordered = 1,
};

static int gl_init_display_target(void)
{
    glGenTextures(1, &s_gl.display_tex);
    glBindTexture(GL_TEXTURE_2D, s_gl.display_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)s_gl.width, (GLsizei)s_gl.height, 0,
                  GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    gl_rt_tex_params(GL_TEXTURE_2D);
    glGenFramebuffers(1, &s_gl.display_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_gl.display_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_gl.display_tex, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return 0;
}

/* The programs in the list are built before the guest starts, instead of in the
 * frame that first draws with them. */
static void gl_prep_run(void)
{
    if (!rsx_prep_enabled()) return;
    /* OpenGL has no device UUID: vendor, renderer and version name the driver. */
    uint64_t id[2] = { 1469598103934665603ull, 1099511628211ull };
    const GLenum names[3] = { GL_VENDOR, GL_RENDERER, GL_VERSION };
    for (int n = 0; n < 3; n++)
        for (const char* p = (const char*)glGetString(names[n]); p && *p; p++) {
            id[0] = (id[0] ^ (uint8_t)*p) * 1099511628211ull;
            id[1] = (id[1] + (uint8_t)*p) * 6364136223846793005ull;
        }
    rsx_prep_set_manifest("shaders-gl.bin");
    rsx_prep_set_gpu((const uint8_t*)id, 0, 0, 0, 0, (const char*)glGetString(GL_RENDERER));
    rsx_prep_expect_state((unsigned)sizeof(rsx_be_render_state),
                          (unsigned)sizeof(rsx_vertex_layout_plan));
    const uint64_t t0 = rsx_prep_now_us();
    const int n = rsx_prep_load();
    if (!rsx_prep_replay_enabled() || n <= 0) return;
    int built = 0;
    u32* handles = (u32*)calloc((size_t)n, sizeof *handles);
    if (!handles) return;
    for (int i = 0; i < n; i++) {
        RsxPrepReplay rec;
        if (!rsx_prep_replay_at((unsigned)i, &rec)) continue;
        if (rec.render_state_bytes != sizeof(rsx_be_render_state) ||
            rec.layout_bytes != sizeof(rsx_vertex_layout_plan)) continue;
        handles[i] = rsx_draw_engine_install_prepared(
            rec.key, rec.fp_hash, rec.fixed ? 1 : 0, (u16)rec.tex_used, rec.vs, rec.ps,
            (const rsx_vertex_layout_plan*)rec.layout, (const rsx_be_render_state*)rec.render_state,
            (rsx_be_format)rec.rt_fmt, rec.rt_count);
    }
    for (int i = 0; i < n; i++) {
        int ok = handles[i] != 0;
        if (ok) {   /* compiled on the worker threads */
            gl_eng_pipe* P = &s_epipe[handles[i] - 1u];
            gl_async_shader_wait_pipe(P);
            ok = __atomic_load_n(&P->async_state, __ATOMIC_ACQUIRE) == 0;
        }
        if (ok) { rsx_prep_bind_handle((unsigned)i, handles[i]); built++; }
        else rsx_prep_count_failure("replay-pipeline");
    }
    free(handles);
    fprintf(stderr, "[prep] done in %.2fs  OpenGL programs %d built, %d failed, %d recorded\n",
            (double)(rsx_prep_now_us() - t0) / 1e6, built, n - built, n);
    rsx_prep_flush();
}

int rsx_opengl_backend_init(u32 width, u32 height, const char* title)
{
    memset(&s_gl, 0, sizeof s_gl);
    memset(s_experimental_linear_tiles, 0, sizeof s_experimental_linear_tiles);
    memset(s_experimental_linear_tile_bound, 0, sizeof s_experimental_linear_tile_bound);
    if (!rsx_opengl_backend_guest_programs()) {
        GL_LOG("guest programs off or GLSL translator unavailable\n");
        return -1;
    }
    s_gl.width = width ? width : gl_env_u32("PS3RECOMP_GL_WIDTH", "PS3RECOMP_VK_WIDTH", 1280);
    s_gl.height = height ? height : gl_env_u32("PS3RECOMP_GL_HEIGHT", "PS3RECOMP_VK_HEIGHT", 720);
    s_gl.dump_path = getenv("PS3RECOMP_GL_DUMP");
    { const char* e = getenv("PS3RECOMP_GL_DUMP_EVERY");
      s_gl.dump_every = (e && atoi(e) > 0) ? (u32)atoi(e) : 1; }
    { const char* e = getenv("PS3RECOMP_GL_FPS");
      s_gl.fps_on = e && !strcmp(e, "1"); }
    gl_window_open(title);
    if (!s_gl.ctx) {
        GL_LOG("OpenGL needs a windowed context (set PS3RECOMP_GL_WINDOW=1)\n");
        return -1;
    }
#ifdef _WIN32
    wglMakeCurrent(s_gl.hdc, s_gl.ctx);
#else
    SDL_GL_MakeCurrent(s_gl.window, s_gl.ctx);
#endif
    gl_log_caps();
    /* The first call also tells the guest side what the output is; the frame
     * target then takes that aspect instead of being scaled up from 16:9. */
    gl_window_fit();
    s_gl.width = (u32)ultrawide_render_width((int)s_gl.height);
#ifndef _WIN32
    s_glas.shader_async_on = gl_shader_async_wanted();
    if (s_glas.shader_async_on) gl_async_shader_init();
    else GL_LOG("shader mode: sync\n");
#endif
    if (gl_init_display_target()) { rsx_opengl_backend_shutdown(); return -1; }
    if (gl_guest_ubo_init()) { rsx_opengl_backend_shutdown(); return -1; }
    rsx_draw_engine_set_backend(&s_gl_engine_backend);
    rsx_draw_engine_set_default(1);
    if (rsx_draw_engine_enabled() && rsx_draw_engine_init(s_gl.width, s_gl.height) == 0)
        s_gl.eng_active = 1;
    else {
        rsx_draw_engine_set_backend(NULL);
        rsx_opengl_backend_shutdown();
        return -1;
    }
    GL_LOG("register-file draw engine path, %ux%u\n", s_gl.width, s_gl.height);
    gl_prep_run();
    return 0;
}

void rsx_opengl_backend_shutdown(void)
{
    if (s_gl.eng_active) { rsx_draw_engine_shutdown(); s_gl.eng_active = 0; }
    rsx_draw_engine_set_backend(NULL);
    gl_eng_shutdown(NULL);
    gl_del_tex(&s_gl.display_tex);
    if (s_gl.display_fbo) glDeleteFramebuffers(1, &s_gl.display_fbo);
#ifdef _WIN32
    if (s_gl.ctx) { wglMakeCurrent(NULL, NULL); wglDeleteContext(s_gl.ctx); s_gl.ctx = NULL; }
    if (s_gl.hdc && s_gl.window) ReleaseDC(s_gl.window, s_gl.hdc);
    if (s_gl.window) DestroyWindow(s_gl.window);
#else
    if (s_gl.ctx) { SDL_GL_DeleteContext(s_gl.ctx); s_gl.ctx = NULL; }
    if (s_gl.window) { SDL_DestroyWindow(s_gl.window); s_gl.window = NULL; }
#endif
    perf_overlay_gl_reset();
    memset(&s_gl, 0, sizeof s_gl);
    gl_log_errors("shutdown");
}

int rsx_opengl_backend_pump_messages(void)
{
    if (!s_gl.windowed) return 0;
#ifdef _WIN32
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) return -1;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
#else
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) s_gl.window_closed = 1;
        if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE)
            s_gl.window_closed = 1;
        if (settings_menu_sdl_event(&ev)) continue;
        if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE)
            s_gl.window_closed = 1;
        if (ev.type == SDL_KEYDOWN) (void)perf_overlay_sdl_event(&ev);
    }
#endif
    return s_gl.window_closed ? -1 : 0;
}

void rsx_opengl_backend_present_begin(void)
{
    if (!s_gl.eng_active) return;
    s_gl.present_split = 1;
    rsx_draw_engine_present();
    s_gl.present_split = 0;
}

void rsx_opengl_backend_present_finish(void)
{
    if (!s_gl.eng_active) return;
    gl_readback_display_center();
}

void rsx_opengl_backend_present(void)
{
    rsx_opengl_backend_present_begin();
    rsx_opengl_backend_present_finish();
}

u32 rsx_opengl_backend_presented_center(void)
{
    return s_gl.present_readback_count ? (0xFF000000u | s_gl.last_center) : 0u;
}

u32 rsx_opengl_backend_readback_center(void)
{
    return s_gl.eng_active ? rsx_draw_engine_readback_center() : 0u;
}

u32 rsx_opengl_backend_guest_draws(void)
{
    return s_gl.eng_active ? rsx_draw_engine_guest_draws() : s_gl.last_guest_draws;
}

#else

#include "rsx_opengl_backend.h"
#include <stdio.h>

int rsx_opengl_backend_init(u32 width, u32 height, const char* title)
{
    (void)width; (void)height; (void)title;
    fprintf(stderr, "[RSX opengl] backend not built (need Windows or Linux + PS3RECOMP_RSX_OPENGL)\n");
    return -1;
}
void rsx_opengl_backend_shutdown(void) {}
int  rsx_opengl_backend_pump_messages(void) { return 0; }
void rsx_opengl_backend_present(void) {}
void rsx_opengl_backend_present_begin(void) {}
void rsx_opengl_backend_present_finish(void) {}
u32  rsx_opengl_backend_presented_center(void) { return 0; }
u32  rsx_opengl_backend_readback_center(void) { return 0; }
u32  rsx_opengl_backend_guest_draws(void) { return 0; }
int  rsx_opengl_backend_guest_programs(void) { return 0; }

#endif