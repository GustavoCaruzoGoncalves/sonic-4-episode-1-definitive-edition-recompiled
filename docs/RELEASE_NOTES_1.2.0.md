Mods, classic physics, the textures and the Sonic of the phone versions, levels of the prototype, the US, Japanese and Asian editions, and the correction of
the **stutter on Android and Nintendo Switch**. For Windows, Linux, Android and Nintendo Switch. Saves, settings and the imported game stay.

It contains no game files. You need your own copy of the PlayStation 3 game: the `.pkg` and its `.rap` of the European edition (`NPEB00153`), or one of
the other three editions [below](#what-changed).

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

Step by step: [installation](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.0/README.md#installation), also in 15 other languages.

# What changed

### New

- **Mods.** Mods of the PC version install as they are, from a ZIP, RAR or 7-Zip file, in *Settings > Mods*: textures, models, animations, effects,
  music, sounds and changes of the physics. Shaders and programs of the PC version cannot be used. [How it works](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.0/docs/MODS.md)
- **Tools to make your own mods**, with options, scripts in Lua and a check before you share them. The launcher creates and packs them, and a
  [guide](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.0/docs/MAKE_A_MOD.md) makes three of them step by step.
- **Classic physics**, off by default. *Sonic Mania* follows its rules exactly; *Adapted* has the same momentum at the speed of this game.
- **Run with Arms Back.** At top speed Sonic throws his arms behind him. On every run, only at top speed, or never.
- **Phone Version Textures**: the painted textures of the iPhone, iPad and Android versions, for everything or only for the characters. You need your
  own `.ipa` (1.5.2) or `.obb` (1.5.0).
- **Classic iPhone Sonic**: the simpler model of the first iPhone version, with its own animations. You need your own copy of that version.
- **Beta Levels**, off by default: Casino Street Act 2 as a pinball act and Lost Labyrinth Act 2 as a mine cart act, as in the prototype of February 2010 (#8).
  You need your own copy of the prototype.
- **US (`NPUB30127`), Japanese (`NPJB00035`) and Asian (`NPHB00187`) editions**, with every feature of the European one: mods, physics, account and
  rankings included. They were sold as a trial, which the *Unlock Key* package of the same edition and its `.rap` turn into the full game.
- **RecompLauncher**: a Mods tab, more settings, the four editions, and the trophies of the game.
- The launcher announces what comes next: Episode II.

Results with mods, Beta Levels or classic physics are not sent to the online rankings.

### Fixed

- **Nintendo Switch: importing a ZIP stopped the console for minutes**, without network or buttons. The same correction covers mods, the textures and
  the update of the launcher.
- **Android and Nintendo Switch: stutter each time something new appeared**, although the counter said 60 FPS.
- **Android: black picture with the sound playing**, on phones whose driver keeps more than 8 pictures ready for the screen, as a Mali-G615 does.
- **Android: black picture after leaving the game and coming back.**
- **The picture could freeze for good in heavy scenes**, such as the piston room of the last stage. On every platform.

# What was tested

These are the checks made on this version, so they name few acts. Of the Beta Levels, only the start was played.

| | Windows | Linux | Android | Switch |
|---|---|---|---|---|
| Import of the game, menus and Splash Hill 1 | yes, **under Wine only** | yes (AppImage) | yes, on a Moto G9 Play and a Moto G42 | yes, four editions, on a V1 |
| Each new option, played in an act | yes, **under Wine only** | yes | yes, on the Moto G9 Play | yes |

- The four editions passed the same checks on Linux: every ability, the classic physics compared step by step with its reference, a mod, the
  phone textures, the Classic iPhone Sonic, both Beta Levels, and Splash Hill 1 to the goal with trophies and rankings.
- **The Japanese and Asian editions were tested only as trials**: there was no unlock key to test the full game with.
- The rankings were tested with a server of our own, not with the official one.
- The Windows installer, `.deb` and `.rpm` were built and not run. Updating over 1.1.2 was not tried in this round; the APK has the same signature as 1.1.2.

# Known limitations

- Mods that replace the programs or the shaders of the PC version cannot work here.
- The black picture with sound was corrected without the phone of the report, a Mali-G615. Please tell us how it went.
- Windows was tested under Wine, not on a Windows PC. Reports are welcome.
- Android and Nintendo Switch keep one edition of the game at a time: importing another one replaces it.
- Cheaper phones run below 60 FPS.
- Android and Nintendo Switch: thin horizontal lines can appear in the water of the map. They were there in earlier versions too.
- Nintendo Switch: with the textures of the phone version, the first start of the game takes some minutes to prepare them.
- Switch: only the first model (V1) was tested, and not in a real dock.
- The new translations were not reviewed by native speakers.

More in [DEVELOPMENT_STATUS.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.0/DEVELOPMENT_STATUS.md). Check your download with `SHA256SUMS.txt`.

Thanks to everyone who reported problems.

Fan project, not affiliated with SEGA, Sonic Team, Sony or Nintendo. Credits and licences: [THIRD_PARTY_NOTICES.md](https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/v1.2.0/THIRD_PARTY_NOTICES.md).
