// Vulkan prototype: does the NVK driver on this console do what the game's renderer needs?
// Every drawing test reads the pixels back and compares them. Log: vulkan.log.
#include "nx_platform.h"
#include "nx_devlink.h"
#include <switch.h>
#define VK_USE_PLATFORM_VI_NN
#include <vulkan/vulkan.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "quad.vert.h"
#include "quad.frag.h"

#define ROOT "/switch/sonic4-probe"
#define SAY(...) fprintf(stderr, __VA_ARGS__)
extern "C" int nx_guest_fault(uint64_t) { return 0; }
extern "C" void nx_memory_report(void) {
    u64 used = 0, total = 0;
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0); svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    SAY("[mem] process_mib=%llu/%llu\n", (unsigned long long)used >> 20, (unsigned long long)total >> 20);
}
static int s_pass, s_fail;
static void check(bool ok, const char* what) { (ok ? s_pass : s_fail)++; SAY("[%s] %s\n", ok ? "PASS" : "FAIL", what); }
#define VK(x) do { VkResult r_ = (x); if (r_ < 0) { SAY("[FAIL] %s = %d (line %d)\n", #x, r_, __LINE__); ++s_fail; nx_exit(1); } } while (0)

static VkInstance inst; static VkPhysicalDevice gpu; static VkDevice dev; static VkQueue queue; static uint32_t family;
static VkPhysicalDeviceMemoryProperties mem; static VkPhysicalDeviceProperties prop;
static VkCommandPool pool; static VkDescriptorPool dpool; static VkDescriptorSetLayout dlayout; static VkPipelineLayout layout;
static VkShaderModule vs, fs;

struct Buffer { VkBuffer b; VkDeviceMemory m; void* p; };
struct Image { VkImage i; VkDeviceMemory m; VkImageView v; VkFormat f; uint32_t w, h, mips; };
struct Vertex { float x, y, z, u, v; uint32_t rgba; };
struct Push { float sx, sy, ox, oy, depth, lod, pad[2]; };

static uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < mem.memoryTypeCount; ++i) if ((bits >> i & 1) && (mem.memoryTypes[i].propertyFlags & want) == want) return i;
    SAY("[FAIL] no memory type for 0x%X\n", want); nx_exit(1);
}
static Buffer buffer(VkDeviceSize size, VkBufferUsageFlags usage) {
    Buffer b{}; VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; ci.size = size; ci.usage = usage; VK(vkCreateBuffer(dev, &ci, nullptr, &b.b));
    VkMemoryRequirements r; vkGetBufferMemoryRequirements(dev, b.b, &r);
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; a.allocationSize = r.size;
    a.memoryTypeIndex = memtype(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkAllocateMemory(dev, &a, nullptr, &b.m)); VK(vkBindBufferMemory(dev, b.b, b.m, 0)); VK(vkMapMemory(dev, b.m, 0, VK_WHOLE_SIZE, 0, &b.p)); return b;
}
static VkImageAspectFlags aspect(VkFormat f) {
    if (f == VK_FORMAT_D16_UNORM || f == VK_FORMAT_X8_D24_UNORM_PACK32 || f == VK_FORMAT_D32_SFLOAT) return VK_IMAGE_ASPECT_DEPTH_BIT;
    if (f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_D32_SFLOAT_S8_UINT) return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    return VK_IMAGE_ASPECT_COLOR_BIT;
}
static VkImageView view(VkImage i, VkFormat f, uint32_t mips) {
    VkImageViewCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO}; ci.image = i; ci.viewType = VK_IMAGE_VIEW_TYPE_2D; ci.format = f; ci.subresourceRange = {aspect(f), 0, mips, 0, 1};
    VkImageView v; VK(vkCreateImageView(dev, &ci, nullptr, &v)); return v;
}
static Image image(uint32_t w, uint32_t h, VkFormat f, VkImageUsageFlags usage, uint32_t mips = 1) {
    Image im{}; im.f = f; im.w = w; im.h = h; im.mips = mips;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; ci.imageType = VK_IMAGE_TYPE_2D; ci.format = f; ci.extent = {w, h, 1}; ci.mipLevels = mips; ci.arrayLayers = 1; ci.samples = VK_SAMPLE_COUNT_1_BIT; ci.usage = usage;
    VK(vkCreateImage(dev, &ci, nullptr, &im.i)); VkMemoryRequirements r; vkGetImageMemoryRequirements(dev, im.i, &r);
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; a.allocationSize = r.size; a.memoryTypeIndex = memtype(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK(vkAllocateMemory(dev, &a, nullptr, &im.m)); VK(vkBindImageMemory(dev, im.i, im.m, 0)); im.v = view(im.i, f, mips); return im;
}
static VkCommandBuffer begin() {
    VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; a.commandPool = pool; a.commandBufferCount = 1; VkCommandBuffer c; VK(vkAllocateCommandBuffers(dev, &a, &c));
    VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; VK(vkBeginCommandBuffer(c, &b)); return c;
}
static void finish(VkCommandBuffer c) {
    VK(vkEndCommandBuffer(c)); VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; VkFence f; VK(vkCreateFence(dev, &fi, nullptr, &f));
    VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO}; s.commandBufferCount = 1; s.pCommandBuffers = &c; VK(vkQueueSubmit(queue, 1, &s, f));
    VkResult r = vkWaitForFences(dev, 1, &f, VK_TRUE, 5000000000ull); if (r != VK_SUCCESS) { SAY("[FAIL] fence wait = %d\n", r); ++s_fail; nx_exit(1); }
    vkDestroyFence(dev, f, nullptr); vkFreeCommandBuffers(dev, pool, 1, &c);
}
static void barrier(VkCommandBuffer c, VkImage i, VkImageAspectFlags as, VkImageLayout from, VkImageLayout to, uint32_t mip = 0, uint32_t count = VK_REMAINING_MIP_LEVELS) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}; b.srcAccessMask = b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; b.oldLayout = from; b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.image = i; b.subresourceRange = {as, mip, count, 0, 1};
    vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
}
static Image texture(uint32_t w, uint32_t h, VkFormat f, const void* data, size_t size, bool mips = false) {
    uint32_t n = 1; if (mips) while ((w | h) >> n) ++n;
    Image im = image(w, h, f, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, n); Buffer s = buffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT); memcpy(s.p, data, size);
    VkCommandBuffer c = begin(); barrier(c, im.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy r{}; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.imageExtent = {w, h, 1}; vkCmdCopyBufferToImage(c, s.b, im.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    for (uint32_t i = 1; i < n; ++i) {
        barrier(c, im.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, i - 1, 1); VkImageBlit b{};
        b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1}; b.srcOffsets[1] = {(int)std::max(1u, w >> (i - 1)), (int)std::max(1u, h >> (i - 1)), 1};
        b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1}; b.dstOffsets[1] = {(int)std::max(1u, w >> i), (int)std::max(1u, h >> i), 1};
        vkCmdBlitImage(c, im.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, im.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
        barrier(c, im.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, i - 1, 1);
    }
    barrier(c, im.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, n - 1, 1); finish(c);
    vkDestroyBuffer(dev, s.b, nullptr); vkFreeMemory(dev, s.m, nullptr); return im;
}
static VkSampler sampler(VkFilter f) {
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; ci.magFilter = ci.minFilter = f; ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST; ci.maxLod = 16; ci.addressModeU = ci.addressModeV = ci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSampler s; VK(vkCreateSampler(dev, &ci, nullptr, &s)); return s;
}
static VkDescriptorSet bindset(const Image& t, VkSampler s) {
    VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO}; a.descriptorPool = dpool; a.descriptorSetCount = 1; a.pSetLayouts = &dlayout; VkDescriptorSet d; VK(vkAllocateDescriptorSets(dev, &a, &d));
    VkDescriptorImageInfo i{s, t.v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}; w.dstSet = d; w.descriptorCount = 1; w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w.pImageInfo = &i;
    vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr); return d;
}
static VkRenderPass renderpass(VkFormat color, VkFormat depth, VkImageLayout last) {
    VkAttachmentDescription a[2]{}; a[0].format = color; a[1].format = depth;
    for (auto& x : a) { x.samples = VK_SAMPLE_COUNT_1_BIT; x.loadOp = x.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; }
    a[0].finalLayout = last; a[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference c{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, d{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription s{}; s.colorAttachmentCount = 1; s.pColorAttachments = &c; s.pDepthStencilAttachment = &d;
    VkSubpassDependency dep{VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, 0};
    VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO}; ci.attachmentCount = 2; ci.pAttachments = a; ci.subpassCount = 1; ci.pSubpasses = &s; ci.dependencyCount = 1; ci.pDependencies = &dep; VkRenderPass r; VK(vkCreateRenderPass(dev, &ci, nullptr, &r)); return r;
}
static VkFramebuffer framebuffer(VkRenderPass rp, VkImageView c, VkImageView d, uint32_t w, uint32_t h) {
    VkImageView v[] = {c, d}; VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO}; ci.renderPass = rp; ci.attachmentCount = 2; ci.pAttachments = v; ci.width = w; ci.height = h; ci.layers = 1; VkFramebuffer f; VK(vkCreateFramebuffer(dev, &ci, nullptr, &f)); return f;
}
enum { BLEND = 1, DEPTH = 2, STENCIL_SET = 4, STENCIL_TEST = 8 };
static VkPipeline pipeline(VkRenderPass rp, int mode) {
    VkPipelineShaderStageCreateInfo st[2]{}; st[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr}; st[1] = st[0]; st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs;
    VkVertexInputBindingDescription bi{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX}; VkVertexInputAttributeDescription at[] = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 12}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 20}};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO}; vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bi; vi.vertexAttributeDescriptionCount = 3; vi.pVertexAttributeDescriptions = at;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO}; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO}; vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO}; rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO}; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO}; ds.depthTestEnable = ds.depthWriteEnable = !!(mode & DEPTH); ds.depthCompareOp = VK_COMPARE_OP_LESS; ds.stencilTestEnable = !!(mode & (STENCIL_SET | STENCIL_TEST));
    ds.front = {VK_STENCIL_OP_KEEP, mode & STENCIL_SET ? VK_STENCIL_OP_REPLACE : VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, mode & STENCIL_SET ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_EQUAL, 255, 255, 1}; ds.back = ds.front;
    VkPipelineColorBlendAttachmentState ba{}; ba.colorWriteMask = 15; ba.blendEnable = !!(mode & BLEND); ba.srcColorBlendFactor = ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; ba.dstColorBlendFactor = ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO}; cb.attachmentCount = 1; cb.pAttachments = &ba;
    VkDynamicState dy[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR}; VkPipelineDynamicStateCreateInfo dc{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO}; dc.dynamicStateCount = 2; dc.pDynamicStates = dy;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO}; ci.stageCount = 2; ci.pStages = st; ci.pVertexInputState = &vi; ci.pInputAssemblyState = &ia; ci.pViewportState = &vp; ci.pRasterizationState = &rs; ci.pMultisampleState = &ms; ci.pDepthStencilState = &ds; ci.pColorBlendState = &cb; ci.pDynamicState = &dc; ci.layout = layout; ci.renderPass = rp;
    const u64 t = nx_now_ns(); VkPipeline p; VK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p)); SAY("[time] pipeline mode=%d %.2f ms\n", mode, (nx_now_ns() - t) / 1e6); return p;
}
static void start(VkCommandBuffer c, VkRenderPass rp, VkFramebuffer fb, uint32_t w, uint32_t h, float r, float g, float b) {
    VkClearValue cl[2]{}; cl[0].color = {{r, g, b, 1}}; cl[1].depthStencil = {1, 0}; VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO}; bi.renderPass = rp; bi.framebuffer = fb; bi.renderArea.extent = {w, h}; bi.clearValueCount = 2; bi.pClearValues = cl;
    vkCmdBeginRenderPass(c, &bi, VK_SUBPASS_CONTENTS_INLINE); VkViewport v{0, 0, (float)w, (float)h, 0, 1}; VkRect2D s{{0, 0}, {w, h}}; vkCmdSetViewport(c, 0, 1, &v); vkCmdSetScissor(c, 0, 1, &s);
}
static void draw(VkCommandBuffer c, VkPipeline p, VkDescriptorSet d, const Push& u, uint32_t first, uint32_t n) {
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p); vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &d, 0, nullptr);
    vkCmdPushConstants(c, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof u, &u); vkCmdDraw(c, n, 1, first, 0);
}
static bool near4(const uint8_t* p, int r, int g, int b, int tol, const char* what) {
    const bool ok = abs(p[0] - r) <= tol && abs(p[1] - g) <= tol && abs(p[2] - b) <= tol; if (!ok) SAY("       %s: got %d,%d,%d wanted %d,%d,%d\n", what, p[0], p[1], p[2], r, g, b); return ok;
}

static void capabilities() {
    vkGetPhysicalDeviceProperties(gpu, &prop); vkGetPhysicalDeviceMemoryProperties(gpu, &mem); const auto& l = prop.limits;
    SAY("[gpu] name=\"%s\" vendor=0x%X device=0x%X api=%u.%u.%u driver=0x%X\n", prop.deviceName, prop.vendorID, prop.deviceID, VK_API_VERSION_MAJOR(prop.apiVersion), VK_API_VERSION_MINOR(prop.apiVersion), VK_API_VERSION_PATCH(prop.apiVersion), prop.driverVersion);
    SAY("[limit] image2d=%u ubo_range=%u ssbo_range=%u push=%u allocations=%u samplers=%u ubo_align=%llu sampled_per_stage=%u attributes=%u aniso=%.0f ts_period=%.3f\n", l.maxImageDimension2D, l.maxUniformBufferRange, l.maxStorageBufferRange, l.maxPushConstantsSize, l.maxMemoryAllocationCount, l.maxSamplerAllocationCount, (unsigned long long)l.minUniformBufferOffsetAlignment, l.maxPerStageDescriptorSampledImages, l.maxVertexInputAttributes, l.maxSamplerAnisotropy, l.timestampPeriod);
    for (uint32_t i = 0; i < mem.memoryHeapCount; ++i) SAY("[heap %u] %llu MiB flags=0x%X\n", i, (unsigned long long)mem.memoryHeaps[i].size >> 20, mem.memoryHeaps[i].flags);
    for (uint32_t i = 0; i < mem.memoryTypeCount; ++i) SAY("[memtype %u] heap=%u flags=0x%X\n", i, mem.memoryTypes[i].heapIndex, mem.memoryTypes[i].propertyFlags);
    uint32_t n = 0; vkEnumerateDeviceExtensionProperties(gpu, nullptr, &n, nullptr); std::vector<VkExtensionProperties> e(n); vkEnumerateDeviceExtensionProperties(gpu, nullptr, &n, e.data()); SAY("[ext] %u:", n); for (auto& x : e) SAY(" %s", x.extensionName); SAY("\n");
    const VkFormatFeatureFlags T = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT, L = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT, C = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT, B = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT, D = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
#define F(x, need) {VK_FORMAT_##x, #x, need}
    static const struct { VkFormat f; const char* n; VkFormatFeatureFlags need; } fm[] = {
        F(B8G8R8A8_UNORM, T|L|C|B), F(R8G8B8A8_UNORM, T|L|C|B), F(R8_UNORM, T|L), F(R8G8_UNORM, T|L), F(R16_UNORM, T|L), F(R16G16_UNORM, T|L), F(R16G16_SFLOAT, T|L), F(R16G16B16A16_SFLOAT, T|L|C|B), F(R32_SFLOAT, T|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT), F(R32G32_SFLOAT, 0), F(R32G32B32A32_SFLOAT, T|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT),
        F(BC1_RGBA_UNORM_BLOCK, T|L), F(BC2_UNORM_BLOCK, T|L), F(BC3_UNORM_BLOCK, T|L), F(D16_UNORM, D), F(X8_D24_UNORM_PACK32, 0), F(D24_UNORM_S8_UINT, D), F(D32_SFLOAT, D), F(D32_SFLOAT_S8_UINT, D)};
    for (auto& x : fm) { VkFormatProperties p; vkGetPhysicalDeviceFormatProperties(gpu, x.f, &p); char t[128]; snprintf(t, sizeof t, "format %-22s optimal=0x%05X buffer=0x%05X", x.n, p.optimalTilingFeatures, p.bufferFeatures); check((p.optimalTilingFeatures & x.need) == x.need, t); }
}

static Buffer geometry; static VkSampler nearest, linear; static Image white; static VkDescriptorSet dwhite;
static void offscreen() {
    const uint32_t N = 64; Image c = image(N, N, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT), d = image(N, N, VK_FORMAT_D24_UNORM_S8_UINT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    VkRenderPass rp = renderpass(c.f, d.f, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); VkFramebuffer fb = framebuffer(rp, c.v, d.v, N, N); Buffer out = buffer(N * N * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT); uint8_t* px = (uint8_t*)out.p; auto at = [&](int x, int y) { return px + (y * N + x) * 4; };
    VkPipeline plain = pipeline(rp, 0), blend = pipeline(rp, BLEND), depth = pipeline(rp, DEPTH), set = pipeline(rp, STENCIL_SET), test = pipeline(rp, STENCIL_TEST);
    auto shot = [&](auto body) { VkCommandBuffer cb = begin(); start(cb, rp, fb, N, N, 0, 0, 0.2f); VkDeviceSize o = 0; vkCmdBindVertexBuffers(cb, 0, 1, &geometry.b, &o); body(cb); vkCmdEndRenderPass(cb); VkBufferImageCopy r{}; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.imageExtent = {N, N, 1}; vkCmdCopyImageToBuffer(cb, c.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out.b, 1, &r); finish(cb); };
    const Push full{1, 1, 0, 0, 0.5f, -1, {}}, left{0.5f, 1, -0.5f, 0, 0.5f, -1, {}};
    // geometry: 0-2 triangle; 3-8 white quad; 9-14 red; 15-20 green, half transparent
    shot([&](VkCommandBuffer b) { draw(b, plain, dwhite, full, 0, 3); }); check(near4(at(32, 40), 255, 255, 255, 1, "inside") && near4(at(2, 2), 0, 0, 51, 1, "outside"), "triangle and clear colour");
    shot([&](VkCommandBuffer b) { draw(b, plain, dwhite, full, 9, 6); draw(b, blend, dwhite, full, 15, 6); }); check(near4(at(32, 32), 127, 128, 0, 2, "blend"), "alpha blending");
    shot([&](VkCommandBuffer b) { Push n = full, f = full; n.depth = 0.2f; f.depth = 0.8f; draw(b, depth, dwhite, n, 9, 6); draw(b, depth, dwhite, f, 3, 6); }); check(near4(at(32, 32), 255, 0, 0, 1, "depth"), "depth test (D24S8)");
    shot([&](VkCommandBuffer b) { draw(b, set, dwhite, left, 9, 6); draw(b, test, dwhite, full, 3, 6); }); check(near4(at(16, 32), 255, 255, 255, 1, "stencil in") && near4(at(48, 32), 0, 0, 51, 1, "stencil out"), "stencil test (D24S8)");
    // one 4x4 block each: colours 565 red/blue, first row colour 0, last row colour 1
    const uint8_t bc1[8] = {0x00, 0xF8, 0x1F, 0x00, 0x00, 0x00, 0x55, 0x55}; uint8_t bc2[16], bc3[16]; memset(bc2, 0xFF, 8); memcpy(bc2 + 8, bc1, 8); memset(bc3, 0, 8); bc3[0] = bc3[1] = 255; memcpy(bc3 + 8, bc1, 8);
    const struct { VkFormat f; const void* d; size_t n; const char* t; } bc[] = {{VK_FORMAT_BC1_RGBA_UNORM_BLOCK, bc1, 8, "BC1 (DXT1) sampling"}, {VK_FORMAT_BC2_UNORM_BLOCK, bc2, 16, "BC2 (DXT3) sampling"}, {VK_FORMAT_BC3_UNORM_BLOCK, bc3, 16, "BC3 (DXT5) sampling"}};
    for (auto& x : bc) { VkDescriptorSet s = bindset(texture(4, 4, x.f, x.d, x.n), nearest); shot([&](VkCommandBuffer b) { draw(b, plain, s, full, 3, 6); }); check(near4(at(8, 4), 255, 0, 0, 2, "first row") && near4(at(8, 60), 0, 0, 255, 2, "last row"), x.t); }
    const uint8_t two[8] = {255, 0, 0, 255, 0, 255, 0, 255}; Image t2 = texture(2, 1, VK_FORMAT_R8G8B8A8_UNORM, two, 8); VkDescriptorSet sn = bindset(t2, nearest), sl = bindset(t2, linear);
    shot([&](VkCommandBuffer b) { draw(b, plain, sn, full, 3, 6); }); check(near4(at(30, 32), 255, 0, 0, 1, "nearest left") && near4(at(33, 32), 0, 255, 0, 1, "nearest right"), "nearest filtering");
    shot([&](VkCommandBuffer b) { draw(b, plain, sl, full, 3, 6); }); check(near4(at(32, 32), 125, 130, 0, 6, "middle"), "linear filtering");
    std::vector<uint32_t> cb(64 * 64); for (int i = 0; i < 4096; ++i) cb[i] = ((i ^ (i >> 6)) & 1) ? 0xFFFFFFFFu : 0xFF000000u; VkDescriptorSet sm = bindset(texture(64, 64, VK_FORMAT_R8G8B8A8_UNORM, cb.data(), 16384, true), nearest);
    shot([&](VkCommandBuffer b) { Push m = full; m.lod = 3; draw(b, plain, sm, m, 3, 6); }); check(near4(at(20, 20), 127, 127, 127, 3, "mip 3"), "mipmaps by blit, explicit LOD");
    const uint8_t bgra[4] = {10, 20, 200, 255}; VkDescriptorSet sb = bindset(texture(1, 1, VK_FORMAT_B8G8R8A8_UNORM, bgra, 4), nearest); shot([&](VkCommandBuffer b) { draw(b, plain, sb, full, 3, 6); }); check(near4(at(5, 5), 200, 20, 10, 1, "bgra"), "B8G8R8A8 channel order");
    bool same = true; for (int i = 0; i < 200 && same; ++i) { shot([&](VkCommandBuffer b) { draw(b, plain, dwhite, full, i & 1 ? 9 : 3, 6); }); same = near4(at(32, 32), 255, i & 1 ? 0 : 255, i & 1 ? 0 : 255, 1, "repeat"); } check(same, "200 submit/wait/read-back rounds");
}

static void screen(uint32_t W, uint32_t H, int seconds, int draws, uint32_t verts) {
    NWindow* win = nwindowGetDefault(); nwindowSetDimensions(win, W, H); VkViSurfaceCreateInfoNN si{VK_STRUCTURE_TYPE_VI_SURFACE_CREATE_INFO_NN}; si.window = win; VkSurfaceKHR surf; auto make = (PFN_vkCreateViSurfaceNN)vkGetInstanceProcAddr(inst, "vkCreateViSurfaceNN"); if (!make) { check(false, "vkCreateViSurfaceNN"); return; } VK(make(inst, &si, nullptr, &surf));
    VkBool32 can = 0; VK(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, surf, &can)); VkSurfaceCapabilitiesKHR sc; VK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surf, &sc)); uint32_t n = 0; vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surf, &n, nullptr); std::vector<VkSurfaceFormatKHR> sf(n); vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surf, &n, sf.data());
    SAY("[surface] support=%u extent=%ux%u images=%u..%u usage=0x%X formats:", can, sc.currentExtent.width, sc.currentExtent.height, sc.minImageCount, sc.maxImageCount, sc.supportedUsageFlags); for (auto& x : sf) SAY(" %d", x.format); n = 0; vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surf, &n, nullptr); std::vector<VkPresentModeKHR> pm(n); vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surf, &n, pm.data()); SAY(" modes:"); for (auto x : pm) SAY(" %d", x); SAY("\n");
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR}; ci.surface = surf; ci.minImageCount = std::max(3u, sc.minImageCount); ci.imageFormat = sf[0].format; ci.imageColorSpace = sf[0].colorSpace; ci.imageExtent = {W, H}; ci.imageArrayLayers = 1; ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (sc.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT); ci.preTransform = sc.currentTransform; ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; ci.presentMode = VK_PRESENT_MODE_FIFO_KHR; ci.clipped = 1;
    VkSwapchainKHR chain; VK(vkCreateSwapchainKHR(dev, &ci, nullptr, &chain)); n = 0; vkGetSwapchainImagesKHR(dev, chain, &n, nullptr); std::vector<VkImage> im(n); vkGetSwapchainImagesKHR(dev, chain, &n, im.data());
    Image d = image(W, H, VK_FORMAT_D24_UNORM_S8_UINT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT); VkRenderPass rp = renderpass(ci.imageFormat, d.f, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR); std::vector<VkImageView> iv; std::vector<VkFramebuffer> fb; for (auto i : im) { iv.push_back(view(i, ci.imageFormat, 1)); fb.push_back(framebuffer(rp, iv.back(), d.v, W, H)); }
    VkPipeline p[2] = {pipeline(rp, DEPTH), pipeline(rp, BLEND)};
    enum { FL = 2 }; VkCommandBuffer cb[FL]; VkFence fe[FL]; VkSemaphore acq[FL]; std::vector<VkSemaphore> done(n); VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; ca.commandPool = pool; ca.commandBufferCount = FL; VK(vkAllocateCommandBuffers(dev, &ca, cb)); VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT}; VkSemaphoreCreateInfo se{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO}; for (int i = 0; i < FL; ++i) { VK(vkCreateFence(dev, &fi, nullptr, &fe[i])); VK(vkCreateSemaphore(dev, &se, nullptr, &acq[i])); } for (auto& x : done) VK(vkCreateSemaphore(dev, &se, nullptr, &x));
    VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; qi.queryType = VK_QUERY_TYPE_TIMESTAMP; qi.queryCount = FL * 2; VkQueryPool q; VK(vkCreateQueryPool(dev, &qi, nullptr, &q));
    std::vector<float> frame, cpu, gput; const u64 begin_ns = nx_now_ns(); u64 last = begin_ns; int bad = 0; unsigned k = 0; bool used[FL]{};
    for (; nx_now_ns() - begin_ns < seconds * 1000000000ull && appletMainLoop(); ++k) {
        const int s = k % FL; if (vkWaitForFences(dev, 1, &fe[s], 1, 2000000000ull) != VK_SUCCESS) { ++bad; SAY("[FAIL] frame %u: fence timed out\n", k); break; }
        if (used[s]) { u64 t[2]; if (vkGetQueryPoolResults(dev, q, s * 2, 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) gput.push_back((t[1] - t[0]) * prop.limits.timestampPeriod / 1e6f); }
        uint32_t i; VkResult r = vkAcquireNextImageKHR(dev, chain, 2000000000ull, acq[s], VK_NULL_HANDLE, &i); if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { ++bad; SAY("[FAIL] acquire = %d\n", r); break; }
        const u64 c0 = nx_now_ns(); vkResetFences(dev, 1, &fe[s]); VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; vkBeginCommandBuffer(cb[s], &bi); vkCmdResetQueryPool(cb[s], q, s * 2, 2); vkCmdWriteTimestamp(cb[s], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, q, s * 2);
        start(cb[s], rp, fb[i], W, H, 0.05f, 0.1f, 0.3f); VkDeviceSize o = 0; vkCmdBindVertexBuffers(cb[s], 0, 1, &geometry.b, &o);
        for (int j = 0; j < draws; ++j) { const float a = k * 0.02f + j * 0.7f; Push u{0.12f, 0.2f, 0.85f * __builtin_sinf(a), 0.75f * __builtin_cosf(a * 1.3f), j / (float)draws, -1, {}}; draw(cb[s], p[j & 1], dwhite, u, 21, verts); }
        vkCmdEndRenderPass(cb[s]); vkCmdWriteTimestamp(cb[s], VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, q, s * 2 + 1); vkEndCommandBuffer(cb[s]); VkPipelineStageFlags w = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; VkSubmitInfo su{VK_STRUCTURE_TYPE_SUBMIT_INFO}; su.waitSemaphoreCount = 1; su.pWaitSemaphores = &acq[s]; su.pWaitDstStageMask = &w; su.commandBufferCount = 1; su.pCommandBuffers = &cb[s]; su.signalSemaphoreCount = 1; su.pSignalSemaphores = &done[i];
        r = vkQueueSubmit(queue, 1, &su, fe[s]); if (r) { ++bad; SAY("[FAIL] submit = %d\n", r); break; } used[s] = true; cpu.push_back((nx_now_ns() - c0) / 1e6f);
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR}; pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &done[i]; pi.swapchainCount = 1; pi.pSwapchains = &chain; pi.pImageIndices = &i; r = vkQueuePresentKHR(queue, &pi); if (r < 0) { ++bad; SAY("[FAIL] present = %d\n", r); break; }
        const u64 now = nx_now_ns(); if (k) frame.push_back((now - last) / 1e6f); last = now;
    }
    vkDeviceWaitIdle(dev); auto st = [](std::vector<float>& v, float f) { if (v.empty()) return 0.f; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, (size_t)(v.size() * f))]; };
    SAY("[screen] %ux%u draws=%d vertices=%u frames=%u fps=%.2f frame_ms p50=%.2f p99=%.2f max=%.2f | cpu_ms p50=%.2f p99=%.2f | gpu_ms p50=%.2f p99=%.2f errors=%d\n", W, H, draws, draws * verts, k, k * 1e9 / (last - begin_ns), st(frame, .5f), st(frame, .99f), st(frame, 1), st(cpu, .5f), st(cpu, .99f), st(gput, .5f), st(gput, .99f), bad); char t[96]; snprintf(t, sizeof t, "presentation %ux%u, %d draws, %d s without errors", W, H, draws, seconds); check(!bad && k > 30, t);
    for (int i = 0; i < FL; ++i) { vkDestroyFence(dev, fe[i], nullptr); vkDestroySemaphore(dev, acq[i], nullptr); } for (auto x : done) vkDestroySemaphore(dev, x, nullptr); vkFreeCommandBuffers(dev, pool, FL, cb); vkDestroyQueryPool(dev, q, nullptr); for (auto x : fb) vkDestroyFramebuffer(dev, x, nullptr); for (auto x : iv) vkDestroyImageView(dev, x, nullptr); vkDestroyPipeline(dev, p[0], nullptr); vkDestroyPipeline(dev, p[1], nullptr); vkDestroyRenderPass(dev, rp, nullptr); vkDestroyImageView(dev, d.v, nullptr); vkDestroyImage(dev, d.i, nullptr); vkFreeMemory(dev, d.m, nullptr); vkDestroySwapchainKHR(dev, chain, nullptr); vkDestroySurfaceKHR(inst, surf, nullptr); nx_memory_report();
}

static int stop() { SAY("[probe] stopped from the PC\n"); nx_exit(2); }
static const nx_devlink_app link_app = {"game", ROOT, nx_dev_info, nx_dev_screenshot, nx_log_read, nullptr, stop, nullptr};
static void link_thread(void*) { for (;;) { if (nx_devlink_open(&link_app)) while (nx_devlink_poll(1000) >= 0) {} nx_devlink_close(); svcSleepThread(500000000); } }

int main(int argc, char** argv) {
    nx_thread_pointer(); if (!nx_log_open(ROOT "/vulkan.log")) return 1; for (int i = 1; i < argc; ++i) if (!strcmp(argv[i], "--dev")) nx_dev_mode = 1;
    static Thread lt; if (nx_dev_mode && nx_dev_sockets() && R_SUCCEEDED(threadCreate(&lt, link_thread, nullptr, nullptr, 0x10000, 0x2C, 2))) threadStart(&lt);
    char info[1024]; const size_t k = nx_dev_info(info, sizeof info); SAY("Sonic 4 Vulkan probe 0.1.0\n%.*s", (int)k, info);
    uint32_t n = 0; vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr); std::vector<VkExtensionProperties> ie(n); vkEnumerateInstanceExtensionProperties(nullptr, &n, ie.data()); SAY("[instance ext]"); for (auto& x : ie) SAY(" %s", x.extensionName); SAY("\n");
    const char* iext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_NN_VI_SURFACE_EXTENSION_NAME}; VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO}; ai.apiVersion = VK_API_VERSION_1_0; VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ii.pApplicationInfo = &ai; ii.enabledExtensionCount = 2; ii.ppEnabledExtensionNames = iext;
    u64 t = nx_now_ns(); VK(vkCreateInstance(&ii, nullptr, &inst)); n = 0; VK(vkEnumeratePhysicalDevices(inst, &n, nullptr)); check(n > 0, "a Vulkan device is present"); if (!n) nx_exit(1); n = 1; vkEnumeratePhysicalDevices(inst, &n, &gpu); capabilities();
    n = 0; vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, nullptr); std::vector<VkQueueFamilyProperties> qf(n); vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, qf.data()); for (uint32_t i = n; i-- > 0;) { SAY("[queue %u] flags=0x%X count=%u timestamp_bits=%u\n", i, qf[i].queueFlags, qf[i].queueCount, qf[i].timestampValidBits); if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) family = i; }
    const float one = 1; VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qi.queueFamilyIndex = family; qi.queueCount = 1; qi.pQueuePriorities = &one; const char* dext[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME}; VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi; di.enabledExtensionCount = 1; di.ppEnabledExtensionNames = dext; VK(vkCreateDevice(gpu, &di, nullptr, &dev)); vkGetDeviceQueue(dev, family, 0, &queue); SAY("[time] instance and device %.1f ms\n", (nx_now_ns() - t) / 1e6); nx_memory_report();
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; pi.queueFamilyIndex = family; VK(vkCreateCommandPool(dev, &pi, nullptr, &pool)); VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64}; VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; dp.maxSets = 64; dp.poolSizeCount = 1; dp.pPoolSizes = &ps; VK(vkCreateDescriptorPool(dev, &dp, nullptr, &dpool));
    VkDescriptorSetLayoutBinding lb{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; li.bindingCount = 1; li.pBindings = &lb; VK(vkCreateDescriptorSetLayout(dev, &li, nullptr, &dlayout)); VkPushConstantRange pr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)}; VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; pl.setLayoutCount = 1; pl.pSetLayouts = &dlayout; pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &pr; VK(vkCreatePipelineLayout(dev, &pl, nullptr, &layout));
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; sm.codeSize = sizeof quad_vert; sm.pCode = quad_vert; VK(vkCreateShaderModule(dev, &sm, nullptr, &vs)); sm.codeSize = sizeof quad_frag; sm.pCode = quad_frag; VK(vkCreateShaderModule(dev, &sm, nullptr, &fs));
    std::vector<Vertex> g = {{0, -0.9f, 0, 0, 0, ~0u}, {-0.9f, 0.9f, 0, 0, 0, ~0u}, {0.9f, 0.9f, 0, 0, 0, ~0u}}; auto quad = [&](uint32_t c) { const float q[6][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 0}, {0, 1}, {1, 1}}; for (auto& v : q) g.push_back({v[0] * 2 - 1, v[1] * 2 - 1, 0, v[0], v[1], c}); }; quad(~0u); quad(0xFF0000FFu); quad(0x8000FF00u);
    for (int j = 0; j < 50; ++j) for (int c = 0; c < 3; ++c) { const float a = (j + (c == 2)) * 0.12566f; g.push_back({c ? __builtin_cosf(a) : 0, c ? __builtin_sinf(a) : 0, 0, 0.5f, 0.5f, 0xC0000000u | (uint32_t)(j * 5) << (c * 8) | 0x404040u}); }
    geometry = buffer(g.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT); memcpy(geometry.p, g.data(), g.size() * sizeof(Vertex)); nearest = sampler(VK_FILTER_NEAREST); linear = sampler(VK_FILTER_LINEAR); const uint32_t w = ~0u; white = texture(1, 1, VK_FORMAT_R8G8B8A8_UNORM, &w, 4); dwhite = bindset(white, nearest);
    offscreen(); screen(1280, 720, 12, 300, 150); screen(1920, 1080, 12, 300, 150); screen(1280, 720, 6, 1500, 150);
    char after[1024]; const size_t a = nx_dev_info(after, sizeof after); SAY("%.*s[result] %d passed, %d failed\n", (int)a, after, s_pass, s_fail); nx_exit(s_fail ? 1 : 0);
}
