Corrections and performance for **Sonic 4: Episode I Recompiled**, on Windows, Linux, Android and Nintendo Switch.
Saves, settings and the imported game stay.

It contains no game files. You need your own copy of the PlayStation 3 EU edition (`NPEB00153`): the `.pkg` and its `.rap`.

## Updating from 1.0.0

| Package | How |
|---|---|
| Windows installer, AppImage, `.deb`, `.rpm`, Android | from the launcher, or install the new file over the old one |
| **Windows portable ZIP, Linux tar.gz** | **by hand this time**: extract the new package. 1.0.0 says *Update failed* and changes nothing |
| **Nintendo Switch** | **by hand this time**: copy the `switch` folder of the ZIP to the SD card, over the old one |

From 1.0.1 on, the portable packages and the Switch are meant to update from the launcher too.

## Which file to download

| System | File | Requirements |
|---|---|---|
| Windows | `Windows-x64-Setup` (installer) or `Windows-x64-Portable` (ZIP) | Windows 10/11 64-bit, Vulkan or OpenGL 3.3, [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) |
| Linux | `.AppImage`, `.tar.gz`, `.deb` (Debian, Ubuntu, Mint) or `.rpm` (Fedora) | x86-64, SDL2, Vulkan or OpenGL 3.3, SPIRV-Cross |
| Android | `.apk` | Android 10+, ARM64, Vulkan |
| Nintendo Switch | `Nintendo-Switch` (ZIP) | a console that already runs homebrew, with full memory |

Step by step: [installation](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.0.1/README.md#installation), also in 15 other languages.

# What changed

### Fixed

- **Android: dark or black scenery on some devices** (seen on a Moto G75, Adreno 710). 1.0.0 fixed only part of the shaders.
- **Android and Windows: Sonic kept walking, or menus kept moving, after the button was released.** With *Keyboard Controls* on, the
  end of a touch or key press could never reach the game, and short touches could be lost or repeated.
- **Android and Windows: the vertical axis of a controller's stick was inverted.** Up and down are now right.
- **Stutter with a frame limit above 60 that the device cannot keep.** Frames came 8 and 24 ms apart in turns while the counter
  still said 60. The game now shows an even 60 in that case and tries the higher limit again later. Every platform.
- **Freezes of about 2 seconds in heavy scenes**, such as the last boss, with a part of the picture lost. When the list of drawing
  commands was full at the wrong moment, it was taken for an empty one. Every platform; more likely when the device is slow.
- **Automatic graphics were turned off by changing any other setting.** Only choosing a resolution yourself leaves them now.
- Android and Switch: **L1 and R1 were missing from the touch controls.** They appear on the screens that ask for them, such as
  Leaderboards and stage selection, and nowhere else.
- Android and Switch: **a very quick touch could be lost**, more often on devices that run below 60 FPS.
- **The audio buffer setting did nothing on Android, Linux and Switch.** A larger one now keeps more sound ready, for devices
  where the sound stutters. Android part contributed by [@flaviomartil](https://github.com/flaviomartil) (#3).
- Online: achievements earned on another device were given again by the game. The launcher now brings them when it syncs.
- Android: a crash could be reported when the game closed.
- Launcher: the Controls page showed old values after a change made inside the game.
- Updates: the portable packages (Windows ZIP, Linux tar.gz) and the Switch launcher can install new versions by themselves.
- Switch: *Restore defaults* put the volumes at the wrong value.
- Linux: **the `.rpm` could not be installed on Fedora**: it asked for a `spirv-cross` package that Fedora does not have. The library is
  now in the package. (The `.rpm` of 1.0.1 was replaced on 2026-12-29, about an hour after the release, to fix this.)

### New

- Windows, Linux and Android: controller sensitivity, dead zone, inverted axes, vibration and the pause on disconnection are also in
  *Recomp Options*, inside the game, as they already were on the Switch. Buttons are remapped in the launcher.

### Performance

- Less processor time in the renderer and in vector code, on every platform.
- Android: less work for the graphics chip in full-screen copies and animated models, and shaders are saved without
  stopping the game.
- Automatic graphics can go down to 480p, from 540p, when the graphics chip cannot keep up. Contributed by
  [@flaviomartil](https://github.com/flaviomartil) (#3).
- Shorter stops when a scene loads new models: memory for them is now prepared in smaller parts.

# What was tested

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Compiled and packaged | yes | yes | yes, same signing key | yes |
| Played | yes, **under Wine only** | yes | yes, on a Moto G75 | yes, on a V1 in the hands |
| Leaderboards inside the game with an account | yes | yes | yes | yes |
| Last boss | – | – | 59.9 FPS | 59.9 FPS |

The online tests used a test server with made-up accounts.

# Known limitations

- EU edition only.
- Windows was tested under Wine, not on a Windows PC. Reports are welcome.
- Cheaper phones run below 60 FPS. No device with a Mali graphics chip was available: the stutter reported on one ([#2](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/issues/2)) may still be there.
- Leaderboards inside the game: *Friends* shows only your own result, and without an account or a connection the game goes back to the title screen without a message.
- Controller settings were tested with virtual controllers, not physical ones.
- Switch: only the first model (V1) was tested, and not in a real dock.
- Updating the Windows installer, `.deb`, `.rpm` and Android app from inside the launcher was not tested to the end before this release.
- The new translations were not reviewed by native speakers.

More in [DEVELOPMENT_STATUS.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.0.1/DEVELOPMENT_STATUS.md). Check your download with `SHA256SUMS.txt`.

Thanks to [@flaviomartil](https://github.com/flaviomartil) for the audio buffer on Android and the lower automatic resolution (#3), and to everyone who reported problems.

Fan project, not affiliated with SEGA, Sonic Team, Sony or Nintendo. Credits and licences: [THIRD_PARTY_NOTICES.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.0.1/THIRD_PARTY_NOTICES.md).
