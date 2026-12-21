/*
 * ps3_native_gpu_memory -- GPU memory management for Linux
 *
 * Implements RSX memory allocation on Linux using Vulkan/VMA.
 * The PS3 RSX has 256 MB of VRAM; we allocate from the Vulkan device.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <map>
#include <mutex>

#include <vulkan/vulkan.h>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

/* PS3 cellGcm error codes (not defined in ps3recomp headers). */
#ifndef CELL_GCM_ERROR_NO_MEMORY
#define CELL_GCM_ERROR_NO_MEMORY          0x80210001u
#endif
#ifndef CELL_GCM_ERROR_INVALID_ADDRESS
#define CELL_GCM_ERROR_INVALID_ADDRESS    0x80210002u
#endif
#ifndef CELL_GCM_ERROR_INVALID_VALUE
#define CELL_GCM_ERROR_INVALID_VALUE      0x80210003u
#endif

#define RSX_VIDEO_SIZE (256 * 1024 * 1024)  /* 256 MB */
#define MAX_GPU_ALLOCS 4096

struct gpu_alloc {
    VkBuffer buffer;
    VkDeviceMemory memory;
    VkDeviceSize size;
    VkDeviceSize offset;
    uint32_t flags;
};

static std::mutex g_gpu_lock;
static VkDevice g_vk_device = VK_NULL_HANDLE;
static VkPhysicalDevice g_vk_physdev = VK_NULL_HANDLE;
static gpu_alloc g_allocs[MAX_GPU_ALLOCS];
static bool g_gpu_initialized = false;

extern "C" {

int32_t ps3_native_gpu_init(VkDevice device, VkPhysicalDevice physdev)
{
    g_vk_device = device;
    g_vk_physdev = physdev;
    memset(g_allocs, 0, sizeof(g_allocs));
    g_gpu_initialized = true;
    fprintf(stderr, "[gpu] memory manager initialized\n");
    return CELL_OK;
}

int32_t ps3_native_gpu_alloc(uint64_t* out_addr, uint32_t size, uint32_t alignment,
                              uint32_t flags, uint32_t memory_type)
{
    (void)memory_type;
    (void)flags;

    if (!g_gpu_initialized || !g_vk_device) {
        *out_addr = 0;
        return CELL_GCM_ERROR_FAILURE;
    }

    /* Find a free slot */
    int slot = -1;
    {
        std::lock_guard<std::mutex> lk(g_gpu_lock);
        for (int i = 0; i < MAX_GPU_ALLOCS; i++) {
            if (g_allocs[i].buffer == VK_NULL_HANDLE) {
                slot = i;
                break;
            }
        }
    }

    if (slot < 0) {
        *out_addr = 0;
        return CELL_GCM_ERROR_NO_MEMORY;
    }

    /* Create buffer */
    VkBufferCreateInfo bci = {};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = (VkDeviceSize)size;
    bci.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkBuffer buf;
    VkResult r = vkCreateBuffer(g_vk_device, &bci, nullptr, &buf);
    if (r != VK_SUCCESS) {
        *out_addr = 0;
        return CELL_GCM_ERROR_FAILURE;
    }

    /* Query memory requirements */
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(g_vk_device, buf, &mr);

    /* Find memory type */
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(g_vk_physdev, &mp);

    uint32_t mem_type = UINT32_MAX;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        if ((mr.memoryTypeBits & (1u << i)) &&
            (mp.memoryTypes[i].propertyFlags &
             (VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))) {
            mem_type = i;
            break;
        }
    }

    if (mem_type == UINT32_MAX) {
        vkDestroyBuffer(g_vk_device, buf, nullptr);
        *out_addr = 0;
        return CELL_GCM_ERROR_FAILURE;
    }

    VkMemoryAllocateInfo mai = {};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = mem_type;

    VkDeviceMemory mem;
    r = vkAllocateMemory(g_vk_device, &mai, nullptr, &mem);
    if (r != VK_SUCCESS) {
        vkDestroyBuffer(g_vk_device, buf, nullptr);
        *out_addr = 0;
        return CELL_GCM_ERROR_NO_MEMORY;
    }

    vkBindBufferMemory(g_vk_device, buf, mem, 0);

    gpu_alloc* alloc = &g_allocs[slot];
    alloc->buffer = buf;
    alloc->memory = mem;
    alloc->size = mr.size;
    alloc->offset = 0;
    alloc->flags = flags;

    *out_addr = (uint64_t)(uintptr_t)buf; /* Use buffer handle as guest address */
    return CELL_OK;
}

int32_t ps3_native_gpu_free(uint64_t addr)
{
    std::lock_guard<std::mutex> lk(g_gpu_lock);
    VkBuffer buf = (VkBuffer)(uintptr_t)addr;

    for (int i = 0; i < MAX_GPU_ALLOCS; i++) {
        if (g_allocs[i].buffer == buf) {
            vkDestroyBuffer(g_vk_device, g_allocs[i].buffer, nullptr);
            vkFreeMemory(g_vk_device, g_allocs[i].memory, nullptr);
            memset(&g_allocs[i], 0, sizeof(g_allocs[i]));
            return CELL_OK;
        }
    }
    return CELL_GCM_ERROR_INVALID_ADDRESS;
}

int32_t ps3_native_gpu_map(uint64_t addr, void** out_ptr)
{
    std::lock_guard<std::mutex> lk(g_gpu_lock);
    VkBuffer buf = (VkBuffer)(uintptr_t)addr;

    for (int i = 0; i < MAX_GPU_ALLOCS; i++) {
        if (g_allocs[i].buffer == buf) {
            void* ptr;
            VkResult r = vkMapMemory(g_vk_device, g_allocs[i].memory, 0,
                                      g_allocs[i].size, 0, &ptr);
            if (r != VK_SUCCESS) {
                *out_ptr = nullptr;
                return CELL_GCM_ERROR_FAILURE;
            }
            *out_ptr = ptr;
            return CELL_OK;
        }
    }
    *out_ptr = nullptr;
    return CELL_GCM_ERROR_INVALID_ADDRESS;
}

void ps3_native_gpu_unmap(uint64_t addr)
{
    std::lock_guard<std::mutex> lk(g_gpu_lock);
    VkBuffer buf = (VkBuffer)(uintptr_t)addr;

    for (int i = 0; i < MAX_GPU_ALLOCS; i++) {
        if (g_allocs[i].buffer == buf) {
            vkUnmapMemory(g_vk_device, g_allocs[i].memory);
            return;
        }
    }
}

void ps3_native_gpu_shutdown(void)
{
    std::lock_guard<std::mutex> lk(g_gpu_lock);
    for (int i = 0; i < MAX_GPU_ALLOCS; i++) {
        if (g_allocs[i].buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(g_vk_device, g_allocs[i].buffer, nullptr);
            vkFreeMemory(g_vk_device, g_allocs[i].memory, nullptr);
        }
    }
    memset(g_allocs, 0, sizeof(g_allocs));
    g_gpu_initialized = false;
    fprintf(stderr, "[gpu] memory manager shut down\n");
}

} /* extern "C" */
