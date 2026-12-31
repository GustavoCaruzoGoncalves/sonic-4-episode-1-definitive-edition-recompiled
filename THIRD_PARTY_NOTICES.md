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
| [ps3-native](https://github.com/fabegalo/ps3-native) by fabegalo / ps3-native contributors | **Direct code, adapted** (vendored and modified) | BSD-3-Clause | `runtime/{windows,linux,android}/ps3-native` |
| [ps3recomp](https://github.com/sp00nznet/ps3recomp) by Ned Heller / sp00nznet | **Direct code, adapted** (vendored and modified) | MIT | `runtime/*/ps3-native/external/ps3recomp` |
| [Lua](https://www.lua.org) 5.4.9 by Lua.org, PUC-Rio | **Direct code** (statically linked, unmodified) | MIT | scripts of mods: `runtime/common/mods/lua`, all runtimes |
| [glslang](https://github.com/KhronosGroup/glslang) | **Direct code** (statically linked, unmodified) | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0; GPL-3.0 with the Bison exception for the parser skeleton | both runtimes |
| [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) | **Unmodified DLL** (`spirv-cross-c-shared.dll`, shipped next to the Windows runtime) | Apache-2.0 | Windows runtime |
| [SDL 2](https://github.com/libsdl-org/SDL) | **Direct code** (`libSDL2.so` and its Java glue, unmodified) | Zlib | Android APK, `android/app/src/main/java/org/libsdl/app`; Windows runtime (statically linked, game controllers only) |
| [Xelu's Free Controllers & Keyboard Prompts](https://thoseawesomeguys.com/prompts/) by Nicolae (Xelu) Berbece, with the 256 px exports of [haaldor/Xelu_prompts_SVG](https://github.com/haaldor/Xelu_prompts_SVG) | **Images, adapted** (resized and packed) | CC0-1.0 | button icons: `assets/controller-glyphs/`, `runtime/common/glyphs/glyph_pack.inc`, `android/app/src/main/res/raw/pad_*.png` |
| [Input Prompts](https://kenney.nl/assets/input-prompts) by Kenney | **Images, adapted** (Joy-Con SL/SR) | CC0-1.0 | same files |
| [SDL 2 controller list](https://github.com/libsdl-org/SDL) by Valve Corporation | **Data, adapted** (controller ids) | Zlib | `runtime/common/glyphs/glyph_devices.inc` |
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
  from the user's keys file; performance overlay
  replaced by `runtime/common/perf_overlay`).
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
- The Windows runtime links the same version statically, with only its controller code (`runtime/common/motion/Motion.cmake`).

### Nintendo Switch version

Linked into `sonic4-game.nro` and `sonic4-launcher.nro`. The licence texts are in `licenses/switch` and in the
`LICENSES` folder of the package.

| Project | Licence |
|---|---|
| [Mesa](https://www.mesa3d.org) 26.3.1 (NVK, EGL, OpenGL ES), adapted by [danfromtico/mesa-switch](https://github.com/danfromtico/mesa-switch) | MIT and the others listed in `mesa-NVK-LICENSE.txt` |
| [libnx](https://github.com/switchbrew/libnx) 4.12.0 | ISC |
| libdrm_nouveau (devkitPro) | MIT |
| [newlib](https://sourceware.org/newlib/), as shipped with devkitA64 | BSD and similar, `newlib-COPYING.txt` |
| libstdc++ and libgcc (GCC 15.2) | GPL-3.0 with the GCC Runtime Library Exception |
| SDL 2 (devkitPro port) | Zlib |
| glslang | as above |
| FreeType (FreeType Licence), HarfBuzz (MIT), libpng, bzip2, expat (MIT), zstd (BSD-3-Clause), zlib | see each file |

Portions of this software are copyright (c) The FreeType Project (www.freetype.org). All rights reserved.
No Nintendo SDK is used.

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
- **BSD-2-Clause**: rar-reader (`licenses/rar-reader-BSD-2-Clause.txt`). **Apache-2.0**: sevenz-rust2, lzma-rust2
  (`licenses/7z-crates-Apache-2.0.txt`). **CC0-1.0 OR MIT-0**: ppmd-rust. They open the archives of mods, on every platform.
- **Unlicense OR MIT**: memchr, termcolor, winapi-util, byteorder-lite.

Android launcher (`android/launcher`, target `aarch64-linux-android`) is built from the same
crate as the desktop launcher, without glow/glutin. It adds: wgpu, wgpu-core, wgpu-hal,
naga, ash, android-activity, ndk, ndk-sys and jni (**MIT OR Apache-2.0**); winit, spirv
and codespan-reporting (**Apache-2.0**); android-properties, ordered-float and libm
(**MIT**); moxcms and pxfm (**BSD-3-Clause OR Apache-2.0**); webpki-roots
(**CDLA-Permissive-2.0**).

Run the script for the exact, versioned list of any build.

### Launcher interface

- **Inter** and **Inter Display** (`launcher/assets/fonts`): Copyright 2016 The Inter Project
  Authors (https://github.com/rsms/inter), SIL Open Font License 1.1, `licenses/Inter-OFL.txt`.
- **Lucide** icons (outlines in `launcher/src/ui/icon_data.rs`, generated by
  `scripts/gen_icons.py`): ISC License, with portions from Feather (MIT), `licenses/Lucide-ISC.txt`.
- **pl_mpeg** by Dominic Szablewski (`launcher/native/pl_mpeg.h`, unmodified; plays the video
  behind the first page): MIT, `licenses/pl_mpeg-MIT.txt`.

### Fonts for the in-game languages

Subsets of these fonts, renamed "S4 L10n", are compiled into the launcher
(`l10n/fonts`). It draws the translated game texts with them and hands one of them to
the runtime for the trophy notification. All are under the **SIL Open Font License
1.1**, copied at the end of this file; the original licence files are in
`l10n/fonts/licenses`.

- Montserrat: Copyright 2024 The Montserrat.Git Project Authors (https://github.com/JulietaUla/Montserrat.git)
- Noto Sans: Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
- Noto Sans CJK: (c) 2014-2021 Adobe (http://www.adobe.com/)
- Russo One: Copyright (c) 2011-2012, Jovanny Lemonad (jovanny.ru), with Reserved Font Name "Russo"

The runtime reads the font with `stb_truetype` by Sean Barrett (public domain or MIT).

### Font of the performance overlay

A subset of **Inter**, Copyright 2020 The Inter Project Authors
(https://github.com/rsms/inter), is compiled into the runtimes and the launcher
(`runtime/common/perf_overlay/perf_overlay_font.h`). SIL Open Font License 1.1, in
`licenses/Inter-OFL.txt`.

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

## SIL Open Font License 1.1

```text
-----------------------------------------------------------
SIL OPEN FONT LICENSE Version 1.1 - 26 February 2007
-----------------------------------------------------------

PREAMBLE
The goals of the Open Font License (OFL) are to stimulate worldwide
development of collaborative font projects, to support the font creation
efforts of academic and linguistic communities, and to provide a free and
open framework in which fonts may be shared and improved in partnership
with others.

The OFL allows the licensed fonts to be used, studied, modified and
redistributed freely as long as they are not sold by themselves. The
fonts, including any derivative works, can be bundled, embedded, 
redistributed and/or sold with any software provided that any reserved
names are not used by derivative works. The fonts and derivatives,
however, cannot be released under any other type of license. The
requirement for fonts to remain under this license does not apply
to any document created using the fonts or their derivatives.

DEFINITIONS
"Font Software" refers to the set of files released by the Copyright
Holder(s) under this license and clearly marked as such. This may
include source files, build scripts and documentation.

"Reserved Font Name" refers to any names specified as such after the
copyright statement(s).

"Original Version" refers to the collection of Font Software components as
distributed by the Copyright Holder(s).

"Modified Version" refers to any derivative made by adding to, deleting,
or substituting -- in part or in whole -- any of the components of the
Original Version, by changing formats or by porting the Font Software to a
new environment.

"Author" refers to any designer, engineer, programmer, technical
writer or other person who contributed to the Font Software.

PERMISSION & CONDITIONS
Permission is hereby granted, free of charge, to any person obtaining
a copy of the Font Software, to use, study, copy, merge, embed, modify,
redistribute, and sell modified and unmodified copies of the Font
Software, subject to the following conditions:

1) Neither the Font Software nor any of its individual components,
in Original or Modified Versions, may be sold by itself.

2) Original or Modified Versions of the Font Software may be bundled,
redistributed and/or sold with any software, provided that each copy
contains the above copyright notice and this license. These can be
included either as stand-alone text files, human-readable headers or
in the appropriate machine-readable metadata fields within text or
binary files as long as those fields can be easily viewed by the user.

3) No Modified Version of the Font Software may use the Reserved Font
Name(s) unless explicit written permission is granted by the corresponding
Copyright Holder. This restriction only applies to the primary font name as
presented to the users.

4) The name(s) of the Copyright Holder(s) or the Author(s) of the Font
Software shall not be used to promote, endorse or advertise any
Modified Version, except to acknowledge the contribution(s) of the
Copyright Holder(s) and the Author(s) or with their explicit written
permission.

5) The Font Software, modified or unmodified, in part or in whole,
must be distributed entirely under this license, and must not be
distributed under any other license. The requirement for fonts to
remain under this license does not apply to any document created
using the Font Software.

TERMINATION
This license becomes null and void if any of the above conditions are
not met.

DISCLAIMER
THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO ANY WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT
OF COPYRIGHT, PATENT, TRADEMARK, OR OTHER RIGHT. IN NO EVENT SHALL THE
COPYRIGHT HOLDER BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
INCLUDING ANY GENERAL, SPECIAL, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL
DAMAGES, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF THE USE OR INABILITY TO USE THE FONT SOFTWARE OR FROM
OTHER DEALINGS IN THE FONT SOFTWARE.
```
