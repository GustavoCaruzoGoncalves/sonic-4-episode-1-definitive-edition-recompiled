#include "ppu_recomp.h"
#include "ps3emu/nid.h"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <bit>
#include <string>
#include <string_view>
#include <type_traits>
#include <cstring>
#include "cellSysmodule.h"
#include "cellGcmSys.h"
#include "ps3emu/guest_call.h"
#include "native_lle.h"
#include "guest_process.h"
#include "graphics_settings.h"
extern "C" ps3_guest_caller_fn g_ps3_guest_caller;
extern "C" int ps3_native_context_ready(uint32_t);
extern "C" int ps3_hle_has(uint32_t);
extern "C" const char* ps3_hle_symbol_name(uint32_t);
extern "C" [[noreturn]] void ps3_native_stop(void);
extern "C" int ps3_spu_thread_bind_queue_ready(uint32_t, uint32_t, uint32_t);
extern "C" int ps3_spu_thread_connect_event_ready(uint32_t, uint32_t, uint32_t, uint32_t);
extern "C" int sys_memory_range_backed(uint32_t, uint32_t);
extern "C" int ps3_sysprx_heap_range_backed(uint32_t, uint32_t);
extern "C" int ppu_thread_stack_range_backed(uint32_t, uint32_t);
extern "C" int ppu_callback_stack_range_backed(uint32_t, uint32_t);
extern "C" int cellAudioGuestRangeBacked(uint32_t, uint32_t);
extern "C" int sys_rsx_guest_range_backed(uint32_t, uint32_t);
extern "C" int ps3_native_rsxaudio_range_backed(uint32_t,uint32_t);
extern "C" uint32_t g_ppu_main_stack_addr, g_ppu_main_stack_size;
extern "C" void ps3_native_gpu_access(uint64_t, uint64_t);
// The HLE gate runs on every HLE call, so the literal names are hashed by the compiler.
// Same value as ps3_compute_nid(): SHA-1 of name + suffix, first four bytes little-endian.
static constexpr uint32_t nid_of(std::string_view name) {
    constexpr std::string_view suffix(PS3_NID_SUFFIX, PS3_NID_SUFFIX_LEN);
    const size_t length = name.size() + suffix.size(), total = (length + 9 + 63) / 64 * 64;
    const auto byte = [&](size_t i) -> uint32_t {
        if (i < name.size()) return (unsigned char)name[i];
        if (i < length) return (unsigned char)suffix[i - name.size()];
        if (i == length) return 0x80;
        return i < total - 8 ? 0 : (uint32_t)(((uint64_t)length * 8 >> (8 * (total - 1 - i))) & 255);
    };
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    for (size_t block = 0; block < total; block += 64) {
        uint32_t w[80] = {};
        for (size_t i = 0; i < 80; ++i)
            w[i] = i < 16 ? byte(block + 4 * i) << 24 | byte(block + 4 * i + 1) << 16 |
                            byte(block + 4 * i + 2) << 8 | byte(block + 4 * i + 3)
                          : std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (size_t i = 0; i < 80; ++i) {
            const uint32_t f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999u : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1u :
                               i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDCu : (b ^ c ^ d) + 0xCA62C1D6u;
            const uint32_t t = std::rotl(a, 5) + f + e + w[i];
            e = d; d = c; c = std::rotl(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    return h[0] >> 24 | (h[0] >> 8 & 0xFF00u) | (h[0] << 8 & 0xFF0000u) | h[0] << 24;
}
#define NID(name) (std::integral_constant<uint32_t, nid_of(name)>::value)
static bool guest_backed(uint32_t address, uint32_t size) {
    if (guest_process_current()) return guest_process_range_backed(address, size) != 0;
    const uint64_t end = (uint64_t)address + size;
    return end <= 0x100000000ull &&
        (sys_memory_range_backed(address, size) || ps3_sysprx_heap_range_backed(address, size) ||
         ppu_thread_stack_range_backed(address, size) ||
         ppu_callback_stack_range_backed(address, size) ||
         cellAudioGuestRangeBacked(address, size) ||
         sys_rsx_guest_range_backed(address, size) ||
         ps3_native_rsxaudio_range_backed(address,size) ||
         (address >= g_ppu_main_stack_addr && end <= (uint64_t)g_ppu_main_stack_addr + g_ppu_main_stack_size));
}
extern "C" int ps3_native_guest_range_backed(uint32_t address, uint32_t size) {
    ps3_native_gpu_access(address, size);
    return guest_backed(address, size);
}
static uint32_t guest_string_size(uint32_t address) {
    // shortcut: scans stop at 1 MiB, extend when a verified caller needs longer strings.
    for (uint32_t size = 0; size < 0x100000 && (uint64_t)address + size <= UINT32_MAX &&
         guest_backed(address + size, 1); ++size)
        if (!vm_read8(address + size)) return size + 1;
    return 0;
}
static int64_t guest_string_prefix(uint32_t address, uint64_t limit) {
    for (uint32_t size = 0; size < limit && size < 0x100000; ++size) {
        if ((uint64_t)address + size > UINT32_MAX || !guest_backed(address + size, 1)) return -1;
        if (!vm_read8(address + size)) return size;
    }
    return limit <= 0x100000 ? (int64_t)limit : -1;
}
static void filesystem_path(ppu_context* ctx) {
    if (ctx->gpr[3] > UINT32_MAX || !guest_string_size((u32)ctx->gpr[3])) {
        std::fprintf(stderr, "[native-blocked] invalid filesystem path pointer\n");
        std::fflush(stderr); ps3_native_stop();
    }
    const auto address = (uint32_t)ctx->gpr[3];
    std::string path;
    if (address && address <= UINT32_MAX - 1024) {
        for (unsigned i = 0; i < 1024; ++i) {
            const char value = (char)vm_read8(address + i);
            if (!value) break;
            path += value;
        }
    }
    // Relative names are rejected by the LV2 handlers before any host translation.
    if (path.size() < 1024 && (path.empty() || path[0] != '/')) return;
    bool mount = false;
    for (const char* name : {"/dev_bdvd", "/app_home", "/dev_hdd0", "/dev_hdd1", "/dev_flash2", "/dev_flash3"}) {
        std::string prefix(name);
        mount |= path == prefix || path.starts_with(prefix + '/');
    }
    bool safe = mount && path.size() < 1024 && path.find_first_of("\\:") == std::string::npos;
    for (size_t start = 0; start < path.size();) {
        auto end = path.find('/', start);
        if (end == std::string::npos) end = path.size();
        if (path.substr(start, end - start) == "..") safe = false;
        start = end + 1;
    }
    if (!safe) {
        std::fprintf(stderr, "[native-blocked] unsupported or escaping filesystem path='%s' lr=0x%08X\n", path.c_str(), (uint32_t)ctx->lr);
        std::fflush(stderr); ps3_native_stop();
    }
}
extern "C" void ps3_native_fs_path_gate(ppu_context* ctx) {
    if (guest_process_current()) {
        std::fprintf(stderr, "[native-blocked] isolated process filesystem ownership is not integrated\n");
        std::fflush(stderr); ps3_native_stop();
    }
    filesystem_path(ctx);
}
extern "C" void ps3_native_hle_gate(uint32_t nid, ppu_context* ctx) {
    if (guest_process_current()) {
        std::fprintf(stderr, "[native-blocked] isolated process HLE ownership is not integrated\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (__builtin_expect(ps3_native_lle_count() != 0, 0)) {
    if (ps3_native_lle_library("cellGcmSys")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && (!std::strncmp(symbol, "cellGcm", 7) || !std::strncmp(symbol, "_cellGcm", 8))) {
            std::fprintf(stderr, "[native-blocked] original GCM owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (ps3_native_lle_library("sys_fs")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && (!std::strncmp(symbol, "cellFs", 6) || !std::strncmp(symbol, "_cellFs", 7))) {
            std::fprintf(stderr, "[native-blocked] original sys_fs owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (ps3_native_lle_library("cellHttp") || ps3_native_lle_library("cellSsl")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && ((ps3_native_lle_library("cellHttp") &&
                      (!std::strncmp(symbol, "cellHttp", 8) || !std::strncmp(symbol, "cellHttps", 9))) ||
                      (ps3_native_lle_library("cellSsl") && !std::strncmp(symbol, "cellSsl", 7)))) {
            std::fprintf(stderr, "[native-blocked] original HTTP/SSL owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (ps3_native_lle_library("cellAtrac") || ps3_native_lle_library("cellAdec")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && ((ps3_native_lle_library("cellAtrac") && !std::strncmp(symbol, "cellAtrac", 9)) ||
                       (ps3_native_lle_library("cellAdec") && !std::strncmp(symbol, "cellAdec", 8)))) {
            std::fprintf(stderr, "[native-blocked] original ATRAC/ADEC owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (ps3_native_lle_library("sys_lv2dbg")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && !std::strncmp(symbol, "sys_dbg_", 8)) {
            std::fprintf(stderr, "[native-blocked] original LV2DBG owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (ps3_native_lle_library("sys_io")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && (!std::strncmp(symbol, "cellPad", 7) || !std::strncmp(symbol, "cellKb", 6) ||
                       !std::strncmp(symbol, "cellMouse", 9))) {
            std::fprintf(stderr, "[native-blocked] original input owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (ps3_native_lle_library("cellMusicUtility")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && !std::strncmp(symbol, "cellMusic", 9)) {
            std::fprintf(stderr, "[native-blocked] original music owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    static const struct { const char* library; const char* prefix; } clients[] = {
        {"cellSysmodule", "cellSysmodule"}, {"cellResc", "cellResc"}, {"cellUserInfo", "cellUserInfo"},
        {"cellSearchUtility", "cellSearch"}, {"cellSysutilAvc2", "cellSysutilAvc2"},
        {"cellPamf", "cellPamf"}, {"cellSail", "cellSail"},
        {"cellFiber", "cellFiber"}, {"libgem", "cellGem"}, {"cellCamera", "cellCamera"}
    };
    for (const auto& client : clients) {
        if (ps3_native_lle_library(client.library)) {
            const char* symbol = ps3_hle_symbol_name(nid);
            if (symbol && !std::strncmp(symbol, client.prefix, std::strlen(client.prefix))) {
                std::fprintf(stderr, "[native-blocked] original client owner has no prepared export library=%s nid=0x%08X\n", client.library, nid);
                std::fflush(stderr); ps3_native_stop();
            }
        }
    }
    if (ps3_native_lle_library("sceNp")) {
        const char* symbol = ps3_hle_symbol_name(nid);
        if (symbol && !std::strncmp(symbol, "sceNp", 5)) {
            std::fprintf(stderr, "[native-blocked] original NP owner has no prepared export nid=0x%08X\n", nid);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    }
    /* First: the audio threads take these locks thousands of times per second. */
    if (nid == NID("cellSyncMutexTryLock") || nid == NID("cellSyncMutexUnlock")) {
        const uint32_t ea = (uint32_t)ctx->gpr[3];
        if ((ea & 3u) || !guest_backed(ea, 4)) {
            std::fprintf(stderr, "[native-blocked] cellSync mutex ea=0x%08X\n", ea);
            std::fflush(stderr); ps3_native_stop();
        }
        return;
    }
    if (nid == NID("cellGcmGetTimeStamp") && ctx->gpr[3] < 2048) return;
    if (nid == NID("_sys_strlen") && guest_string_size((uint32_t)ctx->gpr[3])) return;
    if (nid == NID("cellGcmSetFlipMode") && ctx->gpr[3] != CELL_GCM_DISPLAY_VSYNC) {
        std::fprintf(stderr, "[native-blocked] RSX scanout sync mode needs backend timing support\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("_sys_strncmp")) {
        const u64 a = ctx->gpr[3], b = ctx->gpr[4], limit = ctx->gpr[5];
        if (a <= UINT32_MAX && b <= UINT32_MAX && limit <= 0x100000) {
            for (u64 i = 0; i < limit; ++i) {
                if (a + i > UINT32_MAX || b + i > UINT32_MAX ||
                    !guest_backed((u32)(a + i), 1) || !guest_backed((u32)(b + i), 1)) break;
                const u8 left = vm_read8((u32)(a + i)), right = vm_read8((u32)(b + i));
                if (!left || left != right || i + 1 == limit) return;
            }
            if (!limit) return;
        }
        std::fprintf(stderr, "[native-blocked] invalid or unbounded string comparison\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("sys_spu_image_import") && ctx->gpr[5] == 1) return;
    if (nid == NID("_sys_strncat")) {
        const auto dst = (uint32_t)ctx->gpr[3], src = (uint32_t)ctx->gpr[4];
        const auto prefix = guest_string_size(dst);
        const auto length = guest_string_prefix(src, ctx->gpr[5]);
        if (prefix && length >= 0 && guest_backed(dst, prefix + (uint32_t)length) && (!length ||
            (uint64_t)dst >= (uint64_t)src + length || (uint64_t)src >= (uint64_t)dst + prefix + length)) return;
        std::fprintf(stderr, "[native-blocked] invalid or overlapping bounded string append\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("_sys_strcpy") || nid == NID("_sys_strcat")) {
        const auto dst = (uint32_t)ctx->gpr[3], src = (uint32_t)ctx->gpr[4];
        const auto size = guest_string_size(src);
        const bool append = nid == NID("_sys_strcat");
        const auto prefix = append ? guest_string_size(dst) : 1u;
        const auto total = prefix ? prefix - 1 + size : 0;
        if (size && prefix && guest_backed(dst, total) && ((!append && dst == src) ||
            (uint64_t)dst >= (uint64_t)src + size || (uint64_t)src >= (uint64_t)dst + total)) return;
        std::fprintf(stderr, "[native-blocked] invalid, overlapping or unbounded string copy\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("_sys_memset") || nid == NID("_sys_memcpy")) {
        const uint64_t size = ctx->gpr[5];
        const auto dst = (uint32_t)ctx->gpr[3], src = (uint32_t)ctx->gpr[4];
        const bool copy = nid == NID("_sys_memcpy");
        const bool overlap = copy && dst != src && dst < (uint64_t)src + size && src < (uint64_t)dst + size;
        if (size > UINT32_MAX || (size && (!guest_backed(dst, (uint32_t)size) ||
            (copy && !guest_backed(src, (uint32_t)size)))) || overlap) {
            std::fprintf(stderr, "[native-blocked] invalid or overlapping bulk-memory operation\n");
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (ps3_native_lle_library("cellSpurs")) {
        for (uint32_t owned : {NID("_cellSpursAttributeInitialize"), NID("cellSpursAttributeSetNamePrefix"),
             NID("cellSpursAttributeEnableSpuPrintfIfAvailable"), NID("cellSpursAttributeSetSpuThreadGroupType")}) {
            if (nid == owned) {
                std::fprintf(stderr, "[native-blocked] original cellSpurs owner has no prepared export nid=0x%08X\n", nid);
                std::fflush(stderr); ps3_native_stop();
            }
        }
    }
    // Expand only after inspecting and testing the upstream implementation.
    if (nid == 0x886D0747u || nid == 0x40C7538Eu) return;
    static const char* audited[] = {"sys_prx_get_module_id_by_name", "sys_initialize_tls", "sys_lwmutex_create", "sys_lwmutex_lock", "sys_lwmutex_unlock", "sys_lwmutex_trylock",
                                    "sys_lwmutex_destroy",
                                    "sys_time_get_system_time", "sys_ppu_thread_get_id",
                                    "sys_process_is_stack",
                                    "sys_process_get_paramsfo",
                                    "sys_lwcond_create", "sys_lwcond_destroy", "sys_lwcond_signal", "sys_lwcond_signal_all", "sys_lwcond_wait",
                                    "_sys_heap_create_heap", "_sys_heap_memalign", "_sys_memset", "_sys_memcpy", "_sys_malloc",
                                    "_sys_spu_printf_attach_group", "_sys_spu_printf_detach_group",
                                    "_sys_spu_printf_attach_thread", "_sys_spu_printf_detach_thread",
                                    "_sys_spu_printf_initialize", "_sys_spu_printf_finalize",
                                    "_sys_process_atexitspawn", "_sys_process_at_Exitspawn",
                                    "cellSysmoduleLoadModule", "cellSysmoduleIsLoaded", "cellSysmoduleInitialize",
                                    "cellSysmoduleUnloadModule", "cellGcmBindZcull", "_cellGcmSetFlipCommand",
                                    "_cellSpursAttributeInitialize", "cellSpursAttributeSetNamePrefix",
                                    "cellSpursAttributeEnableSpuPrintfIfAvailable",
                                    "cellSpursAttributeSetSpuThreadGroupType",
                                    "cellSysutilRegisterCallback", "cellSysutilUnregisterCallback", "cellSysutilCheckCallback",
                                    "cellSysutilEnableBgmPlaybackEx", "cellSysutilDisableBgmPlaybackEx", "cellSysutilSetBgmPlaybackExtraParam",
                                    "cellSysutilGetBgmPlaybackStatus",
                                    "sceNpDrmIsAvailable2",
                                    "sceNpDrmVerifyUpgradeLicense2", "sceNpDrmExecuteGamePurchase",   // the trial editions
                                    "cellSysutilGetSystemParamInt",
                                    "cellRtcGetCurrentTick", "cellRtcGetCurrentClockLocalTime", "cellRtcGetDayOfWeek",
                                    "cellPadInit", "cellPadEnd",
                                    "cellPadGetInfo2",
                                    "cellPadSetPortSetting",
                                    "cellPadGetData",
                                    "cellPadSetActDirect",
                                    "sceNpInit", "sceNpTerm", "sceNpManagerGetStatus",
                                    "sceNpTrophyInit", "sceNpTrophyTerm",
                                    "sceNpTrophyCreateContext", "sceNpTrophyCreateHandle", "sceNpTrophyGetRequiredDiskSpace",
                                    "sceNpTrophyRegisterContext",
                                    "sceNpTrophyGetTrophyInfo", "sceNpTrophyUnlockTrophy",
                                    "sceNpTrophyGetTrophyUnlockState", "sceNpTrophyGetGameInfo",
                                    "sceNpTrophyGetGameProgress",
                                    // The Leaderboards menu; without the ranking service each request ends with "no server".
                                    "sceNpManagerGetContentRatingFlag", "sceNpManagerGetNpId",
                                    "sceNpUtilCmpNpId", "sceNpBasicGetFriendListEntryCount",
                                    "sceNpBasicGetFriendListEntry", "sceNpScoreInit",
                                    "sceNpScoreTerm", "sceNpScoreCreateTitleCtx",
                                    "sceNpScoreDestroyTitleCtx", "sceNpScoreCreateTransactionCtx",
                                    "sceNpScoreDestroyTransactionCtx", "sceNpScoreAbortTransaction",
                                    "sceNpScorePollAsync", "sceNpScoreRecordScoreAsync",
                                    "sceNpScoreGetRankingByRangeAsync", "sceNpScoreGetRankingByNpIdAsync",
                                    "cellSyncMutexInitialize",
                                    "cellAudioOutGetConfiguration", "cellAudioSetNotifyEventQueue", "cellAudioGetPortBlockTag", "cellAudioOutGetState",
                                    "cellAudioPortOpen", "cellAudioGetPortConfig",
                                    "cellAudioPortStart", "cellAudioPortStop", "cellAudioPortClose",
                                    "cellGameBootCheck", "cellGameContentPermit", "cellGameDataCheck",
                                    "cellSaveDataAutoLoad2",
                                    "cellSaveDataAutoSave2",
                                    "cellMsgDialogOpen2",
                                    "cellRescSetWaitFlip",
                                    "cellGameCreateGameData",
                                    "cellGameSetParamString",
                                    "cellGameGetParamString",
                                    "sys_mmapper_allocate_memory", "sys_mmapper_map_memory",
                                    "sys_ppu_thread_create", "sys_ppu_thread_exit", "sys_ppu_thread_once",
                                    "sys_ppu_thread_register_atexit", "sys_ppu_thread_unregister_atexit",
                                    "_cellGcmInitBody",
                                    "cellGcmGetConfiguration", "cellGcmGetControlRegister", "cellGcmGetLabelAddress", "cellGcmAddressToOffset",
                                    "cellGcmInitDefaultFifoMode",
                                    "cellGcmGetDefaultCommandWordSize",
                                    "cellGcmGetDefaultSegmentWordSize",
                                    "cellGcmSetDefaultFifoSize",
                                    "cellGcmSetVBlankFrequency",
                                    "cellRescInit",
                                    "cellRescVideoOutResolutionId2RescBufferMode",
                                    "cellGameGetParamInt",
                                    "cellGcmMapMainMemory",
                                    "cellGcmSetTileInfo", "cellGcmBindTile", "cellGcmUnbindTile", "cellGcmSetDisplayBuffer", "cellGcmSetPrepareFlip", "cellGcmSetFlipImmediate",
                                    "cellVideoOutGetNumberOfDevice", "cellVideoOutGetState", "cellVideoOutGetResolution",
                                    "cellVideoOutGetDeviceInfo",
                                    "cellAudioOutGetSoundAvailability",
                                    "cellAudioOutConfigure",
                                    "cellAudioInit",
                                    "cellNetCtlInit", "cellNetCtlTerm", "cellNetCtlGetState", "cellNetCtlGetInfo",
                                    "cellNetCtlGetNatInfo", "cellNetCtlAddHandler", "cellNetCtlDelHandler",
                                    "cellNetCtlNetStartDialogLoadAsync", "cellNetCtlNetStartDialogAbortAsync",
                                    "cellNetCtlNetStartDialogUnloadAsync",
                                    "cellSyncMutexTryLock", "cellSyncMutexUnlock",
                                    "cellGcmGetTiledPitchSize", "cellGcmSetFlipMode", "cellGcmSetVBlankHandler",
                                    "cellGcmSetDebugOutputLevel",
                                    "cellGcmResetFlipStatus", "cellGcmGetFlipStatus",
                                    "cellGcmSetFlipHandler", "cellGcmSetUserHandler", "cellGcmSetGraphicsHandler",
                                    "cellVideoOutGetResolutionAvailability", "cellVideoOutConfigure", "cellVideoOutGetConfiguration",
                                    "cellFsOpen", "cellFsRead", "cellFsWrite", "cellFsClose", "cellFsStat", "cellFsFstat", "cellFsFsync", "cellFsLseek"};
    if (nid == NID("cellSysmoduleLoadModule") || nid == NID("cellSysmoduleIsLoaded")) {
        bool ready = false;
        if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_FS) {
            ready = true;
            for (const char* name : {"cellFsOpen", "cellFsRead", "cellFsWrite", "cellFsClose", "cellFsStat", "cellFsFstat", "cellFsLseek"})
                ready &= ps3_native_context_ready(ps3_compute_nid(name)) != 0;
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_SPURS) {
            // Activation exposes audited attribute handlers; execution APIs remain gated separately.
            ready = ps3_native_lle_library("cellSpurs") ?
                    ps3_native_lle_owns(NID("cellSpursInitializeWithAttribute")) :
                    ps3_native_context_ready(NID("_cellSpursAttributeInitialize")) &&
                    ps3_native_context_ready(NID("cellSpursAttributeSetNamePrefix"));
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_SYSUTIL) {
            ready = ps3_native_context_ready(NID("cellSysutilRegisterCallback")) &&
                    ps3_native_context_ready(NID("cellSysutilCheckCallback"));
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_RTC) {
            ready = ps3_native_context_ready(NID("cellRtcGetCurrentTick"));
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_HTTP || (uint16_t)ctx->gpr[3] == CELL_SYSMODULE_HTTP_UTIL) {
            ready = ps3_native_lle_library("cellHttp") && ps3_native_lle_library("cellHttpUtil");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_SSL) {
            ready = ps3_native_lle_library("cellSsl");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_HTTPS) {
            ready = ps3_native_lle_library("cellHttp") && ps3_native_lle_library("cellHttpUtil") && ps3_native_lle_library("cellSsl");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_ATRAC3PLUS) {
            ready = ps3_native_lle_library("cellAtrac") && ps3_native_lle_library("cellAdec") &&
                    ps3_native_lle_library("cellAtrac3dec") && ps3_native_lle_library("cellAtracXdec");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_ADEC_AL) {
            ready = ps3_native_lle_library("cellAdec");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_ADEC_AT3 || (uint16_t)ctx->gpr[3] == CELL_SYSMODULE_ADEC_ATX) {
            ready = ps3_native_lle_library("cellAdec") && ps3_native_lle_library(
                (uint16_t)ctx->gpr[3] == CELL_SYSMODULE_ADEC_AT3 ? "cellAtrac3dec" : "cellAtracXdec");
        } else if (const char* library = ps3_native_sysmodule_library((u16)ctx->gpr[3]); library && ps3_native_lle_library(library)) {
            ready = ps3_native_lle_library(library);
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_LV2DBG) {
            ready = ps3_native_lle_library("sys_lv2dbg");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_VDEC_MPEG2) {
            ready = ps3_native_lle_library("libvdec") && ps3_native_lle_library("libsmvd2");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_VDEC_AL) {
            ready = ps3_native_lle_library("libvdec");
        } else if ((uint16_t)ctx->gpr[3] == CELL_SYSMODULE_NET && ps3_native_lle_library("sys_net")) {
            ready = ps3_native_lle_owns(NID("sys_net_initialize_network_ex"));
        } else {
            // Loading a statically linked provider records availability only. Every API call
            // still passes the separate execution allowlist below, including unsupported stubs.
            static const struct { uint16_t id; const char* symbol; } providers[] = {
                {CELL_SYSMODULE_GCM_SYS, "cellGcmGetConfiguration"},
                {CELL_SYSMODULE_RESC, "cellRescInit"},
                {CELL_SYSMODULE_AUDIO, "cellAudioInit"},
                {CELL_SYSMODULE_NET, "sys_net_initialize_network_ex"},
                {CELL_SYSMODULE_NETCTL, "cellNetCtlInit"},
                {CELL_SYSMODULE_IO, "cellPadInit"},
                {CELL_SYSMODULE_PNGDEC, "cellPngDecCreate"},
                {CELL_SYSMODULE_SYSUTIL_GAME, "cellGameBootCheck"},
                {CELL_SYSMODULE_SYSUTIL_NP, "sceNpInit"},
                {CELL_SYSMODULE_SYSUTIL_NP_TROPHY, "sceNpTrophyInit"},
                {CELL_SYSMODULE_MIC, "cellMicInit"},
                {CELL_SYSMODULE_AVCONF_EXT, "cellAudioOutGetDeviceInfo"},
                {CELL_SYSMODULE_OVIS, "cellOvisGetOverlayTableSize"},
                {CELL_SYSMODULE_SYNC, "cellSyncMutexInitialize"},
                {CELL_SYSMODULE_SYSUTIL_SAVEDATA, "cellSaveDataAutoLoad2"},
            };
            for (const auto& provider : providers)
                if ((uint16_t)ctx->gpr[3] == provider.id) ready = ps3_hle_has(ps3_compute_nid(provider.symbol)) != 0;
        }
        if (!ready) {
            std::fprintf(stderr, "[native-blocked] HLE module provider not ready id=0x%llX\n", (unsigned long long)ctx->gpr[3]);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sys_ppu_thread_create") && (ctx->gpr[8] & ~1ull)) {
        std::fprintf(stderr, "[native-blocked] unsupported PPU thread creation flags\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("cellGcmSetTileInfo") && (uint8_t)ctx->gpr[8] != 0 &&
        ((uint8_t)ctx->gpr[8] < 7 || (uint8_t)ctx->gpr[8] > 12)) {
        std::fprintf(stderr, "[native-blocked] invalid RSX tile compression enum\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("cellAudioGetPortBlockTag") &&
        (ctx->gpr[3] != 0 || ctx->gpr[4] > UINT32_MAX || ctx->gpr[5] > UINT32_MAX ||
         !guest_backed((uint32_t)ctx->gpr[5], 8))) {
        std::fprintf(stderr, "[native-blocked] audio block tag request or output buffer is unsupported\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("cellAudioOutGetState") &&
        (ctx->gpr[3] != 0 || ctx->gpr[4] != 0 || ctx->gpr[5] > UINT32_MAX ||
         !guest_backed((uint32_t)ctx->gpr[5], 16))) {
        std::fprintf(stderr, "[native-blocked] audio output state request or buffer is unsupported\
");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("cellVideoOutGetResolution") && ctx->gpr[3] != (gfx_video_1080() ? 1u : 2u)) {
        std::fprintf(stderr, "[native-blocked] unaudited video resolution id=%llu\n", (unsigned long long)ctx->gpr[3]);
        std::fflush(stderr); ps3_native_stop();
    }
    const u32 game_string_id = (u32)ctx->gpr[3];
    if (nid == NID("cellGameGetParamString") &&
        (!((game_string_id <= 21) || game_string_id == 100) ||
         ctx->gpr[4] > UINT32_MAX - (u32)ctx->gpr[5])) {
        std::fprintf(stderr, "[native-blocked] unaudited game string id or overflowing guest output\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("cellRtcGetCurrentTick") && ctx->gpr[3] > UINT32_MAX - 7u) {
        std::fprintf(stderr, "[native-blocked] RTC tick output crosses guest address space\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("cellSysutilCheckCallback") && !g_ps3_guest_caller) {
        std::fprintf(stderr, "[native-blocked] sysutil callback dispatcher is not installed\n");
        std::fflush(stderr); ps3_native_stop();
    }
    if (nid == NID("sceNpTrophyRegisterContext")) {
        const uint32_t callback = (uint32_t)ctx->gpr[5];
        if ((callback && ((callback & 3u) || callback > UINT32_MAX - 7u || !guest_backed(callback, 8))) ||
            !g_ps3_guest_caller) {
            std::fprintf(stderr, "[native-blocked] trophy register callback=0x%08X caller=%d\n",
                         callback, g_ps3_guest_caller ? 1 : 0);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpTrophyGetRequiredDiskSpace")) {
        const uint32_t out = (uint32_t)ctx->gpr[5];
        if ((out & 7u) || out > UINT32_MAX - 7u || !guest_backed(out, 8) || ctx->gpr[6] || ctx->gpr[7]) {
            std::fprintf(stderr, "[native-blocked] trophy disk space out=0x%08X options=0x%llX\n",
                         out, (unsigned long long)ctx->gpr[6]);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpTrophyCreateContext") || nid == NID("sceNpTrophyCreateHandle")) {
        const uint32_t out = (uint32_t)ctx->gpr[3];
        const int context = nid == NID("sceNpTrophyCreateContext");
        const uint32_t comm = context ? (uint32_t)ctx->gpr[4] : 0;
        const uint32_t sign = context ? (uint32_t)ctx->gpr[5] : 0;
        if ((out & 3u) || !guest_backed(out, 4) ||
            (context && (!comm || (comm & 3u) || !guest_backed(comm, 16) ||
                         (sign && !guest_backed(sign, 160)) || ctx->gpr[6] || ctx->gpr[7]))) {
            std::fprintf(stderr, "[native-blocked] trophy %s out=0x%08X comm=0x%08X sign=0x%08X\n",
                         context ? "context" : "handle", out, comm, sign);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpTrophyGetTrophyInfo")) {
        /* details/data may be null; when present they must be guest-backed. */
        const uint32_t details = (uint32_t)ctx->gpr[6];
        const uint32_t data = (uint32_t)ctx->gpr[7];
        if (ctx->gpr[5] > UINT32_MAX ||
            (details && ((details & 3u) || !guest_backed(details, 396))) ||
            (data && ((data & 3u) || !guest_backed(data, 16)))) {
            std::fprintf(stderr, "[native-blocked] trophy info id=%llu details=0x%08X data=0x%08X\n",
                         (unsigned long long)ctx->gpr[5], details, data);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpTrophyUnlockTrophy")) {
        const uint32_t platinum = (uint32_t)ctx->gpr[6];
        if (ctx->gpr[5] > UINT32_MAX ||
            (platinum && ((platinum & 3u) || !guest_backed(platinum, 4)))) {
            std::fprintf(stderr, "[native-blocked] trophy unlock id=%llu platinum=0x%08X\n",
                         (unsigned long long)ctx->gpr[5], platinum);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpTrophyGetTrophyUnlockState")) {
        const uint32_t flags = (uint32_t)ctx->gpr[5];
        const uint32_t count = (uint32_t)ctx->gpr[6];
        if ((flags & 3u) || !guest_backed(flags, 16) ||
            (count & 3u) || !guest_backed(count, 4)) {
            std::fprintf(stderr, "[native-blocked] trophy unlock state flags=0x%08X count=0x%08X\n",
                         flags, count);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpTrophyGetGameInfo")) {
        const uint32_t details = (uint32_t)ctx->gpr[5];
        const uint32_t data = (uint32_t)ctx->gpr[6];
        if ((details && ((details & 3u) || !guest_backed(details, 1172))) ||
            (data && ((data & 3u) || !guest_backed(data, 20)))) {
            std::fprintf(stderr, "[native-blocked] trophy game info details=0x%08X data=0x%08X\n",
                         details, data);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpTrophyGetGameProgress")) {
        const uint32_t percentage = (uint32_t)ctx->gpr[5];
        if ((percentage & 3u) || !guest_backed(percentage, 4)) {
            std::fprintf(stderr, "[native-blocked] trophy progress percentage=0x%08X\n", percentage);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpDrmVerifyUpgradeLicense2")) {
        const uint32_t id = (uint32_t)ctx->gpr[3];
        if (!id || id > UINT32_MAX - 0x30u || !guest_backed(id, 0x30)) {
            std::fprintf(stderr, "[native-blocked] sceNpDrmVerifyUpgradeLicense2 id=0x%08X\n", id);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("sceNpDrmIsAvailable2")) {
        const uint32_t key = (uint32_t)ctx->gpr[3];
        const uint32_t path = (uint32_t)ctx->gpr[4];
        if ((key && ((key & 15u) || !guest_backed(key, 16))) ||
            !path || path > UINT32_MAX - 0x104u || !guest_backed(path, 0x105)) {
            std::fprintf(stderr, "[native-blocked] sceNpDrmIsAvailable2 key=0x%08X path=0x%08X\n", key, path);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("cellSaveDataAutoLoad2") || nid == NID("cellSaveDataAutoSave2")) {
        /* version, dirName, errDialog, setBuf, funcStat OPD, funcFile OPD,
         * container, userdata. Sonic's save call is version 0, errDialog 1,
         * setBuf at r1+0x70 (fileListMax 16, bufSize 0x380), container -1. */
        const uint32_t dir = (uint32_t)ctx->gpr[4];
        const uint32_t set = (uint32_t)ctx->gpr[6];
        const uint32_t stat = (uint32_t)ctx->gpr[7];
        const uint32_t file = (uint32_t)ctx->gpr[8];
        const uint32_t dir_len = guest_string_size(dir);
        const bool set_ok = !(set & 3u) && guest_backed(set, 40);
        const uint32_t list_max = set_ok ? vm_read32(set + 4) : 0xffffffffu;
        const uint32_t buf_size = set_ok ? vm_read32(set + 32) : 0;
        const uint32_t buf = set_ok ? vm_read32(set + 36) : 0;
        const bool callbacks = stat && !(stat & 3u) && guest_backed(stat, 8) &&
                               file && !(file & 3u) && guest_backed(file, 8);
        bool plain = dir_len >= 2 && dir_len <= 32;
        for (uint32_t i = 0; plain && i + 1 < dir_len; ++i) {
            const uint8_t c = vm_read8(dir + i);
            if (c < 0x20 || c == '/' || c == '\\' || c == ':') plain = false;
            if (c == '.' && i + 2 < dir_len && vm_read8(dir + i + 1) == '.') plain = false;
        }
        if (ctx->gpr[3] > UINT32_MAX || ctx->gpr[5] > 2u || !plain ||
            !set_ok || list_max > 2048 ||
            (buf_size && ((buf & 3u) || buf_size > 0x1000000u || !guest_backed(buf, buf_size))) ||
            !callbacks) {
            std::fprintf(stderr, "[native-blocked] cellSaveData %s dir=0x%08X set=0x%08X stat=0x%08X file=0x%08X\n",
                         nid == NID("cellSaveDataAutoSave2") ? "AutoSave2" : "AutoLoad2",
                         dir, set, stat, file);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("cellMsgDialogOpen2")) {
        /* type, message, callback OPD, userdata, extParam. The observed call is
         * a Yes/No dialog (0x91): normal sound, cancel disabled. */
        const uint32_t type = (uint32_t)ctx->gpr[3];
        const uint32_t msg = (uint32_t)ctx->gpr[4];
        const uint32_t cb = (uint32_t)ctx->gpr[5];
        const uint32_t user = (uint32_t)ctx->gpr[6];
        const uint32_t ext = (uint32_t)ctx->gpr[7];
        const uint32_t msg_len = guest_string_size(msg);
        const uint32_t known = 0x000033B7u;
        if (ctx->gpr[3] > UINT32_MAX || (type & ~known) || msg_len < 2 || msg_len > 1024 ||
            !cb || (cb & 3u) || !guest_backed(cb, 8) ||
            (user && ((user & 3u) || !guest_backed(user, 4))) ||
            (ext && ((ext & 3u) || !guest_backed(ext, 4)))) {
            std::fprintf(stderr, "[native-blocked] cellMsgDialogOpen2 type=0x%08X msg=0x%08X cb=0x%08X user=0x%08X\n",
                         type, msg, cb, user);
            std::fflush(stderr); ps3_native_stop();
        }
    }
    if (nid == NID("cellFsOpen")) {
        filesystem_path(ctx);
    }
    if (nid == NID("cellFsStat")) filesystem_path(ctx);
    static std::atomic<unsigned> calls{0};
    /* Open addressing by NID: every import call of the game ends up here. */
    struct audited_entry { uint32_t nid; const char* name; };
    constexpr size_t audited_slots = 2048;
    static_assert(std::size(audited) * 2 <= audited_slots);
    static const auto audited_table = [] {
        std::array<audited_entry, audited_slots> table{};
        for (const char* name : audited) {
            const uint32_t id = ps3_compute_nid(name);
            if (id != nid_of(name)) {
                std::fprintf(stderr, "[native-blocked] NID hash mismatch for %s\n", name);
                std::fflush(stderr); ps3_native_stop();
            }
            size_t i = id % audited_slots;
            while (table[i].name && table[i].nid != id) i = (i + 1) % audited_slots;
            if (!table[i].name) table[i] = {id, name};
        }
        return table;
    }();
    for (size_t i = nid % audited_slots; audited_table[i].name; i = (i + 1) % audited_slots) {
        if (audited_table[i].nid == nid) {
            if (calls.load(std::memory_order_relaxed) < 100 && calls.fetch_add(1) < 100)
                std::fprintf(stderr, "[native-hle] %s lr=0x%08X\n", audited_table[i].name, (uint32_t)ctx->lr);
            return;
        }
    }
    std::fprintf(stderr, "[native-blocked] HLE requires audit nid=0x%08X cia=0x%08X lr=0x%08X r3=0x%llX\n",
                 nid, (uint32_t)ctx->cia, (uint32_t)ctx->lr, (unsigned long long)ctx->gpr[3]);
    std::fflush(stderr);
    ps3_native_stop();
}
extern "C" void ps3_native_syscall_gate(ppu_context* ctx) {
    if (guest_process_current()) {
        std::fprintf(stderr, "[native-blocked] isolated process LV2/SPU/RSX ownership is not integrated\n");
        std::fflush(stderr); ps3_native_stop();
    }
    const auto number = ctx->gpr[11];
    if (number == 1 || number == 462) return;
    // Retail 4.93 0x1A3A0 ignores r4 only when the parent payload size is zero.
    if (number == 22 && !ctx->gpr[5]) return;
    if (number == 25 || number == 47 || number == 52 || number == 53) return;
    // sys_ppu_thread_detach: upstream validates the tid and serializes slot
    // teardown against the host thread's exit epilogue.
    if (number == 45) return;
    if (number == 30) return;
    // sys_timer_create writes one guest u32 timer ID through r3.
    if (number == 70 && ctx->gpr[3] <= UINT32_MAX &&
        guest_backed((uint32_t)ctx->gpr[3], 4)) return;
    // sys_timer_connect_event_queue validates both IDs and the active timer.
    if (number == 75) return;
    // Observed DRAW_THREAD nonblocking event poll: one record and a backed count.
    if (number == 131 && ctx->gpr[5] == 1 &&
        (uint32_t)ctx->gpr[4] <= UINT32_MAX - 31u && guest_backed((uint32_t)ctx->gpr[4], 32) &&
        (uint32_t)ctx->gpr[6] <= UINT32_MAX - 3u && guest_backed((uint32_t)ctx->gpr[6], 4)) return;
    // sys_timer_stop validates the timer ID and joins its worker with a bound.
    if (number == 74) return;
    // Observed game timer: ID 1, immediate base, 60 Hz period.
    if (number == 73 && ctx->gpr[3] == 1 && ctx->gpr[4] == 0 &&
        (ctx->gpr[5] == 0x411A || ctx->gpr[5] == 0x411B)) return;
    if (number == 465 || (number >= 480 && number <= 484) || number == 486 || number == 497) return;
    if (number == 988) return;
    if (number == 956) return;
    if (number == 871) return;
    if (number == 516 || number == 517) return;
    if (number >= 518 && number <= 522) return;
    if (number == 510 || number == 512 || number == 514) return;
    if (number == 621) return;
    if (number == 380 || number == 382) return;
    if (number == 530 || number == 531 || number == 532 || number == 535 || number == 540 || number == 563) return;
    if (number == 324 || number == 325 || number == 343 || number == 350) return;
    if (number == 331 || number == 334 || number == 337 || number == 339) return;
    if (number == 817) return;
    if (number == 837) return;
    if (number == 675 || number == 668 || number == 670 || number == 672 || number == 674 || number == 677) return;
    // Reservation capability is classified by the upstream LV2 address/rights contract.
    if (number == 14) return;
    if (number == 90 && guest_backed((uint32_t)ctx->gpr[3], 4) &&
        guest_backed((uint32_t)ctx->gpr[4], 32) &&
        vm_read32((uint32_t)ctx->gpr[4] + 4) == 0x200) return;
    if (number >= 91 && number <= 94) return;
    if ((number >= 95 && number <= 99) || number == 117) return;
    if (number >= 100 && number <= 104) return;
    if (number == 105 || number == 106 || number == 108 || number == 109) return;
    if (number == 107 && !ctx->gpr[4]) return;
    if (number == 111 || number == 112 || number == 116) return;
    if ((number >= 120 && number <= 125) || number == 127 || number == 148) return;
    if (number == 403) return;
    if (number == 801 || number == 802 || (number >= 804 && number <= 809) || number == 818) return;
    if (number == 130 || number == 133) return;
    if (number == 138) return;
    if (number == 251) return;
    if (number == 185) return;
    if (number == 173) return;
    if (number == 248) return;
    if (number == 82) return;
    if (number >=650 && number<=658) return;
    if (number == 579) return;
    if (number == 178 && guest_backed((u32)ctx->gpr[4], 4) && guest_backed((u32)ctx->gpr[5], 4)) return;
    if (number == 186 && (ctx->gpr[4] == 1 || ctx->gpr[4] == 2 || ctx->gpr[4] == 4)) return;
    if (number == 170 && guest_backed((uint32_t)ctx->gpr[6], 12) &&
        (vm_read32((uint32_t)ctx->gpr[6] + 8) == 0x18 || vm_read32((uint32_t)ctx->gpr[6] + 8) == 0x20A ||
         vm_read32((uint32_t)ctx->gpr[6] + 8) == 0)) return;
    if (number == 172 && guest_backed((uint32_t)ctx->gpr[7], 12) &&
        (vm_read32((uint32_t)ctx->gpr[7] + 8) & ~2u) == 0 && guest_backed((uint32_t)ctx->gpr[6], 16) &&
        vm_read32((uint32_t)ctx->gpr[6]) == 0) return;
    if (number == 128 && guest_backed((uint32_t)ctx->gpr[3], 4) &&
        guest_backed((uint32_t)ctx->gpr[4], 16)) return;
    if (number == 134 && guest_backed((uint32_t)ctx->gpr[3], 4) &&
        ctx->gpr[3] <= UINT32_MAX) return;
    if (number == 140) return;
    if (number == 129 || number == 135 || number == 137) return;
    if (number == 136) return;
    if (number == 332 && ctx->gpr[6] <= UINT32_MAX && guest_backed((uint32_t)ctx->gpr[6], 4)) return;
    if (number == 330) {
        const auto flags = ctx->gpr[4];
        const auto page = flags & ~0xFull;
        if ((flags & 0xF) == 0 || (flags & 0xF) == 0xF)
            if (page == 0 || page == 0x200 || page == 0x400) return;
    }
    // Host clocks and allocator operations have state/result regressions.
    if (number == 42 || number == 44 || number == 48 || number == 49 || number == 141 || number == 144 || number == 145 || number == 147 || number == 169 || number == 348 || number == 349 || number == 352) return;
    // Observed nonblocking event polls: one record and a backed count.
    if (number == 193 && ps3_spu_thread_bind_queue_ready((uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[4], (uint32_t)ctx->gpr[5])) return;
    if (number == 191 && ps3_spu_thread_connect_event_ready((uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[4], (uint32_t)ctx->gpr[5], (uint32_t)ctx->gpr[6])) return;
    if (number == 170 && guest_backed((u32)ctx->gpr[6], 12))
        std::fprintf(stderr, "[native-blocked] SPU group type=0x%X name_bytes=%u\n",
                     vm_read32((u32)ctx->gpr[6] + 8), vm_read32((u32)ctx->gpr[6]));
    std::fprintf(stderr, "[native-blocked] LV2 requires audit syscall=%llu lr=0x%08X args=%llX,%llX,%llX,%llX\n",
                 (unsigned long long)number, (uint32_t)ctx->lr, (unsigned long long)ctx->gpr[3],
                 (unsigned long long)ctx->gpr[4], (unsigned long long)ctx->gpr[5], (unsigned long long)ctx->gpr[6]);
    std::fflush(stderr);
    ps3_native_stop();
}
