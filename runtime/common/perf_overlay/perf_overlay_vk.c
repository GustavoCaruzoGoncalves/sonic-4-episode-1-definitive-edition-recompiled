/* perf_overlay_vk.c -- see perf_overlay_vk.h.
 *
 * The picture is copied into a small image when it changes and drawn with one
 * blended quad that covers only the panel. Nothing here waits for the GPU: each
 * upload uses another staging buffer, and what is reused or freed was last used
 * more command buffers ago than the renderer keeps in flight. */
#include "perf_overlay_vk.h"
#include "perf_overlay.h"
#include "perf_overlay_spv.h"
#include "settings_menu.h"

#include <stdio.h>
#include <string.h>

enum { STAGING = 8, IMAGES = 8, IN_FLIGHT = 8 };   /* the renderers keep 3 command buffers in flight */

#define DEVICE_FNS(X) \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) \
    X(CreateImageView) X(DestroyImageView) X(CreateBuffer) X(DestroyBuffer) \
    X(GetBufferMemoryRequirements) X(BindBufferMemory) X(AllocateMemory) X(FreeMemory) X(MapMemory) \
    X(CreateRenderPass) X(DestroyRenderPass) X(CreateFramebuffer) X(DestroyFramebuffer) \
    X(CreateShaderModule) X(DestroyShaderModule) X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) \
    X(CreateDescriptorPool) X(DestroyDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) \
    X(CreatePipelineLayout) X(DestroyPipelineLayout) X(CreateGraphicsPipelines) X(DestroyPipeline) \
    X(CmdPipelineBarrier) X(CmdCopyBufferToImage) X(CmdBeginRenderPass) X(CmdEndRenderPass) \
    X(CmdBindPipeline) X(CmdBindDescriptorSets) X(CmdPushConstants) X(CmdSetViewport) X(CmdSetScissor) X(CmdDraw)

#define DECLARE(f) PFN_vk##f f;
static struct { DEVICE_FNS(DECLARE) } vk;
static PFN_vkGetPhysicalDeviceMemoryProperties2 s_memory2;
static VkPhysicalDevice s_phys;
static uint32_t s_heaps;                      /* device-local ones */

typedef struct { float rect[4]; int32_t origin[2]; } push;

typedef struct {                              /* a picture-sized image and its staging memory */
    VkImage img; VkDeviceMemory mem; VkImageView view;
    VkBuffer buf; VkDeviceMemory buf_mem; uint8_t* ptr; VkDeviceSize slice;
    VkDescriptorPool pool; VkDescriptorSet set;
    uint32_t w, h;
    int used;
} picture;

static struct {
    VkDevice dev;                             /* null: the overlay is not available */
    VkPhysicalDeviceMemoryProperties mem;
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout layout;
    VkFormat format;
    VkRenderPass pass;
    VkPipeline pipeline;
    VkImage image[IMAGES]; VkImageView view[IMAGES]; VkFramebuffer fb[IMAGES];
    uint32_t count;
    VkExtent2D extent;
    picture now, old;
    uint64_t records, old_since;
    uint32_t slot;
    perf_picture shown;                       /* what `now` holds */
} s;

static void give_up(const char* what)
{
    fprintf(stderr, "[overlay] Vulkan: %s failed; the performance overlay is off\n", what);
    perf_overlay_vk_shutdown();
}

/* What this process uses, as the driver counts it (VK_EXT_memory_budget). */
static float vram_megabytes(void)
{
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &budget };
    double bytes = 0.0;
    uint32_t i;
    s_memory2(s_phys, &p);
    for (i = 0; i < p.memoryProperties.memoryHeapCount; i++)
        if (s_heaps & (1u << i)) bytes += (double)budget.heapUsage[i];
    return bytes > 0.0 ? (float)(bytes / 1048576.0) : -1.0f;
}

uint32_t perf_overlay_vk_instance_extensions(PFN_vkGetInstanceProcAddr get, const char** names, uint32_t count, uint32_t room)
{
    static const char ext[] = VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME;
    PFN_vkEnumerateInstanceExtensionProperties list = (PFN_vkEnumerateInstanceExtensionProperties)get(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
    static VkExtensionProperties have[64];
    uint32_t n = 64, i;
    if (!list || count >= room) return count;
    for (i = 0; i < count; i++) if (!strcmp(names[i], ext)) return count;
    if (list(NULL, &n, have) < VK_SUCCESS) return count;
    for (i = 0; i < n; i++) if (!strcmp(have[i].extensionName, ext)) { names[count] = ext; return count + 1u; }
    return count;
}

void perf_overlay_vk_init(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkPhysicalDevice phys, VkDevice device)
{
    PFN_vkGetDeviceProcAddr dev = (PFN_vkGetDeviceProcAddr)get(instance, "vkGetDeviceProcAddr");
    PFN_vkGetPhysicalDeviceMemoryProperties memory = (PFN_vkGetPhysicalDeviceMemoryProperties)get(instance, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkGetPhysicalDeviceProperties props = (PFN_vkGetPhysicalDeviceProperties)get(instance, "vkGetPhysicalDeviceProperties");
    PFN_vkEnumerateDeviceExtensionProperties exts = (PFN_vkEnumerateDeviceExtensionProperties)get(instance, "vkEnumerateDeviceExtensionProperties");
    VkPhysicalDeviceProperties p;
    uint32_t i, n;
    memset(&s, 0, sizeof s);
    if (!dev || !memory || !props) return;
    s.dev = device;
#define LOAD(f) if (!(vk.f = (PFN_vk##f)dev(device, "vk" #f))) { s.dev = VK_NULL_HANDLE; return; }
    DEVICE_FNS(LOAD)
    memory(phys, &s.mem);
    props(phys, &p);
    perf_overlay_set_gpu(p.vendorID, p.deviceID);
    perf_overlay_set_vram_source(NULL);

    s_phys = phys;
    s_heaps = 0;
    for (i = 0; i < s.mem.memoryHeapCount; i++)
        if (s.mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) s_heaps |= 1u << i;
    s_memory2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)get(instance, "vkGetPhysicalDeviceMemoryProperties2");
    if (!s_memory2) s_memory2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)get(instance, "vkGetPhysicalDeviceMemoryProperties2KHR");
    if (s_memory2 && exts && p.apiVersion >= VK_API_VERSION_1_1) {
        static VkExtensionProperties list[512];
        n = 512;
        if (exts(phys, NULL, &n, list) >= VK_SUCCESS)
            for (i = 0; i < n; i++)
                if (!strcmp(list[i].extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) {
                    perf_overlay_set_vram_source(vram_megabytes);
                    break;
                }
    }

    {
        const VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
        const VkDescriptorSetLayoutCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b };
        const VkPushConstantRange r = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push) };
        VkPipelineLayoutCreateInfo li = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                          .pSetLayouts = &s.set_layout, .pushConstantRangeCount = 1, .pPushConstantRanges = &r };
        if (vk.CreateDescriptorSetLayout(device, &ci, NULL, &s.set_layout) != VK_SUCCESS ||
            vk.CreatePipelineLayout(device, &li, NULL, &s.layout) != VK_SUCCESS) give_up("the pipeline layout");
    }
}

static int make_pipeline(VkFormat format)
{
    const VkAttachmentDescription a = {
        .format = format, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL };
    const VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    const VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref };
    /* After the frame was copied in; before the trophy message and the present. */
    const VkSubpassDependency dep[2] = {
        { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
          VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 },
        { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, 0 } };
    const VkRenderPassCreateInfo rp = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &a,
                                        .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 2, .pDependencies = dep };
    const VkShaderModuleCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof kPerf_vert, .pCode = kPerf_vert };
    const VkShaderModuleCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof kPerf_frag, .pCode = kPerf_frag };
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    const VkPipelineVertexInputStateCreateInfo in = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    const VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
    const VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    const VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
    const VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    const VkPipelineColorBlendAttachmentState ba = {          /* premultiplied; the image's own alpha is kept */
        .blendEnable = VK_TRUE, .srcColorBlendFactor = VK_BLEND_FACTOR_ONE, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT };
    const VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba };
    const VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    const VkPipelineDynamicStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn };
    int ok = 0;
    if (s.pipeline) { vk.DestroyPipeline(s.dev, s.pipeline, NULL); s.pipeline = VK_NULL_HANDLE; }
    if (s.pass) { vk.DestroyRenderPass(s.dev, s.pass, NULL); s.pass = VK_NULL_HANDLE; }
    if (vk.CreateRenderPass(s.dev, &rp, NULL, &s.pass) == VK_SUCCESS &&
        vk.CreateShaderModule(s.dev, &vi, NULL, &vs) == VK_SUCCESS &&
        vk.CreateShaderModule(s.dev, &fi, NULL, &fs) == VK_SUCCESS) {
        const VkPipelineShaderStageCreateInfo st[2] = {
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main" },
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main" } };
        const VkGraphicsPipelineCreateInfo gp = {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st, .pVertexInputState = &in,
            .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
            .pColorBlendState = &cb, .pDynamicState = &ds, .layout = s.layout, .renderPass = s.pass };
        ok = vk.CreateGraphicsPipelines(s.dev, VK_NULL_HANDLE, 1, &gp, NULL, &s.pipeline) == VK_SUCCESS;
    }
    if (vs) vk.DestroyShaderModule(s.dev, vs, NULL);
    if (fs) vk.DestroyShaderModule(s.dev, fs, NULL);
    s.format = format;
    return ok;
}

void perf_overlay_vk_swapchain(const VkImage* images, uint32_t count, VkFormat format, VkExtent2D extent)
{
    uint32_t i;
    if (!s.dev) return;
    for (i = 0; i < s.count; i++) {
        if (s.fb[i]) vk.DestroyFramebuffer(s.dev, s.fb[i], NULL);
        if (s.view[i]) vk.DestroyImageView(s.dev, s.view[i], NULL);
        s.fb[i] = VK_NULL_HANDLE; s.view[i] = VK_NULL_HANDLE;
    }
    s.count = 0;
    s.now.used = 0;                           /* its place was for the old size */
    if (!count || count > IMAGES) return;
    if ((!s.pipeline || s.format != format) && !make_pipeline(format)) { give_up("the pipeline"); return; }
    s.extent = extent;
    s.count = count;
    for (i = 0; i < count; i++) {
        VkImageViewCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = images[i], .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                     .format = format, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = s.pass, .attachmentCount = 1,
                                       .pAttachments = &s.view[i], .width = extent.width, .height = extent.height, .layers = 1 };
        s.image[i] = images[i];
        if (vk.CreateImageView(s.dev, &vi, NULL, &s.view[i]) != VK_SUCCESS ||
            vk.CreateFramebuffer(s.dev, &fi, NULL, &s.fb[i]) != VK_SUCCESS) { give_up("the swapchain view"); return; }
    }
}

static void free_picture(picture* p)
{
    if (p->pool) vk.DestroyDescriptorPool(s.dev, p->pool, NULL);
    if (p->view) vk.DestroyImageView(s.dev, p->view, NULL);
    if (p->img) vk.DestroyImage(s.dev, p->img, NULL);
    if (p->mem) vk.FreeMemory(s.dev, p->mem, NULL);
    if (p->buf) vk.DestroyBuffer(s.dev, p->buf, NULL);
    if (p->buf_mem) vk.FreeMemory(s.dev, p->buf_mem, NULL);   /* also unmaps it */
    memset(p, 0, sizeof *p);
}

static int allocate(const VkMemoryRequirements* r, VkMemoryPropertyFlags want, VkDeviceMemory* out)
{
    uint32_t i;
    for (i = 0; i < s.mem.memoryTypeCount; i++)
        if ((r->memoryTypeBits & (1u << i)) && (s.mem.memoryTypes[i].propertyFlags & want) == want) {
            const VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = r->size, .memoryTypeIndex = i };
            if (vk.AllocateMemory(s.dev, &ai, NULL, out) == VK_SUCCESS) return 1;
        }
    return 0;
}

static int make_picture(picture* p, uint32_t w, uint32_t h)
{
    VkMemoryRequirements r;
    const VkImageCreateInfo ii = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { w, h, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
    VkImageViewCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                 .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
    const VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1 };
    const VkDescriptorPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps };
    p->w = w; p->h = h;
    p->slice = ((VkDeviceSize)w * h * 4u + 255u) & ~(VkDeviceSize)255u;
    bi.size = p->slice * STAGING;
    if (vk.CreateImage(s.dev, &ii, NULL, &p->img) != VK_SUCCESS) return 0;
    vk.GetImageMemoryRequirements(s.dev, p->img, &r);
    if (!allocate(&r, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &p->mem) || vk.BindImageMemory(s.dev, p->img, p->mem, 0) != VK_SUCCESS) return 0;
    vi.image = p->img;
    if (vk.CreateImageView(s.dev, &vi, NULL, &p->view) != VK_SUCCESS || vk.CreateBuffer(s.dev, &bi, NULL, &p->buf) != VK_SUCCESS) return 0;
    vk.GetBufferMemoryRequirements(s.dev, p->buf, &r);
    if (!allocate(&r, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &p->buf_mem) ||
        vk.BindBufferMemory(s.dev, p->buf, p->buf_mem, 0) != VK_SUCCESS ||
        vk.MapMemory(s.dev, p->buf_mem, 0, VK_WHOLE_SIZE, 0, (void**)&p->ptr) != VK_SUCCESS ||
        vk.CreateDescriptorPool(s.dev, &pi, NULL, &p->pool) != VK_SUCCESS) return 0;
    {
        const VkDescriptorSetAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = p->pool,
                                                 .descriptorSetCount = 1, .pSetLayouts = &s.set_layout };
        const VkDescriptorImageInfo info = { VK_NULL_HANDLE, p->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet w1 = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .descriptorCount = 1,
                                    .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &info };
        if (vk.AllocateDescriptorSets(s.dev, &ai, &p->set) != VK_SUCCESS) return 0;
        w1.dstSet = p->set;
        vk.UpdateDescriptorSets(s.dev, 1, &w1, 0, NULL);
    }
    return 1;
}

static void upload(VkCommandBuffer cb, const perf_picture* pic)
{
    VkImageMemoryBarrier b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = s.now.img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkBufferImageCopy c = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { (uint32_t)pic->w, (uint32_t)pic->h, 1 } };
    s.slot = (s.slot + 1u) % STAGING;
    c.bufferOffset = s.now.slice * s.slot;
    memcpy(s.now.ptr + c.bufferOffset, pic->rgba, (size_t)pic->w * (size_t)pic->h * 4u);
    vk.CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    vk.CmdCopyBufferToImage(cb, s.now.buf, s.now.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vk.CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    s.shown = *pic;
    s.shown.rgba = NULL;
    s.now.used = 1;
}

void perf_overlay_vk_record(VkCommandBuffer cb, uint32_t index)
{
    perf_picture pic;
    if (!s.dev || index >= s.count) return;
    s.records++;
    if (s.old.img && s.records - s.old_since > IN_FLIGHT) free_picture(&s.old);
    if (settings_menu_open()) {
        settings_menu_picture menu;
        if (settings_menu_acquire((int)s.extent.width, (int)s.extent.height, &menu)) {
            pic.rgba = menu.rgba; pic.x = menu.x; pic.y = menu.y; pic.w = menu.w; pic.h = menu.h;
            pic.version = menu.version; pic.out_w = menu.out_w; pic.out_h = menu.out_h;
            int failed = 0;
            if ((!s.now.used || pic.version != s.shown.version) &&
                ((uint32_t)pic.w > s.now.w || (uint32_t)pic.h > s.now.h) && !s.old.img) {
                const uint32_t w = ((uint32_t)pic.w + 63u) & ~63u, h = ((uint32_t)pic.h + 63u) & ~63u;
                s.old = s.now; s.old_since = s.records; memset(&s.now, 0, sizeof s.now);
                failed = !make_picture(&s.now, w > s.old.w ? w : s.old.w, h > s.old.h ? h : s.old.h);
            }
            if (!failed && (!s.now.used || pic.version != s.shown.version) &&
                (uint32_t)pic.w <= s.now.w && (uint32_t)pic.h <= s.now.h) upload(cb, &pic);
            settings_menu_release();
            if (failed) { s.count = 0; return; }
        }
        if (!s.now.used || s.shown.x + s.shown.w > (int)s.extent.width || s.shown.y + s.shown.h > (int)s.extent.height) return;
        {
            const float sx = 2.0f / (float)s.extent.width, sy = 2.0f / (float)s.extent.height;
            const push p = { { (float)s.shown.x * sx - 1.0f, (float)s.shown.y * sy - 1.0f,
                               (float)(s.shown.x + s.shown.w) * sx - 1.0f, (float)(s.shown.y + s.shown.h) * sy - 1.0f },
                             { s.shown.x, s.shown.y } };
            const VkRect2D area = { { s.shown.x, s.shown.y }, { (uint32_t)s.shown.w, (uint32_t)s.shown.h } };
            const VkViewport vp = { 0.0f, 0.0f, (float)s.extent.width, (float)s.extent.height, 0.0f, 1.0f };
            const VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = s.pass,
                                               .framebuffer = s.fb[index], .renderArea = area };
            vk.CmdBeginRenderPass(cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
            vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
            vk.CmdSetViewport(cb, 0, 1, &vp);
            vk.CmdSetScissor(cb, 0, 1, &area);
            vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.now.set, 0, NULL);
            vk.CmdPushConstants(cb, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof p, &p);
            vk.CmdDraw(cb, 4, 1, 0, 0);
            vk.CmdEndRenderPass(cb);
        }
        return;
    }
    if (!perf_overlay_visible()) { s.now.used = 0; return; }
    if (perf_overlay_acquire((int)s.extent.width, (int)s.extent.height, &pic)) {
        int failed = 0;
        if ((!s.now.used || pic.version != s.shown.version) &&
            ((uint32_t)pic.w > s.now.w || (uint32_t)pic.h > s.now.h) && !s.old.img) {
            const uint32_t w = ((uint32_t)pic.w + 63u) & ~63u, h = ((uint32_t)pic.h + 63u) & ~63u;
            s.old = s.now;
            s.old_since = s.records;
            memset(&s.now, 0, sizeof s.now);
            failed = !make_picture(&s.now, w > s.old.w ? w : s.old.w, h > s.old.h ? h : s.old.h);
        }
        if (!failed && (!s.now.used || pic.version != s.shown.version) &&
            (uint32_t)pic.w <= s.now.w && (uint32_t)pic.h <= s.now.h) upload(cb, &pic);
        perf_overlay_release();
        if (failed) {
            /* Earlier frames may still use the rest: stop drawing, free at shutdown. */
            fprintf(stderr, "[overlay] Vulkan: no memory for the panel; the performance overlay is off\n");
            s.count = 0;
            return;
        }
    }
    if (!s.now.used || s.shown.x + s.shown.w > (int)s.extent.width || s.shown.y + s.shown.h > (int)s.extent.height) return;
    {
        const float sx = 2.0f / (float)s.extent.width, sy = 2.0f / (float)s.extent.height;
        const push p = { { (float)s.shown.x * sx - 1.0f, (float)s.shown.y * sy - 1.0f,
                           (float)(s.shown.x + s.shown.w) * sx - 1.0f, (float)(s.shown.y + s.shown.h) * sy - 1.0f },
                         { s.shown.x, s.shown.y } };
        const VkRect2D area = { { s.shown.x, s.shown.y }, { (uint32_t)s.shown.w, (uint32_t)s.shown.h } };
        const VkViewport vp = { 0.0f, 0.0f, (float)s.extent.width, (float)s.extent.height, 0.0f, 1.0f };
        const VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = s.pass,
                                           .framebuffer = s.fb[index], .renderArea = area };
        vk.CmdBeginRenderPass(cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
        vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
        vk.CmdSetViewport(cb, 0, 1, &vp);
        vk.CmdSetScissor(cb, 0, 1, &area);
        vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.now.set, 0, NULL);
        vk.CmdPushConstants(cb, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof p, &p);
        vk.CmdDraw(cb, 4, 1, 0, 0);
        vk.CmdEndRenderPass(cb);
    }
}

void perf_overlay_vk_shutdown(void)
{
    if (!s.dev) return;
    perf_overlay_set_vram_source(NULL);
    if (s.count == 0) s.count = IMAGES;         /* views left by a failure */
    perf_overlay_vk_swapchain(NULL, 0, VK_FORMAT_UNDEFINED, s.extent);
    free_picture(&s.now);
    free_picture(&s.old);
    if (s.pipeline) vk.DestroyPipeline(s.dev, s.pipeline, NULL);
    if (s.pass) vk.DestroyRenderPass(s.dev, s.pass, NULL);
    if (s.layout) vk.DestroyPipelineLayout(s.dev, s.layout, NULL);
    if (s.set_layout) vk.DestroyDescriptorSetLayout(s.dev, s.set_layout, NULL);
    memset(&s, 0, sizeof s);
}
