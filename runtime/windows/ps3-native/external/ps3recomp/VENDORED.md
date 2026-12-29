# Vendored ps3recomp

This directory is a copy of [ps3recomp](https://github.com/sp00nznet/ps3recomp)
(MIT, Copyright (c) sp00nznet) taken at commit
`e85647a33ce5f9391788f0e3f52ab395a7fe6a89`, with the local changes Sonic 4 Recomp
needs. It is vendored (no `.git`) so the repository builds without network access
and without a separate patch step; the original license is kept in `LICENSE`.

The pin is also recorded in `../../deps.lock.json`. Because this copy has no Git
metadata, ps3-native's pin/patch verification (`src/ps3native/dependency.py`)
recognises this file and skips its Git-based checks.

## Local changes

Compared with the upstream commit:

* Sonic 4 runtime work: RSX/Vulkan backend (render-pass coalescing, texture tiling,
  stage-select tile transitions, draw batching, pipeline/SPIR-V caches), lv2 timer
  thread (`sys_timer.c`), PPU thread start priority (`sys_ppu_thread.c`),
  flip/kick pacing (`cellGcmSys.c`, `templates/project/main.cpp`), audio, pad,
  SPU and lifter fixes. Most of them started as the patches in
  `../../patches/ps3recomp` (0001-0023).
* No platform keys: `libs/filesystem/edat.c`, `runtime/ppu/sdata_decrypt.h`,
  `tools/pkg_extract.py` and `tools/extract_jobmods.py` read keys from the
  user's keys file (`PS3RECOMP_KEYS_FILE`, see `runtime/ppu/ps3_user_keys.h` and
  `tools/user_keys.py`) instead of embedding them. Sonic 4 does not use EDAT or
  SDATA, so the game needs none of them at run time.
* `libs/input/cellPad.c` polls the host keyboard in strict-AOT builds too
  (`PAD_NO_KEYBOARD=1` disables it). Windows tree only.
* `libs/input/cellPad.c` delivers the motion sensors and, in the Windows tree, reads the controllers
  that have them (`runtime/common/motion`, `docs/MOTION_CONTROLS`).
* The performance overlay (`libs/video/perf_overlay.*`) was removed; the backends use
  `runtime/common/perf_overlay` instead. See `docs/PERFORMANCE_OVERLAY.md`.

Files that differ from upstream:

- `CMakeLists.txt`
- `include/ps3emu/error_codes.h`
- `libs/audio/cellAudio.c`
- `libs/filesystem/edat.c`
- `libs/input/cellPad.c`
- `libs/input/cellPad.h`
- `libs/misc/cellAvconfExt.c`
- `libs/network/sceNp.c`
- `libs/network/sceNpTrophy.c`
- `libs/network/sceNpTrophy.h`
- `libs/network/trophy_overlay.c`
- `libs/network/trophy_overlay.h`
- `libs/network/trophy_pack.c`
- `libs/network/trophy_pack.h`
- `libs/network/trophy_text.h`
- `libs/spurs/cellSpurs.c`
- `libs/spurs/cellSpurs.h`
- `libs/system/cellGame.c`
- `libs/system/cellGame.h`
- `libs/system/cellSaveData.c`
- `libs/system/cellSysutil.c`
- `libs/system/cellSysutil.h`
- `libs/system/sysPrxForUser.c`
- `libs/system/sysPrxForUser.h`
- `libs/video/cellGcmSys.c`
- `libs/video/cellResc.c`
- `libs/video/cellResc.h`
- `libs/video/cellVideoOut.c`
- `libs/video/cellVideoOut.h`
- `libs/video/perf_overlay.c` (removed)
- `libs/video/perf_overlay.h` (removed)
- `libs/video/rsx_commands.c`
- `libs/video/rsx_commands.h`
- `libs/video/rsx_d3d12_backend.c`
- `libs/video/rsx_draw_engine.c`
- `libs/video/rsx_draw_engine.h`
- `libs/video/rsx_prep.c`
- `libs/video/rsx_prep.h`
- `libs/video/rsx_present_thread.h`
- `libs/video/rsx_shader_spirv.cpp`
- `libs/video/rsx_shader_spirv.h`
- `libs/video/rsx_texture_layout.c`
- `libs/video/rsx_vertex_compact.c`
- `libs/video/rsx_vertex_compact.h`
- `libs/video/rsx_vulkan_backend.c`
- `libs/video/rsx_vulkan_backend.h`
- `libs/video/sys_rsx.c`
- `libs/video/tests/test_color_feedback_engine.c`
- `libs/video/tests/test_rsx_prep.c`
- `runtime/host/host_stubs.c`
- `runtime/memory/guest_process.cpp`
- `runtime/memory/guest_process.h`
- `runtime/memory/vm.h`
- `runtime/platform/win32_dirent.h`
- `runtime/ppu/ppu_fs.cpp`
- `runtime/ppu/s4_l10n_overlay.h`
- `runtime/ppu/ppu_hle.cpp`
- `runtime/ppu/ppu_loader.cpp`
- `runtime/ppu/ppu_sysprx.cpp`
- `runtime/ppu/ps3_user_keys.h`
- `runtime/ppu/sdata_decrypt.h`
- `runtime/spu/spu_channels.c`
- `runtime/spu/spu_context.h`
- `runtime/spu/spu_dispatch_mt.c`
- `runtime/spu/spu_dma.h`
- `runtime/spu/spu_drain.c`
- `runtime/spu/spu_helpers.h`
- `runtime/spu/spu_interp.c`
- `runtime/spu/spu_lifted_thread.c`
- `runtime/spu/spu_overlay_residency.h`
- `runtime/spu/spu_raw.c`
- `runtime/spu/spu_raw.h`
- `runtime/spu/spu_workload.c`
- `runtime/syscalls/lv2_register.c`
- `runtime/syscalls/lv2_syscall_table.h`
- `runtime/syscalls/sdk_version_weak.c`
- `runtime/syscalls/sys_cond.c`
- `runtime/syscalls/sys_cond.h`
- `runtime/syscalls/sys_event.c`
- `runtime/syscalls/sys_event.h`
- `runtime/syscalls/sys_fs.c`
- `runtime/syscalls/sys_memory.c`
- `runtime/syscalls/sys_memory.h`
- `runtime/syscalls/sys_mutex.c`
- `runtime/syscalls/sys_mutex.h`
- `runtime/syscalls/sys_ppu_thread.c`
- `runtime/syscalls/sys_ppu_thread.h`
- `runtime/syscalls/sys_rwlock.c`
- `runtime/syscalls/sys_semaphore.c`
- `runtime/syscalls/sys_timer.c`
- `templates/project/main.cpp`
- `tools/build_spu_workloads.py`
- `tools/extract_jobmods.py`
- `tools/lift_prx.py`
- `tools/pkg_extract.py`
- `tools/ppu_lifter.py`
- `tools/spu_lifter.py`
- `tools/spu_program_pipeline.py`
- `tools/test_spu_program_pipeline.py`
- `tools/user_keys.py`
- `tools/wrap_spu_elf.py`
