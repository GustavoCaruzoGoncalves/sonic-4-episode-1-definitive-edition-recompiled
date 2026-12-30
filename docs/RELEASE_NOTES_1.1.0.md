The original motion controls of the Special Stage, friends and accounts inside the game, a quick menu, and the correction of the
**black screen on Android** (#5). For Windows, Linux, Android and Nintendo Switch. Saves, settings and the imported game stay.

It contains no game files. You need your own copy of the PlayStation 3 EU edition (`NPEB00153`): the `.pkg` and its `.rap`.

## Updating

From 1.0.1: from the launcher, or install the new file over the old one. If 1.0.1 closed with a black screen on your phone, its launcher still
opens and can update; installing this `.apk` over it also works.

From 1.0.0: the Windows portable ZIP, the Linux tar.gz and the Nintendo Switch version have to be updated **by hand once**: extract the new
package, or copy the `switch` folder of the ZIP to the SD card, over the old one.

## Which file to download

| System | File | Requirements |
|---|---|---|
| Windows | `Windows-x64-Setup` (installer) or `Windows-x64-Portable` (ZIP) | Windows 10/11 64-bit, Vulkan or OpenGL 3.3, [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) |
| Linux | `.AppImage`, `.tar.gz`, `.deb` (Debian, Ubuntu, Mint) or `.rpm` (Fedora) | x86-64, SDL2, Vulkan or OpenGL 3.3, SPIRV-Cross |
| Android | `.apk` | Android 10+, ARM64, Vulkan |
| Nintendo Switch | `Nintendo-Switch` (ZIP) | a console that already runs homebrew, with full memory |

Step by step: [installation](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.0/README.md#installation), also in 15 other languages.

# What changed

### New

- **The original motion controls of the Special Stage.** Tilt to turn the maze, pull up quickly to jump. Turn them on in the
  game's own *Help & Options > Settings > Special Stage controls*; they are off by default.
  - Switch: Joy-Con, attached or not, and Pro Controller.
  - Android: the phone's own sensors, or those of a controller (Android 12 or later). *Recomp Options* and the launcher choose which.
  - Windows and Linux: controllers with sensors, such as DualShock 4, DualSense and Switch Pro. Steam Input hides the sensors.
  - With the phone or the Switch in hand, less tilt is needed than on the PS3.
- Windows: DualShock 4, DualSense, Switch Pro and Joy-Con work without another program.
- **Friends.** Add players by name, see who is playing, in which act and for how long, in the launcher and in the game. Each of these
  can be hidden. The *Friends* tab of Leaderboards now shows your friends.
- **Accounts on the title screen.** Your name is there, and the account window opens from it: sign in, create an account, switch, friends,
  profile and saved games, with a controller, a keyboard or touch. Opening Leaderboards without an account leads there too.
- **Several accounts on one device** (Windows, Linux, Android), each with its own save and achievements.
- **Switch: each user of the console has a save, achievements and an online account.** The launcher asks for the user when it opens.
- **A quick menu during the game**, with the performance panel and the way back to the launcher. A stage pauses while it is open.
  - Switch: + and − together, or MENU on the screen, which also has the touch options and the controllers.
  - Android: MENU on the screen, Back, or Start and Select together.
  - Windows and Linux: Esc, or Start and Select together. Esc no longer closes the game at once.
- **Several games on one account.** A new game no longer takes the place of the old one, and nothing earned is lost.

### Fixed

- Achievements the account already has were counted and shown again on a new device.
- Leaving the game from a stage could be reported as an error (code 86).
- Windows: keys, Esc and the close button could answer seconds late when frames took longer than 16 ms.
- Switch: the safety copy of the save made before each game did not find the save. It now does, and keeps five copies per player.
- **Android: black screen, then the game closed, since 1.0.1** (#5; seen on a Poco F7, Adreno 825). The phone's graphics driver crashed on
  shaders that 1.0.1 had rewritten to be faster. They are now used only on the older Adreno drivers they were tested on.
- Android: with automatic graphics, a wrong picture was possible at the moment the resolution went down.

# What was tested

The developer has finished the whole game on all four platforms and in every released version. The table below is something else: the short last check
made on each finished package of this version, which is why it names only the first act.

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Compiled and packaged | yes | yes | yes, same signing key | yes |
| Last check of the package: menus and Splash Hill 1 | yes, **under Wine only** | yes | yes, on a Poco F7 | yes, on a V1 in the hands |
| Installed over 1.0.1 | installer, yes | `.deb` and `.rpm`, files only | yes, data kept | not run |
| Motion controls | not with a real controller | not with a real controller | yes, with the sensors of a Moto G75 | yes, in the hands, Joy-Con attached |

Accounts, friends and several saves were tested with a test server and made-up accounts.

# Known limitations

- EU edition only.
- Motion controls: detached Joy-Con, Pro Controller and controllers with sensors on Windows, Linux and Android were not tested on real hardware.
- The black screen was corrected on a Poco F7. The Galaxy A27 and the Moto G15 of the report were not available here:
  please tell us in [#5](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/issues/5) how it went.
- Windows was tested under Wine, not on a Windows PC. Reports are welcome.
- Cheaper phones run below 60 FPS. No device with a Mali graphics chip was available.
- Switch: only the first model (V1) was tested, and not in a real dock.
- The new translations were not reviewed by native speakers.

More in [DEVELOPMENT_STATUS.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.0/DEVELOPMENT_STATUS.md). Check your download with `SHA256SUMS.txt`.

Thanks to everyone who reported problems.

Fan project, not affiliated with SEGA, Sonic Team, Sony or Nintendo. Credits and licences: [THIRD_PARTY_NOTICES.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.1.0/THIRD_PARTY_NOTICES.md).
