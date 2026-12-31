Corrections for **Sonic 4: Episode I Recompiled**, on Windows, Linux, Android and Nintendo Switch. Saves, settings and the imported game stay.

It contains no game files. You need your own copy of the PlayStation 3 EU edition (`NPEB00153`): the `.pkg` and its `.rap`.

# What changed

### Fixed

- **Android and Nintendo Switch: stutter the first time each place is seen after installing.** The app brings a list of the game's
  shaders to prepare while it starts. That list was out of date, so many shaders were still made in the middle of the game. The new
  list covers every shader seen in full playthroughs.

On Windows and Linux only the version number changes.

# Updating

From 1.0.1 or later: from the launcher, or install the new file over the old one.

From 1.0.0: the Windows portable ZIP, the Linux tar.gz and the Nintendo Switch version have to be updated **by hand once**: extract the new
package, or copy the `switch` folder of the ZIP to the SD card, over the old one.

# Which file to download

| System | File | Requirements |
|---|---|---|
| Windows | `Windows-x64-Setup` (installer) or `Windows-x64-Portable` (ZIP) | Windows 10/11 64-bit, Vulkan or OpenGL 3.3, [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) |
| Linux | `.AppImage`, `.tar.gz`, `.deb` (Debian, Ubuntu, Mint) or `.rpm` (Fedora) | x86-64, SDL2, Vulkan or OpenGL 3.3, SPIRV-Cross |
| Android | `.apk` | Android 10+, ARM64, Vulkan |
| Nintendo Switch | `Nintendo-Switch` (ZIP) | a console that already runs homebrew, with full memory |

Step by step: [installation](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.2/README.md#installation), also in 15 other languages.

# What was tested

The developer has finished the whole game on all four platforms and in every released version. The table below is something else: the short last
check made on this version, which is why it names only the first act.

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Menus and Splash Hill 1 | yes, **under Wine only** (ZIP) | yes (AppImage and tar.gz) | yes, on a Moto G9 Play | yes, on a V1, 60 FPS |

- Android: Splash Hill 1 on the Moto G9 Play as after a first install, two runs before and three after the correction: from 58 to 59 FPS on
  average, and no shader made during play.
- Switch: Splash Hill 1 on a V1 with no shader kept, 59.9 FPS and no frame longer than 22 ms.
- The Windows installer, `.deb` and `.rpm` were built and not run.

# Known limitations

- EU edition only.
- Windows was tested under Wine, not on a Windows PC. Reports are welcome.
- Cheaper phones run below 60 FPS. No device with a Mali graphics chip was available.
- Switch: only the first model (V1) was tested, and not in a real dock.
- The new translations were not reviewed by native speakers.

More in [DEVELOPMENT_STATUS.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.2/DEVELOPMENT_STATUS.md). Check your download with `SHA256SUMS.txt`.

Thanks to everyone who reported problems.

Fan project, not affiliated with SEGA, Sonic Team, Sony or Nintendo. Credits and licences: [THIRD_PARTY_NOTICES.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.2/THIRD_PARTY_NOTICES.md).
