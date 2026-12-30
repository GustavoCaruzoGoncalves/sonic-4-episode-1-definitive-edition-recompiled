Corrections for **Sonic 4: Episode I Recompiled**, on Windows, Linux, Android and Nintendo Switch. Saves, settings and the imported game stay.

It contains no game files. You need your own copy of the PlayStation 3 EU edition (`NPEB00153`): the `.pkg` and its `.rap`.

# What changed

### Fixed

- **Drop Dash on the jump button:** after a spring, a flipper or a pinball slope, the button went back to the homing attack, or Sonic
  charged as a ball that could be hurt. The jump button now keeps the Drop Dash in every one of these throws. Pressing it on the exact
  step of a landing is a jump again.
- **Android: the sound was late after leaving the game and coming back.** It was late by about as long as the game had been away.
- **Linux: sound but no window on some Wayland desktops**, such as Batocera with an AMD card ([#6](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/issues/6)). The game gave up when the screen
  offered more than 64 picture formats, as screens with HDR can. The same limit is gone on Windows and Android.
- Linux: when the display system chosen first (X11 or Wayland) cannot show the picture, the game now tries the other one instead of
  running with sound and no window.

### Changed

- New look for the project logo.
- RecompLauncher: `recomplauncher.json` now says that Play opens the game itself (*Straight to Game*).

# Updating

From 1.0.1 or 1.1.0: from the launcher, or install the new file over the old one.

From 1.0.0: the Windows portable ZIP, the Linux tar.gz and the Nintendo Switch version have to be updated **by hand once**: extract the new
package, or copy the `switch` folder of the ZIP to the SD card, over the old one.

# Which file to download

| System | File | Requirements |
|---|---|---|
| Windows | `Windows-x64-Setup` (installer) or `Windows-x64-Portable` (ZIP) | Windows 10/11 64-bit, Vulkan or OpenGL 3.3, [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) |
| Linux | `.AppImage`, `.tar.gz`, `.deb` (Debian, Ubuntu, Mint) or `.rpm` (Fedora) | x86-64, SDL2, Vulkan or OpenGL 3.3, SPIRV-Cross |
| Android | `.apk` | Android 10+, ARM64, Vulkan |
| Nintendo Switch | `Nintendo-Switch` (ZIP) | a console that already runs homebrew, with full memory |

Step by step: [installation](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.1/README.md#installation), also in 15 other languages.

# What was tested

The developer has finished the whole game on all four platforms and in every released version. The table below is something else: the short last
check made on this version, which is why it names only the first act.

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Menus and Splash Hill 1 | yes, **under Wine only** (ZIP) | yes (AppImage and tar.gz) | yes, on a Moto G9 Play | yes, on a V1, 60 FPS |

- Drop Dash: springs, landing steps and the pinball slope were played automatically, before and after the correction.
- Android sound: on the Moto G9 Play, 20 seconds in the background, then back to the game.
- Linux window: on X11 and Wayland, also with a screen made to report more than 80 formats.
- The Windows installer, `.deb` and `.rpm` were built and not run.

# Known limitations

- EU edition only.
- The window correction was reproduced here by making a screen report more than 80 formats; the Batocera PC of the report was not available.
  In that report the game also showed a white screen with OpenGL. That cause is not known yet.
- Windows was tested under Wine, not on a Windows PC. Reports are welcome.
- Cheaper phones run below 60 FPS. No device with a Mali graphics chip was available.
- Switch: only the first model (V1) was tested, and not in a real dock.
- The new translations were not reviewed by native speakers.

More in [DEVELOPMENT_STATUS.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.1/DEVELOPMENT_STATUS.md). Check your download with `SHA256SUMS.txt`.

Thanks to everyone who reported problems.

Fan project, not affiliated with SEGA, Sonic Team, Sony or Nintendo. Credits and licences: [THIRD_PARTY_NOTICES.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.1/THIRD_PARTY_NOTICES.md).
