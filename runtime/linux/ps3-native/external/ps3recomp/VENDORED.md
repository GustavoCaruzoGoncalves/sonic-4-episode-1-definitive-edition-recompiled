# Vendored ps3recomp (Linux Runtime)

This directory is a vendored copy of [ps3recomp](https://github.com/sp00nznet/ps3recomp)
(MIT, Copyright (c) sp00nznet) pinned at commit
`f4ef570f3ceda6678d96a1f0ebfc99884148ab50` (`deps.lock.json`), with the local Linux
adaptations required by Sonic 4 Episode I Recompiled:

* Dual desktop RSX backends: Vulkan (`VK_KHR_xlib_surface` / SDL2) and OpenGL 3.3 Core
  (`SDL_GL_*` + sampler objects + SPIRV-Cross / guest GLSL programs).
* Strict 59.94 Hz VBlank / RESC (`cellRescVideoOutResolutionId2RescBufferMode`,
  `cellRescSetWaitFlip`, `cellRescSetConvertAndFlip`) and `cellVideoOut` (`PS3_VIDEO_RES`).
* SPURS big-endian guest ABI parity (`cellSpurs.c` / `cellSpurs.h`) and PPU/SPU AOT support.
* `libs/input/cellPad.c` delivers the motion sensors (`runtime/common/motion`, `docs/MOTION_CONTROLS`).
* Zero embedded platform keys: `libs/filesystem/edat.c`, `runtime/ppu/sdata_decrypt.h`,
  `tools/pkg_extract.py`, and `tools/extract_jobmods.py` read platform keys from
  `$PS3RECOMP_KEYS_FILE` via `runtime/ppu/ps3_user_keys.h` and `tools/user_keys.py`
  when uncached decryption is requested, while using pre-decrypted `.dec` caches when present.
