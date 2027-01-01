# Changelog

## 1.2.1

### Changed

- **Less work for the processor in every frame**, on Windows, Linux and Android: the 3D models of the game go straight to Vulkan, without writing and
  reading commands for the graphics chip of the PS3. The picture is the same. This helps when the processor is what holds the game back; where the graphics
  chip is, the frame rate stays the same and the processor works less. On by default. *Settings > Graphics > Native mesh drawing* turns it off, after a
  warning. The Nintendo Switch version has a way of its own for the same work and does not change.
- **Android**: finding out which models are outside the picture takes less time, as it already did on the Switch.

### Fixed

- **The mine cart of the Beta Levels can be steered**, on every platform. It ran to the right on its own and nothing but the jump did anything. Now it plays as
  in the prototype: left and right, or leaning a controller or phone with a motion sensor, turn the act, and the cart rolls to either side.
- **Android and Nintendo Switch: stripes on the sea of the world map.** Some textures have rows with unused space at the end, and the smaller copies of them,
  used from afar, were read without skipping it.
- **A rare stop of 2 seconds with a broken picture after it**, on every platform, when the system was busy: the thread that reads the drawing commands said it had gone
  back to the start of the queue before it wrote down where it was, and the game could write over commands not read yet.

## 1.2.0

### New

- **Beta Levels**, off by default: Casino Street Act 2 as a pinball act and Lost Labyrinth Act 2 as a mine cart act, as in the prototype of
  February 2010 ([#8](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/issues/8)). You need your own copy of the prototype; see [docs/BETA_LEVELS.md](docs/BETA_LEVELS.md).
- **US, Japanese and Asian editions** (`NPUB30127`, `NPJB00035`, `NPHB00187`), each with a runtime of its own and every feature of the European one. All
  three were sold as a trial that an *Unlock Key* package and its `.rap` turn into the full game. Several editions can be installed side by side on
  the computer. See [docs/REGIONS.md](docs/REGIONS.md).
- **Mods of the PC version**, on every platform: install them from a ZIP, RAR or 7-Zip file in *Settings > Mods*, as they are. Textures, models, animations,
  effects, music and sounds are used; the shaders and programs of the PC version are left out, but changes of its physics work. Texture packs for the WiiWare version work too. Textures can be up to twice as wide and high as the game's own; larger ones are
  made smaller, and the page says how many. The *Play* button says how far the preparation is. See [docs/MODS.md](docs/MODS.md).
- **Tools to make mods**: a mod can have options that the launcher shows, needs and conflicts with other mods, changes of the game's data, any file of the
  console version, and scripts in Lua that follow and change what happens in the game. The launcher creates, checks and packs them. The same folder still
  works in the PC version. A guide makes three mods [step by step](docs/MAKE_A_MOD.md); the reference is [docs/MOD_SDK.md](docs/MOD_SDK.md).
- **Run with Arms Back**, on every platform: at top speed Sonic throws his arms behind him, also after a Peel Out. In *Gameplay* and in the menu
  inside the game you can have it on every run, or never, for the original animation. Only the look changes; Super Sonic keeps his own
  animation. See [docs/NEW_SONIC_ABILITIES/RUN_ANIMATION.md](docs/NEW_SONIC_ABILITIES/RUN_ANIMATION.md).
- **Classic physics**, off by default, in two choices. *Sonic Mania*: Sonic runs, rolls, jumps and falls exactly by its rules, slower on level ground than
  in this game. *Adapted*: the same momentum at the speed of this game. With both he slides or falls off a wall when he is slow. Results with them are not sent to the online rankings. See [docs/CLASSIC_PHYSICS.md](docs/CLASSIC_PHYSICS.md).
- **Phone Version Textures**, on every platform: all original, mixed (Sonic, the enemies and the bosses with the painted textures of the
  phone version, and sharper item boxes), or all from the phone version. You need your own copy: the `.ipa` for iPhone and iPad, version 1.5.2,
  or the `.obb` for Android, version 1.5.0; see [docs/PHONE_TEXTURES.md](docs/PHONE_TEXTURES.md).
- **Classic iPhone Sonic**, on every platform: the simpler model of the first iPhone version, with its own animations. When he is left standing, he
  listens to music with a phone in his hand. You need your own copy of that version; see [docs/CLASSIC_SONIC.md](docs/CLASSIC_SONIC.md).
- **RecompLauncher**: a Mods tab, more settings (anti-aliasing, gameplay options), clear messages when the game cannot start, and reports of the
  game's trophies for Recomp Achievements. See [docs/RECOMPLAUNCHER.md](docs/RECOMPLAUNCHER.md).

### Fixed

- **Nintendo Switch: importing a ZIP stopped the console for minutes**, without network or buttons: the files were unpacked 8 KB at a time. Now they are
  unpacked in blocks of 1 MB, and so are mods, the textures of the phone versions, Beta Levels and the update of the launcher. The package that took more than 7 minutes takes about one.
- **Android and Nintendo Switch: stutter each time something new appeared**, although the counter said 60 FPS. There were three causes. The game loads
  the pictures of an act before it starts, but they were only made ready when first drawn, up to 60 in one frame; now they are ready before the act
  begins. And the frames followed a clock of their own that slid past the refresh of the screen, so that every 17 seconds several pictures in a row
  were shown twice or never; now they follow the screen. On Android the shader pipelines built while the game opens were also thrown away and built
  again at the first use; now they are kept. Pictures that the game loads many times are kept once, which also saves memory.
- **Android: black picture with the sound playing**, on phones with a Mali-G615 and others whose driver keeps more than 8 pictures ready for the
  screen. The game took no more than 8 and went on without a window; now it takes up to 64.
- **Android: black picture after leaving the game and coming back**, with only the touch buttons left. The game gave up when the system had not
  given it a new window yet; now it tries again until it has one.
- **The picture could freeze for good in heavy scenes**, such as the piston room of the last stage. When the graphics chip fell behind, the
  game wrote over drawing commands that had not been read yet. Every platform; more likely when the device is slow.

## 1.1.2

### Fixed

- **Android and Nintendo Switch: stutter the first time each place is seen after installing.** The packages bring a list of the game's
  shaders to prepare while it starts. The list was older than a correction of transparent objects in 1.0.0 and hardly matched any more:
  Android also had only a small part of it. The new one covers everything seen in full playthroughs.

## 1.1.1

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

## 1.1.0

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

## 1.0.1

Fixes for 1.0.0. Saves, settings and the imported game stay.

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

## 1.0.0

The first stable release. Everything below is compared with `0.9.0-beta.2`, the last version that was
published; `0.9.0-beta.3` existed only in the source and was never released.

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

### Known limitations

See [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md).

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
