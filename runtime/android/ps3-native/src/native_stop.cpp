#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <thread>
#include "../external/ps3recomp/runtime/ppu/ppu_context.h"
#ifdef _WIN32
extern "C" __declspec(thread) ppu_context* g_active_ctx;
#else
extern "C" __thread ppu_context* g_active_ctx;
#endif
#ifdef _WIN32
#include <windows.h>
static LONG WINAPI ps3_unhandled_crash(EXCEPTION_POINTERS* ep)
{
    const EXCEPTION_RECORD* er = ep ? ep->ExceptionRecord : nullptr;
    std::fprintf(stderr, "[native-crash] code=0x%08lX ip=%p\n",
                 er ? er->ExceptionCode : 0, er ? er->ExceptionAddress : nullptr);
    if (er && er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        std::fprintf(stderr, "[native-crash] %s address=0x%llX\n",
                     er->ExceptionInformation[0] == 0 ? "read" :
                     er->ExceptionInformation[0] == 1 ? "write" : "execute",
                     (unsigned long long)er->ExceptionInformation[1]);
    if (const auto* ctx = g_active_ctx)
        std::fprintf(stderr, "[native-context] tid=%llu cia=%08X lr=%08X sp=%08X r3..r8=%llX,%llX,%llX,%llX,%llX,%llX r30=%llX r31=%llX\n",
            (unsigned long long)ctx->thread_id, (unsigned)ctx->cia, (unsigned)ctx->lr, (unsigned)ctx->gpr[1],
            (unsigned long long)ctx->gpr[3], (unsigned long long)ctx->gpr[4], (unsigned long long)ctx->gpr[5],
            (unsigned long long)ctx->gpr[6], (unsigned long long)ctx->gpr[7], (unsigned long long)ctx->gpr[8],
            (unsigned long long)ctx->gpr[30], (unsigned long long)ctx->gpr[31]);
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}
struct Ps3CrashInstall { Ps3CrashInstall() { SetUnhandledExceptionFilter(ps3_unhandled_crash); } };
static Ps3CrashInstall ps3_crash_install;
#endif

extern "C" void rsx_vulkan_backend_flush_pipeline_cache(void);

extern "C" int ps3_host_quitting(void);     /* cellSysutil.c */
extern "C" [[noreturn]] void ps3_native_stop(void) {
    /* The player asked to leave and the game is tidying up: not a failure. This thread stays
     * here, and ps3_host_quit ends the program once no save is being written. */
    while (ps3_host_quitting()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // Fatal diagnostics cannot depend on teardown locks held by guest threads.
    if (const auto* ctx=g_active_ctx) {
        std::fprintf(stderr,"[native-context] tid=%llu cia=%08X lr=%08X sp=%08X r3..r8=%llX,%llX,%llX,%llX,%llX,%llX r30=%llX r31=%llX\n",
            (unsigned long long)ctx->thread_id,(unsigned)ctx->cia,(unsigned)ctx->lr,(unsigned)ctx->gpr[1],
            (unsigned long long)ctx->gpr[3],(unsigned long long)ctx->gpr[4],(unsigned long long)ctx->gpr[5],
            (unsigned long long)ctx->gpr[6],(unsigned long long)ctx->gpr[7],(unsigned long long)ctx->gpr[8],
            (unsigned long long)ctx->gpr[30],(unsigned long long)ctx->gpr[31]);
        std::fflush(stderr);
    }
    /* Best-effort: keep Vulkan pipeline cache across hard stops (pad EOF). */
    rsx_vulkan_backend_flush_pipeline_cache();
#ifdef _WIN32
    if (const char* hold = std::getenv("PS3RECOMP_NATIVE_STOP_HOLD_MS")) {
        const unsigned long ms = std::strtoul(hold, nullptr, 10);
        if (ms > 0 && ms <= 120000) {
            std::fprintf(stderr, "[native-stop] holding the real Vulkan window for %lu ms after strict stop\n", ms);
            std::fflush(stderr);
            Sleep((DWORD)ms);
        }
    }
    TerminateProcess(GetCurrentProcess(), 86);
#endif
    std::_Exit(86);
}
