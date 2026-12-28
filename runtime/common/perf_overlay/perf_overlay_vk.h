/* perf_overlay_vk.h -- draws the overlay's picture onto swapchain images.
 * Used only from the renderer's own thread(s), one call at a time. */
#ifndef SONIC4_PERF_OVERLAY_VK_H
#define SONIC4_PERF_OVERLAY_VK_H

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Adds the instance extension that reading memory use needs, when there is one.
 * Returns the new count. */
uint32_t perf_overlay_vk_instance_extensions(PFN_vkGetInstanceProcAddr get, const char** names, uint32_t count, uint32_t room);
void perf_overlay_vk_init(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkPhysicalDevice phys, VkDevice device);
/* New swapchain images, which must allow COLOR_ATTACHMENT use; or count 0 before
 * the old ones are destroyed. The device must be idle. */
void perf_overlay_vk_swapchain(const VkImage* images, uint32_t count, VkFormat format, VkExtent2D extent);
/* Records the overlay, if any, over image `index`: a transfer destination in
 * TRANSFER_DST_OPTIMAL, before and after. */
void perf_overlay_vk_record(VkCommandBuffer cb, uint32_t index);
/* The device must be idle. */
void perf_overlay_vk_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
