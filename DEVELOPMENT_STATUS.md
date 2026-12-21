# Development status

State of `0.9.0-beta.2`. This page lists what was tested, what was not, and the
known technical debt. "Tested" means it was run on the machine named here for
this Beta; nothing else is implied.

## Platforms

| | Windows x64 | Linux x86-64 | Android ARM64 |
|---|---|---|---|
| Launcher | Rust eframe/egui | Rust eframe/egui | Java |
| Distribution | Portable ZIP + per-user NSIS installer | Portable tar.gz, AppImage, `.deb`, `.rpm` | APK |
| Import | ZIP or PKG + RAP | ZIP or PKG + RAP | ZIP or PKG + RAP |
| User data | `%LOCALAPPDATA%\Sonic4Recomp` | `~/.local/share/Sonic4Recomp` | app-private storage |

All platforms are published in a single GitHub prerelease, `v0.9.0-beta.2`.

## Test results for 0.9.0-beta.2

### Linux Mint 22.3, kernel 7.0.0-44-generic, Ryzen 7 5700X, RTX 5060

- Portable archive extracted and launcher started.
- AppImage extracted and started.
- `.deb` installed, desktop file validated, launcher started from `/usr/bin/sonic4-recompiled`, reinstalled, then removed.
- Uninstall and reinstall of the `.deb` left `~/.local/share/Sonic4Recomp` unchanged.
- `.rpm` metadata and file list verified; the RPM was extracted. A native Fedora install was not available on this host.
- Dependency check found SDL2, Vulkan, OpenGL, SPIRV-Cross and ALSA.
- Updater helper replaced portable launcher/runtime files and left a user save marker untouched.
- A truncated/corrupt archive was rejected.

### Windows packaging on this Linux host

- The Windows launcher `0.9.0-beta.2` was cross-compiled.
- Portable ZIP and NSIS installer were produced.
- Under Wine, the installer installed to `%LOCALAPPDATA%\Programs\Sonic4Recomp`, the launcher started, uninstall removed the program, user data remained, and reinstall succeeded.
- A clean Windows 10/11 machine or VM was **not** available. Game import and game execution on Windows were **not** retested in this Beta cycle.
- The packaged Windows runtime is the previously built `ps3-native-module.exe` from 18 Dec 2026, because this host cannot run the Windows clang-cl runtime build.

### Android

- Signed ARM64 APK built: `versionName 0.9.0-beta.2`, `versionCode 90002`.
- APK signature verified.
- The Poco F7 was **not connected** during this cycle, so install, update-over-existing, PKG+RAP import and game start on device were **not** retested now.
- The existing phone app was not uninstalled.

## Known issues

- Beta, still in development.
- EU edition only.
- Online/PSN features do not work.
- First import needs network for the public RPCS3 `key_vault` sources.
- `.deb`/`.rpm` updates require package-manager authorization.
- An Android APK signed with a different key cannot update an existing install; the app does not uninstall the previous version.
