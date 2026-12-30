/*
 * ps3_native_stop -- Graceful shutdown handling
 *
 * Implements the stop/cleanup callbacks for the port extension, plus the
 * noreturn fatal stop required by PS3_NATIVE_STRICT (same contract as Windows).
 */

#include <chrono>
#include <cstdio>
#include <thread>
#include <cstdlib>
#include <cstring>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"
#include "../external/ps3recomp/runtime/ppu/ppu_context.h"

extern "C" __thread ppu_context* g_active_ctx;
/* Windows flushes the Vulkan pipeline cache here; Linux backend may omit it. */
extern "C" __attribute__((weak)) void rsx_vulkan_backend_flush_pipeline_cache(void);

extern "C" {

static volatile bool g_stop_requested = false;

void ps3_native_stop_request(void)
{
    g_stop_requested = true;
}

bool ps3_native_stop_requested(void)
{
    return g_stop_requested;
}

int32_t ps3_native_stop_cleanup(void)
{
    fprintf(stderr, "[stop] cleaning up native resources\n");
    return CELL_OK;
}

extern "C" int ps3_host_quitting(void);     /* cellSysutil.c */
[[noreturn]] void ps3_native_stop(void)
{
    /* The player asked to leave and the game is tidying up: not a failure. This thread stays
     * here, and ps3_host_quit ends the program once no save is being written. */
    while (ps3_host_quitting()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    /* Fatal diagnostics cannot depend on teardown locks held by guest threads. */
    if (const auto* ctx = g_active_ctx) {
        fprintf(stderr,
                "[native-context] tid=%llu cia=%08X lr=%08X sp=%08X "
                "r3..r8=%llX,%llX,%llX,%llX,%llX,%llX r30=%llX r31=%llX\n",
                (unsigned long long)ctx->thread_id, (unsigned)ctx->cia,
                (unsigned)ctx->lr, (unsigned)ctx->gpr[1],
                (unsigned long long)ctx->gpr[3], (unsigned long long)ctx->gpr[4],
                (unsigned long long)ctx->gpr[5], (unsigned long long)ctx->gpr[6],
                (unsigned long long)ctx->gpr[7], (unsigned long long)ctx->gpr[8],
                (unsigned long long)ctx->gpr[30], (unsigned long long)ctx->gpr[31]);
        fflush(stderr);
    }
    if (rsx_vulkan_backend_flush_pipeline_cache)
        rsx_vulkan_backend_flush_pipeline_cache();
    std::_Exit(86);
}

} /* extern "C" */
