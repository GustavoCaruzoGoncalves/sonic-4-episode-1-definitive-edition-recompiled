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
#include "rsx_draw_engine.h"
#include "rsx_prep.h"
#include "metal_frame_rate.h"   /* portable bounded present-rate statistics */
#include "rsx_present_thread.h"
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
#include "quick_menu.h"
#include "online_text_host.h"
#include "graphics_settings.h"
#include "auto_graphics.h"
#include "perf_overlay_vk.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#ifndef _WIN32
/* Async SPIR-V/pipeline workers were written against Win32 threads, critical
 * sections and condition variables. POSIX hosts already ship the same names
 * through win32_compat, so the Windows worker path can run unchanged. */
#include "../../runtime/platform/win32_compat.h"
#endif

/* ---------------------------------------------------------------------------
 * Run-time loaded entry points (Vulkan 1.0 core only)
 * -------------------------------------------------------------------------*/
#define VK_GLOBAL_FNS(X) X(vkCreateInstance)
#define VK_INSTANCE_FNS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) \
    X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceFormatProperties) \
    X(vkGetPhysicalDeviceFeatures) \
    X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkEnumerateDeviceExtensionProperties)
#define VK_DEVICE_FNS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkFreeDescriptorSets) \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) \
    X(vkInvalidateMappedMemoryRanges) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) \
    X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) X(vkQueueSubmit) \
    X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) \
    X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkResetDescriptorPool) \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
    X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkGetPipelineCacheData) \
    X(vkMergePipelineCaches) \
    X(vkCreateSampler) X(vkDestroySampler) \
    X(vkCmdPipelineBarrier) X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) \
    X(vkCmdCopyImageToBuffer) X(vkCmdCopyBufferToImage) X(vkCmdCopyImage) \
    X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdBindPipeline) \
    X(vkCmdBindVertexBuffers) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) \
    X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdDraw) \
    X(vkCmdSetStencilReference) X(vkCmdSetDepthBounds) X(vkCmdSetDepthBias) X(vkCmdSetBlendConstants) \
    X(vkCmdBindIndexBuffer) X(vkCmdDrawIndexed) \
    X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkCmdBlitImage) \
    X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdResetQueryPool) \
    X(vkCmdWriteTimestamp) X(vkGetQueryPoolResults)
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
    int              depth_bounds_ok; /* depthBounds enabled                */
    int              depth_clamp_ok;  /* depthClamp enabled                 */
    int              indep_blend_ok;  /* independentBlend: per-target MRT state */
    int              aniso_ok;        /* samplerAnisotropy enabled          */
    int              sample_shading_ok;/* sampleRateShading enabled         */
    float            aniso_hw_max;    /* device limits.maxSamplerAnisotropy */
    int              aniso_req;       /* PS3RECOMP_VK_ANISO: 0=Auto, 2..16  */
    float            aniso_applied;   /* effective forced aniso (0=Auto)    */
    u64              aniso_samplers_created;
    u64              aniso_game_samplers;
    int              shader_async_on; /* PS3RECOMP_VK_SHADER_MODE=async     */
    int              shader_quality;  /* PS3RECOMP_VK_SHADER_QUALITY 0..3   */
    int              strict_mode;     /* PS3RECOMP_RSX_STRICT=1             */
    VkSampleCountFlags    msaa_hw_mask; /* color & depth MSAA hardware mask */
    VkSampleCountFlagBits msaa_samples; /* active MSAA sample count (1..8)  */
    int                   msaa_req;     /* requested MSAA (0=off/auto,2,4,8)*/
    int                   msaa_auto;    /* 1 when PS3RECOMP_VK_MSAA=auto    */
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

static int vk_create_image_samples(vk_image* im, VkFormat fmt, u32 w, u32 h, u32 levels,
                                   VkSampleCountFlagBits samples,
                                   VkImageUsageFlags usage, VkImageAspectFlags aspect)
{
    if (!levels) levels = 1;
    if (!samples) samples = VK_SAMPLE_COUNT_1_BIT;
    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = fmt, .extent = { w, h, 1 }, .mipLevels = levels, .arrayLayers = 1,
        .samples = samples, .tiling = VK_IMAGE_TILING_OPTIMAL,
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
    return vk_create_image_samples(im, fmt, w, h, levels, VK_SAMPLE_COUNT_1_BIT, usage, aspect);
}

static int vk_create_image(vk_image* im, VkFormat fmt, u32 w, u32 h,
                           VkImageUsageFlags usage, VkImageAspectFlags aspect)
{
    return vk_create_image_levels(im, fmt, w, h, 1, usage, aspect);
}

static void vk_present_wait_gpu(void);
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
static int s_eb_rp_open;
static VkRenderPass  s_eb_rp;
static VkFramebuffer s_eb_fb;
static u32 s_eb_rp_w, s_eb_rp_h;
static void vk_eb_end_rp(void)
{
    if (s_eb_rp_open) {
        pvkCmdEndRenderPass(s_vk.cmd);
        s_eb_rp_open = 0;
        s_eb_rp = VK_NULL_HANDLE;
        s_eb_fb = VK_NULL_HANDLE;
        s_eb_rp_w = s_eb_rp_h = 0;
    }
}
static void vk_eng_flush(void);
static int vk_eb_active(void);       /* batching decided on and on */
static u32 vk_eb_max(void);
static void vk_eb_recorded(void);   /* one more command in the open batch */
static void vk_eb_release(void);    /* engine shutdown: rings and pool */
static int vk_eb_upload(VkImage img, VkBufferImageCopy* region, const void* src, size_t tight,
                        u32 rows, u32 row_bytes);   /* -2: not batched, do it the old way */

static void vk_destroy_image(vk_image* im)
{
    if (s_eb_pending) vk_eng_flush();
    /* Never under a present's copy that may still read it. */
    if (im->img) vk_present_wait_gpu();
    if (im->view) pvkDestroyImageView(s_vk.device, im->view, NULL);
    if (im->img)  pvkDestroyImage(s_vk.device, im->img, NULL);
    if (im->mem)  pvkFreeMemory(s_vk.device, im->mem, NULL);
    memset(im, 0, sizeof *im);
}

static int vk_create_host_buffer(vk_buffer* b, VkDeviceSize size, VkBufferUsageFlags usage)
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
    /* The first HOST_VISIBLE|HOST_COHERENT type is often uncached
     * write-combined memory (NVIDIA Linux type 2, RADV GTT). memcpy into
     * that mapping dominated Splash Hill drain on this machine (~12 ms/frame
     * of vertex/index/uniform copies). Prefer HOST_CACHED whenever the CPU
     * reads or writes the buffer; GPU reads of the rewritten rings still go
     * through the host mapping. Reads of a non-coherent cached type
     * invalidate; writes currently require a coherent type because
     * vkFlushMappedMemoryRanges is not loaded. */
    const VkMemoryPropertyFlags cached = vis | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    const int readback = usage == VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vk_find_memory_type(req.memoryTypeBits, cached | coh, &type) == 0) b->coherent = 1;
    else if (readback && vk_find_memory_type(req.memoryTypeBits, cached, &type) == 0) b->coherent = 0;
    else if (vk_find_memory_type(req.memoryTypeBits, coh, &type) == 0) b->coherent = 1;
    else if (vk_find_memory_type(req.memoryTypeBits, vis, &type) == 0) b->coherent = 0;
    else { VK_LOG("no host-visible memory for a buffer\n"); return -1; }
    {
        static int logged;
        if (!logged) {
            logged = 1;
            VK_LOG("host buffer memory type %u flags=0x%x\n", type,
                   s_vk.memprops.memoryTypes[type].propertyFlags);
        }
    }
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = req.size, .memoryTypeIndex = type };
    VK_CHECK(pvkAllocateMemory(s_vk.device, &mai, NULL, &b->mem), "vkAllocateMemory(buffer)");
    VK_CHECK(pvkBindBufferMemory(s_vk.device, b->buf, b->mem, 0), "vkBindBufferMemory");
    VK_CHECK(pvkMapMemory(s_vk.device, b->mem, 0, VK_WHOLE_SIZE, 0, &b->ptr), "vkMapMemory");
    b->size = size;
    return 0;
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

/* Host writes to non-coherent memory need a flush; there is no
 * vkFlushMappedMemoryRanges loaded, so writes only ever go to coherent
 * buffers (every desktop/L4T driver exposes one). Reads invalidate. */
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
static VkResult vk_queue_submit(const VkSubmitInfo* si, VkFence fence)
{
    pthread_mutex_lock(&s_vk.queue_mu);
    const VkResult r = pvkQueueSubmit(s_vk.queue, 1, si, fence);
    pthread_mutex_unlock(&s_vk.queue_mu);
    return r;
}

static VkResult vk_queue_present(const VkPresentInfoKHR* pi)
{
    pthread_mutex_lock(&s_vk.queue_mu);
    const VkResult r = pvkQueuePresentKHR(s_vk.queue, pi);
    pthread_mutex_unlock(&s_vk.queue_mu);
    return r;
}

/* Present-phase profiler: logs only frames whose present exceeds 8 ms, so a
 * periodic hitch can be attributed to slot wait, acquire, submit or present. */
static int vk_present_prof_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("PS3RECOMP_PRESENT_PROF");
        on = (e && *e && *e != '0') ? 1 : 0;
    }
    return on;
}
static uint64_t s_pp_wait_us, s_pp_slot_us, s_pp_acq_us, s_pp_sub_us, s_pp_present_us, s_pp_fence_us, s_pp_window_us;
static uint64_t s_pp_flush_us, s_pp_lock_us, s_pp_get_us, s_pp_record_us, s_pp_begin_us, s_pp_finish_us;
static uint64_t s_pp_flock_us, s_pp_read_us;
static int s_pp_inflight, s_pp_direct;
static void vk_present_prof_reset(void)
{
    s_pp_wait_us = s_pp_slot_us = s_pp_acq_us = s_pp_sub_us = s_pp_present_us = s_pp_fence_us = s_pp_window_us = 0;
    s_pp_flush_us = s_pp_lock_us = s_pp_get_us = s_pp_record_us = s_pp_begin_us = s_pp_finish_us = 0;
    s_pp_flock_us = s_pp_read_us = 0;
    s_pp_inflight = s_pp_direct = 0;
}
static void vk_present_prof_report(const char* path, uint64_t t0)
{
    if (!vk_present_prof_on() || !t0) return;
    const uint64_t total = rsx_prep_now_us() - t0;
    if (total < 8000ull) return;
    const uint64_t accounted = s_pp_wait_us + s_pp_flush_us + s_pp_lock_us + s_pp_get_us + s_pp_record_us
        + s_pp_slot_us + s_pp_acq_us + s_pp_sub_us + s_pp_present_us + s_pp_fence_us + s_pp_window_us;
    fprintf(stderr,
            "[present-prof] path=%s total_us=%llu begin_us=%llu finish_us=%llu flush_us=%llu wait_us=%llu get_us=%llu lock_us=%llu record_us=%llu slot_us=%llu acq_us=%llu sub_us=%llu present_us=%llu fence_us=%llu window_us=%llu flock_us=%llu read_us=%llu inflight=%d direct=%d unaccounted_us=%llu presented=%u readbacks=%u directs=%u\n",
            path, (unsigned long long)total,
            (unsigned long long)s_pp_begin_us, (unsigned long long)s_pp_finish_us,
            (unsigned long long)s_pp_flush_us, (unsigned long long)s_pp_wait_us,
            (unsigned long long)s_pp_get_us, (unsigned long long)s_pp_lock_us,
            (unsigned long long)s_pp_record_us, (unsigned long long)s_pp_slot_us,
            (unsigned long long)s_pp_acq_us, (unsigned long long)s_pp_sub_us,
            (unsigned long long)s_pp_present_us, (unsigned long long)s_pp_fence_us,
            (unsigned long long)s_pp_window_us,
            (unsigned long long)s_pp_flock_us, (unsigned long long)s_pp_read_us,
            s_pp_inflight, s_pp_direct,
            (unsigned long long)(total > accounted ? total - accounted : 0),
            (unsigned)s_vk.presented, (unsigned)s_vk.present_readback_count,
            (unsigned)s_vk.present_direct);
}

static void vk_device_idle(void)
{
    if (!s_vk.device || !pvkDeviceWaitIdle) return;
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

#include "auto_vk_desktop_timer.inc"
static int s_cur;
static int vk_begin(void)
{
    if (s_eb_pending) vk_eng_flush();
    VK_CHECK(pvkResetCommandBuffer(s_vk.cmd, 0), "vkResetCommandBuffer");
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    VK_CHECK(pvkBeginCommandBuffer(s_vk.cmd, &bi), "vkBeginCommandBuffer");
    vk_gt_begin(s_vk.cmd, (u32)s_cur);
    /* A present's copy may still be reading the surface this frame is about
     * to draw over: order everything here after it. Set only by a present,
     * which never runs alongside the walker's recording. */
    if (s_vk.present_order) { vk_cmd_after_everything(s_vk.cmd); s_vk.present_order = 0; }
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
    VkDescriptorPool pool;
    int             inflight;
    int             ready;
} s_slot[2];
static int s_cur;
static void vk_slot_wait_other(void);
static void vk_slots_wait_all(void);
static u32 vk_slots_collect_done(VkSemaphore* out, u32 cap);
/* Submission serials for a future converted-vertex cache (Vekta 2063). */
static struct { u64 next, done, slot[2]; } s_ser = { 1, 0, { 0, 0 } };

static int vk_submit_and_wait(void)
{
    vk_gt_end(s_vk.cmd, (u32)s_cur);
    VK_CHECK(pvkEndCommandBuffer(s_vk.cmd), "vkEndCommandBuffer");
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                        .commandBufferCount = 1, .pCommandBuffers = &s_vk.cmd };
    VK_CHECK(pvkResetFences(s_vk.device, 1, &s_vk.fence), "vkResetFences");
    const double t0 = s_vk.fps_on ? vk_now_seconds() : 0.0;
    const uint64_t submit_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    VK_CHECK(vk_queue_submit(&si, s_vk.fence), "vkQueueSubmit");
    const u64 serial = s_ser.next++;
    const double t1 = s_vk.fps_on ? vk_now_seconds() : 0.0;
    const uint64_t wait_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    if (submit_t0) rsx_drain_prof_add(RSX_DPROF_SUBMIT, wait_t0 - submit_t0);
    VK_CHECK(pvkWaitForFences(s_vk.device, 1, &s_vk.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    vk_gt_collect((u32)s_cur);
    if (wait_t0) rsx_drain_prof_add(RSX_DPROF_WAIT, rsx_prep_now_us() - wait_t0);
    if (s_vk.fps_on) {
        s_sync_n++;
        s_sync_submit_s += t1 - t0;
        s_sync_wait_s += vk_now_seconds() - t1;
    }
    /* Sync path still drains the other async slot so callers that assumed an
     * idle GPU after submit+wait keep that guarantee. */
    vk_slot_wait_other();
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
    for (int i = 0; i < 2 && n < cap; i++) {
        if (!s_slot[i].done_armed || !s_slot[i].done) continue;
        out[n++] = s_slot[i].done;
        s_slot[i].done_armed = 0;
    }
    return n;
}

static void vk_slot_wait_other(void)
{
    const int o = s_cur ^ 1;
    if (!s_slot[o].inflight) return;
    const double t0 = s_vk.fps_on ? vk_now_seconds() : 0.0;
    pvkWaitForFences(s_vk.device, 1, &s_slot[o].fence, VK_TRUE, UINT64_MAX);
    if (s_vk.fps_on) { s_sync_n++; s_sync_wait_s += vk_now_seconds() - t0; }
    s_slot[o].inflight = 0;
    vk_gt_collect((u32)o);
    if (s_ser.slot[o] > s_ser.done) s_ser.done = s_ser.slot[o];
    /* Fence wait does not unsignal the binary sem; present (or a reuse submit)
     * must still wait it. Leave done_armed set. */
}

static void vk_slots_wait_all(void)
{
    for (int i = 0; i < 2; i++) {
        if (!s_slot[i].inflight) continue;
        const double t0 = s_vk.fps_on ? vk_now_seconds() : 0.0;
        pvkWaitForFences(s_vk.device, 1, &s_slot[i].fence, VK_TRUE, UINT64_MAX);
        if (s_vk.fps_on) { s_sync_n++; s_sync_wait_s += vk_now_seconds() - t0; }
        s_slot[i].inflight = 0;
        vk_gt_collect((u32)i);
        if (s_ser.slot[i] > s_ser.done) s_ser.done = s_ser.slot[i];
    }
    /* CPU drain implies draw-done sems are satisfied; retire them with a
     * no-op queue wait so later submits can signal again cleanly. */
    VkSemaphore done[2];
    u32 n = vk_slots_collect_done(done, 2);
    if (n) {
        VkPipelineStageFlags stages[2] = {
            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT
        };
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
    if (vk_create_host_buffer(&staging, total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
        !staging.coherent) {
        vk_destroy_buffer(&staging); return -1;
    }
    memcpy(staging.ptr, rgba, (size_t)total);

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
static VkSampler vk_unit_sampler(const rsx_texture_state* t)
{
    const u32 minf = (t->filter >> 16) & 7u, magf = (t->filter >> 24) & 7u;
    const u32 lod  = (t->control0 >> 7) & 0xFFFFFFu;       /* max then min LOD */
    const u64 key  = (u64)minf | ((u64)magf << 3)
                   | ((u64)(t->address & 0x000F0F0Fu) << 6) | ((u64)lod << 26);
    for (u32 i = 0; i < s_vk.samp_count; i++)
        if (s_vk.samp_cache[i].key == key) return s_vk.samp_cache[i].s;
    if (s_vk.samp_count >= VK_SAMPLER_CACHE) return VK_NULL_HANDLE;

    const int mip_present = (minf >= 3);
    const int mip_linear  = (minf == 5 || minf == 6);
    /* A min filter with no mip term samples level 0 only: pin the range. */
    const float min_lod = (float)((t->control0 >> 19) & 0xFFFu) / 256.0f;
    float max_lod = mip_present ? (float)((t->control0 >> 7) & 0xFFFu) / 256.0f : 0.0f;
    if (max_lod < min_lod) max_lod = min_lod;
    const int min_lin = (minf == 2 || minf == 4 || minf == 6);
    const int mag_lin = (magf == 2);
    static const u8 kAnisoLut[8] = { 1, 2, 4, 6, 8, 10, 12, 16 };
    float eff_aniso = 1.0f;
    if (s_vk.aniso_ok) {
        if (s_vk.aniso_req >= 2) {
            if (min_lin || mag_lin) eff_aniso = s_vk.aniso_applied;
        } else {
            u8 ga = kAnisoLut[(t->control0 >> 4) & 7u];
            if (ga >= 2u) eff_aniso = ((float)ga > s_vk.aniso_hw_max) ? s_vk.aniso_hw_max : (float)ga;
        }
    }
    const VkBool32 aniso_on = (s_vk.aniso_ok && eff_aniso >= 2.0f) ? VK_TRUE : VK_FALSE;
    VkSamplerCreateInfo sci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = mag_lin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .minFilter = min_lin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .mipmapMode = mip_linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = vk_gcm_wrap(t->address),
        .addressModeV = vk_gcm_wrap(t->address >> 8),
        .addressModeW = vk_gcm_wrap(t->address >> 16),
        .anisotropyEnable = aniso_on,
        .maxAnisotropy = aniso_on ? eff_aniso : 1.0f,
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
static int vk_pick_depth_format(void)
{
    /* With stencil first -- titles use it for shadows, reflections and UI
     * masks -- and D32 first within each group: a D32 depth aspect copies out
     * as 32-bit floats, which is what depth snapshots are built from. */
    static const VkFormat candidates[] = {
        VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT,
        VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D16_UNORM
    };
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                      VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    for (size_t i = 0; i < sizeof candidates / sizeof candidates[0]; i++) {
        VkFormatProperties fp;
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
    if (!s_vk.vertices.coherent) { VK_LOG("vertex memory is not host-coherent\n"); return -1; }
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
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT) || !s_g.ubo.coherent) {
        VK_LOG("guest programs: no host-coherent uniform memory\n");
        return -1;
    }
    s_g.on = 1;
    VK_LOG("guest programs: on (HLSL -> SPIR-V through glslang)\n");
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
    if (!b->coherent) { VK_LOG("vertex memory is not host-coherent\n"); return -1; }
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
        perf_overlay_vk_swapchain(NULL, 0, VK_FORMAT_UNDEFINED, s_vk.sc_extent);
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
    case WM_GETMINMAXINFO: {
        RECT r = { 0, 0, 320, 180 };
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        ((MINMAXINFO*)lp)->ptMinTrackSize.x = r.right - r.left;
        ((MINMAXINFO*)lp)->ptMinTrackSize.y = r.bottom - r.top;
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { if (!(lp & (1 << 30)) && !quick_menu_escape()) s_vk.window_closed = 1; return 0; }
        if (perf_overlay_win32_key(wp, lp)) return 0;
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
static int vk_window_other_driver(void) { return 0; }
#else
static char s_vk_window_driver[16];     /* what SDL opened the window with */

/* A Wayland desktop offers two ways to a window, its own and X11 through XWayland, and
 * a graphics driver may support only one: XWayland without GPU access opens the window
 * and then refuses the Vulkan surface. True when the way that failed has another to try. */
static int vk_window_other_driver(void)
{
#ifdef __linux__
    static int tried;
    const char* wayland = getenv("WAYLAND_DISPLAY");
    const char* x11 = getenv("DISPLAY");
    const char* other = !strcmp(s_vk_window_driver, "x11") && wayland && *wayland ? "wayland"
                      : !strcmp(s_vk_window_driver, "wayland") && x11 && *x11 ? "x11" : NULL;
    if (tried || !other) return 0;
    tried = 1;
    VK_LOG("window: '%s' cannot show the game, trying '%s'\n", s_vk_window_driver, other);
    setenv("SDL_VIDEODRIVER", other, 1);
    return 1;
#else
    return 0;
#endif
}

static void vk_window_open(const char* title)
{
    if (!vk_env_on("PS3RECOMP_VK_WINDOW")) return;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        VK_LOG("window disabled, continuing headless: SDL video init failed: %s\n", SDL_GetError());
        return;
    }
    snprintf(s_vk_window_driver, sizeof s_vk_window_driver, "%s", SDL_GetCurrentVideoDriver());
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
static void vk_settings_aniso(void);
static void vk_settings_report(void);
static int vk_create_swapchain(void)
{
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
        const int mode = gfx_live(GFX_PRESENT_MODE);
        if (mode == GFX_PRESENT_MAILBOX) want = VK_PRESENT_MODE_MAILBOX_KHR;
        else if (mode == GFX_PRESENT_IMMEDIATE) want = VK_PRESENT_MODE_IMMEDIATE_KHR;
        const char* pm = getenv("RSX_VK_PRESENT_MODE");
        if (mode == GFX_PRESENT_FIFO && pm && (pm[0] == 'l' || pm[0] == 'L')) want = (VkPresentModeKHR)1000361000; /* FIFO_LATEST_READY */
    }
    u32 nmodes = 0;
    VkPresentModeKHR modes[16];
    VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;
    if (pvkGetPhysicalDeviceSurfacePresentModesKHR(s_vk.phys, s_vk.surface, &nmodes, NULL) == VK_SUCCESS &&
        nmodes && nmodes <= 16 &&
        pvkGetPhysicalDeviceSurfacePresentModesKHR(s_vk.phys, s_vk.surface, &nmodes, modes) == VK_SUCCESS) {
        for (u32 i = 0; i < nmodes; i++) if (modes[i] == want) { present_mode = want; break; }
        if (present_mode != want && want == VK_PRESENT_MODE_MAILBOX_KHR) {
            for (u32 i = 0; i < nmodes; i++)
                if (modes[i] == (VkPresentModeKHR)1000361000) {
                    present_mode = modes[i];
                    VK_LOG("present mode mailbox unavailable; using FIFO_LATEST_READY\n");
                    break;
                }
        }
        if (present_mode != want && present_mode == VK_PRESENT_MODE_FIFO_KHR &&
            want != VK_PRESENT_MODE_FIFO_KHR) {
            VK_LOG("present mode %s unavailable; using FIFO (surface modes=%u)\n",
                   want == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" :
                   want == VK_PRESENT_MODE_IMMEDIATE_KHR ? "immediate" : "fifo_latest_ready",
                   nmodes);
            for (u32 i = 0; i < nmodes; i++)
                VK_LOG("  surface present mode %u = %d\n", i, (int)modes[i]);
        }
    }
    {
        int has[3] = { 0, 0, 0 };          /* in GFX_PRESENT_* order */
        for (u32 i = 0; i < nmodes && i < 16; i++) {
            if (modes[i] == VK_PRESENT_MODE_FIFO_KHR) has[GFX_PRESENT_FIFO] = 1;
            if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) has[GFX_PRESENT_MAILBOX] = 1;
            if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) has[GFX_PRESENT_IMMEDIATE] = 1;
        }
        const int asked = gfx_live(GFX_PRESENT_MODE);
        fprintf(stderr, "[graphics] present_modes fifo=%d mailbox=%d immediate=%d\n", has[0], has[1], has[2]);
        gfx_report("present_mode", asked, present_mode == want ? asked : GFX_PRESENT_FIFO,
                   present_mode == want ? "" : "not offered by this display surface");
    }
    if (present_mode == VK_PRESENT_MODE_MAILBOX_KHR && count < 3) {
        count = 3;
        if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    }

    /* The performance overlay is drawn on the image; everything else is copied into it. */
    const VkImageUsageFlags overlay_usage = caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    perf_overlay_vk_swapchain(NULL, 0, fmt.format, ext);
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
        .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | overlay_usage,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform, .compositeAlpha = alpha,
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
    VK_LOG("window swapchain %ux%u, %u images, format %d, color space %d, present_mode %d\n",
           ext.width, ext.height, n, (int)fmt.format, (int)fmt.colorSpace, (int)present_mode);
    if (overlay_usage) perf_overlay_vk_swapchain(s_vk.sc_images, n, fmt.format, ext);
    perf_overlay_set_output((int)ext.width, (int)ext.height, (int)s_vk.width, (int)s_vk.height,
                            perf_overlay_window_hz(s_vk.window));
    return 0;
}

/* The window changed size (or fullscreen state) since the swapchain was made: it is recreated before the next acquire.
 * Also set while the window is minimized, when there is no drawable area to make one for. (On Windows it is defined
 * with the window procedure, which sets it.) */
#ifndef _WIN32
static int s_vk_resized;
#endif

/* Minimized, or no drawable area: nothing can be presented, and a swapchain cannot be created for it. */
static int vk_window_hidden(void)
{
    int w = 0, h = 0;
    if (vk_window_minimized()) return 1;
    vk_window_drawable_size(&w, &h);
    return w <= 0 || h <= 0;
}

static void vk_swapchain_lost(void)
{
    if (vk_window_hidden()) { s_vk_resized = 1; return; }   /* recreated once it is shown again */
    vk_device_idle();
    const int r = vk_create_swapchain();
    s_vk_resized = r > 0;     /* the surface is 0x0 before SDL reports the window minimized */
    if (r < 0) vk_window_drop("the swapchain could not be recreated");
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

static VkFilter vk_output_filter(void)
{
    return gfx_live(GFX_NEAREST) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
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
    {
        static int logged;
        if (!logged) {
            logged = 1;
            fprintf(stderr, "[trophy] vulkan overlay composite active slide=%d alpha=%.2f\n",
                    slide, alpha);
        }
    }
    if (s_trophy_state < 0) return;
    if (!s_trophy_state) {
        if (vk_create_host_buffer(&s_trophy_buf, (VkDeviceSize)W * H * 4u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
            vk_create_image(&s_trophy_img, VK_FORMAT_R8G8B8A8_UNORM, W, H,
                            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT)) {
            s_trophy_state = -1;
            fprintf(stderr, "[trophy] vulkan overlay resources failed\n");
            return;
        }
        s_trophy_state = 1;
        fprintf(stderr, "[trophy] vulkan overlay resources ready ptr=%p img=%p\n",
                s_trophy_buf.ptr, (void*)s_trophy_img.img);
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
        {
            static int blit_logged;
            if (!blit_logged) {
                blit_logged = 1;
                fprintf(stderr, "[trophy] blit dx=%d dy=%d dw=%d dh=%d sc=%ux%u fit=%u,%u %ux%u\n",
                        dx, dy, dw, dh, s_vk.sc_extent.width, s_vk.sc_extent.height,
                        fit.x, fit.y, fit.w, fit.h);
            }
        }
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
static void vk_record_window_blit(VkCommandBuffer cb, u32 idx)
{
    vk_barrier_image_on(cb, s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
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
        .srcOffsets = { { 0, 0, 0 }, { (int32_t)s_vk.width, (int32_t)s_vk.height, 1 } },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = { { (int32_t)fit.x, (int32_t)fit.y, 0 },
                        { (int32_t)(fit.x + fit.w), (int32_t)(fit.y + fit.h), 1 } },
    };
    pvkCmdBlitImage(cb, s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL,
                    s_vk.sc_images[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    1, &blit, vk_output_filter());
    perf_overlay_vk_record(cb, idx);
    vk_trophy_overlay_composite(cb, idx, fit);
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
    if (!s_vk.windowed || !s_vk.swapchain) return;
    if (vk_window_hidden()) return;
    if (s_vk_resized) {
        vk_swapchain_lost();
        if (!s_vk.windowed || s_vk_resized) return;
    }

    u32 idx = 0;
    const double t_acq = vk_now_seconds();
    const uint64_t acq_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    VkResult r = pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, UINT64_MAX,
                                        s_vk.sem_acquire, VK_NULL_HANDLE, &idx);
    if (acq_t0) s_pp_acq_us += rsx_prep_now_us() - acq_t0;
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { vk_swapchain_lost(); return; }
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
    const uint64_t sub_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    if (vk_queue_submit(&si, s_vk.window_fence) != VK_SUCCESS) {
        VK_LOG("vkQueueSubmit (window) failed\n"); return;
    }
    pvkWaitForFences(s_vk.device, 1, &s_vk.window_fence, VK_TRUE, UINT64_MAX);
    if (sub_t0) s_pp_sub_us += rsx_prep_now_us() - sub_t0;
    const double t_gpu = vk_now_seconds();

    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &s_vk.sc_done[idx],
        .swapchainCount = 1, .pSwapchains = &s_vk.swapchain, .pImageIndices = &idx,
    };
    const uint64_t pr_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    r = vk_queue_present(&pi);
    if (pr_t0) s_pp_present_us += rsx_prep_now_us() - pr_t0;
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
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) vk_swapchain_lost();
    else if (r != VK_SUCCESS) VK_LOG("vkQueuePresentKHR failed (VkResult %d)\n", (int)r);
}

static double vk_now_seconds(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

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
    { static u32 prev_d, prev_i;
      extern unsigned cellGcm_flip_request_count(void);
      const unsigned flip = cellGcm_flip_request_count();
      fprintf(stderr, "[vk-sync] flip=%u submits=%u submit_ms=%.2f fence_wait_ms=%.2f draws=%u indexed=%u\n",
              flip, s_sync_n, s_sync_submit_s * 1000.0, s_sync_wait_s * 1000.0,
              s_frame_draws - prev_d, s_frame_indexed - prev_i);
      prev_d = s_frame_draws; prev_i = s_frame_indexed;
      s_sync_n = 0; s_sync_submit_s = s_sync_wait_s = 0.0; }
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
static VkSemaphore s_present_draw_waits[2];
static VkPipelineStageFlags s_present_draw_stages[2];
static u32 s_present_draw_nwait;

/* Wait until the GPU is done with every present in flight (an image is about
 * to be destroyed). Safe from any thread: a slot's fence is reset only when a
 * present starts, which never runs alongside the walker. */
static void vk_pt_wait_stages(void);
static void vk_present_wait_gpu(void)
{
    for (u32 i = 0; i < VK_PRESENT_SLOTS; i++)
        if (__atomic_load_n(&s_vk.present_busy[i], __ATOMIC_ACQUIRE) && s_vk.present_fences[i])
            pvkWaitForFences(s_vk.device, 1, &s_vk.present_fences[i], VK_TRUE, UINT64_MAX);
    vk_pt_wait_stages();   /* a present thread's copies out of a surface */
}

/* present_mu held: finish a read-back present -- wait for its copy, keep the
 * centre pixel and the dump, then show it in the window. */
static void vk_present_complete_locked(void)
{
    if (!s_vk.present_inflight) return;
    const uint64_t fence_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    pvkWaitForFences(s_vk.device, 1, &s_vk.present_fence, VK_TRUE, UINT64_MAX);
    if (fence_t0) s_pp_fence_us += rsx_prep_now_us() - fence_t0;
    __atomic_store_n(&s_vk.present_busy[s_vk.present_slot], 0, __ATOMIC_RELEASE);
    __atomic_store_n(&s_vk.present_inflight, 0, __ATOMIC_RELEASE);
    vk_gt_collect(VK_GT_PRESENT + s_vk.present_slot);

    const uint64_t read_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    vk_invalidate(&s_vk.readback);
    const unsigned char* px = (const unsigned char*)s_vk.readback.ptr;
    size_t c = ((size_t)(s_vk.height / 2) * s_vk.width + s_vk.width / 2) * 4;
    s_vk.last_center = ((u32)px[c] << 16) | ((u32)px[c + 1] << 8) | (u32)px[c + 2];
    if (read_t0) s_pp_read_us += rsx_prep_now_us() - read_t0;
    s_vk.presented++;
    s_vk.present_readback_count++;
    if (s_vk.dump_path && (s_vk.presented % s_vk.dump_every) == 0) vk_dump_ppm(px);
    if (s_vk.fps_on) metal_frame_rate_guest(&s_vk.fps);
    const uint64_t win_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    vk_present_window();
    if (win_t0) s_pp_window_us += rsx_prep_now_us() - win_t0;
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
        const uint64_t slot_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
        pvkWaitForFences(s_vk.device, 1, &s_vk.present_fences[slot], VK_TRUE, UINT64_MAX);
        if (slot_t0) s_pp_slot_us += rsx_prep_now_us() - slot_t0;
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

/* present_mu held: a direct present -- the window blit recorded after the
 * frame's, the submission waiting for the swapchain image on the GPU and
 * signalling its present. Nothing waits on the CPU. */
static void vk_present_direct_end(VkCommandBuffer cb)
{
    const u32 slot = s_vk.present_slot;
    u32 idx = 0;
    int window = s_vk.windowed && s_vk.swapchain && !vk_window_hidden();
    if (window && s_vk_resized) {
        vk_swapchain_lost();
        window = s_vk.windowed && s_vk.swapchain && !s_vk_resized;
    }
    VkSemaphore acquire = VK_NULL_HANDLE;
    if (window) {
        if (!s_vk.present_acquire[slot]) {
            VkSemaphoreCreateInfo semi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
            if (pvkCreateSemaphore(s_vk.device, &semi, NULL, &s_vk.present_acquire[slot]) != VK_SUCCESS)
                s_vk.present_acquire[slot] = VK_NULL_HANDLE;
        }
        acquire = s_vk.present_acquire[slot];
        const uint64_t acq_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
        VkResult r = acquire ? pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, UINT64_MAX,
                                                      acquire, VK_NULL_HANDLE, &idx)
                             : VK_ERROR_INITIALIZATION_FAILED;
        if (acq_t0) s_pp_acq_us += rsx_prep_now_us() - acq_t0;
        if (r == VK_ERROR_OUT_OF_DATE_KHR) { vk_swapchain_lost(); window = 0; }
        else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
            VK_LOG("vkAcquireNextImageKHR failed (VkResult %d)\n", (int)r); window = 0;
        }
        if (window) vk_record_window_blit(cb, idx);
    }
    /* Wait for acquire (swapchain) and any draw-slot done semaphores collected
     * by vk_eng_present (replaces CPU vk_slots_wait_all). */
    VkSemaphore waits[3];
    VkPipelineStageFlags stages[3];
    u32 nwait = 0;
    if (window && acquire) {
        waits[nwait] = acquire;
        stages[nwait++] = VK_PIPELINE_STAGE_TRANSFER_BIT;
    }
    for (u32 i = 0; i < s_present_draw_nwait && nwait < 3; i++) {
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
    pvkResetFences(s_vk.device, 1, &s_vk.present_fence);
    const uint64_t sub_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    vk_gt_end(cb, VK_GT_PRESENT + slot);
    if (pvkEndCommandBuffer(cb) != VK_SUCCESS || vk_queue_submit(&si, s_vk.present_fence) != VK_SUCCESS) {
        VK_LOG("vkQueueSubmit (direct present) failed\n");
        if (window) {
            /* The acquire signalled a semaphore nothing will wait on: retire it. */
            vk_device_idle();
            pvkDestroySemaphore(s_vk.device, acquire, NULL);
            s_vk.present_acquire[slot] = VK_NULL_HANDLE;
        }
        return;
    }
    if (sub_t0) s_pp_sub_us += rsx_prep_now_us() - sub_t0;
    __atomic_store_n(&s_vk.present_busy[slot], 1, __ATOMIC_RELEASE);
    s_vk.present_order = 1;
    s_vk.presented++;
    s_vk.present_direct++;
    if (window) {
        VkPresentInfoKHR pi = {
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .waitSemaphoreCount = 1, .pWaitSemaphores = &s_vk.sc_done[idx],
            .swapchainCount = 1, .pSwapchains = &s_vk.swapchain, .pImageIndices = &idx,
        };
        const uint64_t pr_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
        VkResult r = vk_queue_present(&pi);
        if (pr_t0) s_pp_present_us += rsx_prep_now_us() - pr_t0;
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) vk_swapchain_lost();
        else if (r != VK_SUCCESS) VK_LOG("vkQueuePresentKHR failed (VkResult %d)\n", (int)r);
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) { perf_overlay_presented(); vk_auto_presented(); }
        if (s_vk.fps_on && (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR)) {
            const double now = vk_now_seconds();
            metal_frame_rate_guest(&s_vk.fps);
            metal_frame_rate_presented(&s_vk.fps, now);
            vk_fps_report(0);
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
    if (vk_present_direct_wanted()) { s_pp_direct = 1; vk_present_direct_end(cb); return; }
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
    vk_gt_end(cb, VK_GT_PRESENT + slot);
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
    u32      bpp;                    /* bytes per texel, 0 for depth     */
    u32      w, h;
    u32      guest_w, guest_h;       /* COLOR/DEPTH: the size the guest knows */
    u8       resizable;              /* COLOR/DEPTH: its size follows the automatic graphics */
    vk_image im;                     /* a VIEW owns only im.view            */
    vk_image msaa;                   /* COLOR/DEPTH: multisampled target    */
    VkImageView zview[2];            /* DEPTH: depth-only views of im and msaa */
    VkDescriptorSet ms_set[2];       /* reads im into msaa; reads msaa into im (depth) */
    VkFramebuffer ms_fb[2];
    u8       ms_stale;               /* im was written behind msaa's back    */
    u8       im_stale;               /* DEPTH: msaa was drawn to and im not brought up to date */
    VkFramebuffer clear_fb;          /* COLOR/DEPTH: MSAA clear framebuffer */
    u32      block;                  /* bytes per 4x4 block, 0 = not BC     */
    u32      surface, remap, rsx_fmt;/* VIEW: what it is a view of          */
    u8       cube;                   /* TEXTURE: six layers, a CUBE view    */
    u8       snapshot;               /* COLOR: a feedback copy, never a target */
    u32      mips;                   /* TEXTURE: levels the image was created with */
} vk_eng_obj;

static vk_eng_obj s_eobj[VK_ENG_MAX_OBJ];

/* Multisampling: a pass draws into `msaa` and resolves the colour into `im` as
 * it ends. What reaches `im` another way is drawn back into the samples before
 * the next pass, and depth is brought to `im` when something reads it. */
static struct {
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout      layout;
    VkDescriptorPool      pool;
    VkShaderModule        vs, fs[3];                     /* colour in, depth in, depth out */
    VkRenderPass          rp[4 + 2];                     /* colour in per format, depth in, depth out */
    VkPipeline            pipe[4 + 2];
    int                   failed;
} s_ms;
static void vk_ms_move(VkCommandBuffer cb, vk_eng_obj* o, int out);
static void vk_ms_depth_out(vk_eng_obj* z);
static void vk_ms_release(vk_eng_obj* o);
static void vk_ms_shutdown(void);
static void vk_eng_flush(void);

/* Defined with the E2 pipeline state further down. */
static void vk_eng_drop_framebuffers(void);
static void vk_eng2_shutdown(void* user);
static VkRenderPass vk_eng_clear_color_rp(VkFormat cf);
static VkRenderPass vk_eng_clear_depth_rp(int clear_d, int clear_s);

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
    const VkSampleCountFlagBits n = (VkSampleCountFlagBits)(k == 5 ? 1 : s_vk.msaa_samples);
    const VkImageLayout lay = VK_IMAGE_LAYOUT_GENERAL;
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
        VkImageViewCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = multi ? o->msaa.img : o->im.img,
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = o->fmt,
                                     .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 } };
        if (pvkCreateImageView(s_vk.device, &ci, NULL, &o->zview[multi]) != VK_SUCCESS) o->zview[multi] = VK_NULL_HANDLE;
    }
    return o->zview[multi];
}

/* Record `im` into the samples (out = 0), or the depth of sample 0 into `im`
 * (out = 1). `cb` is recording and outside a pass. */
static void vk_ms_move(VkCommandBuffer cb, vk_eng_obj* o, int out)
{
    if (!o->msaa.img) return;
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
        VkDescriptorImageInfo ii = { VK_NULL_HANDLE, from, VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = o->ms_set[out],
                                   .dstBinding = RSX_SPIRV_TEXTURE_BINDING, .descriptorCount = 1,
                                   .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &ii };
        pvkUpdateDescriptorSets(s_vk.device, 1, &w, 0, NULL);
    }
    if (!o->ms_fb[out]) {
        VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = s_ms.rp[k],
                                       .attachmentCount = 1, .pAttachments = out ? &o->im.view : &o->msaa.view,
                                       .width = o->w, .height = o->h, .layers = 1 };
        if (pvkCreateFramebuffer(s_vk.device, &fi, NULL, &o->ms_fb[out]) != VK_SUCCESS) { o->ms_fb[out] = VK_NULL_HANDLE; return; }
    }
    vk_cmd_after_everything(cb);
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
    vk_cmd_after_everything(cb);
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

/* Before the target's images go: nothing may still use these. */
static void vk_ms_release(vk_eng_obj* o)
{
    if (!o->msaa.img) return;
    if (s_eb_pending) vk_eng_flush();
    vk_slots_wait_all();
    for (int i = 0; i < 2; i++) {
        if (o->ms_fb[i]) pvkDestroyFramebuffer(s_vk.device, o->ms_fb[i], NULL);
        if (o->ms_set[i]) pvkFreeDescriptorSets(s_vk.device, s_ms.pool, 1, &o->ms_set[i]);
        if (o->zview[i]) pvkDestroyImageView(s_vk.device, o->zview[i], NULL);
        o->ms_fb[i] = VK_NULL_HANDLE; o->ms_set[i] = VK_NULL_HANDLE; o->zview[i] = VK_NULL_HANDLE;
    }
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
 * (x, y) of one level / layer of an image that is in GENERAL. */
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
    if (!st || !st->coherent) return -1;
    for (u32 y = 0; y < rows; y++)
        memcpy((u8*)st->ptr + (size_t)y * tight, (const u8*)src + (size_t)y * row_bytes, tight);
    int rc = vk_begin();
    if (!rc) {
        vk_barrier_image(img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 },
            .imageExtent = { w, h, 1 },
        };
        pvkCmdCopyBufferToImage(s_vk.cmd, st->buf, img, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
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

static void vk_eng_release(void* user, u32 handle)
{
    (void)user;
    if (!handle || handle >= VK_ENG_MAX_OBJ || s_eobj[handle].kind == VK_ENG_FREE) return;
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
    if (s_eobj[handle].clear_fb) {
        if (s_eb_pending) vk_eng_flush();
        pvkDestroyFramebuffer(s_vk.device, s_eobj[handle].clear_fb, NULL);
        s_eobj[handle].clear_fb = VK_NULL_HANDLE;
    }
    vk_ms_release(&s_eobj[handle]);
    vk_destroy_image(&s_eobj[handle].msaa);
    vk_destroy_image(&s_eobj[handle].im);      /* idle: submissions are waited on */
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

static void vk_eng_guest_images_release(void);
static void vk_eng_shutdown(void* user)
{
    vk_pt_stop();   /* joins the show thread before anything it uses goes */
    vk_eng2_shutdown(user);
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++) vk_eng_release(user, i);
    vk_eng_snapshot_pool_drain();
    vk_eb_release();
    vk_eng_guest_images_release();
    vk_gt_shutdown();
    vk_ms_shutdown();
    vk_destroy_buffer(&s_rb_stage);
    vk_destroy_buffer(&s_up_stage);
}

static void vk_eng_submit_and_wait(void* user, u32 reason)
{
    (void)user; (void)reason;      /* every other submission has already completed */
    if (s_eb_pending) vk_eng_flush();
}

#include "auto_vk_desktop_targets.inc"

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
    const u32 guest_w = w, guest_h = h;
    if (!seed) vk_auto_dims(&w, &h);
    const u32 hd = vk_eng_alloc();
    if (!hd) return 0;
    vk_eng_obj* o = &s_eobj[hd];
    if (vk_create_image(&o->im, vf, w, h,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT)) {
        vk_destroy_image(&o->im); return 0;
    }
    const int use_msaa = (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT);
    if (use_msaa) {
        if (vk_create_image_samples(&o->msaa, vf, w, h, 1, s_vk.msaa_samples,
                                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                    VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                    VK_IMAGE_ASPECT_COLOR_BIT)) {
            vk_destroy_image(&o->msaa);
            vk_destroy_image(&o->im);
            return 0;
        }
        VkRenderPass crp = vk_eng_clear_color_rp(vf);
        VkImageView cviews[2] = { o->msaa.view, o->im.view };
        VkFramebufferCreateInfo cfci = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = crp, .attachmentCount = 2, .pAttachments = cviews,
            .width = w, .height = h, .layers = 1
        };
        if (!crp || pvkCreateFramebuffer(s_vk.device, &cfci, NULL, &o->clear_fb) != VK_SUCCESS) {
            vk_destroy_image(&o->msaa);
            vk_destroy_image(&o->im);
            return 0;
        }
    }
    o->kind = VK_ENG_COLOR; o->fmt = vf; o->bpp = bpp; o->w = w; o->h = h;
    o->guest_w = guest_w; o->guest_h = guest_h; o->resizable = !seed;
    /* UNDEFINED -> GENERAL, then the guest's own bytes when the engine could
     * resolve them, else transparent black so the contents are defined. */
    {
        const int batch = vk_eb_active();
        int rc = (batch && s_eb_pending) ? 0 : vk_begin();
        if (!rc) vk_eb_end_rp();
        if (rc) { vk_eng_release(user, hd); return 0; }
        if (batch) vk_cmd_after_everything(s_vk.cmd);
        vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
        if (use_msaa) {
            vk_barrier_image(o->msaa.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
            VkClearValue cv = { .color = { .float32 = { 0.0f, 0.0f, 0.0f, 0.0f } } };
            VkRenderPassBeginInfo rbi = {
                .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                .renderPass = vk_eng_clear_color_rp(vf),
                .framebuffer = o->clear_fb,
                .renderArea = { { 0, 0 }, { w, h } },
                .clearValueCount = 1, .pClearValues = &cv,
            };
            pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
            pvkCmdEndRenderPass(s_vk.cmd);
        } else {
            VkClearColorValue zero = { .float32 = { 0.0f, 0.0f, 0.0f, 0.0f } };
            VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            pvkCmdClearColorImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
        }
        if (batch) {
            if (++s_eb_pending >= vk_eb_max()) vk_eng_flush();
        } else if (vk_submit_and_wait()) {
            vk_eng_release(user, hd); return 0;
        }
    }
    if (seed && seed_row_bytes)
        { vk_eng_upload(o->im.img, 0, 0, w, h, bpp, seed, seed_row_bytes); o->ms_stale = use_msaa != 0; }
    return hd;
}

static u32 vk_eng_depth_target_create(void* user, u32 w, u32 h)
{
    (void)user;
    if (!w || !h || w > vk_max_dim() || h > vk_max_dim()) return 0;
    const u32 guest_w = w, guest_h = h;
    vk_auto_dims(&w, &h);
    const u32 hd = vk_eng_alloc();
    if (!hd) return 0;
    vk_eng_obj* o = &s_eobj[hd];
    if (vk_create_image(&o->im, s_vk.depth_format, w, h,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                        (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u),
                        s_vk.depth_aspect)) {
        vk_destroy_image(&o->im); return 0;
    }
    const int use_msaa = (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT);
    if (use_msaa) {
        if (vk_create_image_samples(&o->msaa, s_vk.depth_format, w, h, 1, s_vk.msaa_samples,
                                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                    s_vk.depth_aspect)) {
            vk_destroy_image(&o->msaa);
            vk_destroy_image(&o->im);
            return 0;
        }
        VkRenderPass drp = vk_eng_clear_depth_rp(1, 1);
        VkFramebufferCreateInfo dfci = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = drp, .attachmentCount = 1, .pAttachments = &o->msaa.view,
            .width = w, .height = h, .layers = 1
        };
        if (!drp || pvkCreateFramebuffer(s_vk.device, &dfci, NULL, &o->clear_fb) != VK_SUCCESS) {
            vk_destroy_image(&o->msaa);
            vk_destroy_image(&o->im);
            return 0;
        }
    }
    o->kind = VK_ENG_DEPTH; o->fmt = s_vk.depth_format; o->w = w; o->h = h;
    o->guest_w = guest_w; o->guest_h = guest_h; o->resizable = 1;
    /* Far plane, for the reason the display depth starts there. */
    {
        const int batch = vk_eb_active();
        int rc = (batch && s_eb_pending) ? 0 : vk_begin();
        if (!rc) vk_eb_end_rp();
        if (rc) { vk_eng_release(user, hd); return 0; }
        if (batch) vk_cmd_after_everything(s_vk.cmd);
        vk_barrier_image(o->im.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_UNDEFINED);
        VkClearDepthStencilValue far_plane = { 1.0f, 0 };
        VkImageSubresourceRange r = { s_vk.depth_aspect, 0, 1, 0, 1 };
        pvkCmdClearDepthStencilImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_GENERAL, &far_plane, 1, &r);
        if (use_msaa) {
            vk_barrier_image(o->msaa.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_UNDEFINED);
            VkClearValue dcv = { .depthStencil = { 1.0f, 0 } };
            VkRenderPassBeginInfo rbi = {
                .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                .renderPass = vk_eng_clear_depth_rp(1, 1),
                .framebuffer = o->clear_fb,
                .renderArea = { { 0, 0 }, { w, h } },
                .clearValueCount = 1, .pClearValues = &dcv,
            };
            pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
            pvkCmdEndRenderPass(s_vk.cmd);
        }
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
    const int batched = vk_eb_active();
    if (batched ? (!s_eb_pending && vk_begin()) : vk_begin()) return;
    vk_eb_end_rp();
    if (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT && o->clear_fb) {
        vk_barrier_image(o->msaa.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        VkClearValue cv;
        memcpy(cv.color.float32, rgba, sizeof cv.color.float32);
        o->ms_stale = 0;
        VkRenderPassBeginInfo rbi = {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = vk_eng_clear_color_rp(o->fmt),
            .framebuffer = o->clear_fb,
            .renderArea = { { 0, 0 }, { o->w, o->h } },
            .clearValueCount = 1, .pClearValues = &cv,
        };
        pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        pvkCmdEndRenderPass(s_vk.cmd);
    } else {
        VkClearColorValue v;
        memcpy(v.float32, rgba, sizeof v.float32);
        VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        pvkCmdClearColorImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &r);
    }
    if (batched) vk_eb_recorded();
    else vk_submit_and_wait();
}

static void vk_eng_clear_depth_stencil(void* user, u32 depth, u32 flags,
                                       float depth_value, u8 stencil)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(depth, VK_ENG_DEPTH);
    VkImageAspectFlags aspect = 0;
    const int cd = (flags & RSX_BE_CLEAR_DEPTH) != 0;
    const int cs = ((flags & RSX_BE_CLEAR_STENCIL) != 0) &&
                   ((s_vk.depth_aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0);
    if (cd) aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
    if (cs) aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
    if (!o || !aspect) return;
    const int batched = vk_eb_active();
    if (batched ? (!s_eb_pending && vk_begin()) : vk_begin()) return;
    vk_eb_end_rp();
    if (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT && o->clear_fb) {
        vk_barrier_image(o->msaa.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
        VkClearValue dcv = { .depthStencil = { depth_value, stencil } };
        if (cd) { o->ms_stale = 0; o->im_stale = 1; }
        VkRenderPassBeginInfo rbi = {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = vk_eng_clear_depth_rp(cd, cs),
            .framebuffer = o->clear_fb,
            .renderArea = { { 0, 0 }, { o->w, o->h } },
            .clearValueCount = 1, .pClearValues = &dcv,
        };
        pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        pvkCmdEndRenderPass(s_vk.cmd);
    } else {
        VkClearDepthStencilValue d = { depth_value, stencil };
        VkImageSubresourceRange r = { aspect, 0, 1, 0, 1 };
        vk_barrier_image(o->im.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
        pvkCmdClearDepthStencilImage(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_GENERAL, &d, 1, &r);
    }
    if (batched) vk_eb_recorded();
    else vk_submit_and_wait();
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
            pvkWaitForFences(s_vk.device, 1, &s_vpt.stage_fences[i], VK_TRUE, UINT64_MAX);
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
        pvkWaitForFences(s_vk.device, 1, &s_vpt.stage_fences[c], VK_TRUE, UINT64_MAX);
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
        pvkWaitForFences(s_vk.device, 1, &s_vpt.stage_fences[c], VK_TRUE, UINT64_MAX);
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
        pvkWaitForFences(s_vk.device, 1, &s_vpt.show_fences[k], VK_TRUE, UINT64_MAX);
        s_vpt.show_busy[k] = 0;
    }
    u32 idx = 0;
    int window = s_vk.windowed && s_vk.swapchain && !vk_window_hidden();
    if (window && s_vk_resized) {
        vk_swapchain_lost();
        window = s_vk.windowed && s_vk.swapchain && !s_vk_resized;
    }
    if (window) {
        VkResult r;
        for (;;) {
            r = pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, 100000000ull /* 100 ms */,
                                       s_vpt.show_acquire[k], VK_NULL_HANDLE, &idx);
            if ((r == VK_TIMEOUT || r == VK_NOT_READY) && !__atomic_load_n(&s_vpt.stopping, __ATOMIC_ACQUIRE))
                continue;
            break;
        }
        if (r == VK_ERROR_OUT_OF_DATE_KHR) { vk_swapchain_lost(); window = 0; }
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
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) vk_swapchain_lost();
        else if (r != VK_SUCCESS) VK_LOG("present thread: vkQueuePresentKHR failed (VkResult %d)\n", (int)r);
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
/* Options that can change while the game runs (graphics_settings.h). */
static void vk_settings_aniso(void)
{
    s_vk.aniso_req = gfx_live(GFX_ANISO);
    s_vk.aniso_applied = !s_vk.aniso_req ? 0.0f : !s_vk.aniso_ok ? 1.0f :
                         (float)s_vk.aniso_req > s_vk.aniso_hw_max ? s_vk.aniso_hw_max : (float)s_vk.aniso_req;
    if (s_vk.aniso_req)
        VK_LOG("anisotropic filtering: mode=forced requested=%dx applied=%.0fx (hw_supported=%d hw_max=%.0fx)\n",
               s_vk.aniso_req, s_vk.aniso_applied, s_vk.aniso_ok, s_vk.aniso_hw_max);
    else
        VK_LOG("anisotropic filtering: mode=auto (game default, hw_supported=%d hw_max=%.0fx)\n",
               s_vk.aniso_ok, s_vk.aniso_hw_max);
    gfx_report("anisotropy", s_vk.aniso_req, s_vk.aniso_ok ? (int)s_vk.aniso_applied : 0,
               s_vk.aniso_ok ? "" : "this GPU has no anisotropic filtering");
}
/* Ultra sharpens the textures and shades every sample. The second needs anti-aliasing and a GPU
 * that can do it, so say when only the first is there. */
static void vk_report_quality(void)
{
    const int samples = (int)s_vk.msaa_samples;   /* 0: not chosen yet */
    gfx_report("shader_quality", s_vk.shader_quality, s_vk.shader_quality,
               s_vk.shader_quality != 3 || !samples ? "" : !s_vk.sample_shading_ok ? "sharper textures only: this GPU has no per-sample shading"
               : samples == 1 ? "sharper textures only: per-sample shading needs anti-aliasing" : "");
}
static void vk_settings_report(void)
{
    const char* why = s_vk.strict_mode ? "strict rendering mode" : "";
    gfx_report("gpu_sync", gfx_live(GFX_GPU_SYNC), s_vk.strict_mode || gfx_live(GFX_GPU_SYNC), why);
    gfx_report("full_barrier", gfx_live(GFX_FULL_BARRIER) != 0, s_vk.strict_mode || gfx_live(GFX_FULL_BARRIER) != 0, why);
    vk_report_quality();
}
static void vk_settings_changed(unsigned changed)
{
    if (!changed) return;
    if (changed & (1u << GFX_ANISO)) vk_settings_aniso();
    if (changed & ((1u << GFX_GPU_SYNC) | (1u << GFX_FULL_BARRIER) | (1u << GFX_QUALITY))) {
        if (s_eb_pending) vk_eng_flush();
        s_vk.shader_quality = gfx_live(GFX_QUALITY);
        vk_settings_report();
    }
    if (changed & (1u << GFX_FPS_LOG)) {
        pthread_mutex_lock(&s_vk.present_mu);
        metal_frame_rate_reset(&s_vk.fps, vk_now_seconds());
        s_vk.fps_on = gfx_live(GFX_FPS_LOG);
        pthread_mutex_unlock(&s_vk.present_mu);
    }
    if ((changed & (1u << GFX_PRESENT_MODE)) && s_vk.windowed) s_vk_resized = 1;   /* the next present makes a new swapchain */
}

static void vk_eng_present(void* user, u32 surface)
{
    (void)user;
    if (!s_vk.device) return;
    vk_auto_frame();
    vk_settings_changed(gfx_live_changes());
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
    const uint64_t flush_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    if (s_eb_pending) vk_eng_flush();   /* the present records on its own buffer */
    if (flush_t0) s_pp_flush_us += rsx_prep_now_us() - flush_t0;
    /* Direct present: chain draw-done semaphores into the present submit so the
     * CPU can start the next frame without vk_slots_wait_all. Read-back present
     * still drains on the CPU (it maps the readback buffer). */
    s_present_draw_nwait = 0;
    const uint64_t wait_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    if (vk_present_direct_wanted() && !s_vk.strict_mode) {
        s_present_draw_nwait = vk_slots_collect_done(s_present_draw_waits, 2);
        for (u32 i = 0; i < s_present_draw_nwait; i++)
            s_present_draw_stages[i] = VK_PIPELINE_STAGE_TRANSFER_BIT;
        if (!s_present_draw_nwait && (s_slot[0].inflight || s_slot[1].inflight))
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
    if (wait_t0) s_pp_wait_us += rsx_prep_now_us() - wait_t0;
    const uint64_t get_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (get_t0) s_pp_get_us += rsx_prep_now_us() - get_t0;
    const uint64_t lock_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    pthread_mutex_lock(&s_vk.present_mu);
    if (lock_t0) s_pp_lock_us += rsx_prep_now_us() - lock_t0;
    const uint64_t rec_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    VkCommandBuffer cb = vk_present_record_begin();
    if (cb) {
        if (o) {
            vk_barrier_image_on(cb, o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
            vk_barrier_image_on(cb, s_vk.color.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
            VkImageBlit blit = {
                .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                .srcOffsets = { { 0, 0, 0 }, { (int32_t)o->w, (int32_t)o->h, 1 } },
                .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                .dstOffsets = { { 0, 0, 0 }, { (int32_t)s_vk.width, (int32_t)s_vk.height, 1 } },
            };
            pvkCmdBlitImage(cb, o->im.img, VK_IMAGE_LAYOUT_GENERAL,
                            s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                            (o->w == s_vk.width && o->h == s_vk.height) ? VK_FILTER_NEAREST
                                                                        : VK_FILTER_LINEAR);
        }
        vk_present_record_end(cb);
    } else if (s_present_draw_nwait) {
        /* Present recording failed after collecting sems: CPU-drain so they
         * are not left signaled forever. */
        vk_slots_wait_all();
        s_present_draw_nwait = 0;
    }
    if (rec_t0) s_pp_record_us += rsx_prep_now_us() - rec_t0;
    pthread_mutex_unlock(&s_vk.present_mu);
    s_g.last_draws = s_g.draws;
    s_g.draws = 0;
}

/* Pixels a 2D transfer put into guest memory, pushed into the colour target
 * that rectangle belongs to. */
static void vk_eng_color_target_write(void* user, u32 surface, u32 x, u32 y,
                                      u32 w, u32 h, const void* rows, u32 row_bytes)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (!o || o->fmt != VK_FORMAT_R8G8B8A8_UNORM) return;   /* rows are R,G,B,A */
    if (rows && vk_eng_scaled(o)) { (void)vk_eng_scaled_copy(o, x, y, w, h, (u8*)(uintptr_t)rows, row_bytes, 1); return; }
    if (!rows || !w || !h || x + w > o->w || y + h > o->h) return;
    vk_eng_upload_region(o->im.img, 0, 0, x, y, w, h, (size_t)w * o->bpp, h, rows, row_bytes);
    if (o->msaa.img) o->ms_stale = 1;
}

static void vk_eng_readback(void* user, u32 surface, u32 x, u32 y, u32 w, u32 h,
                            void* out, u32 out_pitch)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (o && out && out_pitch && vk_eng_scaled(o)) { (void)vk_eng_scaled_copy(o, x, y, w, h, (u8*)out, out_pitch, 0); return; }
    if (!o || !out || !out_pitch || !w || !h || x + w > o->w || y + h > o->h) return;
    const size_t tight = (size_t)w * o->bpp;
    vk_buffer* const st = vk_stage_get(&s_rb_stage, (VkDeviceSize)tight * h, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    if (!st) return;
    if (!vk_begin()) {
        vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 },
        };
        pvkCmdCopyImageToBuffer(s_vk.cmd, o->im.img, VK_IMAGE_LAYOUT_GENERAL, st->buf, 1, &region);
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
static u32 vk_eng_texture_create(void* user, rsx_be_format fmt, u32 w, u32 h,
                                 u32 mips, u32 faces, u32 remap, u32 rsx_fmt)
{
    (void)user;
    u32 bpp;
    const VkFormat vf = vk_eng_format(fmt, &bpp);
    const int bc = (fmt == RSX_BE_FMT_BC1 || fmt == RSX_BE_FMT_BC2 || fmt == RSX_BE_FMT_BC3);
    if (vf == VK_FORMAT_UNDEFINED || !w || !h || w > vk_max_dim() || h > vk_max_dim() ||
        (bc && !s_vk.bc_ok))
        return 0;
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
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = req.size, .memoryTypeIndex = type };
    if (pvkAllocateMemory(s_vk.device, &mai, NULL, &o->im.mem) != VK_SUCCESS ||
        pvkBindImageMemory(s_vk.device, o->im.img, o->im.mem, 0) != VK_SUCCESS ||
        vk_eng_make_view(o->im.img, vf, mips, vk_remap(remap, rsx_fmt), cube, &o->im.view))
        goto fail;
    o->kind = VK_ENG_TEXTURE; o->fmt = vf; o->w = w; o->h = h; o->cube = (u8)cube; o->mips = mips;
    o->bpp = bc ? 0 : bpp; o->block = bc ? bpp : 0;
    /* UNDEFINED -> GENERAL for every level and face before the uploads arrive.
     * Join the open draw batch when possible: act-start streaming otherwise
     * pays one CPU fence per new texture. */
    {
        const int batch = vk_eb_active();
        int rc = (batch && s_eb_pending) ? 0 : vk_begin();
        if (rc) goto fail;
        if (batch) vk_cmd_after_everything(s_vk.cmd);
        vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
        if (batch) {
            if (++s_eb_pending >= vk_eb_max()) vk_eng_flush();
        } else if (vk_submit_and_wait()) {
            goto fail;
        }
    }
    return hd;
fail:
    vk_destroy_image(&o->im);
    memset(o, 0, sizeof *o);
    return 0;
}

static void vk_eng_texture_upload(void* user, u32 texture, u32 face, u32 mip, u32 w, u32 h,
                                  const void* src, u32 row_bytes, u32 rows)
{
    (void)user;
    vk_eng_obj* o = vk_eng_get(texture, VK_ENG_TEXTURE);
    if (!o || !src || !row_bytes || !rows || face >= (o->cube ? 6u : 1u) || mip >= o->mips) return;
    /* A BC row is a row of 4x4 blocks; the engine's `rows` already counts them. */
    const size_t tight = o->block ? (size_t)((w + 3u) / 4u) * o->block : (size_t)w * o->bpp;
    const uint64_t t0 = rsx_prep_now_us();
    vk_eng_upload_rows(o->im.img, face, mip, w, h, tight, rows, src, row_bytes);
    if (rsx_drain_prof_on()) rsx_drain_prof_add(RSX_DPROF_TEXUP, rsx_prep_now_us() - t0);
    if (rsx_prep_enabled()) {
        char detail[48];
        snprintf(detail, sizeof detail, "%ux%u mip=%u", w, h, mip);
        rsx_prep_event("resource", "texture-upload", 0,
                       (unsigned)(rsx_prep_now_us() - t0), detail);
    }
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
    const vk_eng_obj* t = vk_eng_get(surface, VK_ENG_COLOR);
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
    const int batch = vk_eb_active();
    int rc = (batch && s_eb_pending) ? 0 : vk_begin();
    if (rc) { vk_eng_release(user, hd); return 0; }
    vk_eb_end_rp();
    if (batch) vk_cmd_after_everything(s_vk.cmd);
    vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT,
                     reused ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED);
    vk_barrier_image(t->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    VkImageCopy c = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .extent = { t->w, t->h, 1 },
    };
    pvkCmdCopyImage(s_vk.cmd, t->im.img, VK_IMAGE_LAYOUT_GENERAL,
                    o->im.img, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    /* The copy, made visible to whatever samples it next in this batch. */
    vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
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
    if (vk_eng_scaled(z)) {
        w = (u32)((u64)(w > z->guest_w ? z->guest_w : w) * z->w / z->guest_w);
        h = (u32)((u64)(h > z->guest_h ? z->guest_h : h) * z->h / z->guest_h);
    }
    if (w > z->w) w = z->w;
    if (h > z->h) h = z->h;
    if (!w || !h) return 0;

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
        z = vk_eng_get(depth, VK_ENG_DEPTH);          /* same slot; reload for clarity */
        z->surface = snap;
        if (vk_begin()) return 0;
        vk_barrier_image(t->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
        if (vk_submit_and_wait()) return 0;
    }

    vk_ms_depth_out(z);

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
    int rc = (batch && s_eb_pending) ? 0 : vk_begin();
    if (!rc) vk_eb_end_rp();
    if (!rc && batch) vk_cmd_after_everything(s_vk.cmd);
    if (!rc) {
        vk_barrier_image(z->im.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
        vk_barrier_image(t->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy out = { .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 },
                                  .imageExtent = { w, h, 1 } };
        pvkCmdCopyImageToBuffer(s_vk.cmd, z->im.img, VK_IMAGE_LAYOUT_GENERAL, st.buf, 1, &out);
        VkBufferMemoryBarrier bb = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = st.buf, .offset = 0, .size = VK_WHOLE_SIZE };
        pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0, 0, NULL, 1, &bb, 0, NULL);
        VkBufferImageCopy in = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                                 .imageExtent = { w, h, 1 } };
        pvkCmdCopyBufferToImage(s_vk.cmd, st.buf, t->im.img, VK_IMAGE_LAYOUT_GENERAL, 1, &in);
        if (batch) {
            vk_barrier_image(t->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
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
    if (z && out && out_pitch >= w * 4u && vk_eng_scaled(z) && (s_vk.depth_format == VK_FORMAT_D32_SFLOAT || s_vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT))
        return vk_eng_scaled_copy(z, x, y, w, h, (u8*)out, out_pitch, 0);
    if (!z || !out || !w || !h || x + w > z->w || y + h > z->h ||
        out_pitch < w * 4u || (s_vk.depth_format != VK_FORMAT_D32_SFLOAT &&
                                  s_vk.depth_format != VK_FORMAT_D32_SFLOAT_S8_UINT))
        return -1;
    vk_ms_depth_out(z);
    vk_buffer* const st = vk_stage_get(&s_rb_stage, (VkDeviceSize)w * h * 4u, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    if (!st) return -1;
    int rc = vk_begin();
    if (!rc) {
        vk_barrier_image(z->im.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 },
        };
        pvkCmdCopyImageToBuffer(s_vk.cmd, z->im.img, VK_IMAGE_LAYOUT_GENERAL, st->buf, 1, &region);
        VkBufferMemoryBarrier hb = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = st->buf, .offset = 0, .size = VK_WHOLE_SIZE,
        };
        pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                              0, 0, NULL, 1, &hb, 0, NULL);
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

/* WDB (Write Depth Buffer): upload float [0, 1] depth values into the depth
 * aspect of a D32_SFLOAT / D32_SFLOAT_S8_UINT target via staging buffer copy. */
static int vk_eng_depth_target_write(void* user, u32 depth, u32 x, u32 y, u32 w, u32 h,
                                     const float* rows, u32 row_bytes)
{
    (void)user;
    vk_eng_obj* z = vk_eng_get(depth, VK_ENG_DEPTH);
    if (z && rows && row_bytes >= w * 4u && vk_eng_scaled(z) && (s_vk.depth_format == VK_FORMAT_D32_SFLOAT || s_vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT))
        return vk_eng_scaled_copy(z, x, y, w, h, (u8*)(uintptr_t)rows, row_bytes, 1);
    if (!z || !rows || !w || !h || x + w > z->w || y + h > z->h ||
        row_bytes < w * 4u || (s_vk.depth_format != VK_FORMAT_D32_SFLOAT &&
                               s_vk.depth_format != VK_FORMAT_D32_SFLOAT_S8_UINT))
        return -1;
    vk_ms_depth_out(z);                     /* a partial write keeps the rest */
    if (z->msaa.img) z->ms_stale = 1;
    vk_buffer* const st = vk_stage_get(&s_up_stage, (VkDeviceSize)w * h * 4u,
                                       VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    if (!st || !st->coherent) return -1;
    for (u32 row = 0; row < h; row++)
        memcpy((u8*)st->ptr + (size_t)row * w * 4u,
               (const u8*)rows + (size_t)row * row_bytes, (size_t)w * 4u);
    int rc = vk_begin();
    if (!rc) {
        vk_barrier_image(z->im.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy region = {
            .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 },
            .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 },
        };
        pvkCmdCopyBufferToImage(s_vk.cmd, st->buf, z->im.img,
                                VK_IMAGE_LAYOUT_GENERAL, 1, &region);
        rc = vk_submit_and_wait();
    }
    return rc ? -1 : 0;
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
    VkPipeline          variant[VK_ENG_TOPOLOGIES];
    volatile LONG       async_state;     /* 0=ready, 1=compiling, 2=failed */
    char*               async_vs_hlsl;
    char*               async_ps_hlsl;
    VkRenderPass        async_rp;
    VkPipelineLayout    async_layout;
    u16                 const_blocks; /* the blocks of 32 constants its vertex shader reads */
} vk_eng_pipe;

static vk_eng_pipe s_epipe[VK_ENG_MAX_PIPE];

static struct {
    VkRenderPass rp[VK_ENG_RT_FORMATS][RSX_BE_MAX_COLOR_TARGETS + 1]; /* by format, colour count */
    VkRenderPass rp_clear_color[VK_ENG_RT_FORMATS];
    VkRenderPass rp_clear_depth[4]; /* idx = (clear_d ? 2 : 0) | (clear_s ? 1 : 0) */
    struct { u32 key[RSX_BE_MAX_COLOR_TARGETS + 1]; VkFramebuffer fb; } fb[VK_ENG_FB_CACHE];
    u32          fb_count;
    vk_image     scratch_depth;                          /* when no zeta is bound */
    u32          scratch_w, scratch_h;
    u32          pipeline;
    u32          vs_bytes, ps_bytes;
    u8*          ucpu;                /* the constants, in the shared UBO's layout */
    const void*  vs_src;              /* the vertex constants: the engine's own block, valid until its next draw */
    u32          tex[RSX_BE_MAX_TEXTURES];
    rsx_be_sampler_desc samp[RSX_BE_MAX_TEXTURES];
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
} s_e2;

#define VK_ENG_SAMP_CACHE 256   /* anisotropy and quality can change while running */
static struct { u64 key; VkSampler s; } s_esamp[VK_ENG_SAMP_CACHE];
static u32 s_esamp_count;

static void vk_eng_drop_framebuffers(void)
{
    if (s_eb_pending) vk_eng_flush();
    for (u32 i = 0; i < s_e2.fb_count; i++)
        if (s_e2.fb[i].fb) pvkDestroyFramebuffer(s_vk.device, s_e2.fb[i].fb, NULL);
    s_e2.fb_count = 0;
}

static VkRenderPass vk_eng_clear_color_rp(VkFormat cf)
{
    const int fi = vk_eng_rt_index(cf);
    if (fi < 0) return VK_NULL_HANDLE;
    if (s_e2.rp_clear_color[fi]) return s_e2.rp_clear_color[fi];
    const VkSampleCountFlagBits smp = s_vk.msaa_samples ? s_vk.msaa_samples : VK_SAMPLE_COUNT_1_BIT;
    VkAttachmentDescription att[2];
    att[0] = (VkAttachmentDescription){
        .format = cf, .samples = smp,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_GENERAL, .finalLayout = VK_IMAGE_LAYOUT_GENERAL,
    };
    att[1] = (VkAttachmentDescription){
        .format = cf, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_GENERAL, .finalLayout = VK_IMAGE_LAYOUT_GENERAL,
    };
    VkAttachmentReference cref = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkAttachmentReference rref = { 1, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription sub = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1, .pColorAttachments = &cref,
        .pResolveAttachments = &rref,
    };
    VkRenderPassCreateInfo rci = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 2, .pAttachments = att,
        .subpassCount = 1, .pSubpasses = &sub,
    };
    if (pvkCreateRenderPass(s_vk.device, &rci, NULL, &s_e2.rp_clear_color[fi]) != VK_SUCCESS)
        s_e2.rp_clear_color[fi] = VK_NULL_HANDLE;
    return s_e2.rp_clear_color[fi];
}

static VkRenderPass vk_eng_clear_depth_rp(int clear_d, int clear_s)
{
    const u32 idx = ((clear_d ? 2u : 0u) | (clear_s ? 1u : 0u)) & 3u;
    if (s_e2.rp_clear_depth[idx]) return s_e2.rp_clear_depth[idx];
    const VkSampleCountFlagBits smp = s_vk.msaa_samples ? s_vk.msaa_samples : VK_SAMPLE_COUNT_1_BIT;
    VkAttachmentDescription att = {
        .format = s_vk.depth_format, .samples = smp,
        .loadOp = clear_d ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = clear_s ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE,
        .initialLayout = VK_IMAGE_LAYOUT_GENERAL, .finalLayout = VK_IMAGE_LAYOUT_GENERAL,
    };
    VkAttachmentReference dref = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription sub = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .pDepthStencilAttachment = &dref,
    };
    VkRenderPassCreateInfo rci = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &att,
        .subpassCount = 1, .pSubpasses = &sub,
    };
    if (pvkCreateRenderPass(s_vk.device, &rci, NULL, &s_e2.rp_clear_depth[idx]) != VK_SUCCESS)
        s_e2.rp_clear_depth[idx] = VK_NULL_HANDLE;
    return s_e2.rp_clear_depth[idx];
}

/* The render pass for `n` colour attachments of format `cf` plus depth,
 * LOAD/STORE in GENERAL like the vtable path's: clears are separate
 * operations. An MRT set shares target A's format (engine contract).
 * When MSAA is active (msaa_samples > 1), attachments 0..n-1 are MSAA colour,
 * attachment n is MSAA depth, and attachments n+1..2n are 1x resolve targets. */
static VkRenderPass vk_eng_render_pass(VkFormat cf, u32 n)
{
    const int fi = vk_eng_rt_index(cf);
    if (fi < 0 || n < 1 || n > RSX_BE_MAX_COLOR_TARGETS) return VK_NULL_HANDLE;
    if (s_e2.rp[fi][n]) return s_e2.rp[fi][n];
    const VkSampleCountFlagBits smp = s_vk.msaa_samples ? s_vk.msaa_samples : VK_SAMPLE_COUNT_1_BIT;
    const int use_msaa = (smp > VK_SAMPLE_COUNT_1_BIT);
    VkAttachmentDescription att[RSX_BE_MAX_COLOR_TARGETS * 2 + 1];
    VkAttachmentReference   cref[RSX_BE_MAX_COLOR_TARGETS];
    VkAttachmentReference   rref[RSX_BE_MAX_COLOR_TARGETS];
    for (u32 i = 0; i <= n; i++) {
        att[i] = (VkAttachmentDescription){
            .format = (i < n) ? cf : s_vk.depth_format,
            .samples = smp,
            .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            /* Stencil lives across draws like depth does (a title writes it in
             * one pass and tests it in the next); ignored for colour and for
             * depth formats without stencil. */
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE,
            .initialLayout = VK_IMAGE_LAYOUT_GENERAL, .finalLayout = VK_IMAGE_LAYOUT_GENERAL };
        if (i < n) cref[i] = (VkAttachmentReference){ i, VK_IMAGE_LAYOUT_GENERAL };
    }
    u32 att_count = n + 1;
    if (use_msaa) {
        for (u32 i = 0; i < n; i++) {
            att[n + 1 + i] = (VkAttachmentDescription){
                .format = cf,
                .samples = VK_SAMPLE_COUNT_1_BIT,
                .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                .initialLayout = VK_IMAGE_LAYOUT_GENERAL,
                .finalLayout = VK_IMAGE_LAYOUT_GENERAL,
            };
            rref[i] = (VkAttachmentReference){ n + 1 + i, VK_IMAGE_LAYOUT_GENERAL };
        }
        att_count = 2u * n + 1u;
    }
    VkAttachmentReference dref = { n, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                 .colorAttachmentCount = n, .pColorAttachments = cref,
                                 .pResolveAttachments = use_msaa ? rref : NULL,
                                 .pDepthStencilAttachment = &dref };
    VkRenderPassCreateInfo rci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                   .attachmentCount = att_count, .pAttachments = att,
                                   .subpassCount = 1, .pSubpasses = &sub };
    if (pvkCreateRenderPass(s_vk.device, &rci, NULL, &s_e2.rp[fi][n]) != VK_SUCCESS)
        s_e2.rp[fi][n] = VK_NULL_HANDLE;
    return s_e2.rp[fi][n];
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

static int vk_eng_translate(const char* hlsl, int stage, VkShaderModule* out)
{
    u32 words = 0;
    int failed;
    VK_AUTO_COMPILE(failed = rsx_hlsl_to_spirv(hlsl, stage, s_g.spv, VK_SPV_WORDS, &words, s_g.log, sizeof s_g.log));
    if (failed || !words) {
        VK_LOG("engine: %s translation failed: %s\n",
               stage == RSX_SHADER_STAGE_VERTEX ? "vertex" : "fragment", s_g.log);
        return -1;
    }
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                    .codeSize = (size_t)words * 4u, .pCode = s_g.spv };
    return pvkCreateShaderModule(s_vk.device, &ci, NULL, out) == VK_SUCCESS ? 0 : -1;
}

/* A pixel program with a cube unit declares all sixteen units one by one
 * (TextureCube or Texture2D rsx_texN : register(tN)) instead of the
 * Texture2D array, and register(tN) is binding RSX_SPIRV_TEXTURE_BINDING + N
 * (rsx_shader_spirv.h): sixteen single bindings, where the shared layout has
 * one binding of sixteen. Those pipelines use this layout, made on first use
 * so a title without cube maps never builds it. */
static VkPipelineLayout vk_eng_split_layout(void)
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

static VkPipeline vk_eng_variant_ex(vk_eng_pipe* P, u32 topo_idx,
                                    VkRenderPass rp, VkPipelineLayout layout,
                                    VkPipelineCache pcache, int from_worker);

#define VK_ASYNC_MAX_WORKERS GFX_MAX_WORKERS
#define VK_ASYNC_QUEUE_CAP   VK_ENG_MAX_PIPE

typedef struct {
    int                inited;
    int                stop;
    u32                worker_count;
    HANDLE             threads[VK_ASYNC_MAX_WORKERS];
    VkPipelineCache    pcaches[VK_ASYNC_MAX_WORKERS];
    CRITICAL_SECTION   cs;
    CONDITION_VARIABLE cv_job;
    CONDITION_VARIABLE cv_done;
    u32                queue[VK_ASYNC_QUEUE_CAP];
    u32                q_head, q_tail, q_count;
    u32                in_flight;
    u64                queued;
    u64                completed;
    u64                failed;
    u64                skipped_draws;
    u64                worker_compile_us;
} vk_async_shader_state;

static vk_async_shader_state s_as;

static int vk_eng_translate_buf(const char* hlsl, int stage, u32* spv_buf,
                                char* log_buf, size_t log_cap, VkShaderModule* out)
{
    u32 words = 0;
    if (rsx_hlsl_to_spirv(hlsl, stage, spv_buf, VK_SPV_WORDS, &words, log_buf, (u32)log_cap) || !words) {
        VK_LOG("engine(async): %s translation failed: %s\n",
               stage == RSX_SHADER_STAGE_VERTEX ? "vertex" : "fragment", log_buf);
        return -1;
    }
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                    .codeSize = (size_t)words * 4u, .pCode = spv_buf };
    return pvkCreateShaderModule(s_vk.device, &ci, NULL, out) == VK_SUCCESS ? 0 : -1;
}

static DWORD WINAPI vk_async_shader_worker(LPVOID arg)
{
    const u32 wid = (u32)(uintptr_t)arg;
    u32* spv_buf = (u32*)malloc((size_t)VK_SPV_WORDS * sizeof(u32));
    char log_buf[1024];
    VkPipelineCache wcache = s_as.pcaches[wid];
    if (!spv_buf) return 0;

    for (;;) {
        u32 slot = VK_ENG_MAX_PIPE;
        EnterCriticalSection(&s_as.cs);
        while (!s_as.stop && s_as.q_count == 0)
            SleepConditionVariableCS(&s_as.cv_job, &s_as.cs, INFINITE);
        if (s_as.q_count > 0) {
            slot = s_as.queue[s_as.q_head];
            s_as.q_head = (s_as.q_head + 1u) % VK_ASYNC_QUEUE_CAP;
            s_as.q_count--;
        } else if (s_as.stop) {
            LeaveCriticalSection(&s_as.cs);
            break;
        }
        LeaveCriticalSection(&s_as.cs);

        if (slot < VK_ENG_MAX_PIPE) {
            vk_eng_pipe* P = &s_epipe[slot];
            const uint64_t t0 = rsx_prep_now_us();
            int ok = 0;
            if (P->async_vs_hlsl && P->async_ps_hlsl &&
                vk_eng_translate_buf(P->async_vs_hlsl, RSX_SHADER_STAGE_VERTEX, spv_buf, log_buf, sizeof log_buf, &P->vs) == 0) {
                if (vk_eng_translate_buf(P->async_ps_hlsl, RSX_SHADER_STAGE_FRAGMENT, spv_buf, log_buf, sizeof log_buf, &P->fs) == 0) {
                    /* Pre-build the two dominant topologies (TRIANGLE_LIST=3, TRIANGLE_STRIP=4)
                     * off the render thread so first draw is stall-free. */
                    if (P->async_rp && P->async_layout) {
                        vk_eng_variant_ex(P, 3u, P->async_rp, P->async_layout, wcache, 1);
                        vk_eng_variant_ex(P, 4u, P->async_rp, P->async_layout, wcache, 1);
                    }
                    ok = 1;
                } else {
                    pvkDestroyShaderModule(s_vk.device, P->vs, NULL);
                    P->vs = VK_NULL_HANDLE;
                }
            }
            const uint64_t dt_us = rsx_prep_now_us() - t0;
            free(P->async_vs_hlsl); P->async_vs_hlsl = NULL;
            free(P->async_ps_hlsl); P->async_ps_hlsl = NULL;
            InterlockedExchange(&P->async_state, ok ? 0 : 2);

            EnterCriticalSection(&s_as.cs);
            s_as.worker_compile_us += dt_us;
            if (ok) s_as.completed++; else s_as.failed++;
            const u64 done_now = s_as.completed;
            const u64 skipped_now = s_as.skipped_draws;
            const u64 compile_us_now = s_as.worker_compile_us;
            if (s_as.in_flight > 0) s_as.in_flight--;
            WakeAllConditionVariable(&s_as.cv_done);
            LeaveCriticalSection(&s_as.cs);
            if (ok && (done_now == 1 || done_now == 8 || done_now == 24)) {
                VK_LOG("shader mode(async): compiled=%llu skipped_draws=%llu total_worker_ms=%.1f\n",
                       (unsigned long long)done_now, (unsigned long long)skipped_now,
                       (double)compile_us_now / 1000.0);
            }
        }
    }
    free(spv_buf);
    return 0;
}

static void vk_async_shader_init(void)
{
    if (!s_vk.shader_async_on || s_as.inited) return;
    memset(&s_as, 0, sizeof s_as);
    InitializeCriticalSection(&s_as.cs);
    InitializeConditionVariable(&s_as.cv_job);
    InitializeConditionVariable(&s_as.cv_done);
    SYSTEM_INFO si; GetSystemInfo(&si);
    u32 nw = (u32)gfx_shader_workers((int)si.dwNumberOfProcessors);
    if (nw > VK_ASYNC_MAX_WORKERS) nw = VK_ASYNC_MAX_WORKERS;
    s_as.worker_count = 0;
    for (u32 i = 0; i < nw; i++) {
        VkPipelineCacheCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
        if (pvkCreatePipelineCache(s_vk.device, &pci, NULL, &s_as.pcaches[i]) != VK_SUCCESS)
            s_as.pcaches[i] = VK_NULL_HANDLE;
        HANDLE th = CreateThread(NULL, 0, vk_async_shader_worker, (LPVOID)(uintptr_t)i, 0, NULL);
        if (!th) {
            if (s_as.pcaches[i]) { pvkDestroyPipelineCache(s_vk.device, s_as.pcaches[i], NULL); s_as.pcaches[i] = VK_NULL_HANDLE; }
            break;
        }
        SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
        s_as.threads[s_as.worker_count++] = th;
    }
    if (s_as.worker_count == 0) {
        DeleteCriticalSection(&s_as.cs);
        s_vk.shader_async_on = 0;
        VK_LOG("shader mode: failed to start async worker threads; falling back to sync\n");
        return;
    }
    s_as.inited = 1;
    VK_LOG("shader mode: async multi-threaded active (%u worker thread(s), per-worker VkPipelineCache)\n",
           s_as.worker_count);
    gfx_report("shader_workers", (int)nw, (int)s_as.worker_count, s_as.worker_count == nw ? "" : "a thread could not be started");
}

static void vk_async_shader_wait_pipe(vk_eng_pipe* P)
{
    if (!s_as.inited) return;
    if (InterlockedCompareExchange(&P->async_state, 0, 0) != 1) return;
    EnterCriticalSection(&s_as.cs);
    while (InterlockedCompareExchange(&P->async_state, 0, 0) == 1)
        SleepConditionVariableCS(&s_as.cv_done, &s_as.cs, 100);
    LeaveCriticalSection(&s_as.cs);
}

static void vk_async_shader_shutdown(void)
{
    if (!s_as.inited) return;
    EnterCriticalSection(&s_as.cs);
    s_as.stop = 1;
    WakeAllConditionVariable(&s_as.cv_job);
    LeaveCriticalSection(&s_as.cs);
    if (s_as.worker_count > 0)
        WaitForMultipleObjects(s_as.worker_count, s_as.threads, TRUE, 10000);
    VkPipelineCache merge_list[VK_ASYNC_MAX_WORKERS];
    u32 merge_n = 0;
    for (u32 i = 0; i < s_as.worker_count; i++) {
        if (s_as.threads[i]) CloseHandle(s_as.threads[i]);
        if (s_as.pcaches[i]) merge_list[merge_n++] = s_as.pcaches[i];
    }
    if (merge_n > 0 && s_vk.pipe_cache && pvkMergePipelineCaches) {
        pvkMergePipelineCaches(s_vk.device, s_vk.pipe_cache, merge_n, merge_list);
    }
    for (u32 i = 0; i < merge_n; i++)
        pvkDestroyPipelineCache(s_vk.device, merge_list[i], NULL);
    VK_LOG("shader mode summary: mode=async workers=%u queued=%llu completed=%llu failed=%llu skipped_draws=%llu worker_compile_ms=%.1f\n",
           s_as.worker_count,
           (unsigned long long)s_as.queued,
           (unsigned long long)s_as.completed,
           (unsigned long long)s_as.failed,
           (unsigned long long)s_as.skipped_draws,
           (double)s_as.worker_compile_us / 1000.0);
    DeleteCriticalSection(&s_as.cs);
    memset(&s_as, 0, sizeof s_as);
}

/* Which blocks of 32 constants a vertex shader reads; all when it picks one by a computed number.
 * PS3RECOMP_VK_CONST_BLOCKS=0: always all. */
static u16 vk_const_blocks(const char* hlsl)
{
    const char* e = getenv("PS3RECOMP_VK_CONST_BLOCKS");
    const char* body = strstr(hlsl, "VSOutput main");
    u16 mask = 0;
    if ((e && *e == '0') || !body) return 0xFFFFu;
    for (const char* p = strstr(body, "vp_c["); p; p = strstr(p, "vp_c[")) {
        char* end;
        p += 5;
        if (*p < '0' || *p > '9') return 0xFFFFu;
        const unsigned long at = strtoul(p, &end, 10);
        if (*end != ']' || at >= 512u) return 0xFFFFu;
        mask |= (u16)(1u << (at >> 5));
    }
    return mask;
}
/* The vertex constants a draw with this pipeline needs, to their place in the UBO. */
static void vk_put_vs_constants(const vk_eng_pipe* P, u8* to, u32 bytes)
{
    const u8* const from = (const u8*)(s_e2.vs_src ? s_e2.vs_src : s_e2.ucpu);
    const u32 table = 512u * 16u;
    if (P->const_blocks == 0xFFFFu || bytes < table) { memcpy(to, from, bytes); return; }
    for (u32 m = P->const_blocks; m; m &= m - 1u) {
        const u32 b = (u32)__builtin_ctz(m);
        memcpy(to + b * 512u, from + b * 512u, 512u);
    }
    memcpy(to + table, from + table, bytes - table);      /* the viewport rows */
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
    P->rs = *rs;
    P->nslots = layout->count;
    P->stride = vertex_stride;
    P->rt_count = rt_count;
    P->rt_fmt = cf;
    P->cube_mask = vk_eng_cube_units(ps_hlsl);
    P->const_blocks = vk_const_blocks(vs_hlsl);

    if (s_vk.shader_async_on && s_as.inited) {
#ifdef _WIN32
        char* vs_dup = _strdup(vs_hlsl);
        char* ps_dup = _strdup(ps_hlsl);
#else
        char* vs_dup = strdup(vs_hlsl);
        char* ps_dup = strdup(ps_hlsl);
#endif
        if (vs_dup && ps_dup) {
            P->async_vs_hlsl = vs_dup;
            P->async_ps_hlsl = ps_dup;
            P->async_rp = vk_eng_render_pass(cf, rt_count);
            P->async_layout = P->cube_mask ? vk_eng_split_layout() : s_g.pipe_layout;
            P->used = 1;
            InterlockedExchange(&P->async_state, 1);
            EnterCriticalSection(&s_as.cs);
            if (s_as.q_count < VK_ASYNC_QUEUE_CAP) {
                s_as.queue[s_as.q_tail] = slot;
                s_as.q_tail = (s_as.q_tail + 1u) % VK_ASYNC_QUEUE_CAP;
                s_as.q_count++;
                s_as.in_flight++;
                s_as.queued++;
                WakeConditionVariable(&s_as.cv_job);
                LeaveCriticalSection(&s_as.cs);
                return slot + 1u;
            }
            LeaveCriticalSection(&s_as.cs);
            /* Queue full: fall through to synchronous compile. */
            free(P->async_vs_hlsl); P->async_vs_hlsl = NULL;
            free(P->async_ps_hlsl); P->async_ps_hlsl = NULL;
            InterlockedExchange(&P->async_state, 0);
            P->used = 0;
        } else {
            free(vs_dup); free(ps_dup);
        }
    }

    if (vk_eng_translate(vs_hlsl, RSX_SHADER_STAGE_VERTEX, &P->vs)) { memset(P, 0, sizeof *P); return 0; }
    if (vk_eng_translate(ps_hlsl, RSX_SHADER_STAGE_FRAGMENT, &P->fs)) {
        pvkDestroyShaderModule(s_vk.device, P->vs, NULL); memset(P, 0, sizeof *P); return 0;
    }
    P->used = 1;
    return slot + 1u;
}

static void vk_eng_pipeline_release(void* user, u32 pipeline)
{
    (void)user;
    if (s_eb_pending) vk_eng_flush();
    if (!pipeline || pipeline > VK_ENG_MAX_PIPE || !s_epipe[pipeline - 1].used) return;
    vk_eng_pipe* P = &s_epipe[pipeline - 1];
    vk_async_shader_wait_pipe(P);
    free(P->async_vs_hlsl); P->async_vs_hlsl = NULL;
    free(P->async_ps_hlsl); P->async_ps_hlsl = NULL;
    for (u32 t = 0; t < VK_ENG_TOPOLOGIES; t++)
        if (P->variant[t]) pvkDestroyPipeline(s_vk.device, P->variant[t], NULL);
    if (P->vs) pvkDestroyShaderModule(s_vk.device, P->vs, NULL);
    if (P->fs) pvkDestroyShaderModule(s_vk.device, P->fs, NULL);
    memset(P, 0, sizeof *P);
    if (s_e2.pipeline == pipeline) s_e2.pipeline = 0;
}

static VkPipeline vk_eng_variant_ex(vk_eng_pipe* P, u32 topo_idx,
                                    VkRenderPass rp, VkPipelineLayout layout,
                                    VkPipelineCache pcache, int from_worker)
{
    static const VkPrimitiveTopology topo[VK_ENG_TOPOLOGIES] = {
        VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
        VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
    if (P->variant[topo_idx]) return P->variant[topo_idx];
    if (!rp || !layout || P->nslots > VK_GUEST_ATTRS || !P->vs || !P->fs) return VK_NULL_HANDLE;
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
        .rasterizationSamples = s_vk.msaa_samples ? s_vk.msaa_samples : VK_SAMPLE_COUNT_1_BIT,
        .sampleShadingEnable = VK_FALSE,
        .minSampleShading = 1.0f };
    if (s_vk.shader_quality == 3 && s_vk.sample_shading_ok &&
        ms.rasterizationSamples != VK_SAMPLE_COUNT_1_BIT) {
        ms.sampleShadingEnable = VK_TRUE;
        ms.minSampleShading = 1.0f;
    }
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
    if (!from_worker && rs->depth_bounds_test && !s_vk.depth_bounds_ok && !(s_e2.warned & 64u)) {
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
            if (!from_worker && !(s_e2.warned & 256u)) {
                VK_LOG("engine: blending unsupported for colour format %d on this device; drawing unblended\n",
                       (int)P->rt_fmt);
                s_e2.warned |= 256u;
            }
        }
        cba[r] = (VkPipelineColorBlendAttachmentState){
            .blendEnable = tblend ? VK_TRUE : VK_FALSE,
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
    const uint64_t pipe_t0 = rsx_prep_now_us();
    const VkResult created = pvkCreateGraphicsPipelines(s_vk.device, pcache, 1, &gci, NULL,
                                                        &P->variant[topo_idx]);
    const unsigned pipe_us = (unsigned)(rsx_prep_now_us() - pipe_t0);
    if (created != VK_SUCCESS) {
        VK_LOG("engine: vkCreateGraphicsPipelines failed\n");
        P->variant[topo_idx] = VK_NULL_HANDLE;
        if (!from_worker) {
            rsx_prep_event("vulkan-pipeline", "graphics-fail", 0, pipe_us, "create");
            rsx_prep_count_failure("graphics-pipeline");
        }
    } else if (!from_worker) {
        char detail[32];
        snprintf(detail, sizeof detail, "topo=%u", topo_idx);
        rsx_prep_event("vulkan-pipeline", "graphics-create", 0, pipe_us, detail);
        rsx_prep_note_topology((unsigned)(P - s_epipe) + 1u, topo_idx);
    }
    return P->variant[topo_idx];
}

static VkPipeline vk_eng_variant(vk_eng_pipe* P, u32 topo_idx)
{
    if (P->variant[topo_idx]) return P->variant[topo_idx];
    VkRenderPass rp = vk_eng_render_pass(P->rt_fmt, P->rt_count);
    const VkPipelineLayout layout = P->cube_mask ? vk_eng_split_layout() : s_g.pipe_layout;
    VkPipeline p;
    VK_AUTO_COMPILE(p = vk_eng_variant_ex(P, topo_idx, rp, layout, s_vk.pipe_cache, 0));
    return p;
}

static void vk_eng_pipeline_warmup(void* user, u32 pipeline, u32 topo_mask)
{
    (void)user;
    if (!pipeline || pipeline > VK_ENG_MAX_PIPE || !s_epipe[pipeline - 1u].used) return;
    /* No recorded topology: shader modules already exist; do not invent a variant. */
    if (!topo_mask) return;
    vk_async_shader_wait_pipe(&s_epipe[pipeline - 1u]);
    if (InterlockedCompareExchange(&s_epipe[pipeline - 1u].async_state, 0, 0) != 0) return;
    for (u32 t = 0; t < VK_ENG_TOPOLOGIES; t++)
        if (topo_mask & (1u << t))
            vk_eng_variant(&s_epipe[pipeline - 1u], t);
}

static void vk_eng_bind_pipeline(void* user, u32 pipeline) { (void)user; s_e2.pipeline = pipeline; }

static void vk_eng2_shutdown(void* user)
{
    vk_async_shader_shutdown();
    for (u32 i = 1; i <= VK_ENG_MAX_PIPE; i++) vk_eng_pipeline_release(user, i);
    vk_eng_drop_framebuffers();
    for (u32 f = 0; f < VK_ENG_RT_FORMATS; f++) {
        for (u32 n = 0; n <= RSX_BE_MAX_COLOR_TARGETS; n++)
            if (s_e2.rp[f][n]) pvkDestroyRenderPass(s_vk.device, s_e2.rp[f][n], NULL);
        if (s_e2.rp_clear_color[f]) pvkDestroyRenderPass(s_vk.device, s_e2.rp_clear_color[f], NULL);
    }
    for (u32 i = 0; i < 4; i++)
        if (s_e2.rp_clear_depth[i]) pvkDestroyRenderPass(s_vk.device, s_e2.rp_clear_depth[i], NULL);
    vk_destroy_image(&s_e2.scratch_depth);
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
}
static void vk_eng_bind_ps_constants(void* user, const void* data, u32 bytes)
{
    (void)user;
    if (!s_g.on || !data || !vk_eng_ucpu()) { s_e2.ps_bytes = 0; return; }
    const u32 cap = (u32)(s_g.ubo.size - s_g.ps_off);
    if (bytes > cap) { bytes = cap; if (!(s_e2.warned & 4u)) { VK_LOG("engine: PS constants truncated\n"); s_e2.warned |= 4u; } }
    memcpy(s_e2.ucpu + s_g.ps_off, data, bytes);
    s_e2.ps_bytes = bytes;
}
static void vk_eng_bind_textures(void* user, const u32* textures,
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
    for (u32 i = 0; i < n; i++) key[i] = rt[i];
    key[RSX_BE_MAX_COLOR_TARGETS] = dkey;
    for (u32 i = 0; i < s_e2.fb_count; i++)
        if (!memcmp(s_e2.fb[i].key, key, sizeof key)) return s_e2.fb[i].fb;
    if (s_e2.fb_count >= VK_ENG_FB_CACHE) vk_eng_drop_framebuffers();
    const int use_msaa = (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT);
    VkImageView views[RSX_BE_MAX_COLOR_TARGETS * 2 + 1];
    for (u32 i = 0; i < n; i++)
        views[i] = use_msaa ? s_eobj[rt[i]].msaa.view : s_eobj[rt[i]].im.view;
    views[n] = dview;
    u32 att_count = n + 1;
    if (use_msaa) {
        for (u32 i = 0; i < n; i++) views[n + 1 + i] = s_eobj[rt[i]].im.view;
        att_count = 2u * n + 1u;
    }
    VkFramebufferCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                    .renderPass = rp, .attachmentCount = att_count, .pAttachments = views,
                                    .width = w, .height = h, .layers = 1 };
    VkFramebuffer fb = VK_NULL_HANDLE;
    if (pvkCreateFramebuffer(s_vk.device, &fci, NULL, &fb) != VK_SUCCESS) return VK_NULL_HANDLE;
    memcpy(s_e2.fb[s_e2.fb_count].key, key, sizeof key);
    s_e2.fb[s_e2.fb_count++].fb = fb;
    return fb;
}

/* Depth when the draw names no zeta: one scratch image, grown as needed and
 * cleared to the far plane when (re)created. Key 0xFFFFFFFF in the cache. */
static VkImageView vk_eng_scratch_depth(u32 w, u32 h)
{
    if (s_e2.scratch_depth.view && s_e2.scratch_w >= w && s_e2.scratch_h >= h)
        return s_e2.scratch_depth.view;
    vk_eng_drop_framebuffers();
    vk_destroy_image(&s_e2.scratch_depth);
    const VkSampleCountFlagBits smp = s_vk.msaa_samples ? s_vk.msaa_samples : VK_SAMPLE_COUNT_1_BIT;
    const int use_msaa = (smp > VK_SAMPLE_COUNT_1_BIT);
    if (vk_create_image_samples(&s_e2.scratch_depth, s_vk.depth_format, w, h, 1, smp,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                (use_msaa ? 0u : VK_IMAGE_USAGE_TRANSFER_DST_BIT),
                                s_vk.depth_aspect) || vk_begin())
        return VK_NULL_HANDLE;
    vk_barrier_image(s_e2.scratch_depth.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_UNDEFINED);
    if (use_msaa) {
        VkRenderPass drp = vk_eng_clear_depth_rp(1, 1);
        VkFramebuffer tmp_fb = VK_NULL_HANDLE;
        VkFramebufferCreateInfo dfci = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = drp, .attachmentCount = 1, .pAttachments = &s_e2.scratch_depth.view,
            .width = w, .height = h, .layers = 1
        };
        if (!drp || pvkCreateFramebuffer(s_vk.device, &dfci, NULL, &tmp_fb) != VK_SUCCESS)
            return VK_NULL_HANDLE;
        VkClearValue dcv = { .depthStencil = { 1.0f, 0 } };
        VkRenderPassBeginInfo rbi = {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = drp, .framebuffer = tmp_fb,
            .renderArea = { { 0, 0 }, { w, h } },
            .clearValueCount = 1, .pClearValues = &dcv,
        };
        pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        pvkCmdEndRenderPass(s_vk.cmd);
        int rc = vk_submit_and_wait();
        pvkDestroyFramebuffer(s_vk.device, tmp_fb, NULL);
        if (rc) return VK_NULL_HANDLE;
    } else {
        VkClearDepthStencilValue far_plane = { 1.0f, 0 };
        VkImageSubresourceRange r = { s_vk.depth_aspect, 0, 1, 0, 1 };
        pvkCmdClearDepthStencilImage(s_vk.cmd, s_e2.scratch_depth.img, VK_IMAGE_LAYOUT_GENERAL, &far_plane, 1, &r);
        if (vk_submit_and_wait()) return VK_NULL_HANDLE;
    }
    s_e2.scratch_w = w; s_e2.scratch_h = h;
    return s_e2.scratch_depth.view;
}

static int vk_eng_ensure_indices(VkDeviceSize bytes)
{
    if (s_e2.indices.buf && s_e2.indices.size >= bytes) return 0;
    VkDeviceSize size = s_e2.indices.size ? s_e2.indices.size : 64 * 1024;
    while (size < bytes) size *= 2;
    vk_destroy_buffer(&s_e2.indices);
    if (vk_create_host_buffer(&s_e2.indices, size, VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) return -1;
    return s_e2.indices.coherent ? 0 : -1;
}

/* rsx_be_sampler_desc is the registers decoded the D3D12 way; the wrap codes
 * stay the guest's 1..8, which vk_gcm_wrap already translates. */
static float vk_resolve_aniso(u8 game_max_aniso, int linear_filter)
{
    if (!s_vk.aniso_ok) return 1.0f;
    float eff = 1.0f;
    if (s_vk.aniso_req >= 2) {
        if (linear_filter) eff = s_vk.aniso_applied;
    } else if (game_max_aniso >= 2u) {
        eff = (float)game_max_aniso;
        if (eff > s_vk.aniso_hw_max) eff = s_vk.aniso_hw_max;
    }
    return eff >= 2.0f ? eff : 1.0f;
}

static VkSampler vk_eng_sampler(const rsx_be_sampler_desc* d)
{
    u32 lo, hi;
    memcpy(&lo, &d->min_lod, 4); memcpy(&hi, &d->max_lod, 4);
    const float eff_aniso = vk_resolve_aniso(d->max_aniso, d->min_linear || d->mag_linear);
    const u32 aniso_key = (u32)(eff_aniso + 0.5f) & 0x3Fu;
    const u32 sq_key = (u32)(s_vk.shader_quality & 3);
    const u64 key = (u64)d->min_linear | ((u64)d->mag_linear << 1) | ((u64)d->mip_linear << 2)
                  | ((u64)d->mip_present << 3) | ((u64)(d->wrap_s & 0xF) << 4)
                  | ((u64)(d->wrap_t & 0xF) << 8) | ((u64)(d->wrap_r & 0xF) << 12)
                  | ((u64)(lo >> 16) << 16) | ((u64)(hi >> 16) << 32)
                  | ((u64)(d->border & 0x3u) << 48) | ((u64)sq_key << 50) | ((u64)aniso_key << 52);
    for (u32 i = 0; i < s_esamp_count; i++) if (s_esamp[i].key == key) return s_esamp[i].s;
    if (s_esamp_count >= VK_ENG_SAMP_CACHE) return s_vk.sampler;
    float min_lod = d->min_lod, max_lod = d->mip_present ? d->max_lod : d->min_lod;
    if (max_lod < min_lod) max_lod = min_lod;
    const VkBool32 aniso_on = (s_vk.aniso_ok && eff_aniso >= 2.0f) ? VK_TRUE : VK_FALSE;
    VkSamplerMipmapMode mip_mode = d->mip_linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    float lod_bias = 0.0f;
    if (s_vk.shader_quality == 1) {
        /* Low: nearest mip selection + slight positive LOD bias on mipped textures. */
        mip_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        if (d->mip_present) lod_bias = 0.5f;
    } else if (s_vk.shader_quality == 2) {
        /* High: promote linear mipped textures to trilinear with -0.25 LOD bias. */
        if ((d->min_linear || d->mag_linear) && d->mip_present) {
            mip_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            lod_bias = -0.25f;
        }
    } else if (s_vk.shader_quality == 3) {
        /* Ultra: trilinear + sharper -0.5 LOD bias (plus per-sample shading when MSAA>1x). */
        if ((d->min_linear || d->mag_linear) && d->mip_present) {
            mip_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            lod_bias = -0.5f;
        }
    }
    VkSamplerCreateInfo sci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = d->mag_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .minFilter = d->min_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .mipmapMode = mip_mode,
        .addressModeU = vk_gcm_wrap(d->wrap_s), .addressModeV = vk_gcm_wrap(d->wrap_t),
        .addressModeW = vk_gcm_wrap(d->wrap_r),
        .mipLodBias = lod_bias,
        .anisotropyEnable = aniso_on,
        .maxAnisotropy = aniso_on ? eff_aniso : 1.0f,
        .minLod = min_lod, .maxLod = max_lod,
        .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK };
    VkSampler smp;
    if (pvkCreateSampler(s_vk.device, &sci, NULL, &smp) != VK_SUCCESS) return s_vk.sampler;
    if (aniso_on) {
        s_vk.aniso_samplers_created++;
        if (s_vk.aniso_req < 2 && d->max_aniso >= 2u) s_vk.aniso_game_samplers++;
        if (s_vk.aniso_samplers_created == 1 || s_vk.aniso_samplers_created == 8 || s_vk.aniso_samplers_created == 32) {
            VK_LOG("aniso sampler #%llu created: maxAnisotropy=%.0fx (min_lin=%u mag_lin=%u mip=%u game_aniso=%u total_samplers=%u)\n",
                   (unsigned long long)s_vk.aniso_samplers_created, eff_aniso,
                   (unsigned)d->min_linear, (unsigned)d->mag_linear, (unsigned)d->mip_present,
                   (unsigned)d->max_aniso, s_esamp_count + 1u);
        }
    }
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
#define VK_EB_VB_BYTES   (64u << 20)
#define VK_EB_IB_BYTES   (16u << 20)
#define VK_EB_UB_BYTES   (32u << 20)
#define VK_EB_SB_BYTES   (64u << 20)   /* texture upload staging */
#define VK_EB_MAX_SETS   1024u

static struct {
    int              on;            /* -1 undecided, 0 off, 1 on */
    u32              max_draws;
    vk_buffer        vb, ib, ub, sb;
    VkDeviceSize     vb_head, ib_head, ub_head, sb_head, ub_align;
    VkDescriptorPool pool;
    u32              sets;
    unsigned long long draws, flushes;
} s_eb = { .on = -1 };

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
    VkDescriptorPoolSize ps[3] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * VK_EB_MAX_SETS },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, RSX_MAX_TEXTURES * VK_EB_MAX_SETS },
        { VK_DESCRIPTOR_TYPE_SAMPLER, RSX_MAX_TEXTURES * VK_EB_MAX_SETS },
    };
    VkDescriptorPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                       .maxSets = VK_EB_MAX_SETS, .poolSizeCount = 3, .pPoolSizes = ps };
    if (vk_create_host_buffer(&s_eb.vb, VK_EB_VB_BYTES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) || !s_eb.vb.coherent ||
        vk_create_host_buffer(&s_eb.ib, VK_EB_IB_BYTES, VK_BUFFER_USAGE_INDEX_BUFFER_BIT) || !s_eb.ib.coherent ||
        vk_create_host_buffer(&s_eb.ub, VK_EB_UB_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT) || !s_eb.ub.coherent ||
        vk_create_host_buffer(&s_eb.sb, VK_EB_SB_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) || !s_eb.sb.coherent ||
        pvkCreateDescriptorPool(s_vk.device, &pci, NULL, &s_eb.pool) != VK_SUCCESS) {
        VK_LOG("draw batching: no host-coherent ring memory, staying off\n");
        return 0;
    }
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
    if (s_cur == 1 && s_slot[0].ready) {    /* the primary objects are slot 0's again */
        s_cur = 0;
        s_vk.cmd = s_slot[0].cmd; s_vk.fence = s_slot[0].fence;
        s_eb.vb = s_slot[0].vb; s_eb.ib = s_slot[0].ib; s_eb.ub = s_slot[0].ub; s_eb.sb = s_slot[0].sb;
        s_eb.pool = s_slot[0].pool;
    }
    /* Slot 1 owns its own cmd/fence/rings; slot 0 aliases the primary objects
     * and s_eb's rings — free those once below. */
    if (s_slot[1].ready) {
        /* Command buffers are freed with the pool; only the fence is owned here. */
        if (s_slot[1].fence) pvkDestroyFence(s_vk.device, s_slot[1].fence, NULL);
        if (s_slot[1].done) pvkDestroySemaphore(s_vk.device, s_slot[1].done, NULL);
        vk_destroy_buffer(&s_slot[1].vb);
        vk_destroy_buffer(&s_slot[1].ib);
        vk_destroy_buffer(&s_slot[1].ub);
        vk_destroy_buffer(&s_slot[1].sb);
        if (s_slot[1].pool) pvkDestroyDescriptorPool(s_vk.device, s_slot[1].pool, NULL);
    }
    if (s_slot[0].done) pvkDestroySemaphore(s_vk.device, s_slot[0].done, NULL);
    memset(s_slot, 0, sizeof s_slot);
    vk_destroy_buffer(&s_eb.vb);
    vk_destroy_buffer(&s_eb.ib);
    vk_destroy_buffer(&s_eb.ub);
    vk_destroy_buffer(&s_eb.sb);
    if (s_eb.pool) pvkDestroyDescriptorPool(s_vk.device, s_eb.pool, NULL);
    memset(&s_eb, 0, sizeof s_eb);
    s_eb.on = -1;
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
    if (!s_eb_pending && vk_begin()) return -1;
    vk_eb_end_rp();
    vk_cmd_after_everything(s_vk.cmd);
    region->bufferOffset = off;
    pvkCmdCopyBufferToImage(s_vk.cmd, s_eb.sb.buf, img, VK_IMAGE_LAYOUT_GENERAL, 1, region);
    vk_barrier_image(img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    if (++s_eb_pending >= s_eb.max_draws) vk_eng_flush();
    return 0;
}

/* Ensure the second recording slot exists (command buffer, fence, rings, pool).
 * Returns 0 on success. On failure async stays off for this process. */
static int vk_slot_ensure_other(void)
{
    const int o = s_cur ^ 1;
    if (s_slot[o].ready) return 0;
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
        vk_create_host_buffer(&s_slot[o].vb, VK_EB_VB_BYTES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        !s_slot[o].vb.coherent ||
        vk_create_host_buffer(&s_slot[o].ib, VK_EB_IB_BYTES, VK_BUFFER_USAGE_INDEX_BUFFER_BIT) ||
        !s_slot[o].ib.coherent ||
        vk_create_host_buffer(&s_slot[o].ub, VK_EB_UB_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT) ||
        !s_slot[o].ub.coherent ||
        vk_create_host_buffer(&s_slot[o].sb, VK_EB_SB_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
        !s_slot[o].sb.coherent ||
        pvkCreateDescriptorPool(s_vk.device, &pci, NULL, &s_slot[o].pool) != VK_SUCCESS) {
        VK_LOG("draw batching: second slot allocation failed; keeping submit+wait\n");
        return -1;
    }
    s_slot[o].ready = 1;
    s_slot[o].inflight = 0;
    VK_LOG("draw batching: async two-slot submit on (RSX_VK_SYNC=1 restores wait)\n");
    return 0;
}

/* Submit the open batch without waiting; record the next into the other slot.
 * Falls back to submit+wait when RSX_VK_SYNC=1 or the second slot is unavailable. */
static int vk_submit_async(void)
{
    static int no_slots;
    const int asked = s_vk.strict_mode || gfx_live(GFX_GPU_SYNC);
    if (!asked && !no_slots && vk_slot_ensure_other() != 0) no_slots = 1;
    const int sync = asked || no_slots;
    if (sync || !s_slot[0].ready) return vk_submit_and_wait();

    const int o = s_cur ^ 1;
    vk_gt_end(s_vk.cmd, (u32)s_cur);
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
    VK_CHECK(vk_queue_submit(&si, s_vk.fence), "vkQueueSubmit");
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

    if (s_slot[o].inflight) {
        const double tw = s_vk.fps_on ? vk_now_seconds() : 0.0;
        pvkWaitForFences(s_vk.device, 1, &s_slot[o].fence, VK_TRUE, UINT64_MAX);
        if (s_vk.fps_on) { s_sync_n++; s_sync_wait_s += vk_now_seconds() - tw; }
        s_slot[o].inflight = 0;
        vk_gt_collect((u32)o);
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

static void vk_eng_flush(void)
{
    if (!s_eb_pending) return;
    vk_eb_end_rp();
    s_eb_pending = 0;               /* first: the submit below must not re-enter */
    /* Default async (Vekta two-frames-in-flight). RSX_VK_SYNC=1 waits each batch. */
    (void)vk_submit_async();
    s_eb.vb_head = s_eb.ib_head = s_eb.ub_head = s_eb.sb_head = 0;
    if (s_eb.sets) { pvkResetDescriptorPool(s_vk.device, s_eb.pool, 0); s_eb.sets = 0; }
    if ((++s_eb.flushes & 0x3FFFu) == 0)
        VK_LOG("draw batching: %llu draws in %llu submissions\n", s_eb.draws, s_eb.flushes);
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
    for (u32 u = 0; u < RSX_MAX_TEXTURES; u++) {
        const int cube = (P->cube_mask >> u) & 1u;
        VkImageView v = ((s_e2.tex_mask >> u) & 1u) ? vk_eng_sample_view(s_e2.tex[u], cube)
                                                     : VK_NULL_HANDLE;
        VkSampler smp = v ? vk_eng_sampler(&s_e2.samp[u]) : s_vk.sampler;
        ii[u] = (VkDescriptorImageInfo){ VK_NULL_HANDLE,
                                         v ? v : (cube ? dummy_cube : dummy_2d),
                                         VK_IMAGE_LAYOUT_GENERAL };
        si[u] = (VkDescriptorImageInfo){ smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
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
    const uint64_t desc_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    pvkUpdateDescriptorSets(s_vk.device, n, w, 0, NULL);
    if (desc_t0) rsx_drain_prof_add(RSX_DPROF_DESC, rsx_prep_now_us() - desc_t0);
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

/* A draw's vertices and indices already in GPU memory (converted-vertex cache). */
typedef struct { VkBuffer buf; VkDeviceSize voff, ioff; } vk_eng_src;

static void vk_eng_draw_body_inner(void* user, rsx_topology topology, const void* vertices, u32 vertex_count,
                             u32 stride, const u32* indices, u32 index_count, const vk_eng_src* cached)
{
    (void)user;
    if (!s_e2.pipeline || !(vertices || cached) || !vertex_count || !stride) { vk_draw_audit("no-state", 0, 0); return; }
    if (topology < RSX_TOPOLOGY_POINTS || topology > RSX_TOPOLOGY_TRIANGLE_STRIP) { vk_draw_audit("topology", 0, 0); return; }
    vk_eng_pipe* P = &s_epipe[s_e2.pipeline - 1];
    if (!P->used || stride != P->stride) { vk_draw_audit("stride", 0, 0); return; }
    {
        const LONG ast = InterlockedCompareExchange(&P->async_state, 0, 0);
        if (ast != 0) {
            if (ast == 1) s_as.skipped_draws++;
            vk_draw_audit("async-compiling", 0, 0);
            return;
        }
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
    const int use_msaa = (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT);
    vk_eng_obj* zo = vk_eng_get(s_eng_bound.depth, VK_ENG_DEPTH);
    VkImageView zo_view = zo ? (use_msaa ? zo->msaa.view : zo->im.view) : VK_NULL_HANDLE;
    VkImageView dview = (zo && zo_view && zo->w >= w && zo->h >= h) ? zo_view : vk_eng_scratch_depth(w, h);
    if (!dview) { vk_draw_audit("no-depth", 0, 0); return; }
    const u32 dkey = (zo && dview == zo_view) ? s_eng_bound.depth : 0xFFFFFFFFu;

    const uint64_t lookup_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    VkPipeline pipe = vk_eng_variant(P, (u32)topology - 1u);
    VkRenderPass rp = vk_eng_render_pass(P->rt_fmt, n);
    VkFramebuffer fb = vk_eng_framebuffer(rp, s_eng_bound.rt, n, dview, dkey, w, h);
    if (lookup_t0) rsx_drain_prof_add(RSX_DPROF_LOOKUP, rsx_prep_now_us() - lookup_t0);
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
            const VkDeviceSize uvs = vk_eb_take(&uh, VK_EB_UB_BYTES, vsb, s_eb.ub_align);
            const VkDeviceSize ups = uvs == (VkDeviceSize)-1 ? uvs : vk_eb_take(&uh, VK_EB_UB_BYTES, psb, s_eb.ub_align);
            if (voff != (VkDeviceSize)-1 && ioff != (VkDeviceSize)-1 && ups != (VkDeviceSize)-1 &&
                s_eb.sets < VK_EB_MAX_SETS) {
                VkDescriptorSetLayout lay = P->cube_mask ? s_e2.split_layout : s_g.set_layout;
                VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                    .descriptorPool = s_eb.pool, .descriptorSetCount = 1,
                                                    .pSetLayouts = &lay };
                const uint64_t alloc_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
                const VkResult alloc_rc = pvkAllocateDescriptorSets(s_vk.device, &dai, &set);
                if (alloc_t0) rsx_drain_prof_add(RSX_DPROF_ALLOC, rsx_prep_now_us() - alloc_t0);
                if (alloc_rc == VK_SUCCESS) {
                    s_eb.sets++;
                    s_eb.vb_head = vh; s_eb.ib_head = ih; s_eb.ub_head = uh;
                    const uint64_t copy_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
                    vk_put_vs_constants(P, (u8*)s_eb.ub.ptr + uvs, vsb);
                    memcpy((u8*)s_eb.ub.ptr + ups, vk_eng_ucpu() + s_g.ps_off, psb);
                    if (copy_t0) rsx_drain_prof_add(RSX_DPROF_COPY, rsx_prep_now_us() - copy_t0);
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
    if (batched) {
        if (cached) {
            vbuf = cached->buf; ibuf = cached->buf;
            voff = cached->voff; ioff = cached->ioff;
        } else {
            const uint64_t copy_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
            memcpy((u8*)s_eb.vb.ptr + voff, vertices, (size_t)vbytes);
            if (ibytes) memcpy((u8*)s_eb.ib.ptr + ioff, indices, (size_t)ibytes);
            if (copy_t0) rsx_drain_prof_add(RSX_DPROF_COPY, rsx_prep_now_us() - copy_t0);
            vbuf = s_eb.vb.buf; ibuf = s_eb.ib.buf;
        }
        if (!s_eb_pending && vk_begin()) { vk_draw_audit("begin", 0, 0); return; }
    } else {
        if (s_eb_pending) vk_eng_flush();
        if (cached) {
            vbuf = cached->buf; ibuf = cached->buf;
            voff = cached->voff; ioff = cached->ioff;
        } else {
            if (vk_ensure_vertex_buffer(vbytes)) { vk_draw_audit("vertex-buffer", 0, 0); return; }
            memcpy(s_vk.vertices.ptr, vertices, (size_t)vbytes);
            if (ibytes) {
                if (vk_eng_ensure_indices(ibytes)) { vk_draw_audit("index-buffer", 0, 0); return; }
                memcpy(s_e2.indices.ptr, indices, (size_t)ibytes);
            }
            vbuf = s_vk.vertices.buf; ibuf = s_e2.indices.buf; voff = ioff = 0;
        }
        if (!vk_eng_ucpu()) { vk_draw_audit("no-ucpu", 0, 0); return; }
        vk_put_vs_constants(P, (u8*)s_g.ubo.ptr, vsb);
        memcpy((u8*)s_g.ubo.ptr + s_g.ps_off, s_e2.ucpu + s_g.ps_off, psb);
        set = vk_eng_write_descriptors(P);
        if (!set) { vk_draw_audit("no-set", 0, 0); return; }
        if (vk_begin()) { vk_draw_audit("begin", 0, 0); return; }
    }
    const int same_rp = batched && s_eb_rp_open &&
                        s_eb_rp == rp && s_eb_fb == fb &&
                        s_eb_rp_w == w && s_eb_rp_h == h;
    const uint64_t rp_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    if (!same_rp) {
        vk_eb_end_rp();
        if (batched) {
            const int full_b = s_vk.strict_mode || gfx_live(GFX_FULL_BARRIER) != 0;   /* on unless turned off */
            if (full_b) vk_cmd_after_everything(s_vk.cmd);
        }
        /* Everything submitted before is complete (each submission is waited
         * on); this orders memory for the surfaces this draw touches. */
        for (u32 i = 0; i < n; i++) {
            if (use_msaa && s_eobj[s_eng_bound.rt[i]].msaa.img)
                vk_barrier_image(s_eobj[s_eng_bound.rt[i]].msaa.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
            vk_barrier_image(s_eobj[s_eng_bound.rt[i]].im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        }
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
        if (use_msaa) {
            for (u32 i = 0; i < n; i++)
                if (s_eobj[s_eng_bound.rt[i]].ms_stale) vk_ms_move(s_vk.cmd, &s_eobj[s_eng_bound.rt[i]], 0);
            if (zo && dview == zo_view) {
                if (zo->ms_stale) vk_ms_move(s_vk.cmd, zo, 0);
                zo->im_stale = 1;
            }
        }
        VkRenderPassBeginInfo rbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                      .renderPass = rp, .framebuffer = fb,
                                      .renderArea = { { 0, 0 }, { w, h } } };
        pvkCmdBeginRenderPass(s_vk.cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        if (batched) {
            s_eb_rp_open = 1; s_eb_rp = rp; s_eb_fb = fb;
            s_eb_rp_w = w; s_eb_rp_h = h;
        }
    }
    if (rp_t0) rsx_drain_prof_add(RSX_DPROF_RP, rsx_prep_now_us() - rp_t0);
    const uint64_t cmd_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    pvkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    const float sx = vk_eng_scale_x(rt0), sy = vk_eng_scale_y(rt0);
    VkViewport vp = { 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f };
    if (s_e2.have_vp && s_e2.vp[2] > 0.0f && s_e2.vp[3] > 0.0f) {
        vp.x = s_e2.vp[0] * sx; vp.y = s_e2.vp[1] * sy; vp.width = s_e2.vp[2] * sx; vp.height = s_e2.vp[3] * sy;
    }
    VkRect2D sc = { { 0, 0 }, { w, h } };
    if (s_e2.have_sc) {                       /* clamped: Vulkan rejects negative or over-size */
        const u32 left = (u32)((float)s_e2.sc[0] * sx + 0.5f), top = (u32)((float)s_e2.sc[1] * sy + 0.5f);
        u32 x0 = left < w ? left : w, y0 = top < h ? top : h;
        u32 x1 = (u32)((float)(s_e2.sc[0] + s_e2.sc[2]) * sx + 0.5f), y1 = (u32)((float)(s_e2.sc[1] + s_e2.sc[3]) * sy + 0.5f);
        if (x1 > w) x1 = w;
        if (y1 > h) y1 = h;
        sc.offset.x = (int32_t)x0; sc.offset.y = (int32_t)y0;
        sc.extent.width = x1 > x0 ? x1 - x0 : 0; sc.extent.height = y1 > y0 ? y1 - y0 : 0;
    }
    pvkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    pvkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    pvkCmdSetStencilReference(s_vk.cmd, VK_STENCIL_FACE_FRONT_AND_BACK, s_e2.stencil_ref & 0xFFu);
    pvkCmdSetBlendConstants(s_vk.cmd, s_e2.blend_color);
    if (s_vk.depth_bounds_ok)
        pvkCmdSetDepthBounds(s_vk.cmd, s_e2.depth_bounds[0], s_e2.depth_bounds[1]);
    pvkCmdSetDepthBias(s_vk.cmd, s_e2.depth_bias[0], 0.0f, s_e2.depth_bias[1]);
    pvkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                             P->cube_mask ? s_e2.split_pipe_layout : s_g.pipe_layout,
                             0, 1, &set, 0, NULL);
    pvkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &vbuf, &voff);
    if (has_idx) {
        pvkCmdBindIndexBuffer(s_vk.cmd, ibuf, ioff, VK_INDEX_TYPE_UINT32);
        pvkCmdDrawIndexed(s_vk.cmd, index_count, 1, 0, 0, 0);
        vk_draw_audit(NULL, 1, index_count);
    } else {
        pvkCmdDraw(s_vk.cmd, vertex_count, 1, 0, 0);
        vk_draw_audit(NULL, 0, vertex_count);
    }
    if (cmd_t0) rsx_drain_prof_add(RSX_DPROF_CMD, rsx_prep_now_us() - cmd_t0);
    if (!batched) { pvkCmdEndRenderPass(s_vk.cmd); vk_submit_and_wait(); }
    else {
        s_eb.draws++;
        if (++s_eb_pending >= s_eb.max_draws) vk_eng_flush();
    }
}

static void vk_eng_draw_body(void* user, rsx_topology topology, const void* vertices, u32 vertex_count,
                             u32 stride, const u32* indices, u32 index_count, const vk_eng_src* cached)
{
    const uint64_t draw_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    vk_eng_draw_body_inner(user, topology, vertices, vertex_count, stride, indices, index_count, cached);
    if (draw_t0) rsx_drain_prof_add(RSX_DPROF_DRAW, rsx_prep_now_us() - draw_t0);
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
                                  VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT) ||
            !s_vcc[i].coherent) {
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
    /* Restage from the chunk CPU mapping. Binding the chunk VkBuffer directly
     * (Vekta 2063) under-draws Sonic (~1.8k vs ~7k draws/s) with 0 verify
     * mismatches even with a HOST→VERTEX barrier before the render pass —
     * leave that path for a validation-layer pass. Engine convert-skip still
     * helps titles where fetch dominates; Sonic keeps VCACHE off by default. */
    if (!chunk || chunk > VK_VC_MAX_CHUNKS || !s_vcc[chunk - 1u].ptr || !stride || !vertex_count)
        return;
    const u8* base = (const u8*)s_vcc[chunk - 1u].ptr;
    vk_eng_draw_body(user, topology, base + vb_off, vertex_count, stride,
                     index_count ? (const u32*)(base + ib_off) : NULL, index_count, NULL);
}

static u64 vk_eng_commit_serial(void* user, u64* completed)
{
    (void)user;
    if (completed) *completed = s_ser.done;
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
    .depth_target_write   = vk_eng_depth_target_write,
    .color_target_write   = vk_eng_color_target_write,
    /* Every draw and every upload submits and waits, so an upload runs after
     * each earlier draw that sampled the old bytes has completed. */
    .texture_upload_ordered = 1,
    .vcache_chunk_create  = vk_eng_vcache_chunk_create,
    .vcache_chunk_release = vk_eng_vcache_chunk_release,
    .draw_cached          = vk_eng_draw_cached,
    .commit_serial        = vk_eng_commit_serial,
    .pipeline_warmup      = vk_eng_pipeline_warmup,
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
    if (e && !strcmp(e, "off")) return NULL;   /* in memory only */
    if (e && e[0] && e[0] != '0') return e;
    return "ps3recomp_pipeline.cache";
}

static void vk_uuid_text(const uint8_t uuid[16], char* out, size_t n)
{
    static const char* hex = "0123456789abcdef";
    if (n < 33) { if (n) out[0] = 0; return; }
    for (int i = 0; i < 16; i++) {
        out[i * 2] = hex[uuid[i] >> 4];
        out[i * 2 + 1] = hex[uuid[i] & 0xF];
    }
    out[32] = 0;
}

/* Sidecar only. The VkPipelineCache blob itself stays the driver's format.
 * A missing sidecar is a legacy cache and is kept. A UUID mismatch is renamed
 * aside, not deleted. */
static void vk_pipe_cache_meta_path(const char* cache, char* out, size_t n)
{
    snprintf(out, n, "%s.meta", cache);
}

static int vk_pipe_cache_uuid_ok(const char* cache, const uint8_t uuid[16])
{
    char meta[600], line[128], got[40], want[40];
    vk_pipe_cache_meta_path(cache, meta, sizeof meta);
    FILE* f = fopen(meta, "r");
    if (!f) return 1;
    int saw = 0, ok = 1;
    vk_uuid_text(uuid, want, sizeof want);
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "uuid=", 5) == 0) {
            saw = 1;
            snprintf(got, sizeof got, "%.32s", line + 5);
            if (strcmp(got, want) != 0) ok = 0;
        }
    }
    fclose(f);
    return !saw || ok;
}

static void vk_pipe_cache_write_meta(const char* cache, const VkPhysicalDeviceProperties* props)
{
    char meta[600], tmp[640], uuid[40];
    vk_pipe_cache_meta_path(cache, meta, sizeof meta);
    snprintf(tmp, sizeof tmp, "%s.tmp", meta);
    vk_uuid_text(props->pipelineCacheUUID, uuid, sizeof uuid);
    FILE* f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "uuid=%s\nvendor=0x%X\ndevice=0x%X\ndriver=0x%X\napi=0x%X\nname=%s\n",
            uuid, props->vendorID, props->deviceID, props->driverVersion,
            props->apiVersion, props->deviceName);
    if (fclose(f) != 0) { remove(tmp); return; }
#ifdef _WIN32
    remove(meta);
#endif
    if (rename(tmp, meta) != 0) remove(tmp);
}

static void vk_pipe_cache_load(void)
{
    const char* path = vk_pipe_cache_path();
    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof props);
    pvkGetPhysicalDeviceProperties(s_vk.phys, &props);
    if (path && !vk_pipe_cache_uuid_ok(path, props.pipelineCacheUUID)) {
        char aside[700];
        snprintf(aside, sizeof aside, "%s.rejected", path);
        if (rename(path, aside) != 0) {
            snprintf(aside, sizeof aside, "%s.rejected-%llu", path,
                     (unsigned long long)rsx_prep_now_us());
            rename(path, aside);
        }
        VK_LOG("pipeline cache: UUID mismatch, kept previous file as %s\n", aside);
    }
    size_t n = 0;
    void* bytes = NULL;
    FILE* f = path ? fopen(path, "rb") : NULL;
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
        /* Driver rejected the blob. Keep the file and retry empty. */
        free(bytes);
        bytes = NULL;
        n = 0;
        ci.initialDataSize = 0;
        ci.pInitialData = NULL;
        if (pvkCreatePipelineCache(s_vk.device, &ci, NULL, &s_vk.pipe_cache) != VK_SUCCESS) {
            s_vk.pipe_cache = VK_NULL_HANDLE;
            VK_LOG("pipeline cache: create failed\n");
            return;
        }
        VK_LOG("pipeline cache: driver rejected %s; started empty\n", path ? path : "an empty cache");
    } else {
        VK_LOG("pipeline cache: %s (%zu bytes initial)\n", path ? path : "off, in memory only", n);
    }
    rsx_prep_set_pipeline_cache_bytes((uint64_t)n);
    if (path) vk_pipe_cache_write_meta(path, &props);
    free(bytes);
}

static void vk_pipe_cache_save(void)
{
    const char* path = vk_pipe_cache_path();
    if (!path || !s_vk.device || !s_vk.pipe_cache || !pvkGetPipelineCacheData) return;
    size_t n = 0;
    if (pvkGetPipelineCacheData(s_vk.device, s_vk.pipe_cache, &n, NULL) != VK_SUCCESS || !n) return;
    void* bytes = malloc(n);
    if (!bytes) return;
    if (pvkGetPipelineCacheData(s_vk.device, s_vk.pipe_cache, &n, bytes) == VK_SUCCESS) {
        FILE* f = fopen(path, "wb");
        if (f) {
            fwrite(bytes, 1, n, f);
            fclose(f);
            VK_LOG("pipeline cache: saved %zu bytes to %s\n", n, path);
        }
    }
    free(bytes);
}

void rsx_vulkan_backend_flush_pipeline_cache(void)
{
    if (s_as.inited && s_vk.device && s_vk.pipe_cache && pvkMergePipelineCaches) {
        VkPipelineCache merge_list[VK_ASYNC_MAX_WORKERS];
        u32 merge_n = 0;
        for (u32 i = 0; i < s_as.worker_count; i++)
            if (s_as.pcaches[i]) merge_list[merge_n++] = s_as.pcaches[i];
        if (merge_n)
            pvkMergePipelineCaches(s_vk.device, s_vk.pipe_cache, merge_n, merge_list);
    }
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
    s_vk.dump_path = getenv("PS3RECOMP_VK_DUMP");
    /* Writing a full frame to disk on every present costs more than the
     * present itself and slows a title enough to change what it does; a
     * live title wants one now and then, not all of them. */
    { const char* e = getenv("PS3RECOMP_VK_DUMP_EVERY");
      s_vk.dump_every = (e && atoi(e) > 0) ? (u32)atoi(e) : 1; }
    { s_vk.fps_on = gfx_live(GFX_FPS_LOG);
      metal_frame_rate_reset(&s_vk.fps, vk_now_seconds()); }

open_window:
    s_vk.width  = width  ? width  : 1280;
    s_vk.height = height ? height : 720;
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
            if (vk_window_other_driver()) {
                VK_LOG("%s\n", why);
                goto reopen_window;
            }
            vk_window_drop(why);
        }
    }
    if (vk_pick_device()) {
        if (!s_vk.windowed) return -1;
        if (vk_window_other_driver()) {
reopen_window:
            vk_window_drop(NULL);
            pvkDestroyInstance(s_vk.instance, NULL);
            s_vk.instance = VK_NULL_HANDLE;
            goto open_window;
        }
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
    /* User clip planes (rsx_vp_apply_user_clip) write ClipDistance. */
    want.shaderClipDistance = have.shaderClipDistance;
    s_vk.bc_ok = have.textureCompressionBC ? 1 : 0;
    /* The depth bounds test: a deferred renderer bounds its light pass to
     * the geometry and its sky to the far plane with it. Optional in
     * Vulkan; without it the test stays off, as before. */
    want.depthBounds = have.depthBounds;
    s_vk.depth_bounds_ok = have.depthBounds ? 1 : 0;
    /* SET_ZMIN_MAX_CONTROL's depth clamp (rs->depth_clamp). Optional too;
     * without it such draws are clipped, as before. */
    want.depthClamp = have.depthClamp;
    s_vk.depth_clamp_ok = have.depthClamp ? 1 : 0;
    /* Per-target colour mask and blend enable (an MRT set's targets B..D
     * have their own); without it every target takes target A's. */
    want.independentBlend = have.independentBlend;
    s_vk.indep_blend_ok = have.independentBlend ? 1 : 0;
    /* Anisotropic texture filtering: enabled only when the device supports it. */
    want.samplerAnisotropy = have.samplerAnisotropy;
    want.sampleRateShading = have.sampleRateShading;
    s_vk.aniso_ok = have.samplerAnisotropy ? 1 : 0;
    s_vk.sample_shading_ok = have.sampleRateShading ? 1 : 0;
    {
        s_vk.shader_quality = gfx_live(GFX_QUALITY);
        static const char* const sq_names[4] = { "auto", "low", "high", "ultra" };
        VK_LOG("shader quality: %s (spirv_opt_size=%d sample_shading_hw=%d)\n",
               sq_names[s_vk.shader_quality], s_vk.shader_quality == 1 ? 1 : 0, s_vk.sample_shading_ok);
    }
    {
        const char* se = getenv("PS3RECOMP_RSX_STRICT");
        s_vk.strict_mode = (se && *se && strcmp(se, "0") != 0) ? 1 : 0;
        if (s_vk.strict_mode)
            VK_LOG("strict rendering mode: ON (full_barrier=1 sync_submit=1 strict_present_drain=1)\n");
    }
    {
        VkPhysicalDeviceProperties aniso_props;
        memset(&aniso_props, 0, sizeof aniso_props);
        pvkGetPhysicalDeviceProperties(s_vk.phys, &aniso_props);
        s_vk.aniso_hw_max = s_vk.aniso_ok ? aniso_props.limits.maxSamplerAnisotropy : 1.0f;
        if (s_vk.aniso_hw_max < 1.0f) s_vk.aniso_hw_max = 1.0f;
        vk_settings_aniso();

        s_vk.msaa_hw_mask = aniso_props.limits.framebufferColorSampleCounts &
                            aniso_props.limits.framebufferDepthSampleCounts;
        s_vk.msaa_samples = VK_SAMPLE_COUNT_1_BIT;
        s_vk.msaa_req = 0;
        s_vk.msaa_auto = 0;
        const char* me = getenv("PS3RECOMP_VK_MSAA");
        if (me && *me) {
            if (!strcmp(me, "auto") || !strcmp(me, "AUTO")) {
                s_vk.msaa_auto = 1;
                s_vk.msaa_samples = VK_SAMPLE_COUNT_1_BIT; /* preserves native game AA */
            } else if (!strcmp(me, "0") || !strcmp(me, "off") || !strcmp(me, "disabled") || !strcmp(me, "none")) {
                s_vk.msaa_samples = VK_SAMPLE_COUNT_1_BIT;
            } else {
                int req = atoi(me);
                if (req >= 2) {
                    if (req != 2 && req != 4 && req != 8) {
                        req = (req >= 8) ? 8 : (req >= 4) ? 4 : 2;
                    }
                    s_vk.msaa_req = req;
                    VkSampleCountFlagBits want_smp = (req == 8) ? VK_SAMPLE_COUNT_8_BIT
                                                   : (req == 4) ? VK_SAMPLE_COUNT_4_BIT
                                                                : VK_SAMPLE_COUNT_2_BIT;
                    if (s_vk.msaa_hw_mask & want_smp) {
                        s_vk.msaa_samples = want_smp;
                    } else {
                        /* Fallback to highest supported count below requested. */
                        VkSampleCountFlagBits fb = VK_SAMPLE_COUNT_1_BIT;
                        if (req >= 8 && (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_4_BIT)) fb = VK_SAMPLE_COUNT_4_BIT;
                        else if (req >= 4 && (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_2_BIT)) fb = VK_SAMPLE_COUNT_2_BIT;
                        s_vk.msaa_samples = fb;
                        VK_LOG("anti-aliasing: WARNING requested MSAA %dx unsupported by GPU (hw_mask=0x%X), fallback to %ux\n",
                               req, (unsigned)s_vk.msaa_hw_mask, (unsigned)fb);
                    }
                }
            }
        }
        VK_LOG("anti-aliasing: mode=%s applied=%ux (hw_2x=%d hw_4x=%d hw_8x=%d sample_shading=%d)\n",
               s_vk.msaa_auto ? "auto(native)" : (s_vk.msaa_req >= 2 ? "msaa" : "disabled"),
               (unsigned)s_vk.msaa_samples,
               (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_2_BIT) ? 1 : 0,
               (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_4_BIT) ? 1 : 0,
               (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_8_BIT) ? 1 : 0,
               (s_vk.msaa_samples > VK_SAMPLE_COUNT_1_BIT && s_vk.shader_quality == 3 && s_vk.sample_shading_ok) ? 1 : 0);
        fprintf(stderr, "[graphics] msaa_modes 2=%d 4=%d 8=%d\n", (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_2_BIT) != 0,
                (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_4_BIT) != 0, (s_vk.msaa_hw_mask & VK_SAMPLE_COUNT_8_BIT) != 0);
        gfx_report("msaa", gfx_msaa(), (int)s_vk.msaa_samples, gfx_msaa() == (int)s_vk.msaa_samples ? "" : "this GPU has fewer samples");
        vk_report_quality();
        gfx_report("strict", s_vk.strict_mode, s_vk.strict_mode, "");
        vk_settings_report();
    }
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                               .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                               .enabledExtensionCount = s_vk.windowed ? 1u : 0u,
                               .ppEnabledExtensionNames = s_vk.windowed ? dev_exts : NULL,
                               .pEnabledFeatures = &want };
    VK_CHECK(pvkCreateDevice(s_vk.phys, &dci, NULL, &s_vk.device), "vkCreateDevice");
    if (vk_load_device_functions()) return -1;
    if (s_vk.windowed && vk_load_wsi_device_functions())
        vk_window_drop("the driver has no swapchain functions");
    if (s_vk.windowed) perf_overlay_vk_init(pvkGetInstanceProcAddr, s_vk.instance, s_vk.phys, s_vk.device);
    pvkGetDeviceQueue(s_vk.device, s_vk.queue_family, 0, &s_vk.queue);
    vk_pipe_cache_load();
    {
        const char* sm = getenv("PS3RECOMP_VK_SHADER_MODE");
        s_vk.shader_async_on = 0;
        if (sm && *sm) {
            if (strcmp(sm, "async") == 0 || strcmp(sm, "async_mt") == 0 || strcmp(sm, "1") == 0) {
                s_vk.shader_async_on = 1;
            } else if (strcmp(sm, "async_interpreter") == 0) {
                VK_LOG("shader mode: 'async_interpreter' requested, but this runtime has no RSX microcode shader interpreter; using async multi-threaded without interpreter fallback\n");
                s_vk.shader_async_on = 1;
            } else if (strcmp(sm, "interpreter") == 0 || strcmp(sm, "interpreter_only") == 0) {
                VK_LOG("shader mode: 'interpreter' requested, but this runtime has no RSX microcode shader interpreter; keeping sync native SPIR-V compilation\n");
                s_vk.shader_async_on = 0;
            } else {
                VK_LOG("shader mode: sync (PS3RECOMP_VK_SHADER_MODE=%s)\n", sm);
            }
        } else {
            VK_LOG("shader mode: sync (default)\n");
        }
        const int asked = s_vk.shader_async_on;
        if (s_vk.shader_async_on) vk_async_shader_init();
        gfx_report("shader_async", asked, s_vk.shader_async_on, asked == s_vk.shader_async_on ? "" : "no worker thread could be started");
    }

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

static void vk_spirv_observe(int stage, int kind, unsigned us)
{
    const char* op = kind == 0 ? "memory-hit" : kind == 1 ? "disk-hit"
                   : kind == 2 ? "translate" : "disk-write";
    char detail[24];
    snprintf(detail, sizeof detail, "stage=%d", stage);
    rsx_prep_event("spirv", op, kind < 2, us, detail);
    if (kind == 1) rsx_prep_count_hit();
}

static void vk_prep_spirv_dir(void)
{
    const char* e = getenv("PS3RECOMP_SPIRV_CACHE");
    if (e && e[0]) return;
    char path[600];
    snprintf(path, sizeof path, "%s/spirv", rsx_prep_dir());
#ifdef _WIN32
    CreateDirectoryA(path, NULL);
    _putenv_s("PS3RECOMP_SPIRV_CACHE", path);
#else
    mkdir(path, 0755);
    setenv("PS3RECOMP_SPIRV_CACHE", path, 0);
#endif
    rsx_hlsl_to_spirv_cache_reset();
}

static void vk_prep_status(const char* line)
{
    if (s_vk.window)
#ifdef _WIN32
        SetWindowTextA(s_vk.window, line);
#else
        (void)line;
#endif
    static uint64_t last;
    const uint64_t now = rsx_prep_now_us();
    if (last && now - last < 200000ull) return;
    last = now;
    if (!s_vk.windowed || !s_vk.device || !s_vk.color.img || !s_vk.swapchain) return;
    if (vk_begin()) return;
    VkClearColorValue col = {{ 0.05f, 0.12f, 0.20f, 1.0f }};
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    pvkCmdClearColorImage(s_vk.cmd, s_vk.color.img, VK_IMAGE_LAYOUT_GENERAL, &col, 1, &range);
    if (vk_submit_and_wait()) return;
    vk_present_window();
}

static void vk_prep_run(void)
{
    if (!rsx_prep_enabled() || !s_vk.eng_active) {
        if (rsx_prep_enabled())
            fprintf(stderr, "[prep] draw engine is off; shader replay skipped\n");
        return;
    }
    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof props);
    pvkGetPhysicalDeviceProperties(s_vk.phys, &props);
    rsx_prep_set_gpu(props.pipelineCacheUUID, props.vendorID, props.deviceID,
                     props.driverVersion, props.apiVersion, props.deviceName);
    rsx_prep_set_translator(rsx_hlsl_to_spirv_build_id());
    rsx_prep_expect_state((unsigned)sizeof(rsx_be_render_state),
                          (unsigned)sizeof(rsx_vertex_layout_plan));
    rsx_prep_set_status(vk_prep_status);
    const uint64_t t0 = rsx_prep_now_us();
    char line[192];
    snprintf(line, sizeof line, "[prep] PPU modules: already native, nothing to compile at launch");
    vk_prep_status(line);
    fprintf(stderr, "%s\n", line);
    snprintf(line, sizeof line, "[prep] SPU programs: already native, nothing to compile at launch");
    fprintf(stderr, "%s\n", line);
    const int n = rsx_prep_load();
    int built = 0, failed = 0, skipped = 0;
    if (rsx_prep_replay_enabled() && n > 0) {
        for (int i = 0; i < n; i++) {
            RsxPrepReplay rec;
            if (!rsx_prep_replay_at((unsigned)i, &rec)) { failed++; continue; }
            snprintf(line, sizeof line, "[prep] Vulkan pipelines %d/%d", i + 1, n);
            if (i > 0) {
                const double el = (double)(rsx_prep_now_us() - t0) / 1e6;
                const double eta = el * (double)(n - i) / (double)i;
                snprintf(line, sizeof line, "[prep] Vulkan pipelines %d/%d  elapsed %.1fs  remaining %.1fs",
                         i + 1, n, el, eta);
            }
            fprintf(stderr, "%s\n", line);
            vk_prep_status(line);
            if (rec.render_state_bytes != sizeof(rsx_be_render_state) ||
                rec.layout_bytes != sizeof(rsx_vertex_layout_plan)) {
                skipped++;
                rsx_prep_count_failure("replay-state");
                continue;
            }
            const uint64_t one = rsx_prep_now_us();
            const u32 handle = rsx_draw_engine_install_prepared(
                rec.key, rec.fp_hash, rec.fixed ? 1 : 0, (u16)rec.tex_used,
                rec.vs, rec.ps,
                (const rsx_vertex_layout_plan*)rec.layout,
                (const rsx_be_render_state*)rec.render_state,
                (rsx_be_format)rec.rt_fmt, rec.rt_count);
            if (!handle) {
                failed++;
                rsx_prep_count_failure("replay-pipeline");
                rsx_prep_event("prep", "replay-fail", 0,
                               (unsigned)(rsx_prep_now_us() - one), "pipeline");
                continue;
            }
            rsx_prep_bind_handle((unsigned)i, handle);
            if (rec.topo_mask)
                vk_eng_pipeline_warmup(NULL, handle, rec.topo_mask);
            else
                rsx_prep_event("prep", "topology-unknown", 0, 0,
                               "graphics pipeline waits for the first real draw");
            built++;
            rsx_prep_event("prep", "replay", 1, (unsigned)(rsx_prep_now_us() - one), "pipeline");
        }
    }
    snprintf(line, sizeof line,
             "[prep] done in %.2fs  pipelines %d built, %d failed, %d skipped, %d recorded",
             (double)(rsx_prep_now_us() - t0) / 1e6, built, failed, skipped, n);
    fprintf(stderr, "%s\n", line);
    fprintf(stderr, "[prep] compute pipelines: this backend has none\n");
    fprintf(stderr, "[prep] shaders not in the manifest stay lazy until the game uses them\n");
    vk_prep_status("[prep] preparation complete");
#ifdef _WIN32
    /* The window showed the progress in its title: give it the game's name back. */
    const char* game = getenv("PS3_TITLE");
    if (s_vk.window) SetWindowTextA(s_vk.window, game && *game ? game : "Sonic 4");
#endif
    rsx_prep_flush();
}

int rsx_vulkan_backend_init(u32 width, u32 height, const char* title)
{
    memset(&s_vk, 0, sizeof s_vk);
    if (rsx_prep_enabled()) {
        vk_prep_spirv_dir();
        rsx_hlsl_to_spirv_set_observer(vk_spirv_observe);
    }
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
        s_vk.eng_active = 1;
    else
        rsx_set_backend(&s_vulkan_backend);
    VK_LOG("%s path\n", s_vk.eng_active ? "register-file draw engine" : "vtable");
    /* PS3RECOMP_RSX_PRESENT_THREAD has a Vulkan half on the engine path only
     * (vk_pt_start, from vk_eng_init). */
    if (!s_vk.eng_active && rsx_present_thread_requested())
        rsx_present_thread_unsupported("vulkan", "the vtable path");
    VK_LOG("offscreen target %ux%u ready, depth format %d (%s)\n",
           s_vk.width, s_vk.height, (int)s_vk.depth_format, title ? title : "");
    if (rsx_prep_enabled()) vk_prep_run();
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
    if (s_vk.fps_on) {
        pthread_mutex_lock(&s_vk.present_mu);
        vk_fps_report(1);
        s_vk.fps_on = 0;
        pthread_mutex_unlock(&s_vk.present_mu);
    }
    if (s_vk.device) {
        VK_LOG("anisotropic filtering stats: aniso_samplers=%llu game_requested_aniso=%llu total_engine_samplers=%u\n",
               (unsigned long long)s_vk.aniso_samplers_created,
               (unsigned long long)s_vk.aniso_game_samplers,
               s_esamp_count);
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
        perf_overlay_vk_shutdown();
        vk_guest_shutdown();
        for (int i = 0; i < VK_PIPELINE_SLOTS; i++)
            if (s_vk.pipelines[i]) pvkDestroyPipeline(s_vk.device, s_vk.pipelines[i], NULL);
        if (s_vk.pipe_layout) pvkDestroyPipelineLayout(s_vk.device, s_vk.pipe_layout, NULL);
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
        else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE) quit = 1;
        else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE && !e.key.repeat && quick_menu_escape()) continue;
        else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE && vk_env_on("PS3RECOMP_ESC_QUIT")) quit = 1;
        else if (e.type == SDL_KEYDOWN && perf_overlay_sdl_event(&e)) continue;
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
    const uint64_t present_t0 = rsx_drain_prof_on() ? rsx_prep_now_us() : 0;
    const uint64_t prof_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    if (prof_t0) vk_present_prof_reset();
    const uint64_t begin_t0 = prof_t0;
    rsx_vulkan_backend_present_begin();
    if (begin_t0) s_pp_begin_us = rsx_prep_now_us() - begin_t0;
    const uint64_t finish_t0 = prof_t0 ? rsx_prep_now_us() : 0;
    rsx_vulkan_backend_present_finish();
    if (finish_t0) s_pp_finish_us = rsx_prep_now_us() - finish_t0;
    if (present_t0) rsx_drain_prof_add(RSX_DPROF_PRESENT, rsx_prep_now_us() - present_t0);
    vk_present_prof_report(vk_present_direct_wanted() ? "direct" : "readback", prof_t0);
    rsx_drain_prof_frame();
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
    if (vk_present_prof_on()) s_pp_inflight = __atomic_load_n(&s_vk.present_inflight, __ATOMIC_ACQUIRE);
    const uint64_t flock_t0 = vk_present_prof_on() ? rsx_prep_now_us() : 0;
    pthread_mutex_lock(&s_vk.present_mu);
    if (flock_t0) s_pp_flock_us += rsx_prep_now_us() - flock_t0;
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
