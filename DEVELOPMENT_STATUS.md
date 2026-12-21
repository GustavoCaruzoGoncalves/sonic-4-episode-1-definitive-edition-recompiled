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

- `cargo test --locked --offline`: 36 tests passed.
- Portable archive rebuilt. The packaged launcher printed the RecompLauncher
  help, prepared a PKG + RAP copy, prepared a ZIP copy, rejected a missing RAP,
  and started the prepared runtime with `RECOMPLAUNCHER=1`.
- Hosted prepare wrote saves-related data, `Config/launcher_config.toml` and
  `{data}/cache`. The standalone save folder under `~/.local/share/Sonic4Recomp`
  was left unchanged.
- AppImage, `.deb` and `.rpm` were rebuilt. Each package contains
  `recomplauncher.json`. The AppImage root JSON lists the versioned AppImage
  name.
- `recomplauncher.json` passed the official schema.

### Windows packaging on this Linux host

- The Windows launcher `0.9.0-beta.2` was cross-compiled.
- Portable ZIP and NSIS installer were produced. The ZIP contains
  `recomplauncher.json` next to `Sonic4RecompLauncher.exe`.
- A clean Windows 10/11 machine or VM was **not** available. Game import and
  game execution on Windows were **not** retested in this Beta cycle.
- The packaged Windows runtime is the previously built `ps3-native-module.exe`
  from 18 Dec 2026, because this host cannot run the Windows clang-cl runtime
  build.

### Android

- Signed ARM64 APK built: `versionName 0.9.0-beta.2`, `versionCode 90002`.
- APK signature verified against the same certificate as `0.9.0-beta.1`
  (`CN=Sonic 4 Recompiled Beta`).
- The APK contains `RecompSaveDoor` and authority `com.sonic4recomp.recompsaves`.
- The Poco F7 was **not connected** during this cycle, so install,
  update-over-existing, PKG+RAP import and game start on device were **not**
  retested now.

## Known issues

- Beta, still in development.
- EU edition only.
- Online/PSN features do not work.
- First import needs network for the public RPCS3 `key_vault` sources.
- `.deb`/`.rpm` updates require package-manager authorization.
- An Android APK signed with a different key cannot update an existing install; the app does not uninstall the previous version.
- RecompLauncher Easy Setup reaches players only after the store reads this release.
