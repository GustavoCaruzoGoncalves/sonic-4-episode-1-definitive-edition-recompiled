# Development status

State of `1.0.0`: what exists on each platform, what was tested and how, and what is missing. "Tested" means it was
run as described here; nothing else is implied.

## Features by platform

| | Windows x64 | Linux x86-64 | Android ARM64 | Nintendo Switch |
|---|---|---|---|---|
| Package | ZIP, installer | tar.gz, AppImage, `.deb`, `.rpm` | APK | ZIP for the SD card |
| Launcher and game in 16 languages | yes | yes | yes | yes |
| Graphics | Vulkan, OpenGL | Vulkan, OpenGL | Vulkan | Vulkan (NVK) |
| Automatic graphics with benchmark | yes | yes | yes | no: 720p or 1080p by the dock |
| Ultrawide | up to 32:9 | up to 32:9 | shape of the screen | 16:9 screen |
| Performance overlay | Shift+F3 | Shift+F3 | two-finger double tap | two-finger double tap |
| Touch controls | – | – | yes | yes |
| Rumble | yes | yes | yes | yes |
| Remap, dead zone, sensitivity, vibration strength | yes | yes | yes | yes, also inside the game |
| Keyboard | yes | yes | yes | USB |
| Online account and progress sync | yes | yes | yes | yes |
| Leaderboards menu inside the game | yes | yes | yes | yes |
| Drop Dash, Peel Out, Super Sonic music option | yes | yes | yes | yes |
| *Recomp Options* inside the game | yes | yes | yes | yes |
| Update from the launcher | yes | yes | yes | yes |

## Validation of 1.0.0

Five different things, not to be confused:

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Compiled from the release source | yes | yes | yes | yes |
| Packaged and contents checked | yes | yes | yes, signed with the key of the betas | yes |
| The final package starts | yes, under Wine | yes | yes, on a Poco F7 | yes, on a V1 |
| Functional test of the final package | import, menus, Splash Hill 1, pause, sound off (Wine 9) | import, menus and Splash Hill 1 with Vulkan and with OpenGL | installed over beta.3 with data, account and achievements kept; launcher, sync, menus in Portuguese, Splash Hill 1 at 120 FPS, pause | import, launcher, online pages, menus and Splash Hill 1 at 59.9 FPS, handheld; signing in, only in a test build |
| Same features on real hardware, in builds before the final one | **never on a Windows PC** | Ryzen 7 5700X, RTX 5060 | Poco F7, Moto G52, G42 and G9 Play, Tectoy | Switch V1, handheld |

- The Linux and Windows packages were tested by importing a real PKG and RAP into an empty folder and playing with simulated
  input on a virtual display. Frame rates were not measured there.
- Automatic tests: launcher 145, preparation 13, translation 15, online client 3; the shared runtime modules (clock,
  overlay, ultrawide, icons, graphics options, automatic graphics, abilities, settings menu, leaderboard rules) all pass.
- The launcher was resized through 282 window sizes on each of its four pages.
- The same tests pass in a copy with only the public files.
- Every package was scanned for game files, keys and licences: none.

## Measured earlier, in development builds

| Device | Result, Splash Hill 1 unless noted |
|---|---|
| RTX 5060, 1440p, MSAA 4x | 59.8 FPS |
| Moto G52, automatic, 660p | 59.9 FPS |
| Moto G9 Play, automatic, 600p | 59.7 FPS |
| Moto G42, 1080p | about 43 to 45 FPS |
| Tectoy, 720p | about 47 to 50 FPS |
| Switch V1, handheld, 720p, no overclock | 59.9 FPS, also at the first boss and while the last boss explodes; the second boss was lower in an older build and was not measured again |
| Switch V1, 1080p with the clocks of the dock, on the charger, not in a dock | 59.9 FPS; 59.9 in the last boss fight, 55.0 while it explodes |

## Known limitations

- EU edition only (`NPEB00153`).
- The first import needs a network connection, for the public RPCS3 `key_vault` sources.
- Windows was tested only under Wine. Wine 9 loses key presses when the game runs slowly there; that is Wine's, not the game's.
- Windows 10 older than version 1903: the data folder must not have accents or letters of another alphabet in its path.
- Controllers were tested with virtual devices; few physical models were tried.
- Cheaper phones and old notebooks stay below 60 FPS. Mali graphics chips were not tested. On Android, thin horizontal lines
  can appear in the water of the map.
- The Leaderboards menu inside the game was only opened on a phone and on the Switch, there without an account; its list on the
  Switch and sending a result from either were not tested.
- Android at 120 FPS: a short press down in the title menu can skip several entries.
- Android: controller vibration was not felt with a real controller. The new controller settings on PC and Android were tested
  with automatic tests, not with physical controllers. They are in the launcher, not in the game's own menu.
- Switch: the USB keyboard was tested with simulated keys, not a physical one. Of the update, only the exchange of files was tested
  on the console; downloading and unpacking a new version were tested on a PC, and need a version after this one to be proved there.
- Switch: only the V1; a real dock, a single Joy-Con and the Pro Controller were not tested. The first save stops the game for
  about 3 seconds, and an effect that appears for the first time can stop it for 0.1 to 0.2 seconds.
- Translations to languages the original game lacks were not reviewed by native speakers. A few technical terms are the same as
  in English.
- Update from the launcher, tested from beta.2 to 1.0.0: the AppImage works; the Windows ZIP (under Wine) and the Linux tar.gz refuse
  the package and change nothing (fixed in the source after 1.0.0). Installer, `.deb`, `.rpm`, APK and Switch were not tested to the end.
- `.deb` and `.rpm` updates ask for the system password. An APK signed with another key cannot update an install.
- RecompLauncher Easy Setup reaches players only after the store reads the release.
