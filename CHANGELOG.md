# Changelog

## 0.9.0-beta.2 — Beta

RecompLauncher integration for the existing PKG + RAP flow.

### Added

- RecompLauncher support: `recomplauncher.json`, headless `--recomplauncher-prepare` and `--recomplauncher-play`, hosted data under `RECOMPLAUNCHER_DATA`, launcher settings, save backup paths, and the Android save door.
- When RecompLauncher starts the game, the built-in updater stays off.
- Windows, Linux and AppImage packages ship `recomplauncher.json`.

## 0.9.0-beta.1 — Beta

First public Beta distribution. The project has left the Alpha phase.

### Added

- Beta identification in the launcher, Android app, packages and documentation.
- Import with PKG + RAP only (ZIP or two separate files). No `.keys` file is requested, searched for or required.
- Linux: portable build, AppImage, `.deb` and `.rpm`, with an application-menu entry.
- Windows: portable ZIP and per-user installer.
- Android: ARM64 APK with update checks, checksum and signature verification.
- The integrated updater selects the artifact for the installed format, verifies SHA-256 and preserves user data.
- All platforms are published in a single GitHub release.

### Fixed

- The launcher no longer depends on a user-selected keys file.
- Personal data (settings, library, saves, cache and language) stays outside the install directory.

### Known issues

- This is a Beta and is still in development.
- Only the EU edition (`NPEB00153`) is supported.
- Online / PSN features do not work.
- The first import needs a network connection to fetch the public RPCS3 `key_vault` sources.
- `.deb` / `.rpm` updates ask for package-manager authorization.
- On Android, an APK signed with a different key cannot update the existing install; the app does not uninstall the previous version.

## 0.1.0-alpha.5 and earlier

Alpha development builds. See the older GitHub releases.
