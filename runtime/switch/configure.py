#!/usr/bin/env python3
"""Write build.ninja for the Switch target.

The runtime sources are the Android ones, unchanged: __ANDROID__ selects the paths tuned
for a small AArch64 processor, and include/ and src/ stand in for bionic. GCC compiles
everything except the lifted PPU code, whose slow paths need Clang's preserve_all.
"""
import hashlib, argparse, json, subprocess, sys
from pathlib import Path

p = argparse.ArgumentParser()
for a in ("tree", "common", "ppu", "spu", "dkp", "clang", "out"):
    p.add_argument("--" + a, required=True, type=Path)
p.add_argument("--profile", type=Path)
p.add_argument("--nvk", type=Path, help="folder with libvulkan.a: also build sonic4-game.nro")
p.add_argument("--aot", default="-Os", help="optimization flags of the lifted PPU code")
p.add_argument("--cflags", default="", help="more flags for what Clang compiles, except the lifted PPU code")
p.add_argument("--no-order", action="store_true", help="leave the hot functions where they fall")
p.add_argument("--quiet", type=int, default=2, help="diagnostics nobody can switch on here become constants (quiet.py): 0 none, 1 SPU, 2 also PPU calls and the command stream")
p.add_argument("--vmx-simd", type=int, default=1, help="1: vector add, subtract, maximum and minimum four lanes at a time (patches/vmx-simd.patch), the same bits")
p.add_argument("--spu-rest", type=int, default=1, help="1: the sound program passes over silent voices (spu_rest.py). SPU_REST=0 turns it off in the game, 2 checks")
p.add_argument("--spu-regions", type=int, default=0, help="1: the sound program's routines a second time, with the processor's own arithmetic (spu_regions/); NX_SPR=1 uses them in the game")
p.add_argument("--whole-quads", type=int, default=1, help="1: guest quadwords move in one piece (vector_leaves.whole)")
p.add_argument("--vector-leaves", type=int, default=1, help="1: vector_leaves.py")
p.add_argument("--mixer-bench", type=int, default=0, help="experiment: vector_leaves.bench")
p.add_argument("--evict-batches", type=int, default=1, help="1: a full vertex cache drops 64 old entries at a time, not all (patches/vertex-cache-batches.patch)")
p.add_argument("--vertex-chunk", type=int, default=8, help="megabytes the vertex cache grows by (32 in the engine)")
p.add_argument("--set-reuse", type=int, default=1, help="0: a new descriptor set for every draw (patch_sources.VULKAN_SETS)")
p.add_argument("--native-pass", type=Path, default=Path(__file__).resolve().parent / "ppu_hot", help="folder of emit.py")
p.add_argument("--native-mem", type=int, default=None, choices=(0, 1, 2, 3), help="with --native-ppu: 1 guest loads without a test, 2 and stores with one test, 3 the same inline")
p.add_argument("--driver-clang", type=int, default=1, help="1: the graphics driver with the game's compiler and profile (nvk/driver_objects.py)")
p.add_argument("--gpu-wait", type=int, default=0, help="1: usleep(30), with which the game waits for the RSX, ends when the RSX writes (patches/gpu-wait.patch)")
p.add_argument("--skip-repeats", type=int, default=1, help="1: the game's command writers can skip what is already set (skip_repeats.py); NX_SKIP=0 or PS3RECOMP_SUBCHANNEL_OBJECTS=0 turns it off in the game")
p.add_argument("--repeat-draws", type=int, default=1, help="1: a draw that repeats the state of the one before skips its preparation (patches/repeat-draws.patch); PS3RECOMP_ENG_REPEAT=0 turns it off in the game, 3 compares both ways")
p.add_argument("--record-thread", type=int, default=1, help="1: the calls to Vulkan are made on a thread of their own (nx_record_thread.h); NX_RECORD_THREAD=0 or 1 chooses in the game")
p.add_argument("--app-root", default="", help="folder of the programs on the card, when it is not /switch/sonic4-probe")
p.add_argument("--copy-swap", type=int, default=1, help="1 (the default): full-screen copies between targets swap their images (patches/copy-swap.patch); PS3RECOMP_VK_COPY_SWAP=0 turns it off in the game")
p.add_argument("--skip-bones", type=int, default=0, help="1: animated models read only the bones whose weight is not 0 (patches/skip-bones.patch); PS3RECOMP_VK_SKIP_BONES=0 turns it off in the game")
p.add_argument("--opaque-more", type=int, default=0, help="1: BC textures without transparency are drawn without blending too (patches/opaque-more.patch); needs --copy-swap. PS3RECOMP_VK_OPAQUE=0 turns the whole test off in the game")
p.add_argument("--short-calls", type=int, default=1, help="1: the game's own locks and thread numbers take a shorter way through the system calls (patches/short-calls.patch)")
p.add_argument("--busy-lock-sleep", type=int, default=1, help="1: a thread that keeps asking for a lock the sound program holds sleeps 50 microseconds between questions (patches/busy-lock-sleep.patch)")
p.add_argument("--shader-store", type=int, default=1, help="1: translated shaders are written to the card by a thread of their own (patches/shader-store.patch)")
p.add_argument("--pipe-list", type=int, default=1, help="1: the list of pipelines is written by the preparation thread, not by a draw (patches/pipeline-list.patch)")
p.add_argument("--scheduler", type=int, default=1, help="1: leaner scheduler bookkeeping (patch_sources.SCHEDULER)")
p.add_argument("--native-ppu", type=Path, metavar="ELF", help="PPU functions with real arguments and results; the game's EU_Retail.ELF")
p.add_argument("--registers", type=int, default=1, help="0: guest registers stay in memory")
p.add_argument("--spu-lanes", type=int, default=1, help="0: SPU scalar stores and register copies as translated")
p.add_argument("--train", type=Path, help="count branches instead of using a profile; the folder of libclang_rt.profile's objects")
p.add_argument("--glslang", type=Path, help="glslang install folder, for --nvk")
p.add_argument("--online", type=Path, help="folder of build-switch-online.sh: results and the Leaderboards menu on the project's server")
a = p.parse_args()
if a.native_mem is None: a.native_mem = 2 if (a.native_pass / "direct.py").exists() else 0
here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import patch_sources, ppu_registers, spu_lanes, spu_vector, vmx_neon
rt, out = a.tree / "external/ps3recomp", a.out
gen = out / "gen"; gen.mkdir(parents=True, exist_ok=True)
# The generators write every file again. Files that end up the same keep their old time, so that
# only what changed is compiled.
import os
before = {f: (f.stat().st_mtime_ns, f.read_bytes()) for f in gen.rglob("*") if f.is_file()}
def keep_times():
    for f, (when, data) in before.items():
        if f.exists() and f.stat().st_mtime_ns != when and f.read_bytes() == data: os.utime(f, ns=(when, when))
run = lambda *c: subprocess.run([sys.executable, *map(str, c)], check=True, stdout=subprocess.PIPE, text=True).stdout.split("\n")

# Constant game speed and wide screens: copies of the few files that hold a hooked function.
hooked = [Path(x) for x in run(a.common / "ultrawide/apply_guest_hooks.py", "--aot", a.ppu, "--out", gen / "hooks", "--hooks", a.common / "settings_menu/guest_hooks.cpp",
                                  "--hooks", a.common / "abilities/guest_hooks.cpp", *(["--hooks", a.common / "online/guest_hooks.cpp"] if a.online else [])) if x]
lifted = [f for f in hooked if f.name.startswith("ppu_recomp") and f.suffix == ".cpp"]
assert any(f.parent == gen / "hooks" for f in lifted)
fast = [Path(x) for x in run(a.tree / "cmake/android_aot_fast.py", "--out", gen / "ppu", *lifted) if x]
vector, loops = vmx_neon.rewrite([f for f in fast if f.parent == gen / "ppu"])
if a.native_ppu:
    whole = a.native_pass.resolve()
    mine = [f for f in fast if f.parent == gen / "ppu"]
    print(*run(whole / "emit.py", "--elf", a.native_ppu, "--registers", here, "--out", gen / "ppu", *mine))
    if a.native_mem: print(*run(whole / "direct.py", gen / "ppu"))
    if a.skip_repeats: import skip_repeats; print("sources whose command writers skip what is in place:", skip_repeats.convert(sorted((gen / "ppu").glob("ppu_recomp_boot_a*.cpp"))))
elif a.registers: print("functions with registers in locals, left as they were:", *ppu_registers.convert_all([f for f in fast if f.parent == gen / "ppu"]))
import vector_leaves
mine = [f for f in fast if f.parent == gen / "ppu"]
if a.mixer_bench: assert vector_leaves.bench(mine)
if a.whole_quads: print("quadwords moved in one piece:", vector_leaves.whole([f for f in mine if not a.mixer_bench or "func_001CCAE4_v0" not in f.read_text()]))
if a.vector_leaves and not a.mixer_bench: print("vector functions with registers in locals, and in the processor's mode:", *vector_leaves.convert_all(mine))
print("vector instructions as NEON:", vector, "loops over bytes left:", loops)
inventory = json.loads((a.spu / "inventory.json").read_text())["programs"]
spu = [a.spu / "spu_workloads.c"]
spu_inc = [gen / "spu_targets"]
spu_inc[0].mkdir(exist_ok=True); spu_regions_c = None
for s in inventory:
    if s["status"] == "registered":
        spu += [Path(x) for x in run(a.tree / "cmake/android_aot_spu.py", a.spu / s["name"] / "spu_recomp.c", "--out", gen / "spu" / s["name"]) if x]
        if a.spu_lanes: print("SPU registers followed:", spu_lanes.optimize(gen / "spu" / s["name"] / "spu_recomp.c", a.spu / s["name"] / "image.elf", spu_inc[0] / "nx_spu_targets.h"))
        if a.spu_rest: import spu_rest; print("voice loops that pass over voices at rest:", spu_rest.convert(gen / "spu" / s["name"] / "spu_recomp.c"))
        if a.spu_regions:           # one sound program: more than one registered would need regions of its own
            assert spu_regions_c is None, "spu_regions: made for one SPU program"
            assert (here / "spu_regions/regions.gen.c").exists(), "spu_regions/regions.gen.c comes from the game's own sound program and is not in the repository: see spu_regions/README.md"
            print("sound routines with the processor's own arithmetic:", run(here / "spu_regions/hook.py", here / "spu_regions/regions.gen.c", gen / "spu" / s["name"] / "spu_recomp.c", gen / "spu_regions")[-1])
            spu_regions_c = gen / "spu_regions/nx_spu_regions.c"
        c = gen / "spu" / s["name"] / "spu_recomp.c"
        c.write_text(c.read_text().replace(" spu_wrch(ctx, MFC_", " nx_spu_wrch(ctx, MFC_"))       # spu_vector.py
        spu_inc.append(a.spu / s["name"])
nids = gen / "ppu_hle_nids.cpp"
run(rt / "tools/gen_hle_nids.py", "--out", nids, "--all")

def tree(base, *patterns):
    return [f for q in patterns for f in sorted(base.glob(q)) if "tests" not in f.parts]
libs = tree(rt / "libs", *(f"{d}/**/*.c" for d in "system filesystem input audio video network spurs sync codec font misc hardware".split()))
core = tree(rt / "runtime", "**/*.c", "**/*.cpp")
core = [f for f in core if f.relative_to(rt / "runtime").parts[0] not in ("ppu", "host") and f.name not in ("spu_dispatch_mt.c", "host_fiber_aarch64.c")]
if a.quiet:
    import quiet
    used = quiet.names_in(here, here.parents[1] / "launcher", here.parents[1] / "android/launcher") - {"SPU_DMA_LAX"} | {"GCM_FIFO_SNAP"}      # counts down while it runs
    core = [quiet.quiet(f, gen / "quiet", used)[0] if f.name in ("spu_channels.c", "spu_coherency.c") else f for f in core]
    print("diagnostics made constant:", len(quiet.quiet(rt / "runtime/spu/spu_dma.h", gen / "patched", used)[1]), "in spu_dma.h")
if a.spu_lanes: core = [patch_sources.patched(f, patch_sources.CHANNELS, gen / "patched") if f.name == "spu_channels.c" else f for f in core]
skip = {"rsx_vulkan_backend.c", "rsx_null_backend.c", "rsx_d3d12_backend.c"}
libs = [f for f in libs if f.name not in skip]
if a.gpu_wait:
    copy = gen / "gpu_wait"
    names = ("runtime/syscalls/sys_timer.c", "libs/video/rsx_commands.c", "libs/video/cellGcmSys.c")
    for n in names: (copy / n).parent.mkdir(parents=True, exist_ok=True); (copy / n).write_bytes((rt / n).read_bytes())
    subprocess.run(["patch", "-s", "-p1", "--no-backup-if-mismatch", "-d", copy, "-i", here / "patches/gpu-wait.patch"], check=True)
    swap = {rt / n: copy / n for n in names}
    libs, core = [swap.get(f, f) for f in libs], [swap.get(f, f) for f in core]
    assert set(swap.values()) <= set(libs + core), "gpu-wait: a file is not in the build"
video = {}      # files of libs/video that a patch changed for all who read them
if a.opaque_more:
    assert a.copy_swap, "--opaque-more needs --copy-swap: rsx_vp_decompiler.c must not lie beside the old header"
    copy = gen / "opaque/external/ps3recomp/libs/video"; copy.mkdir(parents=True, exist_ok=True)
    for n in ("rsx_vulkan_backend.c", "rsx_fp_decompiler.c", "rsx_draw_engine.c", "rsx_alpha_proof.h"): video[n] = copy / n; video[n].write_bytes((rt / "libs/video" / n).read_bytes())
    subprocess.run(["patch", "-s", "-p1", "--no-backup-if-mismatch", "-d", gen / "opaque", "-i", here / "patches/opaque-more.patch"], check=True)
    libs = [video.get(f.name, f) for f in libs]
if a.quiet > 1: libs = [quiet.quiet(f, gen / "quiet", used)[0] if f.name == "cellGcmSys.c" else f for f in libs]
libs = [patch_sources.patched(f, patch_sources.GCM, gen / "patched") if f.name == "cellGcmSys.c" else f for f in libs]
# The video thread wakes as soon as the game hands over commands, with PS3RECOMP_GCM_PPU_PUT_KICK=1 (off without it).
(gen / "wake").mkdir(exist_ok=True)
subprocess.run(["patch", "-s", "-o", gen / "wake/cellGcmSys.c", gen / "patched/cellGcmSys.c", here / "patches/walker-wake.patch"], check=True)
libs = [gen / "wake/cellGcmSys.c" if f == gen / "patched/cellGcmSys.c" else f for f in libs]
libs = [patch_sources.patched(f, patch_sources.PAD, gen / "patched") if f.name == "cellPad.c" else f for f in libs]
libs = [patch_sources.patched(f, patch_sources.ENGINE + [("#define ENG_VC_CHUNK_BYTES (32u << 20)", f"#define ENG_VC_CHUNK_BYTES ({a.vertex_chunk}u << 20)")], gen / "patched") if f.name == "rsx_draw_engine.c" else f for f in libs]
if a.evict_batches:
    (gen / "batched").mkdir(exist_ok=True)
    whole_file = next(f for f in libs if f.name == "rsx_vertex_compact.c")
    subprocess.run(["patch", "-s", "-o", gen / "batched" / whole_file.name, whole_file, here / "patches/vertex-cache-batches.patch"], check=True)
    libs = [gen / "batched" / f.name if f == whole_file else f for f in libs]
libs = [patch_sources.patched(f, patch_sources.VERTEX, gen / "patched") if f.name == "rsx_vertex_compact.c" else f for f in libs]
libs = [patch_sources.patched(f, patch_sources.FRAGMENT, gen / "patched") if f.name == "rsx_fp_decompiler.c" else f for f in libs]
libs = [patch_sources.patched(f, patch_sources.BOUNDS, gen / "patched") if f.name == "rsx_vp_bounds.c" else f for f in libs]
vulkan = video.get("rsx_vulkan_backend.c", rt / "libs/video/rsx_vulkan_backend.c")
if a.copy_swap:
    copy = gen / "copy_swap"; (copy / "external/ps3recomp/libs/video").mkdir(parents=True, exist_ok=True)
    names = ("rsx_vulkan_backend.c", "rsx_vp_decompiler.c", "rsx_vp_decompiler.h")
    copied = [copy / "external/ps3recomp/libs/video" / n for n in names]
    for f in copied: f.write_bytes(video.get(f.name, rt / "libs/video" / f.name).read_bytes())
    subprocess.run(["patch", "-s", "-p1", "--no-backup-if-mismatch", "-d", copy, "-i", here / "patches/copy-swap.patch"], check=True)
    vulkan = patch_sources.patched(copied[0], patch_sources.SWAP_ORDER, copied[0].parent); how_many = len(libs)
    libs = [f for f in libs if f.name != "rsx_vp_decompiler.c"] + [copied[1]]
    assert len(libs) == how_many, "copy-swap: rsx_vp_decompiler.c is not in the build"
if a.skip_bones:
    (gen / "bones").mkdir(exist_ok=True)
    subprocess.run(["patch", "-s", "-o", gen / "bones" / vulkan.name, vulkan, here / "patches/skip-bones.patch"], check=True)
    vulkan = gen / "bones" / vulkan.name
if a.pipe_list:
    (gen / "listed").mkdir(exist_ok=True)
    subprocess.run(["patch", "-s", "-o", gen / "listed" / vulkan.name, vulkan, here / "patches/pipeline-list.patch"], check=True)
    vulkan = gen / "listed" / vulkan.name
vulkan = patch_sources.patched(vulkan, patch_sources.VULKAN + (patch_sources.VULKAN_SETS + (patch_sources.SWAP_SETS if a.copy_swap else []) if a.set_reuse else []), gen / "patched")
again = ""
if a.repeat_draws:
    copy = gen / "repeat"; copy.mkdir(exist_ok=True)
    engine = next(f for f in libs if f.name == "rsx_draw_engine.c"); dispatch = next(f for f in libs if f.name == "rsx_dispatch.c")
    for f in (engine, dispatch, vulkan, rt / "libs/video/rsx_dispatch.h", here / "include/nx_dispatch_run.h"): (copy / f.name).write_bytes(f.read_bytes())
    subprocess.run(["patch", "-s", "-p1", "--no-backup-if-mismatch", "-d", copy, "-i", here / "patches/repeat-draws.patch"], check=True)
    if a.copy_swap:
        patch_sources.patched(copy / vulkan.name, patch_sources.SWAP_REPEAT, copy); patch_sources.patched(copy / engine.name, patch_sources.REPEAT_SWAP, copy)
    libs = [copy / f.name if f in (engine, dispatch) else f for f in libs]; vulkan = copy / vulkan.name
    again = f"-include {copy}/rsx_dispatch.h "      # before the one that lies beside rsx_draw_engine.h
# Touch controls: the Android pictures in one, and the two small shaders.
touch = gen / "touch"; touch.mkdir(exist_ok=True)
run(here / "touch/make_atlas.py", here.parents[1] / "android/app/src/main/res/raw", touch / "atlas.bin")
# The sum is there so that new pictures change this file too: ninja does not see what .incbin reads.
atlas_sum = hashlib.sha256((touch / "atlas.bin").read_bytes()).hexdigest()
(touch / "atlas.s").write_text(f'/* {atlas_sum} */\n.section .rodata.nx_touch_atlas,"a"\n.balign 16\n.global nx_touch_atlas\nnx_touch_atlas:\n.incbin "{touch}/atlas.bin"\n')
run(here / "touch/make_strings.py", here.parents[1] / "android/app/src/main/res", touch / "nx_touch_strings.h")
for stage in ("vert", "frag"):
    subprocess.run(["glslangValidator", "-V", "--vn", f"kTouch_{stage}", "-o", touch / f"{stage}.h", here / f"touch/shaders/touch.{stage}"], check=True, stdout=subprocess.DEVNULL)
(touch / "nx_touch_spv.h").write_text("#include <stdint.h>\n" + "".join(f'#include "{s}.h"\n' for s in ("vert", "frag")))
native = [a.tree / "src" / f"{n}.cpp" for n in "native_guard module_hooks native_lle native_cri_probe native_stop native_storage native_system_manager native_usb native_scheduler native_rsxaudio native_config native_input native_gpu_memory".split()]
native = [patch_sources.patched(f, patch_sources.LLE, gen / "patched") if f.name == "native_lle.cpp" else f for f in native]
if a.scheduler: native = [patch_sources.patched(f, patch_sources.SCHEDULER, gen / "patched") if f.name == "native_scheduler.cpp" else f for f in native]
common = [f for f in tree(a.common, "ultrawide/*.c", "ultrawide/guest_hooks.cpp", "frame_timing/*.c", "frame_timing/guest_hooks.cpp", "perf_overlay/*.c", "graphics_settings/*.c", "settings_menu/*.cpp", "abilities/*.c", "abilities/*.cpp", *(["online/*.c", "online/*.cpp"] if a.online else [])) if f.name not in ("perf_overlay_vk.c", "perf_metrics.c")]
module = [rt / "templates/project/port_extension.cpp"] + [rt / "runtime/ppu" / f"{n}.cpp" for n in "ppu_loader ppu_hle ppu_fs ppu_sysprx".split()]
if a.quiet > 1: module = [quiet.quiet(f, gen / "quiet", used)[0] if f.name in ("ppu_loader.cpp", "ppu_hle.cpp") else f for f in module]
spins = {"ppu_loader.cpp": patch_sources.LOADER, "ppu_sysprx.cpp": patch_sources.SYSPRX}
module = [patch_sources.patched(f, spins[f.name], gen / "patched") if f.name in spins else f for f in module]
def with_patch(files, name):
    """The files, with those the patch changes replaced by a changed copy. Every one it names must be there."""
    text = (here / "patches" / name).read_text(); copies = gen / "calls"; copies.mkdir(exist_ok=True)
    parts = {Path(p.split("\n", 1)[0]).name: "--- a/" + p for p in text.split("--- a/")[1:]}
    found = {f: copies / f.name for f in files if f.name in parts}
    assert {f.name for f in found} == set(parts), f"{name}: a file is not in the build"
    for f, copy in found.items(): subprocess.run(["patch", "-s", "-o", copy, f], input=parts[f.name], text=True, check=True)
    return [found.get(f, f) for f in files]
if a.short_calls:
    every = with_patch(module + core, "short-calls.patch"); module, core = every[:len(module)], every[len(module):]
if a.busy_lock_sleep: libs = with_patch(libs, "busy-lock-sleep.patch")
fiber = [rt / "runtime/platform/host_fiber_aarch64.c", rt / "runtime/platform/host_fiber_aarch64.S"]
own = [f for f in tree(here / "src", "*.c", "*.cpp", "*.s") if f.name != "nx_window.c"] + [here / "dev/nx_devlink.c", here / "dev/nx_devinfo.c", here / "dev/nx_virtual_pads.c", here / "touch/nx_touch.c"] + [here / f"controls/{n}.c" for n in ("nx_pads", "nx_draw", "pad_menu")] + [here.parent / f"common/controls/{n}.c" for n in ("pad_map", "pad_text")] + tree(a.common, "glyphs/*.c") + [here / "bench/rsx_count_backend.c"] + ([here / "online/nx_online.c"] if a.online else [])
rest = libs + core + native + common + module + fiber + own + [nids, rt / "third_party/at3_stub/at3_stub.c", rt / "libs/video/rsx_shader_msl.cpp"] + spu

inc = [*{f.parent for f in video.values()}, here / "include", here / "src", here / "dev", here / "touch", here / "controls", here.parent / "common/controls", a.ppu, a.tree / "src", rt / "include", *(rt / "runtime" / d for d in ("", "ppu", "spu", "platform", "memory", "syscalls")),
       *(rt / "libs" / d for d in ("", "video", "system", "spurs", "filesystem", "font", "input", "audio", "network", "sync", "codec", "misc")),
       *spu_inc, a.common / "ultrawide", a.common / "frame_timing", a.common / "perf_overlay", a.common / "glyphs", a.common / "graphics_settings", a.common / "settings_menu", a.common / "abilities", a.common / "online", here.parents[1] / "online-client/game-bridge/include"]
if a.vmx_simd:
    (gen / "vmx").mkdir(exist_ok=True)
    subprocess.run(["patch", "-s", "-o", gen / "vmx/ppu_vmx.h", rt / "runtime/ppu/ppu_vmx.h", here / "patches/vmx-simd.patch"], check=True)
    inc.insert(0, gen / "vmx")
I = " ".join(f"-I{x}" for x in inc) + f" -isystem {a.dkp}/libnx/include -isystem {a.dkp}/portlibs/switch/include -isystem {a.dkp}/portlibs/switch/include/SDL2"
D = ("-DNX_TRAIN " if a.train else "") + (f"-DNX_APP_ROOT='\"{a.app_root}\"' " if a.app_root else "") + "-D__SWITCH__ -D__ANDROID__ -D__ANDROID_API__=35 -D_GNU_SOURCE -DPS3_NATIVE_STRICT -DSONIC4_MENU_RUNTIME=1 -DSONIC4_ABILITIES=1 -DPS3RECOMP_FIBER_HOST_AARCH64=1 -DNDEBUG -DSPU_DIRECT_TAILCALLS=1"
base = f"-g1 -ffunction-sections -fdata-sections -fwrapv -fno-strict-aliasing -ffp-contract=off -fPIE -w {D} -include {here}/include/nx_compat.h"
cxxv = next((a.dkp / "devkitA64/aarch64-none-elf/include/c++").iterdir())
sysinc = f"-nostdinc++ -nostdlibinc -isystem {cxxv} -isystem {cxxv}/aarch64-none-elf -isystem {a.dkp}/devkitA64/aarch64-none-elf/include"
pgo = f"-fprofile-use={a.profile} -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled -Wno-backend-plugin" if a.profile else ""
native_ppu = f"-I{gen}/ppu -I{whole} -include {whole}/nx_native.h" + ("" if not a.native_mem else " -DNX_DIRECT" + ("" if a.native_mem < 2 else f" -DNX_ONE_TEST={a.native_mem - 1}")) if a.native_ppu else ""
train = []
if a.train:
    # Values passed (indirect calls, sizes) are not counted: that part allocates while the game does.
    pgo = "-fprofile-generate -mllvm -disable-vp=1"
    train = [a.train / f"InstrProfiling{n}.c.o" for n in ("", "Buffer", "Writer", "Merge", "Value", "PlatformLinux", "Internal")]
bin_ = a.dkp / "devkitA64/bin/aarch64-none-elf-"
wraps = "pthread_attr_setstacksize pthread_create exit _exit _Exit abort rename rsx_draw_engine_tile_transition".split() + [f"SDL_{n}" for n in "InitSubSystem WasInit QuitSubSystem OpenAudioDevice PauseAudioDevice CloseAudioDevice QueueAudio GetQueuedAudioSize".split()] + [f"pthread_cond_{n}" for n in "signal broadcast wait timedwait".split()] + ["nanosleep", "clock_nanosleep"] + ["sonic4_uw_00149468", "sonic4_uw_000C2E6C", "cellGcm_flip_request_count"]
lines = [f"""ninja_required_version = 1.8
arch = -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft
rule cc
  command = {bin_}gcc $arch -std=gnu17 -O2 {base} {I} $extra -MMD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule cxx
  command = {bin_}g++ $arch -std=gnu++20 -O2 {base} {I} $extra -MMD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule aot
  command = {a.clang} --target=aarch64-none-elf -mcpu=cortex-a57+crc+crypto {sysinc} -std=gnu++20 {a.aot} -fno-stack-protector {pgo} {base} -include {gen}/patched/android_aot_fast.h {native_ppu} {I} -MMD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule clangc
  command = {a.clang} --target=aarch64-none-elf -mcpu=cortex-a57+crc+crypto -nostdlibinc -isystem {a.dkp}/devkitA64/aarch64-none-elf/include -x c -std=gnu17 -O3 -fexceptions -funwind-tables -fno-stack-protector {pgo} {a.cflags} {base} {I} $extra -MMD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule driverc
  command = cd {a.nvk and a.nvk.resolve().parents[2]} && {a.clang} --target=aarch64-none-elf -mcpu=cortex-a57+crc+crypto -nostdlibinc -x c -std=gnu11 -O2 -fPIE -fno-stack-protector -fno-math-errno -fno-trapping-math -ffunction-sections -fdata-sections -fvisibility=hidden -ftls-model=local-exec -g1 -w {pgo} $extra -isystem {a.dkp}/devkitA64/aarch64-none-elf/include -MMD -MF {out.resolve()}/$out.d -c $in -o {out.resolve()}/$out
  depfile = $out.d
rule clangcxx
  command = {a.clang} --target=aarch64-none-elf -mcpu=cortex-a57+crc+crypto {sysinc} -std=gnu++20 -O3 -fno-stack-protector {pgo} {a.cflags} {base} {I} $extra -MMD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule plain
  command = {bin_}gcc $arch -std=gnu17 -O2 -g1 -Wall -fPIE -D__SWITCH__ -D_GNU_SOURCE -I{here}/dev -isystem {a.dkp}/libnx/include -isystem {a.dkp}/portlibs/switch/include -MMD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule link
  command = {bin_}g++ $arch -fPIE -specs={a.dkp}/libnx/switch.specs -Wl,--gc-sections{' -Wl,--defsym=nx_vb_final=vm_base,--defsym=nx_coh_final=g_spu_coh_bits' if a.native_mem else ''} -Wl,-Map,$out.map {' '.join('-Wl,--wrap=' + w for w in wraps)} @$out.rsp -o $out -L{a.dkp}/portlibs/switch/lib -L{a.dkp}/libnx/lib -lSDL2 -lEGL -lglapi -ldrm_nouveau -lz -lnx -lm
  rspfile = $out.rsp
  rspfile_content = $in
rule agent
  command = {bin_}g++ $arch -fPIE -specs={a.dkp}/libnx/switch.specs $in -o $out -L{a.dkp}/portlibs/switch/lib -L{a.dkp}/libnx/lib -lz -lnx -lm
rule nro
  command = {a.dkp}/tools/bin/nacptool --create "$title" "Sonic 4 Recompiled" "$version" $out.nacp && {a.dkp}/tools/bin/elf2nro $in $out --icon={here.parents[1]}/launcher/assets/branding/app-icon-switch.jpg --nacp=$out.nacp && head -c 32 $out | grep -q HOMEBREWNRO0 || {{ rm -f $out; echo "$out does not begin with the start code"; exit 1; }}
"""]
objects = []
def add(src, rule, **extra):
    obj = f"obj/{len(objects):03d}_{src.name}.o"
    objects.append(obj)
    lines.append(f"build {obj}: {rule} {src}\n" + "".join(f"  {k} = {v}\n" for k, v in extra.items()))
for f in fast: add(f, "aot")
patch_sources.patched(a.tree / "src/android_aot_fast.h", patch_sources.FAST_H, gen / "patched")
add(patch_sources.patched(a.tree / "src/android_aot_fast.cpp", patch_sources.FAST_CPP, gen / "patched"), "aot")
add(rt / "templates/project/main.cpp", "cxx", extra="-Dmain=ps3_game_main")
special = {"cellNet.c": "-include sys/socket.h", "cellNetCtl.c": "-include arpa/inet.h -include netinet/in.h",
           "cellResc.c": "-include nx_usleep.h", "sys_timer.c": '"-Dtm_gmtoff=tm_isdst * 0L"' + (" -DPS3_USLEEP_IS_GPU_WAIT=30" if a.gpu_wait else ""),   # no time zones here: UTC
           "psnr.c": "-include arpa/inet.h", **({"rsx_dispatch.c": again, "rsx_draw_engine.c": again} if again else {})}
# As on Android the whole runtime is Clang with the profile; this folder and the
# hand-written assembly stay with the toolchain's own compiler.
def rule_for(f):
    if f in own or f.suffix in (".s", ".S"): return "cxx" if f.suffix == ".cpp" else "cc"
    return "clangcxx" if f.suffix == ".cpp" else "clangc"
float_h = patch_sources.patched(rt / "runtime/spu/spu_helpers.h", patch_sources.SPU_FLOAT, gen / "patched/spu")
vector_h = gen / "patched/spu/nx_spu_vector.h"
print("SPU helpers with vector registers:", len(spu_vector.header(float_h, spu[1:], vector_h)[0]))
for f in rest: add(f, rule_for(f), **({"extra": special[f.name]} if f.name in special else {"extra": f"-include {vector_h}"} if f in spu[1:] else {}))
if spu_regions_c: add(spu_regions_c, "clangc", extra=f"-I{here}/spu_regions -DSPU_REGIONS_NEON -O2 -frounding-math -ffp-contract=off -fno-profile-instr-use -w")
# After the runtime: what it sets up before main() needs the SPU's map of lines, set up the same way.
if a.native_ppu: add(whole / "nx_native.cpp", "aot")
if a.online: objects += [(a.online / f"{n}.o").resolve() for n in ("bridge", "glc_abi")]
gpu = ""
if a.nvk:
    # The game with its Vulkan renderer: the same objects, except the ones that name the backend.
    vk = f"-DNX_RECORD_THREAD_DEFAULT={a.record_thread} -DPS3RECOMP_RSX_VULKAN -DNX_GPU -I{out}/vk"
    (out / "vk").mkdir(exist_ok=True)
    for h in ("vulkan", "vk_video"):
        link = out / "vk" / h
        if not link.exists() and Path("/usr/include", h).exists(): link.symlink_to(Path("/usr/include", h))
    swap = [rt / "templates/project/main.cpp", here / "src/nx_main.cpp", here / "bench/rsx_count_backend.c", here / "src/nx_input.cpp"]
    keep = [o for o in objects if not any(str(o).endswith(f"_{f.name}.o") for f in swap)]
    assert len(objects) - len(keep) == len(swap)
    gone = len(objects)
    for f in swap: add(f, rule_for(f), extra=vk + (" -Dmain=ps3_game_main" if f == swap[0] else ""))
    add(vulkan, "clangc", extra=f"{again}{'-iquote ' + str(copied[0].parent) + ' ' if a.copy_swap else ''}{vk} -include {here}/include/nx_window.h")
    spirv = [rt / "libs/video/rsx_shader_spirv.cpp"]
    if a.shader_store: spirv = with_patch(spirv, "shader-store.patch")
    add(spirv[0], "cxx", extra=f"{vk} -DPS3RECOMP_HAVE_SPIRV_TRANSLATION=1 -I{a.glslang}/include")
    add(a.common / "perf_overlay/perf_overlay_vk.c", "cc", extra=vk)
    add(here / "src/nx_window.c", "cc", extra=vk)
    add(here / "touch/nx_touch_vk.c", "cc", extra=f"{vk} -I{touch}")
    add(here / "touch/nx_touch_text.c", "cc", extra=f"{vk} -I{touch} -isystem {a.dkp}/portlibs/switch/include/freetype2")
    add(touch / "atlas.s", "cc")
    if a.driver_clang:
        sys.path.insert(0, str(here / "nvk")); import driver_objects
        build = a.nvk.resolve().parents[2]; mine = 0
        for src, old, flags in driver_objects.objects(build, a.dkp):
            if src: add((build / src).resolve(), "driverc", extra=flags.replace("$", "$$")); mine += 1
            else: objects.append(old)
        print("driver files compiled here:", mine)
    gpu = f"""rule linkgpu
  command = {bin_}g++ $arch -fPIE -specs={a.dkp}/libnx/switch.specs -Wl,--gc-sections{' -Wl,--defsym=nx_vb_final=vm_base,--defsym=nx_coh_final=g_spu_coh_bits' if a.native_mem else ''} {'' if a.no_order else f'-Wl,--section-ordering-file={here}/hot_functions.ld'} -Wl,-Map,$out.map {' '.join('-Wl,--wrap=' + w for w in wraps if w != 'rsx_draw_engine_tile_transition')} -Wl,--wrap=rsx_vulkan_backend_present {' '.join('-Wl,--wrap=perf_overlay_vk_' + w for w in ('init', 'swapchain', 'record', 'shutdown'))} -Wl,-u,vkGetInstanceProcAddr @$out.rsp -o $out -L{a.nvk} -L{a.glslang}/lib -L{a.dkp}/portlibs/switch/lib -L{a.dkp}/libnx/lib -lglslang -lMachineIndependent -lGenericCodeGen -lSPIRV -lglslang-default-resource-limits -lSDL2 -Wl,--start-group -lvulkan -lfreetype -lharfbuzz -lpng16 -lbz2 -lexpat -lzstd -lz -lnx -lstdc++ -lm -Wl,--end-group
  rspfile = $out.rsp
  rspfile_content = $in
build sonic4-game.elf: linkgpu {' '.join(map(str, keep + objects[gone:] + train))}
build sonic4-game.nro: nro sonic4-game.elf
  title = Sonic 4 Episode I
  version = 0.1.0
default sonic4-game.nro
"""
    del objects[gone:]
agent = []
for name in ("agent", "nx_devlink", "nx_devinfo"):
    agent.append(f"obj/dev_{name}.o")
    lines.append(f"build obj/dev_{name}.o: plain {here}/dev/{name}.c\n")
if not a.train: lines.append(f"build sonic4-cpu.elf: link {' '.join(map(str, objects))}\nbuild sonic4-cpu.nro: nro sonic4-cpu.elf\n  title = Sonic 4 CPU Test\n  version = 0.1.0\nbuild sonic4-dev.elf: agent {' '.join(agent)}\nbuild sonic4-dev.nro: nro sonic4-dev.elf\n  title = Sonic 4 Dev\n  version = 0.1.0\ndefault sonic4-cpu.nro sonic4-dev.nro\n")
lines.append(gpu)
keep_times()
(out / "build.ninja").write_text("\n".join(lines))
print(f"{len(objects)} objects -> {out}/build.ninja")
