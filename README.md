# Sonic 4 Recompiled

An unofficial, fan-made native recompilation of **Sonic the Hedgehog 4: Episode I**
(PlayStation 3, EU, `NPEB00153`) for **Windows x64**, **Linux x86-64** and **Android ARM64**.

> **Beta (`0.9.0-beta.2`).** This version is still in development. Expect bugs,
> crashes and missing features. Read [Known issues](#known-issues) and
> [CHANGELOG.md](CHANGELOG.md) before installing.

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

## What it is

The game's PowerPC (PPU) and SPU code is translated ahead of time to C/C++ and
linked against a native runtime (Vulkan or OpenGL, audio, input, saves). There is
no emulator and no JIT at run time.

| Component | Path |
|---|---|
| Windows/Linux launcher | `launcher/` |
| PKG + RAP preparation | `prep/` |
| Windows runtime | `runtime/windows/` |
| Linux runtime | `runtime/linux/` |
| Android runtime | `runtime/android/` |
| Android app | `android/` |
| Packaging | `packaging/`, `scripts/package-linux.sh`, `scripts/package-windows.sh` |

## Requirements

- Your copy of Sonic the Hedgehog 4: Episode I EU (`NPEB00153`) and its `.rap`.
- **Windows**: Windows 10/11 x64, a GPU with Vulkan or OpenGL 3.3, and the [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- **Linux**: x86-64, SDL2, Vulkan loader, OpenGL, SPIRV-Cross. See `packaging/linux/check-deps.sh`.
- **Android**: Android 10+, ARM64, Vulkan.

The first import needs a network connection to fetch the public RPCS3 `key_vault`
sources. Later imports reuse the local cache.

## Download

Beta builds are published as a single prerelease on the [Releases](../../releases) page.

### Linux

- `Sonic4-Recompiled-Linux-x86_64-Portable-v0.9.0-beta.2.tar.gz` — portable
- `Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.2.AppImage` — portable, simpler to run
- `Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.2.deb` — Debian, Ubuntu, Linux Mint
- `Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.2.rpm` — Fedora and compatible distributions

### Windows

- `Sonic4-Recompiled-Windows-x64-Portable-v0.9.0-beta.2.zip` — portable
- `Sonic4-Recompiled-Windows-x64-Setup-v0.9.0-beta.2.exe` — per-user installer

### Android

- `Sonic4-Recompiled-Android-ARM64-v0.9.0-beta.2.apk`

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

## How to play

1. Install or extract the package for your platform.
2. Open the launcher.
3. Import a ZIP with PKG + RAP, or the two files separately.
4. Wait for preparation and press **Play**.

Launcher languages: English, Português (Brasil), Português (Portugal), Español, Français, Deutsch, Italiano, 日本語, 한국어, 简体中文, 繁體中文, Русский, Nederlands, Polski, Türkçe, Українська.

## Known issues

- This is a Beta and is still in development.
- Only the EU edition (`NPEB00153`) is supported.
- Online features (Leaderboards/PSN) do not work.
- The first import needs a network connection.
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
