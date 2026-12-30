# Sonic 4 Recompiled

**English** · [Português (Brasil)](docs/readme/README.pt-BR.md) · [Português (Portugal)](docs/readme/README.pt-PT.md) · [Español](docs/readme/README.es.md) · [Français](docs/readme/README.fr.md) · [Deutsch](docs/readme/README.de.md) · [Italiano](docs/readme/README.it.md) · [Nederlands](docs/readme/README.nl.md) · [Polski](docs/readme/README.pl.md) · [Русский](docs/readme/README.ru.md) · [Українська](docs/readme/README.uk.md) · [Türkçe](docs/readme/README.tr.md) · [日本語](docs/readme/README.ja.md) · [한국어](docs/readme/README.ko.md) · [简体中文](docs/readme/README.zh-CN.md) · [繁體中文](docs/readme/README.zh-TW.md)

An unofficial, fan-made native recompilation of **Sonic the Hedgehog 4: Episode I**
(PlayStation 3, EU, `NPEB00153`) for **Windows x64**, **Linux x86-64**, **Android ARM64** and, as homebrew, **Nintendo Switch**.

> **Version 1.0.1**, corrections and performance for the first stable release. What is new:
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
- Button icons of the controller you hold, button remapping, dead zone, sensitivity and vibration settings,
  a performance overlay, and touch controls on Android and Switch.
- The original motion controls of the Special Stage: with the phone, the Switch or a controller with sensors (1.1.0).
- The 12 original achievements, with notifications.
- An optional online account: friends and what they are playing, progress sync, reviews, comments and the game's own Leaderboards menu. Several accounts on one device; on the Switch, one for each user of the console.
- *Recomp Options* in the game's own Help & Options: the launcher's settings [inside the game](docs/RECOMP_OPTIONS.md).
- The optional Drop Dash and Peel Out, and the choice to keep the stage music as Super Sonic.

The platforms have the same features, apart from a few tied to the hardware; see the table in [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md).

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
- **Linux**: x86-64, SDL2, Vulkan loader, OpenGL, SPIRV-Cross. See `packaging/linux/check-deps.sh`. On Fedora use the `.rpm`, which brings SPIRV-Cross.
- **Android**: Android 10+, ARM64, Vulkan. A mid-range phone or better for 60 FPS.
- **Nintendo Switch**: a console that already runs homebrew, with full memory. Only the first model (V1) was tested.

The first import needs a network connection to fetch the public RPCS3 `key_vault`
sources. Later imports reuse the local cache.

## Installation

Everything is in one release: [**download the latest version**](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/releases/latest).
The release includes `SHA256SUMS.txt`.

### Windows

1. Download `Sonic4-Recompiled-Windows-x64-Setup-v1.0.1.exe` and run it. It installs for your user only.
   To play without installing, extract `Sonic4-Recompiled-Windows-x64-Portable-v1.0.1.zip` to a folder instead.
2. Open **Sonic 4 Recompiled** from the Start menu, or `Sonic4RecompLauncher.exe` in the folder.
3. If Windows says that a DLL is missing, install the [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

### Linux

- **Any distribution**: download `Sonic4-Recompiled-Linux-x86_64-v1.0.1.AppImage`, then
  `chmod +x Sonic4-Recompiled-Linux-x86_64-v1.0.1.AppImage` and open it.
- **Debian, Ubuntu, Linux Mint**: `sudo apt install ./Sonic4-Recompiled-Linux-x86_64-v1.0.1.deb`
- **Fedora**: `sudo dnf install ./Sonic4-Recompiled-Linux-x86_64-v1.0.1.rpm`
- **Portable**: extract `Sonic4-Recompiled-Linux-x86_64-Portable-v1.0.1.tar.gz` and open the launcher in it.

### Android

1. Download `Sonic4-Recompiled-Android-ARM64-v1.0.1.apk` on the device and open it.
2. Allow the browser or file manager to install apps when Android asks.

### Nintendo Switch (homebrew)

1. Extract `Sonic4-Recompiled-Nintendo-Switch-v1.0.1.zip`.
2. Copy its `switch` folder to the root of the SD card.
3. Open the Homebrew Menu with full memory: hold R while opening any game, not from the Album.
4. Open **Sonic 4 Launcher**. `sonic4-game.nro`, beside it, is the game that the launcher opens.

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
- On the Switch, graphics are tuned for the console and the picture is always 16:9. The Leaderboards menu opens there, but its list and sending a result were not tested with an account.
- The translations to languages the original game did not have were not reviewed by native speakers.
- Online features use a server run by the project, not PSN. Playing offline needs no account.
- The Windows ZIP, the Linux tar.gz and the Switch version of 1.0.0 cannot update by themselves: download the new one. Saves stay.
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
