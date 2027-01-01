Corrections for 1.2.0, and less work for the processor in every frame. For Windows, Linux, Android and Nintendo Switch. Saves, settings, mods and the
imported game stay.

It contains no game files. You need your own copy of the PlayStation 3 game: the `.pkg` and its `.rap` of the European edition (`NPEB00153`), or the US,
Japanese or Asian edition.

## Updating

From 1.0.1 or later: from the launcher, or install the new file over the old one.

From 1.0.0: the Windows portable ZIP, the Linux tar.gz and the Nintendo Switch version have to be updated **by hand once**: extract the new
package, or copy the `switch` folder of the ZIP to the SD card, over the old one.

## Which file to download

| System | File | Requirements |
|---|---|---|
| Windows | `Windows-x64-Setup` (installer) or `Windows-x64-Portable` (ZIP) | Windows 10/11 64-bit, Vulkan or OpenGL 3.3, [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) |
| Linux | `.AppImage`, `.tar.gz`, `.deb` (Debian, Ubuntu, Mint) or `.rpm` (Fedora) | x86-64, SDL2, Vulkan or OpenGL 3.3, SPIRV-Cross |
| Android | `.apk` | Android 10+, ARM64, Vulkan |
| Nintendo Switch | `Nintendo-Switch` (ZIP) | a console that already runs homebrew, with full memory |

Step by step: [installation](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.1/README.md#installation), also in 15 other languages.

# What changed

### Fixed

- **The mine cart of the Beta Levels can be steered**, on every platform. It ran to the right on its own and only the jump did anything. Now it plays as in
  the prototype: left and right, or leaning a controller or phone with a motion sensor, turn the act, and the cart rolls to either side. Lean too far and
  it tips over. [How it works](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.1/docs/BETA_LEVELS.md)
- **Android and Nintendo Switch: stripes on the sea of the world map.**
- **A rare stop of 2 seconds with a broken picture after it**, when the system was busy.

### Changed

- **Less work for the processor in every frame**, on Windows, Linux and Android: the 3D models go straight to Vulkan. The picture is the same. Where the
  graphics chip is what holds the game back, as on most phones, the frame rate stays the same. It is on by default; *Settings > Graphics > Native mesh
  drawing* turns it off.

What came in 1.2.0, such as mods, classic physics and the other editions, is in [its notes](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/releases/tag/v1.2.0).

# What was tested

These are the checks made on this version, so they name few acts. Of the Beta Levels, only the first half minute was played.

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Title screen, menus and Splash Hill 1 | yes, **under Wine only** | yes; the AppImage also imported the game | title screen and map, on a Moto G9 Play | title screen and map, on a V1 |
| The mine cart: still, to the right, to the left | yes, **under Wine only** | yes, four editions | yes, on the Moto G9 Play | yes, on a V1, at 60 FPS |
| The sea of the map, without stripes | yes | yes | yes, on the Moto G9 Play | yes, on a V1 |

- On Android and on the Switch these were test builds of the same code; the APK and the Switch package themselves were not run.
- On Linux the cart was also checked with the motion sensor (simulated), jumping, tipping over, losing a life and starting again. The act as the final game has
  it did not change in any step.
- The Windows installer, `.deb` and `.rpm` were built and not run. Updating over 1.2.0 was not tried in this round.

# Known limitations

- Mods that replace the programs or the shaders of the PC version cannot work here.
- The black picture with sound was corrected without the phone of the report, a Mali-G615. Please tell us how it went.
- Windows was tested under Wine, not on a Windows PC. Reports are welcome.
- Android and Nintendo Switch keep one edition of the game at a time: importing another one replaces it.
- Cheaper phones run below 60 FPS.
- Nintendo Switch: with the textures of the phone version, the first start of the game takes some minutes to prepare them.
- Switch: only the first model (V1) was tested, and not in a real dock.
- The new translations were not reviewed by native speakers.

More in [DEVELOPMENT_STATUS.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.1/DEVELOPMENT_STATUS.md). Check your download with `SHA256SUMS.txt`.

Thanks to everyone who reported problems.

Fan project, not affiliated with SEGA, Sonic Team, Sony or Nintendo. Credits and licences: [THIRD_PARTY_NOTICES.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.1/THIRD_PARTY_NOTICES.md).
