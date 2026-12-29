The first stable release of **Sonic 4: Episode I Recompiled**, for Windows, Linux, Android and, for the first time, Nintendo Switch.

It contains no game files. You need your own copy of the PlayStation 3 EU edition (`NPEB00153`): the `.pkg` and its `.rap`.

## Which file to download

| System | File | Requirements |
|---|---|---|
| Windows | `Windows-x64-Setup` (installer) or `Windows-x64-Portable` (ZIP) | Windows 10/11 64-bit, Vulkan or OpenGL 3.3, [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) |
| Linux | `.AppImage`, `.tar.gz`, `.deb` (Debian, Ubuntu, Mint) or `.rpm` (Fedora) | x86-64, SDL2, Vulkan or OpenGL 3.3, SPIRV-Cross |
| Android | `.apk` | Android 10+, ARM64, Vulkan |
| Nintendo Switch | `Nintendo-Switch` (ZIP) | a console that already runs homebrew, with full memory |

Open the launcher, import your PKG and RAP, press Play. The first import needs a network connection.
On the Switch, copy the `switch` folder of the ZIP to the root of the SD card. Step by step: [installation](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.0.0/README.md#installation), also in [15 other languages](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.0.0/README.md).

**Coming from a beta?** Install over it (portable packages: extract the new one). Saves, settings and the imported game stay.

# What changed since 0.9.0-beta.2

### New

- **Nintendo Switch** (homebrew), a new platform: the game with Vulkan through NVK, and the same launcher.
  720p in the hands and 1080p in the dock, touch controls, rumble, Joy-Con and Pro Controller settings.
  On a Switch V1 in the hands: 59.9 FPS in Splash Hill 1, at the first boss and while the last boss explodes.
- **The game in 16 languages.** The original has 6. Menus, messages, tutorials, results and achievements now
  also exist in Portuguese (Brazil and Portugal), Russian, Ukrainian, Polish, Dutch, Turkish, Korean and
  Chinese (simplified and traditional), and Japanese lost its leftovers in English. The language follows the launcher.
- **Automatic graphics.** The launcher identifies the hardware, measures it with a short benchmark and chooses
  resolution and effects. While playing, the resolution can go down in heavy scenes and come back
  (Windows, Linux and Android).
- **Online account, optional.** Profile, progress sync between devices, achievements, reviews, comments and
  reports. The game's own **Leaderboards** menu works again, on a server run by the project. The *Contender*
  achievement, which needs leaderboards, can be earned.
- **Drop Dash, Peel Out and Super Sonic music**, on every platform. Drop Dash as in Sonic Mania, Peel Out as in Sonic CD, and a choice to
  keep the stage music while Super Sonic. The *Original Game* mode turns all of them off. Results made with the
  new moves do not enter the leaderboards.
- **Controller settings on every platform**: remap buttons, sensitivity, dead zone, inverted axes, vibration strength and
  a pause when the controller disconnects. On PC and Android they are in the launcher; on the Switch also inside the game.
- **Achievements**: the 12 trophies of the game, read from your own copy, unlock while you play with a notification on
  the screen, and have a page of their own in the launcher. Names and descriptions in the 16 languages. A RetroAchievements
  account can be connected; its set for this version of the game is still empty, so nothing is sent there.
- **Recomp Options inside the game**: a new entry in the game's own Help & Options, in the main menu and in the pause menu,
  with the look, sounds and controls of the original menus. Picture, quality, performance, overlay, sound, controls, gameplay and
  advanced options, about 70 on PC; each platform shows only what it has. The same settings as the launcher, which follows
  the changes. Options that need a new start of the game say so.
- **Switch: the same online features as the other platforms**, with the game's own Leaderboards menu, plus USB keyboard and
  updates installed by the launcher.
- **Switch: a warning before leaving the default graphics**, which are the ones tuned for the console.
- **Performance overlay**: FPS, frame time, CPU, GPU, memory and temperatures. Shift+F3 on PC, two-finger double tap
  on Android and Switch.
- **Ultrawide**, from 16:9 to 32:9, showing more of the stage instead of stretching it.
- **Frame limits** from 30 to 240, custom or none.
- **Button icons of your controller** in the game: Xbox, PlayStation, Nintendo, keyboard and others, detected or chosen
  among 11 styles.
- **Touch controls you can arrange**, on Android and Switch: move and resize each one during the game, choose analog stick or
  D-pad, opacity, vibration and when they hide. The messages of the game show the touch buttons instead of the PlayStation ones.
- **Five designs of touch buttons** on Android and Switch, with a new pause button in the classic one. The HUD button now follows
  the design and the opacity of the others.

### Launcher

- New look, with the official logo and a Splash Hill Zone scene behind the first page.
- Fewer options in sight; the technical ones moved to Advanced. Changes are saved by themselves.
- Pages for gameplay, online, performance overlay and controls, with real previews.
- Can be used entirely with a controller.
- Prepares the game's shaders before the first run.
- Updates: stable releases only by default; experimental ones are an option.

### Android

- The Java launcher was replaced by the same Rust launcher as the PC. It fits phones, tablets, camera cutouts and
  both orientations.
- Vulkan only. The OpenGL ES path was removed.
- The same graphics options as the PC.
- Controller vibration.
- Touch controls: show always, never or automatically, hide when a controller is used, a shortcut to show them,
  fixed or floating stick and dead zone, the same as on the Switch.
- Faster game code, sound and presentation. Measured on real devices in Splash Hill 1: Moto G52 59.9 FPS at 660p and
  Moto G9 Play 59.7 FPS at 600p with automatic settings.

### Game speed and performance

- The game always advances 59.94 steps per second. Low or high frame rates no longer change its speed.
- First-time stutter in Splash Hill Zone went from 668 ms to 33 ms on the test PC, by preparing shaders in advance.

### Fixed

- Transparent parts of objects drawn as solid, or missing, in several stages (alpha test on the wrong draw).
  It costs 3 to 5% more GPU time on PC.
- Android: the scenery and some objects were about three times too dark with Vulkan on some recent phones. Found and fixed on a
  Moto G75 (Adreno 710).
- Android: 3 of the 83 materials of the game failed to compile, and what used them was not drawn.
- Windows: the game did not start when its data folder had accents or letters of another alphabet in the path, such as a
  user folder named João or Иван. Needs Windows 10 version 1903 or newer.
- Windows and Android: turning audio off in the settings closed the game at start.
- A second controller was ignored in some cases.
- Achievement notifications: wrong characters in names, missing languages, blurred or stretched image.
- Launcher: links and buttons after a full-width button went past the edge on narrow screens.
- The `.rpm` package no longer strips the game runtime.
- Package scripts refuse to pack an old runtime or one without the online library.

### Under the hood

- Code shared by the platforms is in `runtime/common`: frame timing, ultrawide, overlay, icons, settings, online,
  abilities and the menu inside the game.
- New crates: `l10n` (translation of the game) and `online-client`.
- Windows runtime and packages can be built on Linux (`scripts/build-windows-runtime.sh`).
- The whole project builds without any file taken from the game except the player's own executable; the video
  behind the first page and the list of shaders are optional.

# What was tested

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Compiled and packaged | yes | yes | yes, same signing key as the betas | yes |
| This version was opened and played | yes, **under Wine only** | yes | yes, on a Poco F7 | yes, on a V1 in the hands |
| Earlier builds on real hardware | no Windows PC | desktop with RTX 5060 | Poco F7, Moto G52, G42, G9 Play, Tectoy | Switch V1, handheld |

# Known limitations

- EU edition only.
- Windows was tested under Wine, not on a Windows PC. Reports are welcome.
- Cheaper phones run below 60 FPS. Mali graphics chips were not tested. On Android, thin lines can appear in the water of the map.
- Drop Dash and Peel Out are **on by default**; choose *Original Game* in the Gameplay page to turn them off.
- Switch: only the first model (V1) was tested, and not in a real dock. The second boss was below 60 FPS in an older build, and there can be short stops the first time an effect appears.
- The Leaderboards menu inside the game opens on Android and Switch, but sending a result from there was not tested, nor its list on the Switch.
- Android: controller vibration was not tested with a real controller.
- Switch: a physical USB keyboard and downloading an update were not tested on the console.
- Android at 120 FPS: a short press in the title menu can skip several entries.
- **Portable packages (Windows ZIP and Linux tar.gz) cannot install updates by themselves in this version or in the betas.** They say *Update failed* and change nothing. Download the new package and open it; saves and the imported game stay. Fixed for the next version. The AppImage updates by itself (tested from beta.2). The other packages were not tested from start to end.
- The new translations were not reviewed by native speakers.
- Online features use a server run by the project and are optional.

More in [DEVELOPMENT_STATUS.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.0.0/DEVELOPMENT_STATUS.md). Check your download with `SHA256SUMS.txt`.

Fan project, not affiliated with SEGA, Sonic Team, Sony or Nintendo. Credits and licences: [THIRD_PARTY_NOTICES.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.0.0/THIRD_PARTY_NOTICES.md).
