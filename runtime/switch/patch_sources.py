"""Copies of runtime files with the few lines the Switch needs. The originals belong to the
Android runtime and are not edited; a line that is no longer there stops the build."""
from pathlib import Path

VULKAN = [
    # The table of the backend may go to a thread of its own (nx_record_thread.h).
    ("int rsx_vulkan_backend_init(u32 width, u32 height, const char* title)\n{\n", "#include \"nx_record_thread.h\"\nint rsx_vulkan_backend_init(u32 width, u32 height, const char* title)\n{\n"),
    # Slower on this GPU: the branch costs more than the bones it leaves out.
    ("if (!vk_switch_on(\"PS3RECOMP_VK_SKIP_BONES\", &on) || !at", "if (1 || !at"),
    ("    rsx_draw_engine_set_backend(&s_vk_engine_backend);\n", "    rsx_draw_engine_set_backend(nxr_backend(&s_vk_engine_backend));\n"),
    # The touch controls and the performance overlay are drawn here; Android draws them in Java.
    (".imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,\n        .imageSharingMode", ".imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,\n        .imageSharingMode"),
    ("    VkSwapchainKHR old = s_vk.swapchain;\n    VkSwapchainCreateInfoKHR sci", "    perf_overlay_vk_swapchain(NULL, 0, fmt.format, ext);\n    VkSwapchainKHR old = s_vk.swapchain;\n    VkSwapchainCreateInfoKHR sci"),
    ("    s_vk.sc_extent = ext;\n    s_vk.sc_count = n;\n", "    s_vk.sc_extent = ext;\n    s_vk.sc_count = n;\n    perf_overlay_vk_swapchain(s_vk.sc_images, n, fmt.format, ext);\n"),
    ("    vk_trophy_overlay_composite(cb, idx, fit);\n", "    vk_trophy_overlay_composite(cb, idx, fit);\n    perf_overlay_vk_record(cb, idx);\n"),
    # The surface keeps its first size; the console may have been docked since.
    ("    if (ext.width == 0xFFFFFFFFu) {\n        int w = 0, hh = 0;\n        vk_window_drawable_size", "    {\n        int w = 0, hh = 0;\n        vk_window_drawable_size"),
    # How tall the game's 1920x1080 targets are made: the height of the screen in use.
    ("static u32 vk_eng_target_max_h(void)\n{\n", "extern unsigned nx_target_height(void);\nstatic u32 vk_eng_target_max_h(void)\n{\n    if (1) return nx_target_height();\n"),
    ("static u32 vk_eng_offscreen_max_h(void)\n{\n", "static u32 vk_eng_offscreen_max_h(void)\n{\n    if (!getenv(\"RSX_VK_OFFSCREEN_RES\")) return nx_target_height();\n"),
]
# Docked or undocked during the game: every target is made again, at the new size, when next drawn to.
ENGINE = [
    ("    g.frames++;\n", """    g.frames++;
    {
        extern volatile unsigned nx_target_changes;
        static unsigned seen;
        if (seen != nx_target_changes) {
            seen = nx_target_changes;
            for (u32 i = 0; i < g.n_surfaces; i++) g.surfaces[i].w = g.surfaces[i].h = 0;
            for (u32 i = 0; i < g.n_zdepths; i++) g.zdepths[i].w = g.zdepths[i].h = 0;
        }
    }
"""),
]
# The walker of the command buffer hands whole stretches to the engine (nx_dispatch_run.h).
GCM = [
    ("        u32 w = vm_read32(ea);\n        /* Only remember offsets BELOW put", """        if (!wdiag && !legacy_state_live && !s_tail_only && !park_off) {
            extern unsigned nx_engine_walk(const unsigned char*, unsigned, unsigned, int*);
            const u32 from = s_fifo_getoff, page_end = (from | 0xFFFFFu) + 1u;
            int left = (int)budget;
            const u32 off = nx_engine_walk(vm_base + ea - from, from, put > from && put < page_end ? put : page_end, &left);
            if (off != from) {
                budget = left;
                if (from < put) s_last_ring_off = off;
                s_fifo_getoff = off;
                continue;
            }
        }
        u32 w = vm_read32(ea);
        /* Only remember offsets BELOW put"""),
]
PAD = [
    # A recording holds exactly what the game was given: one look at the controls, not two.
    ("    if (port_no == 0) {\n        /* Touch ORs into the same packet.", "    extern int nx_recording(void);\n    if (port_no == 0 && !nx_recording()) {\n        /* Touch ORs into the same packet."),
    # A line in the log for every read with a button held.
    ("    if (fresh && (digital & 0xFFFFu))\n        fprintf(stderr, \"[cellPad] packet", "    if (0)\n        fprintf(stderr, \"[cellPad] packet"),
    # Recording: into memory, saved by another thread (bench/rsx_count_backend.c).
    ("                pad_fp = fopen(rec, \"wb\");", "                pad_fp = fopen(\"/switch/sonic4-probe/game/record.tmp\", \"wb\");"),
    ("                fprintf(pad_fp, \"%u 0x%04X %u %u %u %u\\n\", flip, (unsigned)od, olx, oly, orx, ory);", "                { extern void nx_record_sample(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned); nx_record_sample(flip, od, olx, oly, orx, ory); }"),
    ("s_host_state[pad_host(0)].capabilities = CELL_PAD_CAPABILITY_PS3_CONFORMITY |",
     "s_host_state[pad_host(0)].capabilities = CELL_PAD_CAPABILITY_ACTUATOR | CELL_PAD_CAPABILITY_PS3_CONFORMITY |"),
    # SDL's driver for the console finds the controllers too, and says that they cannot vibrate.
    ("    if (!(s_host_state[pad_host(port_no)].capabilities & CELL_PAD_CAPABILITY_ACTUATOR)) {", "    if (port_no) {"),
    ("    pad_rumble_levels(param->motor[0], param->motor[1], &lo, &hi);\n",
     "    pad_rumble_levels(param->motor[0], param->motor[1], &lo, &hi);\n    { extern void nx_rumble(unsigned, unsigned); nx_rumble(lo, hi); pad_unlock(); return CELL_OK; }\n"),
]

# Loads return their value already widened: with a 32-bit result every one was followed by an
# instruction that cleared the upper half again. (Putting the loads in line instead was measured
# and is slower: more code than the instruction cache holds.)
FAST_H = [
    ('#include "ppu_recomp.h"\n', '#include "ppu_recomp.h"\n#include "nx_vmx.h"\n'),
    ("PPU_FX_HOT uint8_t  ppu_fx_ld8(uint64_t a);\nPPU_FX_HOT uint16_t ppu_fx_ld16(uint64_t a);\nPPU_FX_HOT uint32_t ppu_fx_ld32(uint64_t a);",
     "PPU_FX_HOT uint64_t ppu_fx_ld8(uint64_t a);\nPPU_FX_HOT uint64_t ppu_fx_ld16(uint64_t a);\nPPU_FX_HOT uint64_t ppu_fx_ld32(uint64_t a);"),
    ("static inline __attribute__((always_inline)) T vm_read##W##_fx(const ppu_mm_fx*, uint64_t a) { return ppu_fx_ld##W(a); } \\\n",
     "static inline __attribute__((always_inline)) uint64_t vm_read##W##_fx(const ppu_mm_fx*, uint64_t a) { const uint64_t v = ppu_fx_ld##W(a); if (v > (T)~(T)0) __builtin_unreachable(); return v; } \\\n"),
]
FAST_CPP = [
    ("PPU_FX_HOT T ppu_fx_ld##W(uint64_t a) \\\n", "PPU_FX_HOT uint64_t ppu_fx_ld##W(uint64_t a) \\\n"),
]
# spu_lanes.py drops what no routine it knows of can read. Say so if a branch ever goes elsewhere.
CHANNELS = [
    ("void spu_indirect_branch(spu_context* ctx)\n{\n#ifdef PS3_NATIVE_STRICT\n    ctx->pc &= SPU_LS_MASK;\n", """#include "nx_spu_targets.h"
void spu_indirect_branch(spu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    ctx->pc &= SPU_LS_MASK;
    if (__builtin_expect(!(nx_spu_targets[ctx->pc >> 5] >> (ctx->pc >> 2 & 7) & 1), 0)) {
        static unsigned said;
        if (__atomic_fetch_add(&said, 1, __ATOMIC_RELAXED) < 20) fprintf(stderr, "[spu-lanes] UNEXPECTED indirect branch to 0x%05X from 0x%05X\\n", ctx->pc, ctx->gpr[0]._u32[0]);
    }
"""),
]
# Change detection with nx_hash.h; the values are never stored.
ENGINE += [
    ("static u64 eng_fnv1a(const void* data, u32 n, u64 hash)\n{\n", "#include \"nx_program_memo.h\"\n#include \"nx_dispatch_run.h\"\nstatic u64 eng_fnv1a(const void* data, u32 n, u64 hash)\n{\n    if (1) return nx_hash_words(data, n, hash);\n"),
    ("    u64 hash = 1469598103934665603ull;\n    u32 i = 0;\n    for (; i + 8 <= span; i += 8) {\n", """    if (1) {
        nx_hash h = nx_hash_begin(0, 0);
        nx_hash_add(&h, src, span);
        *readable = 1;
        return nx_hash_end64(h);
    }
    u64 hash = 1469598103934665603ull;
    u32 i = 0;
    for (; i + 8 <= span; i += 8) {
"""),
    ("""    for (u32 i = 0; i + 64 <= span; i += ENG_TEXHASH_STRIDE) {
        if (span - i > ENG_TEXHASH_AHEAD)""", """    if (1) {
        nx_hash h = nx_hash_begin(1, 0);
        for (u32 i = 0; i + 64 <= span; i += ENG_TEXHASH_STRIDE) {
            if (span - i > ENG_TEXHASH_AHEAD) ENG_PREFETCH(src + i + ENG_TEXHASH_AHEAD);
            nx_hash_line(&h, src + i);
        }
        nx_hash_add(&h, src + (span > 64 ? span - 64 : 0), span > 64 ? 64 : span);
        *readable = 1;
        return nx_hash_end64(h);
    }
    for (u32 i = 0; i + 64 <= span; i += ENG_TEXHASH_STRIDE) {
        if (span - i > ENG_TEXHASH_AHEAD)"""),
]
# Runs of commands: include/nx_dispatch_run.h.
ENGINE += [
    ("void rsx_draw_engine_method_run(u32 subch, u32 method, u32 type, const u8* be_words, u32 count)\n{\n", """static void eng_run_general(u32 m, u32 arg)
{
    eng_texture_decode_invalidate(m, arg);
    rsx_dispatch_method(&g.rsx, m, arg);
}
unsigned nx_engine_walk(const unsigned char* at, unsigned off, unsigned lim, int* budget)
{
    return g.ready && !eng_prof_on() && nx_walk_on() ? nx_walk(&g.rsx, at, off, lim, budget, eng_run_general) : off;
}
void rsx_draw_engine_method_run(u32 subch, u32 method, u32 type, const u8* be_words, u32 count)
{
    if (type == 0 && g.ready && !eng_prof_on() &&
        nx_dispatch_run(&g.rsx, method & 0x1FFCu, be_words, count, eng_run_general)) return;
    if (type == 0 || (method & 0x1FFCu) - 0x1F00u < 0x80u) { s_nx_const_unknown = 1; s_nx_const_changed = ~0u; }
"""),
]
ENGINE += [
    # In place of the block copy and the runs of commands of the Android tree.
    ("    for (u32 m = rsx_draw_engine_runs() ? s_const_blocks & 0xFFFFu : 0xFFFFu; m; m &= m - 1u) {\n        const u32 b = (u32)__builtin_ctz(m);\n        memcpy(g.vp_cb + b * 512u, g.rsx.constants[b * 32u], 512u);\n    }\n", "    nx_constants_copy(g.vp_cb, &g.rsx);\n"),
    ("const char* e = getenv(\"PS3RECOMP_RSX_FIFO_RUN\"); on = !(e && *e == '0');", "on = 0;"),
    ("    eng_texture_decode_invalidate(m, arg);\n    rsx_dispatch_method(&g.rsx, m, arg);\n    if (prof)", "    if (m - 0x1F00u < 0x80u) { s_nx_const_unknown = 1; s_nx_const_changed = ~0u; }\n    eng_texture_decode_invalidate(m, arg);\n    rsx_dispatch_method(&g.rsx, m, arg);\n    if (prof)"),
    ("    g.vp_cb = (u8*)calloc(1, ENG_VP_CB_BYTES);\n", "    s_nx_const_changed = ~0u;\n    g.vp_cb = (u8*)calloc(1, ENG_VP_CB_BYTES);\n"),
]
VERTEX = [
    ("rsx_vc_key rsx_vc_hash(const void* data, size_t n, rsx_vc_key seed)\n{\n", """#include "nx_hash.h"
rsx_vc_key rsx_vc_hash(const void* data, size_t n, rsx_vc_key seed)
{
    if (1) {
        nx_hash h = nx_hash_begin(seed.lo, seed.hi);
        nx_hash_add(&h, (const uint8_t*)data, n);
        const uint64x2_t v = vreinterpretq_u64_u8(nx_hash_end(h));
        rsx_vc_key out;
        out.lo = vgetq_lane_u64(v, 0);
        out.hi = vgetq_lane_u64(v, 1);
        return out;
    }
"""),
]
FRAGMENT = [
    # The member goes before the cast: with a partial mask that was three components made four, which does not compile.
    ("cc%u.%s = (float4)(%s_%u).%s;", "cc%u.%s = (%s_%u).%s;"),
    ("cc%u.%s = (float4)(_v).%s;", "cc%u.%s = (_v).%s;"),
    ("static u64 fp_hash_bytes(const void* data, u32 size, u64 hash)\n{\n", "#include \"nx_hash.h\"\nstatic u64 fp_hash_bytes(const void* data, u32 size, u64 hash)\n{\n    if (1) return nx_hash_words(data, size, hash);\n"),
]
BOUNDS = [
    ("static u32 vb_box(const", "__attribute__((unused)) static u32 vb_box_ref(const"),
    ("int rsx_vp_bounds_outside(const rsx_vp_bounds_plan* plan, const rsx_mesh_bounds* m, const float* consts,\n", (Path(__file__).parent / "patches/vb_box.inc").read_text() + "\nint rsx_vp_bounds_outside(const rsx_vp_bounds_plan* plan, const rsx_mesh_bounds* m, const float* consts,\n"),
]

# Translated SPU code always runs with the processor truncating and flushing denormals, as the
# SPU does (SPU_FLOAT_RZ=1, set by nx_main.cpp). Compiled for both modes, every operation had a
# second, long form next to it, and the registers did not suffice.
SPU_FLOAT = [
    ("SPU__NV_INLINE int spu__nv_rz(void) { uint64_t v; __asm__(\"mrs %0, fpcr\" : \"=r\"(v)); return v == SPU_FPCR_RZFZ; }",
     "SPU__NV_INLINE int spu__nv_rz(void) { return 1; }"),
    # Not further: 1/0 is a very large number on the SPU, and times 0 it is 0. The sound code
    # relies on that in silence, about 30 times a second, so the range tests stay.
]

# Every system call of the game asks four times whether an original firmware module is loaded, each
# time through the state of the current process. None is in this game: one flag answers.
LLE = [
    ("static LleProcessState& lle_state() {", "static std::atomic<bool> nx_any_module{false};      // set before the first one is registered\nstatic LleProcessState& lle_state() {"),
    ("static int register_module(const NativeLleModule* m, bool activate) {\n", "static int register_module(const NativeLleModule* m, bool activate) {\n    nx_any_module.store(true, std::memory_order_seq_cst);\n"),
    ("extern \"C\" size_t ps3_native_lle_count(void) {\n", "extern \"C\" size_t ps3_native_lle_count(void) {\n    if (!nx_any_module.load(std::memory_order_acquire)) return 0;\n"),
    ("extern \"C\" int ps3_native_lle_library(const char* library) {\n", "extern \"C\" int ps3_native_lle_library(const char* library) {\n    if (!nx_any_module.load(std::memory_order_acquire)) return 0;\n"),
    ("extern \"C\" int ps3_native_lle_dispatch(uint32_t nid, ppu_context* ctx) {\n    require_root_process();\n", "extern \"C\" int ps3_native_lle_dispatch(uint32_t nid, ppu_context* ctx) {\n    require_root_process();\n    if (!nx_any_module.load(std::memory_order_acquire)) return 0;\n"),
    ("extern \"C\" void ps3_native_lle_crt_target(ppu_context* ctx, uint32_t target) {\n", "extern \"C\" void ps3_native_lle_crt_target(ppu_context* ctx, uint32_t target) {\n    if (!nx_any_module.load(std::memory_order_acquire)) return;\n"),
]

# Waiting by asking again and again. The sound threads run at a priority the kernel never
# interrupts: two of them asking for a lock took both cores they may use, and the thread that held
# it never ran again. See nx_spin_note() in src/nx_threads.c.
SPIN = "extern \"C\" { void nx_spin_note(void); void nx_spin_pause(void); }\n"
LOADER = [
    ("YieldProcessor();", "ALL:nx_spin_pause();"),
    ("extern \"C\" int ppu_stwcx32(uint64_t ea, uint32_t expected, uint32_t val)\n{\n", SPIN + "extern \"C\" int ppu_stwcx32(uint64_t ea, uint32_t expected, uint32_t val)\n{\n    nx_spin_note();\n"),
    ("extern \"C\" int ppu_stdcx64(uint64_t ea, uint64_t expected, uint64_t val)\n{\n", "extern \"C\" int ppu_stdcx64(uint64_t ea, uint64_t expected, uint64_t val)\n{\n    nx_spin_note();\n"),
    ("extern \"C\" void lv2_syscall(ppu_context* ctx)\n{\n", "extern \"C\" void lv2_syscall(ppu_context* ctx)\n{\n    nx_spin_note();\n"),
    ("#include \"ppu_recomp.h\"", "ALL:#include \"ppu_recomp.h\"\n" + SPIN.strip()),
]
SYSPRX = [("YieldProcessor();", "ALL:nx_spin_pause();"), ("#include \"ppu_recomp.h\"", "ALL:#include \"ppu_recomp.h\"\n" + SPIN.strip())]

VULKAN += [("static int vk_load_device_functions(void)\n", '#include "nx_vk_waits.h"\nstatic int vk_load_device_functions(void)\n')]
# A held pass that had to run after all kept its slot's rings busy, and the slot's turn
# waited for every submission, the last one included: 8 ms of GPU work with the CPU idle.
# Remember which submission ran it: wait for that one only, and while it is the one just
# made, record into the slot after instead (that one's work is older).
VULKAN += [
    ("    int      hot;                    /* run; the GPU may not be done with it     */\n",
     "    int      hot;                    /* run; the GPU may not be done with it     */\n"
     "    u64      ran;                    /* the submission that ran it               */\n"),
    ("    s_dead.hot = 1;\n", "    s_dead.hot = 1;\n    s_dead.ran = cb == s_vk.cmd ? s_ser.next : ~0ull;\n"),
    ("    const int o = (s_cur + 1) % VK_DRAW_SLOTS;\n    vk_gt_end(", "    int o = (s_cur + 1) % VK_DRAW_SLOTS;\n    vk_gt_end("),
    ("    if (s_dead.hot && s_dead.slot == o) {   /* its rings also served a later submission */\n",
     "    if (s_dead.hot && s_dead.slot == o && s_dead.ran != ~0ull) {\n"
     "        if (s_ser.done >= s_dead.ran) s_dead.hot = 0;\n"
     "        else if (s_dead.ran == s_ser.slot[s_cur] && VK_DRAW_SLOTS > 2) o = (o + 1) % VK_DRAW_SLOTS;\n"
     "        else for (int i = 0; i < VK_DRAW_SLOTS; i++)\n"
     "            if (s_slot[i].inflight && s_ser.slot[i] == s_dead.ran && vk_wait_fence(&s_slot[i].fence) == VK_SUCCESS) {\n"
     "                if (s_ser.done < s_dead.ran) s_ser.done = s_dead.ran;\n"
     "                s_dead.hot = 0;\n"
     "            }\n"
     "    }\n"
     "    if (s_dead.hot && s_dead.slot == o) {   /* its rings also served a later submission */\n"),
]
# Who asked for a wait: the lines (in the patched copy) of the last calls, printed with it.
VULKAN += [
    ("static VkResult vk_wait_fence(const VkFence* fence)\n{", "static VkResult (vk_wait_fence)(const VkFence* fence)\n{"),
    ("static void vk_ap_add(const vk_ap_job* j)\n{", "#define vk_wait_fence(f) (s_nx_line[0] = __LINE__, (vk_wait_fence)(f))\nstatic void vk_ap_add(const vk_ap_job* j)\n{"),
    ("static int vk_submit_and_wait(void)\n{", "#define vk_submit_and_wait() (s_nx_line[1] = __LINE__, (vk_submit_and_wait)())\nstatic int (vk_submit_and_wait)(void)\n{"),
    ("static void vk_slots_wait_all(void)\n{", "#define vk_slots_wait_all() (s_nx_line[1] = __LINE__, (vk_slots_wait_all)())\nstatic void (vk_slots_wait_all)(void)\n{"),
    ("static void vk_eng_flush(void);\n", "static void vk_eng_flush(void);\n#define vk_eng_flush() (s_nx_line[2] = __LINE__, (vk_eng_flush)())\n"),
    ("static void vk_eng_flush(void)\n{", "static void (vk_eng_flush)(void)\n{"),
]
# The driver zeroes new memory in the thread that asks for it: say when that shows (NX_WAIT_MS).
VULKAN += [
    ("        if (vk_create_host_buffer(&s_vcc[i], bytes,\n                                  VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) {",
     "        const u64 from = nx_vk_ticks();\n        const int failed = vk_create_host_buffer(&s_vcc[i], bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);\n        if (nx_vk_ticks() - from > nx_vk_limit()) nx_vk_waited(\"new vertex memory\", __func__, nx_vk_ticks() - from);\n        if (failed) {"),
]

ENGINE += [
    ("static void sink_end(void* user, const rsx_dispatch* r)\n{\n", """static void sink_end_body(void* user, const rsx_dispatch* r);
static void sink_end(void* user, const rsx_dispatch* r)
{
    if (!++s_nx_draws) s_nx_draws = 1;
    s_nx_draw = s_nx_draws;                     /* nx_program_memo.h */
    sink_end_body(user, r);
    s_nx_draw = 0;
}
static void sink_end_body(void* user, const rsx_dispatch* r)
{
"""),
]
# Descriptor sets used again within a batch: include/nx_vk_sets.h.
VULKAN_SETS = [
    ("VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER", "ALL:VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC"),
    ("pvkDestroyImageView(", "ALL:nx_destroy_view("),
    ("pvkDestroySampler(", "ALL:nx_destroy_sampler("),
    ('#include "nx_vk_waits.h"\n', '#include "nx_vk_waits.h"\nstatic u32 s_nx_sets_gen = 1;\nstatic u64 s_nx_sets_made;\nstatic void nx_sets_forget(void) { s_nx_sets_gen++; }\nstatic void nx_destroy_view(VkDevice d, VkImageView v, const VkAllocationCallbacks* a);\nstatic void nx_destroy_sampler(VkDevice d, VkSampler s, const VkAllocationCallbacks* a);\n'),
    ("0, 1, &s_g.set, 0, NULL);", "0, 1, &s_g.set, 2, (const uint32_t[2]){0, 0});"),
    ("static VkDescriptorSet vk_eng_write_descriptors_to(const vk_eng_pipe* P, VkDescriptorSet set,\n                                                   VkBuffer ubo, VkDeviceSize vs_off, VkDeviceSize ps_off);\n",
     "#include \"nx_vk_sets.h\"\nstatic VkDescriptorSet vk_eng_write_descriptors_to(const vk_eng_pipe* P, VkDescriptorSet set,\n                                                   VkBuffer ubo, VkDeviceSize vs_off, VkDeviceSize ps_off);\n"),
    ("    if (s_eb.sets) { pvkResetDescriptorPool(s_vk.device, s_eb.pool, 0); s_eb.sets = 0; }\n", "    nx_sets_forget();\n    if (s_eb.sets) { pvkResetDescriptorPool(s_vk.device, s_eb.pool, 0); s_eb.sets = 0; }\n"),
    ("    VkDescriptorSet set = VK_NULL_HANDLE;\n    const u32 vsb", "    VkDescriptorSet set = VK_NULL_HANDLE;\n    uint32_t dyn[2] = {0, 0};\n    const u32 vsb"),
    ("                if (pvkAllocateDescriptorSets(s_vk.device, &dai, &set) == VK_SUCCESS) {\n                    s_eb.sets++;\n",
     "                nx_set* kept = nx_sets_find(P, vsb, psb);\n                set = kept->set;\n                if (set || pvkAllocateDescriptorSets(s_vk.device, &dai, &set) == VK_SUCCESS) {\n                    if (!kept->set) s_eb.sets++;\n"),
    ("                    if (!vk_eng_write_descriptors_to(P, set, s_eb.ub.buf, uvs, ups)) { vk_draw_audit(\"descriptor\", 0, 0); return; }\n",
     "                    if (!kept->set && !vk_eng_write_descriptors_to(P, set, s_eb.ub.buf, 0, 0)) { nx_sets_forget(); vk_draw_audit(\"descriptor\", 0, 0); return; }\n                    kept->set = set;\n                    dyn[0] = (uint32_t)uvs; dyn[1] = (uint32_t)ups;\n"),
    ("                set = VK_NULL_HANDLE;\n            }\n            if (tries", "                set = VK_NULL_HANDLE;\n                nx_sets_forget();\n            }\n            if (tries"),
    ("                             0, 1, &set, 0, NULL);\n    pvkCmdBindVertexBuffers(dc", "                             0, 1, &set, 2, dyn);\n    pvkCmdBindVertexBuffers(dc"),
    ("        VK_LOG(\"draw batching: %llu draws in %llu submissions\\n\", s_eb.draws, s_eb.flushes);", "        VK_LOG(\"draw batching: %llu draws in %llu submissions, %llu descriptor sets\\n\", s_eb.draws, s_eb.flushes, (unsigned long long)s_nx_sets_made);"),
]

# The full-screen copy that is drawn later (PS3RECOMP_VK_COPY_SWAP) needs the positions of its constants.
SWAP_SETS = [
    ("    VkDescriptorSet set;\n    VkBuffer vbuf, ibuf;\n", "    VkDescriptorSet set;\n    uint32_t dyn[2];\n    VkBuffer vbuf, ibuf;\n"),
    ("s_swap.pipe = pipe; s_swap.set = set;", "s_swap.pipe = pipe; s_swap.set = set; s_swap.dyn[0] = dyn[0]; s_swap.dyn[1] = dyn[1];"),
    ("s_swap.layout, 0, 1, &s_swap.set, 0, NULL);", "s_swap.layout, 0, 1, &s_swap.set, 2, s_swap.dyn);"),
]

# The scheduler goes over its 64 places several times whenever a thread waits or goes on; the game
# has about 15 threads. The same decisions, from the places in use: tests/scheduler.sh.
SCHEDULER = [
    ("std::array<Thread,64> threads;\n", "std::array<Thread,64> threads;\nunsigned nx_top=0;         // highest place used in this session; those above are vacant\nstruct Used { Thread* begin() const { return threads.data(); } Thread* end() const { return threads.data()+nx_top; } } nx_used;\n"),
    ("    for (const auto& other:threads)\n        if ((other.state==ready", "    for (const auto& other:nx_used)\n        if ((other.state==ready"),
    ("    for (auto& t:threads) if (t.base && t.state!=exited) t.effective=*t.base;\n    for (unsigned pass=0;pass<threads.size();++pass) {",
     "    unsigned active=0; bool waiting=false;\n    for (auto& t:nx_used) {\n        if (t.base && t.state!=exited) t.effective=*t.base;\n        active+=t.state==ready || t.state==running; waiting|=t.waits_for!=0;\n    }\n    for (unsigned pass=0;waiting && pass<threads.size();++pass) {"),
    ("        for (const auto& t:threads) if (t.waits_for) {\n            auto& owner", "        for (const auto& t:nx_used) if (t.waits_for) {\n            auto& owner"),
    ("    for (unsigned i=0;i<threads.size();++i) {\n        const bool p = threads[i].state!=running || rank(threads[i])>=kMaxRunning;",
     "    for (unsigned i=0;i<nx_top;++i) {\n        const bool p = threads[i].state!=running || (active>kMaxRunning && rank(threads[i])>=kMaxRunning);"),
    ("    threads={}; sequence=0;", "    threads={}; nx_top=0; sequence=0;"),
    ("    t={}; t.state=dormant; t.base=base; update();", "    t={}; t.state=dormant; t.base=base; if (nx_top<id) nx_top=(unsigned)id; update();"),
    ("        unsigned count=0; for (const auto& other:threads) count", "        unsigned count=0; for (const auto& other:nx_used) count"),
    ("    for (const auto& other:threads) if (other.waits_for==id) stop", "    for (const auto& other:nx_used) if (other.waits_for==id) stop"),
    ("    for (auto& t:threads) if (t.wait_key==key", "    for (auto& t:nx_used) if (t.wait_key==key"),
]

# A swap gives the bound views to the other surface: the next draw asks for them again. The
# recording thread looks its views up itself (nx_record_thread.h) and does not need it.
SWAP_REPEAT = [("static void vk_swap_images(u32 s, u32 d)\n{\n", "extern int nx_views_moved;\nstatic void vk_swap_images(u32 s, u32 d)\n{\n    __atomic_store_n(&nx_views_moved, 1, __ATOMIC_RELAXED);\n")]
REPEAT_SWAP = [("static int eng_same_regs(void)\n{\n", "int nx_views_moved;      /* set by the backend's copy swap */\nstatic int eng_same_regs(void)\n{\n    if (__atomic_load_n(&nx_views_moved, __ATOMIC_RELAXED)) { __atomic_store_n(&nx_views_moved, 0, __ATOMIC_RELAXED); return 2; }\n")]

def without_native_draw(text):
    """The engine as it is without SONIC4_NATIVE_DRAW (runtime/common/native_renderer). The Switch has its own
    way around the same functions of the game (skip_repeats.py), and the patches below are made for that text."""
    out, state = [], None       # None: outside; True: lines stay; False: lines go
    for line in text.splitlines(keepends=True):
        if state is None:
            if line.startswith("#ifdef SONIC4_NATIVE_DRAW"): state = False
            else: out.append(line)
        elif line.startswith("#else"): state = True
        elif line.startswith("#endif"): state = None
        elif line.startswith("#if"): raise AssertionError("a condition inside SONIC4_NATIVE_DRAW")
        elif state: out.append(line)
    return "".join(out).replace("NR_CHANGES(g.be)", "g.be")


def patched(source, changes, folder):
    text = without_native_draw(Path(source).read_text())
    for old, new in changes:
        if changes is FRAGMENT and "(float4)" in old and old not in text: continue      # corrected in the Android tree since 1.0.0
        if new.startswith("ALL:"):
            assert old in text, f"{source}: {old!r}"
            text = text.replace(old, new[4:]); continue
        assert text.count(old) == 1, f"{source}: {text.count(old)} times: {old[:70]!r}"
        text = text.replace(old, new)
    out = folder / Path(source).name
    folder.mkdir(parents=True, exist_ok=True)
    if not out.exists() or out.read_text() != text: out.write_text(text)
    return out
