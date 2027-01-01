# Development status

State of `1.2.1`: what exists on each platform, what was tested and how, and what is missing. "Tested" means it was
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
| Remap, dead zone, sensitivity, vibration strength | yes | yes | yes | yes |
| The same controller settings inside the game | all but remapping | all but remapping | all but remapping | yes |
| Keyboard | yes | yes | yes | USB |
| Online account and progress sync | yes | yes | yes | yes |
| Account window on the title screen, friends, several games | yes | yes | yes | yes |
| Several accounts on one device | yes | yes | yes | one for each user of the console |
| Quick menu during the game | yes | yes | yes | yes |
| Motion controls of the Special Stage | controllers with sensors | controllers with sensors | phone or controller | Joy-Con, Pro Controller |
| Leaderboards menu inside the game | yes | yes | yes | yes |
| Drop Dash, Peel Out, Super Sonic music and physics options | yes | yes | yes | yes |
| *Recomp Options* inside the game | yes | yes | yes | yes |
| Run with Arms Back, classic physics, Beta Levels | yes | yes | yes | yes |
| Mods, and the tools to make them | yes | yes | yes | yes |
| Phone Version Textures, Classic iPhone Sonic | yes | yes | yes | yes |
| European, US, Japanese and Asian editions of the game | yes | yes | yes | yes |
| Update from the launcher | yes | yes | yes | yes |

## Validation of 1.2.1

What changed since 1.2.0 was checked again; the other options keep the tables of 1.2.0 below.

| | Windows (Wine 9) | Linux | Android (Moto G9 Play), test build | Switch V1, test build |
|---|---|---|---|---|
| Title screen and menus | yes | yes, AppImage, which also imported the game | yes | yes |
| Splash Hill 1 | yes, the start | yes, US edition | not in this round | not in this round |
| Cart of Lost Labyrinth (Beta Levels): still, right, left | yes | yes, four editions | yes | yes, 60 FPS |
| Sea of the map without stripes | yes | yes | yes | yes |

- The cart with the motion sensor was tested only with simulated values, on Linux. No Beta Level was played to the end.
- The Windows installer, the `.deb`, the `.rpm`, the APK and the Switch package were not run; Android and the Switch used test builds of the same code, and no update over 1.2.0 was tried.

## Validation of 1.2.0

Run with the final packages, unless noted. The four editions of the game have their own table in [docs/REGIONS.md](docs/REGIONS.md#what-was-tested).

| | Windows (Wine 9) | Linux | Android (Moto G9 Play, G42) | Switch V1 |
|---|---|---|---|---|
| Launcher imports the game and starts it | yes, ZIP, Asian edition | yes, AppImage, four editions | yes, US, Japanese and Asian editions | yes, V1, four editions |
| Title screen, menus, Splash Hill 1 | yes, four editions | yes, four editions | yes, four editions | yes, four editions |
| Quick menu | not in this round | yes, four editions | not in this round | yes, four editions |

| New option, each played in an act | Windows (Wine 9) | Linux | Android (Moto G9 Play) | Switch V1 |
|---|---|---|---|---|
| Classic physics, Sonic Mania and Adapted | yes | yes | yes | yes |
| Run with Arms Back | yes | yes | yes | yes |
| A mod from a RAR file, and one with a script | yes | yes | yes | yes |
| Phone Version Textures | yes | yes | yes | yes |
| Classic iPhone Sonic, with his way of waiting | yes | yes | yes | yes |
| Beta Levels: Casino Street 2, Lost Labyrinth 2 | yes, the start of both | yes, the start of both | yes, the start of both | yes, the start of both |

- **Android:** tested with a build of the same libraries under another package name, signed with a test key.
  The final APK has the signature of 1.1.2, but installing it over that version was not tried.
- **Switch:** the same code, built for a test folder of the card. The European edition was imported from its PKG and RAP, and the others from a ZIP.
- The last correction of the import was checked with two editions on Linux, one on Windows, one on Android and three on the Switch.
- **Online:** with a server on the test PC and a made-up account, results of Splash Hill 1 were accepted in the rankings and two trophies were registered.
  Not tested with the official server.
- **Black picture on phones with more than 8 swapchain pictures:** the correction was not tested on a Mali-G615, the GPU of the report. On Windows
  this code ran only under Wine.
- Automatic tests: launcher 175, translation and mods 53, import 19, online client 9, client with a local server 17.

## Validation of 1.1.0

Run with the final packages, unless noted. What 1.0.1 and 1.0.0 had already passed is in the next sections.

The developer has finished the whole game on all four platforms and in every released version. The tables here are the short checks of each package, and
those name the act that was used.

| | Windows (Wine 9) | Linux | Android (Poco F7) | Switch V1 |
|---|---|---|---|---|
| Launcher opens and starts the game | yes, ZIP | yes, AppImage and tar.gz | yes, APK installed over 1.0.1 | launcher, up to the choice of the user; game, yes |
| Title screen, menus, Splash Hill 1 | yes, with the keyboard | yes | yes, 90 s: 1.0.1 closed at the start on this phone (#5) | yes, 60 FPS, also a Special Stage with buttons |
| Quick menu | yes, Esc | yes, Esc | yes: to the launcher and back, and closing the game in a stage | yes, by touch |
| Account window on the title screen | not in the final package | opens, moves between pages | opens, text typed with the keyboard of the phone | not in the final build |
| Install over 1.0.1 | installer, yes | `.deb` on Ubuntu 24.04, `.rpm` on Fedora 43 (files only, not started there) | yes, data kept | not run |

- On the Switch these runs used the same code built for a test folder of the card, so as not to touch the installed game. On Windows the launcher
  started the game, and the stage was played by starting the game of the package directly.
- **Black screen on Android (#5):** 1.0.1 closed every time on a Poco F7 (Adreno 825). The cause and the correction were confirmed on it, with a
  clean install and over 1.0.1. A Moto G9 Play also ran Splash Hill 1 with the correction. The two phones of the report, a Galaxy A27 and a
  Moto G15, were not available.
- **Motion controls of the Special Stage:** played by hand on a Switch in handheld mode with the Joy-Con attached and on a Moto G75 with the
  phone's own sensors. **Not tested on real hardware:** detached Joy-Con, Pro Controller, a controller with sensors on Android, and any
  controller on Windows and Linux. Details: [docs/MOTION_CONTROLS](docs/MOTION_CONTROLS/README.md).
- **Accounts, friends and several saves:** tested with a server on the test PC and made-up accounts. With the official server, one account of
  1.0.1 synchronised after the server was updated; signing in and sending results were not tested there.
- Automatic tests: launcher 154, online client 8, server 74, and those of the shared runtime modules.

## Validation of 1.0.1

What was run with the corrections of this version. What 1.0.0 had already passed is in the next section.

| | Windows (Wine) | Linux | Android (Moto G75) | Switch V1 |
|---|---|---|---|---|
| Splash Hill 1 drawn correctly | yes | yes | yes, with the colours that were dark in 1.0.0 | yes, 59.9 FPS, handheld |
| Leaderboards inside the game, signed in | yes | yes | yes: tabs, time and score, Super Sonic, L1 and R1 | yes, in a build just before the final one |
| Results accepted by the server | records of a save, yes | records of a save, yes | yes, also right after an act | records of a save, yes; right after an act, not run |
| Last boss | not run | not run | 59.9 FPS at 1080p, with limits of 60 and 120 | 59.9 FPS in the fight and in the explosion |
| Touch: stops on release, very short touches count, one entry per touch at 120 FPS | – | – | yes | yes, with touches sent from the PC |

- The online tests used a server on the test PC with made-up accounts, not the official one. The online part of the game is the same
  as in 1.0.0; in the launcher, only the achievements of other devices changed.
- Launcher on Linux: all online pages, a save sent from one profile and received by another, and an achievement likewise.
- Achievements of another device on the Switch: writing the file was tested on the console; the whole synchronisation was not.
- Automatic tests: launcher 152, translation 11, online client 4, and those of the shared runtime modules.
- Updates: the exchange of files in the portable packages and on the Switch was corrected and tested with test packages. The three
  that cannot do it in 1.0.0 (Windows ZIP, Linux tar.gz, Switch) have to be updated by hand once.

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

- The Japanese and Asian editions could only be tested as a trial. What was tested of each edition is in [docs/REGIONS.md](docs/REGIONS.md).
- The first import needs a network connection, for the public RPCS3 `key_vault` sources.
- Windows was tested only under Wine. Wine 9 loses key presses when the game runs slowly there; that is Wine's, not the game's.
- Windows 10 older than version 1903: the data folder must not have accents or letters of another alphabet in its path.
- Controllers were tested with virtual devices; few physical models were tried.
- Cheaper phones and old notebooks stay below 60 FPS. Mali graphics chips were not tested.
- Leaderboards inside the game: names are cut at 16 characters, and without a connection the game returns to the title screen without
  a message.
- Android: the faster shaders of 1.0.1 for animated models are used only on older Adreno drivers (Vulkan below 1.2).
- The stutter reported on a Mali-G57 tablet was not reproduced: there is no device with that chip here.
- Android: controller vibration was not felt with a real controller. The new controller settings on PC and Android were tested
  with automatic tests, not with physical controllers.
- Switch: the USB keyboard was tested with simulated keys, not a physical one. Of the update, only the exchange of files was tested
  on the console; downloading and unpacking a new version were tested on a PC.
- Switch: only the V1; a real dock, a single Joy-Con and the Pro Controller were not tested. The first save stops the game for
  about 3 seconds, and an effect that appears for the first time can stop it for 0.1 to 0.2 seconds.
- Translations to languages the original game lacks were not reviewed by native speakers. A few technical terms are the same as
  in English.
- Update from the launcher: tested to the end from 1.0.1 to 1.1.0 with the AppImage, the Linux tar.gz and the Windows ZIP (in Wine), and
  from 1.0.0 to 1.0.1 with the Windows installer (in Wine). For the `.deb` and `.rpm` only the package manager's step was tested, not the
  password window. The APK was updated by installing the file; from inside the launcher, and on the Switch, it was not tested to the end.
- Fedora has no SPIRV-Cross package: the `.rpm` and the AppImage bring it, the tar.gz does not and cannot run the game there.
- `.deb` and `.rpm` updates ask for the system password. An APK signed with another key cannot update an install.
- RecompLauncher Easy Setup reaches players only after the store reads the release.
