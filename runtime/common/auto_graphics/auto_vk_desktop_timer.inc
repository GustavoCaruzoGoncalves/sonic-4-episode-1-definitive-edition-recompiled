/* auto_vk_desktop_timer.inc -- included by the Linux and Windows Vulkan renderers:
 * GPU busy time of every batch and present, from a pair of timestamps per command
 * buffer, read only once its fence has signalled. A span starts at the later of its
 * own start and the previous end, so queued work is not counted twice. The Android
 * renderer has the same in its own file. */
#define VK_GT_PRESENT 8u
#define VK_GT_PAIRS 16u
static struct {
    int on;                         /* -1 undecided */
    VkQueryPool pool;
    double period_ms;
    u8 open[VK_GT_PAIRS], sent[VK_GT_PAIRS];
    u64 last_end[2];
} s_gt = { .on = -1 };

static int vk_gt_on(void)
{
    if (s_gt.on >= 0) return s_gt.on;
    if (!auto_gfx_wants_gpu_time() || !s_vk.device) return 0;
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
static void vk_gt_collect(u32 pair)
{
    if (s_gt.on != 1 || !s_gt.sent[pair]) return;
    u64 t[2];
    s_gt.sent[pair] = 0;
    if (pvkGetQueryPoolResults(s_vk.device, s_gt.pool, pair * 2u, 2u, sizeof t, t, sizeof t[0],
                               VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    const int k = pair >= VK_GT_PRESENT;
    if (t[1] <= t[0] || (double)(t[1] - t[0]) * s_gt.period_ms > 1000.0) return;   /* counter reset */
    if (s_gt.last_end[k] > t[1] && (double)(s_gt.last_end[k] - t[1]) * s_gt.period_ms > 1000.0) s_gt.last_end[k] = 0;
    const u64 from = t[0] > s_gt.last_end[k] ? t[0] : s_gt.last_end[k];
    if (t[1] > from) auto_gfx_gpu_time((double)(t[1] - from) * s_gt.period_ms);
    if (t[1] > s_gt.last_end[k]) s_gt.last_end[k] = t[1];
}
static void vk_gt_shutdown(void)
{
    if (s_gt.pool) pvkDestroyQueryPool(s_vk.device, s_gt.pool, NULL);
    memset(&s_gt, 0, sizeof s_gt);
    s_gt.on = -1;
}
