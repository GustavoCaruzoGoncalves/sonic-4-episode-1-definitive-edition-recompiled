/*
 * ps3recomp - Vulkan RSX Backend. See rsx_vulkan_backend.h.
 *
 * The file, in order:
 *   loader and device      libvulkan by dlopen, Vulkan 1.0 entry points only;
 *                          device choice, BC textures when the device has them
 *   memory, images, submit helpers
 *   vtable fallback path   the null backend's fixed-function contract:
 *                          position = attribute 0, flat colour = attribute 3
 *                          of each triangle's first vertex, texcoord0 =
 *                          attribute 8, fetched and expanded through the
 *                          shared rsx_fetch_attrib(); unit 0 decoded through
 *                          rsx_texture_decode(); depth test, no blend/stencil
 *   vtable guest programs  the same path running the decompilers' HLSL, with
 *                          whole mip chains and per-unit samplers
 *   optional window        SDL2 + swapchain; a present blits the frame into it
 *   draw engine backend    rsx_draw_backend: targets, clears, present and
 *                          readback (E1), pipelines and draws (E2), textures,
 *                          surface views and samplers (E3), depth snapshots
 *                          (E4) -- the stage names in the commit history
 *   public entry points    init picks the path, shutdown undoes everything
 *
 * Deliberately synchronous: every clear, draw and present is one one-shot
 * command buffer, submitted and waited on. Slow and trivially correct; it is
 * what lets the engine's submit_and_wait and staging reuse cost nothing, and
 * batching is the first thing to change once correctness is settled.
 *
 * Images stay in VK_IMAGE_LAYOUT_GENERAL for their whole life: legal for
 * transfers, sampling and as attachments, so there is no layout bookkeeping.
 *
 * Shaders: libs/video/vulkan/rsx_vk_fallback.{vert,frag}, embedded as SPIR-V.
 * Regenerate after editing them with:
 *   glslangValidator -V --target-env vulkan1.0 --vn rsx_vk_fallback_vert_spv \
 *       -o rsx_vk_fallback_vert.spv.h rsx_vk_fallback.vert
 *   glslangValidator -V --target-env vulkan1.0 --vn rsx_vk_fallback_frag_spv \
 *       -o rsx_vk_fallback_frag.spv.h rsx_vk_fallback.frag
 * then `expand -t 4` both outputs: glslang indents with tabs, the project
 * with spaces.
 */

#if !defined(_WIN32) || defined(PS3RECOMP_RSX_VULKAN)

#define VK_NO_PROTOTYPES
#ifdef _WIN32
/* Windows (opt-in): a Win32 window with VK_KHR_win32_surface instead of SDL,
 * and vulkan-1.dll loaded at run time like libvulkan elsewhere. */
#define VK_USE_PLATFORM_WIN32_KHR
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <vulkan/vulkan.h>

#include "rsx_vulkan_backend.h"
#include "ultrawide.h"
#include "../network/trophy_overlay.h"
#include "rsx_vertex_fetch.h"
#include "rsx_texture_layout.h"
#include "rsx_vp_decompiler.h"
#include "rsx_fp_decompiler.h"
#include "rsx_shader_spirv.h"
#include "rsx_bc_decode.h"
#ifdef __ANDROID__
#include <sys/resource.h>
#include <unistd.h>
#endif
#include "rsx_draw_engine.h"
#include "metal_frame_rate.h"   /* portable bounded present-rate statistics */
#include "rsx_present_thread.h"
#ifdef __ANDROID__
#include "ps3emu/thread_name.h"
#endif
#include "vulkan/rsx_vk_fallback_vert.spv.h"
#include "vulkan/rsx_vk_fallback_frag.spv.h"

/* SDL2 is already required off Windows (cellPad, cellAudio); here it only
 * opens the optional window. Same include style as those two. Windows opens
 * a plain Win32 window instead. */
#ifndef _WIN32
#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>
#include <dlfcn.h>
#endif
#include "rsx_vk_thread.h"
#include "perf_overlay_host.h"
#include "online_text_host.h"
#include "perf_overlay_vk.h"
#include "graphics_settings.h"
#ifdef PS3RECOMP_AUTO_GRAPHICS          /* not on the Switch */
#include "auto_graphics.h"
#else
static inline int  auto_gfx_height(void) { return 0; }
static inline int  auto_gfx_wants_gpu_time(void) { return 0; }
static inline int  auto_gfx_finished(void) { return 0; }
static inline void auto_gfx_gpu_time(double ms) { (void)ms; }
static inline void auto_gfx_compiled(double ms) { (void)ms; }
static inline void auto_gfx_presented(double now, unsigned step) { (void)now; (void)step; }
#endif
#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Run-time loaded entry points (Vulkan 1.0 core only)
 * -------------------------------------------------------------------------*/
#define VK_GLOBAL_FNS(X) X(vkCreateInstance)
#define VK_INSTANCE_FNS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) \
    X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceFormatProperties) \
    X(vkGetPhysicalDeviceFeatures) X(vkGetPhysicalDeviceImageFormatProperties) \
    X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkEnumerateDeviceExtensionProperties)
#define VK_DEVICE_FNS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) \
    X(vkInvalidateMappedMemoryRanges) X(vkFlushMappedMemoryRanges) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) \
    X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) X(vkQueueSubmit) \
    X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) \
    X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkFreeDescriptorSets) X(vkUpdateDescriptorSets) X(vkResetDescriptorPool) \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
    X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkGetPipelineCacheData) \
    X(vkCreateSampler) X(vkDestroySampler) \
    X(vkCmdPipelineBarrier) X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) \
    X(vkCmdCopyImageToBuffer) X(vkCmdCopyBufferToImage) X(vkCmdCopyImage) \
    X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdExecuteCommands) X(vkCmdBindPipeline) \
    X(vkCmdBindVertexBuffers) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) \
    X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdDraw) \
    X(vkCmdSetStencilReference) X(vkCmdSetDepthBounds) X(vkCmdSetDepthBias) X(vkCmdSetBlendConstants) \
    X(vkCmdBindIndexBuffer) X(vkCmdDrawIndexed) \
    X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkCmdBlitImage) \
    X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdResetQueryPool) \
    X(vkCmdWriteTimestamp) X(vkGetQueryPoolResults) X(vkCmdBeginQuery) X(vkCmdEndQuery)
/* Window-system entry points, loaded only when a window was requested, so a
 * headless run never depends on a driver that can present. */
#define VK_WSI_INSTANCE_FNS(X) \
    X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR)
#define VK_WSI_DEVICE_FNS(X) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) \
    X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)

#define VK_DECLARE(name) static PFN_##name p##name;
static PFN_vkGetInstanceProcAddr pvkGetInstanceProcAddr;
VK_GLOBAL_FNS(VK_DECLARE)
VK_INSTANCE_FNS(VK_DECLARE)
VK_DEVICE_FNS(VK_DECLARE)
VK_WSI_INSTANCE_FNS(VK_DECLARE)
VK_WSI_DEVICE_FNS(VK_DECLARE)

/* ---------------------------------------------------------------------------
 * Backend state
 * -------------------------------------------------------------------------*/
typedef struct vk_vertex {
    float pos[4];
    float col[4];
    float uv[2];
} vk_vertex;

typedef struct vk_buffer {
    VkBuffer       buf;
    VkDeviceMemory mem;
    void*          ptr;
    VkDeviceSize   size;
    int            coherent;
} vk_buffer;

typedef struct vk_image {
    VkImage        img;
    VkDeviceMemory mem;
    VkImageView    view;
} vk_image;

#define VK_SAMPLER_CACHE 32
#define VK_PIPELINE_SLOTS (2 * 2 * 8)   /* ztest x zwrite x compare op */

typedef struct vk_state {
    void*            lib;
    VkInstance       instance;
    VkPhysicalDevice phys;
    VkDevice         device;
    VkQueue          queue;
    u32              queue_family;
    VkPhysicalDeviceMemoryProperties memprops;

    u32              width, height;
    vk_image         color;           /* R8G8B8A8_UNORM                 */
    vk_image         depth;           /* D32_SFLOAT or fallback         */
    VkFormat         depth_format;
    VkImageAspectFlags depth_aspect;  /* DEPTH, plus STENCIL if it has one  */

    VkRenderPass     render_pass;
    VkFramebuffer    framebuffer;
    VkShaderModule   vs, fs;
    VkDescriptorSetLayout set_layout;
    VkDescriptorPool desc_pool;
    VkDescriptorSet  desc_set;
    VkPipelineLayout pipe_layout;
    VkPipelineCache  pipe_cache;      /* PS3RECOMP_VK_PIPELINE_CACHE path or cwd */
    VkPipeline       pipelines[VK_PIPELINE_SLOTS];
    VkSampler        sampler;

    vk_image         dummy;           /* 1x1 magenta: "nothing bound"    */
    vk_image         tex[RSX_MAX_TEXTURES];   /* decoded guest textures  */
    int              tex_ready[RSX_MAX_TEXTURES];
    /* Guest path only: each unit's sampler, built from its wrap, filter and
     * LOD registers (the fallback path keeps `sampler`, the null backend's
     * nearest + repeat). Cached by register value; VK_NULL_HANDLE = use
     * `sampler`. */
    VkSampler        tex_sampler[RSX_MAX_TEXTURES];
    struct { u64 key; VkSampler s; } samp_cache[VK_SAMPLER_CACHE];
    u32              samp_count;

    vk_buffer        vertices;        /* expanded triangle list          */
    vk_vertex*       cpu_verts;
    size_t           cpu_cap, cpu_count;

    vk_buffer        readback;
    VkCommandPool    pool;
    VkCommandBuffer  cmd;
    VkFence          fence;

    /* A present records and submits on its own pool, command buffer and
     * fences, so its second half can run on a host thread of its own while
     * the FIFO walker records the next frame (rsx_vulkan_backend.h,
     * present_begin/_finish). The queue is shared, and Vulkan wants every
     * vkQueueSubmit / vkQueuePresentKHR / vkDeviceWaitIdle on it externally
     * synchronised: queue_mu. present_mu keeps the present's own objects to
     * one present at a time, which matters when a flip in the command stream
     * presents on the walker's thread while a host thread finishes the last. */
    VkCommandPool    present_pool;
    /* A small ring, so a direct present (PS3RECOMP_VK_DIRECT_PRESENT=1) never
     * waits for the one before it: a slot is reused only once its fence has
     * signalled. A read-back present uses the same ring. */
#define VK_PRESENT_SLOTS 3
    VkCommandBuffer  present_cmds[VK_PRESENT_SLOTS];
    VkFence          present_fences[VK_PRESENT_SLOTS];
    VkSemaphore      present_acquire[VK_PRESENT_SLOTS]; /* direct window presents */
    int              present_busy[VK_PRESENT_SLOTS];    /* submitted, not yet waited */
    u32              present_slot;    /* the slot the last present used        */
    VkCommandBuffer  present_cmd;     /* = present_cmds[present_slot]          */
    VkFence          present_fence;   /* = present_fences[present_slot]        */
    VkFence          window_fence;    /* the blit into the swapchain image     */
    int              present_inflight;/* a read-back present awaiting completion */
    u64              present_direct, present_readback_count;
    int              present_split;   /* inside rsx_vulkan_backend_present_begin */
    int              present_order;   /* the walker's next command buffer waits */
    pthread_mutex_t  queue_mu;
    pthread_mutex_t  present_mu;

    /* Optional window (PS3RECOMP_VK_WINDOW=1). Rendering stays offscreen
     * either way -- readback and the tests are unchanged -- and a present
     * additionally blits the frame into the window's swapchain. */
    int              eng_active;      /* the register-file engine drives us */
    int              bc_ok;           /* textureCompressionBC enabled       */
    int              aniso_ok;        /* samplerAnisotropy enabled          */
    int              aniso_req;       /* PS3RECOMP_VK_ANISO: 0=game, 2..16  */
    float            aniso_applied;   /* forced value the GPU accepts       */
    float            aniso_hw_max;
    int              quality;         /* GFX_QUALITY_*                      */
    int              strict;          /* PS3RECOMP_RSX_STRICT               */
    int              full_barrier;    /* VK_DRAW_BATCH_FULL_BARRIER         */
    int              gpu_sync;        /* RSX_VK_SYNC                        */
    int              sample_shading;  /* with MSAA: one shader run per sample */
    int              sample_shading_ok;/* sampleRateShading enabled         */
    int              depth_bounds_ok; /* depthBounds enabled                */
    int              depth_clamp_ok;  /* depthClamp enabled                 */
    int              indep_blend_ok;  /* independentBlend: per-target MRT state */
    u32              max_dim;         /* maxImageDimension2D of the device  */
    int              windowed;
#ifdef _WIN32
    HWND             window;
    int              window_closed;   /* WM_CLOSE or Esc */
    int              fullscreen;      /* borderless, F11 or Alt+Enter */
    WINDOWPLACEMENT  restore;         /* the windowed placement to go back to */
#else
    SDL_Window*      window;
#endif
    const char*      inst_exts[16];
    u32              inst_ext_count;
    VkSurfaceKHR     surface;
    VkSwapchainKHR   swapchain;
    VkExtent2D       sc_extent;
    u32              sc_count;
    /* The driver may give more images than asked for: a Mali-G615 gives 9 in mailbox mode. */
#define VK_SC_IMAGES 64u
    VkImage          sc_images[VK_SC_IMAGES];
    VkSemaphore      sc_done[VK_SC_IMAGES];      /* per image: the present waits on it */
    VkSemaphore      sem_acquire;
    double           hold_seconds;

    const rsx_state* state;           /* live RSX state, for draws       */
    u32              clear_argb;
    u32              last_center;
    u32              presented;
    const char*      dump_path;
    u32              dump_every;       /* write every nth presented frame */
    /* PS3RECOMP_VK_FPS=1: once a second, guest presents and window present
     * calls. Window times are host clock readings when vkQueuePresentKHR
     * returns, not compositor presentation timestamps. present_mu held. */
    int              fps_on;
    MetalFrameRate   fps;
} vk_state;

static vk_state s_vk;

#define VK_LOG(...)  fprintf(stderr, "[RSX vulkan] " __VA_ARGS__)
#define VK_CHECK(call, what)                                               \
    do { VkResult r_ = (call);                                             \
         if (r_ != VK_SUCCESS) {                                           \
             VK_LOG("%s failed (VkResult %d)\n", (what), (int)r_);         \
             return -1; } } while (0)

/* ---------------------------------------------------------------------------
 * Loading
 * -------------------------------------------------------------------------*/
#ifdef _WIN32
static int vk_load_library(void)
{
    s_vk.lib = (void*)LoadLibraryA("vulkan-1.dll");
    if (!s_vk.lib) {
        VK_LOG("no Vulkan loader found (LoadLibrary vulkan-1.dll: error %lu)\n", GetLastError());
        return -1;
    }
    FARPROC entry = GetProcAddress((HMODULE)s_vk.lib, "vkGetInstanceProcAddr");
    memcpy(&pvkGetInstanceProcAddr, &entry, sizeof entry);
    if (!pvkGetInstanceProcAddr) { VK_LOG("vulkan-1.dll has no vkGetInstanceProcAddr\n"); return -1; }
#define LOAD_G(name) \
    if (!(p##name = (PFN_##name)pvkGetInstanceProcAddr(VK_NULL_HANDLE, #name))) \
        { VK_LOG("missing global function " #name "\n"); return -1; }
    VK_GLOBAL_FNS(LOAD_G)
#undef LOAD_G
    return 0;
}
#else
static int vk_load_library(void)
{
    static const char* names[] = { "libvulkan.so.1", "libvulkan.so" };
    for (size_t i = 0; i < sizeof names / sizeof names[0] && !s_vk.lib; i++)
        s_vk.lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
    if (!s_vk.lib) {
        VK_LOG("no Vulkan loader found (dlopen libvulkan.so.1: %s)\n", dlerror());
        return -1;
    }
    pvkGetInstanceProcAddr =
        (PFN_vkGetInstanceProcAddr)dlsym(s_vk.lib, "vkGetInstanceProcAddr");
    if (!pvkGetInstanceProcAddr) { VK_LOG("libvulkan has no vkGetInstanceProcAddr\n"); return -1; }
#define LOAD_G(name) \
    if (!(p##name = (PFN_##name)pvkGetInstanceProcAddr(VK_NULL_HANDLE, #name))) \
        { VK_LOG("missing global function " #name "\n"); return -1; }
    VK_GLOBAL_FNS(LOAD_G)
    return 0;
}
#endif

static int vk_load_instance_functions(void)
{
#define LOAD_I(name) \
    if (!(p##name = (PFN_##name)pvkGetInstanceProcAddr(s_vk.instance, #name))) \
        { VK_LOG("missing instance function " #name "\n"); return -1; }
    VK_INSTANCE_FNS(LOAD_I)
    return 0;
}

static int vk_load_wsi_instance_functions(void)
{
    VK_WSI_INSTANCE_FNS(LOAD_I)
    return 0;
}

static int vk_load_device_functions(void)
{
#define LOAD_D(name) \
    if (!(p##name = (PFN_##name)pvkGetDeviceProcAddr(s_vk.device, #name))) \
        { VK_LOG("missing device function " #name "\n"); return -1; }
    VK_DEVICE_FNS(LOAD_D)
    return 0;
}

static int vk_load_wsi_device_functions(void)
{
    VK_WSI_DEVICE_FNS(LOAD_D)
    return 0;
}

/* ---------------------------------------------------------------------------
 * Device selection: PS3RECOMP_VK_DEVICE if set, else the first discrete GPU,
 * else integrated, else anything that is not a CPU rasteriser, else whatever
 * is there (llvmpipe/lavapipe on a GPU-less CI runner).
 * -------------------------------------------------------------------------*/
static int vk_device_rank(VkPhysicalDeviceType t)
{
    switch (t) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   return 4;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    return 2;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:            return 0;
    default:                                     return 1;
    }
}

static int vk_find_graphics_queue(VkPhysicalDevice pd, u32* family)
{
    u32 n = 0;
    pvkGetPhysicalDeviceQueueFamilyProperties(pd, &n, NULL);
    if (n == 0 || n > 64) return -1;
    VkQueueFamilyProperties props[64];
    pvkGetPhysicalDeviceQueueFamilyProperties(pd, &n, props);
    for (u32 i = 0; i < n; i++) {
        if (!(props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
        if (s_vk.windowed) {           /* the same queue must also present */
            VkBool32 ok = VK_FALSE;
            if (pvkGetPhysicalDeviceSurfaceSupportKHR(pd, i, s_vk.surface, &ok) != VK_SUCCESS || !ok)
                continue;
        }
        *family = i; return 0;
    }
    return -1;
}

static int vk_has_device_extension(VkPhysicalDevice pd, const char* name)
{
    u32 n = 0;
    if (pvkEnumerateDeviceExtensionProperties(pd, NULL, &n, NULL) != VK_SUCCESS || n == 0) return 0;
    VkExtensionProperties* e = (VkExtensionProperties*)malloc(n * sizeof *e);
    if (!e) return 0;
    int found = 0;
    if (pvkEnumerateDeviceExtensionProperties(pd, NULL, &n, e) == VK_SUCCESS)
        for (u32 i = 0; i < n && !found; i++) found = strcmp(e[i].extensionName, name) == 0;
    free(e);
    return found;
}

/* Qualcomm drivers of Vulkan 1.1: the ones vk_eng_skip_bones was tested on. */
static int s_old_adreno;

static int vk_pick_device(void)
{
    u32 n = 0;
    VK_CHECK(pvkEnumeratePhysicalDevices(s_vk.instance, &n, NULL), "vkEnumeratePhysicalDevices");
    if (n == 0) { VK_LOG("no Vulkan physical devices\n"); return -1; }
    if (n > 16) n = 16;
    VkPhysicalDevice devs[16];
    VK_CHECK(pvkEnumeratePhysicalDevices(s_vk.instance, &n, devs), "vkEnumeratePhysicalDevices");

    int best = -1, best_rank = -1;
    const char* forced = getenv("PS3RECOMP_VK_DEVICE");
    for (u32 i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;
        pvkGetPhysicalDeviceProperties(devs[i], &p);
        u32 fam;
        int usable = vk_find_graphics_queue(devs[i], &fam) == 0 &&
                     (!s_vk.windowed ||
                      vk_has_device_extension(devs[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME));
        VK_LOG("device %u: %s (type %d, api %u.%u.%u)%s\n", i, p.deviceName,
               (int)p.deviceType, VK_API_VERSION_MAJOR(p.apiVersion),
               VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion),
               usable ? "" : (s_vk.windowed ? " -- cannot present to the window"
                                            : " -- no graphics queue"));
        if (!usable) continue;
        if (forced) {
            if ((u32)atoi(forced) == i) { best = (int)i; break; }
            continue;
        }
        int rank = vk_device_rank(p.deviceType);
        if (rank > best_rank) { best = (int)i; best_rank = rank; }
    }
    if (best < 0) {
        if (forced) VK_LOG("PS3RECOMP_VK_DEVICE=%s is not a usable device\n", forced);
        else        VK_LOG("no device with a graphics queue\n");
        return -1;
    }
    s_vk.phys = devs[best];
    vk_find_graphics_queue(s_vk.phys, &s_vk.queue_family);
    pvkGetPhysicalDeviceMemoryProperties(s_vk.phys, &s_vk.memprops);
    VkPhysicalDeviceProperties p;
    pvkGetPhysicalDeviceProperties(s_vk.phys, &p);
    /* Vulkan guarantees 4096; the engine's targets and textures may use what
     * the device really has (a title's 4608-wide target on RADV). */
    s_vk.max_dim = p.limits.maxImageDimension2D >= 4096u ? p.limits.maxImageDimension2D : 4096u;
    VK_LOG("using device %d: %s\n", best, p.deviceName);
    s_old_adreno = p.vendorID == 0x5143u && p.apiVersion < VK_API_VERSION_1_2;
    {
        u32 host_coh = 0, host_ncoh = 0;
        for (u32 i = 0; i < s_vk.memprops.memoryTypeCount; i++) {
            const VkMemoryPropertyFlags f = s_vk.memprops.memoryTypes[i].propertyFlags;
            if ((f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
                (f & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) host_coh++;
            else if (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) host_ncoh++;
        }
        VK_LOG("memory types: %u host-coherent, %u host-visible non-coherent, atom=%llu\n",
               host_coh, host_ncoh,
               (unsigned long long)(p.limits.nonCoherentAtomSize ? p.limits.nonCoherentAtomSize : 64u));
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Memory, images, buffers
 * -------------------------------------------------------------------------*/
static int vk_find_memory_type(u32 type_bits, VkMemoryPropertyFlags want, u32* out)
{
    for (u32 i = 0; i < s_vk.memprops.memoryTypeCount; i++)
        if ((type_bits & (1u << i)) &&
            (s_vk.memprops.memoryTypes[i].propertyFlags & want) == want) {
            *out = i; return 0;
        }
    return -1;
}

static int vk_create_image_samples(vk_image* im, VkFormat fmt, u32 w, u32 h, u32 levels, u32 samples,
                                   VkImageUsageFlags usage, VkImageAspectFlags aspect)
{
    if (!levels) levels = 1;
    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = fmt, .extent = { w, h, 1 }, .mipLevels = levels, .arrayLayers = 1,
        .samples = (VkSampleCountFlagBits)samples, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VK_CHECK(pvkCreateImage(s_vk.device, &ici, NULL, &im->img), "vkCreateImage");
    VkMemoryRequirements req;
    pvkGetImageMemoryRequirements(s_vk.device, im->img, &req);
    u32 type;
    if (vk_find_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &type) &&
        vk_find_memory_type(req.memoryTypeBits, 0, &type)) {
        VK_LOG("no memory type for an image\n"); return -1;
    }
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = req.size, .memoryTypeIndex = type };
    VK_CHECK(pvkAllocateMemory(s_vk.device, &mai, NULL, &im->mem), "vkAllocateMemory(image)");
    VK_CHECK(pvkBindImageMemory(s_vk.device, im->img, im->mem, 0), "vkBindImageMemory");
    VkImageViewCreateInfo vci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im->img,
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
        .subresourceRange = { aspect, 0, levels, 0, 1 },
    };
    VK_CHECK(pvkCreateImageView(s_vk.device, &vci, NULL, &im->view), "vkCreateImageView");
    return 0;
}

static int vk_create_image_levels(vk_image* im, VkFormat fmt, u32 w, u32 h, u32 levels,
                                  VkImageUsageFlags usage, VkImageAspectFlags aspect)
{
    return vk_create_image_samples(im, fmt, w, h, levels, 1, usage, aspect);
}

static int vk_create_image(vk_image* im, VkFormat fmt, u32 w, u32 h,
                           VkImageUsageFlags usage, VkImageAspectFlags aspect)
{
    return vk_create_image_samples(im, fmt, w, h, 1, 1, usage, aspect);
}

static void vk_present_wait_gpu(void);
static void vk_ab_present(void);   /* PS3RECOMP_VK_AB */
static double vk_now_seconds(void);
/* Work the drawing thread waits for, told to the automatic graphics. */
#define VK_AUTO_COMPILE(STATEMENT) do { const double at_ = vk_now_seconds(); STATEMENT; \
                                        auto_gfx_compiled((vk_now_seconds() - at_) * 1e3); } while (0)
static void vk_auto_presented(void)
{
    extern unsigned cellGcm_flip_request_count(void);
    auto_gfx_presented(vk_now_seconds(), cellGcm_flip_request_count());
}

/* VK_DRAW_BATCH (vk_eng_draw): draws recorded into s_vk.cmd and not yet
 * submitted. Anything that records other work, destroys an object or reads
 * results flushes them first, so everything else keeps the invariant that
 * all earlier work has completed. */
static u32 s_eb_pending;
static unsigned long long s_eb_rp_begins, s_eb_ub_bytes, s_eb_vb_bytes, s_eb_cdraws, s_eb_udraws;
enum { RP_END_FB = 0, RP_END_SAMP, RP_END_TTR, RP_END_CLRC, RP_END_CLRD, RP_END_UPL, RP_END_SNAP, RP_END_FL, RP_END_COUNT };
static u32 s_eb_rp_end[RP_END_COUNT];
static void vk_eng_flush(void);
static void vk_eb_end_rp_why(u32 why);
static void vk_eb_end_rp(void);
static int vk_eb_active(void);       /* batching decided on and on */
static u32 vk_eb_max(void);
static int vk_eb_upload_tex(VkImage img, VkBufferImageCopy* region, const void* src,
                            size_t tight, u32 rows, u32 row_bytes);
static void vk_eb_recorded(void);   /* one more command in the open batch */
static void vk_eb_release(void);    /* engine shutdown: rings and pool */
static int vk_eb_upload(VkImage img, VkBufferImageCopy* region, const void* src, size_t tight,
                        u32 rows, u32 row_bytes);   /* -2: not batched, do it the old way */

static void vk_dead_settle(void);

static void vk_destroy_image(vk_image* im)
{
    vk_dead_settle();
    if (s_eb_pending) vk_eng_flush();
    /* Never under a present's copy that may still read it. */
    if (im->img) vk_present_wait_gpu();
    if (im->view) pvkDestroyImageView(s_vk.device, im->view, NULL);
    if (im->img)  pvkDestroyImage(s_vk.device, im->img, NULL);
    if (im->mem)  pvkFreeMemory(s_vk.device, im->mem, NULL);
    memset(im, 0, sizeof *im);
}

static int vk_create_host_buffer_ex(vk_buffer* b, VkDeviceSize size, VkBufferUsageFlags usage, int prefer_cached)
{
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                               .size = size, .usage = usage,
                               .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    VK_CHECK(pvkCreateBuffer(s_vk.device, &bci, NULL, &b->buf), "vkCreateBuffer");
    VkMemoryRequirements req;
    pvkGetBufferMemoryRequirements(s_vk.device, b->buf, &req);
    u32 type;
    const VkMemoryPropertyFlags vis = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    const VkMemoryPropertyFlags coh = vis | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    const VkMemoryPropertyFlags cached = vis | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    const int readback = usage == VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if ((readback || prefer_cached) && vk_find_memory_type(req.memoryTypeBits, cached | coh, &type) == 0) b->coherent = 1;
    else if ((readback || prefer_cached) && vk_find_memory_type(req.memoryTypeBits, cached, &type) == 0) b->coherent = 0;
    else if (vk_find_memory_type(req.memoryTypeBits, coh, &type) == 0) b->coherent = 1;
    else if (vk_find_memory_type(req.memoryTypeBits, vis, &type) == 0) b->coherent = 0;
    else { VK_LOG("no host-visible memory for a buffer\n"); return -1; }
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = req.size, .memoryTypeIndex = type };
    VK_CHECK(pvkAllocateMemory(s_vk.device, &mai, NULL, &b->mem), "vkAllocateMemory(buffer)");
    VK_CHECK(pvkBindBufferMemory(s_vk.device, b->buf, b->mem, 0), "vkBindBufferMemory");
    VK_CHECK(pvkMapMemory(s_vk.device, b->mem, 0, VK_WHOLE_SIZE, 0, &b->ptr), "vkMapMemory");
    b->size = size;
    return 0;
}

static int vk_create_host_buffer(vk_buffer* b, VkDeviceSize size, VkBufferUsageFlags usage)
{
    return vk_create_host_buffer_ex(b, size, usage, 0);
}

static int vk_create_ring_buffer(vk_buffer* b, VkDeviceSize size, VkBufferUsageFlags usage)
{
    /* Prefer HOST_COHERENT. Android used to prefer HOST_CACHED, which on some
     * Qualcomm/Motorola stacks is host-visible without HOST_COHERENT. A missed
     * flush then leaves every sampled texture black. Flush remains the fallback
     * when only non-coherent memory exists. */
    return vk_create_host_buffer_ex(b, size, usage, 0);
}

/* A buffer only the GPU touches (copies through it stay in VRAM). */
static int vk_create_device_buffer(vk_buffer* b, VkDeviceSize size, VkBufferUsageFlags usage)
{
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                               .size = size, .usage = usage,
                               .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    VK_CHECK(pvkCreateBuffer(s_vk.device, &bci, NULL, &b->buf), "vkCreateBuffer");
    VkMemoryRequirements req;
    pvkGetBufferMemoryRequirements(s_vk.device, b->buf, &req);
    u32 type;
    if (vk_find_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &type) &&
        vk_find_memory_type(req.memoryTypeBits, 0, &type)) { VK_LOG("no memory for a device buffer\n"); return -1; }
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = req.size, .memoryTypeIndex = type };
    VK_CHECK(pvkAllocateMemory(s_vk.device, &mai, NULL, &b->mem), "vkAllocateMemory(device buffer)");
    VK_CHECK(pvkBindBufferMemory(s_vk.device, b->buf, b->mem, 0), "vkBindBufferMemory");
    b->ptr = NULL; b->coherent = 0; b->size = size;
    return 0;
}

static void vk_destroy_buffer(vk_buffer* b)
{
    if (s_eb_pending) vk_eng_flush();
    if (b->ptr) pvkUnmapMemory(s_vk.device, b->mem);
    if (b->buf) pvkDestroyBuffer(s_vk.device, b->buf, NULL);
    if (b->mem) pvkFreeMemory(s_vk.device, b->mem, NULL);
    memset(b, 0, sizeof *b);
}

/* Host writes to non-coherent memory need a flush. Desktop drivers usually
 * expose a coherent type; some mobile stacks hand out HOST_VISIBLE without
 * HOST_COHERENT for a given buffer. Reads invalidate. */
static void vk_flush(vk_buffer* b)
{
    if (!b || b->coherent || !b->mem) return;
    if (!pvkFlushMappedMemoryRanges) {
        static int warned;
        if (!warned) { VK_LOG("vkFlushMappedMemoryRanges missing; non-coherent writes stay invisible\n"); warned = 1; }
        return;
    }
    VkMappedMemoryRange r = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
                              .memory = b->mem, .offset = 0, .size = VK_WHOLE_SIZE };
    pvkFlushMappedMemoryRanges(s_vk.device, 1, &r);
}

static void vk_invalidate(vk_buffer* b)
{
    if (b->coherent) return;
    VkMappedMemoryRange r = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
                              .memory = b->mem, .offset = 0, .size = VK_WHOLE_SIZE };
    pvkInvalidateMappedMemoryRanges(s_vk.device, 1, &r);
}

/* ---------------------------------------------------------------------------
 * One-shot command submission
 *
 * The queue is shared with the present (see present_mu in vk_state), so every
 * operation on it goes through these.
 * -------------------------------------------------------------------------*/
/* PS3RECOMP_VK_HITCH=<ms>: when two presents are further apart than that, log
 * how much of the gap each blocking operation took, whatever the thread. */
enum { HT_PIPE, HT_SHADER, HT_TEXNEW, HT_TEXUP, HT_FENCE, HT_QUEUE, HT_ACQUIRE, HT_MEMORY, HT_N };
static int s_hitch_ms = -1;
static uint64_t s_hitch_ns[HT_N];
static u32 s_hitch_count[HT_N];
static uint64_t vk_hitch_now(void)
{
    struct timespec t;
    if (!s_hitch_ms) return 0;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static void vk_hitch_add(int kind, uint64_t t0)
{
    if (!t0) return;
    __atomic_fetch_add(&s_hitch_ns[kind], vk_hitch_now() - t0, __ATOMIC_RELAXED);
    __atomic_fetch_add(&s_hitch_count[kind], 1, __ATOMIC_RELAXED);
}
#define VK_HITCH(KIND, STATEMENT) do { const uint64_t ht_ = vk_hitch_now(); STATEMENT; vk_hitch_add(KIND, ht_); } while (0)
static void vk_hitch_present(void)
{
    static const char* const name[HT_N] = { "pipeline", "shader", "texture-new", "texture-upload", "fence", "queue", "acquire", "memory" };
    static uint64_t last, cpu_last;
    static u32 frame;
    if (s_hitch_ms < 0) { const char* e = getenv("PS3RECOMP_VK_HITCH"); s_hitch_ms = e ? atoi(e) : 0; }
    if (s_hitch_ms <= 0) return;
    frame++;
    struct timespec c;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c);
    const uint64_t now = vk_hitch_now(), cpu = (uint64_t)c.tv_sec * 1000000000ull + (uint64_t)c.tv_nsec;
    if (last && now - last > (uint64_t)s_hitch_ms * 1000000ull) {
        char line[400];
        int n = snprintf(line, sizeof line, "[hitch] present %u: %.1f ms, this thread ran %.1f", frame,
                         (double)(now - last) / 1e6, (double)(cpu - cpu_last) / 1e6);
        for (int k = 0; k < HT_N && n < (int)sizeof line; k++)
            if (s_hitch_ns[k] > 1000000ull)
                n += snprintf(line + n, sizeof line - (size_t)n, ", %s %.1f (%u)", name[k], (double)s_hitch_ns[k] / 1e6, s_hitch_count[k]);
        fprintf(stderr, "%s\n", line);
    }
    for (int k = 0; k < HT_N; k++) {
        __atomic_store_n(&s_hitch_ns[k], 0, __ATOMIC_RELAXED);
        __atomic_store_n(&s_hitch_count[k], 0, __ATOMIC_RELAXED);
    }
    last = now; cpu_last = cpu;
}

static void vk_ap_wait_submits(void);
static VkResult vk_queue_submit(const VkSubmitInfo* si, VkFence fence)
{
    vk_ap_wait_submits();   /* in order after the ones handed to the present thread */
    const uint64_t ht = vk_hitch_now();
    pthread_mutex_lock(&s_vk.queue_mu);
    const VkResult r = pvkQueueSubmit(s_vk.queue, 1, si, fence);
    pthread_mutex_unlock(&s_vk.queue_mu);
    vk_hitch_add(HT_QUEUE, ht);
    return r;
}

static VkResult vk_queue_present(const VkPresentInfoKHR* pi)
{
    const uint64_t ht = vk_hitch_now();
    pthread_mutex_lock(&s_vk.queue_mu);
    const VkResult r = pvkQueuePresentKHR(s_vk.queue, pi);
    pthread_mutex_unlock(&s_vk.queue_mu);
    vk_hitch_add(HT_QUEUE, ht);
    return r;
}

/* The queue work of a direct present, on a thread of its own: submitting the
 * frame's last batch, the present's own submission, vkQueuePresentKHR and
 * acquiring the next image. On a PowerVR GE8320 those are 5 to 9 ms a frame of
 * the caller's time, which the walker spends on the next frame instead. The jobs
 * run in the order they were handed over, and vk_queue_submit waits for the ones
 * before it, so the queue sees the same order as without the thread. A fence is
 * waited for only once its submission was made (vk_wait_fence). The walker
 * collects a present's result before it touches the swapchain again, and
 * vk_device_idle, which precedes every swapchain change, waits for everything.
 * PS3RECOMP_VK_ASYNC_PRESENT=0/1; on by default on Android. */
#define VK_AP_JOBS 8u
#define VK_AP_WAITS 8u
typedef struct {
    int present;                       /* else a submission */
    VkCommandBuffer cmd;
    VkSemaphore waits[VK_AP_WAITS], signal;
    VkPipelineStageFlags stages[VK_AP_WAITS];
    u32 nwait;
    VkFence fence;
    VkSwapchainKHR swapchain;          /* present: waits[0], image */
    u32 image;
    VkSemaphore acquire;               /* present: acquire the next image into this one, once acquire_after signalled */
    VkFence acquire_after;
    u32 acquire_slot;
} vk_ap_job;
static struct {
    int state;                         /* 0 undecided, 1 running, -1 off */
    pthread_t thread;
    pthread_mutex_t mu;                /* everything below */
    pthread_cond_t cv;
    vk_ap_job job[VK_AP_JOBS];
    u32 head, tail;                    /* next to run, next free */
    u32 submits_in, submits_out;
    struct { VkFence fence; u32 serial; } sent[16];   /* which submission each fence went with last */
    int stop;
    int done;                          /* a present's result to collect */
    VkResult result;
    double when;
    int acquired;                      /* an image is held for the next present */
    VkResult acquire_result;
    u32 acquired_image, acquired_slot;
} s_ap = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER };
static int s_ap_submits = 1;           /* PS3RECOMP_VK_AB=ASYNC_SUBMIT: 0 leaves only the present itself to the thread */

static void* vk_ap_run(void* unused)
{
    (void)unused;
#ifdef __ANDROID__
    ps3_thread_name("rsx present");
#endif
    pthread_mutex_lock(&s_ap.mu);
    for (;;) {
        while (s_ap.head == s_ap.tail && !s_ap.stop) pthread_cond_wait(&s_ap.cv, &s_ap.mu);
        if (s_ap.head == s_ap.tail) break;
        const vk_ap_job j = s_ap.job[s_ap.head % VK_AP_JOBS];
        pthread_mutex_unlock(&s_ap.mu);
        if (!j.present) {
            const VkSubmitInfo si = {
                .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                .waitSemaphoreCount = j.nwait, .pWaitSemaphores = j.waits, .pWaitDstStageMask = j.stages,
                .commandBufferCount = 1, .pCommandBuffers = &j.cmd,
                .signalSemaphoreCount = j.signal ? 1u : 0u, .pSignalSemaphores = &j.signal,
            };
            pthread_mutex_lock(&s_vk.queue_mu);
            const VkResult r = pvkQueueSubmit(s_vk.queue, 1, &si, j.fence);
            /* Whoever waits for this batch must not wait for ever. */
            if (r != VK_SUCCESS) (void)pvkQueueSubmit(s_vk.queue, 0, NULL, j.fence);
            pthread_mutex_unlock(&s_vk.queue_mu);
            if (r != VK_SUCCESS) VK_LOG("vkQueueSubmit failed on the present thread (VkResult %d)\n", (int)r);
            pthread_mutex_lock(&s_ap.mu);
            s_ap.submits_out++;
        } else {
            const VkPresentInfoKHR pi = {
                .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                .waitSemaphoreCount = 1, .pWaitSemaphores = &j.waits[0],
                .swapchainCount = 1, .pSwapchains = &j.swapchain, .pImageIndices = &j.image,
            };
            const VkResult r = vk_queue_present(&pi);
            const double when = vk_now_seconds();
            VkResult got = VK_NOT_READY;
            u32 image = 0;
            if (j.acquire && (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR)) {
                /* The last present that waited on this semaphore is over. */
                if (j.acquire_after) (void)pvkWaitForFences(s_vk.device, 1, &j.acquire_after, VK_TRUE, UINT64_MAX);
                got = pvkAcquireNextImageKHR(s_vk.device, j.swapchain, UINT64_MAX, j.acquire, VK_NULL_HANDLE, &image);
            }
            pthread_mutex_lock(&s_ap.mu);
            s_ap.result = r;
            s_ap.when = when;
            s_ap.done = 1;
            s_ap.acquired = got != VK_NOT_READY;
            s_ap.acquire_result = got;
            s_ap.acquired_image = image;
            s_ap.acquired_slot = j.acquire_slot;
        }
        s_ap.head++;
        pthread_cond_broadcast(&s_ap.cv);
    }
    pthread_mutex_unlock(&s_ap.mu);
    return NULL;
}

static int vk_ap_on(void)
{
    if (!s_ap.state) {
        const char* e = getenv("PS3RECOMP_VK_ASYNC_PRESENT");
#ifdef __ANDROID__
        const int on = !(e && *e == '0');
#else
        const int on = e && *e && *e != '0';
#endif
        s_ap.stop = 0;
        s_ap.state = on && !pthread_create(&s_ap.thread, NULL, vk_ap_run, NULL) ? 1 : -1;
    }
    return s_ap.state > 0;
}

static void vk_ap_wait(void)
{
    if (s_ap.state <= 0) return;
    pthread_mutex_lock(&s_ap.mu);
    while (s_ap.head != s_ap.tail) pthread_cond_wait(&s_ap.cv, &s_ap.mu);
    pthread_mutex_unlock(&s_ap.mu);
}

static void vk_ap_wait_submits(void)
{
    if (s_ap.state <= 0) return;
    pthread_mutex_lock(&s_ap.mu);
    while (s_ap.submits_out != s_ap.submits_in) pthread_cond_wait(&s_ap.cv, &s_ap.mu);
    pthread_mutex_unlock(&s_ap.mu);
}

static VkResult vk_wait_fence(const VkFence* fence)
{
    if (s_ap.state > 0) {                /* only this fence's submission, not the ones behind it */
        pthread_mutex_lock(&s_ap.mu);
        for (u32 i = 0; i < 16u; i++)
            if (s_ap.sent[i].fence == *fence)
                while ((int32_t)(s_ap.submits_out - s_ap.sent[i].serial) < 0) pthread_cond_wait(&s_ap.cv, &s_ap.mu);
        pthread_mutex_unlock(&s_ap.mu);
    }
    return pvkWaitForFences(s_vk.device, 1, fence, VK_TRUE, UINT64_MAX);
}

static void vk_ap_add(const vk_ap_job* j)
{
    pthread_mutex_lock(&s_ap.mu);
    while (s_ap.tail - s_ap.head >= VK_AP_JOBS) pthread_cond_wait(&s_ap.cv, &s_ap.mu);
    s_ap.job[s_ap.tail++ % VK_AP_JOBS] = *j;
    if (!j->present) {
        s_ap.submits_in++;
        u32 at = 0;
        while (at < 15u && s_ap.sent[at].fence && s_ap.sent[at].fence != j->fence) at++;
        s_ap.sent[at].fence = j->fence; s_ap.sent[at].serial = s_ap.submits_in;
    }
    pthread_cond_broadcast(&s_ap.cv);
    pthread_mutex_unlock(&s_ap.mu);
}

/* vk_queue_submit without waiting for the driver. `fence` was reset. */
static VkResult vk_queue_submit_later(const VkSubmitInfo* si, VkFence fence)
{
    if (!s_ap_submits || si->commandBufferCount != 1u || si->waitSemaphoreCount > VK_AP_WAITS ||
        si->signalSemaphoreCount > 1u || !vk_ap_on())
        return vk_queue_submit(si, fence);
    vk_ap_job j = { .cmd = si->pCommandBuffers[0], .fence = fence, .nwait = si->waitSemaphoreCount,
                    .signal = si->signalSemaphoreCount ? si->pSignalSemaphores[0] : VK_NULL_HANDLE };
    for (u32 i = 0; i < j.nwait; i++) { j.waits[i] = si->pWaitSemaphores[i]; j.stages[i] = si->pWaitDstStageMask[i]; }
    vk_ap_add(&j);
    return VK_SUCCESS;
}

static void vk_ap_stop(void)
{
    if (s_ap.state <= 0) { s_ap.state = 0; return; }
    pthread_mutex_lock(&s_ap.mu);
    s_ap.stop = 1;
    pthread_cond_broadcast(&s_ap.cv);
    pthread_mutex_unlock(&s_ap.mu);
    pthread_join(s_ap.thread, NULL);
    s_ap.state = 0; s_ap.done = 0;
    memset(s_ap.sent, 0, sizeof s_ap.sent);
}

/* The swapchain is going away, and the device is idle: with it the image held
 * for the next present, whose semaphore nothing will wait on. */
static void vk_ap_drop_image(void)
{
    if (!s_ap.acquired) return;
    s_ap.acquired = 0;
    VkSemaphore* sem = &s_vk.present_acquire[s_ap.acquired_slot];
    if (*sem) pvkDestroySemaphore(s_vk.device, *sem, NULL);
    *sem = VK_NULL_HANDLE;
}

static void vk_device_idle(void)
{
    if (!s_vk.device || !pvkDeviceWaitIdle) return;
    vk_ap_wait();
    pthread_mutex_lock(&s_vk.queue_mu);
    pvkDeviceWaitIdle(s_vk.device);
    pthread_mutex_unlock(&s_vk.queue_mu);
}

/* A full execution and memory dependency on everything submitted before
 * this command buffer, the present's copy included. */
static void vk_cmd_after_everything(VkCommandBuffer cb)
{
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                           .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                           .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                          VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
}

/* PS3RECOMP_VK_GPU_TIMER=1: GPU busy time of every draw batch and present,
 * from a timestamp pair per command buffer, read only once its fence has
 * signalled (never waited for). A batch's span starts at the later of its own
 * start and the previous end, so queued work is not counted twice. */
#define VK_GT_DRAW 0u
#define VK_GT_PRESENT 8u
#define VK_GT_PAIRS 16u
static struct {
    int on;                         /* -1 undecided */
    VkQueryPool pool;
    double period_ms;
    u8 open[VK_GT_PAIRS], sent[VK_GT_PAIRS];
    u64 last_end[2];                /* draws, presents: collected out of order with each other */
    double draw_ms, present_ms;     /* since the last report */
} s_gt = { .on = -1 };

static int vk_gt_on(void)
{
    if (s_gt.on >= 0) return s_gt.on;
    static int asked = -1;
    if (asked < 0) { const char* e = getenv("PS3RECOMP_VK_GPU_TIMER"); asked = e && *e == '1'; }
    if (!asked && !perf_overlay_wants_gpu_time() && !auto_gfx_wants_gpu_time()) return 0;
    s_gt.on = 0;
    VkPhysicalDeviceProperties p;
    pvkGetPhysicalDeviceProperties(s_vk.phys, &p);
    VkQueryPoolCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                 .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = VK_GT_PAIRS * 2u };
    if (!p.limits.timestampComputeAndGraphics || p.limits.timestampPeriod <= 0.0f ||
        pvkCreateQueryPool(s_vk.device, &ci, NULL, &s_gt.pool) != VK_SUCCESS) {
        VK_LOG("gpu timer: timestamps not available\n");
        return 0;
    }
    s_gt.period_ms = (double)p.limits.timestampPeriod * 1e-6;
    s_gt.on = 1;
    VK_LOG("gpu timer: on\n");
    return 1;
}

static void vk_gt_begin(VkCommandBuffer cb, u32 pair)
{
    if (!vk_gt_on()) return;
    pvkCmdResetQueryPool(cb, s_gt.pool, pair * 2u, 2u);
    pvkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s_gt.pool, pair * 2u);
    s_gt.open[pair] = 1; s_gt.sent[pair] = 0;
}

static void vk_gt_end(VkCommandBuffer cb, u32 pair)
{
    if (s_gt.on != 1 || !s_gt.open[pair]) return;
    pvkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s_gt.pool, pair * 2u + 1u);
    s_gt.open[pair] = 0; s_gt.sent[pair] = 1;
}

/* The pair's fence has signalled. */
/* PS3RECOMP_VK_AB=<switch>: turn that switch (see vk_ab_present) off and on
 * every 60 presents and total both halves apart. Two runs of a level never
 * show the same frames; two halves of one second do. */
static struct { int on; int* sw; u32 at; double last; double s[2], gpu[2]; u32 n[2]; } s_ab = { .on = -1 };

static void vk_gt_collect(u32 pair)
{
    if (s_gt.on != 1 || !s_gt.sent[pair]) return;
    u64 t[2];
    s_gt.sent[pair] = 0;
    if (pvkGetQueryPoolResults(s_vk.device, s_gt.pool, pair * 2u, 2u, sizeof t, t, sizeof t[0],
                               VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    const int k = pair >= VK_GT_PRESENT;
    if (t[1] <= t[0] || (double)(t[1] - t[0]) * s_gt.period_ms > 1000.0) return;   /* counter reset */
    /* A last end far ahead of this batch is a counter that restarted. */
    if (s_gt.last_end[k] > t[1] && (double)(s_gt.last_end[k] - t[1]) * s_gt.period_ms > 1000.0)
        s_gt.last_end[k] = 0;
    const u64 from = t[0] > s_gt.last_end[k] ? t[0] : s_gt.last_end[k];
    if (t[1] > from) {
        *(k ? &s_gt.present_ms : &s_gt.draw_ms) += (double)(t[1] - from) * s_gt.period_ms;
        if (s_ab.on == 1 && s_ab.at >= 8u) s_ab.gpu[*s_ab.sw != 0] += (double)(t[1] - from) * s_gt.period_ms;
        perf_overlay_add_gpu_time((double)(t[1] - from) * s_gt.period_ms);
        auto_gfx_gpu_time((double)(t[1] - from) * s_gt.period_ms);
    }
    if (t[1] > s_gt.last_end[k]) s_gt.last_end[k] = t[1];
}

static int s_cur;

/* PS3RECOMP_VK_PASS_TIMER=1: GPU time of each engine render pass, by first colour
 * target and order in its command buffer. For measuring: the timestamps between
 * passes may cost a little themselves. */
#define VK_PT_SLOTS 4u
#define VK_PT_PASSES 32u
static struct {
    int on;                         /* -1 undecided */
    VkQueryPool pool;
    u32 n[VK_PT_SLOTS], open;
    struct { u32 rt, flags; } key[VK_PT_SLOTS][VK_PT_PASSES];
    struct { u32 rt, order, flags, count; double ms; } sum[64];
    u32 nsum;
} s_ptm = { .on = -1 };

static void vk_ptm_command_buffer(VkCommandBuffer cb)
{
    if (s_ptm.on < 0) {
        const char* e = getenv("PS3RECOMP_VK_PASS_TIMER");
        VkQueryPoolCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                     .queryType = VK_QUERY_TYPE_TIMESTAMP,
                                     .queryCount = VK_PT_SLOTS * VK_PT_PASSES * 2u };
        s_ptm.on = e && *e == '1' && vk_gt_on() &&
                   pvkCreateQueryPool(s_vk.device, &ci, NULL, &s_ptm.pool) == VK_SUCCESS;
    }
    if (!s_ptm.on) return;
    pvkCmdResetQueryPool(cb, s_ptm.pool, (u32)s_cur * VK_PT_PASSES * 2u, VK_PT_PASSES * 2u);
    s_ptm.n[s_cur] = 0; s_ptm.open = 0;
}
static void vk_ptm_begin(VkCommandBuffer cb, u32 rt, u32 flags)
{
    if (s_ptm.on != 1 || s_ptm.n[s_cur] >= VK_PT_PASSES) return;
    const u32 i = s_ptm.n[s_cur];
    s_ptm.key[s_cur][i].rt = rt; s_ptm.key[s_cur][i].flags = flags;
    pvkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s_ptm.pool, ((u32)s_cur * VK_PT_PASSES + i) * 2u);
    s_ptm.open = 1;
}
static void vk_ptm_end(VkCommandBuffer cb)
{
    if (s_ptm.on != 1 || !s_ptm.open) return;
    pvkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s_ptm.pool,
                         ((u32)s_cur * VK_PT_PASSES + s_ptm.n[s_cur]) * 2u + 1u);
    s_ptm.n[s_cur]++; s_ptm.open = 0;
}
static void vk_ptm_collect(u32 slot)
{
    if (s_ptm.on != 1 || slot >= VK_PT_SLOTS || !s_ptm.n[slot]) return;
    u64 t[VK_PT_PASSES * 2u];
    const u32 n = s_ptm.n[slot];
    s_ptm.n[slot] = 0;
    if (pvkGetQueryPoolResults(s_vk.device, s_ptm.pool, slot * VK_PT_PASSES * 2u, n * 2u, sizeof t, t,
                               sizeof t[0], VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    for (u32 i = 0; i < n; i++) {
        const double ms = (double)(t[2u * i + 1u] - t[2u * i]) * s_gt.period_ms;
        if (t[2u * i + 1u] < t[2u * i] || ms > 1000.0) continue;
        u32 k = 0;
        while (k < s_ptm.nsum && (s_ptm.sum[k].rt != s_ptm.key[slot][i].rt || s_ptm.sum[k].order != i ||
                                  s_ptm.sum[k].flags != s_ptm.key[slot][i].flags)) k++;
        if (k == 64u) continue;
        if (k == s_ptm.nsum) {
            s_ptm.nsum++; s_ptm.sum[k].count = 0; s_ptm.sum[k].ms = 0.0;
            s_ptm.sum[k].rt = s_ptm.key[slot][i].rt; s_ptm.sum[k].order = i; s_ptm.sum[k].flags = s_ptm.key[slot][i].flags;
        }
        s_ptm.sum[k].count++; s_ptm.sum[k].ms += ms;
    }
}
static void vk_ptm_report(u32 frames)
{
    if (s_ptm.on != 1) return;
    fprintf(stderr, "[gpu-pass] frames=%u", frames);
    for (u32 k = 0; k < s_ptm.nsum; k++)
        fprintf(stderr, " #%u:rt%u/%X=%.2fms*%.2f", s_ptm.sum[k].order, s_ptm.sum[k].rt, s_ptm.sum[k].flags,
                s_ptm.sum[k].ms / s_ptm.sum[k].count, (double)s_ptm.sum[k].count / frames);
    fprintf(stderr, "\n");
    s_ptm.nsum = 0;
}

/* PS3RECOMP_VK_DRAW_DUMP=<frame>: with the state of each draw of that frame, the
 * samples it passed to the colour target, as a multiple of the target's area.
 * With PS3RECOMP_ENG_CULL=2, every few frames from there on, whether the draws
 * the engine calls out of view passed any. (Both want PS3RECOMP_VK_DEAD_PASS=0.) */
static struct { VkQueryPool pool; u32 n, area[256]; int at, printed; } s_dq = { .at = -1 };
static void vk_dq_command_buffer(VkCommandBuffer cb)
{
    if (s_dq.at < 0) { const char* e = getenv("PS3RECOMP_VK_DRAW_DUMP"); s_dq.at = e ? atoi(e) : 0; }
    if (!s_dq.at || s_dq.printed) return;
    if (!s_dq.pool) {
        VkQueryPoolCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                     .queryType = VK_QUERY_TYPE_OCCLUSION, .queryCount = 256 };
        if (pvkCreateQueryPool(s_vk.device, &ci, NULL, &s_dq.pool) != VK_SUCCESS) { s_dq.at = 0; return; }
    }
    if (!s_dq.n && rsx_draw_engine_cull == 2 && (int)s_vk.presented > s_dq.at) s_dq.at = (int)s_vk.presented + 7;
    if (!s_dq.n && (int)s_vk.presented + 1 >= s_dq.at) pvkCmdResetQueryPool(cb, s_dq.pool, 0, 256);
    if (s_dq.n && (int)s_vk.presented > s_dq.at + 5) {
        u64 v[256]; double sum = 0;
        if (rsx_draw_engine_cull == 2) {     /* every draw counted was called out of view */
            static u32 frames, checked, wrong;
            if (pvkGetQueryPoolResults(s_vk.device, s_dq.pool, 0, s_dq.n, sizeof v, v, sizeof v[0], VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
                frames++;
                for (u32 i = 0; i < s_dq.n; i++) { checked++; wrong += v[i] != 0; }
                fprintf(stderr, "[cull-check] frame %d: %u frames, %u draws out of view, %u of them had pixels\n", s_dq.at, frames, checked, wrong);
            }
            s_dq.n = 0;
            s_dq.at = (int)s_vk.presented + 7;
            return;
        }
        s_dq.printed = 1;
        if (pvkGetQueryPoolResults(s_vk.device, s_dq.pool, 0, s_dq.n, sizeof v, v, sizeof v[0], VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
        for (u32 i = 0; i < s_dq.n; i++) { fprintf(stderr, "[draw-px] %u %.3f %llu\n", i, (double)v[i] / s_dq.area[i], (unsigned long long)v[i]); sum += (double)v[i] / s_dq.area[i]; }
        fprintf(stderr, "[draw-px] total %.2f target areas\n", sum);
    }
}
static int vk_dq_begin(VkCommandBuffer cb, u32 area)
{
    if (s_dq.at <= 0 || (int)s_vk.presented != s_dq.at || s_dq.n >= 256u || !s_dq.pool) return 0;
    if (rsx_draw_engine_cull == 2 && !rsx_draw_engine_out_of_view) return 0;
    s_dq.area[s_dq.n] = area ? area : 1u;
    pvkCmdBeginQuery(cb, s_dq.pool, s_dq.n, VK_QUERY_CONTROL_PRECISE_BIT);
    return 1;
}
static void vk_dq_end(VkCommandBuffer cb) { pvkCmdEndQuery(cb, s_dq.pool, s_dq.n++); }

static int vk_begin(void)
{
    if (s_eb_pending) vk_eng_flush();
    VK_CHECK(pvkResetCommandBuffer(s_vk.cmd, 0), "vkResetCommandBuffer");
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    VK_CHECK(pvkBeginCommandBuffer(s_vk.cmd, &bi), "vkBeginCommandBuffer");
    /* A present's copy may still be reading the surface this frame is about
     * to draw over: order everything here after it. Set only by a present,
     * which never runs alongside the walker's recording. */
    if (s_vk.present_order) { vk_cmd_after_everything(s_vk.cmd); s_vk.present_order = 0; }
    vk_gt_begin(s_vk.cmd, VK_GT_DRAW + (u32)s_cur);
    vk_ptm_command_buffer(s_vk.cmd);
    vk_dq_command_buffer(s_vk.cmd);
    return 0;
}

/* PS3RECOMP_VK_FPS=1: the walker's one-shot submissions per report interval
 * and the CPU time spent submitting them and blocked on their fences. */
static unsigned s_sync_n;
static double s_sync_submit_s, s_sync_wait_s;

/* Two recording slots (Vekta-style): submit a batch without waiting, record the
 * next into the other slot's command buffer / rings / descriptor pool while the
 * GPU runs it. A slot is waited before reuse. RSX_VK_SYNC=1 restores submit+wait.
 * Each submit signals `done`; present can wait those semaphores on the GPU
 * (PS3RECOMP_VK_DIRECT_PRESENT) instead of vk_slots_wait_all on the CPU. */
static struct {
    VkCommandBuffer cmd;
    VkFence         fence;
    VkSemaphore     done;
    int             done_armed;   /* signaled and not yet waited by present/reuse */
    vk_buffer       vb, ib, ub, sb;
#ifdef __ANDROID__
#define VK_DRAW_SLOTS 3
#else
#define VK_DRAW_SLOTS 2
#endif
    VkDescriptorPool pool;
    int             inflight;
    int             ready;
} s_slot[VK_DRAW_SLOTS];
static void vk_slot_wait_other(void);
static void vk_slots_wait_all(void);
static u32 vk_slots_collect_done(VkSemaphore* out, u32 cap);
/* Submission serials for a future converted-vertex cache (Vekta 2063). */
static struct { u64 next, done, slot[VK_DRAW_SLOTS]; } s_ser = { 1, 0, { 0 } };

static int vk_submit_and_wait(void)
{
    vk_gt_end(s_vk.cmd, VK_GT_DRAW + (u32)s_cur);
    VK_CHECK(pvkEndCommandBuffer(s_vk.cmd), "vkEndCommandBuffer");
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                        .commandBufferCount = 1, .pCommandBuffers = &s_vk.cmd };
    VK_CHECK(pvkResetFences(s_vk.device, 1, &s_vk.fence), "vkResetFences");
    const double t0 = s_vk.fps_on ? vk_now_seconds() : 0.0;
    VK_CHECK(vk_queue_submit(&si, s_vk.fence), "vkQueueSubmit");
    const u64 serial = s_ser.next++;
    const double t1 = s_vk.fps_on ? vk_now_seconds() : 0.0;
    VK_CHECK(vk_wait_fence(&s_vk.fence), "vkWaitForFences");
    if (s_vk.fps_on) {
        s_sync_n++;
        s_sync_submit_s += t1 - t0;
        s_sync_wait_s += vk_now_seconds() - t1;
    }
    /* Sync path still drains the other async slot so callers that assumed an
     * idle GPU after submit+wait keep that guarantee. */
    vk_slot_wait_other();
    vk_gt_collect(VK_GT_DRAW + (u32)s_cur); vk_ptm_collect((u32)s_cur);
    if (serial > s_ser.done) s_ser.done = serial;
    if (s_slot[s_cur].ready) s_slot[s_cur].inflight = 0;
    return 0;
}

/* Consume outstanding done-semaphores into `out` (for a GPU wait). Returns count.
 * Armed flags are cleared: the caller must submit a wait on each returned sem
 * before any later signal of the same sem. */
static u32 vk_slots_collect_done(VkSemaphore* out, u32 cap)
{
    u32 n = 0;
    for (int i = 0; i < VK_DRAW_SLOTS && n < cap; i++) {
        if (!s_slot[i].done_armed || !s_slot[i].done) continue;
        out[n++] = s_slot[i].done;
        s_slot[i].done_armed = 0;
    }
    return n;
}

static void vk_slot_wait_other(void)
{
    for (int o = 0; o < VK_DRAW_SLOTS; o++) {
        if (o == s_cur || !s_slot[o].inflight) continue;
        const double t0 = s_vk.fps_on ? vk_now_seconds() : 0.0;
        VK_HITCH(HT_FENCE, vk_wait_fence(&s_slot[o].fence));
        if (s_vk.fps_on) { s_sync_n++; s_sync_wait_s += vk_now_seconds() - t0; }
        s_slot[o].inflight = 0;
        vk_gt_collect(VK_GT_DRAW + (u32)o); vk_ptm_collect((u32)o);
        if (s_ser.slot[o] > s_ser.done) s_ser.done = s_ser.slot[o];
    }
    /* Fence wait does not unsignal the binary sem; present (or a reuse submit)
     * must still wait it. Leave done_armed set. */
}

static void vk_slots_wait_all(void)
{
    for (int i = 0; i < VK_DRAW_SLOTS; i++) {
        if (!s_slot[i].inflight) continue;
        const double t0 = s_vk.fps_on ? vk_now_seconds() : 0.0;
        VK_HITCH(HT_FENCE, vk_wait_fence(&s_slot[i].fence));
        if (s_vk.fps_on) { s_sync_n++; s_sync_wait_s += vk_now_seconds() - t0; }
        s_slot[i].inflight = 0;
        vk_gt_collect(VK_GT_DRAW + (u32)i); vk_ptm_collect((u32)i);
        if (s_ser.slot[i] > s_ser.done) s_ser.done = s_ser.slot[i];
    }
    /* CPU drain implies draw-done sems are satisfied; retire them with a
     * no-op queue wait so later submits can signal again cleanly. */
    VkSemaphore done[VK_DRAW_SLOTS];
    u32 n = vk_slots_collect_done(done, VK_DRAW_SLOTS);
    if (n) {
        VkPipelineStageFlags stages[VK_DRAW_SLOTS];
        for (u32 i = 0; i < n; i++) stages[i] = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        VkSubmitInfo si = {
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .waitSemaphoreCount = n, .pWaitSemaphores = done, .pWaitDstStageMask = stages,
        };
        (void)vk_queue_submit(&si, VK_NULL_HANDLE);
    }
}

/* Order this command buffer's use of an image after everything submitted
 * before it; from UNDEFINED it is also the one-time move to GENERAL. */
static void vk_barrier_image_on(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect,
                                VkImageLayout old_layout)
{
    VkImageMemoryBarrier b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        .oldLayout = old_layout, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img,
        .subresourceRange = { aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS },
    };
    pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                          VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

static void vk_barrier_image(VkImage img, VkImageAspectFlags aspect, VkImageLayout old_layout)
{
    vk_barrier_image_on(s_vk.cmd, img, aspect, old_layout);
}

/* ---------------------------------------------------------------------------
 * Texture unit 0
 * -------------------------------------------------------------------------*/
static void vk_write_texture_descriptor(void)
{
    VkDescriptorImageInfo ii = { .sampler = s_vk.sampler,
                                 .imageView = s_vk.tex_ready[0] ? s_vk.tex[0].view
                                                                : s_vk.dummy.view,
                                 .imageLayout = VK_IMAGE_LAYOUT_GENERAL };
    VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                               .dstSet = s_vk.desc_set, .dstBinding = 0,
                               .descriptorCount = 1,
                               .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                               .pImageInfo = &ii };
    pvkUpdateDescriptorSets(s_vk.device, 1, &w, 0, NULL);
}

/* Replace *dst with an RGBA8 image of `nlv` levels: level m is lw[m] x lh[m]
 * texels, tightly packed, the levels one after another in `rgba`. */
static int vk_upload_texture_levels(vk_image* dst, const u8* rgba,
                                    const u32* lw, const u32* lh, u32 nlv)
{
    VkBufferImageCopy regions[RSX_MAX_TEXTURE_LEVELS];
    if (!nlv || nlv > RSX_MAX_TEXTURE_LEVELS) return -1;
    VkDeviceSize total = 0;
    for (u32 m = 0; m < nlv; m++) {
        regions[m] = (VkBufferImageCopy){
            .bufferOffset = total,
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 },
            .imageExtent = { lw[m], lh[m], 1 },
        };
        total += (VkDeviceSize)lw[m] * lh[m] * 4u;
    }
    vk_buffer staging = {0};
    if (vk_create_host_buffer(&staging, total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        vk_destroy_buffer(&staging); return -1;
    }
    memcpy(staging.ptr, rgba, (size_t)total);
    vk_flush(&staging);

    vk_image fresh = {0};
    if (vk_create_image_levels(&fresh, VK_FORMAT_R8G8B8A8_UNORM, lw[0], lh[0], nlv,
                               VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                               VK_IMAGE_ASPECT_COLOR_BIT)) {
        vk_destroy_image(&fresh); vk_destroy_buffer(&staging); return -1;
    }
    int rc = vk_begin();
    if (!rc) {
        vk_barrier_image(fresh.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
        pvkCmdCopyBufferToImage(s_vk.cmd, staging.buf, fresh.img, VK_IMAGE_LAYOUT_GENERAL,
                                nlv, regions);
        rc = vk_submit_and_wait();
    }
    vk_destroy_buffer(&staging);
    if (rc) { vk_destroy_image(&fresh); return -1; }

    vk_destroy_image(dst);          /* idle: every submission is waited on */
    *dst = fresh;
    return 0;
}

static int vk_upload_texture(vk_image* dst, const u8* rgba, u32 w, u32 h)
{
    return vk_upload_texture_levels(dst, rgba, &w, &h, 1);
}

/* NV4097_SET_TEXTURE_ADDRESS wrap field, one per axis -- the table the Metal
 * backend and the live draw engine use: 1 WRAP, 2 MIRROR, 3 CLAMP_TO_EDGE,
 * 4 BORDER, 5 CLAMP, 6..8 MIRROR_ONCE. Vulkan 1.0 has MIRROR_CLAMP_TO_EDGE
 * only behind an extension, so the MIRROR_ONCE family clamps to edge here --
 * exact for texcoords in [0,1], the mirrored half is what is lost. */
static VkSamplerAddressMode vk_gcm_wrap(u32 w)
{
    switch (w & 0xFu) {
    case 1:  return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case 2:  return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case 4:  return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;      /* 3, 5..8, unset */
    }
}

/* A unit's sampler from its registers, decoded as the Metal backend's
 * samp_slot_for does: SET_TEXTURE_FILTER min at [18:16] (1 NEAREST,
 * 2 LINEAR, 3..6 the four nearest/linear x nearest/linear-mip pairs), mag at
 * [26:24]; SET_TEXTURE_CONTROL0 max LOD at [18:7], min LOD at [30:19], 4.8
 * fixed point. The LOD bias (FILTER [12:0]) is not applied, as in Metal.
 * VK_NULL_HANDLE on failure: the caller falls back to `sampler`. */
/* PS3RECOMP_VK_OUTPUT_FILTER: how the finished frame is scaled to the screen. */
static VkFilter vk_output_filter(void)
{
    return gfx_live(GFX_NEAREST) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
}

/* Forced anisotropic filtering, as on the desktop: only for filtered textures. */
static float vk_forced_aniso(int linear)
{
    return (s_vk.aniso_ok && s_vk.aniso_req >= 2 && linear) ? s_vk.aniso_applied : 1.0f;
}

static VkSampler vk_unit_sampler(const rsx_texture_state* t)
{
    const u32 minf = (t->filter >> 16) & 7u, magf = (t->filter >> 24) & 7u;
    const u32 lod  = (t->control0 >> 7) & 0xFFFFFFu;       /* max then min LOD */
    const u64 key  = (u64)minf | ((u64)magf << 3)
                   | ((u64)(t->address & 0x000F0F0Fu) << 6) | ((u64)lod << 26);
    for (u32 i = 0; i < s_vk.samp_count; i++)
        if (s_vk.samp_cache[i].key == key) return s_vk.samp_cache[i].s;
    if (s_vk.samp_count >= VK_SAMPLER_CACHE) return VK_NULL_HANDLE;

    const float aniso = vk_forced_aniso(magf == 2 || minf == 2 || minf == 4 || minf == 6);
    const int mip_present = (minf >= 3);
    const int mip_linear  = (minf == 5 || minf == 6);
    /* A min filter with no mip term samples level 0 only: pin the range. */
    const float min_lod = (float)((t->control0 >> 19) & 0xFFFu) / 256.0f;
    float max_lod = mip_present ? (float)((t->control0 >> 7) & 0xFFFu) / 256.0f : 0.0f;
    if (max_lod < min_lod) max_lod = min_lod;
    VkSamplerCreateInfo sci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .anisotropyEnable = aniso >= 2.0f, .maxAnisotropy = aniso,
        .magFilter = (magf == 2) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .minFilter = (minf == 2 || minf == 4 || minf == 6) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .mipmapMode = mip_linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = vk_gcm_wrap(t->address),
        .addressModeV = vk_gcm_wrap(t->address >> 8),
        .addressModeW = vk_gcm_wrap(t->address >> 16),
        .minLod = min_lod, .maxLod = max_lod,
        .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK,
    };
    VkSampler smp = VK_NULL_HANDLE;
    if (pvkCreateSampler(s_vk.device, &sci, NULL, &smp) != VK_SUCCESS) return VK_NULL_HANDLE;
    s_vk.samp_cache[s_vk.samp_count].key = key;
    s_vk.samp_cache[s_vk.samp_count].s   = smp;
    s_vk.samp_count++;
    return smp;
}

/* One level of a guest texture into tightly packed RGBA8, with the null
 * backend's decode (rsx_null_backend.c, nullsw_bind_texture): formats that
 * decode to fewer than four bytes are splayed, alpha forced opaque. */
static int vk_decode_level_rgba8(u8* dst, const u8* src, u32 w, u32 h,
                                 const rsx_tex_layout* tl)
{
    const u32 pitch = w * 4u;
    if (tl->fmt == RSX_TEXFMT_R8G8B8A8) {
        rsx_texture_decode(dst, pitch, src, w, h, tl, rsx_texture_argb_is_rgba());
        return 0;
    }
    const u32 srcp = tl->row_bytes;
    u8* tmp = (u8*)malloc((size_t)srcp * h);
    if (!tmp) return -1;
    rsx_texture_decode(tmp, srcp, src, w, h, tl, 0);
    for (u32 y = 0; y < h; y++)
        for (u32 x = 0; x < w; x++) {
            const u8* sp = tmp + (size_t)y * srcp + (size_t)x * tl->bytes_per_texel;
            u8* dp = dst + (size_t)y * pitch + (size_t)x * 4u;
            dp[0] = sp[0];
            dp[1] = tl->bytes_per_texel > 1 ? sp[1] : sp[0];
            dp[2] = tl->bytes_per_texel > 2 ? sp[2] : sp[0];
            dp[3] = 255;
        }
    free(tmp);
    return 0;
}

/* Unit `unit` has nothing usable bound. The fallback path's descriptor only
 * ever shows unit 0, so only that one needs rewriting. */
static void vk_tex_off(u32 unit)
{
    s_vk.tex_ready[unit] = 0;
    s_vk.tex_sampler[unit] = VK_NULL_HANDLE;
    if (unit == 0) vk_write_texture_descriptor();
}

/* Same decode as the headless null backend (rsx_null_backend.c,
 * nullsw_bind_texture), so both backends sample identical texels. */
static void vk_cb_bind_texture(void* ud, u32 unit, const rsx_texture_state* t)
{
    (void)ud;
    if (unit >= RSX_MAX_TEXTURES || !t || !s_vk.device) return;
    if (!(t->control0 & 0x80000000u) || !t->offset) { vk_tex_off(unit); return; }

    u32 w = (t->image_rect >> 16) & 0xFFFFu;
    u32 h =  t->image_rect        & 0xFFFFu;
    if (!w || !h || w > 4096u || h > 4096u) { vk_tex_off(unit); return; }

    u32 ea = cellGcmResolveLocated((t->format & 3u) == 1u, t->offset);
    if (!vm_base || ea == 0xFFFFFFFFu) { vk_tex_off(unit); return; }
    const u32 fmt = (t->format >> 8) & 0xFFu;

    /* The whole mip chain, as the Metal backend reads it: SET_TEXTURE_FORMAT's
     * level count above bit 15 and SET_TEXTURE_CONTROL3's row pitch, laid out
     * by the shared rsx_texture_mip_chain() (which clamps the count to what
     * the dimensions allow). Cube maps are not handled yet: face 0 only. */
    const u32 levels    = (t->format >> 16) & 0xFFFFu;
    const u32 row_pitch = t->control3 & 0xFFFFFu;
    rsx_tex_level lv[RSX_MAX_TEXTURE_LEVELS];
    const u32 nlv = rsx_texture_mip_chain(fmt, w, h, levels, row_pitch, lv);
    if (!nlv || lv[0].tl.compressed) { vk_tex_off(unit); return; }   /* no BC path yet */

    size_t total = 0, off[RSX_MAX_TEXTURE_LEVELS];
    u32 lw[RSX_MAX_TEXTURE_LEVELS], lh[RSX_MAX_TEXTURE_LEVELS];
    for (u32 m = 0; m < nlv; m++) {
        off[m] = total;
        lw[m] = lv[m].w; lh[m] = lv[m].h;
        total += (size_t)lv[m].w * lv[m].h * 4u;
    }
    u8* buf = (u8*)malloc(total);
    if (!buf) { vk_tex_off(unit); return; }
    for (u32 m = 0; m < nlv; m++)
        if (vk_decode_level_rgba8(buf + off[m], vm_base + ea + lv[m].offset,
                                  lv[m].w, lv[m].h, &lv[m].tl)) {
            free(buf); vk_tex_off(unit); return;
        }
    s_vk.tex_ready[unit] = vk_upload_texture_levels(&s_vk.tex[unit], buf, lw, lh, nlv) == 0;
    free(buf);
    s_vk.tex_sampler[unit] = s_vk.tex_ready[unit] ? vk_unit_sampler(t) : VK_NULL_HANDLE;
    if (unit == 0) vk_write_texture_descriptor();
}

/* ---------------------------------------------------------------------------
 * Render pass, framebuffer, pipelines
 * -------------------------------------------------------------------------*/
static u32 vk_probe(void);
static int vk_pick_depth_format(void)
{
    /* Keep stencil support and prefer D32: depth snapshots and readback
     * require a depth aspect that copies out as 32-bit floats. */
    static const VkFormat candidates[] = {
#ifdef __ANDROID__
        VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT,
#else
        VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT,
#endif
        VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D16_UNORM
    };
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                      VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    for (size_t i = 0; i < sizeof candidates / sizeof candidates[0]; i++) {
        VkFormatProperties fp;
        if ((vk_probe() & 8u) && candidates[i] == VK_FORMAT_D32_SFLOAT_S8_UINT) continue;  /* measuring */
        pvkGetPhysicalDeviceFormatProperties(s_vk.phys, candidates[i], &fp);
        if ((fp.optimalTilingFeatures & need) == need) {
            s_vk.depth_format = candidates[i]; goto chosen;
        }
    }
    /* TRANSFER_DST is a 1.1 format feature bit; 1.0 drivers may not report
     * it although clears work. Retry on the attachment bit alone. */
    for (size_t i = 0; i < sizeof candidates / sizeof candidates[0]; i++) {
        VkFormatProperties fp;
        pvkGetPhysicalDeviceFormatProperties(s_vk.phys, candidates[i], &fp);
        if (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
            s_vk.depth_format = candidates[i]; goto chosen;
        }
    }
    VK_LOG("no usable depth format\n");
    return -1;
chosen:
    s_vk.depth_aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    if (s_vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
        s_vk.depth_format == VK_FORMAT_D24_UNORM_S8_UINT)
        s_vk.depth_aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
    return 0;
}

static int vk_create_render_pass(void)
{
    VkAttachmentDescription att[2] = {
        { .format = VK_FORMAT_R8G8B8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT,
          .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
          .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
          .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
          .initialLayout = VK_IMAGE_LAYOUT_GENERAL, .finalLayout = VK_IMAGE_LAYOUT_GENERAL },
        { .format = s_vk.depth_format, .samples = VK_SAMPLE_COUNT_1_BIT,
          .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
          .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD,     /* ignored without stencil */
          .stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE,
          .initialLayout = VK_IMAGE_LAYOUT_GENERAL, .finalLayout = VK_IMAGE_LAYOUT_GENERAL },
    };
    VkAttachmentReference cref = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkAttachmentReference dref = { 1, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                 .colorAttachmentCount = 1, .pColorAttachments = &cref,
                                 .pDepthStencilAttachment = &dref };
    VkRenderPassCreateInfo rci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                   .attachmentCount = 2, .pAttachments = att,
                                   .subpassCount = 1, .pSubpasses = &sub };
    VK_CHECK(pvkCreateRenderPass(s_vk.device, &rci, NULL, &s_vk.render_pass), "vkCreateRenderPass");

    VkImageView views[2] = { s_vk.color.view, s_vk.depth.view };
    VkFramebufferCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                    .renderPass = s_vk.render_pass, .attachmentCount = 2,
                                    .pAttachments = views, .width = s_vk.width,
                                    .height = s_vk.height, .layers = 1 };
    VK_CHECK(pvkCreateFramebuffer(s_vk.device, &fci, NULL, &s_vk.framebuffer), "vkCreateFramebuffer");
    return 0;
}

static int vk_create_shader(const uint32_t* code, size_t bytes, VkShaderModule* out)
{
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                    .codeSize = bytes, .pCode = code };
    VK_CHECK(pvkCreateShaderModule(s_vk.device, &ci, NULL, out), "vkCreateShaderModule");
    return 0;
}

static int vk_create_pipeline_objects(void)
{
    if (vk_create_shader(rsx_vk_fallback_vert_spv, sizeof rsx_vk_fallback_vert_spv, &s_vk.vs) ||
        vk_create_shader(rsx_vk_fallback_frag_spv, sizeof rsx_vk_fallback_frag_spv, &s_vk.fs))
        return -1;

    VkDescriptorSetLayoutBinding bind = {
        .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT };
    VkDescriptorSetLayoutCreateInfo lci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1, .pBindings = &bind };
    VK_CHECK(pvkCreateDescriptorSetLayout(s_vk.device, &lci, NULL, &s_vk.set_layout),
             "vkCreateDescriptorSetLayout");

    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 };
    VkDescriptorPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                       .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps };
    VK_CHECK(pvkCreateDescriptorPool(s_vk.device, &pci, NULL, &s_vk.desc_pool), "vkCreateDescriptorPool");
    VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                        .descriptorPool = s_vk.desc_pool,
                                        .descriptorSetCount = 1, .pSetLayouts = &s_vk.set_layout };
    VK_CHECK(pvkAllocateDescriptorSets(s_vk.device, &dai, &s_vk.desc_set), "vkAllocateDescriptorSets");

    VkPushConstantRange pcr = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int32_t) };
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                        .setLayoutCount = 1, .pSetLayouts = &s_vk.set_layout,
                                        .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
    VK_CHECK(pvkCreatePipelineLayout(s_vk.device, &plci, NULL, &s_vk.pipe_layout),
             "vkCreatePipelineLayout");

    /* Nearest + repeat: the null backend's point sample with wrapping. */
    VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
                                .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                .maxLod = 0.0f };
    VK_CHECK(pvkCreateSampler(s_vk.device, &sci, NULL, &s_vk.sampler), "vkCreateSampler");

    /* A 1x1 magenta dummy keeps the descriptor valid before any bind --
     * the same "not bound" colour the null backend's sampler returns. */
    static const u8 magenta[4] = { 0xFF, 0x00, 0xFF, 0xFF };
    if (vk_upload_texture(&s_vk.dummy, magenta, 1, 1)) return -1;
    vk_write_texture_descriptor();
    return 0;
}

/* NV4097 depth function is the GL enum 0x200 NEVER .. 0x207 ALWAYS, which is
 * VkCompareOp 0..7 in the same order. Anything else passes, as in the null
 * and D3D12 backends (including the 1 rsx_state_init seeds). */
static u32 vk_compare_slot(u32 gl_func)
{
    return (gl_func >= 0x200u && gl_func <= 0x207u) ? gl_func - 0x200u
                                                    : (u32)VK_COMPARE_OP_ALWAYS;
}

static VkPipeline vk_get_pipeline(int ztest, int zwrite, u32 cmp)
{
    u32 slot = ((u32)ztest * 2u + (u32)zwrite) * 8u + cmp;
    if (s_vk.pipelines[slot]) return s_vk.pipelines[slot];

    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = s_vk.vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = s_vk.fs, .pName = "main" },
    };
    VkVertexInputBindingDescription vb = { 0, sizeof(vk_vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription va[3] = {
        { 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(vk_vertex, pos) },
        { 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(vk_vertex, col) },
        { 2, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(vk_vertex, uv)  },
    };
    VkPipelineVertexInputStateCreateInfo vi = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &vb,
        .vertexAttributeDescriptionCount = 3, .pVertexAttributeDescriptions = va };
    VkPipelineInputAssemblyStateCreateInfo ia = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1 };
    /* No culling: the null backend fills both windings. */
    VkPipelineRasterizationStateCreateInfo rs = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo ds = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = ztest ? VK_TRUE : VK_FALSE,
        .depthWriteEnable = zwrite ? VK_TRUE : VK_FALSE,
        .depthCompareOp = (VkCompareOp)cmp };
    VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xF };
    VkPipelineColorBlendStateCreateInfo cb = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &cba };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo gci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &vi,
        .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
        .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &cb,
        .pDynamicState = &dy, .layout = s_vk.pipe_layout, .renderPass = s_vk.render_pass,
        .subpass = 0 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = pvkCreateGraphicsPipelines(s_vk.device, s_vk.pipe_cache, 1, &gci, NULL, &p);
    if (r != VK_SUCCESS) { VK_LOG("vkCreateGraphicsPipelines failed (%d)\n", (int)r); return VK_NULL_HANDLE; }
    s_vk.pipelines[slot] = p;
    return p;
}

/* ---------------------------------------------------------------------------
 * Draw path
 * -------------------------------------------------------------------------*/
static void vk_cb_track_state(void* ud, const rsx_state* state)
{
    (void)ud; s_vk.state = state;
}

static int vk_push_vertex(const float pos[4], const float col[4], const float uv[4])
{
    if (s_vk.cpu_count == s_vk.cpu_cap) {
        size_t cap = s_vk.cpu_cap ? s_vk.cpu_cap * 2 : 1024;
        vk_vertex* n = (vk_vertex*)realloc(s_vk.cpu_verts, cap * sizeof *n);
        if (!n) return -1;
        s_vk.cpu_verts = n; s_vk.cpu_cap = cap;
    }
    vk_vertex* v = &s_vk.cpu_verts[s_vk.cpu_count++];
    memcpy(v->pos, pos, sizeof v->pos);
    memcpy(v->col, col, sizeof v->col);
    v->uv[0] = uv[0]; v->uv[1] = uv[1];
    return 0;
}

/* One triangle, colour from its first vertex (the null backend's flat shade). */
static void vk_emit_tri(const rsx_state* st, u32 i0, u32 i1, u32 i2)
{
    float p[3][4], uv[3][4], col[4];
    rsx_fetch_attrib(st, 0, i0, p[0]);
    rsx_fetch_attrib(st, 0, i1, p[1]);
    rsx_fetch_attrib(st, 0, i2, p[2]);
    rsx_fetch_attrib(st, 3, i0, col);
    rsx_fetch_attrib(st, 8, i0, uv[0]);
    rsx_fetch_attrib(st, 8, i1, uv[1]);
    rsx_fetch_attrib(st, 8, i2, uv[2]);
    for (int k = 0; k < 3; k++) vk_push_vertex(p[k], col, uv[k]);
}

/* Called once per expanded triangle: the fixed-function path records the
 * null backend's flat-shaded vertex, the guest path all sixteen attributes. */
typedef void (*vk_tri_fn)(const rsx_state* st, u32 i0, u32 i1, u32 i2);

/* Primitive expansion, identical to the null backend's draw_prim(). */
static void vk_expand(const rsx_state* st, u32 prim, u32 first, u32 count, vk_tri_fn emit)
{
    switch (prim) {
    case RSX_PRIMITIVE_TRIANGLES:
        for (u32 i = 0; i + 2 < count; i += 3) emit(st, first + i, first + i + 1, first + i + 2);
        break;
    case RSX_PRIMITIVE_TRIANGLE_STRIP:
        for (u32 i = 0; i + 2 < count; i++)
            emit(st, first + i, first + i + 1 + (i & 1), first + i + 2 - (i & 1));
        break;
    case RSX_PRIMITIVE_TRIANGLE_FAN:
    case RSX_PRIMITIVE_POLYGON:
        for (u32 i = 1; i + 1 < count; i++) emit(st, first, first + i, first + i + 1);
        break;
    case RSX_PRIMITIVE_QUADS:
        for (u32 i = 0; i + 3 < count; i += 4) {
            emit(st, first + i, first + i + 1, first + i + 2);
            emit(st, first + i, first + i + 2, first + i + 3);
        }
        break;
    case RSX_PRIMITIVE_QUAD_STRIP:
        for (u32 i = 0; i + 3 < count; i += 2) {
            emit(st, first + i, first + i + 1, first + i + 3);
            emit(st, first + i, first + i + 3, first + i + 2);
        }
        break;
    default:
        break;   /* points and lines: no coverage, as in the null backend */
    }
}

static int vk_ensure_vertex_buffer(VkDeviceSize bytes)
{
    if (s_vk.vertices.buf && s_vk.vertices.size >= bytes) return 0;
    VkDeviceSize size = s_vk.vertices.size ? s_vk.vertices.size : 64 * 1024;
    while (size < bytes) size *= 2;
    vk_destroy_buffer(&s_vk.vertices);   /* idle: every submission is waited on */
    if (vk_create_host_buffer(&s_vk.vertices, size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return -1;
    if (!s_vk.vertices.coherent)
        VK_LOG("vertex memory is host-visible non-coherent; writes will be flushed\n");
    return 0;
}

/* ---------------------------------------------------------------------------
 * Guest programs (stage V3)
 *
 * With the HLSL -> SPIR-V translator built and PS3RECOMP_VK_GUEST_PROGRAMS=1,
 * a draw runs the guest's own vertex and fragment programs, as the Metal
 * backend's guest path does and keyed the same way: decompiled to HLSL by the
 * shared decompilers, translated by rsx_shader_spirv.cpp, cached per program.
 * Constants use the Metal/D3D12 layout: VPConst is the 512 transform
 * constants plus the viewport epilogue, PSConstants the fragment program's
 * inline constants plus fp_alpha.
 *
 * Vertices are still fetched and expanded on the CPU through the shared
 * rsx_fetch_attrib(), now all sixteen attributes (a disabled one reads its
 * constant register, as on the hardware). Every RSX vertex format therefore
 * arrives as float4, and the pipeline has one fixed input layout: location n
 * is attribute n, which is what the vertex decompiler declares.
 *
 * A program that needs a cube map or a vertex texture falls back to the
 * fixed-function path, with a message. Not honoured on this path yet: the RSX
 * viewport and scissor (the whole target is used, as on the fallback path),
 * blending, stencil, culling, per-unit sampler state.
 * -------------------------------------------------------------------------*/
#define VK_VP_CACHE      256
#define VK_FP_CACHE      512
#define VK_GPIPE_CACHE   512
#define VK_FP_MAX_BYTES  4096u              /* bound on a fragment program, as Metal/D3D12 */
#define VK_HLSL_BYTES    (256u * 1024u)
#define VK_SPV_WORDS     (256u * 1024u)
#define VK_VPCONST_BYTES ((RSX_MAX_VERTEX_CONSTANTS + 2u) * 16u)
#define VK_GUEST_ATTRS   16u
#define VK_GUEST_FLOATS  (VK_GUEST_ATTRS * 4u)   /* per vertex */

typedef struct { u32 hash; VkShaderModule mod; } vk_vp_entry;
typedef struct { u64 key; VkShaderModule mod; u32 nconst; } vk_fp_entry;
typedef struct { int vs, fs; u32 depth_key; VkPipeline pipe; } vk_gpipe_entry;

static struct {
    int                   on;
    char*                 hlsl;
    u32*                  spv;
    char                  log[4096];
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout      pipe_layout;
    VkDescriptorPool      pool;
    VkDescriptorSet       set;
    vk_buffer             ubo;              /* VPConst at 0, PSConstants at ps_off */
    VkDeviceSize          ps_off;
    VkDeviceSize          max_ubo_range;
    vk_buffer             vertices;
    float*                cpu;
    size_t                cpu_cap, cpu_count;   /* in vertices */
    vk_vp_entry           vp[VK_VP_CACHE];     u32 vp_count;
    vk_fp_entry           fp[VK_FP_CACHE];     u32 fp_count;
    vk_gpipe_entry        pipes[VK_GPIPE_CACHE]; u32 pipe_count;
    rsx_fp_constant_block consts;
    u32                   draws, last_draws;
    u32                   warned;
} s_g;

int rsx_vulkan_backend_guest_programs(void)
{
    const char* v = getenv("PS3RECOMP_VK_GUEST_PROGRAMS");
    return rsx_hlsl_to_spirv_available() && v && v[0] && v[0] != '0';
}

static u32 vk_fnv1a32(const u8* p, u32 n)
{
    u32 h = 2166136261u;
    for (u32 i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static u64 vk_fnv1a64(const void* d, size_t n, u64 h)
{
    const u8* p = (const u8*)d;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

/* Built from the registers, as the Metal and D3D12 backends do. */
static u32 vk_cube_mask(const rsx_state* st)
{
    u32 m = 0;
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
        const rsx_texture_state* t = &st->textures[u];
        const u32 w = (t->image_rect >> 16) & 0xFFFFu, h = t->image_rect & 0xFFFFu;
        if ((t->control0 & 0x80000000u) && (t->format & 4u) && w && w == h) m |= 1u << u;
    }
    return m;
}

static u32 vk_vtex_mask(const rsx_state* st)
{
    u32 m = 0;
    for (u32 u = 0; u < RSX_MAX_VERTEX_TEXTURES; u++)
        if (st->vertex_textures[u].control0 & 0x80000000u) m |= 1u << u;
    return m;
}

static VkShaderModule vk_guest_module(const char* what, int stage)
{
    u32 n = 0;
    if (rsx_hlsl_to_spirv(s_g.hlsl, stage, s_g.spv, VK_SPV_WORDS, &n,
                          s_g.log, sizeof s_g.log) != 0) {
        VK_LOG("%s: %s\n", what, s_g.log);
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                    .codeSize = (size_t)n * 4u, .pCode = s_g.spv };
    VkShaderModule m = VK_NULL_HANDLE;
    if (pvkCreateShaderModule(s_vk.device, &ci, NULL, &m) != VK_SUCCESS) {
        VK_LOG("%s: vkCreateShaderModule failed\n", what);
        return VK_NULL_HANDLE;
    }
    return m;
}

/* The vertex program, keyed on its own bytes to its end bit (as Metal). */
static int vk_vp_slot(const rsx_state* st)
{
    if (st->vp_ucode_bytes < 16) return -1;
    u32 vstart = st->transform_program_start * 16u;
    if (vstart >= st->vp_ucode_bytes) vstart = 0;
    const u8* uc = st->vp_ucode + vstart;
    const u32 avail = st->vp_ucode_bytes - vstart;
    const u32 instrs = rsx_vp_program_size_instrs(uc, avail);
    const u32 len = instrs ? instrs * 16u : avail;
    const u32 hash = vk_fnv1a32(uc, len);
    for (u32 i = 0; i < s_g.vp_count; i++)
        if (s_g.vp[i].hash == hash) return s_g.vp[i].mod ? (int)i : -1;
    if (s_g.vp_count >= VK_VP_CACHE) return -1;

    char what[64];
    snprintf(what, sizeof what, "vertex program %08X", hash);
    VkShaderModule m = VK_NULL_HANDLE;
    const int ni = rsx_vp_decompile_ex(uc, len, 0, s_g.hlsl, VK_HLSL_BYTES);
    if (ni <= 0) VK_LOG("%s: decompile failed (%d)\n", what, ni);
    else         m = vk_guest_module(what, RSX_SHADER_STAGE_VERTEX);
    if (s_g.vp_count < 32)
        VK_LOG("%s: %d instrs -> %s\n", what, ni, m ? "ok" : "FAILED (fixed-function instead)");
    const int slot = (int)s_g.vp_count++;
    s_g.vp[slot].hash = hash;
    s_g.vp[slot].mod  = m;
    return m ? slot : -1;
}

/* The fragment program, resolved and keyed as the Metal backend's
 * fp_slot_for: structure (inline constants live in PSConstants), export
 * width, and the alpha test patched into the source. No cube units here --
 * the caller has already sent those to the fixed-function path. */
static int vk_fp_slot(const rsx_state* st, const u8** uc)
{
    if (!vm_base || st->shader_program == 0) return -1;
    const u32 off = cellGcmResolveLocated((st->shader_program & 3u) == 1u,
                                          st->shader_program & ~3u);
    if (off == 0xFFFFFFFFu) return -1;
    *uc = vm_base + off;
    u64 key = rsx_fp_structural_hash(*uc, VK_FP_MAX_BYTES, 1469598103934665603ull);
    if (!key) return -1;                       /* malformed or unterminated */
    const u32 ctrl     = st->shader_control;
    const u32 ctrl_key = ctrl & CELL_GCM_SHADER_CONTROL_32_BITS_EXPORTS;
    const u32 alpha_en = (st->alpha_test_enable && st->alpha_func != 0x0207u) ? 1u : 0u;
    const u32 alpha_fn = alpha_en ? st->alpha_func : 0u;
    key = vk_fnv1a64(&ctrl_key, sizeof ctrl_key, key);
    key = vk_fnv1a64(&alpha_en, sizeof alpha_en, key);
    key = vk_fnv1a64(&alpha_fn, sizeof alpha_fn, key);
    for (u32 i = 0; i < s_g.fp_count; i++)
        if (s_g.fp[i].key == key) return s_g.fp[i].mod ? (int)i : -1;
    if (s_g.fp_count >= VK_FP_CACHE) return -1;

    char what[64];
    snprintf(what, sizeof what, "fragment program %016llX", (unsigned long long)key);
    VkShaderModule m = VK_NULL_HANDLE;
    u32 nconst = 0;
    int ni = rsx_fp_decompile_buffered_ex(*uc, VK_FP_MAX_BYTES, ctrl, 0,
                                          s_g.hlsl, VK_HLSL_BYTES, &nconst);
    if (ni > 0 && alpha_en &&
        rsx_fp_apply_alpha_test_buffered(s_g.hlsl, VK_HLSL_BYTES, st->alpha_func) < 0)
        ni = -1;
    if (ni <= 0) VK_LOG("%s: decompile failed (%d)\n", what, ni);
    else         m = vk_guest_module(what, RSX_SHADER_STAGE_FRAGMENT);
    if (s_g.fp_count < 32)
        VK_LOG("%s: %d instrs, %u constants -> %s\n", what, ni, nconst,
               m ? "ok" : "FAILED (fixed-function instead)");
    const int slot = (int)s_g.fp_count++;
    s_g.fp[slot].key    = key;
    s_g.fp[slot].mod    = m;
    s_g.fp[slot].nconst = nconst;
    return m ? slot : -1;
}

static VkPipeline vk_guest_pipeline(int vs, int fs, int ztest, int zwrite, u32 cmp)
{
    const u32 dkey = (u32)ztest | ((u32)zwrite << 1) | (cmp << 2);
    for (u32 i = 0; i < s_g.pipe_count; i++)
        if (s_g.pipes[i].vs == vs && s_g.pipes[i].fs == fs && s_g.pipes[i].depth_key == dkey)
            return s_g.pipes[i].pipe;
    if (s_g.pipe_count >= VK_GPIPE_CACHE) return VK_NULL_HANDLE;

    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = s_g.vp[vs].mod, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = s_g.fp[fs].mod, .pName = "main" },
    };
    VkVertexInputBindingDescription vb = { 0, VK_GUEST_FLOATS * 4u, VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription va[VK_GUEST_ATTRS];
    for (u32 a = 0; a < VK_GUEST_ATTRS; a++) {
        va[a].location = a;
        va[a].binding  = 0;
        va[a].format   = VK_FORMAT_R32G32B32A32_SFLOAT;
        va[a].offset   = a * 16u;
    }
    VkPipelineVertexInputStateCreateInfo vi = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &vb,
        .vertexAttributeDescriptionCount = VK_GUEST_ATTRS, .pVertexAttributeDescriptions = va };
    VkPipelineInputAssemblyStateCreateInfo ia = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo ds = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = ztest ? VK_TRUE : VK_FALSE,
        .depthWriteEnable = zwrite ? VK_TRUE : VK_FALSE,
        .depthCompareOp = (VkCompareOp)cmp };
    VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xF };
    VkPipelineColorBlendStateCreateInfo cb = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &cba };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo gci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &vi,
        .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
        .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &cb,
        .pDynamicState = &dy, .layout = s_g.pipe_layout, .renderPass = s_vk.render_pass,
        .subpass = 0 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = pvkCreateGraphicsPipelines(s_vk.device, s_vk.pipe_cache, 1, &gci, NULL, &p);
    if (r != VK_SUCCESS) {
        VK_LOG("guest pipeline: vkCreateGraphicsPipelines failed (%d)\n", (int)r);
        return VK_NULL_HANDLE;
    }
    vk_gpipe_entry* e = &s_g.pipes[s_g.pipe_count++];
    e->vs = vs; e->fs = fs; e->depth_key = dkey; e->pipe = p;
    return p;
}

/* One vertex: all sixteen attributes as float4, attribute n at float 4n. */
static int vk_guest_push(const rsx_state* st, u32 idx)
{
    if (s_g.cpu_count == s_g.cpu_cap) {
        size_t cap = s_g.cpu_cap ? s_g.cpu_cap * 2 : 1024;
        float* n = (float*)realloc(s_g.cpu, cap * VK_GUEST_FLOATS * sizeof(float));
        if (!n) return -1;
        s_g.cpu = n; s_g.cpu_cap = cap;
    }
    float* v = s_g.cpu + s_g.cpu_count * VK_GUEST_FLOATS;
    for (u32 a = 0; a < VK_GUEST_ATTRS; a++) rsx_fetch_attrib(st, (int)a, idx, v + a * 4u);
    s_g.cpu_count++;
    return 0;
}

static void vk_guest_tri(const rsx_state* st, u32 i0, u32 i1, u32 i2)
{
    vk_guest_push(st, i0);
    vk_guest_push(st, i1);
    vk_guest_push(st, i2);
}

static int vk_guest_init(void)
{
    if (!rsx_vulkan_backend_guest_programs()) return 0;
    s_g.hlsl = (char*)malloc(VK_HLSL_BYTES);
    s_g.spv  = (u32*)malloc(VK_SPV_WORDS * sizeof(u32));
    if (!s_g.hlsl || !s_g.spv) { VK_LOG("guest programs: out of memory\n"); return -1; }

    VkPhysicalDeviceProperties p;
    pvkGetPhysicalDeviceProperties(s_vk.phys, &p);
    s_g.max_ubo_range = p.limits.maxUniformBufferRange;
    VkDeviceSize align = p.limits.minUniformBufferOffsetAlignment;
    if (align == 0) align = 256;
    s_g.ps_off = (VK_VPCONST_BYTES + align - 1u) / align * align;
    if (VK_VPCONST_BYTES > s_g.max_ubo_range) {
        VK_LOG("guest programs: maxUniformBufferRange %llu < VPConst\n",
               (unsigned long long)s_g.max_ubo_range);
        return -1;
    }

    const VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutBinding b[4] = {
        { RSX_SPIRV_VPCONST_BINDING, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both, NULL },
        { RSX_SPIRV_PSCONST_BINDING, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both, NULL },
        { RSX_SPIRV_TEXTURE_BINDING, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, RSX_MAX_TEXTURES,
          VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { RSX_SPIRV_SAMPLER_BINDING, VK_DESCRIPTOR_TYPE_SAMPLER, RSX_MAX_TEXTURES,
          VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
    };
    VkDescriptorSetLayoutCreateInfo lci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 4, .pBindings = b };
    VK_CHECK(pvkCreateDescriptorSetLayout(s_vk.device, &lci, NULL, &s_g.set_layout),
             "vkCreateDescriptorSetLayout(guest)");
    VkDescriptorPoolSize ps[3] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, RSX_MAX_TEXTURES },
        { VK_DESCRIPTOR_TYPE_SAMPLER, RSX_MAX_TEXTURES },
    };
    VkDescriptorPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                       .maxSets = 1, .poolSizeCount = 3, .pPoolSizes = ps };
    VK_CHECK(pvkCreateDescriptorPool(s_vk.device, &pci, NULL, &s_g.pool),
             "vkCreateDescriptorPool(guest)");
    VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                        .descriptorPool = s_g.pool, .descriptorSetCount = 1,
                                        .pSetLayouts = &s_g.set_layout };
    VK_CHECK(pvkAllocateDescriptorSets(s_vk.device, &dai, &s_g.set), "vkAllocateDescriptorSets(guest)");
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                        .setLayoutCount = 1, .pSetLayouts = &s_g.set_layout };
    VK_CHECK(pvkCreatePipelineLayout(s_vk.device, &plci, NULL, &s_g.pipe_layout),
             "vkCreatePipelineLayout(guest)");
    if (vk_create_host_buffer(&s_g.ubo,
                              s_g.ps_off + (RSX_FP_MAX_INLINE_CONSTANTS + 1u) * 16u,
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)) {
        VK_LOG("guest programs: no host-visible uniform memory\n");
        return -1;
    }
    s_g.on = 1;
    VK_LOG("guest programs: on (HLSL -> SPIR-V through glslang) ubo_coherent=%d\n", s_g.ubo.coherent);
    return 0;
}

static void vk_guest_shutdown(void)
{
    if (s_vk.device) {
        for (u32 i = 0; i < s_g.pipe_count; i++)
            if (s_g.pipes[i].pipe) pvkDestroyPipeline(s_vk.device, s_g.pipes[i].pipe, NULL);
        for (u32 i = 0; i < s_g.vp_count; i++)
            if (s_g.vp[i].mod) pvkDestroyShaderModule(s_vk.device, s_g.vp[i].mod, NULL);
        for (u32 i = 0; i < s_g.fp_count; i++)
            if (s_g.fp[i].mod) pvkDestroyShaderModule(s_vk.device, s_g.fp[i].mod, NULL);
        if (s_g.pipe_layout) pvkDestroyPipelineLayout(s_vk.device, s_g.pipe_layout, NULL);
        if (s_g.pool)        pvkDestroyDescriptorPool(s_vk.device, s_g.pool, NULL);
        if (s_g.set_layout)  pvkDestroyDescriptorSetLayout(s_vk.device, s_g.set_layout, NULL);
        vk_destroy_buffer(&s_g.ubo);
        vk_destroy_buffer(&s_g.vertices);
    }
    free(s_g.hlsl);
    free(s_g.spv);
    free(s_g.cpu);
    memset(&s_g, 0, sizeof s_g);
}

static int vk_ensure_buffer(vk_buffer* b, VkDeviceSize bytes, VkBufferUsageFlags usage)
{
    if (b->buf && b->size >= bytes) return 0;
    VkDeviceSize size = b->size ? b->size : 64 * 1024;
    while (size < bytes) size *= 2;
    vk_destroy_buffer(b);                 /* idle: every submission is waited on */
    if (vk_create_host_buffer(b, size, usage)) return -1;
    if (!b->coherent)
        VK_LOG("host buffer is non-coherent; writes will be flushed\n");
    return 0;
}


/* Returns 1 when the draw went through the guest programs (or had nothing to
 * draw), 0 when the caller must use the fixed-function path instead. */
static int vk_guest_draw(const rsx_state* st, u32 prim, u32 first, u32 count)
{
    if (!s_g.on) return 0;
    if (vk_cube_mask(st) || vk_vtex_mask(st)) {
        if (!(s_g.warned & 1u)) {
            VK_LOG("guest programs: cube maps and vertex textures are not supported "
                   "yet; those draws use the fixed-function path\n");
            s_g.warned |= 1u;
        }
        return 0;
    }
    const int vs = vk_vp_slot(st);
    if (vs < 0) return 0;
    const u8* fp_uc = NULL;
    const int fs = vk_fp_slot(st, &fp_uc);
    if (fs < 0) return 0;
    /* The constant count must be what the program was compiled against. */
    if (rsx_fp_collect_constants(fp_uc, VK_FP_MAX_BYTES, &s_g.consts) < 0 ||
        s_g.consts.count != s_g.fp[fs].nconst)
        return 0;
    const u32 nslots = s_g.consts.count ? s_g.consts.count : 1u;
    const u32 fp_len = (nslots + 1u) * 16u;
    if (fp_len > s_g.max_ubo_range) return 0;

    const int ztest  = st->depth_test_enable ? 1 : 0;
    const int zwrite = ztest && st->depth_mask;
    VkPipeline pipe = vk_guest_pipeline(vs, fs, ztest, zwrite, vk_compare_slot(st->depth_func));
    if (!pipe) return 0;

    s_g.cpu_count = 0;
    vk_expand(st, prim, first, count, vk_guest_tri);
    if (!s_g.cpu_count) return 1;
    const VkDeviceSize bytes = (VkDeviceSize)s_g.cpu_count * VK_GUEST_FLOATS * sizeof(float);
    if (vk_ensure_buffer(&s_g.vertices, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return 0;
    memcpy(s_g.vertices.ptr, s_g.cpu, (size_t)bytes);
    vk_flush(&s_g.vertices);

    /* VPConst: the 512 transform constants, then the viewport epilogue as the
     * Metal and D3D12 backends write it -- x/y identity, and z remapped from
     * GL clip space to [0, 1] when the guest programmed a z scale. */
    u8* vpc = (u8*)s_g.ubo.ptr;
    memcpy(vpc, st->vertex_constants, RSX_MAX_VERTEX_CONSTANTS * 16u);
    float* vpx = (float*)(vpc + RSX_MAX_VERTEX_CONSTANTS * 16u);
    vpx[0] = vpx[1] = vpx[3] = 1.0f;
    vpx[4] = vpx[5] = vpx[7] = 0.0f;
    if (st->viewport_scale[2] != 0.0f) { vpx[2] = st->viewport_scale[2]; vpx[6] = st->viewport_offset[2]; }
    else                                { vpx[2] = 1.0f;                  vpx[6] = 0.0f; }
    /* PSConstants: inline constants as host-order bit patterns, then fp_alpha. */
    u8* fpc = (u8*)s_g.ubo.ptr + s_g.ps_off;
    memset(fpc, 0, fp_len);
    if (s_g.consts.count) memcpy(fpc, s_g.consts.values, s_g.consts.count * 16u);
    float* alpha = (float*)(fpc + nslots * 16u);
    alpha[0] = rsx_fp_alpha_ref(st->alpha_ref, st->surface_format & 0x1Fu);
    vk_flush(&s_g.ubo);

    /* Descriptors: rewritten per draw, which is safe because every submission
     * is waited on before the next one is recorded. */
    VkDescriptorBufferInfo bi[2] = {
        { s_g.ubo.buf, 0, VK_VPCONST_BYTES },
        { s_g.ubo.buf, s_g.ps_off, fp_len },
    };
    VkDescriptorImageInfo ii[RSX_MAX_TEXTURES], si[RSX_MAX_TEXTURES];
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
        ii[u] = (VkDescriptorImageInfo){ VK_NULL_HANDLE,
                                         s_vk.tex_ready[u] ? s_vk.tex[u].view : s_vk.dummy.view,
                                         VK_IMAGE_LAYOUT_GENERAL };
        si[u] = (VkDescriptorImageInfo){ s_vk.tex_sampler[u] ? s_vk.tex_sampler[u] : s_vk.sampler,
                                         VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    }
    VkWriteDescriptorSet w[4] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s_g.set,
          .dstBinding = RSX_SPIRV_VPCONST_BINDING, .descriptorCount = 1,
          .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s_g.set,
          .dstBinding = RSX_SPIRV_PSCONST_BINDING, .descriptorCount = 1,
          .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi[1] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s_g.set,
          .dstBinding = RSX_SPIRV_TEXTURE_BINDING, .descriptorCount = RSX_MAX_TEXTURES,
          .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = ii },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s_g.set,
          .dstBinding = RSX_SPIRV_SAMPLER_BINDING, .descriptorCount = RSX_MAX_TEXTURES,
          .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, .pImageInfo = si },
    };
    pvkUpdateDescriptorSets(s_vk.device, 4, w, 0, NULL);

    if (vk_begin()) return 0;
    vk_barrier_image(s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    vk_barrier_image(s_vk.depth.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
    VkRenderPassBeginInfo rbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                  .renderPass = s_vk.render_pass, .framebuffer = s_vk.framebuffer,
                                  .renderArea = { { 0, 0 }, { s_vk.width, s_vk.height } } };
    pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    pvkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    VkViewport vpt = { 0.0f, 0.0f, (float)s_vk.width, (float)s_vk.height, 0.0f, 1.0f };
    VkRect2D sc = { { 0, 0 }, { s_vk.width, s_vk.height } };
    pvkCmdSetViewport(s_vk.cmd, 0, 1, &vpt);
    pvkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    pvkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_g.pipe_layout,
                             0, 1, &s_g.set, 0, NULL);
    VkDeviceSize off = 0;
    pvkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_g.vertices.buf, &off);
    pvkCmdDraw(s_vk.cmd, (u32)s_g.cpu_count, 1, 0, 0);
    pvkCmdEndRenderPass(s_vk.cmd);
    if (vk_submit_and_wait()) return 0;
    s_g.draws++;
    return 1;
}

static void vk_draw(u32 prim, u32 first, u32 count)
{
    const rsx_state* st = s_vk.state;
    if (!st || !s_vk.device || count < 3) return;
    if (vk_guest_draw(st, prim, first, count)) return;

    s_vk.cpu_count = 0;
    vk_expand(st, prim, first, count, vk_emit_tri);
    if (!s_vk.cpu_count) return;

    const VkDeviceSize bytes = (VkDeviceSize)s_vk.cpu_count * sizeof(vk_vertex);
    if (vk_ensure_vertex_buffer(bytes)) return;
    memcpy(s_vk.vertices.ptr, s_vk.cpu_verts, (size_t)bytes);
    vk_flush(&s_vk.vertices);

    /* Depth writes need the test enabled, as on the hardware and in both
     * reference backends. */
    const int ztest  = st->depth_test_enable ? 1 : 0;
    const int zwrite = ztest && st->depth_mask;
    VkPipeline pipe = vk_get_pipeline(ztest, zwrite, vk_compare_slot(st->depth_func));
    if (!pipe) return;
    const int32_t textured = (s_vk.tex_ready[0] && st->vertex_attribs[8].enabled) ? 1 : 0;

    if (vk_begin()) return;
    vk_barrier_image(s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    vk_barrier_image(s_vk.depth.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
    VkRenderPassBeginInfo rbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                  .renderPass = s_vk.render_pass, .framebuffer = s_vk.framebuffer,
                                  .renderArea = { { 0, 0 }, { s_vk.width, s_vk.height } } };
    pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    pvkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    /* Whole target, as the null backend's ndc_to_px maps it. */
    VkViewport vp = { 0.0f, 0.0f, (float)s_vk.width, (float)s_vk.height, 0.0f, 1.0f };
    VkRect2D sc = { { 0, 0 }, { s_vk.width, s_vk.height } };
    pvkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    pvkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    pvkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_vk.pipe_layout,
                             0, 1, &s_vk.desc_set, 0, NULL);
    pvkCmdPushConstants(s_vk.cmd, s_vk.pipe_layout, VK_SHADER_STAGE_FRAGMENT_BIT,
                        0, sizeof textured, &textured);
    VkDeviceSize off = 0;
    pvkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_vk.vertices.buf, &off);
    pvkCmdDraw(s_vk.cmd, (u32)s_vk.cpu_count, 1, 0, 0);
    pvkCmdEndRenderPass(s_vk.cmd);
    vk_submit_and_wait();
}

static void vk_cb_draw_arrays(void* ud, u32 primitive, u32 first, u32 count)
{
    (void)ud;
    vk_draw(primitive, first, count);
}

static void vk_cb_draw_indexed(void* ud, u32 primitive, u32 offset, u32 count)
{
    /* Not read yet, as in the null backend: the harness geometry is
     * non-indexed. Real titles need this; it lands with the index fetch. */
    (void)ud; (void)primitive; (void)offset; (void)count;
}

/* ---------------------------------------------------------------------------
 * Clear and present
 * -------------------------------------------------------------------------*/
static void vk_cb_clear(void* ud, u32 flags, u32 color, float depth, u8 stencil)
{
    (void)ud; (void)stencil;                       /* no stencil buffer yet */
    s_vk.clear_argb = color;
    /* CLEAR_SURFACE bits: 0x01 depth, 0x02 stencil, 0xF0 the colour channels
     * (all or nothing, as in the null backend). */
    const int do_color = (flags & 0xF0u) != 0;
    const int do_depth = (flags & 0x01u) != 0;
    if (!s_vk.device || (!do_color && !do_depth)) return;

    if (vk_begin()) return;
    if (do_color) {
        VkClearColorValue v;
        v.float32[0] = (float)((color >> 16) & 0xFFu) / 255.0f;   /* R */
        v.float32[1] = (float)((color >>  8) & 0xFFu) / 255.0f;   /* G */
        v.float32[2] = (float)( color        & 0xFFu) / 255.0f;   /* B */
        v.float32[3] = (float)((color >> 24) & 0xFFu) / 255.0f;   /* A */
        VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        vk_barrier_image(s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        pvkCmdClearColorImage(s_vk.cmd, s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &r);
    }
    if (do_depth) {
        VkClearDepthStencilValue d = { depth, 0 };
        VkImageSubresourceRange r = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
        vk_barrier_image(s_vk.depth.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
        pvkCmdClearDepthStencilImage(s_vk.cmd, s_vk.depth.img, VK_IMAGE_LAYOUT_GENERAL, &d, 1, &r);
    }
    vk_submit_and_wait();
}

/* ---------------------------------------------------------------------------
 * Optional window: PS3RECOMP_VK_WINDOW=1
 *
 * An SDL2 window with a Vulkan swapchain. Rendering still targets the
 * offscreen image, so readback and every test are unchanged; a present then
 * also blits that image into the next swapchain image. Any failure on this
 * path drops back to headless with a message instead of failing the run.
 * -------------------------------------------------------------------------*/
static int vk_env_on(const char* name)
{
    const char* v = getenv(name);
    return v && v[0] && v[0] != '0';
}

static void vk_window_drop(const char* why)
{
    if (why) VK_LOG("window disabled, continuing headless: %s\n", why);
    if (s_vk.device && pvkDeviceWaitIdle) {
        vk_device_idle();
        vk_ap_drop_image();
        for (u32 i = 0; i < VK_SC_IMAGES; i++)
            if (s_vk.sc_done[i]) {
                pvkDestroySemaphore(s_vk.device, s_vk.sc_done[i], NULL);
                s_vk.sc_done[i] = VK_NULL_HANDLE;
            }
        if (s_vk.sem_acquire) pvkDestroySemaphore(s_vk.device, s_vk.sem_acquire, NULL);
        if (s_vk.swapchain && pvkDestroySwapchainKHR)
            pvkDestroySwapchainKHR(s_vk.device, s_vk.swapchain, NULL);
    }
    if (s_vk.surface && s_vk.instance && pvkDestroySurfaceKHR)
        pvkDestroySurfaceKHR(s_vk.instance, s_vk.surface, NULL);
    if (s_vk.window) {
#ifdef _WIN32
        if (s_vk.fullscreen) ShowCursor(TRUE);
        s_vk.fullscreen = 0;
        DestroyWindow(s_vk.window);
#else
        SDL_DestroyWindow(s_vk.window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
#endif
    }
    s_vk.window = NULL;
    s_vk.surface = VK_NULL_HANDLE;
    s_vk.swapchain = VK_NULL_HANDLE;
    s_vk.sem_acquire = VK_NULL_HANDLE;
    s_vk.sc_count = 0;
    s_vk.windowed = 0;
}

#ifdef _WIN32
static int s_vk_resized;   /* defined here on Windows: the window procedure sets it */

/* Borderless fullscreen on the window's monitor, and back to the placement
 * the window had. */
static void vk_window_set_fullscreen(int on)
{
    if (!s_vk.window || on == s_vk.fullscreen) return;
    if (on) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof mi);
        mi.cbSize = sizeof mi;
        s_vk.restore.length = sizeof s_vk.restore;
        if (!GetWindowPlacement(s_vk.window, &s_vk.restore) ||
            !GetMonitorInfoA(MonitorFromWindow(s_vk.window, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        SetWindowLongPtrA(s_vk.window, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(s_vk.window, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        ShowCursor(FALSE);
    } else {
        SetWindowLongPtrA(s_vk.window, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPlacement(s_vk.window, &s_vk.restore);
        SetWindowPos(s_vk.window, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        ShowCursor(TRUE);
    }
    s_vk.fullscreen = on;
    s_vk_resized = 1;
}

static LRESULT CALLBACK vk_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (online_text_win32(msg, wp)) return 0;
    switch (msg) {
    case WM_CLOSE:
        s_vk.window_closed = 1;
        return 0;   /* vk_window_drop destroys it on the backend's own terms */
    case WM_SIZE:
        s_vk_resized = 1;
        return 0;
    case WM_KEYDOWN:
        if (perf_overlay_win32_key(wp, lp)) return 0;
        break;
    case WM_GETMINMAXINFO: {
        RECT r = { 0, 0, 320, 180 };
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        ((MINMAXINFO*)lp)->ptMinTrackSize.x = r.right - r.left;
        ((MINMAXINFO*)lp)->ptMinTrackSize.y = r.bottom - r.top;
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { s_vk.window_closed = 1; return 0; }
        if (wp == VK_F11 && !(lp & (1 << 30))) { vk_window_set_fullscreen(!s_vk.fullscreen); return 0; }
        break;
    case WM_SYSKEYDOWN:   /* Alt+Enter; a shortcut with Alt or F10 */
        if (perf_overlay_win32_key(wp, lp)) return 0;
        if (wp == VK_RETURN && (lp & (1 << 29)) && !(lp & (1 << 30))) {
            vk_window_set_fullscreen(!s_vk.fullscreen);
            return 0;
        }
        break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void vk_window_open(const char* title)
{
    if (!vk_env_on("PS3RECOMP_VK_WINDOW")) return;
    WNDCLASSEXA wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = vk_wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "ps3recomp_vulkan";
    RegisterClassExA(&wc);   /* a second init finds the class already registered */
    RECT wr = { 0, 0, (LONG)s_vk.width, (LONG)s_vk.height };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    /* Keep the display awake, as the D3D12 and null backends do. */
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    s_vk.window_closed = 0;
    s_vk.fullscreen = 0;
    s_vk.window = CreateWindowExA(0, "ps3recomp_vulkan",
                                  title && title[0] ? title : "ps3recomp",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                                  wr.right - wr.left, wr.bottom - wr.top,
                                  NULL, NULL, GetModuleHandleA(NULL), NULL);
    s_vk.windowed = 1;
    if (!s_vk.window) {
        char why[128];
        snprintf(why, sizeof why, "CreateWindowEx failed (error %lu)", GetLastError());
        vk_window_drop(why);
        return;
    }
    /* PS3RECOMP_FULLSCREEN=1 (--fullscreen), the same for every backend; PS3RECOMP_VK_FULLSCREEN is the older name. */
    if (vk_env_on("PS3RECOMP_FULLSCREEN") || vk_env_on("PS3RECOMP_VK_FULLSCREEN"))
        vk_window_set_fullscreen(1);
    s_vk.inst_exts[0] = VK_KHR_SURFACE_EXTENSION_NAME;
    s_vk.inst_exts[1] = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
    s_vk.inst_ext_count = 2;
    const char* hold = getenv("PS3RECOMP_VK_HOLD");
    s_vk.hold_seconds = hold ? atof(hold) : 0.0;
    VK_LOG("window: Win32, %u surface extension(s)\n", s_vk.inst_ext_count);
}

static int vk_create_window_surface(void)
{
    PFN_vkCreateWin32SurfaceKHR create = (PFN_vkCreateWin32SurfaceKHR)
        pvkGetInstanceProcAddr(s_vk.instance, "vkCreateWin32SurfaceKHR");
    if (!create) return -1;
    VkWin32SurfaceCreateInfoKHR info = { .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
                                         .hinstance = GetModuleHandleA(NULL), .hwnd = s_vk.window };
    return create(s_vk.instance, &info, NULL, &s_vk.surface) == VK_SUCCESS ? 0 : -1;
}

static void vk_window_drawable_size(int* w, int* h)
{
    RECT r = { 0, 0, 0, 0 };
    GetClientRect(s_vk.window, &r);
    *w = (int)(r.right - r.left); *h = (int)(r.bottom - r.top);
}

static int vk_window_minimized(void) { return IsIconic(s_vk.window) != 0; }

static const char* vk_window_error(void) { return "vkCreateWin32SurfaceKHR failed"; }
#else
static void vk_window_open(const char* title)
{
    if (!vk_env_on("PS3RECOMP_VK_WINDOW")) return;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        VK_LOG("window disabled, continuing headless: SDL video init failed: %s\n", SDL_GetError());
        return;
    }
    /* Resizable and maximizable; F11 or Alt+Enter switches to borderless fullscreen and back. The frame keeps its
     * aspect ratio inside whatever size the window has (vk_window_fit). */
    Uint32 flags = SDL_WINDOW_VULKAN | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
    /* PS3RECOMP_FULLSCREEN=1 (--fullscreen), the same for every backend; PS3RECOMP_VK_FULLSCREEN is the older name. */
    if (vk_env_on("PS3RECOMP_FULLSCREEN") || vk_env_on("PS3RECOMP_VK_FULLSCREEN")) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    s_vk.window = SDL_CreateWindow(title && title[0] ? title : "ps3recomp",
                                   SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                   (int)s_vk.width, (int)s_vk.height, flags);
    s_vk.windowed = 1;          /* so vk_window_drop also shuts SDL video down */
    if (!s_vk.window) {
        char why[256];
        snprintf(why, sizeof why, "SDL_CreateWindow failed: %s", SDL_GetError());
        vk_window_drop(why);
        return;
    }
    SDL_SetWindowMinimumSize(s_vk.window, 320, 180);
    if (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) SDL_ShowCursor(SDL_DISABLE);
    unsigned n = 0;
    if (!SDL_Vulkan_GetInstanceExtensions(s_vk.window, &n, NULL) || n == 0 || n > 16 ||
        !SDL_Vulkan_GetInstanceExtensions(s_vk.window, &n, s_vk.inst_exts)) {
        char why[256];
        snprintf(why, sizeof why, "no Vulkan surface extensions (%s)", SDL_GetError());
        vk_window_drop(why);
        return;
    }
    s_vk.inst_ext_count = n;
    const char* hold = getenv("PS3RECOMP_VK_HOLD");
    s_vk.hold_seconds = hold ? atof(hold) : 0.0;
    VK_LOG("window: SDL video driver '%s', %u surface extension(s)\n",
           SDL_GetCurrentVideoDriver(), n);
}

static int vk_create_window_surface(void)
{
    return SDL_Vulkan_CreateSurface(s_vk.window, s_vk.instance, &s_vk.surface) ? 0 : -1;
}

static void vk_window_drawable_size(int* w, int* h)
{
    SDL_Vulkan_GetDrawableSize(s_vk.window, w, h);
}

static int vk_window_minimized(void)
{
    return (SDL_GetWindowFlags(s_vk.window) & SDL_WINDOW_MINIMIZED) != 0;
}

static const char* vk_window_error(void) { return SDL_GetError(); }
#endif

/* 0 on success, 1 when the window has no drawable area right now (the old swapchain is kept), -1 on failure. */
static int vk_create_swapchain(void)
{
    vk_ap_drop_image();
    VkSurfaceCapabilitiesKHR caps;
    VK_CHECK(pvkGetPhysicalDeviceSurfaceCapabilitiesKHR(s_vk.phys, s_vk.surface, &caps),
             "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        VK_LOG("swapchain images cannot be blit destinations\n"); return -1;
    }

    u32 nf = 0;
    VK_CHECK(pvkGetPhysicalDeviceSurfaceFormatsKHR(s_vk.phys, s_vk.surface, &nf, NULL),
             "vkGetPhysicalDeviceSurfaceFormatsKHR");
    if (nf == 0) { VK_LOG("surface reports no formats\n"); return -1; }
    /* As many as there are: a Wayland desktop with HDR lists each format once per colour space, more than 64 in all.
     * A list cut short (VK_INCOMPLETE) is still a list to choose from. */
    VkSurfaceFormatKHR* fmts = (VkSurfaceFormatKHR*)calloc(nf, sizeof *fmts);
    if (!fmts) { VK_LOG("no memory for %u surface formats\n", nf); return -1; }
    const VkResult fr = pvkGetPhysicalDeviceSurfaceFormatsKHR(s_vk.phys, s_vk.surface, &nf, fmts);
    if ((fr != VK_SUCCESS && fr != VK_INCOMPLETE) || nf == 0) {
        VK_LOG("vkGetPhysicalDeviceSurfaceFormatsKHR failed (VkResult %d)\n", (int)fr);
        free(fmts);
        return -1;
    }
    /* UNORM, not SRGB: the offscreen target holds the guest's values as-is. */
    VkSurfaceFormatKHR fmt = fmts[0];
    if (nf == 1 && fmts[0].format == VK_FORMAT_UNDEFINED) {
        fmt.format = VK_FORMAT_B8G8R8A8_UNORM;
    } else {
        static const VkFormat pref[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM };
        int found = 0;
        /* In the ordinary colour space first: the same format is also listed for HDR ones, where the colours are wrong. */
        for (int any_space = 0; any_space < 2 && !found; any_space++)
            for (size_t k = 0; k < 2 && !found; k++)
                for (u32 i = 0; i < nf; i++)
                    if (fmts[i].format == pref[k] &&
                        (any_space || fmts[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)) {
                        fmt = fmts[i]; found = 1; break;
                    }
    }
    free(fmts);
    VkFormatProperties fp;
    pvkGetPhysicalDeviceFormatProperties(s_vk.phys, fmt.format, &fp);
    if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
        VK_LOG("swapchain format %d cannot be a blit destination\n", (int)fmt.format); return -1;
    }

    VkExtent2D ext = caps.currentExtent;
    if (ext.width == 0xFFFFFFFFu) {
        int w = 0, hh = 0;
        vk_window_drawable_size(&w, &hh);
        ext.width = (u32)w; ext.height = (u32)hh;
        if (ext.width  < caps.minImageExtent.width)  ext.width  = caps.minImageExtent.width;
        if (ext.height < caps.minImageExtent.height) ext.height = caps.minImageExtent.height;
        if (ext.width  > caps.maxImageExtent.width)  ext.width  = caps.maxImageExtent.width;
        if (ext.height > caps.maxImageExtent.height) ext.height = caps.maxImageExtent.height;
    }
    if (!ext.width || !ext.height) return 1;   /* minimized: no drawable area, try again once it is shown */

    u32 count = caps.minImageCount + 1;
    if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;

    static const VkCompositeAlphaFlagBitsKHR alphas[] = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
    };
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    for (size_t k = 0; k < 4; k++)
        if (caps.supportedCompositeAlpha & alphas[k]) { alpha = alphas[k]; break; }

    /* RSX_VK_PRESENT_MODE=mailbox|immediate|fifo (default fifo). Mailbox avoids
     * FIFO's 33 ms cascading when a frame is only slightly over 16.7 ms. */
    VkPresentModeKHR want = VK_PRESENT_MODE_FIFO_KHR;
    {
        const int pm = gfx_live(GFX_PRESENT_MODE);
        if (pm == GFX_PRESENT_MAILBOX) want = VK_PRESENT_MODE_MAILBOX_KHR;
        else if (pm == GFX_PRESENT_IMMEDIATE) want = VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    u32 nmodes = 0;
    VkPresentModeKHR modes[16];
    VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;
    if (pvkGetPhysicalDeviceSurfacePresentModesKHR(s_vk.phys, s_vk.surface, &nmodes, NULL) == VK_SUCCESS &&
        nmodes && nmodes <= 16 &&
        pvkGetPhysicalDeviceSurfacePresentModesKHR(s_vk.phys, s_vk.surface, &nmodes, modes) == VK_SUCCESS) {
        for (u32 i = 0; i < nmodes; i++) if (modes[i] == want) { present_mode = want; break; }
        if (present_mode != want && want != VK_PRESENT_MODE_FIFO_KHR)
            VK_LOG("present mode %s unavailable; using FIFO\n",
                   want == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : "immediate");
        int has[3] = { 0, 0, 0 };          /* in GFX_PRESENT_* order */
        for (u32 i = 0; i < nmodes; i++) {
            if (modes[i] == VK_PRESENT_MODE_FIFO_KHR) has[GFX_PRESENT_FIFO] = 1;
            if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) has[GFX_PRESENT_MAILBOX] = 1;
            if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) has[GFX_PRESENT_IMMEDIATE] = 1;
        }
        fprintf(stderr, "[graphics] present_modes fifo=%d mailbox=%d immediate=%d\n", has[0], has[1], has[2]);
        gfx_report("present_mode", gfx_live(GFX_PRESENT_MODE), present_mode == want ? gfx_live(GFX_PRESENT_MODE) : GFX_PRESENT_FIFO,
                   present_mode == want ? "" : "not offered by this display surface");
    }
    if (present_mode == VK_PRESENT_MODE_MAILBOX_KHR && count < 3) {
        count = 3;
        if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    }

    {   /* tests: as many images as another driver gives */
        const char* const e = getenv("PS3RECOMP_VK_SWAPCHAIN_IMAGES");
        const u32 v = e ? (u32)atoi(e) : 0u;
        if (v > count && (!caps.maxImageCount || v <= caps.maxImageCount)) count = v;
    }
    VkSwapchainKHR old = s_vk.swapchain;
    VkSwapchainCreateInfoKHR sci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = s_vk.surface, .minImageCount = count,
        .imageFormat = fmt.format, .imageColorSpace = fmt.colorSpace,
        .imageExtent = ext, .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform,
        .compositeAlpha = alpha,
        .presentMode = present_mode,
        .clipped = VK_TRUE, .oldSwapchain = old,
    };
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    VkResult r = pvkCreateSwapchainKHR(s_vk.device, &sci, NULL, &sc);
    if (old) pvkDestroySwapchainKHR(s_vk.device, old, NULL);
    s_vk.swapchain = VK_NULL_HANDLE;
    if (r != VK_SUCCESS) { VK_LOG("vkCreateSwapchainKHR failed (VkResult %d)\n", (int)r); return -1; }
    s_vk.swapchain = sc;

    u32 n = 0;
    VK_CHECK(pvkGetSwapchainImagesKHR(s_vk.device, sc, &n, NULL), "vkGetSwapchainImagesKHR");
    if (n == 0 || n > VK_SC_IMAGES) { VK_LOG("unsupported swapchain image count %u\n", n); return -1; }
    VK_CHECK(pvkGetSwapchainImagesKHR(s_vk.device, sc, &n, s_vk.sc_images), "vkGetSwapchainImagesKHR");

    for (u32 i = 0; i < VK_SC_IMAGES; i++)
        if (s_vk.sc_done[i]) {
            pvkDestroySemaphore(s_vk.device, s_vk.sc_done[i], NULL);
            s_vk.sc_done[i] = VK_NULL_HANDLE;
        }
    VkSemaphoreCreateInfo semi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    for (u32 i = 0; i < n; i++)
        VK_CHECK(pvkCreateSemaphore(s_vk.device, &semi, NULL, &s_vk.sc_done[i]), "vkCreateSemaphore");

    s_vk.sc_extent = ext;
    s_vk.sc_count = n;
    ultrawide_set_output((int)ext.width, (int)ext.height);
    VK_LOG("window swapchain %ux%u, %u images, format %d color_space %d, present_mode %d, transform %d->%d\n",
           ext.width, ext.height, n, (int)fmt.format, (int)fmt.colorSpace, (int)present_mode,
           (int)caps.currentTransform, (int)sci.preTransform);
    perf_overlay_set_output((int)ext.width, (int)ext.height, (int)s_vk.width, (int)s_vk.height,
                            perf_overlay_window_hz(s_vk.window));
    return 0;
}

/* The window changed size (or fullscreen state) since the swapchain was made: it is recreated before the next acquire.
 * Also set while the window is minimized, when there is no drawable area to make one for. (On Windows it is defined
 * with the window procedure, which sets it.) */
#ifndef _WIN32
static int s_vk_resized;
#ifndef _WIN32
static int s_vk_new_window;     /* Android gave the app another window: the surface of the old one is of no use */
#endif
#endif

/* Minimized, or no drawable area: nothing can be presented, and a swapchain cannot be created for it. */
static int vk_window_hidden(void)
{
    int w = 0, h = 0;
    if (vk_window_minimized()) return 1;
    vk_window_drawable_size(&w, &h);
    return w <= 0 || h <= 0;
}

#ifndef _WIN32
/* The Activity can destroy the ANativeWindow while paused. Recreate the
 * VkSurface from the current window instead of dropping presentation. */
static int vk_rebind_surface(void)
{
    if (!s_vk.window || !s_vk.instance || !s_vk.device) return -1;
    if (vk_window_hidden()) return 1;
    vk_device_idle();
    if (s_vk.swapchain && pvkDestroySwapchainKHR) {
        pvkDestroySwapchainKHR(s_vk.device, s_vk.swapchain, NULL);
        s_vk.swapchain = VK_NULL_HANDLE;
    }
    if (s_vk.surface && pvkDestroySurfaceKHR) {
        pvkDestroySurfaceKHR(s_vk.instance, s_vk.surface, NULL);
        s_vk.surface = VK_NULL_HANDLE;
    }
    if (vk_create_window_surface() != 0) return 1;
    return vk_create_swapchain();
}
#endif

static void vk_swapchain_lost(void)
{
    if (vk_window_hidden()) { s_vk_resized = 1; return; }   /* recreated once it is shown again */
#ifndef _WIN32
    if (!s_vk.surface || s_vk_new_window) {     /* also after a rebind that found no window yet */
        s_vk_new_window = 0;
        s_vk_resized = vk_rebind_surface() != 0;
        return;
    }
#endif
    vk_device_idle();
    const int r = vk_create_swapchain();
    s_vk_resized = r > 0;     /* the surface is 0x0 before SDL reports the window minimized */
    if (r < 0) {
#ifndef _WIN32
        const int again = vk_rebind_surface();
#ifdef __ANDROID__
        s_vk_resized = again != 0;      /* the window comes back with the app: never go on without one */
        return;
#else
        if (again >= 0) { s_vk_resized = again > 0; return; }
#endif
#endif
        vk_window_drop("the swapchain could not be recreated");
    }
}

/* Whether a frame can be shown now. Without a swapchain it is tried again for every frame: after the app was in
 * the background the surface can be gone before there is a new window for another one. */
static int vk_window_ready(void)
{
    if (!s_vk.windowed || vk_window_hidden()) return 0;
    if (s_vk_resized || !s_vk.swapchain) vk_swapchain_lost();
    return s_vk.windowed && s_vk.swapchain && !s_vk_resized;
}

/* Where the frame goes in the swapchain image: the largest rectangle of the frame's aspect ratio, centred. The rest
 * of the image is black (letterbox or pillarbox). */
typedef struct { u32 x, y, w, h; } vk_rect;

static vk_rect vk_window_fit(void)
{
    /* PS3RECOMP_ASPECT_RATIO, and the aspect the guest is drawing with. */
    const dl_rect f = ultrawide_present_rect((int)s_vk.sc_extent.width, (int)s_vk.sc_extent.height);
    const vk_rect r = { (u32)f.x, (u32)f.y, (u32)f.w, (u32)f.h };
    return r;
}

static vk_image s_trophy_img;
static vk_buffer s_trophy_buf;
static int s_trophy_state;

static void vk_trophy_overlay_composite(VkCommandBuffer cb, u32 idx, vk_rect fit)
{
    enum { W = TROPHY_OVERLAY_W, H = TROPHY_OVERLAY_H };
    static unsigned char pixels[TROPHY_OVERLAY_W * TROPHY_OVERLAY_H * 4];
    int slide = 0;
    float alpha = 1.f;
    int dw, dh, dx, dy;
    if (!trophy_overlay_raster(pixels, W, H, &slide, &alpha)) return;
    if (s_trophy_state < 0) return;
    if (!s_trophy_state) {
        if (vk_create_host_buffer(&s_trophy_buf, (VkDeviceSize)W * H * 4u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
            vk_create_image(&s_trophy_img, VK_FORMAT_R8G8B8A8_UNORM, W, H,
                            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT)) {
            s_trophy_state = -1;
            return;
        }
        s_trophy_state = 1;
    }
    if (s_trophy_buf.ptr) {
        VkBufferImageCopy region;
        VkImageMemoryBarrier to;
        memcpy(s_trophy_buf.ptr, pixels, (size_t)W * H * 4u);
        memset(&region, 0, sizeof region);
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount = 1;
        region.imageExtent.width = W;
        region.imageExtent.height = H;
        region.imageExtent.depth = 1;
        memset(&to, 0, sizeof to);
        to.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        to.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to.image = s_trophy_img.img;
        to.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        to.subresourceRange.levelCount = 1;
        to.subresourceRange.layerCount = 1;
        pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0, 0, NULL, 0, NULL, 1, &to);
        pvkCmdCopyBufferToImage(cb, s_trophy_buf.buf, s_trophy_img.img, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
        to.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        to.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        to.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0, 0, NULL, 0, NULL, 1, &to);
    }
    if (s_trophy_img.img) {
        VkImageBlit hud;
        dw = (int)((float)fit.w * 0.38f);
        if (dw < 360) dw = 360;
        if (dw > 680) dw = 680;
        if (dw > (int)fit.w - 24) dw = (int)fit.w - 24;
        dh = (int)((float)dw * (float)H / (float)W);
        if (dh > (int)fit.h - 24) {
            dh = (int)fit.h - 24;
            dw = (int)((float)dh * (float)W / (float)H);
        }
        if (dw < 32 || dh < 32) return;
        dx = (int)fit.x + (int)fit.w - dw - 20 + slide;
        dy = (int)fit.y + 20;
        /* vkCmdBlitImage rejects destinations outside the swapchain. Keep the
         * card on-screen while it slides in from the right. */
        if (dx < 0) dx = 0;
        if (dy < 0) dy = 0;
        if (dx + dw > (int)s_vk.sc_extent.width) dx = (int)s_vk.sc_extent.width - dw;
        if (dy + dh > (int)s_vk.sc_extent.height) dy = (int)s_vk.sc_extent.height - dh;
        if (dx < 0 || dy < 0 || dw < 32 || dh < 32) return;
        memset(&hud, 0, sizeof hud);
        hud.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        hud.srcSubresource.layerCount = 1;
        hud.srcOffsets[1].x = W;
        hud.srcOffsets[1].y = H;
        hud.srcOffsets[1].z = 1;
        hud.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        hud.dstSubresource.layerCount = 1;
        hud.dstOffsets[0].x = dx;
        hud.dstOffsets[0].y = dy;
        hud.dstOffsets[1].x = dx + dw;
        hud.dstOffsets[1].y = dy + dh;
        hud.dstOffsets[1].z = 1;
        pvkCmdBlitImage(cb, s_trophy_img.img, VK_IMAGE_LAYOUT_GENERAL,
                        s_vk.sc_images[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        1, &hud, VK_FILTER_LINEAR);
    }
    (void)alpha;
}

/* Record the blit of the offscreen target into swapchain image `idx`
 * (letterboxed to the frame's aspect ratio), leaving it in PRESENT_SRC. */
static VkImage s_present_src_img;
static u32 s_present_src_w, s_present_src_h;
static VkImageLayout s_present_src_layout;

static void vk_record_window_blit(VkCommandBuffer cb, u32 idx)
{
    const VkImage src_img = s_present_src_img ? s_present_src_img : s_vk.color.img;
    const u32 src_w = s_present_src_img ? s_present_src_w : s_vk.width;
    const u32 src_h = s_present_src_img ? s_present_src_h : s_vk.height;
    const VkImageLayout src_lay = s_present_src_img ? s_present_src_layout : VK_IMAGE_LAYOUT_GENERAL;
    if (!s_present_src_img)
        vk_barrier_image_on(cb, src_img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    VkImageMemoryBarrier b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = s_vk.sc_images[idx], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          0, 0, NULL, 0, NULL, 1, &b);
    const vk_rect fit = vk_window_fit();
    if (fit.w != s_vk.sc_extent.width || fit.h != s_vk.sc_extent.height) {
        /* The bars. The clear and the blit write disjoint pixels, so they need no barrier between them. */
        static const VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
        pvkCmdClearColorImage(cb, s_vk.sc_images[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1,
                              &b.subresourceRange);
    }
    VkImageBlit blit = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = { { 0, 0, 0 }, { (int32_t)src_w, (int32_t)src_h, 1 } },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = { { (int32_t)fit.x, (int32_t)fit.y, 0 },
                        { (int32_t)(fit.x + fit.w), (int32_t)(fit.y + fit.h), 1 } },
    };
    pvkCmdBlitImage(cb, src_img, src_lay,
                    s_vk.sc_images[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    1, &blit, (src_w == fit.w && src_h == fit.h) ? VK_FILTER_NEAREST : vk_output_filter());
    vk_trophy_overlay_composite(cb, idx, fit);
    perf_overlay_vk_record(cb, idx);
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask = 0;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                          0, 0, NULL, 0, NULL, 1, &b);
}

/* RSX_FRAME_AUDIT=1. One line per presented window frame. The counters are the
 * draw-engine entry below; they do not change submission. */
static u32 s_frame_draws, s_frame_indexed, s_frame_drops;
extern volatile unsigned ps3_rsx_last_frame_draws;

static void vk_frame_audit_present(void)
{
    static int on = -1;
    static u32 presents, prev_d, prev_i, prev_x;
    if (on < 0) {
        const char* e = getenv("RSX_FRAME_AUDIT");
        on = (e && e[0] && e[0] != '0') ? 1 : 0;
    }
    if (!on) return;
    presents++;
    fprintf(stderr, "[rsx-frame] present=%u draw=%u indexed=%u dropped=%u total_draw=%u total_indexed=%u total_dropped=%u\n",
            presents, s_frame_draws - prev_d, s_frame_indexed - prev_i, s_frame_drops - prev_x,
            s_frame_draws, s_frame_indexed, s_frame_drops);
    prev_d = s_frame_draws;
    prev_i = s_frame_indexed;
    prev_x = s_frame_drops;
}

/* Present-call phases, seconds. Reset by vk_fps_report. */
static double s_phase_acquire, s_phase_record, s_phase_gpu, s_phase_present;
static unsigned s_phase_n;
static void vk_pipe_cache_save(void);

/* Blit the offscreen target into the next swapchain image and present it. */
static void vk_present_window(void)
{
    vk_ap_wait();   /* the swapchain is this thread's again */
    if (!vk_window_ready()) return;

    u32 idx = 0;
    const double t_acq = vk_now_seconds();
    VkResult r = pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, UINT64_MAX,
                                        s_vk.sem_acquire, VK_NULL_HANDLE, &idx);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) { vk_swapchain_lost(); return; }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        VK_LOG("vkAcquireNextImageKHR failed (VkResult %d)\n", (int)r); return;
    }
    const double t_got = vk_now_seconds();

    /* The present's own command buffer: free, since every caller has waited
     * for its read-back copy (present_fence) first. */
    VkCommandBuffer cb = s_vk.present_cmd;
    if (pvkResetCommandBuffer(cb, 0) != VK_SUCCESS) { VK_LOG("vkResetCommandBuffer (window) failed\n"); return; }
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (pvkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) { VK_LOG("vkBeginCommandBuffer (window) failed\n"); return; }
    vk_record_window_blit(cb, idx);
    if (pvkEndCommandBuffer(cb) != VK_SUCCESS) { VK_LOG("vkEndCommandBuffer failed\n"); return; }

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &s_vk.sem_acquire,
        .pWaitDstStageMask = &wait_stage,
        .commandBufferCount = 1, .pCommandBuffers = &cb,
        .signalSemaphoreCount = 1, .pSignalSemaphores = &s_vk.sc_done[idx],
    };
    pvkResetFences(s_vk.device, 1, &s_vk.window_fence);
    const double t_sub = vk_now_seconds();
    if (vk_queue_submit(&si, s_vk.window_fence) != VK_SUCCESS) {
        VK_LOG("vkQueueSubmit (window) failed\n"); return;
    }
    VK_HITCH(HT_FENCE, vk_wait_fence(&s_vk.window_fence));
    const double t_gpu = vk_now_seconds();

    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &s_vk.sc_done[idx],
        .swapchainCount = 1, .pSwapchains = &s_vk.swapchain, .pImageIndices = &idx,
    };
    r = vk_queue_present(&pi);
    const double t_done = vk_now_seconds();
    if (s_vk.fps_on && (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR)) {
        s_phase_acquire += t_got - t_acq;
        s_phase_record += t_sub - t_got;
        s_phase_gpu += t_gpu - t_sub;
        s_phase_present += t_done - t_gpu;
        s_phase_n++;
    }
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
        static u32 seen;
        const u32 all = s_frame_draws + s_frame_indexed;
        ps3_rsx_last_frame_draws = all - seen;
        seen = all;
        vk_frame_audit_present();
    }
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
        if (s_vk.fps_on) metal_frame_rate_presented(&s_vk.fps, vk_now_seconds());
        perf_overlay_presented();
        vk_auto_presented();
    }
    if (r == VK_ERROR_OUT_OF_DATE_KHR) vk_swapchain_lost();
    else if (r == VK_SUBOPTIMAL_KHR) {
        static int said;
        if (!said) { said = 1; VK_LOG("present is suboptimal; keeping the swapchain\n"); }
    } else if (r != VK_SUCCESS) VK_LOG("vkQueuePresentKHR failed (VkResult %d)\n", (int)r);
}

static double vk_now_seconds(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* Where a direct present's time goes, for the PS3RECOMP_VK_FPS report. */
static double s_dp_s[6];               /* before recording, acquire, blit, submit, queue present, last batch (part of the first) */
static u32 s_dp_n;

/* present_mu held. Same line shape as the Metal backend's, plus the clock.
 * `final` reports the partial last interval at shutdown. */
static void vk_fps_report(int final)
{
    const double now = vk_now_seconds();
    if (final ? (s_vk.fps.guest == 0 && s_vk.fps.displayed == 0) : now - s_vk.fps.epoch < 1.0) return;
    { unsigned n = s_vk.fps.interval_count < METAL_FRAME_RATE_INTERVALS
            ? (unsigned)s_vk.fps.interval_count : METAL_FRAME_RATE_INTERVALS;
      if (n) {
          double sorted[METAL_FRAME_RATE_INTERVALS];
          memcpy(sorted, s_vk.fps.intervals, n * sizeof(double));
          qsort(sorted, n, sizeof(double), metal_frame_rate_compare);
          unsigned o16 = 0, o20 = 0, o25 = 0;
          for (unsigned i = 0; i < n; i++) {
              if (sorted[i] > 16.67) o16++;
              if (sorted[i] > 20.0) o20++;
              if (sorted[i] > 25.0) o25++;
          }
          fprintf(stderr, "[frame-dist] n=%u med_ms=%.2f p95_ms=%.2f p99_ms=%.2f max_ms=%.2f over16=%u over20=%u over25=%u\n",
                  n, sorted[n / 2], sorted[(95 * n + 99) / 100 - 1],
                  sorted[(99 * n + 99) / 100 - 1], sorted[n - 1], o16, o20, o25);
      } }
    if (s_phase_n) {
        fprintf(stderr, "[frame-phase] n=%u acquire_ms=%.2f record_ms=%.2f gpu_wait_ms=%.2f present_ms=%.2f\n",
                s_phase_n,
                s_phase_acquire * 1000.0 / s_phase_n,
                s_phase_record * 1000.0 / s_phase_n,
                s_phase_gpu * 1000.0 / s_phase_n,
                s_phase_present * 1000.0 / s_phase_n);
        s_phase_acquire = s_phase_record = s_phase_gpu = s_phase_present = 0;
        s_phase_n = 0;
    }
    if (s_dp_n) {
        const double k = 1e3 / s_dp_n;
        fprintf(stderr, "[frame-phase] direct n=%u before_ms=%.2f (batch %.2f) acquire_ms=%.2f blit_ms=%.2f submit_ms=%.2f present_ms=%.2f\n",
                s_dp_n, s_dp_s[0] * k, s_dp_s[5] * k, s_dp_s[1] * k, s_dp_s[2] * k, s_dp_s[3] * k, s_dp_s[4] * k);
        memset(s_dp_s, 0, sizeof s_dp_s); s_dp_n = 0;
    }
    { static u32 prev_d, prev_i;
      static unsigned long long prev_rp;
      extern unsigned cellGcm_flip_request_count(void);
      const unsigned flip = cellGcm_flip_request_count();
      fprintf(stderr, "[vk-sync] flip=%u submits=%u submit_ms=%.2f fence_wait_ms=%.2f draws=%u indexed=%u rps=%llu ub_kb=%llu vb_kb=%llu c=%llu u=%llu rp_end=%u/%u/%u/%u/%u/%u/%u/%u\n",
              flip, s_sync_n, s_sync_submit_s * 1000.0, s_sync_wait_s * 1000.0,
              s_frame_draws - prev_d, s_frame_indexed - prev_i, s_eb_rp_begins - prev_rp,
              s_eb_ub_bytes >> 10, s_eb_vb_bytes >> 10, s_eb_cdraws, s_eb_udraws,
              s_eb_rp_end[0], s_eb_rp_end[1], s_eb_rp_end[2], s_eb_rp_end[3],
              s_eb_rp_end[4], s_eb_rp_end[5], s_eb_rp_end[6], s_eb_rp_end[7]);
      prev_d = s_frame_draws; prev_i = s_frame_indexed; prev_rp = s_eb_rp_begins;
      s_eb_ub_bytes = s_eb_vb_bytes = s_eb_cdraws = s_eb_udraws = 0;
      memset(s_eb_rp_end, 0, sizeof s_eb_rp_end);
      s_sync_n = 0; s_sync_submit_s = s_sync_wait_s = 0.0; }
    if (s_gt.on == 1) {
        static u32 prev;
        const u32 frames = s_vk.presented - prev;
        prev = s_vk.presented;
        if (frames) fprintf(stderr, "[gpu-time] frames=%u draw_ms=%.2f present_ms=%.2f\n", frames,
                            s_gt.draw_ms / frames, s_gt.present_ms / frames);
        s_gt.draw_ms = s_gt.present_ms = 0.0;
        if (frames) vk_ptm_report(frames);
    }
    MetalFrameRateSample r = metal_frame_rate_sample(&s_vk.fps, now);
    { extern unsigned cellGcm_flip_request_count(void);
      const unsigned flip = cellGcm_flip_request_count();
      fprintf(stderr, "[RSX FPS] flip=%u display=%.2f guest=%.2f avg_ms=%.2f p95_ms=%.2f max_ms=%.2f age_s=%.2f clock=host_present_call window=%d\n",
              flip, r.display_fps, r.guest_fps, r.average_ms, r.p95_ms, r.worst_ms, r.age_seconds, s_vk.windowed && s_vk.swapchain ? 1 : 0);
      if (r.display_fps > 0.0 && r.display_fps < 55.0)
          fprintf(stderr, "[fps-dip] flip=%u display=%.2f p95_ms=%.2f max_ms=%.2f fence_wait_ms=see-prev-vk-sync\n",
                  flip, r.display_fps, r.p95_ms, r.worst_ms);
    }
}

static void vk_dump_ppm(const unsigned char* rgba)
{
    FILE* f = fopen(s_vk.dump_path, "wb");
    if (!f) { VK_LOG("cannot open %s for the frame dump\n", s_vk.dump_path); return; }
    fprintf(f, "P6\n%u %u\n255\n", s_vk.width, s_vk.height);
    for (size_t i = 0; i < (size_t)s_vk.width * s_vk.height; i++)
        fwrite(rgba + i * 4, 1, 3, f);
    fclose(f);
}

/* ---------------------------------------------------------------------------
 * Present
 *
 * A read-back present (the default) comes in two halves. The first records,
 * on the present's own command buffer,
 * whatever puts the frame into the offscreen target (the engine's blit of
 * the flipped surface) and the copy of that target into `readback`, and
 * submits it without waiting. The second waits for it, reads the centre
 * pixel and the frame dump back, and blits the target into the window.
 *
 * The first half reads the frame, so it must not run while the walker is
 * recording; the second touches only the target, `readback` and the
 * present's own objects, none of which the engine path draws into, so a host
 * can run it on a thread of its own beside the walker
 * (rsx_vulkan_backend_present_begin / _finish). On the fixed-function path
 * the walker draws into the target itself, so there the second half always
 * follows the first at once.
 *
 * Each such present waits on the CPU twice: for the copy (and so for all of
 * the frame's GPU work) and for the window blit. With
 * PS3RECOMP_VK_DIRECT_PRESENT=1 an engine-path present is direct instead, as
 * on Metal: the flipped surface's blit and the window blit go into one
 * command buffer that waits for the swapchain image on the GPU and signals
 * its present, and the CPU waits for nothing. A ring of VK_PRESENT_SLOTS
 * command buffers and fences keeps frames in flight. Direct presents read
 * nothing back, so the presents PS3RECOMP_VK_DUMP writes, and every present
 * on the fixed-function path, stay read-back presents.
 * -------------------------------------------------------------------------*/

static int vk_present_direct_wanted(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = vk_env_on("PS3RECOMP_VK_DIRECT_PRESENT");
    if (!enabled || !s_vk.eng_active) return 0;
    /* A dump reads back only the presents it writes. */
    return !(s_vk.dump_path && ((s_vk.presented + 1u) % s_vk.dump_every) == 0);
}

/* Draw-done semaphores collected by vk_eng_present for the direct-present submit. */
static VkSemaphore s_present_draw_waits[VK_DRAW_SLOTS];
static VkPipelineStageFlags s_present_draw_stages[VK_DRAW_SLOTS];
static u32 s_present_draw_nwait;

/* Wait until the GPU is done with every present in flight (an image is about
 * to be destroyed). Safe from any thread: a slot's fence is reset only when a
 * present starts, which never runs alongside the walker. */
static void vk_pt_wait_stages(void);
static void vk_present_wait_gpu(void)
{
    for (u32 i = 0; i < VK_PRESENT_SLOTS; i++)
        if (__atomic_load_n(&s_vk.present_busy[i], __ATOMIC_ACQUIRE) && s_vk.present_fences[i])
            VK_HITCH(HT_FENCE, vk_wait_fence(&s_vk.present_fences[i]));
    vk_pt_wait_stages();   /* a present thread's copies out of a surface */
}

/* present_mu held: finish a read-back present -- wait for its copy, keep the
 * centre pixel and the dump, then show it in the window. */
static void vk_present_complete_locked(void)
{
    if (!s_vk.present_inflight) return;
    VK_HITCH(HT_FENCE, vk_wait_fence(&s_vk.present_fence));
    __atomic_store_n(&s_vk.present_busy[s_vk.present_slot], 0, __ATOMIC_RELEASE);
    __atomic_store_n(&s_vk.present_inflight, 0, __ATOMIC_RELEASE);

    vk_invalidate(&s_vk.readback);
    const unsigned char* px = (const unsigned char*)s_vk.readback.ptr;
    size_t c = ((size_t)(s_vk.height / 2) * s_vk.width + s_vk.width / 2) * 4;
    s_vk.last_center = ((u32)px[c] << 16) | ((u32)px[c + 1] << 8) | (u32)px[c + 2];
    s_vk.presented++;
    vk_ab_present();
    s_vk.present_readback_count++;
    if (s_vk.dump_path && (s_vk.presented % s_vk.dump_every) == 0) vk_dump_ppm(px);
    if (s_vk.fps_on) metal_frame_rate_guest(&s_vk.fps);
    vk_present_window();
    if (s_vk.fps_on) vk_fps_report(0);
}

/* present_mu held: a previous read-back present finished, the next ring
 * slot's earlier present complete, and its command buffer begun after
 * everything submitted so far. */
static VkCommandBuffer vk_present_record_begin(void)
{
    vk_present_complete_locked();
    const u32 slot = (s_vk.present_slot + 1u) % VK_PRESENT_SLOTS;
    if (s_vk.present_busy[slot]) {
        VK_HITCH(HT_FENCE, vk_wait_fence(&s_vk.present_fences[slot]));
        __atomic_store_n(&s_vk.present_busy[slot], 0, __ATOMIC_RELEASE);
        vk_gt_collect(VK_GT_PRESENT + slot);
    }
    s_vk.present_slot = slot;
    s_vk.present_cmd = s_vk.present_cmds[slot];
    s_vk.present_fence = s_vk.present_fences[slot];
    VkCommandBuffer cb = s_vk.present_cmd;
    if (pvkResetCommandBuffer(cb, 0) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (pvkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) return VK_NULL_HANDLE;
    vk_gt_begin(cb, VK_GT_PRESENT + slot);
    vk_cmd_after_everything(cb);
    return cb;
}

/* present_mu held: what a direct present came to, and when. */
static void vk_present_direct_result(VkResult r, double when)
{
    if (r == VK_ERROR_OUT_OF_DATE_KHR) vk_swapchain_lost();
    else if (r == VK_SUBOPTIMAL_KHR) {
        static int said;
        if (!said) { said = 1; VK_LOG("present is suboptimal; keeping the swapchain\n"); }
    } else if (r != VK_SUCCESS) VK_LOG("vkQueuePresentKHR failed (VkResult %d)\n", (int)r);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return;
    perf_overlay_presented();
    vk_auto_presented();
    if (s_vk.fps_on) {
        metal_frame_rate_guest(&s_vk.fps);
        metal_frame_rate_presented(&s_vk.fps, when);
        vk_fps_report(0);
    }
}

/* The present thread has handed the previous image over; take its result. */
static void vk_ap_collect(void)
{
    if (s_ap.state <= 0) return;
    vk_ap_wait();
    if (!s_ap.done) return;
    s_ap.done = 0;
    vk_present_direct_result(s_ap.result, s_ap.when);
}

/* present_mu held: a direct present -- the window blit recorded after the
 * frame's, the submission waiting for the swapchain image on the GPU and
 * signalling its present. Nothing waits on the CPU. */
static void vk_present_direct_end(VkCommandBuffer cb)
{
    const u32 slot = s_vk.present_slot;
    u32 idx = 0;
    const double t_collect = s_vk.fps_on ? vk_now_seconds() : 0.0;
    vk_ap_collect();
    if (s_vk.fps_on) s_dp_s[1] += vk_now_seconds() - t_collect;
    int window = vk_window_ready();
    VkSemaphore acquire = VK_NULL_HANDLE;
    int held = 0;
    if (window && s_ap.acquired) {       /* the present thread acquired one already */
        if (s_ap.acquire_result == VK_SUCCESS || s_ap.acquire_result == VK_SUBOPTIMAL_KHR) {
            /* Its semaphore becomes this slot's; this slot's, no longer in use, takes its place. */
            VkSemaphore* from = &s_vk.present_acquire[s_ap.acquired_slot];
            acquire = *from;
            *from = s_vk.present_acquire[slot];
            s_vk.present_acquire[slot] = acquire;
            idx = s_ap.acquired_image;
            s_ap.acquired = 0;
            held = 1;
        } else {
            VK_LOG("acquiring ahead failed (VkResult %d)\n", (int)s_ap.acquire_result);
            s_ap.acquired = 0;           /* a failed acquire leaves its semaphore alone */
            vk_swapchain_lost();
            window = s_vk.windowed && s_vk.swapchain && !s_vk_resized;
        }
    }
    if (held) vk_record_window_blit(cb, idx);
    else if (window) {
        if (!s_vk.present_acquire[slot]) {
            VkSemaphoreCreateInfo semi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
            if (pvkCreateSemaphore(s_vk.device, &semi, NULL, &s_vk.present_acquire[slot]) != VK_SUCCESS)
                s_vk.present_acquire[slot] = VK_NULL_HANDLE;
        }
        acquire = s_vk.present_acquire[slot];
        const double t_acquire = s_vk.fps_on ? vk_now_seconds() : 0.0;
        VkResult r = acquire ? pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, UINT64_MAX,
                                                      acquire, VK_NULL_HANDLE, &idx)
                             : VK_ERROR_INITIALIZATION_FAILED;
        if (s_vk.fps_on) s_dp_s[1] += vk_now_seconds() - t_acquire;
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) { vk_swapchain_lost(); window = 0; }
        else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
            VK_LOG("vkAcquireNextImageKHR failed (VkResult %d)\n", (int)r); window = 0;
        }
        const double t_blit = s_vk.fps_on ? vk_now_seconds() : 0.0;
        if (window) vk_record_window_blit(cb, idx);
        if (s_vk.fps_on) s_dp_s[2] += vk_now_seconds() - t_blit;
    }
    vk_gt_end(cb, VK_GT_PRESENT + slot);
    /* Wait for acquire (swapchain) and any draw-slot done semaphores collected
     * by vk_eng_present (replaces CPU vk_slots_wait_all). */
    VkSemaphore waits[VK_DRAW_SLOTS + 1];
    VkPipelineStageFlags stages[VK_DRAW_SLOTS + 1];
    u32 nwait = 0;
    if (window && acquire) {
        waits[nwait] = acquire;
        stages[nwait++] = VK_PIPELINE_STAGE_TRANSFER_BIT;
    }
    for (u32 i = 0; i < s_present_draw_nwait && nwait < (VK_DRAW_SLOTS + 1); i++) {
        waits[nwait] = s_present_draw_waits[i];
        stages[nwait++] = s_present_draw_stages[i];
    }
    s_present_draw_nwait = 0;
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                        .waitSemaphoreCount = nwait,
                        .pWaitSemaphores = nwait ? waits : NULL,
                        .pWaitDstStageMask = nwait ? stages : NULL,
                        .commandBufferCount = 1, .pCommandBuffers = &cb,
                        .signalSemaphoreCount = window ? 1u : 0u,
                        .pSignalSemaphores = window ? &s_vk.sc_done[idx] : NULL };
    const double t_submit = s_vk.fps_on ? vk_now_seconds() : 0.0;
    pvkResetFences(s_vk.device, 1, &s_vk.present_fence);
    if (pvkEndCommandBuffer(cb) != VK_SUCCESS || vk_queue_submit_later(&si, s_vk.present_fence) != VK_SUCCESS) {
        VK_LOG("vkQueueSubmit (direct present) failed\n");
        if (window) {
            /* The acquire signalled a semaphore nothing will wait on: retire it. */
            vk_device_idle();
            pvkDestroySemaphore(s_vk.device, acquire, NULL);
            s_vk.present_acquire[slot] = VK_NULL_HANDLE;
        }
        return;
    }
    __atomic_store_n(&s_vk.present_busy[slot], 1, __ATOMIC_RELEASE);
    s_vk.present_order = 1;
    s_vk.presented++;
    vk_ab_present();
    s_vk.present_direct++;
    if (window) {
        const double t_present = s_vk.fps_on ? vk_now_seconds() : 0.0;
        if (vk_ap_on()) {
            const u32 next = (slot + 1u) % VK_PRESENT_SLOTS;
            vk_ap_job j = { .present = 1, .swapchain = s_vk.swapchain, .waits = { s_vk.sc_done[idx] }, .image = idx,
                            .acquire_slot = next };
            /* Not while frames are dumped: those present through a second image. */
            if (s_ap_submits && !s_vk.dump_path) {
                if (!s_vk.present_acquire[next]) {
                    VkSemaphoreCreateInfo semi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
                    if (pvkCreateSemaphore(s_vk.device, &semi, NULL, &s_vk.present_acquire[next]) != VK_SUCCESS)
                        s_vk.present_acquire[next] = VK_NULL_HANDLE;
                }
                j.acquire = s_vk.present_acquire[next];
                if (__atomic_load_n(&s_vk.present_busy[next], __ATOMIC_ACQUIRE)) j.acquire_after = s_vk.present_fences[next];
            }
            vk_ap_add(&j);               /* its result: at the next present */
        } else {
            VkPresentInfoKHR pi = {
                .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                .waitSemaphoreCount = 1, .pWaitSemaphores = &s_vk.sc_done[idx],
                .swapchainCount = 1, .pSwapchains = &s_vk.swapchain, .pImageIndices = &idx,
            };
            const VkResult r = vk_queue_present(&pi);
            vk_present_direct_result(r, s_vk.fps_on ? vk_now_seconds() : 0.0);
        }
        if (s_vk.fps_on) {
            s_dp_s[3] += t_present - t_submit;
            s_dp_s[4] += vk_now_seconds() - t_present;
            s_dp_n++;
        }
    } else if (s_vk.fps_on) {
        metal_frame_rate_guest(&s_vk.fps);
    }
    {
        static u32 seen;
        const u32 all = s_frame_draws + s_frame_indexed;
        ps3_rsx_last_frame_draws = all - seen;
        seen = all;
        vk_frame_audit_present();
    }
}

/* present_mu held: end the present's recording and submit it -- direct when
 * asked for (above), else copy the target out, submit, and finish at once
 * unless a host asked for the halves separately on the engine path. */
static void vk_present_record_end(VkCommandBuffer cb)
{
    if (vk_present_direct_wanted()) { vk_present_direct_end(cb); return; }
    const u32 slot = s_vk.present_slot;
    vk_barrier_image_on(cb, s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    VkBufferImageCopy region = {
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { s_vk.width, s_vk.height, 1 },
    };
    pvkCmdCopyImageToBuffer(cb, s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL,
                            s_vk.readback.buf, 1, &region);
    VkBufferMemoryBarrier host = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = s_vk.readback.buf, .offset = 0, .size = VK_WHOLE_SIZE,
    };
    pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                          0, 0, NULL, 1, &host, 0, NULL);
    if (pvkEndCommandBuffer(cb) != VK_SUCCESS) { VK_LOG("vkEndCommandBuffer (present) failed\n"); return; }
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                        .commandBufferCount = 1, .pCommandBuffers = &cb };
    pvkResetFences(s_vk.device, 1, &s_vk.present_fence);
    if (vk_queue_submit(&si, s_vk.present_fence) != VK_SUCCESS) {
        VK_LOG("vkQueueSubmit (present) failed\n"); return;
    }
    __atomic_store_n(&s_vk.present_busy[slot], 1, __ATOMIC_RELEASE);
    __atomic_store_n(&s_vk.present_inflight, 1, __ATOMIC_RELEASE);
    s_vk.present_order = 1;
    if (!(s_vk.present_split && s_vk.eng_active)) vk_present_complete_locked();
}

static void vk_cb_present(void* ud, u32 buffer_id)
{
    (void)ud; (void)buffer_id;
    if (!s_vk.device) return;
    pthread_mutex_lock(&s_vk.present_mu);
    VkCommandBuffer cb = vk_present_record_begin();
    if (cb) vk_present_record_end(cb);
    pthread_mutex_unlock(&s_vk.present_mu);
    s_g.last_draws = s_g.draws;
    s_g.draws = 0;
}

/* ---------------------------------------------------------------------------
 * Register-file draw engine backend (rsx_draw_engine.h)
 *
 * The path the Metal backend takes: the shared engine walks the register
 * file, owns surfaces, texture caching, vertex compaction and pipeline keys,
 * and drives this backend through rsx_draw_backend. Selected with
 * PS3RECOMP_RSX_ENGINE=dispatch; only one of the two paths is registered at a
 * time, since the FIFO walker feeds both and would record every draw twice.
 *
 * Every operation is still one synchronous submission, so submit_and_wait has
 * nothing left to do by the time the engine calls it -- which is exactly the
 * contract it asks for (staging is free to reuse on return).
 *
 * Stage E1: colour and depth targets, clears, present and readback.
 * Pipelines, draws and textures are the next stages; until then
 * pipeline_create reports 0, which the engine caches as "cannot build".
 * -------------------------------------------------------------------------*/
#define VK_ENG_MAX_OBJ 2048          /* the engine's texture cache is 1024 */

enum { VK_ENG_FREE = 0, VK_ENG_COLOR, VK_ENG_DEPTH, VK_ENG_TEXTURE, VK_ENG_VIEW };

typedef struct vk_eng_obj {
    u8       kind;
    VkFormat fmt;
    VkImageLayout layout;            /* COLOR/DEPTH: current optimal layout for UBWC */
    u32      bpp;                    /* bytes per texel, 0 for depth     */
    u32      w, h;
    u32      guest_w, guest_h;       /* COLOR/DEPTH: logical guest dimensions */
    u8       resizable;              /* COLOR/DEPTH: its size follows vk_eng_scale_dims */
    vk_image im;                     /* a VIEW owns only im.view            */
    u32      block;                  /* bytes per 4x4 block, 0 = not BC     */
    u32      surface, remap, rsx_fmt;/* VIEW: what it is a view of          */
    u8       cube;                   /* TEXTURE: six layers, a CUBE view    */
    u8       snapshot;               /* COLOR: a feedback copy, never a target */
    u8       bc_sw;                  /* TEXTURE: 1=BC1, 2=BC2, 3=BC3 sw-decoded to RGBA8 */
    u8       pending_clear;          /* bit0=color, bit1=depth, bit2=stencil */
    u8       depth_written;          /* DEPTH: 1 once any depth/stencil write or clear hit this target */
    float    clear_rgba[4];
    float    clear_d;
    u8       clear_s;
    u32      mips;                   /* TEXTURE: levels the image was created with */
    u8       alpha_from;             /* TEXTURE: 1..4 = 1 + the texel byte its alpha comes from, 5 = always 1, 0 = unknown */
    u8       alpha_less;             /* TEXTURE: some texel's alpha was not 1 */
    u32      mips_up;                /* TEXTURE: levels uploaded */
    u32      tm_block, tm_page, tm_pages;   /* TEXTURE: its memory (s_tm); tm_pages 0 = im.mem */
    u8       was_read;               /* COLOR: content used since its last clear */
    int8_t   dead_runs;              /* COLOR: contents begun by a clear, in a row, that went unread */
    u8       overwritten;            /* COLOR: a draw replaced what the last clear began */
    u32      image_id;               /* COLOR: names `im` in the framebuffer cache; moves with it (copy swaps) */
    u8       swap_hold;              /* COLOR: copies from it to make as asked, after a swap that did not pay */
    /* COLOR/DEPTH with MSAA: what the draws go to (s_ms below). `im` stays the
     * one-sample picture everything else reads. */
    vk_image ms;
    VkImageView zview[2];            /* DEPTH: depth-only views of im and ms */
    VkDescriptorSet ms_set[2];       /* reads im into ms; reads ms into im (depth) */
    VkFramebuffer ms_fb[2];
    u8       ms_stale;               /* im was written behind ms's back */
    u8       im_stale;               /* DEPTH: ms was drawn to and im not brought up to date */
} vk_eng_obj;

static vk_eng_obj s_eobj[VK_ENG_MAX_OBJ];

/* Multisampling (PS3RECOMP_VK_MSAA). A target gets a second image with the
 * samples; a pass draws into it and resolves the colour into `im` as it ends.
 * What reaches `im` another way is drawn back into the samples before the next
 * pass that keeps them, and depth is brought to `im` when something reads it. */
static struct {
    int                   samples;                       /* 0 or 1: off */
    u8                    fmt[4];                        /* samples of each vk_eng_rt_index format */
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout      layout;
    VkDescriptorPool      pool;
    VkShaderModule        vs, fs[3];                     /* colour in, depth in, depth out */
    VkRenderPass          rp[4 + 2];                     /* colour in per format, depth in, depth out */
    VkPipeline            pipe[4 + 2];
    int                   failed;
} s_ms;
static int  vk_ms_on(void) { return s_ms.samples > 1; }
static void vk_ms_pick(void);
static void vk_eng_guest_images_release(void);
static void vk_eng_forget_samplers(void);
static u32  vk_ms_samples(VkFormat f);
static void vk_ms_release(vk_eng_obj* o);
static void vk_ms_clear(VkCommandBuffer cb, vk_eng_obj* o, VkImageAspectFlags aspect, const VkClearValue* v);
static void vk_ms_move(VkCommandBuffer cb, vk_eng_obj* o, int out);
static void vk_ms_depth_out(vk_eng_obj* z);
static void vk_eb_end_rp(void);

static void vk_layout_access(VkImageLayout lay, int is_depth, VkAccessFlags* acc, VkPipelineStageFlags* stg)
{
    switch (lay) {
    case VK_IMAGE_LAYOUT_UNDEFINED:
        *acc = 0; *stg = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT; break;
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        *acc = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        *stg = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        *acc = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        *stg = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT; break;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        *acc = VK_ACCESS_SHADER_READ_BIT;
        *stg = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        *acc = VK_ACCESS_TRANSFER_READ_BIT;
        *stg = VK_PIPELINE_STAGE_TRANSFER_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        *acc = VK_ACCESS_TRANSFER_WRITE_BIT;
        *stg = VK_PIPELINE_STAGE_TRANSFER_BIT; break;
    default:
        *acc = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        *stg = is_depth ? (VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT)
                        : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        break;
    }
}

static void vk_img_transition(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect,
                              VkImageLayout oldL, VkImageLayout newL)
{
    if (oldL == newL) return;
    const int is_depth = (aspect & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
    VkAccessFlags srcA, dstA;
    VkPipelineStageFlags srcS, dstS;
    vk_layout_access(oldL, is_depth, &srcA, &srcS);
    vk_layout_access(newL, is_depth, &dstA, &dstS);
    VkImageMemoryBarrier b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = srcA, .dstAccessMask = dstA,
        .oldLayout = oldL, .newLayout = newL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img,
        .subresourceRange = { aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS },
    };
    pvkCmdPipelineBarrier(cb, srcS, dstS, 0, 0, NULL, 0, NULL, 1, &b);
}

/* ---------------------------------------------------------------------------
 * Dead passes
 *
 * Sonic 4 starts most frames by clearing a full-size target and drawing the
 * scene's opaque part into it, then clears that target again a frame later
 * without anything having read it. A pass on a target with that history is
 * recorded into a secondary command buffer instead of the batch. It runs, in
 * order, the moment anything needs what it produces or is about to change
 * what it reads; the next full clear of the same colour and depth discards
 * it. Nothing is skipped on a guess: a wrong one only runs the pass later.
 *
 * It borrows its slot's rings and descriptor pool, so it is run at the latest
 * in the submission before that slot is recorded again.
 * -------------------------------------------------------------------------*/
#define VK_DEAD_TEX 96u
static struct {
    VkCommandBuffer cb;
    int      open;                   /* the open pass is being recorded here     */
    int      active;                 /* recorded, neither run nor discarded      */
    int      hot;                    /* run; the GPU may not be done with it     */
    int      slot;                   /* whose rings and sets it uses             */
    u64      serial;                 /* the batch it was recorded in             */
    u32      rt, z;
    int      colour_lost;            /* a later draw replaced its colour: only its depth can matter */
    vk_image spare;                  /* keeps the new colour while the pass runs for its depth */
    VkFormat spare_fmt;
    int      spare_failed;
    u32      spare_w, spare_h;
    int      stencil;                /* it changes stencil: a depth clear alone does not replace it */
    VkRenderPassBeginInfo rbi;
    VkClearValue clear[2];
    VkImage  tex[VK_DEAD_TEX];
    u32      ntex;
    u64      n_deferred, n_dropped, n_run, n_covered;
    u32      why[6];                 /* target, depth, texture, slot, destroy, unbatched */
    u32      no[2];                  /* history, busy */
} s_dead;
static int s_opaque_switch = -1, s_dead_switch = -1, s_cover_switch = -1, s_early_sample = -1;
static int vk_switch_on(const char* name, int* cached);

/* The target's colour to the spare image (out) or back. Before the way out
 * the target is in layout `lay`, and it is again after the way back; the pass
 * between them has it as an attachment. */
static void vk_dead_copy(VkCommandBuffer cb, const vk_eng_obj* rt, VkImageLayout lay, int out)
{
    const VkImageAspectFlags c = VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageLayout src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const VkImageLayout att = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const VkImageCopy r = { .srcSubresource = { c, 0, 0, 1 }, .dstSubresource = { c, 0, 0, 1 }, .extent = { rt->w, rt->h, 1 } };
    vk_img_transition(cb, rt->im.img, c, out ? lay : att, out ? src : dst);
    vk_img_transition(cb, s_dead.spare.img, c, out ? VK_IMAGE_LAYOUT_UNDEFINED : dst, out ? dst : src);
    pvkCmdCopyImage(cb, out ? rt->im.img : s_dead.spare.img, src, out ? s_dead.spare.img : rt->im.img, dst, 1, &r);
    vk_img_transition(cb, rt->im.img, c, out ? src : dst, out ? att : lay);
}

/* Record the held pass into `cb`, which is recording and outside a pass. */
static void vk_dead_run(VkCommandBuffer cb, u32 why)
{
    if (!s_dead.active) return;
    s_dead.why[why]++;
    s_dead.active = 0;
    s_dead.hot = 1;
    s_dead.n_run++;
    s_eobj[s_dead.rt].dead_runs = -30;
    vk_eng_obj* const rt = &s_eobj[s_dead.rt];
    const int keep = s_dead.colour_lost && rt->layout != VK_IMAGE_LAYOUT_UNDEFINED;
    if (keep) vk_dead_copy(cb, rt, rt->layout, 1);
    pvkCmdBeginRenderPass(cb, &s_dead.rbi, VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS);
    pvkCmdExecuteCommands(cb, 1, &s_dead.cb);
    pvkCmdEndRenderPass(cb);
    if (keep) vk_dead_copy(cb, rt, rt->layout, 0);
}

/* ---------------------------------------------------------------------------
 * Copy swaps
 *
 * Sonic 4 copies its 1080p scene twice a frame by drawing it over another
 * target: once to a texture that the effects drawn next into the scene read,
 * once to the display buffer. A tiled GPU stores and loads whole targets for
 * each. When a draw is proved to be an exact copy of S to D (vk_draw_copies),
 * the two targets swap images instead: D holds the picture at once, and S
 * owes itself a copy of D. What happens to S next decides:
 *   it is cleared or replaced           nothing is ever copied;
 *   it is drawn into, in the same batch the game's own copy draw becomes the
 *                                       first of that pass, which then loads
 *                                       nothing;
 *   anything else, or D is written      the copy is made there and then.
 * -------------------------------------------------------------------------*/
static struct {
    int      active;
    u32      s, d;
    u64      serial;                 /* the batch whose rings and sets the draw below uses */
    VkPipeline pipe;
    VkPipelineLayout layout;
    VkDescriptorSet set;
    VkBuffer vbuf, ibuf;
    VkDeviceSize voff, ioff;
    u32      vertices, indices;
    VkViewport vp;
    u64      n_swapped, n_unneeded, n_merged, n_copied;
} s_swap;
static int s_swap_switch = -1;
static void vk_eng_transition(VkCommandBuffer cb, vk_eng_obj* o, VkImageLayout newL);

/* The copy S is owed, recorded into `cb` outside a pass. */
static void vk_swap_copy(VkCommandBuffer cb)
{
    vk_eng_obj *const s = &s_eobj[s_swap.s], *const d = &s_eobj[s_swap.d];
    s_swap.active = 0;
    s_swap.n_copied++;
    s->swap_hold = 30;
    const VkImageLayout back = d->layout;
    const VkImageCopy r = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                            .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .extent = { s->w, s->h, 1 } };
    vk_eng_transition(cb, d, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (s->layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {    /* a clear or a copy wrote it last: no layout change, but an order */
        const VkMemoryBarrier b = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT };
        pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &b, 0, NULL, 0, NULL);
    }
    vk_eng_transition(cb, s, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    pvkCmdCopyImage(cb, d->im.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    s->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    vk_eng_transition(cb, d, back);
}
static void vk_swap_touch(VkCommandBuffer cb, const vk_eng_obj* o, VkImageLayout newL)
{
    if (!s_swap.active) return;
    if (o == &s_eobj[s_swap.s] ||
        (o == &s_eobj[s_swap.d] && newL != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL && newL != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL))
        vk_swap_copy(cb);
}
/* S's contents are being replaced whole. */
static void vk_swap_forget(const vk_eng_obj* o)
{
    if (s_swap.active && o == &s_eobj[s_swap.s]) { s_swap.active = 0; s_swap.n_unneeded++; }
}
static void vk_swap_settle(void);

static void vk_dead_touch(VkCommandBuffer cb, const vk_eng_obj* o)
{
    if (!s_dead.active) return;
    if (o == &s_eobj[s_dead.rt]) { if (!s_dead.colour_lost) vk_dead_run(cb, 0); return; }
    if (o == &s_eobj[s_dead.z]) { vk_dead_run(cb, 1); return; }
    for (u32 i = 0; i < s_dead.ntex; i++)
        if (s_dead.tex[i] == o->im.img) { vk_dead_run(cb, 2); return; }
}

static void vk_eng_transition(VkCommandBuffer cb, vk_eng_obj* o, VkImageLayout newL)
{
    if (!o || !o->im.img) return;
    vk_dead_touch(cb, o);
    vk_swap_touch(cb, o, newL);
    if (newL == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL || newL == VK_IMAGE_LAYOUT_GENERAL) o->was_read = 1;
    if (o->layout == newL) return;
    const VkImageAspectFlags aspect = (o->kind == VK_ENG_DEPTH) ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT;
    vk_img_transition(cb, o->im.img, aspect, o->layout, newL);
    o->layout = newL;
}

/* ---- multisampling (s_ms) -------------------------------------------------- */
static int vk_eng_rt_index(VkFormat f);
static u32 vk_ms_samples(VkFormat f)
{
    const int i = vk_ms_on() ? vk_eng_rt_index(f) : -1;
    return i < 0 || !s_ms.fmt[i] ? 1u : s_ms.fmt[i];
}

static VkSampleCountFlags vk_ms_counts(VkFormat f, VkImageUsageFlags usage)
{
    VkImageFormatProperties fp;
    return pvkGetPhysicalDeviceImageFormatProperties(s_vk.phys, f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                     usage, 0, &fp) == VK_SUCCESS ? fp.sampleCounts : 1u;
}

/* Ultra sharpens the textures and shades every sample. The second needs anti-aliasing and a GPU
 * that can do it, so say when only the first is there. */
static void vk_report_quality(void)
{
    const int samples = s_ms.samples;   /* 0: not chosen yet */
    gfx_report("shader_quality", s_vk.quality, s_vk.quality,
               s_vk.quality != 3 || !samples ? "" : !s_vk.sample_shading_ok ? "sharper textures only: this GPU has no per-sample shading"
               : samples == 1 ? "sharper textures only: per-sample shading needs anti-aliasing" : "");
}

/* The largest sample count up to the one asked for that this GPU has for the
 * picture and its depth. Float targets it cannot multisample stay at one. */
static void vk_ms_pick(void)
{
    static const VkFormat f[4] = { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT,
                                   VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT };
    const VkImageUsageFlags c = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkImageUsageFlags z = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                VK_IMAGE_USAGE_SAMPLED_BIT;
    VkPhysicalDeviceProperties p;
    pvkGetPhysicalDeviceProperties(s_vk.phys, &p);
    const VkSampleCountFlags zc = vk_ms_counts(s_vk.depth_format, z) & p.limits.framebufferDepthSampleCounts;
    const VkSampleCountFlags both = vk_ms_counts(f[0], c) & p.limits.framebufferColorSampleCounts & zc;
    const int want = gfx_msaa();
    int n = want;
    while (n > 1 && !(both & (u32)n)) n /= 2;
    memset(&s_ms, 0, sizeof s_ms);
    s_ms.samples = n;
    for (u32 i = 0; n > 1 && i < 4; i++)
        s_ms.fmt[i] = (vk_ms_counts(f[i], c) & p.limits.framebufferColorSampleCounts & (u32)n) ? (u8)n : 1u;
    VK_LOG("anti-aliasing: requested %dx, applied %dx (this GPU: 2x=%d 4x=%d 8x=%d)\n",
           want, n, !!(both & 2u), !!(both & 4u), !!(both & 8u));
    fprintf(stderr, "[graphics] msaa_modes 2=%d 4=%d 8=%d\n", !!(both & 2u), !!(both & 4u), !!(both & 8u));
    gfx_report("msaa", want, n, n == want ? "" : "this GPU has fewer samples");
    vk_report_quality();
}

static const VkImageAspectFlags kMsDepth = VK_IMAGE_ASPECT_DEPTH_BIT;
static VkImageLayout vk_ms_layout(const vk_eng_obj* o)
{
    return o->kind == VK_ENG_DEPTH ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                   : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
}
static VkImageAspectFlags vk_ms_aspect(const vk_eng_obj* o)
{
    return o->kind == VK_ENG_DEPTH ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT;
}

/* Clear the samples as `im` was just cleared. Between passes the samples are
 * always in their attachment layout. */
static void vk_ms_clear(VkCommandBuffer cb, vk_eng_obj* o, VkImageAspectFlags aspect, const VkClearValue* v)
{
    if (!o->ms.img) { o->ms_stale = 0; return; }
    const VkImageAspectFlags all = vk_ms_aspect(o);
    const VkImageLayout at = vk_ms_layout(o), to = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const VkImageSubresourceRange r = { aspect, 0, 1, 0, 1 };
    vk_img_transition(cb, o->ms.img, all, o->ms_stale == 2 ? VK_IMAGE_LAYOUT_UNDEFINED : at, to);
    if (o->kind == VK_ENG_DEPTH) pvkCmdClearDepthStencilImage(cb, o->ms.img, to, &v->depthStencil, 1, &r);
    else pvkCmdClearColorImage(cb, o->ms.img, to, &v->color, 1, &r);
    vk_img_transition(cb, o->ms.img, all, to, at);
    if (o->kind != VK_ENG_DEPTH || (aspect & kMsDepth)) o->ms_stale = o->im_stale = 0;
}

static VkShaderModule vk_ms_shader(const char* hlsl, int stage)
{
    static u32 spv[16384];
    char log[512] = "";
    u32 words = 0;
    VkShaderModule m = VK_NULL_HANDLE;
    if (rsx_hlsl_to_spirv(hlsl, stage, spv, 16384u, &words, log, sizeof log) || !words) {
        VK_LOG("anti-aliasing: a helper shader failed: %s\n", log);
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                    .codeSize = (size_t)words * 4u, .pCode = spv };
    return pvkCreateShaderModule(s_vk.device, &ci, NULL, &m) == VK_SUCCESS ? m : VK_NULL_HANDLE;
}

static int vk_ms_setup(void)
{
    if (s_ms.vs) return 0;
    if (s_ms.failed) return -1;
    s_ms.failed = 1;
    VkDescriptorSetLayoutBinding b = { .binding = RSX_SPIRV_TEXTURE_BINDING, .descriptorCount = 1,
                                       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                                       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT };
    VkDescriptorSetLayoutCreateInfo li = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                           .bindingCount = 1, .pBindings = &b };
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2u * VK_ENG_MAX_OBJ };
    VkDescriptorPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                      .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
                                      .maxSets = 2u * VK_ENG_MAX_OBJ, .poolSizeCount = 1, .pPoolSizes = &ps };
    VK_CHECK(pvkCreateDescriptorSetLayout(s_vk.device, &li, NULL, &s_ms.set_layout), "vkCreateDescriptorSetLayout");
    VK_CHECK(pvkCreateDescriptorPool(s_vk.device, &pi, NULL, &s_ms.pool), "vkCreateDescriptorPool");
    VkPipelineLayoutCreateInfo pl = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                      .setLayoutCount = 1, .pSetLayouts = &s_ms.set_layout };
    VK_CHECK(pvkCreatePipelineLayout(s_vk.device, &pl, NULL, &s_ms.layout), "vkCreatePipelineLayout");
    s_ms.fs[0] = vk_ms_shader("Texture2D<float4> t : register(t0);\n"
        "float4 main(float4 p : SV_POSITION) : SV_TARGET { return t.Load(int3(int2(p.xy), 0)); }\n", RSX_SHADER_STAGE_FRAGMENT);
    s_ms.fs[1] = vk_ms_shader("Texture2D<float4> t : register(t0);\n"
        "float main(float4 p : SV_POSITION) : SV_DEPTH { return t.Load(int3(int2(p.xy), 0)).x; }\n", RSX_SHADER_STAGE_FRAGMENT);
    s_ms.fs[2] = vk_ms_shader("Texture2DMS<float4> t : register(t0);\n"
        "float main(float4 p : SV_POSITION) : SV_DEPTH { return t.Load(int2(p.xy), 0).x; }\n", RSX_SHADER_STAGE_FRAGMENT);
    if (!s_ms.fs[0] || !s_ms.fs[1] || !s_ms.fs[2]) return -1;
    s_ms.vs = vk_ms_shader("float4 main(uint id : SV_VertexID) : SV_POSITION\n"
        "{ return float4(id == 1u ? 3.0 : -1.0, id == 2u ? 3.0 : -1.0, 0.0, 1.0); }\n", RSX_SHADER_STAGE_VERTEX);
    return s_ms.vs ? 0 : -1;
}

/* Pass and pipeline `k`: 0..3 colour into the samples by format, 4 depth into
 * the samples, 5 depth out of them. */
static int vk_ms_pipeline(u32 k)
{
    if (s_ms.pipe[k]) return 0;
    static const VkFormat f[4] = { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT,
                                   VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT };
    const int depth = k >= 4;
    const VkSampleCountFlagBits n = (VkSampleCountFlagBits)(k == 5 ? 1 : s_ms.samples);
    const VkImageLayout lay = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentDescription a = { .format = depth ? s_vk.depth_format : f[k], .samples = n,
                                  .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                  .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE,
                                  .initialLayout = lay, .finalLayout = lay };
    VkAttachmentReference ref = { 0, lay };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                 .colorAttachmentCount = depth ? 0u : 1u, .pColorAttachments = depth ? NULL : &ref,
                                 .pDepthStencilAttachment = depth ? &ref : NULL };
    VkRenderPassCreateInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1,
                                  .pAttachments = &a, .subpassCount = 1, .pSubpasses = &sub };
    if (!s_ms.rp[k]) VK_CHECK(pvkCreateRenderPass(s_vk.device, &ri, NULL, &s_ms.rp[k]), "vkCreateRenderPass");
    VkPipelineShaderStageCreateInfo st[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
          .module = s_ms.vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
          .module = s_ms.fs[k < 4 ? 0 : k - 3], .pName = "main" } };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                  .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                                             .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                  .polygonMode = VK_POLYGON_MODE_FILL, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                                .rasterizationSamples = n };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
                                                 .depthTestEnable = depth ? VK_TRUE : VK_FALSE, .depthWriteEnable = depth ? VK_TRUE : VK_FALSE,
                                                 .depthCompareOp = VK_COMPARE_OP_ALWAYS };
    VkPipelineColorBlendAttachmentState ba = { .colorWriteMask = 0xFu };
    VkPipelineColorBlendStateCreateInfo bs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                               .attachmentCount = depth ? 0u : 1u, .pAttachments = &ba };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                            .dynamicStateCount = 2, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo gi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st,
                                        .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp,
                                        .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds,
                                        .pColorBlendState = &bs, .pDynamicState = &dy, .layout = s_ms.layout, .renderPass = s_ms.rp[k] };
    VK_CHECK(pvkCreateGraphicsPipelines(s_vk.device, s_vk.pipe_cache, 1, &gi, NULL, &s_ms.pipe[k]), "vkCreateGraphicsPipelines (msaa)");
    return 0;
}

static VkImageView vk_ms_depth_view(vk_eng_obj* o, int multi)
{
    if (!o->zview[multi]) {
        VkImageViewCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = multi ? o->ms.img : o->im.img,
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = o->fmt,
                                     .subresourceRange = { kMsDepth, 0, 1, 0, 1 } };
        if (pvkCreateImageView(s_vk.device, &ci, NULL, &o->zview[multi]) != VK_SUCCESS) o->zview[multi] = VK_NULL_HANDLE;
    }
    return o->zview[multi];
}

/* Record `im` into the samples (out = 0), or the depth of sample 0 into `im`
 * (out = 1). `cb` is recording and outside a pass. */
static void vk_ms_move(VkCommandBuffer cb, vk_eng_obj* o, int out)
{
    if (!o->ms.img) return;
    const int depth = o->kind == VK_ENG_DEPTH;
    const u32 k = depth ? (out ? 5u : 4u) : (u32)vk_eng_rt_index(o->fmt);
    const VkImageView from = depth ? vk_ms_depth_view(o, out) : o->im.view;
    if (vk_ms_setup() || vk_ms_pipeline(k) || !from) {
        static int said;
        if (!said++) VK_LOG("anti-aliasing: a target could not be copied to or from its samples\n");
        return;
    }
    if (!o->ms_set[out]) {
        VkDescriptorSetAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = s_ms.pool,
                                           .descriptorSetCount = 1, .pSetLayouts = &s_ms.set_layout };
        if (pvkAllocateDescriptorSets(s_vk.device, &ai, &o->ms_set[out]) != VK_SUCCESS) { o->ms_set[out] = VK_NULL_HANDLE; return; }
        VkDescriptorImageInfo ii = { VK_NULL_HANDLE, from, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = o->ms_set[out],
                                   .dstBinding = RSX_SPIRV_TEXTURE_BINDING, .descriptorCount = 1,
                                   .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &ii };
        pvkUpdateDescriptorSets(s_vk.device, 1, &w, 0, NULL);
    }
    if (!o->ms_fb[out]) {
        VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = s_ms.rp[k],
                                       .attachmentCount = 1, .pAttachments = out ? &o->im.view : &o->ms.view,
                                       .width = o->w, .height = o->h, .layers = 1 };
        if (pvkCreateFramebuffer(s_vk.device, &fi, NULL, &o->ms_fb[out]) != VK_SUCCESS) { o->ms_fb[out] = VK_NULL_HANDLE; return; }
    }
    const VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, lay = vk_ms_layout(o);
    const u8 was_read = o->was_read;
    vk_cmd_after_everything(cb);
    if (out) { vk_img_transition(cb, o->ms.img, vk_ms_aspect(o), lay, read); vk_eng_transition(cb, o, lay); }
    else vk_eng_transition(cb, o, read);
    VkRenderPassBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = s_ms.rp[k],
                                 .framebuffer = o->ms_fb[out], .renderArea = { { 0, 0 }, { o->w, o->h } } };
    VkViewport vp = { 0.0f, 0.0f, (float)o->w, (float)o->h, 0.0f, 1.0f };
    pvkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    pvkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ms.pipe[k]);
    pvkCmdSetViewport(cb, 0, 1, &vp);
    pvkCmdSetScissor(cb, 0, 1, &bi.renderArea);
    pvkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ms.layout, 0, 1, &o->ms_set[out], 0, NULL);
    pvkCmdDraw(cb, 3, 1, 0, 0);
    pvkCmdEndRenderPass(cb);
    if (out) vk_img_transition(cb, o->ms.img, vk_ms_aspect(o), read, lay);
    else vk_eng_transition(cb, o, lay);
    vk_cmd_after_everything(cb);
    o->was_read = was_read;
    if (out) o->im_stale = 0; else o->ms_stale = 0;
}

/* Something is about to read a depth target's one-sample image. */
static void vk_ms_depth_out(vk_eng_obj* z)
{
    if (!z->im_stale) return;
    const int batch = vk_eb_active();
    if (batch && s_eb_pending) vk_eb_end_rp();
    if (batch ? (!s_eb_pending && vk_begin()) : vk_begin()) return;
    vk_ms_move(s_vk.cmd, z, 1);
    if (batch) vk_eb_recorded();
    else vk_submit_and_wait();
}

/* The object's own image is already gone, so nothing on the GPU uses these. */
static void vk_ms_release(vk_eng_obj* o)
{
    if (!o->ms.img && !o->zview[0]) return;
    vk_slots_wait_all();
    for (int i = 0; i < 2; i++) {
        if (o->ms_fb[i]) pvkDestroyFramebuffer(s_vk.device, o->ms_fb[i], NULL);
        if (o->ms_set[i]) pvkFreeDescriptorSets(s_vk.device, s_ms.pool, 1, &o->ms_set[i]);
        if (o->zview[i]) pvkDestroyImageView(s_vk.device, o->zview[i], NULL);
        o->ms_fb[i] = VK_NULL_HANDLE; o->ms_set[i] = VK_NULL_HANDLE; o->zview[i] = VK_NULL_HANDLE;
    }
    if (o->ms.img) vk_destroy_image(&o->ms);
}

static void vk_ms_shutdown(void)
{
    for (u32 k = 0; k < 6; k++) {
        if (s_ms.pipe[k]) pvkDestroyPipeline(s_vk.device, s_ms.pipe[k], NULL);
        if (s_ms.rp[k]) pvkDestroyRenderPass(s_vk.device, s_ms.rp[k], NULL);
    }
    for (u32 i = 0; i < 3; i++) if (s_ms.fs[i]) pvkDestroyShaderModule(s_vk.device, s_ms.fs[i], NULL);
    if (s_ms.vs) pvkDestroyShaderModule(s_vk.device, s_ms.vs, NULL);
    if (s_ms.layout) pvkDestroyPipelineLayout(s_vk.device, s_ms.layout, NULL);
    if (s_ms.pool) pvkDestroyDescriptorPool(s_vk.device, s_ms.pool, NULL);
    if (s_ms.set_layout) pvkDestroyDescriptorSetLayout(s_vk.device, s_ms.set_layout, NULL);
    memset(&s_ms, 0, sizeof s_ms);
}

static vk_eng_obj* vk_eng_obj_from_img(VkImage img)
{
    if (!img) return NULL;
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++)
        if (s_eobj[i].im.img == img) return &s_eobj[i];
    return NULL;
}

/* Defined with the E2 pipeline state further down. */
static void vk_eng_drop_framebuffers(void);
static void vk_settings_aniso(void);
static void vk_settings_batches(void);
static void vk_eng2_shutdown(void* user);

static struct {
    u32 rt[RSX_BE_MAX_COLOR_TARGETS], nrt, depth;
} s_eng_bound;

static VkFormat vk_eng_format(rsx_be_format f, u32* bpp)
{
    switch (f) {
    case RSX_BE_FMT_R8:            *bpp = 1;  return VK_FORMAT_R8_UNORM;
    case RSX_BE_FMT_R8G8:          *bpp = 2;  return VK_FORMAT_R8G8_UNORM;
    case RSX_BE_FMT_R8G8B8A8:      *bpp = 4;  return VK_FORMAT_R8G8B8A8_UNORM;
    case RSX_BE_FMT_R16:           *bpp = 2;  return VK_FORMAT_R16_UNORM;
    case RSX_BE_FMT_R16G16:        *bpp = 4;  return VK_FORMAT_R16G16_UNORM;
    case RSX_BE_FMT_R16G16F:       *bpp = 4;  return VK_FORMAT_R16G16_SFLOAT;
    case RSX_BE_FMT_R16G16B16A16F: *bpp = 8;  return VK_FORMAT_R16G16B16A16_SFLOAT;
    case RSX_BE_FMT_R32F:          *bpp = 4;  return VK_FORMAT_R32_SFLOAT;
    case RSX_BE_FMT_R32G32B32A32F: *bpp = 16; return VK_FORMAT_R32G32B32A32_SFLOAT;
    case RSX_BE_FMT_BC1:           *bpp = 8;  return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;  /* per block */
    case RSX_BE_FMT_BC2:           *bpp = 16; return VK_FORMAT_BC2_UNORM_BLOCK;
    case RSX_BE_FMT_BC3:           *bpp = 16; return VK_FORMAT_BC3_UNORM_BLOCK;
    default:                       *bpp = 0;  return VK_FORMAT_UNDEFINED;
    }
}

/* Colour formats the E2 passes render into: RGBA8 for ordinary and display
 * targets, RGBA16F for SET_SURFACE_FORMAT 0xB HDR targets, and R32F / RGBA32F
 * for the float targets a title renders small reductions into. All four are
 * required colour attachment formats in Vulkan 1.0; blending is guaranteed only
 * for the first two (see vk_eng_rt_blendable). */
#define VK_ENG_RT_FORMATS 4
static int vk_eng_rt_index(VkFormat f)
{
    switch (f) {
    case VK_FORMAT_R8G8B8A8_UNORM:      return 0;
    case VK_FORMAT_R16G16B16A16_SFLOAT: return 1;
    case VK_FORMAT_R32_SFLOAT:          return 2;
    case VK_FORMAT_R32G32B32A32_SFLOAT: return 3;
    default:                            return -1;
    }
}

/* Whether the device blends into colour format `f` (guaranteed for RGBA8 and
 * RGBA16F, optional for 32-bit float formats). */
static int vk_eng_rt_blendable(VkFormat f)
{
    if (f == VK_FORMAT_R8G8B8A8_UNORM || f == VK_FORMAT_R16G16B16A16_SFLOAT) return 1;
    VkFormatProperties fp;
    pvkGetPhysicalDeviceFormatProperties(s_vk.phys, f, &fp);
    return (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT) != 0;
}

/* The largest image side the engine creates: the device's own limit once a
 * device is picked, the 4096 Vulkan guarantees before. */
static u32 vk_max_dim(void) { return s_vk.max_dim ? s_vk.max_dim : 4096u; }

static u32 vk_eng_alloc(void)
{
    /* Hand out slots round-robin rather than lowest-first, so a handle the
     * engine releases is not immediately reused: a late or duplicated release
     * of an old handle then finds a free slot instead of a live object. */
    static u32 cursor;
    for (u32 step = 0; step < VK_ENG_MAX_OBJ - 1; step++) {
        const u32 i = 1 + (cursor + step) % (VK_ENG_MAX_OBJ - 1);
        if (s_eobj[i].kind == VK_ENG_FREE) {
            cursor = i % (VK_ENG_MAX_OBJ - 1);
            return i;
        }
    }
    VK_LOG("engine: object table full (%d)\n", VK_ENG_MAX_OBJ);
    return 0;
}

static vk_eng_obj* vk_eng_get(u32 handle, int kind)
{
    if (!handle || handle >= VK_ENG_MAX_OBJ) return NULL;
    vk_eng_obj* o = &s_eobj[handle];
    return (o->kind == kind) ? o : NULL;
}

/* Host staging kept across readbacks and uploads. One buffer allocated,
 * mapped and freed per call is three driver round trips, and on Windows
 * those took from tens of milliseconds to seconds each under load. Each
 * grows to the largest request and is reused after its submission
 * completes; every user waits for that before returning. */
static vk_buffer s_rb_stage, s_up_stage;
static vk_buffer* vk_stage_get(vk_buffer* b, VkDeviceSize size, VkBufferUsageFlags usage)
{
    if (b->buf && b->size >= size) return b;
    if (b->buf) vk_destroy_buffer(b);
    VkDeviceSize cap = (VkDeviceSize)1 << 20;
    while (cap < size) cap *= 2u;
    if (vk_create_host_buffer(b, cap, usage)) { vk_destroy_buffer(b); return NULL; }
    return b;
}

/* Copy `rows` rows of `w` texels from host memory into a w x h rectangle at
 * (x, y) of one level / layer. Engine colour targets use TRANSFER_DST. */
static int vk_eng_upload_region(VkImage img, u32 layer, u32 mip, u32 x, u32 y,
                                u32 w, u32 h, size_t tight, u32 rows,
                                const void* src, u32 row_bytes)
{
    if (tight > row_bytes) tight = row_bytes;
    {   /* VK_DRAW_BATCH: staged in a ring and recorded into the open batch. */
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 },
            .imageExtent = { w, h, 1 },
        };
        const int b = vk_eb_upload(img, &region, src, tight, rows, row_bytes);
        if (b != -2) return b;
    }
    /* Unbatched: #552's reused upload staging rather than a buffer created and
     * destroyed per region. */
    vk_buffer* const st = vk_stage_get(&s_up_stage, (VkDeviceSize)tight * rows, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    if (!st) return -1;
    for (u32 y = 0; y < rows; y++)
        memcpy((u8*)st->ptr + (size_t)y * tight, (const u8*)src + (size_t)y * row_bytes, tight);
    vk_flush(st);
    int rc = vk_begin();
    if (!rc) {
        vk_eng_obj* o = vk_eng_obj_from_img(img);
        if (o) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        else vk_barrier_image(img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 },
            .imageExtent = { w, h, 1 },
        };
        pvkCmdCopyBufferToImage(s_vk.cmd, st->buf, img,
                                o ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL,
                                1, &region);
        rc = vk_submit_and_wait();
    }
    return rc;
}

/* The same into the whole of a level, from its origin. */
static int vk_eng_upload_rows(VkImage img, u32 layer, u32 mip, u32 w, u32 h,
                              size_t tight, u32 rows, const void* src, u32 row_bytes)
{
    return vk_eng_upload_region(img, layer, mip, 0, 0, w, h, tight, rows, src, row_bytes);
}

static int vk_eng_upload(VkImage img, u32 layer, u32 mip, u32 w, u32 h, u32 bpp,
                         const void* src, u32 row_bytes)
{
    return vk_eng_upload_rows(img, layer, mip, w, h, (size_t)w * bpp, h, src, row_bytes);
}

/* NV4097 TEXTURE_CONTROL1 crossbar as a Vulkan component mapping: the shared
 * rsx_texture_component_remap() gives, in A,R,G,B order, which uploaded
 * channel (0..3 = R,G,B,A) or constant each output takes -- the table the
 * Metal backend's swizzle_sel reads. */
static VkComponentSwizzle vk_remap_sel(u8 sel)
{
    switch (sel) {
    case 0: return VK_COMPONENT_SWIZZLE_R;
    case 1: return VK_COMPONENT_SWIZZLE_G;
    case 2: return VK_COMPONENT_SWIZZLE_B;
    case 3: return VK_COMPONENT_SWIZZLE_A;
    case RSX_REMAP_ONE: return VK_COMPONENT_SWIZZLE_ONE;
    default: return VK_COMPONENT_SWIZZLE_ZERO;
    }
}
static VkComponentMapping vk_remap(u32 remap, u32 rsx_fmt)
{
    u8 sel[4];
    rsx_texture_component_remap(remap, rsx_fmt & 0x9Fu, sel);
    VkComponentMapping m = { vk_remap_sel(sel[1]), vk_remap_sel(sel[2]),
                             vk_remap_sel(sel[3]), vk_remap_sel(sel[0]) };
    return m;
}
static int vk_eng_make_view(VkImage img, VkFormat fmt, u32 levels, VkComponentMapping map,
                            int cube, VkImageView* out)
{
    VkImageViewCreateInfo vci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
        .viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D,
        .format = fmt, .components = map,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, levels ? levels : 1, 0, cube ? 6u : 1u },
    };
    return pvkCreateImageView(s_vk.device, &vci, NULL, out) == VK_SUCCESS ? 0 : -1;
}

static void vk_pt_start(void);
static void vk_pt_stop(void);
static int vk_eng_init(void* user, u32 width, u32 height)
{
    (void)user; (void)width; (void)height;
    memset(s_eobj, 0, sizeof s_eobj);
    memset(&s_eng_bound, 0, sizeof s_eng_bound);
    if (!s_vk.device) return -1;
    if (rsx_present_thread_requested()) vk_pt_start();
    return 0;
}

static void vk_eng_snapshot_recycle(vk_eng_obj* o);
static void vk_tm_release(vk_eng_obj* o);
static int vk_tm_block(u32 type);
static void vk_tm_shutdown(void);

static void vk_eng_release(void* user, u32 handle)
{
    (void)user;
    if (!handle || handle >= VK_ENG_MAX_OBJ || s_eobj[handle].kind == VK_ENG_FREE) return;
    if (s_swap.active && s_swap.s == handle) vk_swap_forget(&s_eobj[handle]);
    if (s_swap.active && s_swap.d == handle) vk_swap_settle();
    if (s_eobj[handle].kind == VK_ENG_COLOR)
        for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++)
            if (s_eobj[i].kind == VK_ENG_VIEW && s_eobj[i].surface == handle) {
                vk_destroy_image(&s_eobj[i].im);
                memset(&s_eobj[i], 0, sizeof s_eobj[i]);
            }
    if (s_eobj[handle].kind == VK_ENG_DEPTH && s_eobj[handle].surface) {
        const u32 snap = s_eobj[handle].surface;
        s_eobj[handle].surface = 0;
        if (vk_eng_get(snap, VK_ENG_TEXTURE)) vk_eng_release(user, snap);
    }
    if (s_eobj[handle].kind == VK_ENG_COLOR && s_eobj[handle].snapshot) {
        /* Never an attachment, so no framebuffer names it; the image goes
         * back to the pool for the next feedback draw. */
        vk_eng_snapshot_recycle(&s_eobj[handle]);
        memset(&s_eobj[handle], 0, sizeof s_eobj[handle]);
        return;
    }
    if (s_eobj[handle].kind == VK_ENG_COLOR || s_eobj[handle].kind == VK_ENG_DEPTH)
        vk_eng_drop_framebuffers();
    if (s_eobj[handle].kind == VK_ENG_TEXTURE) {
        vk_dead_settle();
        vk_tm_release(&s_eobj[handle]);
    } else {
        vk_destroy_image(&s_eobj[handle].im);      /* waits for what still uses it */
        vk_ms_release(&s_eobj[handle]);
    }
    memset(&s_eobj[handle], 0, sizeof s_eobj[handle]);
}

/* The engine releases each object through the call for its kind: colour
 * targets through color_target_release, depth targets through
 * depth_target_release, and textures, views and colour feedback copies
 * through texture_release. Handles are slots that get reused, so a release
 * naming an object of another kind can only be a stale handle, and freeing
 * it would destroy the live object that now owns the slot. It is refused and
 * reported instead. Free slots pass through: vk_eng_release ignores them. */
static int vk_eng_release_kind_ok(u32 handle, int want_color, int want_depth)
{
    if (!handle || handle >= VK_ENG_MAX_OBJ) return 1;
    const vk_eng_obj* o = &s_eobj[handle];
    if (o->kind == VK_ENG_FREE) return 1;
    const int color = o->kind == VK_ENG_COLOR && !o->snapshot, depth = o->kind == VK_ENG_DEPTH;
    const int ok = want_color ? color : want_depth ? depth : (!color && !depth);
    if (!ok) {
        static u32 logs;
        if (logs++ < 16)
            VK_LOG("engine: stale %s release of object %u (kind %d%s, %ux%u) refused\n",
                   want_color ? "colour target" : want_depth ? "depth target" : "texture", handle,
                   (int)o->kind, o->snapshot ? " snapshot" : "", o->w, o->h);
    }
    return ok;
}
static void vk_eng_texture_release(void* user, u32 handle)
{
    if (vk_eng_release_kind_ok(handle, 0, 0)) vk_eng_release(user, handle);
}
static void vk_eng_color_target_release(void* user, u32 handle)
{
    if (vk_eng_release_kind_ok(handle, 1, 0)) vk_eng_release(user, handle);
}
static void vk_eng_depth_target_release(void* user, u32 handle)
{
    if (vk_eng_release_kind_ok(handle, 0, 1)) vk_eng_release(user, handle);
}

static void vk_eng_snapshot_pool_drain(void);

static void vk_eng_shutdown(void* user)
{
    vk_pt_stop();   /* joins the show thread before anything it uses goes */
    vk_eng2_shutdown(user);
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++) vk_eng_release(user, i);
    vk_eng_snapshot_pool_drain();
    vk_eb_release();
    vk_ms_shutdown();
    vk_eng_guest_images_release();
    vk_destroy_buffer(&s_rb_stage);
    vk_destroy_buffer(&s_up_stage);
}

static void vk_eng_submit_and_wait(void* user, u32 reason)
{
    (void)user; (void)reason;      /* every other submission has already completed */
    if (s_eb_pending) vk_eng_flush();
}

static int s_next_rt_is_display = 0;
void rsx_vk_set_next_rt_display(int is_display) { s_next_rt_is_display = is_display ? 1 : 0; }

static u32 vk_eng_target_max_h(void)
{
    static int cached = -1;
    if (cached >= 0) return (u32)cached;
    const char* e = getenv("RSX_VK_TARGET_RES");
    if (e && e[0]) {
        if (strcmp(e, "native") == 0 || strcmp(e, "1080") == 0 || strcmp(e, "0") == 0)
            cached = 0;
        else {
            int v = atoi(e);
            cached = (v >= 360 && v <= 2160) ? v : 0;
        }
    } else {
#ifdef __ANDROID__
        /* Keep native 1080p for display/HUD/menus on all Android GPUs (Split Full HD:
         * entry/mid GPUs lacking HW BC like Adreno 610 scale only 3D offscreen RTs
         * to 720p while flagship GPUs stay native 1080p everywhere). */
        cached = 0;
#else
        cached = 0;
#endif
    }
    if (cached > 0)
        VK_LOG("render target max height: %dp (RSX_VK_TARGET_RES=1080 for native)\n", cached);
    return (u32)cached;
}

static u32 vk_eng_offscreen_max_h(void)
{
    static int cached = -1;
    if (cached >= 0) return (u32)cached;
    const char* e = getenv("RSX_VK_OFFSCREEN_RES");
    if (e && e[0]) {
        if (strcmp(e, "native") == 0 || strcmp(e, "1080") == 0 || strcmp(e, "0") == 0)
            cached = 0;
        else {
            int v = atoi(e);
            cached = (v >= 360 && v <= 2160) ? v : 0;
        }
        VK_LOG("render target offscreen max height: %dp (display=%dp)\n",
               cached ? cached : 1080, vk_eng_target_max_h() ? (int)vk_eng_target_max_h() : 1080);
    } else {
#ifdef __ANDROID__
        const u32 disp = vk_eng_target_max_h();
        if (disp > 0) {
            cached = (int)disp;
        } else {
            cached = s_vk.bc_ok ? 0 : 720;
            if (cached > 0)
                VK_LOG("render target Split Full HD auto: display=1080p native, offscreen=%dp (no HW BC)\n", cached);
        }
#else
        cached = (int)vk_eng_target_max_h();
#endif
    }
    return (u32)cached;
}

/* Automatic graphics: every full-size target has the height it chose. */
static u32 s_auto_height;              /* what the targets have now; 0 = not automatic */
static int vk_auto_dims(u32* w, u32* h)
{
    if (!s_auto_height && !(s_auto_height = (u32)auto_gfx_height())) return 0;
    if (*w >= 1280u && *h != s_auto_height) {
        *w = (*w * s_auto_height + *h / 2u) / *h;
        *h = s_auto_height;
    }
    return 1;
}

static void vk_eng_scale_dims(u32* w, u32* h)
{
    const int is_disp = s_next_rt_is_display;
    if (vk_auto_dims(w, h)) return;
    const u32 mh = is_disp ? vk_eng_target_max_h() : vk_eng_offscreen_max_h();
    if (!mh || *h <= mh || *w < 1280u) {
        static int logged_native[2] = {0, 0};
        if (*w >= 1280u && !logged_native[is_disp]) {
            VK_LOG("render target scaling (%s): %ux%u -> native\n",
                   is_disp ? "display" : "offscreen", *w, *h);
            logged_native[is_disp] = 1;
        }
        return;
    }
    const u32 nw = (*w * mh + (*h / 2u)) / *h;
    static int logged[2] = {0, 0};
    if (!logged[is_disp]) {
        VK_LOG("render target scaling (%s): %ux%u -> %ux%u\n",
               is_disp ? "display" : "offscreen", *w, *h, nw, mh);
        logged[is_disp] = 1;
    }
    *w = nw;
    *h = mh;
}

static u32 vk_eng_color_target_create(void* user, rsx_be_format fmt, u32 w, u32 h,
                                      const void* seed, u32 seed_row_bytes)
{
    (void)user;
    u32 bpp;
    const VkFormat vf = vk_eng_format(fmt, &bpp);
    /* Only formats the E2 passes are built for (vk_eng_rt_index). */
    if (vk_eng_rt_index(vf) < 0 || !w || !h || w > vk_max_dim() || h > vk_max_dim()) {
        VK_LOG("engine: colour target format %d %ux%u not supported yet\n", (int)fmt, w, h);
        return 0;
    }
    const u32 gw = w, gh = h;
    u32 rw = w, rh = h;
    if (!seed) vk_eng_scale_dims(&rw, &rh);
    const u32 hd = vk_eng_alloc();
    if (!hd) return 0;
    vk_eng_obj* o = &s_eobj[hd];
    o->resizable = !seed;
    if (vk_create_image(&o->im, vf, rw, rh,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT)) {
        vk_destroy_image(&o->im); return 0;
    }
    if (vk_ms_samples(vf) > 1 &&
        vk_create_image_samples(&o->ms, vf, rw, rh, 1, vk_ms_samples(vf),
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT)) {
        VK_LOG("engine: no memory for a %ux%u target with %u samples\n", rw, rh, vk_ms_samples(vf));
        vk_destroy_image(&o->ms); vk_destroy_image(&o->im); return 0;
    }
    o->kind = VK_ENG_COLOR; o->fmt = vf; o->bpp = bpp; o->w = rw; o->h = rh;
    o->guest_w = gw; o->guest_h = gh;
    o->image_id = hd;
    o->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    {
        const int batch = vk_eb_active();
        if (batch && s_eb_pending) vk_eb_end_rp();
        int rc = (batch && s_eb_pending) ? 0 : vk_begin();
        if (rc) { vk_eng_release(user, hd); return 0; }
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkClearColorValue zero = { .float32 = { 0.0f, 0.0f, 0.0f, 0.0f } };
        VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        pvkCmdClearColorImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &r);
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        o->ms_stale = 2;               /* never written: vk_ms_clear starts from UNDEFINED */
        vk_ms_clear(s_vk.cmd, o, VK_IMAGE_ASPECT_COLOR_BIT, &(VkClearValue){ .color = zero });
        if (batch) {
            if (++s_eb_pending >= vk_eb_max()) vk_eng_flush();
        } else if (vk_submit_and_wait()) {
            vk_eng_release(user, hd); return 0;
        }
    }
    if (seed && seed_row_bytes) {
        if (vk_eb_active() && s_eb_pending) vk_eb_end_rp();
        if (vk_eb_active() ? (!s_eb_pending && vk_begin()) : vk_begin()) return hd;
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        if (!vk_eb_active()) vk_submit_and_wait();
        vk_eng_upload(o->im.img, 0, 0, w, h, bpp, seed, seed_row_bytes);
        o->ms_stale = 1;
        if (vk_eb_active() && s_eb_pending) vk_eb_end_rp();
        if (vk_eb_active() ? (!s_eb_pending && vk_begin()) : vk_begin()) return hd;
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if (!vk_eb_active()) vk_submit_and_wait();
    }
    return hd;
}

static u32 vk_eng_depth_target_create(void* user, u32 w, u32 h)
{
    (void)user;
    if (!w || !h || w > vk_max_dim() || h > vk_max_dim()) return 0;
    const u32 gw = w, gh = h;
    u32 rw = w, rh = h;
    vk_eng_scale_dims(&rw, &rh);
    const u32 hd = vk_eng_alloc();
    if (!hd) return 0;
    vk_eng_obj* o = &s_eobj[hd];
    o->resizable = 1;
    if (vk_create_image(&o->im, s_vk.depth_format, rw, rh,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                        (vk_ms_on() ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u),
                        s_vk.depth_aspect)) {
        vk_destroy_image(&o->im); return 0;
    }
    if (vk_ms_on() &&
        vk_create_image_samples(&o->ms, s_vk.depth_format, rw, rh, 1, (u32)s_ms.samples,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                s_vk.depth_aspect)) {
        VK_LOG("engine: no memory for a %ux%u depth target with %d samples\n", rw, rh, s_ms.samples);
        vk_destroy_image(&o->ms); vk_destroy_image(&o->im); return 0;
    }
    o->kind = VK_ENG_DEPTH; o->fmt = s_vk.depth_format; o->w = rw; o->h = rh;
    o->guest_w = gw; o->guest_h = gh;
    o->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    /* Far plane, for the reason the display depth starts there. */
    {
        const int batch = vk_eb_active();
        if (batch && s_eb_pending) vk_eb_end_rp();
        int rc = (batch && s_eb_pending) ? 0 : vk_begin();
        if (rc) { vk_eng_release(user, hd); return 0; }
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkClearDepthStencilValue far_plane = { 1.0f, 0 };
        VkImageSubresourceRange r = { s_vk.depth_aspect, 0, 1, 0, 1 };
        pvkCmdClearDepthStencilImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &far_plane, 1, &r);
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        o->ms_stale = 2;
        vk_ms_clear(s_vk.cmd, o, s_vk.depth_aspect, &(VkClearValue){ .depthStencil = far_plane });
        if (batch) {
            if (++s_eb_pending >= vk_eb_max()) vk_eng_flush();
        } else if (vk_submit_and_wait()) {
            vk_eng_release(user, hd); return 0;
        }
    }
    return hd;
}

static void vk_eng_bind_targets(void* user, const u32* surfaces, u32 count, u32 depth)
{
    (void)user;
    if (count > RSX_BE_MAX_COLOR_TARGETS) count = RSX_BE_MAX_COLOR_TARGETS;
    for (u32 i = 0; i < RSX_BE_MAX_COLOR_TARGETS; i++)
        s_eng_bound.rt[i] = (i < count && surfaces) ? surfaces[i] : 0;
    s_eng_bound.nrt = count;
    s_eng_bound.depth = depth;
}

static void vk_eng_flush_pending_clear(vk_eng_obj* o)
{
    if (!o || !o->pending_clear) return;
    const u8 pc = o->pending_clear;
    o->pending_clear = 0;
    const int batched = vk_eb_active();
    if (batched && s_eb_pending) vk_eb_end_rp();
    if (batched ? (!s_eb_pending && vk_begin()) : vk_begin()) return;
    if (o->kind == VK_ENG_COLOR && (pc & 1u)) {
        VkClearColorValue v;
        memcpy(v.float32, o->clear_rgba, sizeof v.float32);
        VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        pvkCmdClearColorImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &v, 1, &r);
        vk_ms_clear(s_vk.cmd, o, VK_IMAGE_ASPECT_COLOR_BIT, &(VkClearValue){ .color = v });
    } else if (o->kind == VK_ENG_DEPTH && (pc & 6u)) {
        VkImageAspectFlags aspect = 0;
        if (pc & 2u) aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if (pc & 4u) aspect |= s_vk.depth_aspect & VK_IMAGE_ASPECT_STENCIL_BIT;
        if (aspect) {
            VkClearDepthStencilValue d = { o->clear_d, o->clear_s };
            VkImageSubresourceRange r = { aspect, 0, 1, 0, 1 };
            vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            pvkCmdClearDepthStencilImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &d, 1, &r);
            vk_ms_clear(s_vk.cmd, o, aspect, &(VkClearValue){ .depthStencil = d });
        }
    }
    if (batched) vk_eb_recorded();
    else vk_submit_and_wait();
}

static void vk_eng_clear_color(void* user, u32 surface, const float rgba[4])
{
    (void)user;
    /* The debug hook reports the last colour asked for, as Metal's does. */
    s_vk.clear_argb = ((u32)(rgba[3] * 255.0f + 0.5f) << 24) |
                      ((u32)(rgba[0] * 255.0f + 0.5f) << 16) |
                      ((u32)(rgba[1] * 255.0f + 0.5f) <<  8) |
                       (u32)(rgba[2] * 255.0f + 0.5f);
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (!o) return;
    vk_swap_forget(o);
    if (vk_eb_active()) {
        if (s_eb_pending) vk_eb_end_rp_why(RP_END_CLRC);
        memcpy(o->clear_rgba, rgba, sizeof o->clear_rgba);
        o->pending_clear = 1u;
        return;
    }
    if (vk_begin()) return;
    VkClearColorValue v;
    memcpy(v.float32, rgba, sizeof v.float32);
    VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    pvkCmdClearColorImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &v, 1, &r);
    vk_ms_clear(s_vk.cmd, o, VK_IMAGE_ASPECT_COLOR_BIT, &(VkClearValue){ .color = v });
    vk_submit_and_wait();
}

static void vk_eng_clear_depth_stencil(void* user, u32 depth, u32 flags,
                                       float depth_value, u8 stencil)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(depth, VK_ENG_DEPTH);
    VkImageAspectFlags aspect = 0;
    if (flags & RSX_BE_CLEAR_DEPTH) aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
    if (flags & RSX_BE_CLEAR_STENCIL) aspect |= s_vk.depth_aspect & VK_IMAGE_ASPECT_STENCIL_BIT;
    if (!o || !aspect) return;
    if (vk_eb_active()) {
        if (s_eb_pending) vk_eb_end_rp_why(RP_END_CLRD);
        if (flags & RSX_BE_CLEAR_DEPTH) { o->clear_d = depth_value; o->pending_clear |= 2u; o->depth_written = 0; }
        if ((flags & RSX_BE_CLEAR_STENCIL) && (s_vk.depth_aspect & VK_IMAGE_ASPECT_STENCIL_BIT)) {
            o->clear_s = stencil; o->pending_clear |= 4u; o->depth_written = 0;
        }
        return;
    }
    if (vk_begin()) return;
    VkClearDepthStencilValue d = { depth_value, stencil };
    VkImageSubresourceRange r = { aspect, 0, 1, 0, 1 };
    vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    pvkCmdClearDepthStencilImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &d, 1, &r);
    vk_ms_clear(s_vk.cmd, o, aspect, &(VkClearValue){ .depthStencil = d });
    vk_submit_and_wait();
}

/* ---------------------------------------------------------------------------
 * Opt-in present thread (PS3RECOMP_RSX_PRESENT_THREAD=1)
 *
 * rsx_present_thread.h owns the ring, the show thread and the counters; these
 * are the Vulkan halves, on the register-file engine path. The vtable path
 * keeps the ordinary present, with a one-time message. A periodic frame dump
 * (PS3RECOMP_VK_DUMP, every PS3RECOMP_VK_DUMP_EVERY-th frame) is copied from
 * the staging image of each dumped frame and written by the presenting
 * thread; the show thread and the window are untouched.
 *
 * Stage (the presenting thread, under present_mu like vk_eng_present): after
 * a full dependency on everything submitted before, blit the flipped surface
 * into this slot's staging image on a command buffer of the stage's own pool,
 * and submit. present_order then makes the walker's next command buffer wait
 * for that copy, so no later write reaches the surface before it is read.
 * Nothing waits for a swapchain image.
 *
 * Show (the present thread): acquire a swapchain image with a finite timeout,
 * so a shutdown is never stuck behind it; on the show's own pool blit the
 * staging image into the offscreen target and that into the image (the same
 * letterboxed window blit as every present); submit, waiting for the image on
 * the GPU, and present. The stage it shows was submitted before the slot was
 * handed over, so queue order puts the show after it, and a later stage into
 * the same slot after the show. In this mode only the show thread uses the
 * offscreen target and the swapchain.
 *
 * Off (the default) none of this is created and vk_eng_present is unchanged.
 * -------------------------------------------------------------------------*/
#define VK_PT_STAGE_CMDS 6
#define VK_PT_SHOW_SLOTS 3
static struct {
    rsx_present_thread* pt;
    int stopping;                                   /* atomic */
    VkCommandPool stage_pool;                       /* presenting thread */
    VkCommandBuffer stage_cmds[VK_PT_STAGE_CMDS];
    VkFence stage_fences[VK_PT_STAGE_CMDS];
    int stage_busy[VK_PT_STAGE_CMDS];               /* atomic: submitted, not yet waited */
    u32 stage_next;
    unsigned long long staged;                      /* presenting thread: frames staged */
    vk_image img[RSX_PRESENT_THREAD_MAX_DEPTH];     /* the staging images */
    u32 img_w[RSX_PRESENT_THREAD_MAX_DEPTH], img_h[RSX_PRESENT_THREAD_MAX_DEPTH];
    int img_fresh[RSX_PRESENT_THREAD_MAX_DEPTH];    /* still UNDEFINED */
    VkCommandPool show_pool;                        /* present thread */
    VkCommandBuffer show_cmds[VK_PT_SHOW_SLOTS];
    VkFence show_fences[VK_PT_SHOW_SLOTS];
    VkSemaphore show_acquire[VK_PT_SHOW_SLOTS];
    int show_busy[VK_PT_SHOW_SLOTS];
    u32 show_next;
} s_vpt;

/* Any thread: every stage copy submitted so far has finished (a surface is
 * about to be destroyed). */
static void vk_pt_wait_stages(void)
{
    for (u32 i = 0; i < VK_PT_STAGE_CMDS; i++)
        if (__atomic_load_n(&s_vpt.stage_busy[i], __ATOMIC_ACQUIRE) && s_vpt.stage_fences[i])
            VK_HITCH(HT_FENCE, vk_wait_fence(&s_vpt.stage_fences[i]));
}

static void vk_pt_destroy_image(u32 slot)   /* the queue is idle */
{
    vk_image* im = &s_vpt.img[slot];
    if (im->view) pvkDestroyImageView(s_vk.device, im->view, NULL);
    if (im->img)  pvkDestroyImage(s_vk.device, im->img, NULL);
    if (im->mem)  pvkFreeMemory(s_vk.device, im->mem, NULL);
    memset(im, 0, sizeof *im);
    s_vpt.img_w[slot] = s_vpt.img_h[slot] = 0;
}

static int vk_pt_stage(void* user, uint32_t slot, uint32_t surface)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (!o || slot >= RSX_PRESENT_THREAD_MAX_DEPTH) return 0;
    /* The staging image has the offscreen target's size, which the window
     * blit reads. vk_create_image makes a view, so it needs a viewable usage
     * besides the transfers. */
    if (!s_vpt.img[slot].img) {
        if (vk_create_image(&s_vpt.img[slot], VK_FORMAT_R8G8B8A8_UNORM, s_vk.width, s_vk.height,
                            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                            VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) {
            VK_LOG("present thread: staging image could not be created\n");
            return 0;
        }
        s_vpt.img_w[slot] = s_vk.width; s_vpt.img_h[slot] = s_vk.height;
        s_vpt.img_fresh[slot] = 1;
    }
    const u32 c = s_vpt.stage_next;
    s_vpt.stage_next = (c + 1u) % VK_PT_STAGE_CMDS;
    if (__atomic_load_n(&s_vpt.stage_busy[c], __ATOMIC_ACQUIRE)) {   /* six stages back: GPU lag only */
        VK_HITCH(HT_FENCE, vk_wait_fence(&s_vpt.stage_fences[c]));
        __atomic_store_n(&s_vpt.stage_busy[c], 0, __ATOMIC_RELEASE);
    }
    pthread_mutex_lock(&s_vk.present_mu);
    VkCommandBuffer cb = s_vpt.stage_cmds[c];
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (pvkResetCommandBuffer(cb, 0) != VK_SUCCESS || pvkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) {
        pthread_mutex_unlock(&s_vk.present_mu);
        VK_LOG("present thread: stage recording failed\n");
        return 0;
    }
    vk_cmd_after_everything(cb);
    vk_barrier_image_on(cb, o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    vk_barrier_image_on(cb, s_vpt.img[slot].img, VK_IMAGE_ASPECT_COLOR_BIT,
                        s_vpt.img_fresh[slot] ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_GENERAL);
    VkImageBlit blit = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = { { 0, 0, 0 }, { (int32_t)o->w, (int32_t)o->h, 1 } },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = { { 0, 0, 0 }, { (int32_t)s_vk.width, (int32_t)s_vk.height, 1 } },
    };
    pvkCmdBlitImage(cb, o->im.img, VK_IMAGE_LAYOUT_GENERAL,
                    s_vpt.img[slot].img, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                    (o->w == s_vk.width && o->h == s_vk.height) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    /* PS3RECOMP_VK_DUMP: every dump_every-th staged frame is also copied from
     * its staging image into `readback` (which only a read-back present uses,
     * and there is none in this mode) and written out once the stage has run,
     * on this thread, as the read-back present does. */
    const int dump = s_vk.dump_path && s_vk.readback.buf && (++s_vpt.staged % s_vk.dump_every) == 0;
    if (dump) {
        vk_barrier_image_on(cb, s_vpt.img[slot].img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .imageExtent = { s_vk.width, s_vk.height, 1 },
        };
        pvkCmdCopyImageToBuffer(cb, s_vpt.img[slot].img, VK_IMAGE_LAYOUT_GENERAL,
                                s_vk.readback.buf, 1, &region);
        VkBufferMemoryBarrier host = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = s_vk.readback.buf, .offset = 0, .size = VK_WHOLE_SIZE,
        };
        pvkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                              0, 0, NULL, 1, &host, 0, NULL);
    }
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                        .commandBufferCount = 1, .pCommandBuffers = &cb };
    pvkResetFences(s_vk.device, 1, &s_vpt.stage_fences[c]);
    if (pvkEndCommandBuffer(cb) != VK_SUCCESS || vk_queue_submit(&si, s_vpt.stage_fences[c]) != VK_SUCCESS) {
        pthread_mutex_unlock(&s_vk.present_mu);
        VK_LOG("present thread: stage submission failed\n");
        return 0;
    }
    __atomic_store_n(&s_vpt.stage_busy[c], 1, __ATOMIC_RELEASE);
    s_vpt.img_fresh[slot] = 0;
    s_vk.present_order = 1;                 /* later writes wait for this copy */
    pthread_mutex_unlock(&s_vk.present_mu);
    if (dump) {
        /* Outside present_mu, so a held stage can leave its hold. Only this
         * thread stages, so `readback` is not reused meanwhile. A dumped
         * frame waits for its copy, as a read-back present does. */
        VK_HITCH(HT_FENCE, vk_wait_fence(&s_vpt.stage_fences[c]));
        vk_invalidate(&s_vk.readback);
        const unsigned char* px = (const unsigned char*)s_vk.readback.ptr;
        const size_t centre = ((size_t)(s_vk.height / 2) * s_vk.width + s_vk.width / 2) * 4;
        s_vk.last_center = ((u32)px[centre] << 16) | ((u32)px[centre + 1] << 8) | (u32)px[centre + 2];
        s_vk.present_readback_count++;
        vk_dump_ppm(px);
    }
    return 1;
}

/* When each frame was shown, from the present thread to the thread that keeps the FPS counters. */
#define VK_PT_SHOWN 16u
static double s_pt_shown[VK_PT_SHOWN];
static u32 s_pt_shown_n, s_pt_counted;

/* Presenting thread, once per staged frame. */
static void vk_pt_fps(void)
{
    const u32 n = __atomic_load_n(&s_pt_shown_n, __ATOMIC_ACQUIRE);
    if (!s_vk.fps_on) { s_pt_counted = n; return; }
    metal_frame_rate_guest(&s_vk.fps);
    if (n - s_pt_counted > VK_PT_SHOWN) s_pt_counted = n - VK_PT_SHOWN;
    while (s_pt_counted != n) metal_frame_rate_presented(&s_vk.fps, s_pt_shown[s_pt_counted++ % VK_PT_SHOWN]);
    vk_fps_report(0);
}

static int vk_pt_show(void* user, uint32_t slot, rsx_present_show_timing* timing)
{
    (void)user;
    if (slot >= RSX_PRESENT_THREAD_MAX_DEPTH || !s_vpt.img[slot].img) return 0;
    const uint64_t t0 = rsx_present_thread_now();
    const u32 k = s_vpt.show_next;
    s_vpt.show_next = (k + 1u) % VK_PT_SHOW_SLOTS;
    if (s_vpt.show_busy[k]) {
        VK_HITCH(HT_FENCE, vk_wait_fence(&s_vpt.show_fences[k]));
        s_vpt.show_busy[k] = 0;
    }
    u32 idx = 0;
    int window = vk_window_ready();
    if (window) {
        VkResult r;
        for (;;) {
            r = pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, 100000000ull /* 100 ms */,
                                       s_vpt.show_acquire[k], VK_NULL_HANDLE, &idx);
            if ((r == VK_TIMEOUT || r == VK_NOT_READY) && !__atomic_load_n(&s_vpt.stopping, __ATOMIC_ACQUIRE))
                continue;
            break;
        }
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) { vk_swapchain_lost(); window = 0; }
        else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
            if (r != VK_TIMEOUT && r != VK_NOT_READY)
                VK_LOG("present thread: vkAcquireNextImageKHR failed (VkResult %d)\n", (int)r);
            window = 0;
        }
        if (!window) { timing->acquire_ns = rsx_present_thread_now() - t0; return 0; }
    }
    const uint64_t t1 = rsx_present_thread_now();
    timing->acquire_ns = t1 - t0;
    VkCommandBuffer cb = s_vpt.show_cmds[k];
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (pvkResetCommandBuffer(cb, 0) != VK_SUCCESS || pvkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) {
        VK_LOG("present thread: show recording failed\n");
        return 0;   /* an acquired image stays unpresented; a later acquire recycles it */
    }
    vk_barrier_image_on(cb, s_vpt.img[slot].img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    vk_barrier_image_on(cb, s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    VkImageBlit blit = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = { { 0, 0, 0 }, { (int32_t)s_vpt.img_w[slot], (int32_t)s_vpt.img_h[slot], 1 } },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = { { 0, 0, 0 }, { (int32_t)s_vk.width, (int32_t)s_vk.height, 1 } },
    };
    pvkCmdBlitImage(cb, s_vpt.img[slot].img, VK_IMAGE_LAYOUT_GENERAL,
                    s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                    (s_vpt.img_w[slot] == s_vk.width && s_vpt.img_h[slot] == s_vk.height)
                        ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    if (window) vk_record_window_blit(cb, idx);
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                        .waitSemaphoreCount = window ? 1u : 0u, .pWaitSemaphores = &s_vpt.show_acquire[k],
                        .pWaitDstStageMask = &wait_stage,
                        .commandBufferCount = 1, .pCommandBuffers = &cb,
                        .signalSemaphoreCount = window ? 1u : 0u,
                        .pSignalSemaphores = window ? &s_vk.sc_done[idx] : NULL };
    pvkResetFences(s_vk.device, 1, &s_vpt.show_fences[k]);
    if (pvkEndCommandBuffer(cb) != VK_SUCCESS || vk_queue_submit(&si, s_vpt.show_fences[k]) != VK_SUCCESS) {
        VK_LOG("present thread: show submission failed\n");
        return 0;
    }
    s_vpt.show_busy[k] = 1;
    __atomic_add_fetch(&s_vk.presented, 1, __ATOMIC_RELAXED);
    if (window) {
        VkPresentInfoKHR pi = {
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .waitSemaphoreCount = 1, .pWaitSemaphores = &s_vk.sc_done[idx],
            .swapchainCount = 1, .pSwapchains = &s_vk.swapchain, .pImageIndices = &idx,
        };
        const VkResult r = vk_queue_present(&pi);
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
            perf_overlay_presented();
            vk_auto_presented();
            s_pt_shown[s_pt_shown_n % VK_PT_SHOWN] = vk_now_seconds();
            __atomic_store_n(&s_pt_shown_n, s_pt_shown_n + 1u, __ATOMIC_RELEASE);
        }
        if (r == VK_ERROR_OUT_OF_DATE_KHR) vk_swapchain_lost();
        else if (r == VK_SUBOPTIMAL_KHR) {
            static int said;
            if (!said) { said = 1; VK_LOG("present is suboptimal; keeping the swapchain\n"); }
        } else if (r != VK_SUCCESS) VK_LOG("present thread: vkQueuePresentKHR failed (VkResult %d)\n", (int)r);
    }
    timing->blit_ns = rsx_present_thread_now() - t1;
    return 1;
}

static void vk_pt_discard(void* user, uint32_t slot)
{
    (void)user; (void)slot;   /* the staging image stays for the slot's next frame */
}

static void vk_pt_stop(void)
{
    __atomic_store_n(&s_vpt.stopping, 1, __ATOMIC_RELEASE);
    rsx_present_thread_destroy(s_vpt.pt);   /* joins; discards what is still staged */
    s_vpt.pt = NULL;
    if (!s_vk.device || (!s_vpt.stage_pool && !s_vpt.show_pool)) { memset(&s_vpt, 0, sizeof s_vpt); return; }
    vk_device_idle();
    for (u32 i = 0; i < RSX_PRESENT_THREAD_MAX_DEPTH; i++) vk_pt_destroy_image(i);
    for (u32 i = 0; i < VK_PT_STAGE_CMDS; i++)
        if (s_vpt.stage_fences[i]) pvkDestroyFence(s_vk.device, s_vpt.stage_fences[i], NULL);
    for (u32 i = 0; i < VK_PT_SHOW_SLOTS; i++) {
        if (s_vpt.show_fences[i]) pvkDestroyFence(s_vk.device, s_vpt.show_fences[i], NULL);
        if (s_vpt.show_acquire[i]) pvkDestroySemaphore(s_vk.device, s_vpt.show_acquire[i], NULL);
    }
    if (s_vpt.stage_pool) pvkDestroyCommandPool(s_vk.device, s_vpt.stage_pool, NULL);
    if (s_vpt.show_pool) pvkDestroyCommandPool(s_vk.device, s_vpt.show_pool, NULL);
    memset(&s_vpt, 0, sizeof s_vpt);
}

static void vk_pt_start(void)
{
    if (s_vpt.pt || !s_vk.device) return;
    memset(&s_vpt, 0, sizeof s_vpt);
    VkCommandPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                    .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                    .queueFamilyIndex = s_vk.queue_family };
    VkCommandBufferAllocateInfo cai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY };
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkSemaphoreCreateInfo semi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    int ok = pvkCreateCommandPool(s_vk.device, &pci, NULL, &s_vpt.stage_pool) == VK_SUCCESS &&
             pvkCreateCommandPool(s_vk.device, &pci, NULL, &s_vpt.show_pool) == VK_SUCCESS;
    if (ok) {
        cai.commandPool = s_vpt.stage_pool; cai.commandBufferCount = VK_PT_STAGE_CMDS;
        ok = pvkAllocateCommandBuffers(s_vk.device, &cai, s_vpt.stage_cmds) == VK_SUCCESS;
    }
    if (ok) {
        cai.commandPool = s_vpt.show_pool; cai.commandBufferCount = VK_PT_SHOW_SLOTS;
        ok = pvkAllocateCommandBuffers(s_vk.device, &cai, s_vpt.show_cmds) == VK_SUCCESS;
    }
    for (u32 i = 0; ok && i < VK_PT_STAGE_CMDS; i++)
        ok = pvkCreateFence(s_vk.device, &fci, NULL, &s_vpt.stage_fences[i]) == VK_SUCCESS;
    for (u32 i = 0; ok && i < VK_PT_SHOW_SLOTS; i++)
        ok = pvkCreateFence(s_vk.device, &fci, NULL, &s_vpt.show_fences[i]) == VK_SUCCESS &&
             pvkCreateSemaphore(s_vk.device, &semi, NULL, &s_vpt.show_acquire[i]) == VK_SUCCESS;
    if (ok) {
        const rsx_present_hooks hooks = { NULL, vk_pt_stage, vk_pt_show, vk_pt_discard };
        s_vpt.pt = rsx_present_thread_create(&hooks,
                       rsx_present_thread_depth_from(getenv("PS3RECOMP_RSX_PRESENT_THREAD_DEPTH")));
    }
    if (!s_vpt.pt) {
        VK_LOG("present thread could not start; presents stay on the presenting thread\n");
        vk_pt_stop();
    }
}

/* The named surface becomes the frame: blit it onto the display image, then
 * the existing present does the readback, the PPM dump and the window. */
#ifdef __ANDROID__
extern void ps3_android_adpf_frame(void);
#endif
static void vk_settings_aniso(void)
{
    s_vk.aniso_req = gfx_live(GFX_ANISO);
    s_vk.aniso_applied = (float)s_vk.aniso_req > s_vk.aniso_hw_max ? s_vk.aniso_hw_max : (float)s_vk.aniso_req;
    if (s_vk.aniso_req)
        VK_LOG("anisotropic filtering: mode=forced requested=%dx applied=%.0fx (hw_supported=%d hw_max=%.0fx)\n",
               s_vk.aniso_req, s_vk.aniso_applied, s_vk.aniso_ok, s_vk.aniso_hw_max);
    else
        VK_LOG("anisotropic filtering: mode=auto (game default, hw_supported=%d hw_max=%.0fx)\n",
               s_vk.aniso_ok, s_vk.aniso_hw_max);
    gfx_report("anisotropy", s_vk.aniso_req, s_vk.aniso_ok ? (int)s_vk.aniso_applied : 0,
               s_vk.aniso_ok ? "" : "this GPU has no anisotropic filtering");
}
/* Set from the options at start and again whenever one changes. */
static void vk_settings_batches(void)
{
    s_vk.gpu_sync = s_vk.strict || gfx_live(GFX_GPU_SYNC);
    s_vk.full_barrier = s_vk.strict || gfx_live(GFX_FULL_BARRIER) == 1;
    s_vk.quality = gfx_live(GFX_QUALITY);
    gfx_report("gpu_sync", gfx_live(GFX_GPU_SYNC), s_vk.gpu_sync, s_vk.strict ? "strict rendering mode" : "");
    gfx_report("full_barrier", gfx_live(GFX_FULL_BARRIER) == 1, s_vk.full_barrier, s_vk.strict ? "strict rendering mode" : "");
    vk_report_quality();
}
static void vk_settings_changed(unsigned changed)
{
    if (!changed) return;
    if (changed & (1u << GFX_ANISO)) vk_settings_aniso();
    if (changed & ((1u << GFX_GPU_SYNC) | (1u << GFX_FULL_BARRIER) | (1u << GFX_QUALITY))) {
        vk_dead_settle();                  /* a held pass counts on the slots taking turns */
        if (s_eb_pending) vk_eng_flush();
        vk_settings_batches();
    }
    if (changed & ((1u << GFX_ANISO) | (1u << GFX_QUALITY))) vk_eng_forget_samplers();
    if (changed & (1u << GFX_FPS_LOG)) {
        pthread_mutex_lock(&s_vk.present_mu);
        metal_frame_rate_reset(&s_vk.fps, vk_now_seconds());
        s_vk.fps_on = gfx_live(GFX_FPS_LOG);
        pthread_mutex_unlock(&s_vk.present_mu);
    }
    if ((changed & (1u << GFX_PRESENT_MODE)) && s_vk.windowed) s_vk_resized = 1;   /* the next present makes a new swapchain */
}

/* The automatic graphics chose another height: give every full-size target its
 * new size, keeping what is in it. Between frames, with the GPU idle; costs about
 * one frame, so the controller does it rarely. */
static int vk_auto_resize(u32 hd)
{
    vk_eng_obj* o = &s_eobj[hd];
    const int depth = o->kind == VK_ENG_DEPTH;
    const VkImageAspectFlags all = depth ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageLayout src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const VkImageLayout end = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const u32 samples = !o->ms.img ? 1u : depth ? (u32)s_ms.samples : vk_ms_samples(o->fmt);
    u32 w = o->guest_w, h = o->guest_h;
    vk_image im = { 0 }, ms = { 0 };
    if (!vk_auto_dims(&w, &h) || (w == o->w && h == o->h)) return 0;
    if (vk_create_image(&im, o->fmt, w, h,
                        (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) |
                        (!depth || vk_ms_on() ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u) |
                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, all) ||
        (samples > 1u && vk_create_image_samples(&ms, o->fmt, w, h, 1, samples,
                        (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                               : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) | VK_IMAGE_USAGE_TRANSFER_DST_BIT, all))) {
        VK_LOG("automatic resolution: no memory for a %ux%u target; it keeps %ux%u\n", w, h, o->w, o->h);
        vk_destroy_image(&im); vk_destroy_image(&ms);
        return 0;
    }
    if (vk_begin()) { vk_destroy_image(&im); vk_destroy_image(&ms); return 0; }
    VkFormatProperties fp;
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    pvkGetPhysicalDeviceFormatProperties(s_vk.phys, o->fmt, &fp);
    vk_img_transition(s_vk.cmd, im.img, all, VK_IMAGE_LAYOUT_UNDEFINED, dst);
    if ((fp.optimalTilingFeatures & need) == need) {
        VkImageBlit b = { .srcSubresource = { all, 0, 0, 1 }, .dstSubresource = { all, 0, 0, 1 },
                          .srcOffsets = { { 0, 0, 0 }, { (int32_t)o->w, (int32_t)o->h, 1 } },
                          .dstOffsets = { { 0, 0, 0 }, { (int32_t)w, (int32_t)h, 1 } } };
        vk_eng_transition(s_vk.cmd, o, src);
        pvkCmdBlitImage(s_vk.cmd, o->im.img, src, im.img, dst, 1, &b, depth ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    } else {                            /* as a new target */
        const VkImageSubresourceRange r = { all, 0, 1, 0, 1 };
        const VkClearColorValue zero = { .float32 = { 0.0f, 0.0f, 0.0f, 0.0f } };
        const VkClearDepthStencilValue far_plane = { 1.0f, 0 };
        if (depth) pvkCmdClearDepthStencilImage(s_vk.cmd, im.img, dst, &far_plane, 1, &r);
        else pvkCmdClearColorImage(s_vk.cmd, im.img, dst, &zero, 1, &r);
    }
    vk_img_transition(s_vk.cmd, im.img, all, dst, end);
    if (ms.img) vk_img_transition(s_vk.cmd, ms.img, all, VK_IMAGE_LAYOUT_UNDEFINED, end);
    vk_submit_and_wait();
    vk_destroy_image(&o->im);
    vk_ms_release(o);
    o->im = im; o->ms = ms; o->layout = end; o->w = w; o->h = h;
    if (ms.img) { o->ms_stale = 1; o->im_stale = 0; }
    for (u32 i = 1; !depth && i < VK_ENG_MAX_OBJ; i++) {
        vk_eng_obj* v = &s_eobj[i];
        if (v->kind != VK_ENG_VIEW || v->surface != hd) continue;
        VkImageView view = VK_NULL_HANDLE;
        if (vk_eng_make_view(im.img, v->fmt, 1, vk_remap(v->remap, v->rsx_fmt), 0, &view)) continue;
        pvkDestroyImageView(s_vk.device, v->im.view, NULL);
        v->im.view = view; v->w = w; v->h = h;
    }
    return 1;
}
static void vk_auto_frame(void)
{
    const u32 want = (u32)auto_gfx_height(), was = s_auto_height;
    if (!want || want == was) return;
    const double t0 = vk_now_seconds();
    u32 n = 0;
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++)
        if (s_eobj[i].kind == VK_ENG_DEPTH && s_eobj[i].im_stale) vk_ms_depth_out(&s_eobj[i]);
    vk_swap_settle();                       /* a swap still owed is copied at the old size */
    vk_dead_settle();
    if (s_eb_pending) vk_eng_flush();
    vk_slots_wait_all();
    vk_eng_drop_framebuffers();
    vk_eng_snapshot_pool_drain();
    s_auto_height = want;
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++) {
        const int target = (s_eobj[i].kind == VK_ENG_COLOR && !s_eobj[i].snapshot) || s_eobj[i].kind == VK_ENG_DEPTH;
        if (target && s_eobj[i].resizable) n += (u32)vk_auto_resize(i);
    }
    VK_LOG("automatic resolution: height %u -> %u, %u targets, %.1f ms\n", was, want, n, (vk_now_seconds() - t0) * 1e3);
}

static void vk_eng_present(void* user, u32 surface)
{
    (void)user;
    if (!s_vk.device) return;
    vk_auto_frame();
    vk_settings_changed(gfx_live_changes());
    vk_hitch_present();
#ifdef __ANDROID__
    ps3_android_adpf_frame();
#endif
    { vk_eng_obj* po = vk_eng_get(surface, VK_ENG_COLOR); if (po && po->pending_clear) vk_eng_flush_pending_clear(po); }
    if (s_vpt.pt) {   /* present thread: stage the surface and return (above) */
        if (s_eb_pending) vk_eng_flush();
        /* Present samples the colour surface: drain async batches first. */
        vk_slots_wait_all();
        (void)rsx_present_thread_submit(s_vpt.pt, surface);
        vk_pt_fps();
        s_g.last_draws = s_g.draws;
        s_g.draws = 0;
        return;
    }
    const double t_before = s_vk.fps_on ? vk_now_seconds() : 0.0;
    if (s_eb_pending) vk_eng_flush();   /* the present records on its own buffer */
    if (s_vk.fps_on) s_dp_s[5] += vk_now_seconds() - t_before;
    /* Direct present: chain draw-done semaphores into the present submit so the
     * CPU can start the next frame without vk_slots_wait_all. Read-back present
     * still drains on the CPU (it maps the readback buffer). */
    s_present_draw_nwait = 0;
    if (vk_present_direct_wanted()) {
        s_present_draw_nwait = vk_slots_collect_done(s_present_draw_waits, VK_DRAW_SLOTS);
        for (u32 i = 0; i < s_present_draw_nwait; i++)
            s_present_draw_stages[i] = VK_PIPELINE_STAGE_TRANSFER_BIT;
        int any_inflight = 0;
        for (int i = 0; i < VK_DRAW_SLOTS; i++) any_inflight |= s_slot[i].inflight;
        if (!s_present_draw_nwait && any_inflight)
            vk_slots_wait_all();   /* no done-sem; fall back to CPU drain */
        else {
            static int logged;
            if (!logged && s_present_draw_nwait) {
                VK_LOG("present: GPU-wait draw slots (no CPU wait_all)\n");
                logged = 1;
            }
        }
    } else {
        vk_slots_wait_all();
    }
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    pthread_mutex_lock(&s_vk.present_mu);
    VkCommandBuffer cb = vk_present_record_begin();
    if (cb) {
        const int direct_bypass = o && vk_present_direct_wanted() &&
                                  s_vk.windowed && s_vk.swapchain && !vk_window_hidden();
        if (direct_bypass) {
            vk_eng_transition(cb, o, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            s_present_src_img = o->im.img;
            s_present_src_w = o->w;
            s_present_src_h = o->h;
            s_present_src_layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        } else if (o) {
            vk_eng_transition(cb, o, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            vk_barrier_image_on(cb, s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
            VkImageBlit blit = {
                .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                .srcOffsets = { { 0, 0, 0 }, { (int32_t)o->w, (int32_t)o->h, 1 } },
                .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                .dstOffsets = { { 0, 0, 0 }, { (int32_t)s_vk.width, (int32_t)s_vk.height, 1 } },
            };
            pvkCmdBlitImage(cb, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                            (o->w == s_vk.width && o->h == s_vk.height) ? VK_FILTER_NEAREST
                                                                        : VK_FILTER_LINEAR);
        }
        if (s_vk.fps_on) s_dp_s[0] += vk_now_seconds() - t_before;
        vk_present_record_end(cb);
        s_present_src_img = VK_NULL_HANDLE;
    } else if (s_present_draw_nwait) {
        /* Present recording failed after collecting sems: CPU-drain so they
         * are not left signaled forever. */
        vk_slots_wait_all();
        s_present_draw_nwait = 0;
    }
    pthread_mutex_unlock(&s_vk.present_mu);
    s_g.last_draws = s_g.draws;
    s_g.draws = 0;
}

/* A target may be drawn smaller than the guest thinks it is (o->guest_w/h).
 * What the guest reads or writes then goes through an image of its size. */
static struct { vk_image im; VkFormat fmt; u32 w, h; } s_gsize[2];     /* colour, depth */
static int vk_eng_scaled(const vk_eng_obj* o)
{
    return o->guest_w && o->guest_h && (o->guest_w != o->w || o->guest_h != o->h);
}
static VkImage vk_eng_guest_image(const vk_eng_obj* o)
{
    const int d = o->kind == VK_ENG_DEPTH;
    if (s_gsize[d].im.img && s_gsize[d].fmt == o->fmt && s_gsize[d].w == o->guest_w && s_gsize[d].h == o->guest_h)
        return s_gsize[d].im.img;
    if (s_gsize[d].im.img) { vk_slots_wait_all(); vk_destroy_image(&s_gsize[d].im); }
    VkFormatProperties fp;
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    pvkGetPhysicalDeviceFormatProperties(s_vk.phys, o->fmt, &fp);
    if ((fp.optimalTilingFeatures & need) != need ||
        vk_create_image(&s_gsize[d].im, o->fmt, o->guest_w, o->guest_h,
                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        d ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT)) {
        static int said;
        if (!said++) VK_LOG("engine: this GPU cannot resize format %d; the guest cannot read or write that target\n", (int)o->fmt);
        vk_destroy_image(&s_gsize[d].im);
        return VK_NULL_HANDLE;
    }
    s_gsize[d].fmt = o->fmt; s_gsize[d].w = o->guest_w; s_gsize[d].h = o->guest_h;
    return s_gsize[d].im.img;
}
static void vk_eng_guest_images_release(void)
{
    for (int i = 0; i < 2; i++) { vk_destroy_image(&s_gsize[i].im); s_gsize[i].w = 0; }
}
/* Copy between a target and `rows`, both in guest pixels. Waits for the GPU. */
static int vk_eng_scaled_copy(vk_eng_obj* o, u32 x, u32 y, u32 w, u32 h, u8* rows, u32 row_bytes, int write)
{
    const int depth = o->kind == VK_ENG_DEPTH;
    const VkImageAspectFlags part = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageAspectFlags all = depth ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageLayout src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const size_t tight = (size_t)w * (depth ? 4u : o->bpp);
    if (x + w > o->guest_w || y + h > o->guest_h) return -1;
    if (o->pending_clear) vk_eng_flush_pending_clear(o);
    if (depth) vk_ms_depth_out(o);
    if (s_eb_pending) vk_eng_flush();
    vk_slots_wait_all();
    const VkImage g = vk_eng_guest_image(o);
    vk_buffer* const st = g ? vk_stage_get(write ? &s_up_stage : &s_rb_stage, (VkDeviceSize)tight * h,
                                           write ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : VK_BUFFER_USAGE_TRANSFER_DST_BIT) : NULL;
    if (!st) return -1;
    if (write) {
        for (u32 r = 0; r < h; r++) memcpy((u8*)st->ptr + r * tight, rows + (size_t)r * row_bytes, tight);
        vk_flush(st);
    }
    if (vk_begin()) return -1;
    VkBufferImageCopy c = { .imageSubresource = { part, 0, 0, 1 }, .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 } };
    /* The rectangle, on the guest's grid and on the target's. */
    const VkOffset3D ga = { (int32_t)x, (int32_t)y, 0 }, gb = { (int32_t)(x + w), (int32_t)(y + h), 1 };
    const VkOffset3D ta = { (int32_t)((u64)x * o->w / o->guest_w), (int32_t)((u64)y * o->h / o->guest_h), 0 };
    const VkOffset3D tb = { (int32_t)(((u64)(x + w) * o->w + o->guest_w - 1u) / o->guest_w),
                            (int32_t)(((u64)(y + h) * o->h + o->guest_h - 1u) / o->guest_h), 1 };
    VkImageBlit b = { .srcSubresource = { part, 0, 0, 1 }, .dstSubresource = { part, 0, 0, 1 } };
    const VkFilter f = depth ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    vk_img_transition(s_vk.cmd, g, all, VK_IMAGE_LAYOUT_UNDEFINED, dst);
    if (write) {
        pvkCmdCopyBufferToImage(s_vk.cmd, st->buf, g, dst, 1, &c);
        vk_img_transition(s_vk.cmd, g, all, dst, src);
        vk_eng_transition(s_vk.cmd, o, dst);
        b.srcOffsets[0] = ga; b.srcOffsets[1] = gb; b.dstOffsets[0] = ta; b.dstOffsets[1] = tb;
        pvkCmdBlitImage(s_vk.cmd, g, src, o->im.img, dst, 1, &b, f);
        vk_eng_transition(s_vk.cmd, o, depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if (o->ms.img) o->ms_stale = 1;
        if (depth) o->depth_written = 1;
        return vk_submit_and_wait() ? -1 : 0;
    }
    vk_eng_transition(s_vk.cmd, o, src);
    b.srcOffsets[0] = ta; b.srcOffsets[1] = tb; b.dstOffsets[0] = ga; b.dstOffsets[1] = gb;
    pvkCmdBlitImage(s_vk.cmd, o->im.img, src, g, dst, 1, &b, f);
    vk_img_transition(s_vk.cmd, g, all, dst, src);
    pvkCmdCopyImageToBuffer(s_vk.cmd, g, src, st->buf, 1, &c);
    VkBufferMemoryBarrier hb = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                                 .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
                                 .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                 .buffer = st->buf, .offset = 0, .size = VK_WHOLE_SIZE };
    pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &hb, 0, NULL);
    if (depth) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    if (vk_submit_and_wait()) return -1;
    vk_invalidate(st);
    for (u32 r = 0; r < h; r++) memcpy(rows + (size_t)r * row_bytes, (const u8*)st->ptr + r * tight, tight);
    return 0;
}

/* Pixels a 2D transfer put into guest memory, pushed into the colour target
 * that rectangle belongs to. */
static void vk_eng_color_target_write(void* user, u32 surface, u32 x, u32 y,
                                      u32 w, u32 h, const void* rows, u32 row_bytes)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (!o || o->fmt != VK_FORMAT_R8G8B8A8_UNORM) return;   /* rows are R,G,B,A */
    if (rows && w && h && vk_eng_scaled(o)) { (void)vk_eng_scaled_copy(o, x, y, w, h, (u8*)rows, row_bytes, 1); return; }
    if (!rows || !w || !h || x + w > o->w || y + h > o->h) return;
    if (o->pending_clear) vk_eng_flush_pending_clear(o);
    if (vk_eb_active() && s_eb_pending) vk_eb_end_rp();
    if (vk_eb_active() ? (!s_eb_pending && vk_begin()) : vk_begin()) return;
    vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (!vk_eb_active()) vk_submit_and_wait();
    vk_eng_upload_region(o->im.img, 0, 0, x, y, w, h, (size_t)w * o->bpp, h, rows, row_bytes);
    if (o->ms.img) o->ms_stale = 1;
    if (vk_eb_active() && s_eb_pending) vk_eb_end_rp();
    if (vk_eb_active() ? (!s_eb_pending && vk_begin()) : vk_begin()) return;
    vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (!vk_eb_active()) vk_submit_and_wait();
}

static void vk_eng_readback(void* user, u32 surface, u32 x, u32 y, u32 w, u32 h,
                            void* out, u32 out_pitch)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (o && out && out_pitch && w && h && vk_eng_scaled(o)) { (void)vk_eng_scaled_copy(o, x, y, w, h, (u8*)out, out_pitch, 0); return; }
    if (!o || !out || !out_pitch || !w || !h || x + w > o->w || y + h > o->h) return;
    if (o->pending_clear) vk_eng_flush_pending_clear(o);
    const size_t tight = (size_t)w * o->bpp;
    vk_buffer* const st = vk_stage_get(&s_rb_stage, (VkDeviceSize)tight * h, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    if (!st) return;
    if (!vk_begin()) {
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 },
        };
        pvkCmdCopyImageToBuffer(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, st->buf, 1, &region);
        VkBufferMemoryBarrier hb = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = st->buf, .offset = 0, .size = VK_WHOLE_SIZE,
        };
        pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                              0, 0, NULL, 1, &hb, 0, NULL);
        if (!vk_submit_and_wait()) {
            vk_invalidate(st);
            for (u32 row = 0; row < h; row++)
                memcpy((u8*)out + (size_t)row * out_pitch, (const u8*)st->ptr + (size_t)row * tight, tight);
        }
    }
}

/* ---- E3: textures ---------------------------------------------------------
 * The engine decodes every level to host rows (rsx_texture_decode) and hands
 * them over one upload each; the crossbar is a property of the view, so it
 * becomes the image view's component mapping. A cube map (faces == 6) is a
 * six-layer cube-compatible image, each face uploaded into its layer, sampled
 * through a CUBE view; the pipelines that sample one use the split set layout
 * (vk_eng_split_layout). */
static void vk_barrier_tex(VkImage img, VkImageLayout oldL, VkImageLayout newL,
                           VkAccessFlags srcA, VkAccessFlags dstA,
                           VkPipelineStageFlags srcS, VkPipelineStageFlags dstS)
{
    VkImageMemoryBarrier b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = srcA, .dstAccessMask = dstA,
        .oldLayout = oldL, .newLayout = newL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS },
    };
    pvkCmdPipelineBarrier(s_vk.cmd, srcS, dstS, 0, 0, NULL, 0, NULL, 1, &b);
}

/* Texture memory in blocks: a vkAllocateMemory costs about 2 ms on these
 * phones and a stage opens with 47 textures. A released texture is kept until
 * the last submission that may read it is done (s_ser), then its image goes
 * and its pages are free again. Render thread only. */
#define VK_TM_PAGE   4096u
#define VK_TM_PAGES  8192u                 /* 32 MB: a decoded 2048x2048 with its levels fits */
#define VK_TM_BLOCKS 48u
static struct { VkDeviceMemory mem; u32 type; u8 used[VK_TM_PAGES]; } s_tm[VK_TM_BLOCKS];
/* The time goes into clearing the pages, so another thread keeps some blocks
 * of the type in use ready. */
#define VK_TM_SPARE 2u
static struct { pthread_mutex_t mu; pthread_cond_t wake; pthread_t thread; int running, stop, typed; u32 type, n; VkDeviceMemory mem[VK_TM_SPARE]; }
    s_tms = { .mu = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER };
typedef struct { vk_image im; u32 block, page, pages; u64 serial; } vk_tm_gone;
static vk_tm_gone* s_tm_gone;
static u32 s_tm_gone_n, s_tm_gone_cap;

static void vk_tm_collect(int all)
{
    u32 kept = 0;
    for (u32 i = 0; i < s_tm_gone_n; i++) {
        vk_tm_gone* const t = &s_tm_gone[i];
        if (!all && t->serial > s_ser.done) { s_tm_gone[kept++] = *t; continue; }
        if (t->im.view) pvkDestroyImageView(s_vk.device, t->im.view, NULL);
        if (t->im.img) pvkDestroyImage(s_vk.device, t->im.img, NULL);
        if (t->im.mem) pvkFreeMemory(s_vk.device, t->im.mem, NULL);
        if (t->pages) memset(s_tm[t->block].used + t->page, 0, t->pages);
    }
    s_tm_gone_n = kept;
}

static VkResult vk_tm_alloc(u32 type, VkDeviceMemory* mem)
{
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = (VkDeviceSize)VK_TM_PAGE * VK_TM_PAGES, .memoryTypeIndex = type };
    return pvkAllocateMemory(s_vk.device, &mai, NULL, mem);
}
static void* vk_tm_spares(void* arg)
{
    (void)arg;
#ifdef __ANDROID__
    setpriority(PRIO_PROCESS, 0, 5);
#endif
    pthread_mutex_lock(&s_tms.mu);
    while (!s_tms.stop) {
        if (!s_tms.typed || s_tms.n == VK_TM_SPARE) { pthread_cond_wait(&s_tms.wake, &s_tms.mu); continue; }
        const u32 type = s_tms.type;
        pthread_mutex_unlock(&s_tms.mu);
        VkDeviceMemory mem = VK_NULL_HANDLE;
        const VkResult r = vk_tm_alloc(type, &mem);
        pthread_mutex_lock(&s_tms.mu);
        if (r != VK_SUCCESS) break;             /* no memory to spare: blocks are made on demand */
        s_tms.mem[s_tms.n++] = mem;
    }
    pthread_mutex_unlock(&s_tms.mu);
    return NULL;
}
static VkDeviceMemory vk_tm_take_spare(u32 type)
{
    VkDeviceMemory mem = VK_NULL_HANDLE;
    pthread_mutex_lock(&s_tms.mu);
    if (!s_tms.typed) { s_tms.typed = 1; s_tms.type = type; }
    if (!s_tms.running) s_tms.running = !pthread_create(&s_tms.thread, NULL, vk_tm_spares, NULL);
    if (s_tms.type == type && s_tms.n) mem = s_tms.mem[--s_tms.n];
    pthread_cond_signal(&s_tms.wake);
    pthread_mutex_unlock(&s_tms.mu);
    return mem;
}

static int vk_tm_block(u32 type)
{
    for (u32 b = 0; b < VK_TM_BLOCKS; b++) {
        if (s_tm[b].mem) continue;
        VkResult r = VK_SUCCESS;
        s_tm[b].mem = vk_tm_take_spare(type);
        if (!s_tm[b].mem) VK_HITCH(HT_MEMORY, r = vk_tm_alloc(type, &s_tm[b].mem));
        if (r != VK_SUCCESS) { s_tm[b].mem = VK_NULL_HANDLE; return -1; }
        s_tm[b].type = type;
        memset(s_tm[b].used, 0, sizeof s_tm[b].used);
        return (int)b;
    }
    return -1;
}

/* Bind `im` to pages of a block, or to memory of its own when it is large or
 * asks for an unusual alignment. */
static int vk_tm_bind(vk_image* im, const VkMemoryRequirements* req, u32 type, u32* block, u32* page, u32* pages)
{
    const u32 n = (u32)((req->size + VK_TM_PAGE - 1u) / VK_TM_PAGE);
    const u32 step = req->alignment > VK_TM_PAGE ? (u32)(req->alignment / VK_TM_PAGE) : 1u;
    *pages = 0;
    if (req->size <= (VkDeviceSize)VK_TM_PAGE * VK_TM_PAGES / 4u * 3u && !(req->alignment & (req->alignment - 1u)) && step <= 256u) {
        vk_tm_collect(0);
        for (int round = 0; round < 2; round++) {
            for (u32 b = 0; b < VK_TM_BLOCKS; b++) {
                if (!s_tm[b].mem || s_tm[b].type != type) continue;
                for (u32 at = 0; at + n <= VK_TM_PAGES;) {
                    u32 k = 0;
                    while (k < n && !s_tm[b].used[at + k]) k++;
                    if (k < n) { at = (at + k + step) / step * step; continue; }
                    if (pvkBindImageMemory(s_vk.device, im->img, s_tm[b].mem, (VkDeviceSize)at * VK_TM_PAGE) != VK_SUCCESS) return -1;
                    memset(s_tm[b].used + at, 1, n);
                    *block = b; *page = at; *pages = n;
                    return 0;
                }
            }
            if (round || vk_tm_block(type) < 0) break;
        }
    }
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = req->size, .memoryTypeIndex = type };
    VkResult r;
    VK_HITCH(HT_MEMORY, r = pvkAllocateMemory(s_vk.device, &mai, NULL, &im->mem));
    return r == VK_SUCCESS && pvkBindImageMemory(s_vk.device, im->img, im->mem, 0) == VK_SUCCESS ? 0 : -1;
}

static void vk_tm_release(vk_eng_obj* o)
{
    if (s_tm_gone_n == s_tm_gone_cap) {
        const u32 cap = s_tm_gone_cap ? s_tm_gone_cap * 2u : 64u;
        vk_tm_gone* const g = (vk_tm_gone*)realloc(s_tm_gone, cap * sizeof *g);
        if (!g) { vk_eng_flush(); vk_slots_wait_all(); vk_tm_collect(0); if (s_tm_gone_n == s_tm_gone_cap) return; }
        else { s_tm_gone = g; s_tm_gone_cap = cap; }
    }
    /* s_ser.next is the serial the open batch will get. */
    s_tm_gone[s_tm_gone_n++] = (vk_tm_gone){ o->im, o->tm_block, o->tm_page, o->tm_pages, s_ser.next };
    memset(&o->im, 0, sizeof o->im);
}

static void vk_tm_shutdown(void)       /* the device is idle */
{
    pthread_mutex_lock(&s_tms.mu);
    s_tms.stop = 1;
    pthread_cond_signal(&s_tms.wake);
    pthread_mutex_unlock(&s_tms.mu);
    if (s_tms.running) pthread_join(s_tms.thread, NULL);
    while (s_tms.n) pvkFreeMemory(s_vk.device, s_tms.mem[--s_tms.n], NULL);
    s_tms.running = s_tms.stop = s_tms.typed = 0;
    vk_tm_collect(1);
    free(s_tm_gone); s_tm_gone = NULL; s_tm_gone_cap = 0;
    for (u32 b = 0; b < VK_TM_BLOCKS; b++) if (s_tm[b].mem) pvkFreeMemory(s_vk.device, s_tm[b].mem, NULL);
    memset(s_tm, 0, sizeof s_tm);
}

static u32 vk_eng_texture_create_now(void* user, rsx_be_format fmt, u32 w, u32 h,
                                 u32 mips, u32 faces, u32 remap, u32 rsx_fmt);
static u32 vk_eng_texture_create(void* user, rsx_be_format fmt, u32 w, u32 h,
                                 u32 mips, u32 faces, u32 remap, u32 rsx_fmt)
{
    u32 r;
    VK_HITCH(HT_TEXNEW, r = vk_eng_texture_create_now(user, fmt, w, h, mips, faces, remap, rsx_fmt));
    return r;
}
static u32 vk_eng_texture_create_now(void* user, rsx_be_format fmt, u32 w, u32 h,
                                 u32 mips, u32 faces, u32 remap, u32 rsx_fmt)
{
    (void)user;
    u32 bpp;
    VkFormat vf = vk_eng_format(fmt, &bpp);
    const int bc = (fmt == RSX_BE_FMT_BC1 || fmt == RSX_BE_FMT_BC2 || fmt == RSX_BE_FMT_BC3);
    if (vf == VK_FORMAT_UNDEFINED || !w || !h || w > vk_max_dim() || h > vk_max_dim())
        return 0;
    u8 bc_sw = 0;
    if (bc && !s_vk.bc_ok) {
        bc_sw = (fmt == RSX_BE_FMT_BC1) ? 1u : (fmt == RSX_BE_FMT_BC2) ? 2u : 3u;
        vf = VK_FORMAT_R8G8B8A8_UNORM;
        bpp = 4u;
    }
    const int cube = (faces == 6);
    if ((faces != 1 && !cube) || (cube && w != h)) return 0;   /* cube faces are square */
    if (!mips) mips = 1;
    const u32 hd = vk_eng_alloc();
    if (!hd) return 0;
    vk_eng_obj* o = &s_eobj[hd];
    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0, .imageType = VK_IMAGE_TYPE_2D,
        .format = vf, .extent = { w, h, 1 }, .mipLevels = mips, .arrayLayers = cube ? 6u : 1u,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
    VkMemoryRequirements req;
    u32 type;
    if (pvkCreateImage(s_vk.device, &ici, NULL, &o->im.img) != VK_SUCCESS) goto fail;
    pvkGetImageMemoryRequirements(s_vk.device, o->im.img, &req);
    if (vk_find_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &type) &&
        vk_find_memory_type(req.memoryTypeBits, 0, &type)) goto fail;
    if (vk_tm_bind(&o->im, &req, type, &o->tm_block, &o->tm_page, &o->tm_pages) ||
        vk_eng_make_view(o->im.img, vf, mips, vk_remap(remap, rsx_fmt), cube, &o->im.view))
        goto fail;
    o->kind = VK_ENG_TEXTURE; o->fmt = vf; o->w = w; o->h = h; o->cube = (u8)cube; o->mips = mips;
    o->bc_sw = bc_sw;
    if (!cube && mips <= 32u) {
        const VkComponentSwizzle a = vk_remap(remap, rsx_fmt).a;
        o->alpha_from = a == VK_COMPONENT_SWIZZLE_ONE ? 5u : vf != VK_FORMAT_R8G8B8A8_UNORM ? 0u
                      : a == VK_COMPONENT_SWIZZLE_R ? 1u : a == VK_COMPONENT_SWIZZLE_G ? 2u
                      : a == VK_COMPONENT_SWIZZLE_B ? 3u : a == VK_COMPONENT_SWIZZLE_ZERO ? 0u : 4u;
    }
    o->bpp = (bc && !bc_sw) ? 0 : bpp; o->block = (bc && !bc_sw) ? bpp : 0;
    o->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    /* UNDEFINED -> SHADER_READ_ONLY for every level and face before uploads.
     * Join the open draw batch when possible: act-start streaming otherwise
     * pays one CPU fence per new texture. */
    {
        const int batch = vk_eb_active();
        if (batch && s_eb_pending) vk_eb_end_rp_why(RP_END_UPL);
        int rc = (batch && s_eb_pending) ? 0 : vk_begin();
        if (rc) goto fail;
        vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (batch) {
            if (++s_eb_pending >= vk_eb_max()) vk_eng_flush();
        } else if (vk_submit_and_wait()) {
            goto fail;
        }
    }
    return hd;
fail:
    vk_tm_release(o);
    memset(o, 0, sizeof *o);
    return 0;
}

static int vk_eng_upload_tex_rows(VkImage img, u32 layer, u32 mip, u32 w, u32 h,
                                  size_t tight, u32 rows, const void* src, u32 row_bytes)
{
    if (tight > row_bytes) tight = row_bytes;
    VkBufferImageCopy region = {
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1 },
        .imageOffset = { 0, 0, 0 },
        .imageExtent = { w, h, 1 },
    };
    const int b = vk_eb_upload_tex(img, &region, src, tight, rows, row_bytes);
    if (b != -2) return b;
    vk_buffer* const st = vk_stage_get(&s_up_stage, (VkDeviceSize)tight * rows, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    if (!st) return -1;
    for (u32 y = 0; y < rows; y++)
        memcpy((u8*)st->ptr + (size_t)y * tight, (const u8*)src + (size_t)y * row_bytes, tight);
    vk_flush(st);
    int rc = vk_begin();
    if (!rc) {
        vk_eng_obj* o = vk_eng_obj_from_img(img);
        if (o) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        else vk_barrier_tex(img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        pvkCmdCopyBufferToImage(s_vk.cmd, st->buf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        if (o) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        else vk_barrier_tex(img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        rc = vk_submit_and_wait();
    }
    return rc;
}

/* Keep track of whether every texel uploaded samples with an alpha of 1. */
static void vk_eng_note_alpha(vk_eng_obj* o, u32 mip, const u8* src, u32 w, u32 rows, u32 row_bytes)
{
    if (!o->alpha_from || o->alpha_less) return;
    o->mips_up |= 1u << mip;
    if (o->alpha_from == 5u) return;
    const u32 at = o->alpha_from - 1u;
    for (u32 y = 0; y < rows; y++) {
        const u8* p = src + (size_t)y * row_bytes + at;
        u32 all = 0xFFu;
        for (u32 x = 0; x < w; x++) all &= p[(size_t)x * 4u];
        if (all != 0xFFu) { o->alpha_less = 1; return; }
    }
}

/* Decode bands of a compressed texture on two helpers and this thread. */
#define VK_BC_HELPERS 2
typedef struct { u8 mode; u32 w, h, row_bytes; const u8* src; u8* dst; u32 all; } vk_bc_band;
static struct { pthread_mutex_t mu; pthread_cond_t work, idle; int ready; u32 have, busy; vk_bc_band band[VK_BC_HELPERS]; }
    s_bcp = { .mu = PTHREAD_MUTEX_INITIALIZER, .work = PTHREAD_COND_INITIALIZER, .idle = PTHREAD_COND_INITIALIZER };
static void vk_bc_run(vk_bc_band* b) { b->all = rsx_bc_decode_rgba8(b->mode, b->w, b->h, b->src, b->row_bytes, b->dst); }
static void* vk_bc_helper(void* arg)
{
    (void)arg;
    pthread_mutex_lock(&s_bcp.mu);
    for (;;) {
        while (!s_bcp.have) pthread_cond_wait(&s_bcp.work, &s_bcp.mu);
        vk_bc_band* const b = &s_bcp.band[--s_bcp.have];
        pthread_mutex_unlock(&s_bcp.mu);
        vk_bc_run(b);
        pthread_mutex_lock(&s_bcp.mu);
        if (!--s_bcp.busy) pthread_cond_signal(&s_bcp.idle);
    }
    return NULL;
}
static u32 vk_bc_decode(u8 mode, u32 w, u32 h, const u8* src, u32 row_bytes, u8* dst)
{
    if (!s_bcp.ready) {
        s_bcp.ready = 1;
        for (int i = 0; i < VK_BC_HELPERS; i++) {
            pthread_t t;
            if (pthread_create(&t, NULL, vk_bc_helper, NULL)) { s_bcp.ready = -1; break; }
            pthread_detach(t);
        }
    }
    vk_bc_band mine = { mode, w, h, row_bytes, src, dst, 0 };
    if (s_bcp.ready < 0 || w * h < 128u * 128u || (h & 3u)) { vk_bc_run(&mine); return mine.all; }
    const u32 part = h / 4u / (VK_BC_HELPERS + 1u) * 4u;      /* whole rows of blocks */
    mine.h = h - part * VK_BC_HELPERS;
    pthread_mutex_lock(&s_bcp.mu);
    for (u32 i = 0; i < VK_BC_HELPERS; i++) {
        const u32 y = mine.h + part * i;
        s_bcp.band[i] = (vk_bc_band){ mode, w, part, row_bytes, src + (size_t)(y / 4u) * row_bytes, dst + (size_t)y * w * 4u, 0 };
    }
    s_bcp.have = s_bcp.busy = VK_BC_HELPERS;
    pthread_cond_broadcast(&s_bcp.work);
    pthread_mutex_unlock(&s_bcp.mu);
    vk_bc_run(&mine);
    pthread_mutex_lock(&s_bcp.mu);
    while (s_bcp.busy) pthread_cond_wait(&s_bcp.idle, &s_bcp.mu);
    pthread_mutex_unlock(&s_bcp.mu);
    for (u32 i = 0; i < VK_BC_HELPERS; i++) mine.all &= s_bcp.band[i].all;
    return mine.all;
}

/* What the next decoded upload has to do before the copy is recorded. */
static struct { u8 mode; u32 w, h, row_bytes, all; const u8* src; } s_bc_up;

static void vk_eng_texture_upload_now(void* user, u32 texture, u32 face, u32 mip, u32 w, u32 h,
                                  const void* src, u32 row_bytes, u32 rows);
static void vk_eng_texture_upload(void* user, u32 texture, u32 face, u32 mip, u32 w, u32 h,
                                  const void* src, u32 row_bytes, u32 rows)
{
    VK_HITCH(HT_TEXUP, vk_eng_texture_upload_now(user, texture, face, mip, w, h, src, row_bytes, rows));
}
static void vk_eng_texture_upload_now(void* user, u32 texture, u32 face, u32 mip, u32 w, u32 h,
                                  const void* src, u32 row_bytes, u32 rows)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(texture, VK_ENG_TEXTURE);
    if (!o || !src || !row_bytes || !rows || face >= (o->cube ? 6u : 1u) || mip >= o->mips) return;
    if (o->bc_sw) {
        s_bc_up.mode = o->bc_sw; s_bc_up.w = w; s_bc_up.h = h; s_bc_up.row_bytes = row_bytes; s_bc_up.src = (const u8*)src;
        VkBufferImageCopy region = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, face, 1 }, .imageExtent = { w, h, 1 } };
        const int batched = vk_eb_upload_tex(o->im.img, &region, NULL, (size_t)w * 4u, h, w * 4u);
        s_bc_up.mode = 0;
        if (batched != -2) {
            if (o->alpha_from && !o->alpha_less) {
                o->mips_up |= 1u << mip;
                if (o->alpha_from != 5u && ((s_bc_up.all >> ((o->alpha_from - 1u) * 8u)) & 0xFFu) != 0xFFu) o->alpha_less = 1;
            }
            return;
        }
        static u8* s_bc_rgba = NULL;
        static size_t s_bc_cap = 0;
        const size_t need = (size_t)w * (size_t)h * 4u;
        if (need > s_bc_cap) {
            u8* nb = (u8*)realloc(s_bc_rgba, need);
            if (!nb) return;
            s_bc_rgba = nb;
            s_bc_cap = need;
        }
        rsx_bc_decode_rgba8(o->bc_sw, w, h, (const u8*)src, row_bytes, s_bc_rgba);
        vk_eng_note_alpha(o, mip, s_bc_rgba, w, h, w * 4u);
        vk_eng_upload_tex_rows(o->im.img, face, mip, w, h, (size_t)w * 4u, h, s_bc_rgba, w * 4u);
        return;
    }
    /* A BC row is a row of 4x4 blocks; the engine's `rows` already counts them. */
    const size_t tight = o->block ? (size_t)((w + 3u) / 4u) * o->block : (size_t)w * o->bpp;
    vk_eng_note_alpha(o, mip, (const u8*)src, w, rows, row_bytes);
    vk_eng_upload_tex_rows(o->im.img, face, mip, w, h, tight, rows, src, row_bytes);
}

/* A colour target sampled with a unit's crossbar: an extra view of the same
 * image, cached by (surface, crossbar, format) and released with the target. */
static u32 vk_eng_surface_view(void* user, u32 surface, u32 remap, u32 rsx_format)
{
    (void)user;
    vk_eng_obj* t = vk_eng_get(surface, VK_ENG_COLOR);
    if (!t) return 0;
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++)
        if (s_eobj[i].kind == VK_ENG_VIEW && s_eobj[i].surface == surface &&
            s_eobj[i].remap == remap && s_eobj[i].rsx_fmt == rsx_format)
            return i;
    const u32 hd = vk_eng_alloc();
    if (!hd) return 0;
    vk_eng_obj* o = &s_eobj[hd];
    if (vk_eng_make_view(t->im.img, t->fmt, 1, vk_remap(remap, rsx_format), 0, &o->im.view)) {
        memset(o, 0, sizeof *o); return 0;
    }
    o->kind = VK_ENG_VIEW; o->fmt = t->fmt; o->w = t->w; o->h = t->h;
    o->surface = surface; o->remap = remap; o->rsx_fmt = rsx_format;
    return hd;
}
/* ---- colour feedback snapshots ---------------------------------------------
 * A draw that samples a colour target it is also writing (in-place deferred
 * lighting: read the albedo, write the lit colour over it) gets a copy of
 * that target taken just before it. The engine asks for one per such draw
 * (rsx_draw_backend.color_snapshot) and releases the previous one; without
 * this hook it falls back to the guest-memory bytes at the target's address,
 * which hold whatever was last stored there -- for Twisted Metal the previous
 * frame's UI, lit and composited into the next frame.
 *
 * Every operation here is one synchronous submission, so the copy is already
 * in command order: after the draws before it, before the draw that samples
 * it. The copy is a COLOR object marked `snapshot` so the engine can take a
 * crossbar view of it (vk_eng_surface_view); it is never an attachment.
 * Released copies keep their images in a small pool, since a lit frame asks
 * for one per light. */
#define VK_SNAP_POOL 8
static struct { vk_image im; VkFormat fmt; u32 w, h; } s_snap_pool[VK_SNAP_POOL];
static u32 s_snap_pool_n;
static vk_buffer s_snap_st;         /* depth snapshot bounce buffer (vk_eng_depth_snapshot) */

static void vk_eng_snapshot_recycle(vk_eng_obj* o)
{
    if (s_snap_pool_n < VK_SNAP_POOL && o->im.img) {
        s_snap_pool[s_snap_pool_n].im = o->im;
        s_snap_pool[s_snap_pool_n].fmt = o->fmt;
        s_snap_pool[s_snap_pool_n].w = o->w;
        s_snap_pool[s_snap_pool_n].h = o->h;
        s_snap_pool_n++;
    } else {
        vk_destroy_image(&o->im);
    }
}

static void vk_eng_snapshot_pool_drain(void)
{
    for (u32 i = 0; i < s_snap_pool_n; i++) vk_destroy_image(&s_snap_pool[i].im);
    s_snap_pool_n = 0;
    vk_destroy_buffer(&s_snap_st);
}

static u32 vk_eng_color_snapshot(void* user, u32 surface)
{
    (void)user;
    vk_eng_obj* t = vk_eng_get(surface, VK_ENG_COLOR);
    if (!t || t->snapshot) return 0;
    const u32 hd = vk_eng_alloc();
    if (!hd) return 0;
    vk_eng_obj* o = &s_eobj[hd];
    int reused = 0;
    for (u32 i = 0; i < s_snap_pool_n; i++)
        if (s_snap_pool[i].fmt == t->fmt && s_snap_pool[i].w == t->w && s_snap_pool[i].h == t->h) {
            o->im = s_snap_pool[i].im;
            s_snap_pool[i] = s_snap_pool[--s_snap_pool_n];
            reused = 1;
            break;
        }
    if (!reused && vk_create_image(&o->im, t->fmt, t->w, t->h,
                                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT)) {
        vk_destroy_image(&o->im);
        memset(o, 0, sizeof *o);
        return 0;
    }
    o->kind = VK_ENG_COLOR; o->snapshot = 1;
    o->fmt = t->fmt; o->bpp = t->bpp; o->w = t->w; o->h = t->h;
    /* Same as depth_snapshot: join the open draw batch when batching is on so
     * an own-target feedback copy is not a full CPU fence mid-frame. Early
     * Splash Hill fence spikes (10-36 ms around flip 1150-1780) sit where
     * streaming + feedback would otherwise wait every copy. */
    o->layout = reused ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    const int batch = vk_eb_active();
    if (batch && s_eb_pending) vk_eb_end_rp_why(RP_END_SNAP);
    int rc = (batch && s_eb_pending) ? 0 : vk_begin();
    if (rc) { vk_eng_release(user, hd); return 0; }
    vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vk_eng_transition(s_vk.cmd, t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkImageCopy c = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .extent = { t->w, t->h, 1 },
    };
    pvkCmdCopyImage(s_vk.cmd, t->im.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    o->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (batch) {
        if (++s_eb_pending >= vk_eb_max()) vk_eng_flush();
    } else if (vk_submit_and_wait()) {
        vk_eng_release(user, hd);
        return 0;
    }
    return hd;
}

static CellGcmTileInfo s_experimental_linear_tiles[CELL_GCM_MAX_TILE_COUNT];
static u8 s_experimental_linear_tile_bound[CELL_GCM_MAX_TILE_COUNT];

static int vk_eng_tile_transition(void* user, u32 index,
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
    if (index >= CELL_GCM_MAX_TILE_COUNT || !previous || !next)
        return 0;
    const int allow9 = (enabled9 && !strcmp(enabled9, "1")) ||
                       (enabled5 && !strcmp(enabled5, "1")) ||
                       (enabled7b && !strcmp(enabled7b, "1"));
    const int previous_mode7 = previous->bound && previous->format == 7 && !(previous->tile & 1u) && enabled7 && !strcmp(enabled7, "1");
    const int next_mode7 = next->bound && next->format == 7 && !(next->tile & 1u) && enabled7 && !strcmp(enabled7, "1");
    const int previous_mode10 = previous->bound && previous->format == 10 && !(previous->tile & 1u) && enabled10 && !strcmp(enabled10, "1");
    const int next_mode10 = next->bound && next->format == 10 && !(next->tile & 1u) && enabled10 && !strcmp(enabled10, "1");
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
            !local_size || end > local_size || guest_start > UINT32_MAX || guest_end > (u64)UINT32_MAX + 1u ||
            (ppu_vm_size && guest_end > ppu_vm_size) || resolved != (u32)guest_start ||
            (ppu_vm_size && (u64)resolved + next->size > ppu_vm_size)) return 0;
    }
    vk_eng_submit_and_wait(NULL, 0);
    vk_device_idle();
    if (next_linear) {
        s_experimental_linear_tiles[index] = *next;
        s_experimental_linear_tile_bound[index] = 1;
    } else {
        memset(&s_experimental_linear_tiles[index], 0, sizeof s_experimental_linear_tiles[index]);
        s_experimental_linear_tile_bound[index] = 0;
    }
    const CellGcmTileInfo* shown = next_linear ? next : previous;
    fprintf(stderr, "[rsx-vulkan-experiment] tile=%u transition=%s layout=linear-approx local=[0x%08llX,0x%08llX) pitch=0x%X comp=%u base=%u bank=%u\n",
            index, next_linear ? "bind" : "unbind",
            (unsigned long long)((u64)local_address + shown->offset),
            (unsigned long long)((u64)local_address + shown->offset + shown->size),
            shown->pitch, shown->format, shown->base, shown->bank);
    return 1;
}

/* ---- E4: depth snapshots --------------------------------------------------
 * A depth target read as a texture, which the engine asks for only after a
 * depth-writing draw. Metal resolves it with a fullscreen pass into R32Float;
 * Vulkan can do it with two copies on the GPU, since a D32_SFLOAT depth
 * aspect copies out as 32-bit floats: depth -> buffer -> an R32_SFLOAT
 * texture. Other depth formats would need a conversion pass: they report 0.
 *
 * Each depth target keeps ONE snapshot texture (its handle in `surface`),
 * refilled on every request, so nothing accumulates however often the engine
 * invalidates and asks again; it goes when the depth target goes. */
static u32 vk_eng_depth_snapshot(void* user, u32 depth, u32 w, u32 h)
{
    vk_eng_obj* z = vk_eng_get(depth, VK_ENG_DEPTH);
    if (!z) return 0;
    if (s_vk.depth_format != VK_FORMAT_D32_SFLOAT &&
        s_vk.depth_format != VK_FORMAT_D32_SFLOAT_S8_UINT) {
        static int warned_fmt;
        if (!warned_fmt) { VK_LOG("engine: depth snapshots need D32_SFLOAT, this device uses %d\n",
                                  (int)s_vk.depth_format); warned_fmt = 1; }
        return 0;
    }
    if (w > z->w) w = z->w;
    if (h > z->h) h = z->h;
    if (!w || !h) return 0;
    if (z->pending_clear) vk_eng_flush_pending_clear(z);
    vk_ms_depth_out(z);

    u32 snap = z->surface;
    vk_eng_obj* t = vk_eng_get(snap, VK_ENG_TEXTURE);
    if (!t || t->w != w || t->h != h) {
        if (t) vk_eng_release(user, snap);
        z->surface = 0;
        snap = vk_eng_alloc();
        if (!snap) return 0;
        t = &s_eobj[snap];
        if (vk_create_image(&t->im, VK_FORMAT_R32_SFLOAT, w, h,
                            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT)) {
            vk_destroy_image(&t->im); memset(t, 0, sizeof *t); return 0;
        }
        t->kind = VK_ENG_TEXTURE; t->fmt = VK_FORMAT_R32_SFLOAT; t->bpp = 4; t->w = w; t->h = h;
        t->layout = VK_IMAGE_LAYOUT_UNDEFINED;
        z = vk_eng_get(depth, VK_ENG_DEPTH);          /* same slot; reload for clarity */
        z->surface = snap;
        if (vk_begin()) return 0;
        vk_eng_transition(s_vk.cmd, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (vk_submit_and_wait()) return 0;
    }

    /* The bounce buffer stays (device-local when the device has it, grown as
     * needed): a fresh host buffer per snapshot cost ~4.8 ms each, 375 times
     * in 20 s of God of War: Ascension's first level. With draw batching the
     * copies join the open batch instead of a submission of their own; the
     * draws that sample the snapshot come after them in the same buffer, and
     * each batched draw starts with a full memory barrier. */
    const VkDeviceSize need = (VkDeviceSize)w * h * 4u;
    if (s_snap_st.size < need) {
        vk_destroy_buffer(&s_snap_st);                   /* flushes a pending batch first */
        if (vk_create_device_buffer(&s_snap_st, need,
                                    VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT)) {
            vk_destroy_buffer(&s_snap_st); return 0;
        }
    }
    vk_buffer st = s_snap_st;
    const int batch = vk_eb_active();
    if (batch && s_eb_pending) vk_eb_end_rp();
    int rc = (batch && s_eb_pending) ? 0 : vk_begin();
    if (!rc && batch) vk_cmd_after_everything(s_vk.cmd);
    if (!rc) {
        vk_eng_transition(s_vk.cmd, z, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        vk_eng_transition(s_vk.cmd, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy out = { .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 },
                                  .imageExtent = { w, h, 1 } };
        pvkCmdCopyImageToBuffer(s_vk.cmd, z->im.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, st.buf, 1, &out);
        VkBufferMemoryBarrier bb = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = st.buf, .offset = 0, .size = VK_WHOLE_SIZE };
        pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0, 0, NULL, 1, &bb, 0, NULL);
        VkBufferImageCopy in = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                                 .imageExtent = { w, h, 1 } };
        pvkCmdCopyBufferToImage(s_vk.cmd, st.buf, t->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &in);
        vk_eng_transition(s_vk.cmd, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        vk_eng_transition(s_vk.cmd, z, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        if (batch) {
            if (++s_eb_pending >= vk_eb_max()) vk_eng_flush();
        } else
            rc = vk_submit_and_wait();
    }
    return rc ? 0 : snap;
}
/* The depth aspect of a D32_SFLOAT target copies out as 32-bit floats, which
 * is what the engine asks for; other depth formats report failure. */
static int vk_eng_depth_readback(void* user, u32 depth, u32 x, u32 y, u32 w, u32 h,
                                 float* out, u32 out_pitch)
{
    (void)user;
    vk_eng_obj* z = vk_eng_get(depth, VK_ENG_DEPTH);
    if (z && out && w && h && out_pitch >= w * 4u && vk_eng_scaled(z) &&
        (s_vk.depth_format == VK_FORMAT_D32_SFLOAT || s_vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT))
        return vk_eng_scaled_copy(z, x, y, w, h, (u8*)out, out_pitch, 0);
    if (!z || !out || !w || !h || x + w > z->w || y + h > z->h ||
        out_pitch < w * 4u || (s_vk.depth_format != VK_FORMAT_D32_SFLOAT &&
                                  s_vk.depth_format != VK_FORMAT_D32_SFLOAT_S8_UINT))
        return -1;
    if (z->pending_clear) vk_eng_flush_pending_clear(z);
    vk_ms_depth_out(z);
    vk_buffer* const st = vk_stage_get(&s_rb_stage, (VkDeviceSize)w * h * 4u, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    if (!st) return -1;
    int rc = vk_begin();
    if (!rc) {
        vk_eng_transition(s_vk.cmd, z, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 },
        };
        pvkCmdCopyImageToBuffer(s_vk.cmd, z->im.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, st->buf, 1, &region);
        VkBufferMemoryBarrier hb = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = st->buf, .offset = 0, .size = VK_WHOLE_SIZE,
        };
        pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                              0, 0, NULL, 1, &hb, 0, NULL);
        vk_eng_transition(s_vk.cmd, z, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        rc = vk_submit_and_wait();
        if (!rc) {
            vk_invalidate(st);
            for (u32 row = 0; row < h; row++)
                memcpy((u8*)out + (size_t)row * out_pitch,
                       (const u8*)st->ptr + (size_t)row * w * 4u, (size_t)w * 4u);
        }
    }
    return rc ? -1 : 0;
}
/* Depth values the CPU left in guest memory, into the depth target (WDB). */
static int vk_eng_depth_target_write(void* user, u32 depth, u32 x, u32 y, u32 w, u32 h,
                                     const float* rows, u32 row_bytes)
{
    (void)user;
    vk_eng_obj* z = vk_eng_get(depth, VK_ENG_DEPTH);
    if (z && rows && w && h && row_bytes >= w * 4u && vk_eng_scaled(z) &&
        (s_vk.depth_format == VK_FORMAT_D32_SFLOAT || s_vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT))
        return vk_eng_scaled_copy(z, x, y, w, h, (u8*)rows, row_bytes, 1);
    if (!z || !rows || !w || !h || x + w > z->w || y + h > z->h || row_bytes < w * 4u ||
        (s_vk.depth_format != VK_FORMAT_D32_SFLOAT && s_vk.depth_format != VK_FORMAT_D32_SFLOAT_S8_UINT))
        return -1;
    if (z->pending_clear) vk_eng_flush_pending_clear(z);
    vk_ms_depth_out(z);                     /* a partial write keeps the rest */
    if (s_eb_pending) vk_eng_flush();
    vk_slots_wait_all();
    vk_buffer* const st = vk_stage_get(&s_up_stage, (VkDeviceSize)w * h * 4u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    if (!st) return -1;
    for (u32 row = 0; row < h; row++)
        memcpy((u8*)st->ptr + (size_t)row * w * 4u, (const u8*)rows + (size_t)row * row_bytes, (size_t)w * 4u);
    vk_flush(st);
    if (vk_begin()) return -1;
    vk_eng_transition(s_vk.cmd, z, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region = {
        .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 },
        .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 },
    };
    pvkCmdCopyBufferToImage(s_vk.cmd, st->buf, z->im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    vk_eng_transition(s_vk.cmd, z, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    z->depth_written = 1;
    if (z->ms.img) z->ms_stale = 1;
    return vk_submit_and_wait() ? -1 : 0;
}

/* ---- E2: pipelines and draws ---------------------------------------------
 * A pipeline handle carries the two translated modules and the render state
 * the engine keyed it on. Topology is not part of that key (Metal sets it on
 * the encoder), but Vulkan 1.0 bakes it into the pipeline, so each handle
 * builds its VkPipeline per topology on first use.
 *
 * Bindings are the translator's contract (rsx_shader_spirv.h), and the set
 * layout, pipeline layout, descriptor set and constant UBO are the ones the
 * vtable guest path already creates. Vertex inputs are the engine's compact
 * layout: slot n is a float4 at n*16, at location n, as Metal reads it.
 * Known gaps, stated rather than guessed: vertex-texture units (their
 * samplers s0..s3 would alias the pixel samplers' binding), colour targets
 * other than RGBA8 and RGBA16F, depth-only passes, and stencil (the depth format
 * has no stencil aspect yet, so the test is inert). */
/* As many as the engine keeps (ENG_MAX_PIPELINES in rsx_draw_engine.c). God of
 * War: Ascension selects ~740 distinct fragment programs in its first level on
 * top of the menu's; with 512 slots every later pipeline failed silently and the
 * level drew nothing but its clears. */
#define VK_ENG_MAX_PIPE   8192
#define VK_ENG_TOPOLOGIES 5
#define VK_ENG_FB_CACHE   64

typedef struct vk_eng_pipe {
    int                 used;
    VkShaderModule      vs, fs;
    rsx_be_render_state rs;
    u32                 nslots, stride, rt_count;
    VkFormat            rt_fmt;          /* picks the render pass it is built against */
    u32                 cube_mask;       /* TextureCube units: the split set layout */
    u16                 vs_block_mask;   /* 16 bits x 32 vec4 (512 B) blocks read by VS */
    u8                  uses_depth;      /* 1 if depth compare(!ALWAYS), depth write, stencil or depth bounds */
    VkPipeline          variant[2 * VK_ENG_TOPOLOGIES];   /* then the same without blending */
    u16                 kept;            /* bit per variant: it belongs to s_pl.kept */
    u8                  plain_blend;     /* blends as src * a + dst * (1 - a): no change where a is 1 */
    /* A pipeline whose draws replace every pixel they touch keeps its short
     * vertex program, to work out which pixels those are. */
    u8                  replaces;        /* no blend, test, discard or masked channel */
    u8                  modulates;       /* its colour is unit 0's texel at coordinate 0 times colour 0, nothing else */
    u32                 pos_instrs;      /* 0: not such a pipeline */
    s8                  pos_slot[16];
    u8                  pos_uc[16 * 16];
    int                 building;        /* atomic: 1 = a worker has it, 2 = it could not be built */
    char*               vs_text;         /* what the worker translates */
    char*               ps_text;
} vk_eng_pipe;

static vk_eng_pipe s_epipe[VK_ENG_MAX_PIPE];

static struct {
    VkRenderPass rp[VK_ENG_RT_FORMATS][RSX_BE_MAX_COLOR_TARGETS + 1][32]; /* [fmt][n][cflags: bit0=c0,bit1=d,bit2=s,bit3=d_discard,bit4=c0 overwritten] */
    struct { u32 key[RSX_BE_MAX_COLOR_TARGETS + 1]; VkFramebuffer fb; } fb[VK_ENG_FB_CACHE];
    u32          fb_count;
    struct { vk_image im; u32 w, h; } scratch[2];        /* depth when no zeta is bound: one sample, several */
    u32          pipeline;
    u32          vs_bytes, ps_bytes;
    u8*          ucpu;                /* the constants, in the shared UBO's layout */
    u32          tex[RSX_BE_MAX_TEXTURES];
    rsx_be_sampler_desc samp[RSX_BE_MAX_TEXTURES];
    VkSampler    cached_samp[RSX_BE_MAX_TEXTURES];
    u32          tex_mask;
    float        vp[4];
    u32          sc[4];
    int          have_vp, have_sc;
    u32          stencil_ref;
    float        depth_bounds[2];     /* min, max for the next draw */
    float        depth_bias[2];       /* constant, slope for the next draw */
    float        blend_color[4];      /* r, g, b, a blend constant for the next draw */
    vk_buffer    indices;
    u32          warned;
    /* The split set layout (vk_eng_split_layout) and its one set, made the
     * first time a pipeline samples a cube map; the 1x1 cube a cube unit
     * with nothing bound samples. */
    VkDescriptorSetLayout split_layout;
    VkDescriptorPool      split_pool;
    VkDescriptorSet       split_set;
    VkPipelineLayout      split_pipe_layout;
    u32                   dummy_cube;
    u32                   dummy_2d;
    const void*           vs_src;
    const void*           ps_src;
    int                   has_last_vs, has_last_ps;
} s_e2;

#define VK_ENG_SAMP_CACHE 256   /* anisotropy and quality can change while running */
static struct { u64 key; VkSampler s; } s_esamp[VK_ENG_SAMP_CACHE];
static u32 s_esamp_count;

static void vk_eng_drop_framebuffers(void)
{
    vk_dead_settle();
    if (s_eb_pending) vk_eng_flush();
    if (s_e2.fb_count) vk_slots_wait_all();             /* submitted frames may still draw into them */
    for (u32 i = 0; i < s_e2.fb_count; i++)
        if (s_e2.fb[i].fb) pvkDestroyFramebuffer(s_vk.device, s_e2.fb[i].fb, NULL);
    s_e2.fb_count = 0;
}

/* The render pass for `n` colour attachments of format `cf` plus depth,
 * LOAD/STORE in GENERAL like the vtable path's: clears are separate
 * operations. An MRT set shares target A's format (engine contract). */
static VkRenderPass vk_eng_render_pass_ex(VkFormat cf, u32 n, u32 cflags)
{
    const int fi = vk_eng_rt_index(cf);
    cflags &= 31u;
    if (fi < 0 || n < 1 || n > RSX_BE_MAX_COLOR_TARGETS) return VK_NULL_HANDLE;
    if (s_e2.rp[fi][n][cflags]) return s_e2.rp[fi][n][cflags];
    const u32 smp = vk_ms_samples(cf);
    VkAttachmentDescription att[2 * RSX_BE_MAX_COLOR_TARGETS + 1];
    VkAttachmentReference   cref[RSX_BE_MAX_COLOR_TARGETS], rref[RSX_BE_MAX_COLOR_TARGETS];
    for (u32 i = 0; i <= n; i++) {
        const int is_c0 = (i == 0 && (cflags & 1u));
        const int is_d  = (i == n);
        const int d_disc = (is_d && (cflags & 8u) && !(cflags & 6u));
        const VkImageLayout att_lay = (i < n) ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                              : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        att[i] = (VkAttachmentDescription){
            .format = (i < n) ? cf : s_vk.depth_format,
            .samples = (VkSampleCountFlagBits)smp,
            .loadOp = d_disc || (i == 0 && (cflags & 17u) == 16u) ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                             : ((is_c0 || (is_d && (cflags & 2u))) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD),
            .storeOp = d_disc || (is_d && (vk_probe() & 16u)) ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
            /* Stencil lives across draws like depth does (a title writes it in
             * one pass and tests it in the next); ignored for colour and for
             * depth formats without stencil. */
            .stencilLoadOp = d_disc || (vk_probe() & 32u) ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                    : ((is_d && (cflags & 4u)) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD),
            .stencilStoreOp = d_disc || (vk_probe() & 32u) ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
            .initialLayout = att_lay, .finalLayout = att_lay };
        if (i < n) cref[i] = (VkAttachmentReference){ i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    }
    for (u32 i = 0; smp > 1 && i < n; i++) {        /* the one-sample images, resolved into */
        att[n + 1u + i] = (VkAttachmentDescription){
            .format = cf, .samples = VK_SAMPLE_COUNT_1_BIT,
            .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        rref[i] = (VkAttachmentReference){ n + 1u + i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    }
    VkAttachmentReference dref = { n, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                 .colorAttachmentCount = n, .pColorAttachments = cref,
                                 .pResolveAttachments = smp > 1 ? rref : NULL,
                                 .pDepthStencilAttachment = &dref };
    VkRenderPassCreateInfo rci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                   .attachmentCount = smp > 1 ? 2u * n + 1u : n + 1u, .pAttachments = att,
                                   .subpassCount = 1, .pSubpasses = &sub };
    if (pvkCreateRenderPass(s_vk.device, &rci, NULL, &s_e2.rp[fi][n][cflags]) != VK_SUCCESS)
        s_e2.rp[fi][n][cflags] = VK_NULL_HANDLE;
    return s_e2.rp[fi][n][cflags];
}

static pthread_mutex_t s_made_mu = PTHREAD_MUTEX_INITIALIZER;     /* render passes and the split layout */
static VkRenderPass vk_eng_render_pass(VkFormat cf, u32 n)
{
    pthread_mutex_lock(&s_made_mu);
    const VkRenderPass rp = vk_eng_render_pass_ex(cf, n, 0);
    pthread_mutex_unlock(&s_made_mu);
    return rp;
}

/* Tables carried from the Metal backend, itself copied from the D3D12 live
 * draw engine a title has shipped on. */
static VkBlendFactor vk_gcm_blend_factor(u32 f)
{
    switch (f) {
    case 0x0000: return VK_BLEND_FACTOR_ZERO;
    case 0x0001: return VK_BLEND_FACTOR_ONE;
    case 0x0300: return VK_BLEND_FACTOR_SRC_COLOR;
    case 0x0301: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 0x0302: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 0x0303: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 0x0304: return VK_BLEND_FACTOR_DST_ALPHA;
    case 0x0305: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 0x0306: return VK_BLEND_FACTOR_DST_COLOR;
    case 0x0307: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 0x0308: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    /* The blend constant (vk_eng_set_blend_color). These four used to fall
     * to ONE: a decal faded by the constant came out as a plain add, and a
     * bloom pass weighted by it went in at full strength. */
    case 0x8001: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case 0x8002: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case 0x8003: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case 0x8004: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    default:     return VK_BLEND_FACTOR_ONE;
    }
}
static VkBlendOp vk_gcm_blend_op(u32 e)
{
    switch (e) {
    case 0x8007: return VK_BLEND_OP_MIN;
    case 0x8008: return VK_BLEND_OP_MAX;
    case 0x800A: return VK_BLEND_OP_SUBTRACT;
    case 0x800B: return VK_BLEND_OP_REVERSE_SUBTRACT;
    default:     return VK_BLEND_OP_ADD;                  /* FUNC_ADD 0x8006 */
    }
}
static VkCompareOp vk_gcm_compare(u32 f)
{
    return (f >= 0x0200u && f <= 0x0206u) ? (VkCompareOp)(f - 0x0200u) : VK_COMPARE_OP_ALWAYS;
}
static VkStencilOp vk_gcm_stencil_op(u32 op)
{
    switch (op) {
    case 0x0000: return VK_STENCIL_OP_ZERO;
    case 0x1E01: return VK_STENCIL_OP_REPLACE;
    case 0x1E02: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 0x1E03: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case 0x150A: return VK_STENCIL_OP_INVERT;
    case 0x8507: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 0x8508: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    default:     return VK_STENCIL_OP_KEEP;               /* GL_KEEP 0x1E00 */
    }
}
static VkStencilOpState vk_gcm_stencil_face(u32 func, u32 fail, u32 zfail, u32 zpass,
                                            u32 cmp_mask, u32 write_mask)
{
    VkStencilOpState s = { .failOp = vk_gcm_stencil_op(fail), .passOp = vk_gcm_stencil_op(zpass),
                           .depthFailOp = vk_gcm_stencil_op(zfail),
                           .compareOp = vk_gcm_compare(func),
                           .compareMask = cmp_mask & 0xFFu, .writeMask = write_mask & 0xFFu,
                           .reference = 0 };                /* dynamic */
    return s;
}

/* Every module made so far, by stage and HLSL, for as long as the device
 * lives. On PowerVR making one takes about 20 ms, so a low-priority thread
 * makes those of the translation cache while the game loads.
 * PS3RECOMP_VK_WARM_SHADERS=0 turns the thread off. */
#define VK_SM_MAX 1024u
static struct { char* hlsl; u64 hash; int stage; VkShaderModule mod; } s_sm[VK_SM_MAX];
static u32 s_sm_n;
static pthread_mutex_t s_sm_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t s_sm_thread;
static int s_sm_running, s_sm_stop;

static u64 vk_sm_hash(const char* hlsl, int stage)
{
    u64 h = 0xcbf29ce484222325ull ^ (u64)stage;
    for (const char* p = hlsl; *p; p++) h = (h ^ (u8)*p) * 0x100000001b3ull;
    return h;
}
static VkShaderModule vk_sm_find(const char* hlsl, int stage, u64 hash)    /* s_sm_mu held */
{
    for (u32 i = 0; i < s_sm_n; i++)
        if (s_sm[i].hash == hash && s_sm[i].stage == stage && !strcmp(s_sm[i].hlsl, hlsl)) return s_sm[i].mod;
    return VK_NULL_HANDLE;
}
static VkShaderModule vk_sm_get(const char* hlsl, int stage)
{
    const u64 hash = vk_sm_hash(hlsl, stage);
    pthread_mutex_lock(&s_sm_mu);
    const VkShaderModule m = vk_sm_find(hlsl, stage, hash);
    pthread_mutex_unlock(&s_sm_mu);
    return m;
}
/* The module for this shader, made from `words` unless there is one already. */
static VkShaderModule vk_sm_make(const char* hlsl, int stage, const u32* words, u32 count)
{
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                    .codeSize = (size_t)count * 4u, .pCode = words };
    VkShaderModule mod = VK_NULL_HANDLE;
    if (pvkCreateShaderModule(s_vk.device, &ci, NULL, &mod) != VK_SUCCESS) return VK_NULL_HANDLE;
    const u64 hash = vk_sm_hash(hlsl, stage);
    pthread_mutex_lock(&s_sm_mu);
    VkShaderModule first = vk_sm_find(hlsl, stage, hash);
    char* text = first || s_sm_n == VK_SM_MAX ? NULL : strdup(hlsl);
    if (text) {
        s_sm[s_sm_n].hlsl = text; s_sm[s_sm_n].hash = hash; s_sm[s_sm_n].stage = stage; s_sm[s_sm_n].mod = mod;
        s_sm_n++;
    }
    pthread_mutex_unlock(&s_sm_mu);
    if (first) { pvkDestroyShaderModule(s_vk.device, mod, NULL); return first; }
    return mod;                     /* table full: it lives until the device goes */
}
static int vk_sm_warm_one(void* user, const char* hlsl, int stage, const u32* words, u32 count)
{
    u32* const made = (u32*)user;
    if (__atomic_load_n(&s_sm_stop, __ATOMIC_ACQUIRE)) return 0;
    if (!vk_sm_get(hlsl, stage) && vk_sm_make(hlsl, stage, words, count)) ++*made;
    return 1;
}
static void vk_pl_run(void);
static void vk_pl_note(const vk_eng_pipe* P, u32 variant);
static void vk_pl_flush(void);
static void vk_pl_drop(void);
static const char* vk_pipe_cache_path(void);
static void* vk_sm_warm(void* arg)
{
    (void)arg;
#ifdef __ANDROID__
    setpriority(PRIO_PROCESS, 0, 10);
#endif
    u32 made = 0;
    const double t0 = vk_now_seconds();
    rsx_hlsl_to_spirv_visit(vk_sm_warm_one, &made);
    VK_LOG("shader modules: %u made ahead in %.2f s\n", made, vk_now_seconds() - t0);
    vk_pl_run();
    return NULL;
}
static void vk_sm_start(void)
{
    const char* e = getenv("PS3RECOMP_VK_WARM_SHADERS");
    if ((e && *e == '0') || s_sm_running) return;
    s_sm_stop = 0;
    s_sm_running = !pthread_create(&s_sm_thread, NULL, vk_sm_warm, NULL);
}
static void vk_sm_shutdown(void)
{
    __atomic_store_n(&s_sm_stop, 1, __ATOMIC_RELEASE);
    if (s_sm_running) pthread_join(s_sm_thread, NULL);
    s_sm_running = 0;
    vk_pl_flush();
    vk_pl_drop();
    for (u32 i = 0; i < s_sm_n; i++) { pvkDestroyShaderModule(s_vk.device, s_sm[i].mod, NULL); free(s_sm[i].hlsl); }
    s_sm_n = 0;
}

static int vk_eng_translate_now(const char* hlsl, int stage, VkShaderModule* out);
static int vk_eng_translate(const char* hlsl, int stage, VkShaderModule* out)
{
    int r;
    VK_AUTO_COMPILE(VK_HITCH(HT_SHADER, r = vk_eng_translate_now(hlsl, stage, out)));
    return r;
}
static int vk_eng_translate_now(const char* hlsl, int stage, VkShaderModule* out)
{
    u32 words = 0;
    if ((*out = vk_sm_get(hlsl, stage)) != VK_NULL_HANDLE) return 0;
    if (rsx_hlsl_to_spirv(hlsl, stage, s_g.spv, VK_SPV_WORDS, &words, s_g.log, sizeof s_g.log) || !words) {
        VK_LOG("engine: %s translation failed: %s\n",
               stage == RSX_SHADER_STAGE_VERTEX ? "vertex" : "fragment", s_g.log);
        return -1;
    }
    *out = vk_sm_make(hlsl, stage, s_g.spv, words);
    return *out ? 0 : -1;
}

/* A pixel program with a cube unit declares all sixteen units one by one
 * (TextureCube or Texture2D rsx_texN : register(tN)) instead of the
 * Texture2D array, and register(tN) is binding RSX_SPIRV_TEXTURE_BINDING + N
 * (rsx_shader_spirv.h): sixteen single bindings, where the shared layout has
 * one binding of sixteen. Those pipelines use this layout, made on first use
 * so a title without cube maps never builds it. */
static VkPipelineLayout vk_eng_split_layout_make(void);
static VkPipelineLayout vk_eng_split_layout(void)
{
    pthread_mutex_lock(&s_made_mu);
    const VkPipelineLayout l = vk_eng_split_layout_make();
    pthread_mutex_unlock(&s_made_mu);
    return l;
}
static VkPipelineLayout vk_eng_split_layout_make(void)
{
    if (s_e2.split_pipe_layout) return s_e2.split_pipe_layout;
    const VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutBinding b[3 + RSX_MAX_TEXTURES];
    b[0] = (VkDescriptorSetLayoutBinding){ RSX_SPIRV_VPCONST_BINDING, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both, NULL };
    b[1] = (VkDescriptorSetLayoutBinding){ RSX_SPIRV_PSCONST_BINDING, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both, NULL };
    b[2] = (VkDescriptorSetLayoutBinding){ RSX_SPIRV_SAMPLER_BINDING, VK_DESCRIPTOR_TYPE_SAMPLER,
                                           RSX_MAX_TEXTURES, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++)
        b[3 + u] = (VkDescriptorSetLayoutBinding){ RSX_SPIRV_TEXTURE_BINDING + u,
                                                   VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1,
                                                   VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo lci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                            .bindingCount = 3 + RSX_MAX_TEXTURES, .pBindings = b };
    VkDescriptorPoolSize ps[3] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, RSX_MAX_TEXTURES },
        { VK_DESCRIPTOR_TYPE_SAMPLER, RSX_MAX_TEXTURES },
    };
    VkDescriptorPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                       .maxSets = 1, .poolSizeCount = 3, .pPoolSizes = ps };
    if (pvkCreateDescriptorSetLayout(s_vk.device, &lci, NULL, &s_e2.split_layout) != VK_SUCCESS ||
        pvkCreateDescriptorPool(s_vk.device, &pci, NULL, &s_e2.split_pool) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                        .descriptorPool = s_e2.split_pool, .descriptorSetCount = 1,
                                        .pSetLayouts = &s_e2.split_layout };
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                        .setLayoutCount = 1, .pSetLayouts = &s_e2.split_layout };
    if (pvkAllocateDescriptorSets(s_vk.device, &dai, &s_e2.split_set) != VK_SUCCESS ||
        pvkCreatePipelineLayout(s_vk.device, &plci, NULL, &s_e2.split_pipe_layout) != VK_SUCCESS) {
        s_e2.split_pipe_layout = VK_NULL_HANDLE;
        return VK_NULL_HANDLE;
    }
    return s_e2.split_pipe_layout;
}

/* Which units a pixel program declares as TextureCube. */
static u32 vk_eng_cube_units(const char* ps_hlsl)
{
    u32 mask = 0;
    char decl[40];
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
        snprintf(decl, sizeof decl, "TextureCube rsx_tex%u ", u);
        if (strstr(ps_hlsl, decl)) mask |= 1u << u;
    }
    return mask;
}

static u16 vk_scan_vs_block_mask(const char* hlsl)
{
    if (!hlsl) return 0xFFFFu;
    const char* body = strstr(hlsl, "VSOutput main");
    if (!body) body = hlsl;
    u16 mask = 0;
    for (const char* p = strstr(body, "vp_c["); p; p = strstr(p + 5, "vp_c[")) {
        const char* q = p + 5;
        if (*q < '0' || *q > '9') return 0xFFFFu; /* dynamic indexing */
        u32 idx = 0;
        while (*q >= '0' && *q <= '9') { idx = idx * 10u + (u32)(*q - '0'); q++; }
        if (*q != ']') return 0xFFFFu;
        if (idx >= RSX_MAX_VERTEX_CONSTANTS) return 0xFFFFu;
        mask |= (u16)(1u << (idx >> 5));
    }
    return mask ? mask : 1u;
}

static int vk_switch_on(const char* name, int* cached);

/* Whether vk_eng_skip_bones is used: only on the drivers it was tested on, unless
 * PS3RECOMP_VK_SKIP_BONES=1. The shader compiler of a newer one (Adreno 825,
 * Vulkan 1.3) crashes on its form. */
static int vk_eng_bones_on(void)
{
    const char* const e = getenv("PS3RECOMP_VK_SKIP_BONES");
    return e ? *e != '0' : s_old_adreno;
}
#define VK_BONE_TEST "    [branch] if (("

/* A skinned vertex adds four bones' matrices, each row read from the constants
 * by a register and multiplied by the bone's weight; most vertices have one or
 * two weights that are not 0. Where the program's text shows that every read
 * through a component of the address register is a factor of one weight, those
 * statements run only if the weight is not 0, and on zeros instead of the
 * matrix if it is: the products are 0 either way. The statements themselves
 * stay as they were, or a driver may round them differently. Returns the new text, or NULL when the text
 * is not of that form. */
static char* vk_eng_skip_bones(const char* hlsl)
{
    static int on = -1;
    static const char set[] = "a0.xyzw = _a.xyzw;", mul[] = "vp_mul((", mid[] = "),((";
    enum { ROWS = 16 };
    const char* const at = strstr(hlsl, set);
    if (!vk_eng_bones_on()) on = 0;
    if (!vk_switch_on("PS3RECOMP_VK_SKIP_BONES", &on) || !at || strstr(at + 1, "a0.x = ") || strstr(at + 1, set)) return NULL;
    /* One assignment of the register, and straight code after it. */
    for (const char* p = hlsl; (p = strstr(p, "a0.")) != NULL; p += 3) {
        const char* q = p + 3;
        while (*q == 'x' || *q == 'y' || *q == 'z' || *q == 'w') q++;
        if (p != at && !strncmp(q, " = ", 3)) return NULL;
    }
    if (strstr(at, "if (") || strstr(at, "while") || strstr(at, "for (") || strstr(at, "switch") || strstr(at, "a1")) return NULL;
    struct { char w[24]; const char *first, *last; u32 base[ROWS], n; } c[4];
    memset(c, 0, sizeof c);
    u32 uses = 0;
    for (const char* p = hlsl; (p = strstr(p, "vp_c[(")) != NULL; p++) {
        unsigned base; char k; int len = 0;
        if (p < at || sscanf(p, "vp_c[(%uu + a0.%c) & 511u]%n", &base, &k, &len) != 2 || !len) return NULL;
        const int i = k == 'x' ? 0 : k == 'y' ? 1 : k == 'z' ? 2 : k == 'w' ? 3 : -1;
        const char* line = p;
        while (line > hlsl && line[-1] != '\n') line--;
        const char* m = NULL;
        for (const char* q = line; (q = strstr(q, mul)) != NULL && q < p; q++) m = q;
        if (i < 0 || !m) return NULL;
        m += sizeof mul - 1u;
        const ptrdiff_t wl = p - (sizeof mid - 1) - m;                 /* "(v[1]).yyyy" */
        if (wl < 6 || wl >= (ptrdiff_t)sizeof c[0].w || strncmp(p - (sizeof mid - 1), mid, sizeof mid - 1)) return NULL;
        const char* const sw = m + wl - 5;
        if (*m != '(' || sw[0] != '.' || sw[1] != sw[2] || sw[1] != sw[3] || sw[1] != sw[4] || sw[-1] != ')' ||
            (m[1] != 'v' && m[1] != 'r')) return NULL;
        if (!c[i].first) { memcpy(c[i].w, m, (size_t)wl); c[i].first = line; }
        else if (strncmp(c[i].w, m, (size_t)wl) || c[i].w[wl]) return NULL;
        c[i].last = p;
        u32 r = 0;
        while (r < c[i].n && c[i].base[r] != base) r++;
        if (r == c[i].n) { if (r == ROWS) return NULL; c[i].base[c[i].n++] = base; }
        uses++;
    }
    if (!uses) return NULL;
    /* The weight keeps its value from the first read to the last. */
    for (u32 i = 0; i < 4u; i++) if (c[i].first) {
        const size_t l = strlen(c[i].w);
        char reg[24];
        memcpy(reg, c[i].w + 1, l - 7u); reg[l - 7u] = 0;               /* "v[1]" */
        const char comp = c[i].w[l - 1u];
        for (const char* p = c[i].first; (p = strstr(p, reg)) != NULL && p < c[i].last; p++) {
            const char* q = p + strlen(reg);
            if (*q != '.') continue;
            int hit = 0;
            for (q++; *q == 'x' || *q == 'y' || *q == 'z' || *q == 'w'; q++) hit |= *q == comp;
            if (hit && !strncmp(q, " = ", 3)) return NULL;
        }
    }
    /* Statements in a row that read the same bone go under one test, as they
     * are; where the weight is 0 they run on a matrix of zeros instead. */
    char* const out = (char*)malloc(strlen(hlsl) * 2u + 4096u);
    if (!out) return NULL;
    char* w = out;
    static const char open[] = "    { float4 _v = ", shut[] = "\n    }\n";
    for (const char* p = hlsl; *p;) {
        const char* end = p;
        int bone = -1;
        for (const char* q = p; !strncmp(q, open, sizeof open - 1u);) {
            const char* e = strstr(q, shut);
            if (!e) break;
            e += sizeof shut - 1u;
            int k = -1, many = 0;
            for (const char* l = q; (l = strstr(l, "vp_c[(")) != NULL && l < e; l++) {
                const char* a = strstr(l, "a0.");
                const int c4 = a && a < e ? (a[3] == 'x' ? 0 : a[3] == 'y' ? 1 : a[3] == 'z' ? 2 : 3) : -1;
                if (k >= 0 && c4 != k) many = 1;
                k = c4;
            }
            if (many) { free(out); return NULL; }
            if (k < 0 || (bone >= 0 && k != bone)) break;
            bone = k; q = end = e;
        }
        if (bone < 0) { const char* e = strchr(p, '\n'); e = e ? e + 1 : p + strlen(p); memcpy(w, p, (size_t)(e - p)); w += e - p; p = e; continue; }
        w += sprintf(w, VK_BONE_TEST "%s).x != 0.0) {\n", c[bone].w);
        memcpy(w, p, (size_t)(end - p)); w += end - p;
        w += sprintf(w, "    } else {\n");
        while (p < end) {
            unsigned base; char k; int len = 0;
            if (!strncmp(p, "vp_c[(", 6) && sscanf(p, "vp_c[(%uu + a0.%c) & 511u]%n", &base, &k, &len) == 2 && len) {
                w += sprintf(w, "(float4)0"); p += len;
            } else *w++ = *p++;
        }
        w += sprintf(w, "    }\n");
    }
    *w = 0;
    return out;
}

/* The decompiler gives a program one output per register that could be a colour
 * export, but R2..R4 are also ordinary temporaries: a program for one target
 * came out with three, whose values the GPU computed at full precision for
 * nothing. Drops the lines of the outputs the pipeline has no target for.
 * Returns a malloc'd copy, or NULL when there is nothing to drop. */
static char* vk_eng_strip_outputs(const char* ps, u32 rt_count)
{
    static int on = -1;
    char name[24];
    snprintf(name, sizeof name, "SV_TARGET%u;", rt_count);
    if (!vk_switch_on("PS3RECOMP_VK_STRIP_OUTPUTS", &on) || !strstr(ps, "struct PSOutput") || !strstr(ps, name)) return NULL;
    char* out = (char*)malloc(strlen(ps) + 1u);
    if (!out) return NULL;
    size_t n = 0;
    for (const char* l = ps; *l; ) {
        const char* e = strchr(l, '\n');
        const size_t len = e ? (size_t)(e - l) + 1u : strlen(l);
        const char* f = l;
        u32 t = 0;
        while (*f == ' ') f++;
        int whole = 0;                    /* set only when the text after the number matched too */
        const int hit = (sscanf(f, "float4 t%u : SV_TARGET%n", &t, &whole) == 1 && whole) ||
                        (sscanf(f, "float4 _o%u =%n", &t, &whole) == 1 && whole) ||
                        (sscanf(f, "_out.t%u =%n", &t, &whole) == 1 && whole) ||
                        (sscanf(f, "_rsx_color_out.t%u =%n", &t, &whole) == 1 && whole);
        if (!hit || t < rt_count) { memcpy(out + n, l, len); n += len; }
        l += len;
    }
    out[n] = 0;
    return out;
}
/* ---- shader mode Async ----------------------------------------------------
 * PS3RECOMP_VK_SHADER_MODE=async hands a new pipeline to worker threads and
 * leaves its draws out until it is ready, as on the desktop: no stall, at the
 * price of an object appearing a few frames late the first time. The default
 * mode, Sync, builds it before the draw and never leaves one out.
 * PS3RECOMP_VK_SHADER_WORKERS sets how many threads. */
static struct {
    pthread_mutex_t mu;
    pthread_cond_t  job, done;
    pthread_t       thread[GFX_MAX_WORKERS];
    u32             workers, head, count;
    u16             queue[VK_ENG_MAX_PIPE];
    int             stop;
    u32             built, failed;
    u64             left_out;               /* draws, render thread only */
    double          seconds;
} s_as = { .mu = PTHREAD_MUTEX_INITIALIZER, .job = PTHREAD_COND_INITIALIZER, .done = PTHREAD_COND_INITIALIZER };
static VkPipeline vk_eng_variant_build(const vk_eng_pipe* P, u32 variant);
static void vk_pl_variant(vk_eng_pipe* P, u32 variant);

static int vk_as_on(void) { return s_as.workers != 0; }

static VkShaderModule vk_as_module(const char* hlsl, int stage, u32* spv)
{
    VkShaderModule m = vk_sm_get(hlsl, stage);
    u32 words = 0;
    char log[512] = "";
    if (m) return m;
    if (rsx_hlsl_to_spirv(hlsl, stage, spv, VK_SPV_WORDS, &words, log, sizeof log) || !words) {
        VK_LOG("engine: %s translation failed: %s\n", stage == RSX_SHADER_STAGE_VERTEX ? "vertex" : "fragment", log);
        return VK_NULL_HANDLE;
    }
    return vk_sm_make(hlsl, stage, spv, words);
}

static void* vk_as_run(void* arg)
{
    (void)arg;
#ifdef __ANDROID__
    setpriority(PRIO_PROCESS, 0, 5);
#endif
    u32* const spv = (u32*)malloc(VK_SPV_WORDS * sizeof *spv);
    pthread_mutex_lock(&s_as.mu);
    for (;;) {
        while (!s_as.count && !s_as.stop) pthread_cond_wait(&s_as.job, &s_as.mu);
        if (!s_as.count) break;
        vk_eng_pipe* const P = &s_epipe[s_as.queue[s_as.head]];
        s_as.head = (s_as.head + 1u) % VK_ENG_MAX_PIPE;
        s_as.count--;
        pthread_mutex_unlock(&s_as.mu);
        const double t0 = vk_now_seconds();
        P->vs = spv ? vk_as_module(P->vs_text, RSX_SHADER_STAGE_VERTEX, spv) : VK_NULL_HANDLE;
        P->fs = P->vs ? vk_as_module(P->ps_text, RSX_SHADER_STAGE_FRAGMENT, spv) : VK_NULL_HANDLE;
        /* Lists and strips are nearly every draw; another shape is built when it is first drawn. */
        const u32 likely[4] = { 3u, 4u, 3u + VK_ENG_TOPOLOGIES, 4u + VK_ENG_TOPOLOGIES };
        for (u32 i = 0; P->fs && i < (P->plain_blend ? 4u : 2u); i++) {
            vk_pl_variant(P, likely[i]);
        }
        const int ok = P->fs != VK_NULL_HANDLE;
        free(P->vs_text); free(P->ps_text);
        P->vs_text = P->ps_text = NULL;
        pthread_mutex_lock(&s_as.mu);
        __atomic_store_n(&P->building, ok ? 0 : 2, __ATOMIC_RELEASE);
        if (ok) s_as.built++; else s_as.failed++;
        s_as.seconds += vk_now_seconds() - t0;
        pthread_cond_broadcast(&s_as.done);
    }
    pthread_mutex_unlock(&s_as.mu);
    free(spv);
    return NULL;
}

static void vk_as_start(void)
{
    if (!gfx_shader_async()) { gfx_report("shader_async", 0, 0, ""); return; }
#ifdef __SWITCH__
    const int cpus = 3;                     /* the cores a homebrew process gets */
#else
    const int cpus = (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
    const int want = gfx_shader_workers(cpus);
    s_as.stop = 0;
    for (int i = 0; i < want; i++) {
        if (pthread_create(&s_as.thread[s_as.workers], NULL, vk_as_run, NULL)) break;
        s_as.workers++;
    }
    VK_LOG("shader mode: async with %u worker thread(s)\n", s_as.workers);
    gfx_report("shader_async", 1, s_as.workers != 0, s_as.workers ? "" : "no worker thread could start");
    gfx_report("shader_workers", want, (int)s_as.workers, "");
}

static void vk_as_queue(u32 slot)
{
    s_epipe[slot].building = 1;
    pthread_mutex_lock(&s_as.mu);           /* one place per pipeline: it cannot overflow */
    s_as.queue[(s_as.head + s_as.count++) % VK_ENG_MAX_PIPE] = (u16)slot;
    pthread_cond_signal(&s_as.job);
    pthread_mutex_unlock(&s_as.mu);
}

static void vk_as_wait(vk_eng_pipe* P)
{
    if (__atomic_load_n(&P->building, __ATOMIC_ACQUIRE) != 1) return;
    pthread_mutex_lock(&s_as.mu);
    while (__atomic_load_n(&P->building, __ATOMIC_ACQUIRE) == 1) pthread_cond_wait(&s_as.done, &s_as.mu);
    pthread_mutex_unlock(&s_as.mu);
}

static void vk_as_stop(void)
{
    if (!s_as.workers) return;
    pthread_mutex_lock(&s_as.mu);
    s_as.stop = 1;
    pthread_cond_broadcast(&s_as.job);
    pthread_mutex_unlock(&s_as.mu);
    for (u32 i = 0; i < s_as.workers; i++) pthread_join(s_as.thread[i], NULL);
    VK_LOG("shader mode: async built %u pipeline(s) in %.2f s of worker time, %u failed, %llu draw(s) left out meanwhile\n",
           s_as.built, s_as.seconds, s_as.failed, (unsigned long long)s_as.left_out);
    s_as.workers = s_as.head = s_as.count = s_as.built = s_as.failed = 0;
    s_as.left_out = 0;
    s_as.seconds = 0;
}

/* The generated pixel program is exactly "texel of unit 0 at coordinate 0,
 * times saturated colour 0" (rsx_fp_decompiler.c's text for it). */
static int vk_modulates(const char* hlsl)
{
    static const char body[] =
        "float4 main(PSInput input) : SV_TARGET {\n"
        "    float4 r_0 = (float4)0;\n"
        "    { float4 _v = (float4)(rsx_tex[0].Sample(rsx_samp[0], ((input.tc0).xyzw).xy)); r_0.xyzw = _v.xyzw; }\n"
        "    { float4 _v = (float4)(((r_0).xyzw) * ((saturate(input.col0)).xyzw)); r_0.xyzw = _v.xyzw; }\n"
        "    float4 _o = (float4)r_0;\n"
        "    return (_o == _o) ? _o : (float4)0;\n"
        "}";
    const char* at = strstr(hlsl, "float4 main(");
    return at && !strncmp(at, body, sizeof body - 1u) && strspn(at + sizeof body - 1u, " \r\n") == strlen(at + sizeof body - 1u);
}

static u32 vk_eng_pipeline_create(void* user, const char* vs_hlsl, const char* ps_hlsl,
                                  const rsx_be_render_state* rs, const rsx_vertex_layout_plan* layout,
                                  u32 vertex_stride, rsx_be_format rt_fmt, u32 rt_count)
{
    (void)user;
    /* Same gate as Metal: no guest programs, no engine pipelines. */
    if (!s_g.on || !vs_hlsl || !ps_hlsl || !rs || !layout || !vertex_stride) return 0;
    u32 rt_bpp;
    const VkFormat cf = vk_eng_format(rt_fmt, &rt_bpp);
    if (vk_eng_rt_index(cf) < 0) {
        if (!(s_e2.warned & 1u)) { VK_LOG("engine: colour format %d not supported yet\n", (int)rt_fmt); s_e2.warned |= 1u; }
        return 0;
    }
    if (!rt_count) rt_count = 1;
    if (rt_count > RSX_BE_MAX_COLOR_TARGETS) rt_count = RSX_BE_MAX_COLOR_TARGETS;
    u32 slot = VK_ENG_MAX_PIPE;
    for (u32 i = 0; i < VK_ENG_MAX_PIPE; i++) if (!s_epipe[i].used) { slot = i; break; }
    if (slot == VK_ENG_MAX_PIPE) {
        if (!(s_e2.warned & 128u)) {
            VK_LOG("engine: pipeline table full (%u), draws will drop\n", (unsigned)VK_ENG_MAX_PIPE);
            s_e2.warned |= 128u;
        }
        return 0;
    }
    vk_eng_pipe* P = &s_epipe[slot];
    memset(P, 0, sizeof *P);
    const int later = vk_as_on();
    if (!later) {
        char* const skinned = vk_eng_skip_bones(vs_hlsl);
        const int vs_bad = vk_eng_translate(skinned ? skinned : vs_hlsl, RSX_SHADER_STAGE_VERTEX, &P->vs);
        free(skinned);
        if (vs_bad) return 0;
    }
    char* const stripped = vk_eng_strip_outputs(ps_hlsl, rt_count);
    if (later) {
        P->vs_text = strdup(vs_hlsl);
        P->ps_text = strdup(stripped ? stripped : ps_hlsl);
    }
    const int ps_bad = later ? !P->vs_text || !P->ps_text : vk_eng_translate(stripped ? stripped : ps_hlsl, RSX_SHADER_STAGE_FRAGMENT, &P->fs);
    free(stripped);
    if (ps_bad) {
        free(P->vs_text); free(P->ps_text);
        memset(P, 0, sizeof *P); return 0;
    }
    P->rs = *rs;
    P->nslots = layout->count;
    P->stride = vertex_stride;
    P->rt_count = rt_count;
    P->rt_fmt = cf;
    P->cube_mask = vk_eng_cube_units(ps_hlsl);
    P->vs_block_mask = vk_scan_vs_block_mask(vs_hlsl);
    P->uses_depth = ((rs->depth_test && (rs->depth_write || vk_gcm_compare(rs->depth_func) != VK_COMPARE_OP_ALWAYS)) ||
                     rs->stencil_enable || (rs->depth_bounds_test && s_vk.depth_bounds_ok)) ? 1u : 0u;
    P->plain_blend = rt_count == 1 && rs->blend_enable && rs->sf_rgb == 0x0302u && rs->df_rgb == 0x0303u &&
                     (rs->sf_a == 0x0302u || rs->sf_a == 1u) && (rs->df_a == 0x0303u || rs->df_a == 0u) &&
                     vk_gcm_blend_op(rs->eq_rgb) == VK_BLEND_OP_ADD && vk_gcm_blend_op(rs->eq_a) == VK_BLEND_OP_ADD;
    P->replaces = rt_count == 1 && !rs->blend_enable && !P->uses_depth && !rs->depth_bounds_test && !rs->cull_enable &&
                  (rs->color_mask & 0x01010101u) == 0x01010101u && vertex_stride == layout->count * 16u &&
                  !strstr(ps_hlsl, "discard") && !strstr(ps_hlsl, "clip(");
    P->modulates = P->replaces && vk_modulates(ps_hlsl);
    for (u32 a = 0; a < 16u; a++) P->pos_slot[a] = layout->slot_by_attr[a];
    P->used = 1;
    if (later) vk_as_queue(slot);
    return slot + 1u;
}

static void vk_eng_pipeline_position_program(void* user, u32 pipeline, const u8* ucode, u32 instrs)
{
    (void)user;
    if (!pipeline || pipeline > VK_ENG_MAX_PIPE || !instrs || !s_epipe[pipeline - 1].replaces) return;
    vk_eng_pipe* P = &s_epipe[pipeline - 1];
    if (instrs * 16u > sizeof P->pos_uc) return;
    memcpy(P->pos_uc, ucode, instrs * 16u);
    P->pos_instrs = instrs;
}

static void vk_eng_pipeline_release(void* user, u32 pipeline)
{
    (void)user;
    vk_dead_settle();
    if (s_eb_pending) vk_eng_flush();
    if (!pipeline || pipeline > VK_ENG_MAX_PIPE || !s_epipe[pipeline - 1].used) return;
    vk_eng_pipe* P = &s_epipe[pipeline - 1];
    vk_as_wait(P);
    for (u32 t = 0; t < 2u * VK_ENG_TOPOLOGIES; t++)
        if (P->variant[t] && !(P->kept >> t & 1u)) pvkDestroyPipeline(s_vk.device, P->variant[t], NULL);
    memset(P, 0, sizeof *P);
    if (s_e2.pipeline == pipeline) s_e2.pipeline = 0;
}

/* Build one variant. Reads only P's modules, state and formats, so the
 * preparation thread can call it with a description of its own. */
static VkPipeline vk_eng_variant_build(const vk_eng_pipe* P, u32 variant)
{
    const u32 topo_idx = variant % VK_ENG_TOPOLOGIES;
    const int unblended = variant >= VK_ENG_TOPOLOGIES;
    static const VkPrimitiveTopology topo[VK_ENG_TOPOLOGIES] = {
        VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
        VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
    VkRenderPass rp = vk_eng_render_pass(P->rt_fmt, P->rt_count);
    if (!rp || P->nslots > VK_GUEST_ATTRS) return VK_NULL_HANDLE;
    const VkPipelineLayout layout = P->cube_mask ? vk_eng_split_layout() : s_g.pipe_layout;
    if (!layout) return VK_NULL_HANDLE;
    const rsx_be_render_state* rs = &P->rs;

    VkPipelineShaderStageCreateInfo st[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = P->vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = P->fs, .pName = "main" } };
    VkVertexInputBindingDescription vb = { 0, P->stride, VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription va[VK_GUEST_ATTRS];
    for (u32 s = 0; s < P->nslots; s++)
        va[s] = (VkVertexInputAttributeDescription){ s, 0, VK_FORMAT_R32G32B32A32_SFLOAT, s * 16u };
    VkPipelineVertexInputStateCreateInfo vi = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &vb,
        .vertexAttributeDescriptionCount = P->nslots, .pVertexAttributeDescriptions = va };
    VkPipelineInputAssemblyStateCreateInfo ia = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = topo[topo_idx] };
    VkPipelineViewportStateCreateInfo vps = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1 };
    /* CULL_FACE FRONT 0x0404 / BACK 0x0405 / FRONT_AND_BACK 0x0408 (front, as
     * in D3D12 and Metal); FRONT_FACE CCW 0x0901 maps directly: both APIs
     * judge winding on screen, and the Y flip in the vertex stage makes this
     * screen the same one D3D's viewport produces. */
    VkPipelineRasterizationStateCreateInfo ras = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .depthClampEnable = (rs->depth_clamp && s_vk.depth_clamp_ok) ? VK_TRUE : VK_FALSE,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = !rs->cull_enable ? VK_CULL_MODE_NONE
                  : (rs->cull_face == 0x0404u || rs->cull_face == 0x0408u) ? VK_CULL_MODE_FRONT_BIT
                                                                           : VK_CULL_MODE_BACK_BIT,
        .frontFace = (rs->front_face == 0x0901u) ? VK_FRONT_FACE_COUNTER_CLOCKWISE
                                                 : VK_FRONT_FACE_CLOCKWISE,
        .depthBiasEnable = VK_TRUE,   /* the values are dynamic (vk_eng_set_depth_bias) */
        .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = (VkSampleCountFlagBits)vk_ms_samples(P->rt_fmt),
        .sampleShadingEnable = s_vk.sample_shading && vk_ms_samples(P->rt_fmt) > 1 ? VK_TRUE : VK_FALSE,
        .minSampleShading = 1.0f };
    VkStencilOpState front = vk_gcm_stencil_face(rs->s_func, rs->s_fail, rs->s_zfail, rs->s_zpass,
                                                 rs->s_func_mask, rs->s_write_mask);
    VkStencilOpState back = rs->stencil_two_sided
        ? vk_gcm_stencil_face(rs->bs_func, rs->bs_fail, rs->bs_zfail, rs->bs_zpass,
                              rs->s_func_mask, rs->s_write_mask)
        : front;
    VkPipelineDepthStencilStateCreateInfo ds = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = rs->depth_test ? VK_TRUE : VK_FALSE,
        .depthWriteEnable = (rs->depth_test && rs->depth_write) ? VK_TRUE : VK_FALSE,
        .depthCompareOp = vk_gcm_compare(rs->depth_func),
        .stencilTestEnable = rs->stencil_enable ? VK_TRUE : VK_FALSE,
        .front = front, .back = back,
        /* The bounds themselves are dynamic (vk_eng_set_depth_bounds). */
        .depthBoundsTestEnable = (rs->depth_bounds_test && s_vk.depth_bounds_ok) ? VK_TRUE : VK_FALSE,
        .minDepthBounds = 0.0f, .maxDepthBounds = 1.0f };
    if (rs->depth_bounds_test && !s_vk.depth_bounds_ok && !(s_e2.warned & 64u)) {
        VK_LOG("engine: the device has no depthBounds; the depth bounds test is ignored\n");
        s_e2.warned |= 64u;
    }
    /* nv40 COLOR_MASK: B [0:7], G [8:15], R [16:23], A [24:31], any bit set.
     * Target A takes COLOR_MASK and BLEND_ENABLE; targets B..D their own
     * nibble of COLOR_MASK_MRT (A,R,G,B at bits 0..3) and bit of
     * BLEND_ENABLE_MRT, the hardware rule the Metal backend follows. With A's
     * state on every target, a light pass that adds into A with B and C
     * masked off added every light into the G-buffer, and a material pass
     * that writes B and C's alpha with A's alpha masked left them stale.
     * PS3RECOMP_VK_MRT_MASK takes the same values as PS3RECOMP_METAL_MRT_MASK:
     * 1 (default) the hardware rule; 0 target A's state everywhere, the old
     * behaviour; 2 only a target masked off entirely is off, with per-target
     * blend. A device without independentBlend keeps A's state everywhere. */
    VkColorComponentFlags wm = 0;
    if ((rs->color_mask >> 16) & 0xFFu) wm |= VK_COLOR_COMPONENT_R_BIT;
    if ((rs->color_mask >>  8) & 0xFFu) wm |= VK_COLOR_COMPONENT_G_BIT;
    if ((rs->color_mask >>  0) & 0xFFu) wm |= VK_COLOR_COMPONENT_B_BIT;
    if ((rs->color_mask >> 24) & 0xFFu) wm |= VK_COLOR_COMPONENT_A_BIT;
    static int mrt_mode = -1;
    if (mrt_mode < 0) { const char* e = getenv("PS3RECOMP_VK_MRT_MASK"); mrt_mode = e ? atoi(e) : 1; }
    VkPipelineColorBlendAttachmentState cba[RSX_BE_MAX_COLOR_TARGETS];
    /* A device without blending on a float target draws it unblended; that is
     * reported once, never silently. */
    const int blendable = vk_eng_rt_blendable(P->rt_fmt);
    for (u32 r = 0; r < P->rt_count; r++) {
        VkColorComponentFlags twm = wm;
        int tblend = rs->blend_enable != 0;
        if (r > 0 && mrt_mode != 0 && s_vk.indep_blend_ok) {
            const u32 nib = (rs->color_mask_mrt >> (r * 4u)) & 0xFu;
            if (mrt_mode == 1 || nib == 0) {
                twm = 0;
                if (nib & 1u) twm |= VK_COLOR_COMPONENT_A_BIT;
                if (nib & 2u) twm |= VK_COLOR_COMPONENT_R_BIT;
                if (nib & 4u) twm |= VK_COLOR_COMPONENT_G_BIT;
                if (nib & 8u) twm |= VK_COLOR_COMPONENT_B_BIT;
            }
            tblend = (rs->blend_mrt >> r) & 1u;
        }
        if (tblend && !blendable) {
            tblend = 0;
            if (!(s_e2.warned & 256u)) {
                VK_LOG("engine: blending unsupported for colour format %d on this device; drawing unblended\n",
                       (int)P->rt_fmt);
                s_e2.warned |= 256u;
            }
        }
        cba[r] = (VkPipelineColorBlendAttachmentState){
            .blendEnable = (tblend && !unblended && !(vk_probe() & 4u)) ? VK_TRUE : VK_FALSE,
            .srcColorBlendFactor = vk_gcm_blend_factor(rs->sf_rgb),
            .dstColorBlendFactor = vk_gcm_blend_factor(rs->df_rgb),
            .colorBlendOp = vk_gcm_blend_op(rs->eq_rgb),
            .srcAlphaBlendFactor = vk_gcm_blend_factor(rs->sf_a),
            .dstAlphaBlendFactor = vk_gcm_blend_factor(rs->df_a),
            .alphaBlendOp = vk_gcm_blend_op(rs->eq_a),
            .colorWriteMask = twm };
    }
    VkPipelineColorBlendStateCreateInfo cb = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = P->rt_count, .pAttachments = cba };
    VkDynamicState dyn[6] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                              VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_DEPTH_BIAS,
                              VK_DYNAMIC_STATE_BLEND_CONSTANTS,
                              VK_DYNAMIC_STATE_DEPTH_BOUNDS };
    VkPipelineDynamicStateCreateInfo dy = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = s_vk.depth_bounds_ok ? 6u : 5u, .pDynamicStates = dyn };
    VkGraphicsPipelineCreateInfo gci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia,
        .pViewportState = &vps, .pRasterizationState = &ras, .pMultisampleState = &ms,
        .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy,
        .layout = layout, .renderPass = rp, .subpass = 0 };
    VkPipeline pipe = VK_NULL_HANDLE;
    if (pvkCreateGraphicsPipelines(s_vk.device, s_vk.pipe_cache, 1, &gci, NULL, &pipe) != VK_SUCCESS) {
        VK_LOG("engine: vkCreateGraphicsPipelines failed\n");
        return VK_NULL_HANDLE;
    }
    return pipe;
}

static VkPipeline vk_eng_variant(vk_eng_pipe* P, u32 variant)
{
    if (!P->variant[variant]) {
        VK_AUTO_COMPILE(VK_HITCH(HT_PIPE, vk_pl_variant(P, variant)));
    }
    return P->variant[variant];
}

/* ---- pipelines made ahead --------------------------------------------------
 * The first use of a pipeline costs 200 to 500 ms on PowerVR unless the
 * driver finds it in s_vk.pipe_cache. So every pipeline the game uses is noted
 * in a list next to that cache, as HLSL and state, and the preparation thread
 * builds the listed ones into the cache while the game loads. A list shipped
 * with the app (PS3RECOMP_VK_PIPELINE_SEED) is read first. The thread then
 * saves the cache a few seconds after it grew: on a phone the app is usually
 * killed, never shut down. PS3RECOMP_VK_WARM_SHADERS=0 = no preparation.
 *
 * What it built is also kept for the first draw that wants it. Even from the
 * cache PowerVR takes 2 ms for each, and something new on the screen wants two
 * or three in one frame. PS3RECOMP_VK_KEEP_PIPELINES=0 = build them again then.
 *
 * File: records of { magic, kind, bytes, sum } and the payload. A shader is
 * its stage and text, named by vk_sm_hash; a pipeline is a vk_pl_rec. */
#define VK_PL_MAGIC  0x32505256u        /* new number when vk_pl_rec changes */
#define VK_PL_SHADER 1u
#define VK_PL_PIPE   2u
typedef struct { u64 vs, fs; u32 variant, nslots, stride, rt_count, rt_fmt, cube_mask, rs_bytes, zero; rsx_be_render_state rs; } vk_pl_rec;
static struct {
    pthread_mutex_t mu;
    u64* seen; u32 n, cap;              /* sums of the payloads already listed */
    u32 grew;                           /* pipelines built since the last save */
    vk_pl_rec* todo; u32 n_todo, todo_cap;  /* noted by a draw, not in the file yet */
    struct vk_pl_kept { u64 sum; VkPipeline pipe; u32 samples; }* kept;  /* drawn with or not */
    u32 n_kept, kept_cap;
} s_pl = { .mu = PTHREAD_MUTEX_INITIALIZER };

static u64 vk_pl_sum(const void* p, size_t n)
{
    u64 h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ ((const u8*)p)[i]) * 0x100000001b3ull;
    return h;
}
static int vk_pl_listed(u64 sum)        /* s_pl.mu held */
{
    for (u32 i = 0; i < s_pl.n; i++) if (s_pl.seen[i] == sum) return 1;
    return 0;
}
static int vk_pl_first(u64 sum)         /* s_pl.mu held */
{
    if (vk_pl_listed(sum)) return 0;
    if (s_pl.n == s_pl.cap) {
        const u32 cap = s_pl.cap ? s_pl.cap * 2u : 256u;
        u64* const v = (u64*)realloc(s_pl.seen, cap * sizeof *v);
        if (!v) return 0;
        s_pl.seen = v; s_pl.cap = cap;
    }
    s_pl.seen[s_pl.n++] = sum;
    return 1;
}
static void vk_pl_path(char* out, size_t n) { snprintf(out, n, "%s.list", vk_pipe_cache_path()); }

/* The alpha test is in the pixel shader's text; its registers build nothing. Left in,
 * they named one pipeline many times and hid a listed one. */
static void vk_pl_plain(vk_pl_rec* q)
{
    q->rs.alpha_test_enable = q->rs.alpha_func = q->rs.alpha_ref_raw = q->rs.alpha_ref_format = 0;
}

/* The record of a pipeline; 0 when one of its shaders has no name. */
static int vk_pl_of(const vk_eng_pipe* P, u32 variant, vk_pl_rec* out)
{
    vk_pl_rec q;
    memset(&q, 0, sizeof q);
    q.variant = variant; q.nslots = P->nslots; q.stride = P->stride; q.rt_count = P->rt_count;
    q.rt_fmt = (u32)P->rt_fmt; q.cube_mask = P->cube_mask; q.rs_bytes = (u32)sizeof q.rs; q.rs = P->rs;
    vk_pl_plain(&q);
    u32 found = 0;
    pthread_mutex_lock(&s_sm_mu);
    for (u32 i = 0; i < s_sm_n; i++) {
        if (s_sm[i].mod == P->vs) { q.vs = s_sm[i].hash; found |= 1u; }
        else if (s_sm[i].mod == P->fs) { q.fs = s_sm[i].hash; found |= 2u; }
    }
    pthread_mutex_unlock(&s_sm_mu);
    *out = q;
    return found == 3u;
}

/* The kept pipelines belong to this list until the end: pipelines of the game that differ
 * only in what vk_pl_plain drops are one here, so the first to ask must not take it away. */
static VkPipeline vk_pl_find(u64 sum, u32 samples)      /* s_pl.mu held */
{
    for (u32 i = 0; i < s_pl.n_kept; i++)
        if (s_pl.kept[i].sum == sum && s_pl.kept[i].samples == samples) return s_pl.kept[i].pipe;
    return VK_NULL_HANDLE;
}
static int vk_pl_keep(u64 sum, VkPipeline pipe, u32 samples)
{
    static int on = -1;
#ifdef __SWITCH__
    const int keep = 0;                 /* its driver builds one from the cache in no time */
    (void)on;
#else
    const int keep = vk_switch_on("PS3RECOMP_VK_KEEP_PIPELINES", &on);
#endif
    pthread_mutex_lock(&s_pl.mu);
    if (keep && s_pl.n_kept == s_pl.kept_cap) {
        const u32 cap = s_pl.kept_cap ? s_pl.kept_cap * 2u : 1024u;
        struct vk_pl_kept* const v = (struct vk_pl_kept*)realloc(s_pl.kept, cap * sizeof *v);
        if (v) { s_pl.kept = v; s_pl.kept_cap = cap; }
    }
    const int kept = keep && s_pl.n_kept < s_pl.kept_cap && !vk_pl_find(sum, samples);
    if (kept) s_pl.kept[s_pl.n_kept++] = (struct vk_pl_kept){ sum, pipe, samples };
    pthread_mutex_unlock(&s_pl.mu);
    return kept;
}
/* One variant for a draw: a kept one, or built now. */
static void vk_pl_variant(vk_eng_pipe* P, u32 variant)
{
    vk_pl_rec q;
    const int named = vk_pl_of(P, variant, &q);
    const u64 sum = vk_pl_sum(&q, sizeof q);
    const u32 samples = vk_ms_samples(P->rt_fmt);
    pthread_mutex_lock(&s_pl.mu);
    VkPipeline pipe = named ? vk_pl_find(sum, samples) : VK_NULL_HANDLE;
    pthread_mutex_unlock(&s_pl.mu);
    if (pipe) P->kept |= (u16)(1u << variant);
    else {
        pipe = vk_eng_variant_build(P, variant);
        if (pipe && named && vk_pl_keep(sum, pipe, samples)) P->kept |= (u16)(1u << variant);
        if (pipe) vk_pl_note(P, variant);
    }
    P->variant[variant] = pipe;
}
static void vk_pl_drop(void)
{
    for (u32 i = 0; i < s_pl.n_kept; i++) pvkDestroyPipeline(s_vk.device, s_pl.kept[i].pipe, NULL);
    free(s_pl.kept);
    s_pl.kept = NULL; s_pl.n_kept = s_pl.kept_cap = 0;
}

/* Called while drawing, so no file and no shader text here: opening one took 58 ms on an SD card. */
static void vk_pl_note(const vk_eng_pipe* P, u32 variant)
{
    vk_pl_rec q;
    const int named = vk_pl_of(P, variant, &q);
    const u64 sum = vk_pl_sum(&q, sizeof q);
    pthread_mutex_lock(&s_pl.mu);
    if (!vk_pl_listed(sum)) {
        __atomic_fetch_add(&s_pl.grew, 1, __ATOMIC_RELAXED);
        if (named && s_pl.n_todo == s_pl.todo_cap) {
            const u32 cap = s_pl.todo_cap ? s_pl.todo_cap * 2u : 32u;
            vk_pl_rec* const v = (vk_pl_rec*)realloc(s_pl.todo, cap * sizeof *v);
            if (v) { s_pl.todo = v; s_pl.todo_cap = cap; }
        }
        if (named && s_pl.n_todo < s_pl.todo_cap) s_pl.todo[s_pl.n_todo++] = q;
    }
    pthread_mutex_unlock(&s_pl.mu);
}
static void vk_pl_write(FILE* f, u32 kind, const void* data, u32 bytes)
{
    const u64 sum = vk_pl_sum(data, bytes);
    pthread_mutex_lock(&s_pl.mu);
    const int first = vk_pl_first(sum);
    pthread_mutex_unlock(&s_pl.mu);
    if (!first) return;
    const struct { u32 magic, kind, bytes, zero; u64 sum; } h = { VK_PL_MAGIC, kind, bytes, 0, sum };
    fwrite(&h, sizeof h, 1, f);
    fwrite(data, bytes, 1, f);
}
static void vk_pl_write_shader(FILE* f, u64 hash)
{
    const char* hlsl = NULL;            /* lives until vk_sm_shutdown, which writes first */
    int stage = 0;
    pthread_mutex_lock(&s_sm_mu);
    for (u32 i = 0; i < s_sm_n && !hlsl; i++) if (s_sm[i].hash == hash) { hlsl = s_sm[i].hlsl; stage = s_sm[i].stage; }
    pthread_mutex_unlock(&s_sm_mu);
    const size_t n = hlsl ? strlen(hlsl) + 1u : 0;
    char* const text = hlsl ? (char*)malloc(n + 1u) : NULL;
    if (!text) return;
    text[0] = (char)stage;
    memcpy(text + 1, hlsl, n);
    vk_pl_write(f, VK_PL_SHADER, text, (u32)n + 1u);
    free(text);
}
/* What the draws noted goes into the file; from the preparation thread, and at the end. */
static void vk_pl_flush(void)
{
    pthread_mutex_lock(&s_pl.mu);
    vk_pl_rec* const todo = s_pl.todo;
    const u32 n = s_pl.n_todo;
    s_pl.todo = NULL; s_pl.n_todo = s_pl.todo_cap = 0;
    pthread_mutex_unlock(&s_pl.mu);
    char path[700];
    vk_pl_path(path, sizeof path);
    FILE* const f = n ? fopen(path, "ab") : NULL;
    for (u32 i = 0; f && i < n; i++) {
        vk_pl_write_shader(f, todo[i].vs);
        vk_pl_write_shader(f, todo[i].fs);
        vk_pl_write(f, VK_PL_PIPE, &todo[i], (u32)sizeof todo[i]);
    }
    if (f) fclose(f);
    free(todo);
}

/* Build what one list names. Returns the number of pipelines built. */
static u32 vk_pl_build(const char* path, u32* spv)
{
    u32 built = 0;
    FILE* const f = path && *path ? fopen(path, "rb") : NULL;
    if (!f) return 0;
    struct { u32 magic, kind, bytes, zero; u64 sum; } h;
    /* A list from before vk_eng_skip_bones, or from a run without it, has the
     * text it starts from: prepare what the draws will ask for now. */
    struct { u64 from, to; } now[32];
    u32 n_now = 0;
    while (!__atomic_load_n(&s_sm_stop, __ATOMIC_ACQUIRE) && fread(&h, sizeof h, 1, f) == 1 &&
           h.magic == VK_PL_MAGIC && h.bytes > 2u && h.bytes < (4u << 20)) {
        u8* const data = (u8*)malloc(h.bytes);
        if (!data) break;
        if (fread(data, h.bytes, 1, f) != 1 || vk_pl_sum(data, h.bytes) != h.sum) { free(data); break; }
        int done = 0;
        if (h.kind == VK_PL_SHADER && data[h.bytes - 1u] == 0) {
            const char* text = (const char*)data + 1;
            const int stage = data[0];
            char* const skinned = stage == RSX_SHADER_STAGE_VERTEX && n_now < 32u ? vk_eng_skip_bones(text) : NULL;
            /* Version 1.0.1 noted the rewritten text on every phone; where it is
             * not used, neither it nor its pipelines may reach the driver. */
            if (!skinned && stage == RSX_SHADER_STAGE_VERTEX && strstr(text, VK_BONE_TEST) && !vk_eng_bones_on()) {
                if (n_now == 32u) { free(data); break; }
                now[n_now].from = vk_sm_hash(text, stage);
                now[n_now++].to = 0;
                free(data);
                continue;
            }
            if (skinned) {
                now[n_now].from = vk_sm_hash(text, stage);
                now[n_now++].to = vk_sm_hash(skinned, stage);
                text = skinned;
            }
            VkShaderModule m = vk_sm_get(text, stage);
            u32 words = 0;
            char log[256];
            if (!m && !rsx_hlsl_to_spirv(text, stage, spv, VK_SPV_WORDS, &words, log, sizeof log) && words)
                m = vk_sm_make(text, stage, spv, words);
            done = m != VK_NULL_HANDLE;
            free(skinned);
        } else if (h.kind == VK_PL_PIPE && h.bytes == sizeof(vk_pl_rec)) {
            vk_pl_rec q;
            memcpy(&q, data, sizeof q);
            for (u32 i = 0; i < n_now; i++)
                if (now[i].from == q.vs) { q.vs = now[i].to; break; }
            vk_pl_plain(&q);
            h.sum = vk_pl_sum(&q, sizeof q);
            vk_eng_pipe P;
            memset(&P, 0, sizeof P);
            pthread_mutex_lock(&s_sm_mu);
            for (u32 i = 0; i < s_sm_n; i++) {
                if (s_sm[i].hash == q.vs) P.vs = s_sm[i].mod;
                if (s_sm[i].hash == q.fs) P.fs = s_sm[i].mod;
            }
            pthread_mutex_unlock(&s_sm_mu);
            pthread_mutex_lock(&s_pl.mu);
            const int listed = vk_pl_listed(h.sum);
            pthread_mutex_unlock(&s_pl.mu);
            P.rs = q.rs; P.nslots = q.nslots; P.stride = q.stride; P.rt_count = q.rt_count;
            P.rt_fmt = (VkFormat)q.rt_fmt; P.cube_mask = q.cube_mask;
            if (!listed && P.vs && P.fs && q.rs_bytes == sizeof q.rs && q.variant < 2u * VK_ENG_TOPOLOGIES &&
                q.rt_count && q.rt_count <= RSX_BE_MAX_COLOR_TARGETS && vk_eng_rt_index(P.rt_fmt) >= 0) {
                const u32 samples = vk_ms_samples(P.rt_fmt);
                const VkPipeline pipe = vk_eng_variant_build(&P, q.variant);
                if (pipe) {
                    if (!vk_pl_keep(h.sum, pipe, samples)) pvkDestroyPipeline(s_vk.device, pipe, NULL);
                    built++; done = 1;
                }
            }
        }
        free(data);
        /* What could not be used stays unlisted, so that it is noted again. */
        if (done) { pthread_mutex_lock(&s_pl.mu); vk_pl_first(h.sum); pthread_mutex_unlock(&s_pl.mu); }
    }
    fclose(f);
    return built;
}
static void vk_pl_run(void)
{
    const double t0 = vk_now_seconds();
    u32* const spv = (u32*)malloc(VK_SPV_WORDS * sizeof *spv);
    char path[700];
    vk_pl_path(path, sizeof path);
    if (spv) {
        const u32 seed = vk_pl_build(getenv("PS3RECOMP_VK_PIPELINE_SEED"), spv);
        const u32 own = vk_pl_build(path, spv);
        VK_LOG("pipelines: %u of the shipped list and %u of this phone's made ahead in %.2f s\n", seed, own, vk_now_seconds() - t0);
        __atomic_fetch_add(&s_pl.grew, seed + own, __ATOMIC_RELAXED);
    }
    free(spv);
    u32 last = 0;
    while (!__atomic_load_n(&s_sm_stop, __ATOMIC_ACQUIRE)) {
        vk_pl_flush();
        /* Save once nothing was added for two seconds. */
        const u32 grew = __atomic_load_n(&s_pl.grew, __ATOMIC_RELAXED);
        if (grew && grew == last) {
            __atomic_fetch_sub(&s_pl.grew, grew, __ATOMIC_RELAXED);
            vk_pipe_cache_save();
            last = 0;
        } else last = grew;
        for (int i = 0; i < 20 && !__atomic_load_n(&s_sm_stop, __ATOMIC_ACQUIRE); i++) usleep(100000);
    }
}

static void vk_eng_bind_pipeline(void* user, u32 pipeline) { (void)user; s_e2.pipeline = pipeline; }

static void vk_eng2_shutdown(void* user)
{
    vk_as_stop();
    for (u32 i = 1; i <= VK_ENG_MAX_PIPE; i++) vk_eng_pipeline_release(user, i);
    vk_eng_drop_framebuffers();
    for (u32 f = 0; f < VK_ENG_RT_FORMATS; f++)
        for (u32 n = 0; n <= RSX_BE_MAX_COLOR_TARGETS; n++)
            for (u32 c = 0; c < 32; c++)
                if (s_e2.rp[f][n][c]) pvkDestroyRenderPass(s_vk.device, s_e2.rp[f][n][c], NULL);
    for (int i = 0; i < 2; i++) vk_destroy_image(&s_e2.scratch[i].im);
    vk_destroy_buffer(&s_e2.indices);
    if (s_e2.split_pipe_layout) pvkDestroyPipelineLayout(s_vk.device, s_e2.split_pipe_layout, NULL);
    if (s_e2.split_pool)        pvkDestroyDescriptorPool(s_vk.device, s_e2.split_pool, NULL);
    if (s_e2.split_layout)      pvkDestroyDescriptorSetLayout(s_vk.device, s_e2.split_layout, NULL);
    free(s_e2.ucpu);
    memset(&s_e2, 0, sizeof s_e2);
    for (u32 i = 0; i < s_esamp_count; i++) pvkDestroySampler(s_vk.device, s_esamp[i].s, NULL);
    s_esamp_count = 0;
}

/* Constants are kept in ordinary memory laid out like the shared UBO (vertex
 * at 0, pixel at ps_off) and copied to the GPU per draw: into the draw's ring
 * slice when batched, into the shared UBO otherwise (every such draw is waited
 * on, so overwriting it is safe). Writing them straight into the UBO meant a
 * batched draw read them back out of it, and that memory is host-coherent,
 * i.e. write-combined and uncached on most drivers. */
static u8* vk_eng_ucpu(void)
{
    if (!s_e2.ucpu && s_g.ubo.size) s_e2.ucpu = (u8*)calloc(1, (size_t)s_g.ubo.size);
    return s_e2.ucpu;
}
static void vk_eng_bind_vs_constants(void* user, const void* data, u32 bytes)
{
    (void)user;
    if (!s_g.on || !data || !vk_eng_ucpu()) { s_e2.vs_bytes = 0; return; }
    /* The engine's block ends in the Metal translator's vp_pointsize row (one
     * float4), which this backend's shaders do not declare
     * (RSX_POINT_SIZE_BUILTIN is not defined for them): never read, so it is
     * dropped here. A block longer than that is still reported below. */
    if (bytes > VK_VPCONST_BYTES) {
        if (bytes > VK_VPCONST_BYTES + 16u && !(s_e2.warned & 2u)) {
            VK_LOG("engine: VS constants truncated\n");
            s_e2.warned |= 2u;
        }
        bytes = VK_VPCONST_BYTES;
    }
    const u32 cap = (u32)s_g.ps_off;
    if (bytes > cap) { bytes = cap; if (!(s_e2.warned & 2u)) { VK_LOG("engine: VS constants truncated\n"); s_e2.warned |= 2u; } }
    s_e2.vs_src = data;
    s_e2.vs_bytes = bytes;
    s_e2.has_last_vs = 0;
}
static void vk_eng_bind_ps_constants(void* user, const void* data, u32 bytes)
{
    (void)user;
    if (!s_g.on || !data || !vk_eng_ucpu()) { s_e2.ps_src = NULL; s_e2.ps_bytes = 0; s_e2.has_last_ps = 0; return; }
    const u32 cap = (u32)(s_g.ubo.size - s_g.ps_off);
    if (bytes > cap) { bytes = cap; if (!(s_e2.warned & 4u)) { VK_LOG("engine: PS constants truncated\n"); s_e2.warned |= 4u; } }
    s_e2.ps_src = data;
    s_e2.ps_bytes = bytes;
    s_e2.has_last_ps = 0;
}
static VkSampler vk_eng_sampler(const rsx_be_sampler_desc* d);

static void vk_eng_bind_textures(void* user, const u32* textures,
                                 const rsx_be_sampler_desc* samplers, u32 mask)
{
    (void)user;
    u32 m = mask | s_e2.tex_mask;
    while (m) {
        const u32 u = (u32)__builtin_ctz(m);
        m &= m - 1u;
        const int on = (mask >> u) & 1u;
        s_e2.tex[u] = on ? textures[u] : 0;
        if (on && samplers) {
            if (!s_e2.cached_samp[u] || memcmp(&s_e2.samp[u], &samplers[u], sizeof samplers[u]) != 0) {
                s_e2.samp[u] = samplers[u];
                s_e2.cached_samp[u] = vk_eng_sampler(&s_e2.samp[u]);
            }
        }
    }
    s_e2.tex_mask = mask;
}
static void vk_eng_bind_vertex_textures(void* user, const u32* textures,
                                        const rsx_be_sampler_desc* samplers, u32 mask)
{
    (void)user; (void)textures; (void)samplers;
    if (mask && !(s_e2.warned & 8u)) { VK_LOG("engine: vertex textures not supported yet\n"); s_e2.warned |= 8u; }
}
static void vk_eng_set_viewport(void* user, float x, float y, float w, float h)
{
    (void)user;
    s_e2.vp[0] = x; s_e2.vp[1] = y; s_e2.vp[2] = w; s_e2.vp[3] = h; s_e2.have_vp = 1;
}
static void vk_eng_set_scissor(void* user, u32 x, u32 y, u32 w, u32 h)
{
    (void)user;
    s_e2.sc[0] = x; s_e2.sc[1] = y; s_e2.sc[2] = w; s_e2.sc[3] = h; s_e2.have_sc = 1;
}
static void vk_eng_set_stencil_ref(void* user, u32 ref) { (void)user; s_e2.stencil_ref = ref; }
static void vk_eng_set_blend_color(void* user, const float rgba[4])
{
    (void)user;
    memcpy(s_e2.blend_color, rgba, sizeof s_e2.blend_color);
}

/* Vulkan wants the bounds inside [0, 1] without VK_EXT_depth_range_unrestricted;
 * a NaN clamps to the open end so a garbage register cannot reject a draw. */
static float vk_depth_bound(float v, float open)
{
    if (!(v == v)) return open;
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static void vk_eng_set_depth_bounds(void* user, float min, float max)
{
    (void)user;
    s_e2.depth_bounds[0] = vk_depth_bound(min, 0.0f);
    s_e2.depth_bounds[1] = vk_depth_bound(max, 1.0f);
}

/* Polygon offset. glPolygonOffset's units are steps of the guest depth buffer,
 * 2^-16 for Z16 and 2^-24 for Z24S8. On the D32F targets a Vulkan unit is
 * 2^(e-23) for a primitive whose largest depth has exponent e: 2^-24 over
 * [0.5, 1), where nearly all of a perspective scene's depth sits, so Z24 units
 * carry over as they are and a Z16 unit is 256 of them. */
static void vk_eng_set_depth_bias(void* user, float slope, float units, u32 depth_bits)
{
    (void)user;
    s_e2.depth_bias[0] = depth_bits == 16u ? units * 256.0f : units;
    s_e2.depth_bias[1] = slope;
}

static VkFramebuffer vk_eng_framebuffer(VkRenderPass rp, const u32* rt, u32 n, VkImageView dview,
                                        u32 dkey, u32 w, u32 h)
{
    u32 key[RSX_BE_MAX_COLOR_TARGETS + 1] = { 0 };
    for (u32 i = 0; i < n; i++) key[i] = s_eobj[rt[i]].image_id;
    key[RSX_BE_MAX_COLOR_TARGETS] = dkey;
    for (u32 i = 0; i < s_e2.fb_count; i++)
        if (!memcmp(s_e2.fb[i].key, key, sizeof key)) return s_e2.fb[i].fb;
    if (s_e2.fb_count >= VK_ENG_FB_CACHE) vk_eng_drop_framebuffers();
    VkImageView views[2 * RSX_BE_MAX_COLOR_TARGETS + 1];
    const int multi = vk_ms_samples(s_eobj[rt[0]].fmt) > 1;
    for (u32 i = 0; i < n; i++) {
        views[i] = multi ? s_eobj[rt[i]].ms.view : s_eobj[rt[i]].im.view;
        if (multi) views[n + 1u + i] = s_eobj[rt[i]].im.view;
    }
    views[n] = dview;
    VkFramebufferCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                    .renderPass = rp, .attachmentCount = multi ? 2u * n + 1u : n + 1u, .pAttachments = views,
                                    .width = w, .height = h, .layers = 1 };
    VkFramebuffer fb = VK_NULL_HANDLE;
    if (pvkCreateFramebuffer(s_vk.device, &fci, NULL, &fb) != VK_SUCCESS) return VK_NULL_HANDLE;
    memcpy(s_e2.fb[s_e2.fb_count].key, key, sizeof key);
    s_e2.fb[s_e2.fb_count++].fb = fb;
    return fb;
}

/* Depth when the draw names no zeta: one scratch image, grown as needed and
 * cleared to the far plane when (re)created. Key 0xFFFFFFFF in the cache. */
static VkImageView vk_eng_scratch_depth(u32 w, u32 h, u32 samples)
{
    vk_image* const im = &s_e2.scratch[samples > 1].im;
    if (im->view && s_e2.scratch[samples > 1].w >= w && s_e2.scratch[samples > 1].h >= h)
        return im->view;
    vk_eng_drop_framebuffers();
    vk_destroy_image(im);
    if (vk_create_image_samples(im, s_vk.depth_format, w, h, 1, samples,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        s_vk.depth_aspect) || vk_begin())
        return VK_NULL_HANDLE;
    vk_img_transition(s_vk.cmd, im->img, s_vk.depth_aspect,
                      VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkClearDepthStencilValue far_plane = { 1.0f, 0 };
    VkImageSubresourceRange r = { s_vk.depth_aspect, 0, 1, 0, 1 };
    pvkCmdClearDepthStencilImage(s_vk.cmd, im->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &far_plane, 1, &r);
    vk_img_transition(s_vk.cmd, im->img, s_vk.depth_aspect,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    if (vk_submit_and_wait()) return VK_NULL_HANDLE;
    s_e2.scratch[samples > 1].w = w; s_e2.scratch[samples > 1].h = h;
    return im->view;
}

static int vk_eng_ensure_indices(VkDeviceSize bytes)
{
    if (s_e2.indices.buf && s_e2.indices.size >= bytes) return 0;
    VkDeviceSize size = s_e2.indices.size ? s_e2.indices.size : 64 * 1024;
    while (size < bytes) size *= 2;
    vk_destroy_buffer(&s_e2.indices);
    if (vk_create_host_buffer(&s_e2.indices, size, VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) return -1;
    if (!s_e2.indices.coherent)
        VK_LOG("index memory is host-visible non-coherent; writes will be flushed\n");
    return 0;
}

/* The samplers bound now were made for the old options. */
static void vk_eng_forget_samplers(void) { memset(s_e2.cached_samp, 0, sizeof s_e2.cached_samp); }

/* The anisotropy of one engine sampler: the forced value on filtered
 * textures, else what the title's own SET_TEXTURE_CONTROL0 asks for. */
static float vk_eng_aniso(const rsx_be_sampler_desc* d)
{
    if (!s_vk.aniso_ok) return 1.0f;
    if (s_vk.aniso_req >= 2) return vk_forced_aniso(d->min_linear || d->mag_linear);
    const float own = (float)d->max_aniso;
    return own < 2.0f ? 1.0f : own > s_vk.aniso_hw_max ? s_vk.aniso_hw_max : own;
}

/* rsx_be_sampler_desc is the registers decoded the D3D12 way; the wrap codes
 * stay the guest's 1..8, which vk_gcm_wrap already translates. */
static VkSampler vk_eng_sampler(const rsx_be_sampler_desc* d)
{
    const float aniso = vk_eng_aniso(d);
    u32 lo, hi;
    memcpy(&lo, &d->min_lod, 4); memcpy(&hi, &d->max_lod, 4);
    const u64 key = (u64)d->min_linear | ((u64)d->mag_linear << 1) | ((u64)d->mip_linear << 2)
                  | ((u64)d->mip_present << 3) | ((u64)(d->wrap_s & 0xF) << 4)
                  | ((u64)(d->wrap_t & 0xF) << 8) | ((u64)(d->wrap_r & 0xF) << 12)
                  | ((u64)(lo >> 16) << 16) | ((u64)(hi >> 16) << 32)
                  | ((u64)s_vk.quality << 50) | ((u64)(aniso + 0.5f) << 52);
    for (u32 i = 0; i < s_esamp_count; i++) if (s_esamp[i].key == key) return s_esamp[i].s;
    if (s_esamp_count >= VK_ENG_SAMP_CACHE) return s_vk.sampler;
    /* Shader quality: Low reads one mip level, half a level smaller; High and
     * Ultra blend the two nearest, a quarter and half a level larger. */
    VkSamplerMipmapMode mip = d->mip_linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    float bias = 0.0f;
    if (s_vk.quality == GFX_QUALITY_LOW) {
        mip = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        if (d->mip_present) bias = 0.5f;
    } else if (s_vk.quality >= GFX_QUALITY_HIGH && d->mip_present && (d->min_linear || d->mag_linear)) {
        mip = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        bias = s_vk.quality == GFX_QUALITY_ULTRA ? -0.5f : -0.25f;
    }
    float min_lod = d->min_lod, max_lod = d->mip_present ? d->max_lod : d->min_lod;
    if (max_lod < min_lod) max_lod = min_lod;
    VkSamplerCreateInfo sci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .anisotropyEnable = aniso >= 2.0f, .maxAnisotropy = aniso,
        .magFilter = d->mag_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .minFilter = d->min_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .mipmapMode = mip, .mipLodBias = bias,
        .addressModeU = vk_gcm_wrap(d->wrap_s), .addressModeV = vk_gcm_wrap(d->wrap_t),
        .addressModeW = vk_gcm_wrap(d->wrap_r),
        .minLod = min_lod, .maxLod = max_lod,
        .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK };
    VkSampler smp;
    if (pvkCreateSampler(s_vk.device, &sci, NULL, &smp) != VK_SUCCESS) return s_vk.sampler;
    s_esamp[s_esamp_count].key = key;
    s_esamp[s_esamp_count++].s = smp;
    return smp;
}

/* The view a bound engine handle samples through: an uploaded texture, a
 * colour target (bound directly when surface_view was not asked), or a view.
 * A unit gets a view of its own kind only -- a cube for a TextureCube unit, a
 * 2D one otherwise -- and NULL for anything else, which then samples the
 * dummy of the unit's kind. */
static VkImageView vk_eng_sample_view(u32 handle, int want_cube)
{
    if (!handle || handle >= VK_ENG_MAX_OBJ) return VK_NULL_HANDLE;
    const vk_eng_obj* o = &s_eobj[handle];
    if (o->kind != VK_ENG_TEXTURE && o->kind != VK_ENG_COLOR && o->kind != VK_ENG_VIEW)
        return VK_NULL_HANDLE;
    return ((int)o->cube == want_cube) ? o->im.view : VK_NULL_HANDLE;
}

/* What an engine draw samples on a unit with nothing bound: transparent
 * black (0,0,0,0), the Metal backend's placeholder, as a 1x1 2D texture and
 * a 1x1 cube, each made on first use. A material that reads a unit the title
 * never binds then adds nothing, as it does on Metal; the magenta "not bound"
 * colour it read before showed through as a pink cast. The fixed-function
 * path keeps its magenta s_vk.dummy. */
static const u8 s_eng_unbound_texel[4] = { 0x00, 0x00, 0x00, 0x00 };
static VkImageView vk_eng_dummy_cube_view(void)
{
    if (!vk_eng_get(s_e2.dummy_cube, VK_ENG_TEXTURE)) {
        s_e2.dummy_cube = vk_eng_texture_create(NULL, RSX_BE_FMT_R8G8B8A8, 1, 1, 1, 6,
                                                0xAAE4u, 0x85u);
        if (!s_e2.dummy_cube) return VK_NULL_HANDLE;
        for (u32 f = 0; f < 6; f++)
            vk_eng_texture_upload(NULL, s_e2.dummy_cube, f, 0, 1, 1, s_eng_unbound_texel, 4, 1);
    }
    return s_eobj[s_e2.dummy_cube].im.view;
}
static VkImageView vk_eng_dummy_2d_view(void)
{
    if (!vk_eng_get(s_e2.dummy_2d, VK_ENG_TEXTURE)) {
        s_e2.dummy_2d = vk_eng_texture_create(NULL, RSX_BE_FMT_R8G8B8A8, 1, 1, 1, 1,
                                              0xAAE4u, 0x85u);
        if (!s_e2.dummy_2d) return VK_NULL_HANDLE;
        vk_eng_texture_upload(NULL, s_e2.dummy_2d, 0, 0, 1, 1, s_eng_unbound_texel, 4, 1);
    }
    return s_eobj[s_e2.dummy_2d].im.view;
}

/* ---------------------------------------------------------------------------
 * Draw batching (VK_DRAW_BATCH=1)
 *
 * Every vk_eng_draw used to submit its own command buffer and wait on a
 * fence, because the vertex, index and uniform buffers and the descriptor set
 * are single objects rewritten per draw. In God of War: Ascension's first level
 * that was 54,759 draws in 20 s at ~168 us each: the FIFO walker spent 46% of
 * its time blocked on the GPU, the RSX ring drained one draw at a time and the
 * SPU geometry jobs waited for ring space. Batched, a draw takes slices of
 * three ring buffers and a descriptor set from a pool, records into the open
 * command buffer, and only s_eb_pending grows. vk_eng_flush() submits, waits
 * once, and resets the rings and the pool; vk_begin, every object destroy, the
 * present and the engine's own submit point call it first, so all other work
 * keeps seeing everything before it complete. Between batched draws a full
 * memory barrier keeps render-to-texture ordering without tracking.
 * VK_DRAW_BATCH_MAX (default 512) caps the draws per submission.
 * -------------------------------------------------------------------------*/
#ifdef __ANDROID__
#define VK_EB_VB_BYTES   (16u << 20)
#define VK_EB_IB_BYTES   (8u  << 20)
#define VK_EB_UB_BYTES   (16u << 20)
#define VK_EB_SB_BYTES   (32u << 20)   /* texture upload staging */
#else
#define VK_EB_VB_BYTES   (64u << 20)
#define VK_EB_IB_BYTES   (16u << 20)
#define VK_EB_UB_BYTES   (32u << 20)
#define VK_EB_SB_BYTES   (64u << 20)   /* texture upload staging */
#endif
#define VK_EB_MAX_SETS   1024u

static struct {
    int              on;            /* -1 undecided, 0 off, 1 on */
    u32              max_draws;
    vk_buffer        vb, ib, ub, sb;
    VkDeviceSize     vb_head, ib_head, ub_head, sb_head, ub_align, atom_size;
    VkDescriptorPool pool;
    u32              sets;
    unsigned long long draws, flushes, rp_begins;
    unsigned long long ub_bytes_copied, vb_bytes_copied, cached_draws, uncached_draws;
    int              rp_coalesce;   /* -1 undecided, 0 off, 1 on */
    int              rp_open;
    int              open_rp_depth_discard;
    VkRenderPass     open_rp;
    VkFramebuffer    open_fb;
    VkPipeline       bound_pipe;
    u32              open_rt[RSX_BE_MAX_COLOR_TARGETS], open_nrt;
    VkDeviceSize     last_uvs, last_ups;
    u32              last_vsb, last_psb;
} s_eb = { .on = -1, .rp_coalesce = -1 };

#ifdef __ANDROID__
extern void ps3_android_tune(int what, int on);
#endif
extern int cellGcm_flip_early, cellGcm_present_when_ready;       /* cellGcmSys.c */
static int s_tune[3];                 /* PS3RECOMP_VK_AB=FAST_CORE, FRAME_PRIO, AUDIO_SLOW */
static int s_probe_on = 1;           /* PS3RECOMP_VK_AB=PROBE: probe bits 64 and 128 in alternate seconds */

/* A switch that is on unless the environment says 0. */
static void vk_ab_present(void)
{
    if (s_ab.on == 0) return;
    if (s_ab.on < 0) {
        const char* e = getenv("PS3RECOMP_VK_AB");
        s_ab.sw = !e ? NULL : !strcmp(e, "COPY_SWAP") ? &s_swap_switch : !strcmp(e, "DEAD_PASS") ? &s_dead_switch : !strcmp(e, "COVER") ? &s_cover_switch
                : !strcmp(e, "OPAQUE") ? &s_opaque_switch
                : !strcmp(e, "CULL") ? &rsx_draw_engine_cull
                : !strcmp(e, "EARLY_SAMPLE") ? &s_early_sample
                : !strcmp(e, "TEXHASH") ? &rsx_draw_engine_texhash_cadence
                : !strcmp(e, "FLIP_EARLY") ? &cellGcm_flip_early
                : !strcmp(e, "PACE") ? &cellGcm_present_when_ready
                : !strcmp(e, "FAST_CORE") ? &s_tune[0]
                : !strcmp(e, "FRAME_PRIO") ? &s_tune[1] : !strcmp(e, "AUDIO_SLOW") ? &s_tune[2]
                : !strcmp(e, "ASYNC_SUBMIT") ? &s_ap_submits
                : !strcmp(e, "PROBE") ? &s_probe_on : NULL;
        s_ab.on = s_ab.sw != NULL;
        if (!s_ab.on) return;
        *s_ab.sw = 0;
    }
    const double now = vk_now_seconds();
    if (s_ab.at >= 8u) { s_ab.s[*s_ab.sw != 0] += now - s_ab.last; s_ab.n[*s_ab.sw != 0]++; }   /* frames in flight settle first */
    s_ab.last = now;
    static u32 every;                   /* PS3RECOMP_VK_AB_FRAMES: presents per half */
    if (!every) { const char* e = getenv("PS3RECOMP_VK_AB_FRAMES"); every = e && atoi(e) > 12 ? (u32)atoi(e) : 60u; }
    if (++s_ab.at < every) return;
    s_ab.at = 0;
    if (*s_ab.sw) {
        fprintf(stderr, "[ab] flip=%u off n=%u ms=%.2f gpu=%.2f | on n=%u ms=%.2f gpu=%.2f\n", (u32)s_vk.presented,
                s_ab.n[0], s_ab.s[0] * 1e3 / s_ab.n[0], s_ab.gpu[0] / s_ab.n[0],
                s_ab.n[1], s_ab.s[1] * 1e3 / s_ab.n[1], s_ab.gpu[1] / s_ab.n[1]);
        memset(s_ab.s, 0, sizeof s_ab.s); memset(s_ab.gpu, 0, sizeof s_ab.gpu); memset(s_ab.n, 0, sizeof s_ab.n);
    }
    *s_ab.sw = !*s_ab.sw;
#ifdef __ANDROID__
    if (s_ab.sw == &s_tune[0]) ps3_android_tune(0, s_tune[0]);
    if (s_ab.sw == &s_tune[1]) ps3_android_tune(1, s_tune[1]);
    if (s_ab.sw == &s_tune[2]) ps3_android_tune(2, s_tune[2]);
#endif
}

static int vk_switch_on(const char* name, int* cached)
{
    if (*cached < 0) { const char* e = getenv(name); *cached = !(e && *e == '0'); }
    return *cached;
}

static void vk_eb_end_rp_why(u32 why)
{
    if (!s_eb.rp_open) return;
    if (why < RP_END_COUNT) s_eb_rp_end[why]++;
    const int held = s_dead.open;
    if (held) {
        s_dead.open = 0;
        s_dead.active = 1;
        if (pvkEndCommandBuffer(s_dead.cb) != VK_SUCCESS) VK_LOG("dead pass: recording failed\n");
    } else {
        pvkCmdEndRenderPass(s_vk.cmd);
        vk_ptm_end(s_vk.cmd);
    }
    /* Leaving a target for another one: make it readable now. The next pass
     * often samples it part way through, and a layout change cannot happen
     * inside a pass: that pass was then split, and a tiled GPU stored and
     * reloaded its whole colour and depth for it. A clear also ends the pass
     * here: a frame that starts the next target with one never reaches FB. */
    if (!held && (why == RP_END_FB || why == RP_END_CLRC || why == RP_END_CLRD) && vk_switch_on("PS3RECOMP_VK_EARLY_SAMPLE", &s_early_sample))
        for (u32 i = 0; i < s_eb.open_nrt; i++)
            vk_eng_transition(s_vk.cmd, &s_eobj[s_eb.open_rt[i]], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    s_eb.rp_open = 0;
    s_eb.open_rp_depth_discard = 0;
    s_eb.open_rp = VK_NULL_HANDLE;
    s_eb.open_fb = VK_NULL_HANDLE;
    s_eb.bound_pipe = VK_NULL_HANDLE;
    s_eb.open_nrt = 0;
}

static void vk_eb_end_rp(void)
{
    vk_eb_end_rp_why(RP_END_FL);
}

static int vk_eb_rp_coalesce_on(void)
{
    if (s_eb.rp_coalesce >= 0) return s_eb.rp_coalesce;
    const char* e = getenv("VK_RP_COALESCE");
    s_eb.rp_coalesce = (e && *e == '0') ? 0 : 1;
    VK_LOG("draw batching: render-pass coalescing %s\n", s_eb.rp_coalesce ? "on" : "off");
    return s_eb.rp_coalesce;
}

static int vk_eb_needs_tex_transition(void)
{
    u32 m = s_e2.tex_mask;
    while (m) {
        const u32 u = (u32)__builtin_ctz(m);
        m &= m - 1u;
        const u32 hd = s_e2.tex[u];
        if (!hd || hd >= VK_ENG_MAX_OBJ) continue;
        vk_eng_obj* o = &s_eobj[hd];
        vk_eng_obj* t = (o->kind == VK_ENG_VIEW && o->surface < VK_ENG_MAX_OBJ) ? &s_eobj[o->surface]
                      : (o->kind == VK_ENG_COLOR) ? o : NULL;
        if (t) t->was_read = 1;
        if (t && (t->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL || t->pending_clear ||
                  (s_swap.active && t == &s_eobj[s_swap.s])))
            return 1;
    }
    return 0;
}

static void vk_eb_transition_sampled_rts(void)
{
    u32 m = s_e2.tex_mask;
    while (m) {
        const u32 u = (u32)__builtin_ctz(m);
        m &= m - 1u;
        const u32 hd = s_e2.tex[u];
        if (!hd || hd >= VK_ENG_MAX_OBJ) continue;
        vk_eng_obj* o = &s_eobj[hd];
        vk_eng_obj* t = (o->kind == VK_ENG_VIEW && o->surface < VK_ENG_MAX_OBJ) ? &s_eobj[o->surface]
                      : (o->kind == VK_ENG_COLOR) ? o : NULL;
        if (!t) continue;
        t->was_read = 1;
        if (t->pending_clear) vk_eng_flush_pending_clear(t);
        vk_eng_transition(s_vk.cmd, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
}

static int vk_eb_samples_open_rt(void)
{
    u32 m = s_e2.tex_mask;
    while (m) {
        const u32 u = (u32)__builtin_ctz(m);
        m &= m - 1u;
        const u32 hd = s_e2.tex[u];
        if (!hd || hd >= VK_ENG_MAX_OBJ) continue;
        const vk_eng_obj* o = &s_eobj[hd];
        const u32 surf = (o->kind == VK_ENG_VIEW) ? o->surface
                       : (o->kind == VK_ENG_COLOR) ? hd : 0u;
        if (!surf) continue;
        for (u32 i = 0; i < s_eb.open_nrt; i++)
            if (s_eb.open_rt[i] == surf) return 1;
    }
    return 0;
}

static int vk_eb_on(void)
{
    if (s_eb.on >= 0) return s_eb.on;
    /* Default ON: Sonic 4 Episode I Splash Hill measured ~8185 submit+wait/s
     * without batching (drain ~11 ms, ~47 FPS) vs ~60 submits/s with it
     * (drain ~2.5 ms, ~58 FPS). VK_DRAW_BATCH=0 restores the old path. */
    const char* e = getenv("VK_DRAW_BATCH");
    s_eb.on = 0;
    if (!s_g.on) return 0;
    if (e && *e == '0') return 0; /* unset or 1 (or any other value) keeps the default on */
    const char* m = getenv("VK_DRAW_BATCH_MAX");
    s_eb.max_draws = m && atoi(m) > 0 ? (u32)atoi(m) : 512u;
    if (s_eb.max_draws > VK_EB_MAX_SETS) s_eb.max_draws = VK_EB_MAX_SETS;
    VkPhysicalDeviceProperties p;
    pvkGetPhysicalDeviceProperties(s_vk.phys, &p);
    s_eb.ub_align = p.limits.minUniformBufferOffsetAlignment ? p.limits.minUniformBufferOffsetAlignment : 256;
    s_eb.atom_size = p.limits.nonCoherentAtomSize ? p.limits.nonCoherentAtomSize : 64u;
    VkDescriptorPoolSize ps[3] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * VK_EB_MAX_SETS },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, RSX_MAX_TEXTURES * VK_EB_MAX_SETS },
        { VK_DESCRIPTOR_TYPE_SAMPLER, RSX_MAX_TEXTURES * VK_EB_MAX_SETS },
    };
    VkDescriptorPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                       .maxSets = VK_EB_MAX_SETS, .poolSizeCount = 3, .pPoolSizes = ps };
    if (vk_create_ring_buffer(&s_eb.vb, VK_EB_VB_BYTES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        vk_create_ring_buffer(&s_eb.ib, VK_EB_IB_BYTES, VK_BUFFER_USAGE_INDEX_BUFFER_BIT) ||
        vk_create_ring_buffer(&s_eb.ub, VK_EB_UB_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT) ||
        vk_create_ring_buffer(&s_eb.sb, VK_EB_SB_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
        pvkCreateDescriptorPool(s_vk.device, &pci, NULL, &s_eb.pool) != VK_SUCCESS) {
        VK_LOG("draw batching: no host-visible ring memory, staying off\n");
        return 0;
    }
    VK_LOG("draw batching: rings coherent=(%d,%d,%d,%d) atom=%llu\n",
           s_eb.vb.coherent, s_eb.ib.coherent, s_eb.ub.coherent, s_eb.sb.coherent,
           (unsigned long long)s_eb.atom_size);
    /* Slot 0 shares the primary command buffer / fence and these rings. */
    s_slot[0].cmd = s_vk.cmd;
    s_slot[0].fence = s_vk.fence;
    s_slot[0].vb = s_eb.vb; s_slot[0].ib = s_eb.ib; s_slot[0].ub = s_eb.ub; s_slot[0].sb = s_eb.sb;
    s_slot[0].pool = s_eb.pool;
    s_slot[0].ready = 1; s_slot[0].inflight = 0;
    s_cur = 0;
    VK_LOG("draw batching: on (up to %u draws per submission)\n", s_eb.max_draws);
    s_eb.on = 1;
    return 1;
}

/* The rings and the pool live until the engine shuts down; a later vk_eb_on
 * decides again. Also frees what a failed vk_eb_on had already created. */
static void vk_eb_release(void)
{
    if (s_eb_pending) vk_eng_flush();
    vk_slots_wait_all();
    /* Slots 1..N-1 own their own cmd/fence/rings; slot 0 aliases the primary
     * objects and s_eb's rings — restore s_eb to slot 0 before freeing. */
    if (s_slot[0].ready) {
        s_vk.cmd = s_slot[0].cmd; s_vk.fence = s_slot[0].fence;
        s_eb.vb = s_slot[0].vb; s_eb.ib = s_slot[0].ib;
        s_eb.ub = s_slot[0].ub; s_eb.sb = s_slot[0].sb;
        s_eb.pool = s_slot[0].pool;
    }
    for (int i = 1; i < VK_DRAW_SLOTS; i++) {
        if (!s_slot[i].ready) continue;
        /* Command buffers are freed with the pool; only the fence is owned here. */
        if (s_slot[i].fence) pvkDestroyFence(s_vk.device, s_slot[i].fence, NULL);
        if (s_slot[i].done) pvkDestroySemaphore(s_vk.device, s_slot[i].done, NULL);
        vk_destroy_buffer(&s_slot[i].vb);
        vk_destroy_buffer(&s_slot[i].ib);
        vk_destroy_buffer(&s_slot[i].ub);
        vk_destroy_buffer(&s_slot[i].sb);
        if (s_slot[i].pool) pvkDestroyDescriptorPool(s_vk.device, s_slot[i].pool, NULL);
    }
    if (s_slot[0].done) pvkDestroySemaphore(s_vk.device, s_slot[0].done, NULL);
    memset(s_slot, 0, sizeof s_slot);
    if (s_dead.spare.view) pvkDestroyImageView(s_vk.device, s_dead.spare.view, NULL);
    if (s_dead.spare.img) pvkDestroyImage(s_vk.device, s_dead.spare.img, NULL);
    if (s_dead.spare.mem) pvkFreeMemory(s_vk.device, s_dead.spare.mem, NULL);
    memset(&s_dead, 0, sizeof s_dead);   /* its command buffer goes with the pool */
    vk_destroy_buffer(&s_eb.vb);
    vk_destroy_buffer(&s_eb.ib);
    vk_destroy_buffer(&s_eb.ub);
    vk_destroy_buffer(&s_eb.sb);
    if (s_eb.pool) pvkDestroyDescriptorPool(s_vk.device, s_eb.pool, NULL);
    memset(&s_eb, 0, sizeof s_eb);
    s_eb.on = -1;
    s_eb.rp_coalesce = -1;
    s_cur = 0;
}

static int vk_eb_active(void) { return s_eb.on == 1; }
static u32 vk_eb_max(void) { return s_eb.max_draws; }
static void vk_eb_recorded(void) { if (++s_eb_pending >= s_eb.max_draws) vk_eng_flush(); }

static VkDeviceSize vk_eb_take(VkDeviceSize* head, VkDeviceSize cap, VkDeviceSize bytes, VkDeviceSize align);

/* A texture upload as one more batched operation: rows staged in the ring, the
 * copy recorded behind a full memory barrier (earlier draws of the batch may
 * still sample the old texels) and followed by one on the image (later draws
 * sample the new ones). Each used to allocate a host buffer and wait on its own
 * submission, ~3000 times in 20 s of God of War: Ascension's first level. */
static int vk_eb_upload(VkImage img, VkBufferImageCopy* region, const void* src, size_t tight,
                        u32 rows, u32 row_bytes)
{
    if (!vk_eb_active()) return -2;
    const VkDeviceSize bytes = (VkDeviceSize)tight * rows;
    if (!bytes || bytes > VK_EB_SB_BYTES) return -2;
    VkDeviceSize off = vk_eb_take(&s_eb.sb_head, VK_EB_SB_BYTES, bytes, 16u);
    if (off == (VkDeviceSize)-1) {
        vk_eng_flush();
        off = vk_eb_take(&s_eb.sb_head, VK_EB_SB_BYTES, bytes, 16u);
        if (off == (VkDeviceSize)-1) return -2;
    }
    for (u32 y = 0; y < rows; y++)
        memcpy((u8*)s_eb.sb.ptr + off + (size_t)y * tight, (const u8*)src + (size_t)y * row_bytes, tight);
    if (s_eb_pending) vk_eb_end_rp();
    if (!s_eb_pending && vk_begin()) return -1;
    vk_cmd_after_everything(s_vk.cmd);
    region->bufferOffset = off;
    {
        vk_eng_obj* o = vk_eng_obj_from_img(img);
        if (o) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        pvkCmdCopyBufferToImage(s_vk.cmd, s_eb.sb.buf, img,
                                o ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL,
                                1, region);
        if (o) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        else vk_barrier_image(img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    }
    if (++s_eb_pending >= s_eb.max_draws) vk_eng_flush();
    return 0;
}

static int vk_eb_upload_tex(VkImage img, VkBufferImageCopy* region, const void* src,
                            size_t tight, u32 rows, u32 row_bytes)
{
    if (!vk_eb_active()) return -2;
    const VkDeviceSize bytes = (VkDeviceSize)tight * rows;
    if (!bytes || bytes > VK_EB_SB_BYTES) return -2;
    VkDeviceSize off = vk_eb_take(&s_eb.sb_head, VK_EB_SB_BYTES, bytes, 16u);
    if (off == (VkDeviceSize)-1) {
        vk_eng_flush();
        off = vk_eb_take(&s_eb.sb_head, VK_EB_SB_BYTES, bytes, 16u);
        if (off == (VkDeviceSize)-1) return -2;
    }
    if (!src) s_bc_up.all = vk_bc_decode(s_bc_up.mode, s_bc_up.w, s_bc_up.h, s_bc_up.src, s_bc_up.row_bytes, (u8*)s_eb.sb.ptr + off);
    else for (u32 y = 0; y < rows; y++)
        memcpy((u8*)s_eb.sb.ptr + off + (size_t)y * tight, (const u8*)src + (size_t)y * row_bytes, tight);
    if (s_eb_pending) vk_eb_end_rp_why(RP_END_UPL);
    if (!s_eb_pending && vk_begin()) return -1;
    {
        vk_eng_obj* o = vk_eng_obj_from_img(img);
        if (o) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        else vk_barrier_tex(img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        region->bufferOffset = off;
        pvkCmdCopyBufferToImage(s_vk.cmd, s_eb.sb.buf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, region);
        if (o) vk_eng_transition(s_vk.cmd, o, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        else vk_barrier_tex(img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }
    if (++s_eb_pending >= s_eb.max_draws) vk_eng_flush();
    return 0;
}

/* Ensure all async recording slots exist (command buffer, fence, rings, pool).
 * Returns 0 on success. On failure async stays off for this process. */
static int vk_slot_ensure_other(void)
{
    int created = 0;
    for (int o = 1; o < VK_DRAW_SLOTS; o++) {
        if (s_slot[o].ready) continue;
        VkCommandBufferAllocateInfo cai = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = s_vk.pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        VkDescriptorPoolSize ps[3] = {
            { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * VK_EB_MAX_SETS },
            { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, RSX_MAX_TEXTURES * VK_EB_MAX_SETS },
            { VK_DESCRIPTOR_TYPE_SAMPLER, RSX_MAX_TEXTURES * VK_EB_MAX_SETS },
        };
        VkDescriptorPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                           .maxSets = VK_EB_MAX_SETS, .poolSizeCount = 3, .pPoolSizes = ps };
        if (pvkAllocateCommandBuffers(s_vk.device, &cai, &s_slot[o].cmd) != VK_SUCCESS ||
            pvkCreateFence(s_vk.device, &fci, NULL, &s_slot[o].fence) != VK_SUCCESS ||
            vk_create_ring_buffer(&s_slot[o].vb, VK_EB_VB_BYTES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
            vk_create_ring_buffer(&s_slot[o].ib, VK_EB_IB_BYTES, VK_BUFFER_USAGE_INDEX_BUFFER_BIT) ||
            vk_create_ring_buffer(&s_slot[o].ub, VK_EB_UB_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT) ||
            vk_create_ring_buffer(&s_slot[o].sb, VK_EB_SB_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
            pvkCreateDescriptorPool(s_vk.device, &pci, NULL, &s_slot[o].pool) != VK_SUCCESS) {
            VK_LOG("draw batching: slot %d allocation failed; keeping submit+wait\n", o);
            return -1;
        }
        s_slot[o].ready = 1;
        s_slot[o].inflight = 0;
        created = 1;
    }
    if (created)
        VK_LOG("draw batching: async %d-slot submit on (RSX_VK_SYNC=1 restores wait)\n", VK_DRAW_SLOTS);
    return 0;
}

/* Submit the open batch without waiting; record the next into the next slot.
 * Falls back to submit+wait when RSX_VK_SYNC=1 or the extra slots are unavailable. */
static int vk_submit_async(void)
{
    static int no_slots;
    if (!s_vk.gpu_sync && !no_slots && vk_slot_ensure_other() != 0) no_slots = 1;
    const int sync = s_vk.gpu_sync || no_slots;
    if (sync || !s_slot[0].ready) return vk_submit_and_wait();

    const int o = (s_cur + 1) % VK_DRAW_SLOTS;
    vk_gt_end(s_vk.cmd, VK_GT_DRAW + (u32)s_cur);
    VK_CHECK(pvkEndCommandBuffer(s_vk.cmd), "vkEndCommandBuffer");
    if (!s_slot[s_cur].done) {
        VkSemaphoreCreateInfo semi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        if (pvkCreateSemaphore(s_vk.device, &semi, NULL, &s_slot[s_cur].done) != VK_SUCCESS)
            s_slot[s_cur].done = VK_NULL_HANDLE;
    }
    /* Binary semaphores must be unsignaled before re-signal: if this slot's
     * previous submit was not yet consumed by present, wait it here. */
    VkSemaphore wait_sem = VK_NULL_HANDLE;
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    u32 nwait = 0;
    if (s_slot[s_cur].done_armed && s_slot[s_cur].done) {
        wait_sem = s_slot[s_cur].done;
        nwait = 1;
        s_slot[s_cur].done_armed = 0;
    }
    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = nwait,
        .pWaitSemaphores = nwait ? &wait_sem : NULL,
        .pWaitDstStageMask = nwait ? &wait_stage : NULL,
        .commandBufferCount = 1, .pCommandBuffers = &s_vk.cmd,
        .signalSemaphoreCount = s_slot[s_cur].done ? 1u : 0u,
        .pSignalSemaphores = s_slot[s_cur].done ? &s_slot[s_cur].done : NULL,
    };
    VK_CHECK(pvkResetFences(s_vk.device, 1, &s_vk.fence), "vkResetFences");
    const double t0 = s_vk.fps_on ? vk_now_seconds() : 0.0;
    VK_CHECK(vk_queue_submit_later(&si, s_vk.fence), "vkQueueSubmit");
    if (s_vk.fps_on) { s_sync_n++; s_sync_submit_s += vk_now_seconds() - t0; }
    if (s_slot[s_cur].done) s_slot[s_cur].done_armed = 1;
    s_ser.slot[s_cur] = s_ser.next++;

    if (!s_slot[s_cur].cmd) {
        s_slot[s_cur].cmd = s_vk.cmd;
        s_slot[s_cur].fence = s_vk.fence;
    }
    /* Keep the just-submitted slot's rings alive until its fence signals. */
    s_slot[s_cur].vb = s_eb.vb; s_slot[s_cur].ib = s_eb.ib;
    s_slot[s_cur].ub = s_eb.ub; s_slot[s_cur].sb = s_eb.sb;
    s_slot[s_cur].pool = s_eb.pool;
    s_slot[s_cur].inflight = 1;

    if (s_dead.hot && s_dead.slot == o) {   /* its rings also served a later submission */
        vk_slots_wait_all();
        vk_present_wait_gpu();
        s_dead.hot = 0;
    }
    if (s_slot[o].inflight) {
        const double tw = s_vk.fps_on ? vk_now_seconds() : 0.0;
        VK_HITCH(HT_FENCE, vk_wait_fence(&s_slot[o].fence));
        if (s_vk.fps_on) { s_sync_n++; s_sync_wait_s += vk_now_seconds() - tw; }
        s_slot[o].inflight = 0;
        vk_gt_collect(VK_GT_DRAW + (u32)o); vk_ptm_collect((u32)o);
        if (s_ser.slot[o] > s_ser.done) s_ser.done = s_ser.slot[o];
    }

    s_cur = o;
    s_vk.cmd = s_slot[o].cmd;
    s_vk.fence = s_slot[o].fence;
    s_eb.vb = s_slot[o].vb; s_eb.ib = s_slot[o].ib;
    s_eb.ub = s_slot[o].ub; s_eb.sb = s_slot[o].sb;
    s_eb.pool = s_slot[o].pool;
    return 0;
}

static void vk_eb_flush_mapped(void)
{
    VkMappedMemoryRange ranges[4];
    u32 nr = 0;
    const VkDeviceSize atom = s_eb.atom_size ? s_eb.atom_size : 64u;
    const struct { vk_buffer* b; VkDeviceSize head; } list[4] = {
        { &s_eb.vb, s_eb.vb_head },
        { &s_eb.ib, s_eb.ib_head },
        { &s_eb.ub, s_eb.ub_head },
        { &s_eb.sb, s_eb.sb_head },
    };
    for (u32 i = 0; i < 4; i++) {
        if (list[i].b->coherent || !list[i].head || !list[i].b->mem) continue;
        VkDeviceSize sz = (list[i].head + atom - 1u) / atom * atom;
        if (sz > list[i].b->size) sz = VK_WHOLE_SIZE;
        ranges[nr++] = (VkMappedMemoryRange){
            .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory = list[i].b->mem,
            .offset = 0,
            .size = sz,
        };
    }
    if (nr && pvkFlushMappedMemoryRanges) pvkFlushMappedMemoryRanges(s_vk.device, nr, ranges);
    else if (nr) {
        static int warned;
        if (!warned) { VK_LOG("draw batching: non-coherent rings need vkFlushMappedMemoryRanges\n"); warned = 1; }
    }
}

static void vk_eng_flush(void)
{
    if (!s_eb_pending) return;
    vk_eb_end_rp();
    if (s_dead.active && (s_cur + 1) % VK_DRAW_SLOTS == s_dead.slot) vk_dead_run(s_vk.cmd, 3);
    vk_eb_flush_mapped();
    s_eb_pending = 0;               /* first: the submit below must not re-enter */
    /* Default async (Vekta two-frames-in-flight). RSX_VK_SYNC=1 waits each batch. */
    (void)vk_submit_async();
    s_eb.vb_head = s_eb.ib_head = s_eb.ub_head = s_eb.sb_head = 0;
    s_e2.has_last_vs = s_e2.has_last_ps = 0;
    if (s_eb.sets) { pvkResetDescriptorPool(s_vk.device, s_eb.pool, 0); s_eb.sets = 0; }
    if ((++s_eb.flushes & 0x3FFFu) == 0)
        VK_LOG("draw batching: %llu draws in %llu submissions\n", s_eb.draws, s_eb.flushes);
}

/* Something the held pass refers to is about to be destroyed: run it now and
 * wait until the GPU is done with it. Not for use while recording unbatched. */
static void vk_swap_settle(void)
{
    if (!s_swap.active) return;
    if (s_eb_pending) vk_eb_end_rp();
    else if (vk_begin()) { s_swap.active = 0; return; }
    vk_swap_copy(s_vk.cmd);
    s_eb_pending++;
    vk_eng_flush();
}
static void vk_dead_settle(void)
{
    if (s_dead.open) vk_eb_end_rp();
    if (s_dead.active) {
        if (s_eb_pending) vk_eb_end_rp();
        else if (vk_begin()) return;
        vk_dead_run(s_vk.cmd, 4);
        s_eb_pending++;
        vk_eng_flush();
    }
    if (s_dead.hot) {
        if (s_eb_pending) vk_eng_flush();
        vk_slots_wait_all();
        vk_present_wait_gpu();
        s_dead.hot = 0;
    }
}

static VkDeviceSize vk_eb_take(VkDeviceSize* head, VkDeviceSize cap, VkDeviceSize bytes, VkDeviceSize align)
{
    const VkDeviceSize at = (*head + align - 1u) / align * align;
    if (at + bytes > cap) return (VkDeviceSize)-1;
    *head = at + bytes;
    return at;
}

static VkDescriptorSet vk_eng_write_descriptors_to(const vk_eng_pipe* P, VkDescriptorSet set,
                                                   VkBuffer ubo, VkDeviceSize vs_off, VkDeviceSize ps_off);

/* Fill the set the bound pipeline uses: the shared one (sixteen textures in
 * one binding), or for a pipeline with cube units the split one (one binding
 * per unit). Returns the set, or VK_NULL_HANDLE. */
static VkDescriptorSet vk_eng_write_descriptors(const vk_eng_pipe* P)
{
    const VkDescriptorSet set = P->cube_mask ? s_e2.split_set : s_g.set;
    return vk_eng_write_descriptors_to(P, set, s_g.ubo.buf, 0, s_g.ps_off);
}

static VkDescriptorSet vk_eng_write_descriptors_to(const vk_eng_pipe* P, VkDescriptorSet set,
                                                   VkBuffer ubo, VkDeviceSize vs_off, VkDeviceSize ps_off)
{
    const int split = P->cube_mask != 0;
    if (!set) return VK_NULL_HANDLE;
    const VkImageView dummy_cube = split ? vk_eng_dummy_cube_view() : VK_NULL_HANDLE;
    if (split && !dummy_cube) return VK_NULL_HANDLE;
    const VkImageView dummy_2d = vk_eng_dummy_2d_view();
    if (!dummy_2d) return VK_NULL_HANDLE;
    VkDescriptorBufferInfo bi[2] = {
        { ubo, vs_off, s_e2.vs_bytes ? s_e2.vs_bytes : 16u },
        { ubo, ps_off, s_e2.ps_bytes ? s_e2.ps_bytes : 16u },
    };
    VkDescriptorImageInfo ii[RSX_MAX_TEXTURES], si[RSX_MAX_TEXTURES];
    if (!split) {
        static VkImageView s_def_view = VK_NULL_HANDLE;
        static VkSampler   s_def_smp  = VK_NULL_HANDLE;
        static VkDescriptorImageInfo s_def_ii[RSX_MAX_TEXTURES], s_def_si[RSX_MAX_TEXTURES];
        if (s_def_view != dummy_2d || s_def_smp != s_vk.sampler) {
            s_def_view = dummy_2d; s_def_smp = s_vk.sampler;
            for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
                s_def_ii[u] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, dummy_2d,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
                s_def_si[u] = (VkDescriptorImageInfo){ s_vk.sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
            }
        }
        memcpy(ii, s_def_ii, sizeof ii);
        memcpy(si, s_def_si, sizeof si);
        u32 m = s_e2.tex_mask;
        while (m) {
            const u32 u = (u32)__builtin_ctz(m);
            m &= m - 1u;
            const u32 thd = s_e2.tex[u];
            VkImageView v = (vk_probe() & 2u) ? VK_NULL_HANDLE : vk_eng_sample_view(thd, 0);
            if (v) {
                const VkImageLayout tlay = (thd && thd < VK_ENG_MAX_OBJ &&
                                            (s_eobj[thd].kind == VK_ENG_TEXTURE ||
                                             s_eobj[thd].kind == VK_ENG_COLOR ||
                                             s_eobj[thd].kind == VK_ENG_VIEW))
                                           ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL;
                ii[u].imageView = v;
                ii[u].imageLayout = tlay;
                si[u].sampler = s_e2.cached_samp[u] ? s_e2.cached_samp[u] : vk_eng_sampler(&s_e2.samp[u]);
            }
        }
    } else {
        for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
            const int cube = (P->cube_mask >> u) & 1u;
            VkImageView v = ((s_e2.tex_mask >> u) & 1u) ? vk_eng_sample_view(s_e2.tex[u], cube)
                                                         : VK_NULL_HANDLE;
            VkSampler smp = v ? (s_e2.cached_samp[u] ? s_e2.cached_samp[u] : vk_eng_sampler(&s_e2.samp[u]))
                              : s_vk.sampler;
            const u32 thd = ((s_e2.tex_mask >> u) & 1u) ? s_e2.tex[u] : 0u;
            const VkImageLayout tlay = (thd && thd < VK_ENG_MAX_OBJ &&
                                        (s_eobj[thd].kind == VK_ENG_TEXTURE ||
                                         s_eobj[thd].kind == VK_ENG_COLOR ||
                                         s_eobj[thd].kind == VK_ENG_VIEW))
                                       ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                       : (v ? VK_IMAGE_LAYOUT_GENERAL
                                            : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            ii[u] = (VkDescriptorImageInfo){ VK_NULL_HANDLE,
                                             v ? v : (cube ? dummy_cube : dummy_2d),
                                             tlay };
            si[u] = (VkDescriptorImageInfo){ smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
        }
    }
    VkWriteDescriptorSet w[3 + RSX_MAX_TEXTURES];
    u32 n = 0;
    w[n++] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set,
          .dstBinding = RSX_SPIRV_VPCONST_BINDING, .descriptorCount = 1,
          .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi[0] };
    w[n++] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set,
          .dstBinding = RSX_SPIRV_PSCONST_BINDING, .descriptorCount = 1,
          .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi[1] };
    w[n++] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set,
          .dstBinding = RSX_SPIRV_SAMPLER_BINDING, .descriptorCount = RSX_MAX_TEXTURES,
          .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, .pImageInfo = si };
    if (split) {
        for (u32 u = 0; u < RSX_MAX_TEXTURES; u++)
            w[n++] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                  .dstSet = set, .dstBinding = RSX_SPIRV_TEXTURE_BINDING + u, .descriptorCount = 1,
                  .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &ii[u] };
    } else {
        w[n++] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set,
              .dstBinding = RSX_SPIRV_TEXTURE_BINDING, .descriptorCount = RSX_MAX_TEXTURES,
              .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = ii };
    }
    pvkUpdateDescriptorSets(s_vk.device, n, w, 0, NULL);
    return set;
}

/* RSX_DRAW_AUDIT=1. Counts only this engine entry, not the vtable fallback
 * draws further up the file. A drop is a return taken before vkCmdDraw. */
static void vk_draw_audit(const char* drop, int indexed, u32 count)
{
    static int on = -1;
    static u32 draws, indexed_n, drops, printed;
    static struct { const char* why; u32 n; } slot[16];
    if (on < 0) on = getenv("RSX_DRAW_AUDIT") ? 1 : 0;
    if (drop) s_frame_drops++;
    else if (indexed) s_frame_indexed++;
    else s_frame_draws++;
    if (!on) return;
    if (drop) {
        drops++;
        for (u32 i = 0; i < 16; i++) {
            if (!slot[i].n) { slot[i].why = drop; slot[i].n = 1; break; }
            if (slot[i].why == drop) { slot[i].n++; break; }
        }
        if (printed < 8) {
            printed++;
            fprintf(stderr, "[vk-audit] drop %s\n", drop);
        }
    } else {
        if (indexed) indexed_n++; else draws++;
        if (draws + indexed_n == 1)
            fprintf(stderr, "[vk-audit] first %s count=%u\n",
                    indexed ? "vkCmdDrawIndexed" : "vkCmdDraw", count);
    }
    const u32 total = draws + indexed_n + drops;
    if (total && (total & 1023u) == 0) {
        fprintf(stderr, "[vk-audit] vkCmdDraw=%u vkCmdDrawIndexed=%u dropped=%u",
                draws, indexed_n, drops);
        for (u32 i = 0; i < 16; i++)
            if (slot[i].n) fprintf(stderr, " %s=%u", slot[i].why, slot[i].n);
        fprintf(stderr, "\n");
    }
}

/* PS3RECOMP_VK_PROBE=<bits> finds what a frame's GPU time goes to; it breaks
 * the picture and is never on by itself. 1: a 1x1 scissor (what remains is
 * vertices and the passes' own cost); 2: every unit samples the 1x1 dummy;
 * 4: no blending. */
static u32 vk_probe(void)
{
    static int v = -1;
    if (v < 0) { const char* e = getenv("PS3RECOMP_VK_PROBE"); v = e ? atoi(e) : 0; }
    return (u32)v;
}

/* PS3RECOMP_VK_DRAW_DUMP=<n>: one line per draw of the n-th presented frame and
 * the two after it, with the target or texture behind every unit. */
/* The next draw's alpha is 1 if these units' textures are opaque (engine). */
static u32 s_opaque_units = 0xFFFFFFFFu;
static u32 s_opaque_why;             /* draw dump: 0 no plain blend, 1 program, 2 texture, 3 opaque */
static void vk_eng_set_opaque_units(void* user, u32 units) { (void)user; s_opaque_units = units; }

static void vk_draw_dump(const vk_eng_pipe* P, u32 count, int new_pass, u32 cflags, const VkRect2D* sc,
                         u32 w, u32 h)
{
    static int at = -1;
    if (at < 0) { const char* e = getenv("PS3RECOMP_VK_DRAW_DUMP"); at = e ? atoi(e) : 0; }
    if (!at || rsx_draw_engine_cull == 2 || (int)s_vk.presented < at || (int)s_vk.presented > at + 2) return;
    const rsx_be_render_state* r = &P->rs;
    char tx[256]; int n = 0; tx[0] = 0;
    for (u32 u = 0; u < RSX_BE_MAX_TEXTURES && n < 220; u++) {
        const u32 t = ((s_e2.tex_mask >> u) & 1u) ? s_e2.tex[u] : 0u;
        if (t && t < VK_ENG_MAX_OBJ)
            n += snprintf(tx + n, sizeof tx - (size_t)n, " t%u=%ux%u/f%d%s%u", u, s_eobj[t].w, s_eobj[t].h, (int)s_eobj[t].fmt,
                          s_eobj[t].kind == VK_ENG_TEXTURE ? "#" : s_eobj[t].kind == VK_ENG_COLOR ? "#RT" : "#V",
                          s_eobj[t].kind == VK_ENG_VIEW ? s_eobj[t].surface : t);
    }
    fprintf(stderr, "[draw] pass=%d cf=%X rt=%u %ux%u z=%u pipe=%d n=%u sc=%u,%u %ux%u blend=%d %X/%X zt=%d zw=%d zf=%X st=%d mask=%08X cull=%d op=%u%s\n",
            new_pass, cflags, s_eng_bound.rt[0], w, h, s_eng_bound.depth, (int)(P - s_epipe), count,
            (u32)sc->offset.x, (u32)sc->offset.y, sc->extent.width, sc->extent.height, (int)r->blend_enable,
            (unsigned)r->sf_rgb, (unsigned)r->df_rgb, (int)r->depth_test, (int)r->depth_write,
            (unsigned)r->depth_func, (int)r->stencil_enable, (unsigned)r->color_mask, (int)r->cull_enable, s_opaque_why, tx);
}

/* Add the draw's textures to the held pass's list. 0: the draw samples a
 * render target (its content may change before the pass runs) or the list is
 * full, so it cannot be held. */
static int vk_dead_add_textures(void)
{
    for (u32 m = s_e2.tex_mask; m; m &= m - 1u) {
        const u32 hd = s_e2.tex[__builtin_ctz(m)];
        if (!hd || hd >= VK_ENG_MAX_OBJ) continue;
        if (s_eobj[hd].kind != VK_ENG_TEXTURE) return 0;
        u32 i = 0;
        while (i < s_dead.ntex && s_dead.tex[i] != s_eobj[hd].im.img) i++;
        if (i < s_dead.ntex) continue;
        if (s_dead.ntex == VK_DEAD_TEX) return 0;
        s_dead.tex[s_dead.ntex++] = s_eobj[hd].im.img;
    }
    return 1;
}

/* Hold the pass about to begin? It clears colour and depth, so it depends on
 * nothing earlier in them, and its target's last contents went unread. */
static int vk_dead_begin(const vk_eng_obj* rt, u32 cflags, const VkRenderPassBeginInfo* rbi)
{
    if ((cflags & 3u) != 3u) return 0;
    static u32 seen;
    if ((++seen & 0x1FFu) == 0)
        VK_LOG("dead pass: %llu held, %llu overwritten, %llu discarded, %llu run after all (target %u depth %u texture %u slot %u destroy %u unbatched %u); "
               "not held: history %u busy %u\n", (unsigned long long)s_dead.n_deferred,
               (unsigned long long)s_dead.n_covered,
               (unsigned long long)s_dead.n_dropped, (unsigned long long)s_dead.n_run, s_dead.why[0], s_dead.why[1],
               s_dead.why[2], s_dead.why[3], s_dead.why[4], s_dead.why[5], s_dead.no[0], s_dead.no[1]);
    if (rt->dead_runs < 2) { s_dead.no[0]++; return 0; }
    if (s_dead.active || s_dead.hot) { s_dead.no[1]++; return 0; }
    if (s_vpt.pt || s_vk.gpu_sync || vk_ms_on() || !vk_switch_on("PS3RECOMP_VK_DEAD_PASS", &s_dead_switch)) return 0;
    for (int i = 0; i < VK_DRAW_SLOTS; i++) if (!s_slot[i].ready) return 0;   /* synchronous batches */
    s_dead.ntex = 0;
    if (!vk_dead_add_textures()) return 0;
    if (!s_dead.cb) {
        VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                           .commandPool = s_vk.pool, .level = VK_COMMAND_BUFFER_LEVEL_SECONDARY,
                                           .commandBufferCount = 1 };
        if (pvkAllocateCommandBuffers(s_vk.device, &ai, &s_dead.cb) != VK_SUCCESS) { s_dead_switch = 0; return 0; }
    }
    VkCommandBufferInheritanceInfo ii = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO,
                                          .renderPass = rbi->renderPass,
                                          .framebuffer = rbi->framebuffer };   /* PowerVR crashes without one */
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT |
                                             VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT,
                                    .pInheritanceInfo = &ii };
    if (pvkResetCommandBuffer(s_dead.cb, 0) != VK_SUCCESS || pvkBeginCommandBuffer(s_dead.cb, &bi) != VK_SUCCESS) return 0;
    s_dead.rbi = *rbi;
    memcpy(s_dead.clear, rbi->pClearValues, sizeof s_dead.clear);
    s_dead.rbi.pClearValues = s_dead.clear;
    s_dead.rt = s_eng_bound.rt[0]; s_dead.z = s_eng_bound.depth;
    s_dead.slot = s_cur; s_dead.serial = s_ser.next;
    s_dead.stencil = (cflags & 4u) != 0;
    s_dead.colour_lost = 0;
    s_dead.open = 1;
    s_dead.n_deferred++;
    return 1;
}

static int vk_draw_opaque(const vk_eng_pipe* P)
{
    u32 units = s_opaque_units;
    s_opaque_units = 0xFFFFFFFFu;
    s_opaque_why = 0;
    if (!P->plain_blend) return 0;
    s_opaque_why = 1;
    if (units == 0xFFFFFFFFu) return 0;
    s_opaque_why = 2;
    for (; units; units &= units - 1u) {
        const u32 u = (u32)__builtin_ctz(units), hd = ((s_e2.tex_mask >> u) & 1u) ? s_e2.tex[u] : 0u;
        if (!hd || hd >= VK_ENG_MAX_OBJ) return 0;
        const vk_eng_obj* o = &s_eobj[hd];
        if (o->kind != VK_ENG_TEXTURE || !o->alpha_from || o->alpha_less ||
            o->mips_up != (o->mips >= 32u ? 0xFFFFFFFFu : (1u << o->mips) - 1u)) return 0;
        const rsx_be_sampler_desc* d = &s_e2.samp[u];
        if (vk_gcm_wrap(d->wrap_s) == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER ||
            vk_gcm_wrap(d->wrap_t) == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER) return 0;
    }
    s_opaque_why = 3;
    return vk_switch_on("PS3RECOMP_VK_OPAQUE", &s_opaque_switch);
}

/* Does this draw replace every pixel of its w x h target? Only a rectangle
 * made of two triangles, whose corners the CPU can work out, is recognised. */
static int vk_draw_covers(const vk_eng_pipe* P, rsx_topology topology, const float* verts, u32 vertex_count,
                          const u32* idx, u32 count, u32 w, u32 h, float sx, float sy)
{
    if (!P->replaces || !P->pos_instrs || !verts || topology != RSX_TOPOLOGY_TRIANGLES || count != 6u) return 0;
    if (s_e2.have_vp && (s_e2.vp[0] != 0.0f || s_e2.vp[1] != 0.0f ||
                         s_e2.vp[2] * sx < (float)w - 0.01f || s_e2.vp[3] * sy < (float)h - 0.01f)) return 0;
    if (s_e2.have_sc && (s_e2.sc[0] || s_e2.sc[1] ||
                         (float)s_e2.sc[2] * sx < (float)w - 0.01f || (float)s_e2.sc[3] * sy < (float)h - 0.01f)) return 0;
    for (u32 m = s_e2.tex_mask; m; m &= m - 1u) {      /* reads what it replaces */
        const u32 hd = s_e2.tex[__builtin_ctz(m)];
        if (!hd || hd >= VK_ENG_MAX_OBJ) continue;
        if (hd == s_eng_bound.rt[0] || (s_eobj[hd].kind == VK_ENG_VIEW && s_eobj[hd].surface == s_eng_bound.rt[0])) return 0;
    }
    const float* vs = (const float*)(s_e2.vs_src ? s_e2.vs_src : vk_eng_ucpu());
    if (!vs) return 0;
    const float* scale = vs + RSX_MAX_VERTEX_CONSTANTS * 4u;
    const float* offs = scale + 4;
    float x[6], y[6];
    for (u32 k = 0; k < 6u; k++) {
        const u32 vi = idx ? idx[k] : k;
        if (vi >= vertex_count) return 0;
        const float* src = verts + (size_t)vi * (P->stride / 4u);
        float v[16][4], p[4];
        for (u32 a = 0; a < 16u; a++) {
            v[a][0] = v[a][1] = v[a][2] = 0.0f; v[a][3] = 1.0f;
            if (P->pos_slot[a] >= 0) memcpy(v[a], src + (u32)P->pos_slot[a] * 4u, 16u);
        }
        if (!rsx_vp_eval_position(P->pos_uc, P->pos_instrs, (const float (*)[4])v, vs, p) || !(p[3] > 1e-6f)) return 0;
        const float z = (p[2] * scale[2] + p[3] * offs[2]) / p[3];
        if (!(z >= 0.0f && z <= 1.0f)) return 0;
        x[k] = (p[0] * scale[0] + p[3] * offs[0]) / p[3];
        y[k] = (p[1] * scale[1] + p[3] * offs[1]) / p[3];
    }
    float x0 = x[0], x1 = x[0], y0 = y[0], y1 = y[0];
    for (u32 k = 1; k < 6u; k++) {
        if (x[k] < x0) x0 = x[k];
        if (x[k] > x1) x1 = x[k];
        if (y[k] < y0) y0 = y[k];
        if (y[k] > y1) y1 = y[k];
    }
    /* Past every pixel centre, with a quarter of a pixel to spare. */
    const float ex = 0.5f / (float)w, ey = 0.5f / (float)h;
    if (!(x0 <= -1.0f + ex && x1 >= 1.0f - ex && y0 <= -1.0f + ey && y1 >= 1.0f - ey)) return 0;
    u32 corners[2] = { 0, 0 };
    for (u32 k = 0; k < 6u; k++) {
        if ((x[k] != x0 && x[k] != x1) || (y[k] != y0 && y[k] != y1)) return 0;
        corners[k / 3u] |= 1u << ((x[k] == x1 ? 1u : 0u) | (y[k] == y1 ? 2u : 0u));
    }
    /* Three corners each, missing opposite ones. */
    return __builtin_popcount(corners[0]) == 3 && __builtin_popcount(corners[1]) == 3 &&
           (((corners[0] ^ 15u) == 1u && (corners[1] ^ 15u) == 8u) || ((corners[0] ^ 15u) == 8u && (corners[1] ^ 15u) == 1u) ||
            ((corners[0] ^ 15u) == 2u && (corners[1] ^ 15u) == 4u) || ((corners[0] ^ 15u) == 4u && (corners[1] ^ 15u) == 2u));
}

/* Is this draw an exact copy of a whole colour target into this one? Returns
 * the source. Every pixel must read its own texel: the corners' coordinates
 * are worked out as vk_draw_covers does, and a linear filter is given no
 * weight to spread (a five-hundredth of a texel; the hardware keeps 1/256). */
static u32 vk_draw_copies(const vk_eng_pipe* P, const float* verts, u32 vertex_count, const u32* idx,
                          const vk_eng_obj* rt, float sx, float sy)
{
    if (!P->modulates || (s_e2.tex_mask & 1u) == 0) return 0;
    const u32 hd = s_e2.tex[0];
    if (!hd || hd >= VK_ENG_MAX_OBJ || s_eobj[hd].kind != VK_ENG_VIEW) return 0;
    const VkComponentMapping m = vk_remap(s_eobj[hd].remap, s_eobj[hd].rsx_fmt);
    if (m.r != VK_COMPONENT_SWIZZLE_R || m.g != VK_COMPONENT_SWIZZLE_G || m.b != VK_COMPONENT_SWIZZLE_B || m.a != VK_COMPONENT_SWIZZLE_A) return 0;
    const vk_eng_obj* s = vk_eng_get(s_eobj[hd].surface, VK_ENG_COLOR);
    if (!s || s == rt || s->snapshot || rt->snapshot || s->fmt != rt->fmt || s->w != rt->w || s->h != rt->h ||
        s->guest_w != rt->guest_w || s->guest_h != rt->guest_h || s->pending_clear) return 0;
    if (s_e2.have_vp && (fabsf(s_e2.vp[2] * sx - (float)rt->w) > 0.01f || fabsf(s_e2.vp[3] * sy - (float)rt->h) > 0.01f)) return 0;
    const float* vs = (const float*)(s_e2.vs_src ? s_e2.vs_src : vk_eng_ucpu());
    const float *scale = vs + RSX_MAX_VERTEX_CONSTANTS * 4u, *offs = scale + 4;
    const float slack = (s_e2.samp[0].min_linear || s_e2.samp[0].mag_linear) ? 0.002f : 0.25f;
    float w0 = 0.0f;                    /* y is up here: the vertex stage flips it */
    for (u32 k = 0; k < 6u; k++) {
        const float* src = verts + (size_t)(idx ? idx[k] : k) * (P->stride / 4u);
        float v[16][4], o[16][4];
        for (u32 a = 0; a < 16u; a++) {
            v[a][0] = v[a][1] = v[a][2] = 0.0f; v[a][3] = 1.0f;
            if (P->pos_slot[a] >= 0) memcpy(v[a], src + (u32)P->pos_slot[a] * 4u, 16u);
        }
        if (!rsx_vp_eval_outputs(P->pos_uc, P->pos_instrs, (const float (*)[4])v, vs, o)) return 0;
        for (u32 c = 0; c < 4u; c++) if (!(o[1][c] >= 1.0f)) return 0;
        if (!k) w0 = o[0][3]; else if (o[0][3] != w0) return 0;       /* no perspective */
        const float x = (o[0][0] * scale[0] + w0 * offs[0]) / w0, y = (o[0][1] * scale[1] + w0 * offs[1]) / w0;
        if (!(fabsf(o[7][0] - (x + 1.0f) * 0.5f) * (float)rt->w <= slack) ||
            !(fabsf(o[7][1] - (1.0f - y) * 0.5f) * (float)rt->h <= slack)) return 0;
    }
    (void)vertex_count;
    return s_eobj[hd].surface;
}

/* Swap the images of S and D. Views and framebuffers follow their images. */
static void vk_swap_images(u32 s, u32 d)
{
    vk_eng_obj *const a = &s_eobj[s], *const b = &s_eobj[d];
    const vk_image im = a->im; a->im = b->im; b->im = im;
    const VkImageLayout l = a->layout; a->layout = b->layout; b->layout = l;
    const u32 id = a->image_id; a->image_id = b->image_id; b->image_id = id;
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++)
        if (s_eobj[i].kind == VK_ENG_VIEW) {
            if (s_eobj[i].surface == s) s_eobj[i].surface = d;
            else if (s_eobj[i].surface == d) s_eobj[i].surface = s;
        }
}

/* The held pass's colour is being replaced; from here only its depth can
 * matter. Needs an image to save the new colour in should that happen. */
static int vk_dead_lose_colour(const vk_eng_obj* rt)
{
    if (s_dead.colour_lost) return 1;
    if (s_dead.spare.img && (s_dead.spare_fmt != rt->fmt || s_dead.spare_w != rt->w || s_dead.spare_h != rt->h)) {
        /* Not in use: a run that used it was waited for before this pass was held. */
        const vk_image old = s_dead.spare;
        memset(&s_dead.spare, 0, sizeof s_dead.spare);
        if (old.view) pvkDestroyImageView(s_vk.device, old.view, NULL);
        pvkDestroyImage(s_vk.device, old.img, NULL);
        if (old.mem) pvkFreeMemory(s_vk.device, old.mem, NULL);
    }
    if (!s_dead.spare.img) {
        if (s_dead.spare_failed) return 0;
        vk_image im = { 0 };
        if (vk_create_image(&im, rt->fmt, rt->w, rt->h, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) {
            s_dead.spare_failed = 1;
            return 0;
        }
        s_dead.spare = im; s_dead.spare_fmt = rt->fmt; s_dead.spare_w = rt->w; s_dead.spare_h = rt->h;
    }
    s_dead.colour_lost = 1;
    s_dead.n_covered++;
    return 1;
}

/* A draw's vertices and indices already in GPU memory (converted-vertex cache). */
typedef struct { VkBuffer buf; VkDeviceSize voff, ioff; const u8* cpu; } vk_eng_src;

static void vk_eng_draw_body(void* user, rsx_topology topology, const void* vertices, u32 vertex_count,
                             u32 stride, const u32* indices, u32 index_count, const vk_eng_src* cached)
{
    (void)user;
    if (!s_e2.pipeline || !(vertices || cached) || !vertex_count || !stride) { vk_draw_audit("no-state", 0, 0); return; }
    if (topology < RSX_TOPOLOGY_POINTS || topology > RSX_TOPOLOGY_TRIANGLE_STRIP) { vk_draw_audit("topology", 0, 0); return; }
    vk_eng_pipe* P = &s_epipe[s_e2.pipeline - 1];
    if (!P->used || stride != P->stride) { vk_draw_audit("stride", 0, 0); return; }
    if (__atomic_load_n(&P->building, __ATOMIC_ACQUIRE)) {
        s_as.left_out++;
        s_opaque_units = 0xFFFFFFFFu;
        vk_draw_audit("async-building", 0, 0); return;
    }

    /* Targets: every member of a set is target A's size (engine contract). */
    const u32 n = s_eng_bound.nrt;
    if (n < 1 || n != P->rt_count) {
        if (!(s_e2.warned & 16u)) { VK_LOG("engine: draw with %u colour targets for a %u-target pipeline skipped\n", n, P->rt_count); s_e2.warned |= 16u; }
        vk_draw_audit("target-count", 0, 0); return;
    }
    vk_eng_obj* rt0 = vk_eng_get(s_eng_bound.rt[0], VK_ENG_COLOR);
    if (!rt0) { vk_draw_audit("no-rt", 0, 0); return; }
    for (u32 i = 1; i < n; i++)
        if (!vk_eng_get(s_eng_bound.rt[i], VK_ENG_COLOR)) { vk_draw_audit("no-rt", 0, 0); return; }
    if (rt0->fmt != P->rt_fmt) {
        if (!(s_e2.warned & 32u)) { VK_LOG("engine: draw into colour format %d with a pipeline built for %d skipped\n", (int)rt0->fmt, (int)P->rt_fmt); s_e2.warned |= 32u; }
        vk_draw_audit("format", 0, 0); return;
    }
    const u32 w = rt0->w, h = rt0->h;
    vk_eng_obj* zo = vk_eng_get(s_eng_bound.depth, VK_ENG_DEPTH);
    const u32 smp = vk_ms_samples(rt0->fmt);
    const int zb = zo && zo->w >= w && zo->h >= h;       /* the guest's depth is bound; else a scratch one */
    VkImageView dview = !zb ? vk_eng_scratch_depth(w, h, smp) : smp > 1 ? zo->ms.view : zo->im.view;
    if (!dview) { vk_draw_audit("no-depth", 0, 0); return; }
    const u32 dkey = zb ? s_eng_bound.depth : 0xFFFFFFFFu;

    VkPipeline pipe = vk_eng_variant(P, (u32)topology - 1u + (vk_draw_opaque(P) ? VK_ENG_TOPOLOGIES : 0u));
    VkRenderPass rp = vk_eng_render_pass(P->rt_fmt, n);
    VkFramebuffer fb = vk_eng_framebuffer(rp, s_eng_bound.rt, n, dview, dkey, w, h);
    if (!pipe || !rp || !fb) { vk_draw_audit("no-pipeline", 0, 0); return; }

    /* A cached draw stages nothing: its vertices and indices are in a chunk. */
    const VkDeviceSize vbytes = cached ? 0 : (VkDeviceSize)vertex_count * stride;
    const VkDeviceSize ibytes = cached ? 0 : ((indices && index_count) ? (VkDeviceSize)index_count * 4u : 0);
    const int has_idx = cached ? (index_count != 0) : (ibytes != 0);
    VkBuffer vbuf = s_vk.vertices.buf, ibuf = s_e2.indices.buf;
    VkDeviceSize voff = 0, ioff = 0;
    VkDescriptorSet set = VK_NULL_HANDLE;
    const u32 vsb = s_e2.vs_bytes ? s_e2.vs_bytes : 16u, psb = s_e2.ps_bytes ? s_e2.ps_bytes : 16u;
    int batched = vk_eb_on() && vbytes <= VK_EB_VB_BYTES && ibytes <= VK_EB_IB_BYTES;
    /* The unbound-unit dummies are made on first use, which submits and may
     * flush a batch: before any slice, and before either path records. */
    if (P->cube_mask && !vk_eng_dummy_cube_view()) { vk_draw_audit("dummy", 0, 0); return; }
    if (!vk_eng_dummy_2d_view()) { vk_draw_audit("dummy", 0, 0); return; }
    if (batched) {
        /* Slices of the rings and a set from the pool; a full one flushes the
         * batch (which empties them all) and the draw takes its slices again. */
        for (int tries = 0; tries < 2; tries++) {
            VkDeviceSize vh = s_eb.vb_head, ih = s_eb.ib_head, uh = s_eb.ub_head;
            voff = cached ? 0 : vk_eb_take(&vh, VK_EB_VB_BYTES, vbytes, 16u);
            ioff = cached ? 0 : (ibytes ? vk_eb_take(&ih, VK_EB_IB_BYTES, ibytes, 16u) : 0);
            const int reuse_vs = s_e2.has_last_vs && s_eb.last_vsb == vsb;
            const int reuse_ps = s_e2.has_last_ps && s_eb.last_psb == psb;
            const VkDeviceSize uvs = reuse_vs ? s_eb.last_uvs : vk_eb_take(&uh, VK_EB_UB_BYTES, vsb, s_eb.ub_align);
            const VkDeviceSize ups = uvs == (VkDeviceSize)-1 ? uvs : (reuse_ps ? s_eb.last_ups : vk_eb_take(&uh, VK_EB_UB_BYTES, psb, s_eb.ub_align));
            if (voff != (VkDeviceSize)-1 && ioff != (VkDeviceSize)-1 && ups != (VkDeviceSize)-1 &&
                s_eb.sets < VK_EB_MAX_SETS) {
                VkDescriptorSetLayout lay = P->cube_mask ? s_e2.split_layout : s_g.set_layout;
                VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                    .descriptorPool = s_eb.pool, .descriptorSetCount = 1,
                                                    .pSetLayouts = &lay };
                if (pvkAllocateDescriptorSets(s_vk.device, &dai, &set) == VK_SUCCESS) {
                    s_eb.sets++;
                    s_eb.vb_head = vh; s_eb.ib_head = ih; s_eb.ub_head = uh;
                    if (!reuse_vs) {
                        const u8* vsrc = (const u8*)(s_e2.vs_src ? s_e2.vs_src : vk_eng_ucpu());
                        u8* vdst = (u8*)s_eb.ub.ptr + uvs;
                        const u32 c_end = RSX_MAX_VERTEX_CONSTANTS * 16u;
                        const u16 bmask = P->vs_block_mask;
                        if (bmask != 0xFFFFu && vsb > c_end) {
                            u32 m = bmask;
                            while (m) {
                                const u32 b0 = (u32)__builtin_ctz(m);
                                u32 b1 = b0 + 1u;
                                while (b1 < 16u && ((m >> b1) & 1u)) b1++;
                                m &= ~(((1u << (b1 - b0)) - 1u) << b0);
                                const u32 off = b0 * 512u;
                                u32 len = (b1 - b0) * 512u;
                                if (off < c_end) {
                                    if (off + len > c_end) len = c_end - off;
                                    memcpy(vdst + off, vsrc + off, len);
                                    s_eb_ub_bytes += len;
                                }
                            }
                            memcpy(vdst + c_end, vsrc + c_end, vsb - c_end);
                            s_eb_ub_bytes += (vsb - c_end);
                        } else {
                            memcpy(vdst, vsrc, vsb);
                            s_eb_ub_bytes += vsb;
                        }
                        s_eb.last_uvs = uvs; s_eb.last_vsb = vsb; s_e2.has_last_vs = (bmask == 0xFFFFu);
                    }
                    if (!reuse_ps) {
                        const void* psrc = s_e2.ps_src ? s_e2.ps_src : (vk_eng_ucpu() + s_g.ps_off);
                        memcpy((u8*)s_eb.ub.ptr + ups, psrc, psb);
                        s_eb.last_ups = ups; s_eb.last_psb = psb; s_e2.has_last_ps = 1;
                    }
                    if (!vk_eng_write_descriptors_to(P, set, s_eb.ub.buf, uvs, ups)) { vk_draw_audit("descriptor", 0, 0); return; }
                    break;
                }
                set = VK_NULL_HANDLE;
            }
            if (tries || !s_eb_pending) { batched = 0; break; }
            vk_eng_flush();
        }
        if (batched && !set) batched = 0;
    }
    const int coalesce = batched && vk_eb_rp_coalesce_on();
    int reuse_rp = 0;
    if (batched) {
        if (cached) {
            vbuf = cached->buf; ibuf = cached->buf;
            voff = cached->voff; ioff = cached->ioff;
            s_eb_cdraws++;
        } else {
            memcpy((u8*)s_eb.vb.ptr + voff, vertices, (size_t)vbytes);
            if (ibytes) memcpy((u8*)s_eb.ib.ptr + ioff, indices, (size_t)ibytes);
            s_eb_vb_bytes += vbytes + ibytes;
            s_eb_udraws++;
            vbuf = s_eb.vb.buf; ibuf = s_eb.ib.buf;
        }
        if (!s_eb_pending && vk_begin()) { vk_draw_audit("begin", 0, 0); return; }
        const int same_fb = coalesce && s_eb.rp_open && s_eb.open_rp == rp && s_eb.open_fb == fb &&
                            !(s_eb.open_rp_depth_discard && P->uses_depth);
        const int samp_rt = same_fb ? vk_eb_samples_open_rt() : 0;
        const int need_tt = (same_fb && !samp_rt) ? vk_eb_needs_tex_transition() : 0;
        reuse_rp = same_fb && !samp_rt && !need_tt && !(s_dead.open && !vk_dead_add_textures());
        if (!reuse_rp) {
            vk_eb_end_rp_why(!same_fb ? RP_END_FB : (samp_rt ? RP_END_SAMP : RP_END_TTR));
            if (s_vk.full_barrier) vk_cmd_after_everything(s_vk.cmd);
        }
    } else {
        if (s_eb_pending) vk_eng_flush();
        if (cached) {
            vbuf = cached->buf; ibuf = cached->buf;
            voff = cached->voff; ioff = cached->ioff;
        } else {
            if (vk_ensure_vertex_buffer(vbytes)) { vk_draw_audit("vertex-buffer", 0, 0); return; }
            memcpy(s_vk.vertices.ptr, vertices, (size_t)vbytes);
            vk_flush(&s_vk.vertices);
            if (ibytes) {
                if (vk_eng_ensure_indices(ibytes)) { vk_draw_audit("index-buffer", 0, 0); return; }
                memcpy(s_e2.indices.ptr, indices, (size_t)ibytes);
                vk_flush(&s_e2.indices);
            }
            vbuf = s_vk.vertices.buf; ibuf = s_e2.indices.buf; voff = ioff = 0;
        }
        if (!vk_eng_ucpu()) { vk_draw_audit("no-ucpu", 0, 0); return; }
        memcpy(s_g.ubo.ptr, s_e2.vs_src ? s_e2.vs_src : s_e2.ucpu, vsb);
        memcpy((u8*)s_g.ubo.ptr + s_g.ps_off, s_e2.ps_src ? s_e2.ps_src : (s_e2.ucpu + s_g.ps_off), psb);
        vk_flush(&s_g.ubo);
        set = vk_eng_write_descriptors(P);
        if (!set) { vk_draw_audit("no-set", 0, 0); return; }
        if (vk_begin()) { vk_draw_audit("begin", 0, 0); return; }
    }
    u32 cflags = 0;
    if (!reuse_rp) {
        const float cx = (rt0->guest_w && rt0->guest_w != w) ? ((float)w / (float)rt0->guest_w) : 1.0f;
        const float cy = (rt0->guest_h && rt0->guest_h != h) ? ((float)h / (float)rt0->guest_h) : 1.0f;
        const int covers = batched && n == 1 && !rt0->pending_clear &&
                           vk_switch_on("PS3RECOMP_VK_COVER", &s_cover_switch) &&
                           vk_draw_covers(P, topology, cached ? (const float*)(cached->cpu + cached->voff) : (const float*)vertices,
                                          vertex_count, cached ? (index_count ? (const u32*)(cached->cpu + cached->ioff) : NULL) : indices,
                                          has_idx ? index_count : vertex_count, w, h, cx, cy);
        int depth_later = 0;            /* the depth bound here is still to be drawn, by the held pass */
        /* A clear waiting on this target does not matter to a copy over all of it. */
        if (coalesce && n == 1 && P->modulates && !(rt0->pending_clear & ~1u) &&
            !vk_ms_on() /* the samples are in a second image, which a swap would leave behind */ && !s_vk.strict && vk_switch_on("PS3RECOMP_VK_COPY_SWAP", &s_swap_switch)) {
            const float* cv = cached ? (const float*)(cached->cpu + cached->voff) : (const float*)vertices;
            const u32* ci = cached ? (index_count ? (const u32*)(cached->cpu + cached->ioff) : NULL) : indices;
            const u32 cn = has_idx ? index_count : vertex_count, d = s_eng_bound.rt[0];
            const u32 s = (covers || vk_draw_covers(P, topology, cv, vertex_count, ci, cn, w, h, cx, cy))
                        ? vk_draw_copies(P, cv, vertex_count, ci, rt0, cx, cy) : 0u;
            if (s && !((s_dead.active || s_dead.open) && (s_dead.rt == s || s_dead.rt == d))) {
                vk_eng_obj* const so = &s_eobj[s];
                if (so->swap_hold) so->swap_hold--;
                else {
                    vk_swap_forget(rt0);                                    /* it was owed what is replaced here */
                    if (s_swap.active) vk_swap_copy(s_vk.cmd);
                    vk_swap_images(s, d);
                    rt0->pending_clear = 0;
                    if (!rt0->overwritten) {
                        if (rt0->was_read) { if (rt0->dead_runs > 0) rt0->dead_runs = 0; }
                        else if (rt0->dead_runs < 100) rt0->dead_runs++;
                    }
                    rt0->overwritten = 1; rt0->was_read = 0;
                    so->was_read = 1;
                    s_swap.active = 1; s_swap.s = s; s_swap.d = d; s_swap.serial = s_ser.next;
                    s_swap.pipe = pipe; s_swap.set = set;
                    s_swap.layout = P->cube_mask ? s_e2.split_pipe_layout : s_g.pipe_layout;
                    s_swap.vbuf = vbuf; s_swap.voff = voff; s_swap.ibuf = ibuf; s_swap.ioff = ioff;
                    s_swap.vertices = vertex_count; s_swap.indices = has_idx ? index_count : 0;
                    s_swap.vp = (VkViewport){ 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f };
                    if (s_e2.have_vp) { s_swap.vp.width = s_e2.vp[2] * cx; s_swap.vp.height = s_e2.vp[3] * cy; }
                    if ((++s_swap.n_swapped & 0x3FFu) == 1u)
                        VK_LOG("copy swaps: %llu, of which never copied %llu, drawn in the next pass %llu, copied %llu\n",
                               (unsigned long long)s_swap.n_swapped, (unsigned long long)s_swap.n_unneeded,
                               (unsigned long long)s_swap.n_merged, (unsigned long long)s_swap.n_copied);
                    s_eb.draws++;
                    if (++s_eb_pending >= s_eb.max_draws) vk_eng_flush();
                    return;
                }
            }
        }
        int owed = 0;                   /* the copy this target is owed is this pass's first draw */
        if (s_swap.active && rt0 == &s_eobj[s_swap.s]) {
            if (covers || (n == 1 && (rt0->pending_clear & 1u))) vk_swap_forget(rt0);
            else if (coalesce && n == 1 && s_swap.serial == s_ser.next) { owed = 1; s_swap.active = 0; s_swap.n_merged++; cflags |= 16u; }
        }
        if (covers) {
            cflags |= 16u;
            if (!rt0->overwritten) {
                if (rt0->was_read) { if (rt0->dead_runs > 0) rt0->dead_runs = 0; }
                else if (rt0->dead_runs < 100) rt0->dead_runs++;
            }
            rt0->overwritten = 1;
            rt0->was_read = 0;
            if (s_dead.active && s_eng_bound.rt[0] == s_dead.rt && !vk_dead_lose_colour(rt0))
                vk_dead_run(s_vk.cmd, 0);
        }
        if (s_dead.active) {
            const u8 zall = s_dead.stencil ? 6u : 2u;
            if (!batched) {
                vk_dead_run(s_vk.cmd, 5);
            } else if (n == 1 && s_eng_bound.rt[0] == s_dead.rt && s_eng_bound.depth == s_dead.z && zo &&
                       (s_dead.colour_lost || (rt0->pending_clear & 1u)) && (zo->pending_clear & zall) == zall) {
                s_dead.active = 0;      /* both are cleared before anything used them */
                s_dead.n_dropped++;
            } else {
                depth_later = s_dead.colour_lost && s_eng_bound.depth == s_dead.z && zb &&
                              !P->uses_depth && !zo->pending_clear;
            }
        }
        if (owed) vk_eng_transition(s_vk.cmd, &s_eobj[s_swap.d], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        vk_eb_transition_sampled_rts();
        for (u32 i = 0; i < n; i++)
            vk_eng_transition(s_vk.cmd, &s_eobj[s_eng_bound.rt[i]], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if (zb && !depth_later)
            vk_eng_transition(s_vk.cmd, zo, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        /* Host→vertex before the render pass: a HOST barrier inside one is illegal
         * and left cached draws reading stale / empty chunk memory. */
        if (cached) {
            VkBufferMemoryBarrier hb = {
                .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                .srcAccessMask = VK_ACCESS_HOST_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT |
                                 (has_idx ? VK_ACCESS_INDEX_READ_BIT : 0),
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .buffer = cached->buf, .offset = 0, .size = VK_WHOLE_SIZE,
            };
            pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_HOST_BIT,
                                  VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                                  0, 0, NULL, 1, &hb, 0, NULL);
        }
        VkClearValue cvals[RSX_BE_MAX_COLOR_TARGETS + 1];
        memset(cvals, 0, sizeof cvals);
        if (n == 1 && (rt0->pending_clear & 1u)) {
            cflags |= 1u;
            memcpy(cvals[0].color.float32, rt0->clear_rgba, sizeof rt0->clear_rgba);
            rt0->pending_clear = 0;
            if (!rt0->overwritten) {
                if (rt0->was_read) { if (rt0->dead_runs > 0) rt0->dead_runs = 0; }
                else if (rt0->dead_runs < 100) rt0->dead_runs++;
            }
            rt0->overwritten = 0;
            rt0->was_read = 0;
        } else {
            for (u32 i = 0; i < n; i++) {
                vk_eng_obj* rti = &s_eobj[s_eng_bound.rt[i]];
                if (!covers) rti->was_read = 1;      /* loaded */
                if (rti->pending_clear) vk_eng_flush_pending_clear(rti);
            }
        }
        if (zb && (zo->pending_clear & 6u)) {
            cflags |= (zo->pending_clear & 6u);
            cvals[n].depthStencil.depth = zo->clear_d;
            cvals[n].depthStencil.stencil = zo->clear_s;
            zo->pending_clear = 0;
        }
        /* When the draw neither tests (except ALWAYS) nor writes depth/stencil,
         * and the bound depth attachment has no preserved content (either scratch
         * depth or a depth target never written since creation/clear), discard
         * depth LOAD+STORE. On tiled GPUs (Adreno GMEM) this eliminates a full
         * 1080p unresolve+resolve (~16.6 MB/frame) on 2D/HUD composite passes. */
        if (!P->uses_depth && !(cflags & 6u) && (!zb || !zo->depth_written || depth_later))
            cflags |= 8u;
        else if (zb && (P->uses_depth || (cflags & 6u)))
            zo->depth_written = 1u;
        if (vk_ms_on()) {
            const int zkept = zb && !(cflags & 8u);
            if (zkept && smp == 1 && zo->im_stale && !(cflags & 2u)) vk_ms_move(s_vk.cmd, zo, 1);
            if (smp > 1) {
                for (u32 i = 0; i < n; i++) {
                    vk_eng_obj* const rti = &s_eobj[s_eng_bound.rt[i]];
                    if (rti->ms_stale && !(i == 0 && (cflags & 17u))) vk_ms_move(s_vk.cmd, rti, 0);
                    rti->ms_stale = 0;
                }
                if (zkept && zo->ms_stale && !(cflags & 2u)) vk_ms_move(s_vk.cmd, zo, 0);
            }
            if (zkept) { zo->ms_stale = smp == 1; zo->im_stale = smp > 1; }
            vk_cmd_after_everything(s_vk.cmd);   /* a pass on the samples follows the last one */
        }
        VkRenderPass use_rp = cflags ? vk_eng_render_pass_ex(P->rt_fmt, n, cflags) : rp;
        if (!use_rp) use_rp = rp;
        VkRenderPassBeginInfo rbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                      .renderPass = use_rp, .framebuffer = fb,
                                      .renderArea = { { 0, 0 }, { w, h } },
                                      .clearValueCount = (cflags & 7u) ? (n + 1u) : 0u,
                                      .pClearValues = (cflags & 7u) ? cvals : NULL };
        if (!(coalesce && n == 1 && zb && vk_dead_begin(rt0, cflags, &rbi))) {
            if (coalesce) vk_ptm_begin(s_vk.cmd, s_eng_bound.rt[0], cflags);
            pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        }
        if (owed) {
            const VkRect2D all = { { 0, 0 }, { w, h } };
            const float none[4] = { 0 };
            pvkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_swap.pipe);
            pvkCmdSetViewport(s_vk.cmd, 0, 1, &s_swap.vp);
            pvkCmdSetScissor(s_vk.cmd, 0, 1, &all);
            pvkCmdSetStencilReference(s_vk.cmd, VK_STENCIL_FACE_FRONT_AND_BACK, 0);
            pvkCmdSetBlendConstants(s_vk.cmd, none);
            if (s_vk.depth_bounds_ok) pvkCmdSetDepthBounds(s_vk.cmd, 0.0f, 1.0f);
            pvkCmdSetDepthBias(s_vk.cmd, 0.0f, 0.0f, 0.0f);
            pvkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_swap.layout, 0, 1, &s_swap.set, 0, NULL);
            pvkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_swap.vbuf, &s_swap.voff);
            if (s_swap.indices) {
                pvkCmdBindIndexBuffer(s_vk.cmd, s_swap.ibuf, s_swap.ioff, VK_INDEX_TYPE_UINT32);
                pvkCmdDrawIndexed(s_vk.cmd, s_swap.indices, 1, 0, 0, 0);
            } else pvkCmdDraw(s_vk.cmd, s_swap.vertices, 1, 0, 0);
        }
        s_eb.rp_begins++;
        s_eb_rp_begins++;
        if (coalesce) {
            s_eb.rp_open = 1;
            s_eb.open_rp_depth_discard = (cflags & 8u) ? 1 : 0;
            s_eb.open_rp = rp;
            s_eb.open_fb = fb;
            s_eb.bound_pipe = VK_NULL_HANDLE;
            s_eb.open_nrt = n;
            for (u32 i = 0; i < n; i++) s_eb.open_rt[i] = s_eng_bound.rt[i];
        }
    }
    const VkCommandBuffer dc = s_dead.open ? s_dead.cb : s_vk.cmd;
    if (s_dead.open && P->rs.stencil_enable) s_dead.stencil = 1;
    if (!reuse_rp || s_eb.bound_pipe != pipe) {
        pvkCmdBindPipeline(dc, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        if (coalesce) s_eb.bound_pipe = pipe;
    }
    const float sx = (rt0->guest_w && rt0->guest_w != w) ? ((float)w / (float)rt0->guest_w) : 1.0f;
    const float sy = (rt0->guest_h && rt0->guest_h != h) ? ((float)h / (float)rt0->guest_h) : 1.0f;
    VkViewport vp = { 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f };
    if (s_e2.have_vp && s_e2.vp[2] > 0.0f && s_e2.vp[3] > 0.0f) {
        vp.x = s_e2.vp[0] * sx; vp.y = s_e2.vp[1] * sy;
        vp.width = s_e2.vp[2] * sx; vp.height = s_e2.vp[3] * sy;
    }
    VkRect2D sc = { { 0, 0 }, { w, h } };
    if (s_e2.have_sc) {                       /* clamped: Vulkan rejects negative or over-size */
        u32 sx0 = (u32)(s_e2.sc[0] * sx + 0.5f), sy0 = (u32)(s_e2.sc[1] * sy + 0.5f);
        u32 sx1 = (u32)((s_e2.sc[0] + s_e2.sc[2]) * sx + 0.5f);
        u32 sy1 = (u32)((s_e2.sc[1] + s_e2.sc[3]) * sy + 0.5f);
        u32 x0 = sx0 < w ? sx0 : w, y0 = sy0 < h ? sy0 : h;
        u32 x1 = sx1 < w ? sx1 : w, y1 = sy1 < h ? sy1 : h;
        sc.offset.x = (int32_t)x0; sc.offset.y = (int32_t)y0;
        sc.extent.width = x1 > x0 ? x1 - x0 : 0; sc.extent.height = y1 > y0 ? y1 - y0 : 0;
    }
    vk_draw_dump(P, has_idx ? index_count : vertex_count, !reuse_rp, cflags, &sc, w, h);
    if ((vk_probe() & 1u) || ((vk_probe() & 128u) && s_probe_on && __builtin_popcount(s_e2.tex_mask) == 2))
        sc = (VkRect2D){ { 0, 0 }, { 1, 1 } };   /* 128: the same draws as 64, all their vertices and no pixels */
    pvkCmdSetViewport(dc, 0, 1, &vp);
    pvkCmdSetScissor(dc, 0, 1, &sc);
    pvkCmdSetStencilReference(dc, VK_STENCIL_FACE_FRONT_AND_BACK, s_e2.stencil_ref & 0xFFu);
    pvkCmdSetBlendConstants(dc, s_e2.blend_color);
    if (s_vk.depth_bounds_ok)
        pvkCmdSetDepthBounds(dc, s_e2.depth_bounds[0], s_e2.depth_bounds[1]);
    pvkCmdSetDepthBias(dc, s_e2.depth_bias[0], 0.0f, s_e2.depth_bias[1]);
    pvkCmdBindDescriptorSets(dc, VK_PIPELINE_BIND_POINT_GRAPHICS,
                             P->cube_mask ? s_e2.split_pipe_layout : s_g.pipe_layout,
                             0, 1, &set, 0, NULL);
    pvkCmdBindVertexBuffers(dc, 0, 1, &vbuf, &voff);
    if ((vk_probe() & 64u) && s_probe_on && __builtin_popcount(s_e2.tex_mask) == 2) {   /* vertex cost: one triangle per draw */
        if (index_count > 3u) index_count = 3u;
        if (vertex_count > 3u) vertex_count = 3u;
    }
    const int counted = vk_dq_begin(dc, w * h);
    if (has_idx) {
        pvkCmdBindIndexBuffer(dc, ibuf, ioff, VK_INDEX_TYPE_UINT32);
        pvkCmdDrawIndexed(dc, index_count, 1, 0, 0, 0);
        vk_draw_audit(NULL, 1, index_count);
    } else {
        pvkCmdDraw(dc, vertex_count, 1, 0, 0);
        vk_draw_audit(NULL, 0, vertex_count);
    }
    if (counted) vk_dq_end(dc);
    if (!coalesce) pvkCmdEndRenderPass(s_vk.cmd);
    if (!batched) { vk_submit_and_wait(); return; }
    s_eb.draws++;
    if (++s_eb_pending >= s_eb.max_draws) vk_eng_flush();
}

static void vk_eng_draw(void* user, rsx_topology topology, const void* vertices, u32 vertex_count,
                        u32 stride, const u32* indices, u32 index_count)
{
    vk_eng_draw_body(user, topology, vertices, vertex_count, stride, indices, index_count, NULL);
}

/* Converted-vertex cache chunks (Vekta 2062/2063). */
#define VK_VC_MAX_CHUNKS 64u
static vk_buffer s_vcc[VK_VC_MAX_CHUNKS];

static u32 vk_eng_vcache_chunk_create(void* user, u32 bytes, u8** cpu)
{
    (void)user;
    if (!cpu || !bytes) return 0;
    for (u32 i = 0; i < VK_VC_MAX_CHUNKS; i++) {
        if (s_vcc[i].buf) continue;
        if (vk_create_host_buffer(&s_vcc[i], bytes,
                                  VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) {
            vk_destroy_buffer(&s_vcc[i]);
            return 0;
        }
        *cpu = (u8*)s_vcc[i].ptr;
        return i + 1u;
    }
    return 0;
}

static void vk_eng_vcache_chunk_release(void* user, u32 chunk)
{
    (void)user;
    if (chunk && chunk <= VK_VC_MAX_CHUNKS) vk_destroy_buffer(&s_vcc[chunk - 1u]);
}

static void vk_eng_draw_cached(void* user, rsx_topology topology, u32 chunk, u32 vb_off,
                               u32 vertex_count, u32 stride, u32 ib_off, u32 index_count)
{
    if (!chunk || chunk > VK_VC_MAX_CHUNKS || !s_vcc[chunk - 1u].ptr || !stride || !vertex_count)
        return;
#ifdef __ANDROID__
    vk_flush(&s_vcc[chunk - 1u]);
    const vk_eng_src cb = { s_vcc[chunk - 1u].buf, vb_off, ib_off, (const u8*)s_vcc[chunk - 1u].ptr };
    vk_eng_draw_body(user, topology, NULL, vertex_count, stride, NULL, index_count, &cb);
#else
    const u8* base = (const u8*)s_vcc[chunk - 1u].ptr;
    vk_eng_draw_body(user, topology, base + vb_off, vertex_count, stride,
                     index_count ? (const u32*)(base + ib_off) : NULL, index_count, NULL);
#endif
}

static u64 vk_eng_commit_serial(void* user, u64* completed)
{
    (void)user;
    if (completed) {
        *completed = s_ser.done;        /* a held pass still reads its vertices */
        if ((s_dead.open || s_dead.active || s_dead.hot) && *completed >= s_dead.serial)
            *completed = s_dead.serial - 1u;
    }
    return s_ser.next;
}

static const rsx_draw_backend s_vk_engine_backend = {
    .user                 = NULL,
    .init                 = vk_eng_init,
    .shutdown             = vk_eng_shutdown,
    .submit_and_wait      = vk_eng_submit_and_wait,
    .texture_create       = vk_eng_texture_create,
    .texture_upload       = vk_eng_texture_upload,
    .texture_release      = vk_eng_texture_release,
    .color_target_create  = vk_eng_color_target_create,
    .color_target_release = vk_eng_color_target_release,
    .surface_view         = vk_eng_surface_view,
    .depth_target_create  = vk_eng_depth_target_create,
    .depth_target_release = vk_eng_depth_target_release,
    .depth_snapshot       = vk_eng_depth_snapshot,
    .color_snapshot       = vk_eng_color_snapshot,
    .tile_transition      = vk_eng_tile_transition,
    .pipeline_create      = vk_eng_pipeline_create,
    .pipeline_release     = vk_eng_pipeline_release,
    .set_opaque_units     = vk_eng_set_opaque_units,
    .pipeline_position_program = vk_eng_pipeline_position_program,
    .bind_targets         = vk_eng_bind_targets,
    .bind_pipeline        = vk_eng_bind_pipeline,
    .bind_vs_constants    = vk_eng_bind_vs_constants,
    .bind_ps_constants    = vk_eng_bind_ps_constants,
    .bind_textures        = vk_eng_bind_textures,
    .bind_vertex_textures = vk_eng_bind_vertex_textures,
    .set_viewport         = vk_eng_set_viewport,
    .set_scissor          = vk_eng_set_scissor,
    .set_stencil_ref      = vk_eng_set_stencil_ref,
    .set_depth_bounds     = vk_eng_set_depth_bounds,
    .set_depth_bias       = vk_eng_set_depth_bias,
    .set_blend_color      = vk_eng_set_blend_color,
    .draw                 = vk_eng_draw,
    .clear_color          = vk_eng_clear_color,
    .clear_depth_stencil  = vk_eng_clear_depth_stencil,
    .present              = vk_eng_present,
    .readback             = vk_eng_readback,
    .depth_readback       = vk_eng_depth_readback,
    .color_target_write   = vk_eng_color_target_write,
    .depth_target_write   = vk_eng_depth_target_write,
    /* Every draw and every upload submits and waits, so an upload runs after
     * each earlier draw that sampled the old bytes has completed. */
    .texture_upload_ordered = 1,
    .vcache_chunk_create  = vk_eng_vcache_chunk_create,
    .vcache_chunk_release = vk_eng_vcache_chunk_release,
    .draw_cached          = vk_eng_draw_cached,
    .commit_serial        = vk_eng_commit_serial,
};

static rsx_backend s_vulkan_backend = {
    .userdata           = &s_vk,
    .set_render_target  = vk_cb_track_state,
    .set_vertex_attribs = vk_cb_track_state,
    .set_depth_stencil  = vk_cb_track_state,
    .clear              = vk_cb_clear,
    .draw_arrays        = vk_cb_draw_arrays,
    .draw_indexed       = vk_cb_draw_indexed,
    .bind_texture       = vk_cb_bind_texture,
    .present            = vk_cb_present,
};

/* Pipeline cache: loads from PS3RECOMP_VK_PIPELINE_CACHE or
 * ./ps3recomp_pipeline.cache (replay cwd = state/). Cuts hitch cost on
 * repeated CreateGraphicsPipelines for the same shader variants. */
static const char* vk_pipe_cache_path(void)
{
    const char* e = getenv("PS3RECOMP_VK_PIPELINE_CACHE");
    if (e && e[0] && e[0] != '0') return e;
    return "ps3recomp_pipeline.cache";
}

static void vk_pipe_cache_load(void)
{
    const char* path = vk_pipe_cache_path();
    size_t n = 0;
    void* bytes = NULL;
    FILE* f = fopen(path, "rb");
    if (f) {
        if (fseek(f, 0, SEEK_END) == 0) {
            long sz = ftell(f);
            if (sz > 0 && sz < (32L << 20)) {
                n = (size_t)sz;
                bytes = malloc(n);
                if (bytes && fseek(f, 0, SEEK_SET) == 0 && fread(bytes, 1, n, f) == n) {
                    /* keep */
                } else { free(bytes); bytes = NULL; n = 0; }
            }
        }
        fclose(f);
    }
    VkPipelineCacheCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
        .initialDataSize = n, .pInitialData = bytes,
    };
    if (pvkCreatePipelineCache(s_vk.device, &ci, NULL, &s_vk.pipe_cache) != VK_SUCCESS) {
        s_vk.pipe_cache = VK_NULL_HANDLE;
        VK_LOG("pipeline cache: create failed\n");
    } else {
        VK_LOG("pipeline cache: %s (%zu bytes initial)\n", path, n);
    }
    free(bytes);
}

static void vk_pipe_cache_save(void)
{
    if (!s_vk.device || !s_vk.pipe_cache || !pvkGetPipelineCacheData) return;
    size_t n = 0;
    if (pvkGetPipelineCacheData(s_vk.device, s_vk.pipe_cache, &n, NULL) != VK_SUCCESS || !n) return;
    void* bytes = malloc(n);
    if (!bytes) return;
    if (pvkGetPipelineCacheData(s_vk.device, s_vk.pipe_cache, &n, bytes) == VK_SUCCESS) {
        const char* path = vk_pipe_cache_path();
        /* Under another name first: the app can be killed at any time. */
        static u32 turn;
        char tmp[700];
        snprintf(tmp, sizeof tmp, "%s.%u.tmp", path, __atomic_fetch_add(&turn, 1, __ATOMIC_RELAXED) & 1u);
        FILE* f = fopen(tmp, "wb");
        if (f) {
            const int ok = fwrite(bytes, 1, n, f) == n;
            if (fclose(f) == 0 && ok && rename(tmp, path) == 0) VK_LOG("pipeline cache: saved %zu bytes to %s\n", n, path);
            else remove(tmp);
        }
    }
    free(bytes);
}

void rsx_vulkan_backend_flush_pipeline_cache(void)
{
    vk_pipe_cache_save();
}

/* ---------------------------------------------------------------------------
 * Public entry points
 * -------------------------------------------------------------------------*/
static int vk_init_all(u32 width, u32 height, const char* title)
{
    memset(s_experimental_linear_tiles, 0, sizeof s_experimental_linear_tiles);
    memset(s_experimental_linear_tile_bound, 0, sizeof s_experimental_linear_tile_bound);
    pthread_mutex_init(&s_vk.queue_mu, NULL);
    pthread_mutex_init(&s_vk.present_mu, NULL);
    s_vk.width  = width  ? width  : 1280;
    s_vk.height = height ? height : 720;
    s_vk.dump_path = getenv("PS3RECOMP_VK_DUMP");
    /* Writing a full frame to disk on every present costs more than the
     * present itself and slows a title enough to change what it does; a
     * live title wants one now and then, not all of them. */
    { const char* e = getenv("PS3RECOMP_VK_DUMP_EVERY");
      s_vk.dump_every = (e && atoi(e) > 0) ? (u32)atoi(e) : 1; }
    { s_vk.fps_on = gfx_live(GFX_FPS_LOG);
      metal_frame_rate_reset(&s_vk.fps, vk_now_seconds()); }

    vk_window_open(title);           /* no-op unless PS3RECOMP_VK_WINDOW is set */
    /* The offscreen target takes the output's aspect, so a wide picture is
     * rendered wide instead of being scaled up from 16:9. */
    { int ow = (int)s_vk.width, oh = (int)s_vk.height;
      if (s_vk.windowed && s_vk.window) vk_window_drawable_size(&ow, &oh);
      ultrawide_set_output(ow, oh);
      s_vk.width = (u32)ultrawide_render_width((int)s_vk.height); }
    if (vk_load_library()) return -1;

    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                              .pApplicationName = "ps3recomp", .pEngineName = "ps3recomp RSX",
                              .apiVersion = VK_API_VERSION_1_0 };
    VkInstanceCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                .pApplicationInfo = &app };
    if (s_vk.windowed) {
        s_vk.inst_ext_count = perf_overlay_vk_instance_extensions(pvkGetInstanceProcAddr, s_vk.inst_exts,
                                                                  s_vk.inst_ext_count, 16);
        ci.enabledExtensionCount   = s_vk.inst_ext_count;
        ci.ppEnabledExtensionNames = s_vk.inst_exts;
    }
    VkResult ir = pvkCreateInstance(&ci, NULL, &s_vk.instance);
    if (ir != VK_SUCCESS && s_vk.windowed) {
        vk_window_drop("vkCreateInstance with the surface extensions failed");
        ci.enabledExtensionCount = 0;
        ci.ppEnabledExtensionNames = NULL;
        ir = pvkCreateInstance(&ci, NULL, &s_vk.instance);
    }
    if (ir != VK_SUCCESS) { VK_LOG("vkCreateInstance failed (VkResult %d)\n", (int)ir); return -1; }
    if (vk_load_instance_functions()) return -1;
    if (s_vk.windowed) {
        if (vk_load_wsi_instance_functions()) {
            vk_window_drop("the driver has no surface functions");
        } else if (vk_create_window_surface()) {
            char why[256];
            snprintf(why, sizeof why, "window surface creation failed: %s", vk_window_error());
            vk_window_drop(why);
        }
    }
    if (vk_pick_device()) {
        if (!s_vk.windowed) return -1;
        vk_window_drop("no device can present to the window");
        if (vk_pick_device()) return -1;
    }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                    .queueFamilyIndex = s_vk.queue_family,
                                    .queueCount = 1, .pQueuePriorities = &prio };
    static const char* dev_exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    /* DXT (BC1-3) is how PS3 titles ship most textures; Vulkan gates it
     * behind a feature, enabled only when the device reports it. */
    VkPhysicalDeviceFeatures have, want;
    memset(&want, 0, sizeof want);
    pvkGetPhysicalDeviceFeatures(s_vk.phys, &have);
    want.textureCompressionBC = have.textureCompressionBC;
    want.samplerAnisotropy = have.samplerAnisotropy;
    want.occlusionQueryPrecise = have.occlusionQueryPrecise;   /* PS3RECOMP_VK_DRAW_DUMP only */
    s_vk.aniso_ok = have.samplerAnisotropy ? 1 : 0;
    {
        VkPhysicalDeviceProperties props;
        pvkGetPhysicalDeviceProperties(s_vk.phys, &props);
        s_vk.aniso_hw_max = s_vk.aniso_ok ? props.limits.maxSamplerAnisotropy : 1.0f;
        vk_settings_aniso();
    }
    s_vk.strict = gfx_flag("PS3RECOMP_RSX_STRICT");
    gfx_report("strict", s_vk.strict, s_vk.strict, "");
    vk_settings_batches();
    want.sampleRateShading = have.sampleRateShading;
    s_vk.sample_shading_ok = have.sampleRateShading ? 1 : 0;
    s_vk.sample_shading = have.sampleRateShading && s_vk.quality == GFX_QUALITY_ULTRA;
    /* User clip planes (rsx_vp_apply_user_clip) write ClipDistance. */
    want.shaderClipDistance = have.shaderClipDistance;
    s_vk.bc_ok = have.textureCompressionBC ? 1 : 0;
    VK_LOG("BC texture compression: supported=%u, using_native=%u\n",
           have.textureCompressionBC ? 1u : 0u, s_vk.bc_ok ? 1u : 0u);
    /* The depth bounds test: a deferred renderer bounds its light pass to
     * the geometry and its sky to the far plane with it. Optional in
     * Vulkan; without it the test stays off, as before. */
    want.depthBounds = have.depthBounds;
    s_vk.depth_bounds_ok = have.depthBounds ? 1 : 0;
    VK_LOG("depth bounds: supported=%u, enabled=%u\n",
           have.depthBounds ? 1u : 0u, s_vk.depth_bounds_ok ? 1u : 0u);
    /* SET_ZMIN_MAX_CONTROL's depth clamp (rs->depth_clamp). Optional too;
     * without it such draws are clipped, as before. */
    want.depthClamp = have.depthClamp;
    s_vk.depth_clamp_ok = have.depthClamp ? 1 : 0;
    /* Per-target colour mask and blend enable (an MRT set's targets B..D
     * have their own); without it every target takes target A's. */
    want.independentBlend = have.independentBlend;
    s_vk.indep_blend_ok = have.independentBlend ? 1 : 0;
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                               .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                               .enabledExtensionCount = s_vk.windowed ? 1u : 0u,
                               .ppEnabledExtensionNames = s_vk.windowed ? dev_exts : NULL,
                               .pEnabledFeatures = &want };
    VK_CHECK(pvkCreateDevice(s_vk.phys, &dci, NULL, &s_vk.device), "vkCreateDevice");
    if (vk_load_device_functions()) return -1;
    if (s_vk.windowed && vk_load_wsi_device_functions())
        vk_window_drop("the driver has no swapchain functions");
    /* For the video memory only: PerfOverlay.java shows the panel. A render pass of its own
     * on the swapchain takes a tiled GPU about a millisecond. */
    if (s_vk.windowed) perf_overlay_vk_init(pvkGetInstanceProcAddr, s_vk.instance, s_vk.phys, s_vk.device);
    pvkGetDeviceQueue(s_vk.device, s_vk.queue_family, 0, &s_vk.queue);
    vk_pipe_cache_load();

    VkCommandPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                    .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                    .queueFamilyIndex = s_vk.queue_family };
    VK_CHECK(pvkCreateCommandPool(s_vk.device, &pci, NULL, &s_vk.pool), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo cai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                        .commandPool = s_vk.pool,
                                        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                        .commandBufferCount = 1 };
    VK_CHECK(pvkAllocateCommandBuffers(s_vk.device, &cai, &s_vk.cmd), "vkAllocateCommandBuffers");
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VK_CHECK(pvkCreateFence(s_vk.device, &fci, NULL, &s_vk.fence), "vkCreateFence");
    /* The present's own (see vk_state). */
    VK_CHECK(pvkCreateCommandPool(s_vk.device, &pci, NULL, &s_vk.present_pool), "vkCreateCommandPool");
    cai.commandPool = s_vk.present_pool;
    cai.commandBufferCount = VK_PRESENT_SLOTS;
    VK_CHECK(pvkAllocateCommandBuffers(s_vk.device, &cai, s_vk.present_cmds), "vkAllocateCommandBuffers");
    cai.commandBufferCount = 1;
    for (u32 i = 0; i < VK_PRESENT_SLOTS; i++)
        VK_CHECK(pvkCreateFence(s_vk.device, &fci, NULL, &s_vk.present_fences[i]), "vkCreateFence");
    s_vk.present_slot = 0;
    s_vk.present_cmd = s_vk.present_cmds[0];
    s_vk.present_fence = s_vk.present_fences[0];
    VK_CHECK(pvkCreateFence(s_vk.device, &fci, NULL, &s_vk.window_fence), "vkCreateFence");

    if (vk_pick_depth_format()) return -1;
    vk_ms_pick();
    if (vk_create_image(&s_vk.color, VK_FORMAT_R8G8B8A8_UNORM, s_vk.width, s_vk.height,
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return -1;
    if (vk_create_image(&s_vk.depth, s_vk.depth_format, s_vk.width, s_vk.height,
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, s_vk.depth_aspect)) return -1;
    if (vk_create_host_buffer(&s_vk.readback, (VkDeviceSize)s_vk.width * s_vk.height * 4u,
                              VK_BUFFER_USAGE_TRANSFER_DST_BIT)) return -1;
    if (vk_create_render_pass()) return -1;
    if (vk_create_pipeline_objects()) return -1;
    if (vk_guest_init()) {
        VK_LOG("guest programs: setup failed, fixed-function path only\n");
        vk_guest_shutdown();
    }

    /* Both targets UNDEFINED -> GENERAL once. Colour starts opaque black so a
     * present before the first clear reads defined memory; depth starts at
     * the FAR plane, not zero -- zero is the near plane, and a guest that
     * enables LESS before its first depth clear would draw nothing (the
     * null backend makes the same choice). */
    if (vk_begin()) return -1;
    vk_barrier_image(s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
    vk_barrier_image(s_vk.depth.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_UNDEFINED);
    VkClearColorValue black = { .float32 = { 0.0f, 0.0f, 0.0f, 1.0f } };
    VkClearDepthStencilValue far_plane = { 1.0f, 0 };
    VkImageSubresourceRange cr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImageSubresourceRange dr = { s_vk.depth_aspect, 0, 1, 0, 1 };
    pvkCmdClearColorImage(s_vk.cmd, s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &cr);
    pvkCmdClearDepthStencilImage(s_vk.cmd, s_vk.depth.img, VK_IMAGE_LAYOUT_GENERAL, &far_plane, 1, &dr);
    if (vk_submit_and_wait()) return -1;

    if (s_vk.windowed) {
        VkSemaphoreCreateInfo semi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        if (pvkCreateSemaphore(s_vk.device, &semi, NULL, &s_vk.sem_acquire) != VK_SUCCESS ||
            vk_create_swapchain())
            vk_window_drop("the swapchain could not be created");
    }
    return 0;
}

int rsx_vulkan_backend_init(u32 width, u32 height, const char* title)
{
    memset(&s_vk, 0, sizeof s_vk);
    if (vk_init_all(width, height, title)) {
        rsx_vulkan_backend_shutdown();
        return -1;
    }
    /* One path at a time: the FIFO walker feeds both the rsx_state vtable
     * and the register-file engine, so registering both would record every
     * draw twice (the rule the Metal backend's init follows).
     *
     * With guest programs on, the engine is the default -- as it became
     * Metal's once every host mode passed through it. It builds every
     * pipeline from the guest's programs, so without them it has nothing to
     * draw with, and the vtable's fixed-function path stays the default.
     * Either way PS3RECOMP_RSX_ENGINE=dispatch|vtable overrides. */
    rsx_draw_engine_set_backend(&s_vk_engine_backend);
    rsx_draw_engine_set_default(s_g.on ? 1 : 0);
    if (rsx_draw_engine_enabled() && rsx_draw_engine_init(s_vk.width, s_vk.height) == 0)
        { s_vk.eng_active = 1; vk_sm_start(); vk_as_start(); }
    else
        rsx_set_backend(&s_vulkan_backend);
    VK_LOG("%s path\n", s_vk.eng_active ? "register-file draw engine" : "vtable");
    /* PS3RECOMP_RSX_PRESENT_THREAD has a Vulkan half on the engine path only
     * (vk_pt_start, from vk_eng_init). */
    if (!s_vk.eng_active && rsx_present_thread_requested())
        rsx_present_thread_unsupported("vulkan", "the vtable path");
    VK_LOG("offscreen target %ux%u ready, depth format %d (%s)\n",
           s_vk.width, s_vk.height, (int)s_vk.depth_format, title ? title : "");
    return 0;
}

static double vk_hold_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

void rsx_vulkan_backend_shutdown(void)
{
    rsx_vulkan_backend_present_finish();   /* a host that began one and quit */
    vk_ap_stop();
    if (s_vk.fps_on) {
        pthread_mutex_lock(&s_vk.present_mu);
        vk_fps_report(1);
        s_vk.fps_on = 0;
        pthread_mutex_unlock(&s_vk.present_mu);
    }
    if (rsx_get_backend() == &s_vulkan_backend) rsx_set_backend(NULL);
    if (s_vk.eng_active) { rsx_draw_engine_shutdown(); s_vk.eng_active = 0; }
    rsx_draw_engine_set_backend(NULL);
    if (s_vk.windowed && s_vk.swapchain && s_vk.presented && s_vk.hold_seconds > 0.0) {
        VK_LOG("holding the last frame on screen for %.1f s "
               "(Esc or closing the window ends it early)\n", s_vk.hold_seconds);
        const double end = vk_hold_now() + s_vk.hold_seconds;
        while (s_vk.windowed && vk_hold_now() < end) {
            if (rsx_vulkan_backend_pump_messages() != 0) break;
            vk_present_window();         /* FIFO: paced by the display */
        }
    }
    if (s_vk.windowed || s_vk.window) vk_window_drop(NULL);
    if (s_vk.device) {
        vk_device_idle();
        vk_sm_shutdown();
        vk_tm_shutdown();
        perf_overlay_vk_shutdown();
        vk_guest_shutdown();
        for (int i = 0; i < VK_PIPELINE_SLOTS; i++)
            if (s_vk.pipelines[i]) pvkDestroyPipeline(s_vk.device, s_vk.pipelines[i], NULL);
        if (s_vk.pipe_layout) pvkDestroyPipelineLayout(s_vk.device, s_vk.pipe_layout, NULL);
        if (s_ptm.pool) { pvkDestroyQueryPool(s_vk.device, s_ptm.pool, NULL); s_ptm.pool = VK_NULL_HANDLE; s_ptm.on = -1; }
        if (s_gt.pool) { pvkDestroyQueryPool(s_vk.device, s_gt.pool, NULL); s_gt.pool = VK_NULL_HANDLE; s_gt.on = -1; }
        if (s_vk.desc_pool)   pvkDestroyDescriptorPool(s_vk.device, s_vk.desc_pool, NULL);
        if (s_vk.set_layout)  pvkDestroyDescriptorSetLayout(s_vk.device, s_vk.set_layout, NULL);
        if (s_vk.sampler)     pvkDestroySampler(s_vk.device, s_vk.sampler, NULL);
        for (u32 i = 0; i < s_vk.samp_count; i++)
            pvkDestroySampler(s_vk.device, s_vk.samp_cache[i].s, NULL);
        if (s_vk.vs)          pvkDestroyShaderModule(s_vk.device, s_vk.vs, NULL);
        if (s_vk.fs)          pvkDestroyShaderModule(s_vk.device, s_vk.fs, NULL);
        if (s_vk.framebuffer) pvkDestroyFramebuffer(s_vk.device, s_vk.framebuffer, NULL);
        if (s_vk.render_pass) pvkDestroyRenderPass(s_vk.device, s_vk.render_pass, NULL);
        for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) vk_destroy_image(&s_vk.tex[u]);
        vk_destroy_image(&s_vk.dummy);
        vk_destroy_image(&s_vk.depth);
        vk_destroy_image(&s_vk.color);
        vk_destroy_buffer(&s_vk.vertices);
        vk_destroy_buffer(&s_vk.readback);
        if (s_vk.fence) pvkDestroyFence(s_vk.device, s_vk.fence, NULL);
        if (s_vk.pool)  pvkDestroyCommandPool(s_vk.device, s_vk.pool, NULL);
        for (u32 i = 0; i < VK_PRESENT_SLOTS; i++) {
            if (s_vk.present_fences[i]) pvkDestroyFence(s_vk.device, s_vk.present_fences[i], NULL);
            if (s_vk.present_acquire[i]) pvkDestroySemaphore(s_vk.device, s_vk.present_acquire[i], NULL);
        }
        if (s_vk.window_fence)  pvkDestroyFence(s_vk.device, s_vk.window_fence, NULL);
        if (s_vk.present_pool)  pvkDestroyCommandPool(s_vk.device, s_vk.present_pool, NULL);
        for (u32 i = 0; i < VK_VC_MAX_CHUNKS; i++)
            if (s_vcc[i].buf) vk_destroy_buffer(&s_vcc[i]);
        vk_pipe_cache_save();
        if (s_vk.pipe_cache) pvkDestroyPipelineCache(s_vk.device, s_vk.pipe_cache, NULL);
        pvkDestroyDevice(s_vk.device, NULL);
    }
    if (s_vk.instance && pvkDestroyInstance) pvkDestroyInstance(s_vk.instance, NULL);
#ifdef _WIN32
    if (s_vk.lib) FreeLibrary((HMODULE)s_vk.lib);
#else
    if (s_vk.lib) dlclose(s_vk.lib);
#endif
    free(s_vk.cpu_verts);
    pthread_mutex_destroy(&s_vk.queue_mu);
    pthread_mutex_destroy(&s_vk.present_mu);
    memset(&s_vk, 0, sizeof s_vk);
}

int rsx_vulkan_backend_pump_messages(void)
{
#ifdef _WIN32
    /* The message queue belongs to the thread that created the window: the
     * host pumps from that thread, as for the D3D12 backend. */
    if (!s_vk.windowed) return 0;
    MSG msg;
    int quit = 0;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) { quit = 1; continue; }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return (quit || s_vk.window_closed || auto_gfx_finished()) ? -1 : 0;
#else
    if (!s_vk.windowed) return 0;
    int quit = 0;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) quit = 1;
        else if (online_text_sdl_event(&e)) continue;
        else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) quit = 1;
        else if (e.type == SDL_KEYDOWN && perf_overlay_sdl_event(&e)) continue;
        else if (e.type == SDL_APP_DIDENTERFOREGROUND || e.type == SDL_APP_DIDENTERBACKGROUND) {
#ifdef __ANDROID__
            if (e.type == SDL_APP_DIDENTERFOREGROUND) s_vk_new_window = 1;
#endif
            s_vk_resized = 1;
        }
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && s_vk.window &&
                 (e.key.keysym.sym == SDLK_F11 ||
                  (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)))) {
            /* Borderless fullscreen on the window's display, and back. */
            const int full = (SDL_GetWindowFlags(s_vk.window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
            if (SDL_SetWindowFullscreen(s_vk.window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP) == 0)
                SDL_ShowCursor(full ? SDL_ENABLE : SDL_DISABLE);
            s_vk_resized = 1;
        } else if (e.type == SDL_WINDOWEVENT &&
                   (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESTORED ||
                    e.window.event == SDL_WINDOWEVENT_MAXIMIZED)) {
            s_vk_resized = 1;
        }
    }
    return quit || auto_gfx_finished() ? -1 : 0;
#endif
}

void rsx_vulkan_backend_present(void)
{
    rsx_vulkan_backend_present_begin();
    rsx_vulkan_backend_present_finish();
}

void rsx_vulkan_backend_present_begin(void)
{
    if (!s_vk.device) return;
    s_vk.present_split = 1;
    if (s_vk.eng_active) rsx_draw_engine_present();
    else                 vk_cb_present(&s_vk, 0);
    s_vk.present_split = 0;
}

void rsx_vulkan_backend_present_finish(void)
{
    if (!s_vk.device) return;
    pthread_mutex_lock(&s_vk.present_mu);
    vk_present_complete_locked();
    pthread_mutex_unlock(&s_vk.present_mu);
}

u32 rsx_vulkan_backend_presented_center(void)
{
    /* Only a read-back present keeps the centre pixel. */
    return s_vk.present_readback_count ? (0xFF000000u | s_vk.last_center) : 0u;
}

u32 rsx_vulkan_backend_debug_color(void) { return s_vk.clear_argb; }

u32 rsx_vulkan_backend_readback_center(void)
{
    if (s_vk.eng_active) return rsx_draw_engine_readback_center();
    return s_vk.presented ? (0xFF000000u | s_vk.last_center) : 0u;
}

u32 rsx_vulkan_backend_guest_draws(void)
{
    return s_vk.eng_active ? rsx_draw_engine_guest_draws() : s_g.last_draws;
}

int rsx_vulkan_backend_depth_bounds(void)
{
    return s_vk.eng_active && s_vk.depth_bounds_ok;
}

#endif /* !_WIN32 || PS3RECOMP_RSX_VULKAN */
