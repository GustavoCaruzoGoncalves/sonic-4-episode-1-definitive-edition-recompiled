/* Says in the log which call into the driver held a thread for more than 50 ms (or
 * NX_WAIT_MS, with the step of the game and who called), and adds up,
 * for the calling thread, the time spent waiting for the GPU or the screen. */
#pragma once
static int s_nx_line[3];
static inline u64 nx_vk_ticks(void) { u64 t; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(t)); return t; }
static __attribute__((noinline, cold)) void nx_vk_waited(const char* what, const char* who, u64 ticks)
{
    extern u32 cellGcm_flip_request_count(void);
    fprintf(stderr, "[RSX vulkan] WAIT %s in %s, step %u: %.1f ms (lines %d %d %d)\n", what, who, cellGcm_flip_request_count(),
            (double)ticks / 19200.0, s_nx_line[0], s_nx_line[1], s_nx_line[2]);
}
static u64 nx_vk_limit(void)
{
    static u64 limit;
    if (!limit) { const char* e = getenv("NX_WAIT_MS"); limit = 19200u * (u64)(e && atoi(e) > 0 ? atoi(e) : 50); }
    return limit;
}
static __thread u64 s_nx_vk_waits;
uint64_t nx_vk_wait_ticks(void) { return s_nx_vk_waits; }
#define NX_VK_WAIT(name, call) __extension__({ const u64 a_ = nx_vk_ticks(); const VkResult w_ = NX_VK_TIMED(name, call); \
    s_nx_vk_waits += nx_vk_ticks() - a_; w_; })
#define NX_VK_TIMED(name, call) __extension__({ const u64 t0_ = nx_vk_ticks(); const VkResult r_ = call; \
    const u64 dt_ = nx_vk_ticks() - t0_; if (dt_ > nx_vk_limit()) nx_vk_waited(name, __func__, dt_); r_; })
#define pvkWaitForFences(...) NX_VK_WAIT("fence", (pvkWaitForFences)(__VA_ARGS__))
#define pvkQueueSubmit(...) NX_VK_TIMED("submit", (pvkQueueSubmit)(__VA_ARGS__))
#define pvkQueuePresentKHR(...) NX_VK_WAIT("present", (pvkQueuePresentKHR)(__VA_ARGS__))
#define pvkAcquireNextImageKHR(...) NX_VK_WAIT("acquire", (pvkAcquireNextImageKHR)(__VA_ARGS__))
