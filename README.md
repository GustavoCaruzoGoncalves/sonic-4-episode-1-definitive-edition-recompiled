# Sonic 4 Recompiled

An unofficial, fan-made native recompilation of **Sonic the Hedgehog 4: Episode I**
(PlayStation 3, EU, `NPEB00153`) for **Windows x64**, **Linux x86-64**, **Android ARM64** and, as homebrew, **Nintendo Switch**.

> **Version 1.0.0**, the first stable release. What is new since `0.9.0-beta.2`:
> [CHANGELOG.md](CHANGELOG.md). What was tested, and what was not:
> [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md).

This project **contains no game files, assets or PlayStation 3 keys**.
To play you need your own legal copy: the PSN `.pkg` and its `.rap` licence.
Import asks only for those two files, together in a ZIP or separately.
[docs/KEYS.md](docs/KEYS.md) explains why the package still needs platform
material, and that no user `.keys` file is requested.

Not affiliated with, endorsed by or sponsored by SEGA, Sonic Team or Sony
Interactive Entertainment.

Release packaging follows the same care used by projects such as
[Project Vekta](https://github.com/gustavomorinaga/project-vekta): one release,
clear install instructions, and no proprietary files.

## Features

- One launcher, with the same screens on Windows, Linux, Android and Switch, in 16 languages.
- The game itself in 16 languages: menus, messages, results and achievements.
- Resolution, anti-aliasing, anisotropic filter, aspect ratio up to 32:9 and frame limits, or automatic
  settings chosen by measuring your device.
- Game speed fixed at 59.94 steps per second, whatever the frame rate.
- Button icons of the controller you hold, a performance overlay, and touch controls on Android and Switch.
- The 12 original achievements, with notifications.
- An optional online account: progress sync, reviews, comments and the game's own Leaderboards menu.
- *Recomp Options* in the game's own Help & Options: the launcher's settings [inside the game](docs/RECOMP_OPTIONS.md).
- The optional Drop Dash and Peel Out, and the choice to keep the stage music as Super Sonic.

Not every feature exists on every platform; see the table in [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md).

## What it is

The game's PowerPC (PPU) and SPU code is translated ahead of time to C/C++ and
linked against a native runtime (Vulkan or OpenGL, audio, input, saves). There is
no emulator and no JIT at run time.

| Component | Path |
|---|---|
| Launcher (all platforms) | `launcher/`; entry points in `android/launcher` and `launcher/switch` |
| Game translation | `l10n/` |
| Online client | `online-client/`, `server/contracts/` |
| Code shared by the runtimes | `runtime/common/` |
| PKG + RAP preparation | `prep/` |
| Windows runtime | `runtime/windows/` |
| Linux runtime | `runtime/linux/` |
| Android runtime | `runtime/android/` |
| Nintendo Switch runtime | `runtime/switch/` |
| Android app | `android/` |
| Packaging | `packaging/`, `scripts/package-linux.sh`, `scripts/package-windows.sh` |

## Requirements

- Your copy of Sonic the Hedgehog 4: Episode I EU (`NPEB00153`) and its `.rap`.
- **Windows**: Windows 10/11 x64, a GPU with Vulkan or OpenGL 3.3, and the [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- **Linux**: x86-64, SDL2, Vulkan loader, OpenGL, SPIRV-Cross. See `packaging/linux/check-deps.sh`.
- **Android**: Android 10+, ARM64, Vulkan. A mid-range phone or better for 60 FPS.
- **Nintendo Switch**: a console that already runs homebrew, with full memory. Only the first model (V1) was tested.

The first import needs a network connection to fetch the public RPCS3 `key_vault`
sources. Later imports reuse the local cache.

## Download

All platforms are in one release, on the [Releases](../../releases) page.

### Linux

- `Sonic4-Recompiled-Linux-x86_64-Portable-v1.0.0.tar.gz` — portable
- `Sonic4-Recompiled-Linux-x86_64-v1.0.0.AppImage` — portable, simpler to run
- `Sonic4-Recompiled-Linux-x86_64-v1.0.0.deb` — Debian, Ubuntu, Linux Mint
- `Sonic4-Recompiled-Linux-x86_64-v1.0.0.rpm` — Fedora and compatible distributions

### Windows

- `Sonic4-Recompiled-Windows-x64-Portable-v1.0.0.zip` — portable
- `Sonic4-Recompiled-Windows-x64-Setup-v1.0.0.exe` — per-user installer

### Android

- `Sonic4-Recompiled-Android-ARM64-v1.0.0.apk`

### Nintendo Switch (homebrew)

- `Sonic4-Recompiled-Nintendo-Switch-v1.0.0.zip` — copy its `switch` folder to the SD card

The release includes `SHA256SUMS.txt`.

Full guides: [docs/INSTALL.md](docs/INSTALL.md), [docs/UPDATE.md](docs/UPDATE.md) and [docs/RECOMPLAUNCHER.md](docs/RECOMPLAUNCHER.md).

## Package formats

| Format | When to use | Personal data |
|---|---|---|
| Portable Linux/Windows | Try the build without installing | Stays in the user profile, not in the program folder |
| AppImage | Linux without a system package | Same |
| `.deb` / `.rpm` | Install into the application menu | Kept when the package is updated or removed |
| Windows installer | Start-menu shortcuts and system uninstall | `%LOCALAPPDATA%\Sonic4Recomp` remains |
| Android APK | Install on the device | App data remains when updating with the same signature |
| Switch ZIP | Copy to the SD card | In `/switch/Sonic4Recompiled/game`, kept when you copy a new version over it |

## How to play

1. Install or extract the package for your platform.
2. Open the launcher.
3. Import a ZIP with PKG + RAP, or the two files separately.
4. Wait for preparation and press **Play**.

Languages of the launcher and of the game: English, Português (Brasil), Português (Portugal), Español, Français, Deutsch, Italiano, 日本語, 한국어, 简体中文, 繁體中文, Русский, Nederlands, Polski, Türkçe, Українська.

## Known issues

- Only the EU edition (`NPEB00153`) is supported.
- The first import needs a network connection.
- The Windows build was tested under Wine, not on a Windows PC.
- Cheaper phones run below 60 FPS; Mali graphics chips were not tested.
- On the Switch, the Leaderboards menu inside the game is not connected; the rankings are in the launcher, under Online. The launcher tells you about a new version, but you copy it to the SD card yourself.
- The translations to languages the original game did not have were not reviewed by native speakers.
- Online features use a server run by the project, not PSN. Playing offline needs no account.
- `.deb`/`.rpm` updates ask for system authorization.
- On Android, a different signing key blocks the update; the app does not uninstall the previous version.

## Building

See [BUILDING.md](BUILDING.md).

```bash
./scripts/build-linux.sh --with-launcher
./scripts/package-linux.sh
```

## Licence

The code written for this project is under the [MIT licence](LICENSE). Third-party
components keep their own licences in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

"Sonic the Hedgehog" and "SEGA" are trademarks of SEGA Corporation. "PlayStation"
and "PS3" are trademarks of Sony Interactive Entertainment.
