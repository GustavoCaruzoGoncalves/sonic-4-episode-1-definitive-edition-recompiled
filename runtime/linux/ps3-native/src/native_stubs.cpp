/*
 * native_stubs.cpp -- Minimal stubs for symbols the PPU runtime expects from
 * the launcher/port layer. The Windows port has native_guard.cpp and
 * native_lle.cpp with full implementations; the Linux stub build satisfies
 * the linker with weak no-ops so the launcher can compile before those
 * subsystems are ported.
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef __cplusplus
extern "C" {
#endif

/* Windows does this at the start of ps3_load_prx_modules, before any guest
 * code: PARAM.SFO sets the title id and the HDD/disc boot type. Without it
 * every title stays the placeholder BLES00000 disc boot. */
extern const char* ppu_vfs_root;
void cellGame_init_from_paramsfo(const char* sfo_path);

/* Let the boot scaffold load real system PRX modules for this title.
 * The default is empty: games whose lift includes their own system PRX
 * override this. */
__attribute__((weak))
void ps3_load_prx_modules(void)
{
    const char* root = (ppu_vfs_root && ppu_vfs_root[0]) ? ppu_vfs_root : ".";
    char path[4096];
    snprintf(path, sizeof(path), "%s/PS3_GAME/PARAM.SFO", root);
    for (char* p = path; *p; ++p) if (*p == '\\') *p = '/';
    cellGame_init_from_paramsfo(path);
}

extern "C" int sys_memory_range_backed(uint32_t, uint32_t);
extern "C" int sys_rsx_guest_range_backed(uint32_t, uint32_t);

/* A guest range is usable when the loader image, an LV2 allocation, or the
 * kernel RSX windows cover every byte. Callers that write guest output use
 * this instead of assuming the whole 4 GB map is committed. */
extern "C" int ps3_native_guest_range_backed(uint32_t address, uint32_t size)
{
    if (!size) return 0;
    const uint64_t end = (uint64_t)address + size;
    if (end > 0x100000000ull) return 0;
    return sys_memory_range_backed(address, size) ||
           sys_rsx_guest_range_backed(address, size);
}

/* PPU VM size (0 = full 32-bit mapping). */
__attribute__((weak))
uint32_t ppu_vm_size = 0;

/* PPU guard-page hook: called when the PPU touches a guard page. */
__attribute__((weak))
void ppu_guard_page(uint32_t addr)
{
    (void)addr;
}

/* PPU guest stack dump (debug). */
__attribute__((weak))
void ppu_dump_guest_stack(void)
{
}

/* PPU bCTRL ring dump (debug). */
__attribute__((weak))
void ppu_dump_bctrl_ring(void)
{
}

/* LBP breadcrumb dump (debug). */
__attribute__((weak))
void lbp_breadcrumb_dump(void)
{
}

/* Host-side call-chain logger. */
__attribute__((weak))
void ppu_log_host_chain(void)
{
}

/* Write-watch debugging state (cellFs write-watch feature). */
__attribute__((weak))
uint32_t g_ww_lo = 0, g_ww_hi = 0;
__attribute__((weak))
int      g_resv_store_active = 0;

__attribute__((weak))
void ppu_resv_break_store(uint64_t ea)
{
    (void)ea;
}

__attribute__((weak))
void ps3_ww_report_inline(uint32_t addr, uint64_t val, int width)
{
    (void)addr; (void)val; (void)width;
}

/* SPU image source address. */
__attribute__((weak))
uint32_t g_spu_image_src_ea = 0;
__attribute__((weak))
uint32_t g_spu_image_ls_start = 0;
__attribute__((weak))
uint32_t g_spu_image_span = 0;

__attribute__((weak))
uint32_t ps3_spu_image_source_ea(void)
{
    return g_spu_image_src_ea;
}

/* Profiling / backtrace helper (Windows-only in the full port). */
__attribute__((weak))
unsigned int ppu_prof_resolve_host(void* /*addr*/)
{
    return 0;
}

/* Active PPU context (thread-local in the full port). */
__attribute__((weak))
__thread void* g_active_ctx = nullptr;

/* Barrier sync watch flag. */
__attribute__((weak))
int g_barrier_sync_watch = 0;

#ifdef __cplusplus
}
#endif
