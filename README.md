# Sonic 4 Recomp

An unofficial, fan-made static recompilation of **Sonic the Hedgehog 4: Episode I**
(PlayStation 3, EU, `NPEB00153`) for **Windows x64** and **Android ARM64**.

> **Alpha 1 (`v0.1.0-alpha.1`).** Expect bugs, crashes and missing features.
> Read [Known issues](#known-issues) and [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md)
> before reporting a problem.

This project contains **no game files, no game assets and no PlayStation 3 keys**.
To play you need your own legal copy of the game (the PSN `.pkg` and its `.rap`
licence) and your own keys file ([docs/KEYS.md](docs/KEYS.md)). Everything is
validated, decrypted and prepared locally on your device.

Not affiliated with, endorsed by or sponsored by SEGA, Sonic Team or Sony
Interactive Entertainment.

## What it is

The PS3 game's PowerPC (PPU) and SPU code is translated ahead of time to C/C++ and
linked against a native runtime that implements the PS3 system libraries
(graphics through Vulkan, audio, input, save data, file system). There is no
emulator and no JIT at run time.

| Component | Path | Notes |
|---|---|---|
| Windows launcher | `launcher/` | Rust, eframe/egui. Import wizard, settings, logs, Play. |
| Preparation library and CLI | `prep/` | Rust. PKG, RAP and NPDRM decryption with the user's keys file. |
| Windows runtime | `runtime/windows/` | ps3-native + ps3recomp (vendored, modified). |
| Android app | `android/` | Minimal launcher (Java) + SDL2 + the Android runtime (`runtime/android/`). |
| Android preparation library | `android/prepffi/` | `prep/` compiled for Android, called through JNI. |
| Tools | `tools/` | Release security scanner, licence listing. |

## Requirements

- Your own **Sonic the Hedgehog 4: Episode I** PSN package, EU edition
  (`NPEB00153`, content ID `EP0177-NPEB00153_00-SONICDL000000000`), and its `.rap`.
- Your own **keys file** in the format described in [docs/KEYS.md](docs/KEYS.md).
- **Windows**: Windows 10 or 11 x64, a GPU with a current Vulkan driver, and the
  [Visual C++ Redistributable 2015-2022 x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- **Android**: Android 10 or newer, ARM64, Vulkan. Tested devices are listed below.

## Download

Release builds are on the [Releases](../../releases) page:

- `Sonic4RecompLauncher_Windows_x64_v0.1.0-alpha.1.zip`: portable, no installer.
- `Sonic4Recomp_Android_ARM64_v0.1.0-alpha.1.apk`
- `SHA256SUMS.txt`

## Windows: getting started

1. Extract the ZIP anywhere and run `Sonic4RecompLauncher.exe`.
2. In the import wizard select your keys file, then either:
   - **Option A**: one `.zip` that contains the `.pkg` and the `.rap` (subfolders are fine), or
   - **Option B**: the `.pkg` and the `.rap` separately.
3. Wait for validation and preparation (a few seconds), then press **Play**.

Data, saves, the Vulkan cache and logs live in `%LOCALAPPDATA%\Sonic4Recomp`.

Controls: an XInput (Xbox-compatible) controller, or the keyboard while the game
window is focused:

| Key | PS3 button | Key | PS3 button |
|---|---|---|---|
| Arrow keys | D-pad | Enter | Start |
| Z | Cross | Tab | Select |
| X | Circle | Q / W | L1 / R1 |
| A | Square | 1 / 2 | L2 / R2 |
| S | Triangle | | |

The keyboard can be turned off in the launcher (Audio & Controls).

## Android: getting started

1. Install the APK.
2. On first run choose your keys file, then either one `.zip` with the `.pkg` and
   `.rap` inside, or the `.pkg` and `.rap` separately. Files are picked with the
   system file picker; the app asks for no storage permission.
3. When preparation finishes, press **Play**. Touch controls are drawn on screen;
   SDL2 game controller support is built in but was not tested for this release.

The home screen also offers re-import, replace files, view log (with copy) and
"Clear all data" (asks for confirmation; deletes the prepared game, saves and the
stored keys file).

## Tested in this release

Only what is listed here was tested for Alpha 1. Details are in
[DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md).

| Platform | Device | Result |
|---|---|---|
| Windows 10 x64 (LTSC) | desktop, NVIDIA GeForce RTX 5060 | Clean package, import (ZIP and separate files), preparation, Play, keyboard input, settings persistence, re-import keeping saves. Audio key and audio output initialised in the log. |
| Android 16 | Motorola Moto G42 (4 GB RAM) | Install, first run, ZIP import, separate-files import, Play, touch controls, short pause/resume, saves kept on re-import. |
| Android 17 (HyperOS) | Xiaomi Poco F7 (12 GB RAM) | Install, clear all data, first run, ZIP import, Play, touch controls (title, menu, Splash Hill gameplay), pause/resume. |

Not tested in this release: a physical controller on Windows, audio by ear on
any device (the logs and the Android audio service show the stream playing, but
the test devices were muted), other GPUs, other Android devices.

## Known issues

- Only the EU edition (`NPEB00153`) is supported.
- Online features (Leaderboards / PSN) do not work. The game reports that it
  cannot connect and returns to the menu.
- **Android, low-memory devices**: on the Moto G42 (4 GB RAM) Android kills the
  game process after about 10 seconds in the background, and you return to the launcher.
  Progress since the last save is lost.
- **Android**: the game is not paused automatically when you switch apps; pause it
  in the game (Start) first.
- Windows needs the Visual C++ Redistributable; the launcher warns if it is missing.
- Each re-import keeps the previous preparation in `%LOCALAPPDATA%\Sonic4Recomp\Backups`;
  delete old folders manually to free space.
- Advanced graphics options in the launcher are marked *Experimental*; they are
  passed to the runtime but were not validated one by one. The defaults are the
  tested configuration.
- Some launcher icons render as empty squares (cosmetic).

## Building

See [BUILDING.md](BUILDING.md). The runtimes contain code recompiled from the
game, so building them needs your own decrypted `EBOOT.elf`; the launcher,
the preparation library and the Android app shell build without it.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Never attach game files, keys or `.rap`
files to issues or pull requests.

## Licence

The code written for this project is under the [MIT licence](LICENSE). Vendored
third-party code keeps its own licence; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the exact scope.

## Acknowledgments

This project stands on the work of others. Relationships are described precisely
in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

- **[ps3-native](https://github.com/fabegalo/ps3-native)** (fabegalo and contributors,
  BSD-3-Clause): the AOT pipeline and native runtime this project is built on
  (vendored and modified).
- **[ps3recomp](https://github.com/sp00nznet/ps3recomp)** (sp00nznet, MIT): the PS3
  system library implementations and recompiler toolkit (vendored and modified).
- **[RPCS3](https://github.com/RPCS3/rpcs3)** (GPL-2.0): used only as a behavioural
  reference for PS3 system behaviour and ABI details. No RPCS3 code is included.
- **[Project Vekta](https://github.com/gustavomorinaga/project-vekta)** (MIT): technique
  reference for Vulkan draw batching and caching, cited in the renderer.
- **[XenonRecomp](https://github.com/hedge-dev/XenonRecomp)** and
  **[N64Recomp](https://github.com/N64Recomp/N64Recomp)**: the static recompilation
  approach that inspired ps3recomp and this project. No code is included.
- **[SDL 2](https://github.com/libsdl-org/SDL)** (Zlib), **[glslang](https://github.com/KhronosGroup/glslang)**,
  **[Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers)**, and the Rust
  crates listed in the notices.

"Sonic the Hedgehog" and "SEGA" are trademarks of SEGA Corporation. "PlayStation"
and "PS3" are trademarks of Sony Interactive Entertainment.
