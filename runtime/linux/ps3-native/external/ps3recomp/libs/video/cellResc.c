/*
 * ps3recomp - cellResc HLE implementation
 *
 * Resolution scaling stub. Since the recompiled game renders through
 * the host GPU, actual rescaling is handled by the host graphics API.
 * This module tracks state so game code that queries RESC works correctly.
 */

#include "cellResc.h"
#include "../../runtime/ppu/ppu_memory.h"   /* GUEST_PTR, vm_write*: translate + byte-swap */
#include "ps3emu/guest_call.h"   /* ps3_invoke_guest: handlers are guest OPDs */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ps3emu/log_first.h"
#include "../../runtime/ps3_log.h"   /* ps3_log_verbose */

/* ---------------------------------------------------------------------------
 * Internal state
 * -----------------------------------------------------------------------*/

static int s_initialized = 0;
static CellRescInitConfig s_config;
static u32 s_display_mode = CELL_RESC_1280x720;
static CellRescSrc s_src[8]; /* up to 8 color buffers */
static CellRescDsts s_dsts[4]; /* one per display mode */
/* Guest OPD addresses, not host function pointers: what a title passes is a
 * guest function descriptor, and calling it as a host pointer is a crash
 * waiting for the first title that sets one. Invoked through ps3_invoke_guest,
 * the same way cellGcmSetFlipHandler's is. */
static u32 s_flip_handler_opd = 0;
static u32 s_vblank_handler_opd = 0;
static u32 s_flip_target = 0;   /* display buffer the next convert-and-flip presents */
static s32 s_flip_status = 0;
static u64 s_last_flip_time = 0;
static float s_aspect_h = 1.0f;
static float s_aspect_v = 1.0f;
static float s_pal_ratio = 0.5f;

/* ---------------------------------------------------------------------------
 * API implementations
 * -----------------------------------------------------------------------*/

s32 cellRescInit(const CellRescInitConfig* initConfig)
{
    printf("[cellResc] Init()\n");

    if (s_initialized)
        return (s32)CELL_RESC_ERROR_REINITIALIZED;

    if (!initConfig)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;

    s_config = *GUEST_PTR(initConfig, const CellRescInitConfig*);
    memset(s_src, 0, sizeof(s_src));
    memset(s_dsts, 0, sizeof(s_dsts));
    s_flip_handler_opd = 0;
    s_vblank_handler_opd = 0;
    s_flip_target = 0;
    s_flip_status = 0;
    s_last_flip_time = 0;
    s_aspect_h = 1.0f;
    s_aspect_v = 1.0f;
    s_initialized = 1;
    return CELL_OK;
}

void cellRescExit(void)
{
    printf("[cellResc] Exit()\n");
    s_initialized = 0;
}

s32 cellRescSetDisplayMode(u32 displayMode)
{
    printf("[cellResc] SetDisplayMode(0x%x)\n", displayMode);

    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;

    s_display_mode = displayMode;
    return CELL_OK;
}

s32 cellRescGetNumColorBuffers(u32 displayMode, u32 palTemporalMode, u32* numBufs)
{
    (void)displayMode;

    if (!numBufs)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;

    /* PAL interpolation modes need extra buffers */
    switch (palTemporalMode) {
    case CELL_RESC_PAL_60_INTERPOLATE:
    case CELL_RESC_PAL_60_INTERPOLATE_30_DROP:
    case CELL_RESC_PAL_60_INTERPOLATE_DROP_FLEXIBLE:
        vm_write32((uint32_t)(uintptr_t)numBufs, 6);
        break;
    default:
        vm_write32((uint32_t)(uintptr_t)numBufs, 2);
        break;
    }
    return CELL_OK;
}

s32 cellRescGetBufferSize(u32* colorBufSize, u32* vertexBufSize, u32* fragmentBufSize)
{
    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;

    /* Provide reasonable buffer sizes for state tracking */
    if (colorBufSize)
        vm_write32((uint32_t)(uintptr_t)colorBufSize, 1920 * 1080 * 4); /* RGBA 1080p */
    if (vertexBufSize)
        vm_write32((uint32_t)(uintptr_t)vertexBufSize, 64 * 1024); /* 64KB vertex buffer */
    if (fragmentBufSize)
        vm_write32((uint32_t)(uintptr_t)fragmentBufSize, 256 * 1024); /* 256KB fragment shader */

    return CELL_OK;
}

s32 cellRescSetBufferAddress(void* colorBuf, void* vertexBuf, void* fragmentBuf)
{
    (void)colorBuf;
    (void)vertexBuf;
    (void)fragmentBuf;

    printf("[cellResc] SetBufferAddress()\n");

    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;

    /* In host-GPU mode we don't use these buffers directly */
    return CELL_OK;
}

s32 cellRescSetSrc(s32 index, const CellRescSrc* src)
{
    printf("[cellResc] SetSrc(index=%d)\n", index);

    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;

    if (!src || index < 0 || index >= 8)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;

    /* Decoded to host order: the guest struct is big-endian. */
    const u32 ea = (u32)(uintptr_t)src;
    s_src[index].format = vm_read32(ea + 0);
    s_src[index].pitch  = vm_read32(ea + 4);
    s_src[index].width  = vm_read16(ea + 8);
    s_src[index].height = vm_read16(ea + 10);
    s_src[index].offset = vm_read32(ea + 12);
    printf("[cellResc] SetSrc(%d): offset=0x%X pitch=%u %ux%u fmt=%u\n", index,
           s_src[index].offset, s_src[index].pitch, s_src[index].width,
           s_src[index].height, s_src[index].format);
    /* RESC presents this source through cellGcm's flip. A title that never
     * calls cellGcmSetDisplayBuffer still has to have the buffer registered
     * or the flip is rejected and the window stays empty. */
    if (s_src[index].width && s_src[index].height) {
        extern s32 cellGcmSetDisplayBuffer(u32, u32, u32, u32, u32);
        cellGcmSetDisplayBuffer((u32)index, s_src[index].offset, s_src[index].pitch,
                                s_src[index].width, s_src[index].height);
    }
    return CELL_OK;
}

s32 cellRescSetDsts(u32 displayMode, const CellRescDsts* dsts)
{
    printf("[cellResc] SetDsts(mode=0x%x)\n", displayMode);

    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;

    if (!dsts)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;

    /* Map display mode to index */
    int idx = 0;
    if (displayMode & CELL_RESC_720x576) idx = 1;
    else if (displayMode & CELL_RESC_1280x720) idx = 2;
    else if (displayMode & CELL_RESC_1920x1080) idx = 3;

    s_dsts[idx] = *GUEST_PTR(dsts, const CellRescDsts*);
    return CELL_OK;
}

/* The import is (CellGcmContextData* con, int idx). r3 is the context. */
s32 cellRescSetConvertAndFlip(u64 context, s32 index)
{
    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;
    { static int log_on = -1;
      if (log_on < 0) {
          const char* vk = getenv("PS3RECOMP_VK_FPS");
          const char* gl = getenv("PS3RECOMP_GL_FPS");
          log_on = ((vk && *vk && *vk != '0') || (gl && *gl && *gl != '0') || ps3_log_verbose()) ? 1 : 0;
      }
      if (log_on) {
          static unsigned n; static unsigned long long t0;
          extern unsigned long long ps3_ms_now(void);
          unsigned long long now = ps3_ms_now();
          if (!t0) t0 = now;
          n++;
          if (now - t0 >= 1000ull) {
              fprintf(stderr, "[resc-rate] convert=%u/s\n", n);
              n = 0; t0 = now;
          }
      } }

    /* Queue the flip IN FIFO ORDER at `context->current` for the exact RESC
     * source buffer `index` the title just rendered into, and flush `put` so
     * the FIFO walker executes 100% of the frame's draw commands before hitting
     * the flip marker. Out-of-band immediate flips or blind modulo rotation
     * caused half-drawn / wrong-buffer flickering. */
    extern s32 cellGcm_resc_queue_flip(u32 ctx_ea, u32 bufferId);
    extern u32 cellGcm_display_buffer_count(void);
    u32 nbuf = cellGcm_display_buffer_count();
    u32 target = 0;
    if (index >= 0 && index < 8 && s_src[index].width && s_src[index].height) {
        target = (u32)index;
    } else if (nbuf) {
        target = s_flip_target % nbuf;
    }
    if (nbuf) {
        cellGcm_resc_queue_flip((u32)context, target);
        s_flip_target = (u32)((target + 1u) % nbuf);
    }

    s_flip_status = 0;      /* flip complete */
    s_last_flip_time++;

    { static int n = 0;
      if (PS3_LOG_FIRST(n, 4))
          printf("[cellResc] SetConvertAndFlip(ctx=0x%08X, src=%d -> buf=%u) -> queued in FIFO, %u display buffer(s)\n",
                 (unsigned)(u32)context, index, target, nbuf); }

    if (s_flip_handler_opd)
        ps3_invoke_guest(s_flip_handler_opd, 1, 0, 0, 0, 0, 0, 0, 0);

    return CELL_OK;
}

s32 cellRescSetFlipHandler(void (*handler)(u32))
{
    s_flip_handler_opd = (u32)(uintptr_t)handler;
    printf("[cellResc] SetFlipHandler(opd=0x%08X)\n", s_flip_handler_opd);
    return CELL_OK;
}

s32 cellRescSetVBlankHandler(void (*handler)(u32))
{
    s_vblank_handler_opd = (u32)(uintptr_t)handler;
    printf("[cellResc] SetVBlankHandler(opd=0x%08X)\n", s_vblank_handler_opd);
    return CELL_OK;
}

s32 cellRescGetDisplayMode(u32* displayMode)
{
    if (!displayMode)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;

    vm_write32((uint32_t)(uintptr_t)displayMode, s_display_mode);
    return CELL_OK;
}

s32 cellRescGetLastFlipTime(u64* time)
{
    if (!time)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;

    vm_write64((uint32_t)(uintptr_t)time, s_last_flip_time);
    return CELL_OK;
}

void cellRescResetFlipStatus(void)
{
    s_flip_status = 1; /* waiting for next flip */
}

s32 cellRescGetFlipStatus(void)
{
    { static unsigned n; static unsigned long long t0;
      extern unsigned long long ps3_ms_now(void);
      unsigned long long now = ps3_ms_now();
      if (!t0) t0 = now;
      n++;
      if (now - t0 >= 1000ull) {
          fprintf(stderr, "[resc-rate] getstatus=%u/s status=%d\n", n, (int)s_flip_status);
          n = 0; t0 = now;
      } }
    /* Auto-complete pending flips when polled, so games don't stall
     * waiting for events in the null renderer. */
    if (s_flip_status == 1) {
        s_flip_status = 0;
        s_last_flip_time++;
        if (s_flip_handler_opd)
            ps3_invoke_guest(s_flip_handler_opd, 1, 0, 0, 0, 0, 0, 0, 0);
        if (s_vblank_handler_opd)
            ps3_invoke_guest(s_vblank_handler_opd, 1, 0, 0, 0, 0, 0, 0, 0);
    }
    return s_flip_status;
}

s32 cellRescSetPalInterpolateDropFlexRatio(float ratio)
{
    printf("[cellResc] SetPalInterpolateDropFlexRatio(%.2f)\n", ratio);
    s_pal_ratio = ratio;
    return CELL_OK;
}

s32 cellRescCreateInterlaceTable(void* buf, float ea, u32 tableLen, s32 depth)
{
    (void)ea;
    (void)depth;

    printf("[cellResc] CreateInterlaceTable(len=%u, depth=%d)\n", tableLen, depth);

    if (!buf)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;

    /* Fill with simple linear interpolation weights */
    float* table = (float*)buf;
    for (u32 i = 0; i < tableLen; i++)
        table[i] = (float)i / (float)(tableLen > 1 ? tableLen - 1 : 1);

    return CELL_OK;
}

/* SDK cellRescVideoOutResolutionId2RescBufferMode. The title calls NID
 * 0xD1CA0503 before it configures the display. Returning CELL_OK without
 * writing the mode leaves the caller's stack slot uninitialized. */
s32 cellRescVideoOutResolutionId2RescBufferMode(u32 resolutionId, u32* bufferMode)
{
    u32 mode;
    switch (resolutionId) {
    case 1: mode = CELL_RESC_1920x1080; break;
    case 2: mode = CELL_RESC_1280x720; break;
    case 4: mode = CELL_RESC_720x480; break;
    case 5: mode = CELL_RESC_720x576; break;
    default:
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;
    }
    if (!bufferMode)
        return (s32)CELL_RESC_ERROR_BAD_ARGUMENT;
    vm_write32((u32)(uintptr_t)bufferMode, mode);
    fprintf(stderr, "[cellResc] ResolutionId2BufferMode(res=%u) -> mode=%u\n",
            resolutionId, mode);
    return CELL_OK;
}

/* Called right after SetConvertAndFlip. The flip completes on the video
 * edge; this waits for that edge instead of returning while the scanout
 * is still showing the previous buffer. */
s32 cellRescSetWaitFlip(void)
{
    extern u32 cellGcmGetFlipStatus(void);
    extern void ppu_gcm_pump(void);
    extern unsigned long long ps3_ms_now(void);
    extern int usleep(unsigned int);
    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;

    static unsigned long long pace_ms = 0;
    static unsigned long long origin = 0;
    static unsigned n = 0;
    const unsigned long long t0 = ps3_ms_now();
    if (!origin) origin = t0;
    static int log_on = -1;
    if (log_on < 0) {
        const char* vk = getenv("PS3RECOMP_VK_FPS");
        const char* gl = getenv("PS3RECOMP_GL_FPS");
        log_on = ((vk && *vk && *vk != '0') || (gl && *gl && *gl != '0') || ps3_log_verbose()) ? 1 : 0;
    }
    if (log_on) {
        static unsigned wn, dn; static unsigned long long wt0;
        if (!wt0) wt0 = t0;
        if (cellGcmGetFlipStatus() == 1u) wn++; else dn++;
        if (t0 - wt0 >= 1000ull) {
            fprintf(stderr, "[resc-rate] waitflip waiting=%u done=%u\n", wn, dn);
            wn = dn = 0; wt0 = t0;
        }
    }
    if (cellGcmGetFlipStatus() == 1u) {
        for (int i = 0; i < 48 && cellGcmGetFlipStatus() == 1u; i++) {
            ppu_gcm_pump();
            if (cellGcmGetFlipStatus() != 1u) break;
            usleep(500);
        }
        if (cellGcmGetFlipStatus() == 1u) {
            static int warned = 0;
            if (!warned) {
                warned = 1;
                fprintf(stderr, "[resc-wait] flip still waiting after 24 ms\n");
            }
        }
    } else {
        if (pace_ms && t0 < pace_ms) usleep((unsigned)(pace_ms - t0) * 1000u);
        pace_ms = ps3_ms_now() + 16ull;
    }
    s_flip_status = 0;
    if (log_on && (++n % 60u) == 0u)
        fprintf(stderr, "[resc-wait] flips=%u elapsed=%llu ms\n", n, ps3_ms_now() - origin);
    return CELL_OK;
}

static void register_resc_resolution_mode(void) __attribute__((constructor));
static void register_resc_resolution_mode(void)
{
    extern void ps3_hle_register(u32 nid, const char* name, void* handler);
    ps3_hle_register(0xD1CA0503u, "cellRescVideoOutResolutionId2RescBufferMode",
                     (void*)cellRescVideoOutResolutionId2RescBufferMode);
    ps3_hle_register(0x0D3C22CEu, "cellRescSetWaitFlip",
                     (void*)cellRescSetWaitFlip);
}

s32 cellRescAdjustAspectRatio(float horizontal, float vertical)
{
    printf("[cellResc] AdjustAspectRatio(h=%.2f, v=%.2f)\n", horizontal, vertical);

    if (!s_initialized)
        return (s32)CELL_RESC_ERROR_NOT_INITIALIZED;

    s_aspect_h = horizontal;
    s_aspect_v = vertical;
    return CELL_OK;
}
