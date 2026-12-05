# Third-party notices and credits

Sonic 4 Recomp is an unofficial fan project. It is **not affiliated with, endorsed
by or sponsored by SEGA, Sonic Team, Sony Interactive Entertainment, or any of the
projects listed below**. "Sonic the Hedgehog" and "SEGA" are trademarks of SEGA
Corporation; "PlayStation" and "PS3" are trademarks of Sony Interactive
Entertainment. No game files, game assets or platform keys are included in this
repository or in the release packages.

## Scope of the project licence

The MIT licence in [`LICENSE`](LICENSE) covers the code written for this project:
`launcher/`, `prep/`, `android/` (except `android/app/src/main/java/org/libsdl/`),
`tools/`, `runtime/windows/build_runtime.ps1`, `runtime/windows/sonic4/` and the
documentation. The vendored trees under `runtime/` keep their own licences, listed
below. Where this project modified vendored code, the modifications are offered
under the licence of the file they modify.

## How each project is used

| Project | Relationship | Licence | Where |
|---|---|---|---|
| [ps3-native](https://github.com/fabegalo/ps3-native) by fabegalo / ps3-native contributors | **Direct code, adapted** (vendored and modified) | BSD-3-Clause | `runtime/windows/ps3-native`, `runtime/android/ps3-native` |
| [ps3recomp](https://github.com/sp00nznet/ps3recomp) by Ned Heller / sp00nznet | **Direct code, adapted** (vendored and modified) | MIT | `runtime/*/ps3-native/external/ps3recomp` |
| [glslang](https://github.com/KhronosGroup/glslang) | **Direct code** (statically linked, unmodified) | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0; GPL-3.0 with the Bison exception for the parser skeleton | both runtimes |
| [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) | **Unmodified DLL** (`spirv-cross-c-shared.dll`, shipped next to the Windows runtime) | Apache-2.0 | Windows runtime |
| [SDL 2](https://github.com/libsdl-org/SDL) | **Direct code** (`libSDL2.so` and its Java glue, unmodified) | Zlib | Android APK, `android/app/src/main/java/org/libsdl/app` |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | Build-time headers | Apache-2.0 OR MIT | both runtimes (compile time) |
| Rust crates (see below) | **Direct code** (dependencies) | various permissive | launcher, Android preparation library |
| [RPCS3](https://github.com/RPCS3/rpcs3) | **Reference only**: behaviour, ABI layouts, enums and syscall semantics | GPL-2.0 | no code |
| [Project Vekta](https://github.com/gustavomorinaga/project-vekta) | **Inspiration / technique reference** for Vulkan draw batching and caching (cited in renderer comments) | MIT | no code known to be copied |
| [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) | **Inspiration** (static PowerPC recompilation approach, credited by ps3recomp) | MIT | no code |
| [N64Recomp](https://github.com/N64Recomp/N64Recomp) | **Inspiration** ("recompile to C, link with a runtime", credited by ps3recomp) | MIT | no code |
| [x360-native](https://github.com/fabegalo/x360-native), [ps2-native](https://github.com/fabegalo/ps2-native), [xone-native](https://github.com/fabegalo/xone-native) | **Architecture reference** for ps3-native | see each project | no code |

### ps3-native

- Upstream: <https://github.com/fabegalo/ps3-native>, revision
  `b9af46c495f23f68e0f5fe020d98e60d4eb41e18`.
- Licence: BSD-3-Clause, Copyright (c) 2026 ps3-native contributors. Full text in
  `runtime/windows/ps3-native/LICENSE` (same file in the Android tree).
- Changes: strict-AOT guard audits for the network modules Sonic 4 uses offline,
  Sonic 4 module hooks, a vendored-mode switch in `src/ps3native/dependency.py` and
  `CMakeLists.txt`, and (Android tree) the SDL/Android entry point. The Android tree
  is a separate snapshot of the same upstream with Android-specific performance
  work; the two trees have diverged and are documented in `DEVELOPMENT_STATUS.md`.
- Upstream's own provenance notes are kept in `runtime/*/ps3-native/THIRD_PARTY_NOTICES.md`.

### ps3recomp

- Upstream: <https://github.com/sp00nznet/ps3recomp>, revision
  `e85647a33ce5f9391788f0e3f52ab395a7fe6a89`.
- Licence: MIT, Copyright (c) 2026 Ned Heller / sp00nznet. Full text in
  `runtime/*/ps3-native/external/ps3recomp/LICENSE`.
- Changes: listed in `external/ps3recomp/VENDORED.md` (Sonic 4 RSX/Vulkan, timer,
  thread-priority, audio, pad and SPU work; all platform keys removed and read
  from the user's keys file; performance overlay disabled by default).
- Contains `third_party/at3_standalone` (ATRAC3plus decoder derived from FFmpeg via
  PPSSPP, **LGPL-2.1-or-later**) and `third_party/smaa` (SMAA, MIT-style licence by
  Jorge Jimenez et al.). **Neither is compiled into the release binaries**: both
  runtimes are built with `PS3RECOMP_ATRAC_LGPL=OFF` (an MIT stub replaces the
  decoder; Sonic 4 never calls cellAtrac) and SMAA is only used by the macOS Metal
  backend. Their sources and licences stay in the tree.
- ps3recomp's documentation states that its NID-to-name table was "derived from
  the RPCS3 project's function tables and Sony SDK headers". The table is a list of
  function names and their hashed identifiers. **We flag this as an open licensing
  question** (RPCS3 is GPL-2.0) that we have not been able to resolve with
  certainty; we believe identifiers of this kind are factual, but we report it
  rather than assume.

### glslang

- Windows build: glslang 16.6.0. Android build: commit
  `291d83913ac47c8103daf7138d16bc8072efdce3`, built with `ENABLE_OPT=OFF`.
- Licence: see `LICENSE.txt` in the glslang source (multiple permissive licences;
  the GPL-3.0 Bison skeleton exception allows distribution of the generated parser
  under other terms). Shipped as `LICENSES/glslang.LICENSE.txt` in the Windows
  package and inside the APK.

### SDL 2

- Version 2.32.8. Licence: Zlib, Copyright (C) 1997-2025 Sam Lantinga. The Java
  sources in `android/app/src/main/java/org/libsdl/app/` are unmodified copies from
  SDL's `android-project`; the licence is next to them in `LICENSE-SDL2.txt`.

### Rust crates

Generated with `tools/licenses/rust_licenses.py` (crates are used unmodified).

Windows launcher (`launcher/`, target `x86_64-pc-windows-msvc`):

- **MIT OR Apache-2.0** (and equivalent dual/triple licences): eframe, egui, egui_extras,
  epaint, emath, ecolor, egui-winit, egui_glow, winit, glow, glutin, accesskit,
  serde, serde_json, toml, sha2, aes, ctr, cbc, hex, chrono, rfd, image, png,
  zune-jpeg, zip, flate2, miniz_oxide, dirs, windows, windows-sys, bytemuck,
  arboard and their transitive dependencies.
- **Apache-2.0**: ab_glyph, ab_glyph_rasterizer, accesskit_winit, glutin, glutin-egl-sys, glutin_wgl_sys and others.
- **MIT**: winresource (build only), mime_guess2, memoffset, generic-array, com and others.
- **(MIT OR Apache-2.0) AND OFL-1.1 AND LicenseRef-UFL-1.0**: epaint_default_fonts
  (bundles the Ubuntu font and Noto/Emoji fonts under the OFL / Ubuntu Font Licence).
- **Unicode-3.0**: icu_* crates, unicode-ident.
- **BSL-1.0**: clipboard-win, error-code. **ISC**: libloading. **CC0-1.0**: hexf-parse.
- **Zlib**: foldhash, zlib-rs. **MPL-2.0**: option-ext (unmodified; source at crates.io).
- **Unlicense OR MIT**: memchr, termcolor, winapi-util, byteorder-lite.

Android preparation library (`android/prepffi`, target `aarch64-linux-android`):
aes, ctr, cbc, cipher, sha2, digest, hex, serde, serde_json, flate2, miniz_oxide,
crc32fast, libc, hashbrown, indexmap and related crates (**MIT OR Apache-2.0**);
zip, simd-adler32, generic-array (**MIT**); zopfli (**Apache-2.0**); memchr
(**Unlicense OR MIT**).

Run the script for the exact, versioned list of any build.

### Not redistributed

- **Microsoft Visual C++ Redistributable** (`vcruntime140.dll`, `vcruntime140_1.dll`,
  `msvcp140.dll`): required by the Windows runtime, installed by the user from
  Microsoft. Not included in the package.
- **Build tools** (not shipped): LLVM/Clang (Apache-2.0 with LLVM exception), CMake
  (BSD-3-Clause), Ninja (Apache-2.0), Python (PSF), Rust toolchain (MIT/Apache-2.0),
  Android SDK/NDK (Android Software Development Kit License), Gradle and the Android
  Gradle Plugin (Apache-2.0), Eclipse Temurin JDK (GPL-2.0 with Classpath Exception),
  Vulkan SDK.
- **Research tools** used during development and not shipped: Ghidra (Apache-2.0),
  RPCS3 (GPL-2.0) as a behavioural reference.

## About "Vekna"

The release request credited a project called "Vekna". We could not find a project
by that name related to this work. The closest match, cited throughout the renderer
code, is **Project Vekta** (MIT, linked above), and we credit it on that basis.
If a different project was meant, please open an issue so the credit can be fixed.
