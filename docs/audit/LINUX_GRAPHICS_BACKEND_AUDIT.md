# Linux graphics backends — checkpoint

Updated 2026-12-20. This records what was verified from the current checkout;
it does not claim game-scene parity or a Vulkan/OpenGL performance winner.

## Repository state

- Branch `main`, one local commit ahead of `origin/main` (`d02d7fa`), plus the
  pre-existing unstaged and untracked work described in the continuation
  notes. Nothing was reset or cleaned.
- The checked-in `runtime/linux/ps3-native/build` cache points to the sibling
  checkout `/home/gustavo/Documents/PS3RecompCodex/sonic4-recomp`. It was left
  untouched after Ninja repeatedly reconfigured that other checkout. A clean
  build was configured in `/tmp/sonic4-integrated-linux-gfx-build` instead.

## Code and host checks

- Linux CMake enables both `PS3RECOMP_RSX_VULKAN` and `PS3RECOMP_RSX_OPENGL`.
  Configuration found SDL2, Vulkan 1.3.275, OpenGL and glslang. The Linux
  OpenGL implementation is an SDL2 OpenGL 3.3 core context; the stale statement
  in `CURSOR_CONTINUATION.md` that the backend is absent does not describe this
  checkout.
- Both backend translation units compile in the clean build. Vulkan still
  emits an implicit `mkdir` declaration warning; OpenGL compiles without a
  backend-specific diagnostic.
- Full runtime build is blocked earlier by unrelated incomplete source in
  `libs/video/sys_rsx.c`: its `VM_RSX_DEVICE_*` and `VM_RSX_CONTEXT_*` constants
  are missing from the Linux VM header, and `sys_event_port_create_direct` is
  not provided by the Linux event implementation. No full game binary was
  produced from this checkout.
- Host drivers are available: Vulkan enumerates an NVIDIA GeForce RTX 5060 on
  driver 620.73.04; GLX reports NVIDIA OpenGL 4.6 core. MangoHud is installed.
  These establish driver/API availability, not game correctness.

## Backend findings

- Vulkan's default window-present path acquires a swapchain image, records a
  blit, waits for a fence on the CPU, then queues present. This is serialized
  and can limit throughput. The optional direct-present path instead waits on
  acquire/draw semaphores on the GPU and submits without a CPU fence wait.
  Swapchain out-of-date/suboptimal results trigger recreation. FIFO is the
  default; mailbox/immediate are selected through `RSX_VK_PRESENT_MODE`.
- Vulkan also has a per-image `sc_done` semaphore, per-present command/fence,
  and a two-slot draw submission path. Pipeline cache read/write support is in
  the backend. The effective safety/performance of its optional threaded and
  direct-present paths still needs validation-layer runs on the game.
- OpenGL uses SDL-created 3.3 core contexts on Linux, resolves entry points
  through `SDL_GL_GetProcAddress`, uses explicit sampler objects where
  available, and presents via `SDL_GL_SwapWindow`. `glFinish` is isolated to
  the explicit engine `submit_and_wait` barrier; it is not performed after
  every draw. Swap interval follows `RSX_VK_PRESENT_MODE` or the GL override.
- Both paths present only on game flip boundaries in the launcher loop. The
  earlier flicker diagnosis in the continuation notes points to publishing
  and presenting partially drained FIFO frames, rather than a demonstrated
  swapchain defect. The Linux flip path referenced a removed
  `s_fifo_kick_event` name; it now obtains the event via
  `cellGcm_fifo_kick_event()` before signalling it.
- `cellResc.c` now includes the declarations it uses for `getenv` and
  `ps3_log_verbose`; this removes unsafe implicit-int pointer conversions seen
  during the clean compile. The Vulkan source now includes `sys/stat.h` for
  `mkdir` (platform compile should be rechecked on Windows).

## Evidence status

| Item | Status |
| --- | --- |
| Vulkan/OpenGL source configuration | Working and verified |
| Vulkan/OpenGL backend source compilation | Working and verified |
| Host Vulkan and OpenGL driver enumeration | Working and verified |
| Full Linux runtime build from current checkout | Blocked by `sys_rsx.c` Linux omissions |
| Game rendered with Vulkan in prior session | Partially verified: title/logo and autosave dialog captured in existing evidence |
| Game rendered with OpenGL | Not tested in this session |
| Flicker reproduced and isolated in this session | Not tested; prior FIFO/present investigation documented |
| MangoHud overlay shown on the game | Not tested |
| Comparable Vulkan/OpenGL gameplay benchmark | Not measured; no FPS, lows, frametime or thermal comparison claimed |
| Windows parity benchmark | Not tested |

Next graphics checkpoint: resolve or deliberately platform-gate the
`sys_rsx.c` Linux build blocker, then run the existing Vulkan smoke and a real
game session once per backend under MangoHud/validation. Compare identical
scene, window mode, resolution and sync settings before changing defaults.
