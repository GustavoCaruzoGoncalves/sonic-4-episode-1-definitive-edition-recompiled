/* Draws the touch controls over the finished frame, next to the performance overlay: the
 * linker sends the overlay's four calls through here (--wrap). One picture, one quad for
 * each control, and nothing at all while the controls are hidden. */
#include "perf_overlay_vk.h"
#include "nx_touch.h"
#include "nx_touch_spv.h"
#include <stdio.h>
#include <string.h>

#include "nx_touch_text.h"
#include "nx_quick_menu.h"
#include "quick_menu.h"
#include "glyphs.h"
#define ICONS ((uint32_t)NX_TOUCH_ICONS)
#define AW ((uint32_t)NX_TOUCH_ATLAS_W)
#define AH ((uint32_t)NX_TOUCH_ATLAS_H)
extern const unsigned char nx_touch_atlas[];     /* make_atlas.py */
int nx_touch_fonts(nx_font* out, int room, const char** language);      /* nx_input.cpp */
#define FNS(X) X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) X(CreateImageView) X(DestroyImageView) \
    X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) X(AllocateMemory) X(FreeMemory) X(MapMemory) \
    X(CreateRenderPass) X(DestroyRenderPass) X(CreateFramebuffer) X(DestroyFramebuffer) X(CreateShaderModule) X(DestroyShaderModule) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) X(AllocateDescriptorSets) \
    X(UpdateDescriptorSets) X(CreatePipelineLayout) X(DestroyPipelineLayout) X(CreateGraphicsPipelines) X(DestroyPipeline) X(CreateSampler) \
    X(DestroySampler) X(CmdPipelineBarrier) X(CmdCopyBufferToImage) X(CmdBeginRenderPass) X(CmdEndRenderPass) X(CmdBindPipeline) \
    X(CmdBindDescriptorSets) X(CmdPushConstants) X(CmdSetViewport) X(CmdSetScissor) X(CmdDraw)
#define DECLARE(f) PFN_vk##f f;
static struct { FNS(DECLARE) } vk;
static struct {
    VkDevice dev;
    VkPhysicalDeviceMemoryProperties mem;
    VkImage img; VkDeviceMemory img_mem; VkImageView view; VkSampler sampler;
    VkBuffer buf; VkDeviceMemory buf_mem;
    VkDescriptorSetLayout set_layout; VkDescriptorPool pool; VkDescriptorSet set;
    VkPipelineLayout layout; VkRenderPass pass; VkPipeline pipeline; VkFormat format;
    VkImageView at[8]; VkFramebuffer fb[8]; uint32_t count; VkExtent2D extent;
    int uploaded, design;                        /* GTOUCH_* the picture has */
    unsigned char* pixels;                      /* s.buf */
} s;

void __real_perf_overlay_vk_init(PFN_vkGetInstanceProcAddr, VkInstance, VkPhysicalDevice, VkDevice);
void __real_perf_overlay_vk_swapchain(const VkImage*, uint32_t, VkFormat, VkExtent2D);
void __real_perf_overlay_vk_record(VkCommandBuffer, uint32_t);
void __real_perf_overlay_vk_shutdown(void);

static void drop_swapchain(void)
{
    for (uint32_t i = 0; i < s.count; ++i) { vk.DestroyFramebuffer(s.dev, s.fb[i], NULL); vk.DestroyImageView(s.dev, s.at[i], NULL); }
    memset(s.fb, 0, sizeof s.fb); memset(s.at, 0, sizeof s.at);
    s.count = 0;
}
static void off(const char* what)
{
    if (!s.dev) return;
    if (what) fprintf(stderr, "[switch-touch] %s failed; the touch controls are not drawn\n", what);
    drop_swapchain();
    vk.DestroyPipeline(s.dev, s.pipeline, NULL); vk.DestroyRenderPass(s.dev, s.pass, NULL); vk.DestroyPipelineLayout(s.dev, s.layout, NULL);
    vk.DestroyDescriptorPool(s.dev, s.pool, NULL); vk.DestroyDescriptorSetLayout(s.dev, s.set_layout, NULL); vk.DestroySampler(s.dev, s.sampler, NULL);
    vk.DestroyImageView(s.dev, s.view, NULL); vk.DestroyImage(s.dev, s.img, NULL); vk.FreeMemory(s.dev, s.img_mem, NULL);
    vk.DestroyBuffer(s.dev, s.buf, NULL); vk.FreeMemory(s.dev, s.buf_mem, NULL);
    memset(&s, 0, sizeof s);
}
static int allocate(const VkMemoryRequirements* r, VkMemoryPropertyFlags want, VkDeviceMemory* out)
{
    for (uint32_t i = 0; i < s.mem.memoryTypeCount; ++i)
        if ((r->memoryTypeBits >> i & 1u) && (s.mem.memoryTypes[i].propertyFlags & want) == want) {
            const VkMemoryAllocateInfo a = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = r->size, .memoryTypeIndex = i };
            if (vk.AllocateMemory(s.dev, &a, NULL, out) == VK_SUCCESS) return 1;
        }
    return 0;
}
static int picture(void)
{
    const VkImageCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8_UNORM,
        .extent = { AW, AH, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
    const VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = AW * AH * 2u, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
    const VkSamplerCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
    VkMemoryRequirements r;
    void* p = NULL;
    if (vk.CreateImage(s.dev, &ii, NULL, &s.img) || vk.CreateBuffer(s.dev, &bi, NULL, &s.buf) || vk.CreateSampler(s.dev, &si, NULL, &s.sampler)) return 0;
    vk.GetImageMemoryRequirements(s.dev, s.img, &r);
    if (!allocate(&r, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &s.img_mem) || vk.BindImageMemory(s.dev, s.img, s.img_mem, 0)) return 0;
    vk.GetBufferMemoryRequirements(s.dev, s.buf, &r);
    if (!allocate(&r, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &s.buf_mem) || vk.BindBufferMemory(s.dev, s.buf, s.buf_mem, 0) ||
        vk.MapMemory(s.dev, s.buf_mem, 0, VK_WHOLE_SIZE, 0, &p)) return 0;
    s.pixels = p;
    memset(p, 0, AW * AH * 2u);
    nx_touch_picture(p, nx_touch_atlas);
    {
        nx_font fonts[6];
        nx_touch_label labels[NX_L_ROOM] = { 0 };
        const char* language = NULL;
        const int n = nx_touch_fonts(fonts, 6, &language);
        if (nx_touch_text(p, labels, language, fonts, n)) nx_touch_labels(labels);
        else fprintf(stderr, "[switch-touch] no texts: the HUD button is not shown\n");
    }
    const VkImageViewCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = s.img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8_UNORM,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    const VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    const VkDescriptorSetLayoutCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b };
    const VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 };
    const VkDescriptorPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps };
    if (vk.CreateImageView(s.dev, &vi, NULL, &s.view) || vk.CreateDescriptorSetLayout(s.dev, &di, NULL, &s.set_layout) || vk.CreateDescriptorPool(s.dev, &pi, NULL, &s.pool)) return 0;
    const VkDescriptorSetAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = s.pool, .descriptorSetCount = 1, .pSetLayouts = &s.set_layout };
    if (vk.AllocateDescriptorSets(s.dev, &ai, &s.set)) return 0;
    const VkDescriptorImageInfo info = { s.sampler, s.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    const VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s.set, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &info };
    vk.UpdateDescriptorSets(s.dev, 1, &w, 0, NULL);
    const VkPushConstantRange range = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 48 };
    const VkPipelineLayoutCreateInfo li = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &s.set_layout, .pushConstantRangeCount = 1, .pPushConstantRanges = &range };
    return vk.CreatePipelineLayout(s.dev, &li, NULL, &s.layout) == VK_SUCCESS;
}
/* The seven controls in another design: the icons of the controller they stand for, in grey like
 * the rest of the picture. The colours of the Xbox ones come with each sprite (tint). */
static const unsigned char CONTROL[NX_TOUCH_TRACK] = { GLYPH_DPAD, GLYPH_STICK, GLYPH_SOUTH, GLYPH_WEST, GLYPH_EAST, GLYPH_START, GLYPH_NORTH };
static void redraw(int design)
{
    static const int set[GTOUCH_COUNT] = { GSET_TOUCH, GSET_SWITCH, GSET_XBOX, GSET_PS5, GSET_GENERIC };
    static unsigned char icon[GLYPH_CELL * GLYPH_CELL * 4];
    for (int i = 0; i < NX_TOUCH_TRACK; ++i) {
        const uint32_t cx = (uint32_t)i % 3 * 256, cy = (uint32_t)i / 3 * 256;
        const int drawn = design != GTOUCH_CLASSIC && glyph_icon(set[design], CONTROL[i], icon);
        for (uint32_t y = 0; y < 256; ++y) {
            unsigned char* o = s.pixels + ((cy + y) * AW + cx) * 2u;
            if (!drawn) { memcpy(o, nx_touch_atlas + ((cy + y) * ICONS + cx) * 2u, 512); continue; }
            for (uint32_t x = 0; x < 256; ++x, o += 2) {
                float grey = 0, cover = 0;
                const float u = ((float)x + .5f) * GLYPH_CELL / 256 - .5f, v = ((float)y + .5f) * GLYPH_CELL / 256 - .5f;
                const int x0 = (int)(u < 0 ? 0 : u), y0 = (int)(v < 0 ? 0 : v);
                const float fx = u < 0 ? 0 : u - (float)x0, fy = v < 0 ? 0 : v - (float)y0;
                for (int k = 0; k < 4; ++k) {
                    const int px = x0 + (k & 1) < GLYPH_CELL ? x0 + (k & 1) : x0, py = y0 + (k >> 1) < GLYPH_CELL ? y0 + (k >> 1) : y0;
                    const unsigned char* c = icon + 4 * (py * GLYPH_CELL + px);
                    const float w = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy) * (float)c[3] / 255;
                    int most = c[0] > c[1] ? c[0] : c[1];
                    if (c[2] > most) most = c[2];
                    grey += (float)most * w; cover += 255 * w;
                }
                o[0] = (unsigned char)(grey + .5f); o[1] = (unsigned char)(cover + .5f);
            }
        }
    }
    nx_touch_hud_look(design == GTOUCH_CLASSIC ? NX_HUD_CLASSIC : design == GTOUCH_PLAYSTATION ? NX_HUD_LIGHT : NX_HUD_DARK);
    s.design = design;
    s.uploaded = 0;
}
static int pipeline(VkFormat format)
{
    /* Same places in the frame as the performance overlay: a copy target before and after. */
    const VkAttachmentDescription a = { .format = format, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL };
    const VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    const VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref };
    const VkPipelineStageFlags colour = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    const VkAccessFlags both = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    const VkSubpassDependency dep[2] = {
        { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_TRANSFER_BIT | colour, colour, VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, both, 0 },
        { 0, VK_SUBPASS_EXTERNAL, colour, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, 0 } };
    const VkRenderPassCreateInfo rp = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &a, .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 2, .pDependencies = dep };
    const VkShaderModuleCreateInfo v = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof kTouch_vert, .pCode = kTouch_vert };
    const VkShaderModuleCreateInfo f = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof kTouch_frag, .pCode = kTouch_frag };
    const VkPipelineVertexInputStateCreateInfo in = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    const VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
    const VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    const VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
    const VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    const VkPipelineColorBlendAttachmentState ba = { .blendEnable = VK_TRUE, .srcColorBlendFactor = VK_BLEND_FACTOR_ONE, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .colorWriteMask = 15 };
    const VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba };
    const VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    const VkPipelineDynamicStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn };
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    vk.DestroyPipeline(s.dev, s.pipeline, NULL); vk.DestroyRenderPass(s.dev, s.pass, NULL);
    s.pipeline = VK_NULL_HANDLE; s.pass = VK_NULL_HANDLE; s.format = format;
    int ok = !vk.CreateRenderPass(s.dev, &rp, NULL, &s.pass) && !vk.CreateShaderModule(s.dev, &v, NULL, &vs) && !vk.CreateShaderModule(s.dev, &f, NULL, &fs);
    if (ok) {
        const VkPipelineShaderStageCreateInfo st[2] = {
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main" },
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main" } };
        const VkGraphicsPipelineCreateInfo gp = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st, .pVertexInputState = &in, .pInputAssemblyState = &ia,
            .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .pDynamicState = &ds, .layout = s.layout, .renderPass = s.pass };
        ok = !vk.CreateGraphicsPipelines(s.dev, VK_NULL_HANDLE, 1, &gp, NULL, &s.pipeline);
    }
    vk.DestroyShaderModule(s.dev, vs, NULL); vk.DestroyShaderModule(s.dev, fs, NULL);
    return ok;
}

void __wrap_perf_overlay_vk_init(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkPhysicalDevice phys, VkDevice device)
{
    __real_perf_overlay_vk_init(get, instance, phys, device);
    PFN_vkGetDeviceProcAddr dev = (PFN_vkGetDeviceProcAddr)get(instance, "vkGetDeviceProcAddr");
    PFN_vkGetPhysicalDeviceMemoryProperties memory = (PFN_vkGetPhysicalDeviceMemoryProperties)get(instance, "vkGetPhysicalDeviceMemoryProperties");
    memset(&s, 0, sizeof s);
    if (!dev || !memory) return;
#define LOAD(f) if (!(vk.f = (PFN_vk##f)dev(device, "vk" #f))) return;
    FNS(LOAD)
    memory(phys, &s.mem);
    s.dev = device;
    if (!picture()) off("the picture");
}
void __wrap_perf_overlay_vk_swapchain(const VkImage* images, uint32_t count, VkFormat format, VkExtent2D extent)
{
    __real_perf_overlay_vk_swapchain(images, count, format, extent);
    if (!s.dev) return;
    drop_swapchain();
    if (!count || count > 8) return;
    if ((!s.pipeline || s.format != format) && !pipeline(format)) { off("the pipeline"); return; }
    s.extent = extent;
    for (uint32_t i = 0; i < count; ++i) {
        const VkImageViewCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = images[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        if (vk.CreateImageView(s.dev, &vi, NULL, &s.at[i])) { off("a view"); return; }
        s.count = i + 1;
        const VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = s.pass, .attachmentCount = 1, .pAttachments = &s.at[i], .width = extent.width, .height = extent.height, .layers = 1 };
        if (vk.CreateFramebuffer(s.dev, &fi, NULL, &s.fb[i])) { off("a framebuffer"); return; }
    }
}
void __wrap_perf_overlay_vk_record(VkCommandBuffer cb, uint32_t index)
{
    __real_perf_overlay_vk_record(cb, index);
    static nx_touch_sprite list[1400];             /* one thread draws */
    if (!s.dev || index >= s.count) return;
    /* The controller options cover everything; a notice goes with the touch controls. */
    int n = pad_menu_is_open() || quick_menu_is_open() ? 0 : nx_touch_sprites(list, 192);
    n += nx_quick_menu_sprites(list + n, 1400 - n);
    n += pad_menu_sprites(list + n, 1400 - n);
    if (!n) return;
    int design;
    glyph_get_prefs(NULL, &design);
    if (design != s.design) redraw(design);
    if (!s.uploaded) {
        VkImageMemoryBarrier b = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = s.img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        const VkBufferImageCopy c = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { AW, AH, 1 } };
        vk.CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        vk.CmdCopyBufferToImage(cb, s.buf, s.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vk.CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        s.uploaded = 1;
    }
    /* Only the part of the screen the controls cover. */
    float x0 = 1280, y0 = 720, x1 = 0, y1 = 0;
    for (int i = 0; i < n; ++i) {
        const float hw = list[i].w / 2, hh = list[i].h / 2;
        if (list[i].x - hw < x0) x0 = list[i].x - hw;
        if (list[i].y - hh < y0) y0 = list[i].y - hh;
        if (list[i].x + hw > x1) x1 = list[i].x + hw;
        if (list[i].y + hh > y1) y1 = list[i].y + hh;
    }
    const float kx = (float)s.extent.width / 1280.0f, ky = (float)s.extent.height / 720.0f;
    VkRect2D area = { { (int32_t)(x0 < 0 ? 0 : x0 * kx), (int32_t)(y0 < 0 ? 0 : y0 * ky) }, { 0, 0 } };
    const uint32_t right = x1 * kx >= (float)s.extent.width ? s.extent.width : (uint32_t)(x1 * kx) + 1, low = y1 * ky >= (float)s.extent.height ? s.extent.height : (uint32_t)(y1 * ky) + 1;
    if (right <= (uint32_t)area.offset.x || low <= (uint32_t)area.offset.y) return;
    area.extent = (VkExtent2D){ (right > s.extent.width ? s.extent.width : right) - (uint32_t)area.offset.x, (low > s.extent.height ? s.extent.height : low) - (uint32_t)area.offset.y };
    const VkRenderPassBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = s.pass, .framebuffer = s.fb[index], .renderArea = area };
    const VkViewport view = { 0, 0, (float)s.extent.width, (float)s.extent.height, 0, 1 };
    vk.CmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.set, 0, NULL);
    vk.CmdSetViewport(cb, 0, 1, &view);
    vk.CmdSetScissor(cb, 0, 1, &area);
    for (int i = 0; i < n; ++i) {
        const nx_touch_sprite* q = &list[i];
        const int own = q->image == NX_TOUCH_PIECE;
        const float u = own ? q->u : (float)(q->image % 3 * 256) + 0.5f, v = own ? q->v : (float)(q->image / 3 * 256) + 0.5f, uw = own ? q->uw : 255, vh = own ? q->vh : 255;
        static const float plain[3] = { 1, 1, 1 }, xbox[NX_TOUCH_CONTROLS][3] = { {1, 1, 1}, {1, 1, 1}, {.62f, 1, .35f}, {.42f, .70f, 1}, {1, .42f, .38f}, {1, 1, 1}, {1, .82f, .32f} };
        const float* tint = design == GTOUCH_XBOX && q->image < NX_TOUCH_CONTROLS ? xbox[q->image] : plain;
        const float p[12] = { (q->x - q->w / 2) / 640 - 1, (q->y - q->h / 2) / 360 - 1, (q->x + q->w / 2) / 640 - 1, (q->y + q->h / 2) / 360 - 1,
                              u / AW, v / AH, (u + uw) / AW, (v + vh) / AH, q->r / 255.0f * tint[0], q->g / 255.0f * tint[1], q->b / 255.0f * tint[2], q->a / 255.0f };
        vk.CmdPushConstants(cb, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof p, p);
        vk.CmdDraw(cb, 4, 1, 0, 0);
    }
    vk.CmdEndRenderPass(cb);
}
void __wrap_perf_overlay_vk_shutdown(void) { off(NULL); __real_perf_overlay_vk_shutdown(); }
