/* graphics_settings.h -- the graphics options every platform shares: how their
 * text is read, which of them can change while the game runs, and how a
 * runtime reports what it really applied. The renderers apply them; this file
 * knows nothing about Vulkan. See docs/GRAPHICS_SETTINGS_PARITY/. */
#ifndef SONIC4_GRAPHICS_SETTINGS_H
#define SONIC4_GRAPHICS_SETTINGS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Options that can change while the game runs. Their value comes from the
 * environment, unless PS3RECOMP_GRAPHICS_CONFIG names a file: the KEY=VALUE
 * lines in it win, and it is looked at again twice a second. */
enum {
    GFX_ANISO,          /* PS3RECOMP_VK_ANISO: 0 the game's own, or 2..16       */
    GFX_NEAREST,        /* PS3RECOMP_VK_OUTPUT_FILTER=nearest                   */
    GFX_GPU_SYNC,       /* RSX_VK_SYNC: wait for the GPU after every batch      */
    GFX_FULL_BARRIER,   /* VK_DRAW_BATCH_FULL_BARRIER: -1 not given, 0, 1       */
    GFX_QUALITY,        /* PS3RECOMP_VK_SHADER_QUALITY: GFX_QUALITY_*           */
    GFX_PRESENT_MODE,   /* RSX_VK_PRESENT_MODE: GFX_PRESENT_*                   */
    GFX_FPS_LOG,        /* PS3RECOMP_VK_FPS=1                                   */
    GFX_FPS_LIMIT,      /* PS3RECOMP_FPS_LIMIT: 0 unlimited                     */
    GFX_FRAME_WAIT,     /* PS3_FRAME_WAIT: extra ms, or -1 for "coarse"         */
    GFX_LIVE_COUNT
};
enum { GFX_QUALITY_AUTO, GFX_QUALITY_LOW, GFX_QUALITY_HIGH, GFX_QUALITY_ULTRA };
enum { GFX_PRESENT_FIFO, GFX_PRESENT_MAILBOX, GFX_PRESENT_IMMEDIATE };

int      gfx_live(int option);          /* any thread */
/* Look at the file again if it is time. Returns a bit (1u << option) for each
 * value that changed. One thread only, once a frame. */
unsigned gfx_live_poll(void);
/* Look at the file on the next poll, even if the half-second has not passed. */
void     gfx_live_reload(void);
/* For the renderer, once a frame: a bit for each value that is not what this returned last
 * time (at first: what the option started with). Its own, because the frame loop polls too and
 * whoever polls first is the only one gfx_live_poll() tells. Does not look at the file. */
unsigned gfx_live_changes(void);

/* Options read when the renderer starts. */
int gfx_flag(const char* name);         /* 1 when set to anything but "0"       */
int gfx_msaa(void);                     /* 1 (off or auto), 2, 4 or 8           */
int gfx_shader_async(void);             /* PS3RECOMP_VK_SHADER_MODE=async[_mt]  */
/* PS3RECOMP_VK_SHADER_WORKERS: 1..GFX_MAX_WORKERS; 0 or absent picks by CPUs. */
#define GFX_MAX_WORKERS 8
int gfx_shader_workers(int cpus);
/* PS3_VIDEO_RES: 1 when the PS3's video output is 1080p. "auto" and absent
 * follow the height of the host picture, which phones and the Switch do not
 * give: 720p there, scaled by the target resolution. */
int gfx_video_1080(void);
const char* gfx_quality_name(int quality);

/* What a renderer did with an option, on one line the launcher reads back:
 *   [graphics] option=msaa requested=8 applied=4 reason=... */
void gfx_report(const char* option, int requested, int applied, const char* reason);

/* For tests. */
int gfx_parse(int option, const char* text);
void gfx_reset(void);

#ifdef __cplusplus
}
#endif
#endif
