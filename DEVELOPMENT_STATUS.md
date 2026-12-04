# Development status

State of `v0.1.0-alpha.1`. This page lists what was tested, what was not, and the
known technical debt. "Tested" means a person ran it on the device named here for
this release; nothing else is implied.

## Platforms

| | Windows x64 | Android ARM64 |
|---|---|---|
| Launcher | Rust eframe/egui, portable | Java, minimal (no settings screens) |
| Graphics | Vulkan | Vulkan |
| Audio | WASAPI (runtime cellAudio) | SDL2 audio, OpenSL ES output (runtime cellAudio) |
| Input | XInput controller, keyboard | Touch overlay, SDL2 controllers (untested) |
| Import | ZIP or PKG + RAP, user keys file | ZIP or PKG + RAP, user keys file, Storage Access Framework |
| Runtime tree | `runtime/windows/ps3-native` | `runtime/android/ps3-native` |

## Test results for Alpha 1

### Windows 10 x64 (LTSC 19045), NVIDIA GeForce RTX 5060

Passed:

- Clean portable package from `package_windows.ps1`; security scan of the folder and
  ZIP with no findings.
- First run with no previous data; selecting the keys file.
- Option A, ZIP with the PKG and RAP in nested folders: validation and preparation
  (about 3 s).
- Option B, PKG and RAP selected separately (re-import): the previous preparation
  is moved to `Backups`, saves are carried over.
- Play from the launcher: the game reaches gameplay at 60 fps, the audio key is
  accepted (`AUDIO_KEY=OK`), no blocked native calls in the log.
- Keyboard input in game (title, menus, gameplay).
- A newer bundled runtime replaces the prepared copy automatically on Play.
- Settings persist across launcher restarts.
- No performance overlay is shown (the overlay is compiled in but disabled by
  default; its hotkey needs `PS3RECOMP_OVERLAY_HOTKEY=1`).

Not tested: a physical controller (none was connected), audio by ear, other GPUs
(AMD, Intel), Windows 11, a machine without the Visual C++ Redistributable.

### Motorola Moto G42 (Android 16, 4 GB RAM)

Passed:

- APK install, first-run setup, keys file through the system picker.
- ZIP import and preparation (about 10 s).
- Separate PKG + RAP import ("Replace files"), with the existing save kept.
- Play: title, menu and Splash Hill Act 1 render; touch X, Start and D-pad work.
- Short pause/resume (Home and back within a few seconds) resumes the same game
  process.
- No performance overlay.

Failed / limitations:

- After about 10 seconds in the background Android's low-memory killer stops the
  game process; the user lands back in the launcher and unsaved progress is lost.
- Audio by ear not verified (the device's media volume was muted). Android's audio
  service showed the game's OpenSL ES player in the `started` state.

### Xiaomi Poco F7 (Android 17, HyperOS, 12 GB RAM)

Passed:

- APK install; "Clear all data" with its confirmation dialog.
- First-run setup, keys file, ZIP import and preparation (about 6 s).
- Play: title screen, main menu, new game, Splash Hill gameplay with the touch
  D-pad and buttons.
- Pause/resume after 15 s in the background: same game process, same scene.
- No performance overlay.

Not tested: separate PKG + RAP import on this device (tested on the Moto G42; the
code path is device-independent), audio by ear (media volume muted; the OpenSL ES
player was `started`), leaderboards.

## Known issues and limitations

- Only the EU edition (`NPEB00153`, EBOOT SHA-256 `d212bade…21ce`) is supported.
  The build pipeline refuses any other executable.
- **Network**: the runtime has no network stack for the game. `cellNetCtl` and the
  NP modules report "not connected", so Leaderboards fail gracefully and return to
  the menu. Trophies are only recorded locally by the runtime (not synced
  anywhere, and there is no trophy viewer).
- **Android background**: the game is not paused automatically when it leaves the
  screen, and low-memory devices kill it in the background (see above).
- **Android "Replace files"**: the old game files are removed before the new import
  runs. If that import fails, the game must be imported again (saves are kept).
- **Windows re-import** keeps every previous preparation in `Backups/`; there is no
  automatic clean-up yet.
- **Launcher graphics options**: the "Experimental" section maps to runtime
  environment variables that exist, but the options were not validated one by one.
  Interpreter shader modes and ZCull are disabled because the runtime does not
  implement them.
- Some emoji icons in the Windows launcher render as empty squares.

## Technical debt

### Two diverged runtime trees

`runtime/windows/ps3-native` and `runtime/android/ps3-native` are snapshots of the
same upstream (ps3-native `b9af46c`, ps3recomp `e85647a`) that were developed in
parallel. At this release they differ in 38 shared files (mostly
`external/ps3recomp/libs` and `external/ps3recomp/runtime`, plus the scheduler,
LLE, stop and guard code), 5 files exist only in the Windows tree and one
(`src/android_sdl_main.cpp`) only in the Android tree.

Changes made only to the Windows tree for this release:

- `cellPad.c`: keyboard input is also polled in strict-AOT builds (it was compiled
  out, so the keyboard did nothing). `PAD_NO_KEYBOARD=1` disables it. Android uses
  touch and SDL2 and does not need it.

Merging the trees into one source with platform switches is the main clean-up task
after Alpha 1.

### Reproducibility

The AOT step is deterministic: `runtime/windows/build_runtime.ps1` compares every
generated source with `runtime/windows/sonic4/expected_hashes.json` and fails on any
difference. The hashes were recorded from the tested build. Toolchain versions are
listed in [BUILDING.md](BUILDING.md).

Checked before release from a fresh clone of this repository: every AOT output
matched `expected_hashes.json`, the native build completed, and the resulting
runtime reached the title menu at 60 fps with working keyboard input. The
executable is not byte-identical to the released one (absolute build paths end up
in the binary), so compare behaviour, not the executable's hash.

### Continuous integration

GitHub Actions builds the launcher, the preparation library and the Android app
shell, and scans the tree and the APK for game files and keys. It cannot build the
game runtimes, because they need the user's decrypted executable; runtime builds
are done locally with the scripts in [BUILDING.md](BUILDING.md).

## Next steps

1. Merge the Windows and Android runtime trees.
2. Pause the game when the Android activity is paused, and reduce memory use so
   low-memory devices keep the game alive in the background.
3. Validate or remove each experimental graphics option.
4. Controller testing on Windows and Android.
5. Automatic clean-up of old backups on Windows.
