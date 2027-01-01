# Installation — Sonic 4 Recompiled

The packages do not include game files, RAP licences or keys.

You need your own legal copy of *Sonic the Hedgehog 4: Episode I*: the European `.pkg` (`NPEB00153`) and its `.rap`, or the US, Japanese or Asian edition ([what each one needs](REGIONS.md#state)).

Personal data stays separate from the program:

| System | User data |
|---|---|
| Linux | `~/.local/share/Sonic4Recomp` (or `$XDG_DATA_HOME/Sonic4Recomp`) |
| Windows | `%LOCALAPPDATA%\Sonic4Recomp` |
| Android | the app's private storage |
| Nintendo Switch | `/switch/Sonic4Recompiled/game` on the SD card |

Updating or uninstalling the launcher **does not delete** settings, the game library, saves, cache or language.

## Linux portable

1. Download `Sonic4-Recompiled-Linux-x86_64-Portable-v1.2.1.tar.gz`.
2. Extract it and run `Sonic4RecompLauncher`.
3. If the game does not start, run `./check-deps.sh`.

## Linux AppImage

```bash
chmod +x Sonic4-Recompiled-Linux-x86_64-v1.2.1.AppImage
./Sonic4-Recompiled-Linux-x86_64-v1.2.1.AppImage
```

## Linux Debian / Ubuntu / Mint

```bash
sudo apt install ./Sonic4-Recompiled-Linux-x86_64-v1.2.1.deb
```

The launcher appears in the menu as **Sonic 4 Recompiled**.

Dependencies: `libsdl2-2.0-0`, `libvulkan1`, `libgl1`, `libopengl0`, `libspirv-cross-c-shared0`.

Uninstall:

```bash
sudo apt remove sonic4-recompiled
```

## Linux Fedora

```bash
sudo dnf install ./Sonic4-Recompiled-Linux-x86_64-v1.2.1.rpm
```

`dnf` brings the dependencies. SPIRV-Cross, which Fedora does not have, is in the package; for that reason use the `.rpm` on Fedora,
not the AppImage or the tar.gz.

## Windows portable

Extract `Sonic4-Recompiled-Windows-x64-Portable-v1.2.1.zip` and open `Sonic4RecompLauncher.exe`.

## Windows installer

Run `Sonic4-Recompiled-Windows-x64-Setup-v1.2.1.exe`. Installation is per-user, into `%LOCALAPPDATA%\Programs\Sonic4Recomp`, with a Start-menu shortcut. Uninstall removes the program and keeps `%LOCALAPPDATA%\Sonic4Recomp`.

## Android

Install `Sonic4-Recompiled-Android-ARM64-v1.2.1.apk`. Later updates need the same signature. If the signature differs, the app reports the error and **does not** uninstall the existing version.

Coming from a beta: install over it. Saves, settings and the imported game stay.

## Nintendo Switch (homebrew)

You need a console that already runs homebrew; this project does not cover that part. Only the
first model (V1) was tested.

1. Extract `Sonic4-Recompiled-Nintendo-Switch-v1.2.1.zip` and copy its `switch` folder to the root of
   the SD card. The programs must stay in `/switch/Sonic4Recompiled`.
2. Copy your `.pkg` and `.rap` to any folder of the card.
3. Open the homebrew menu with full memory: hold **R** while starting any installed game. The album
   does not give enough memory.
4. Open **Sonic 4 Recompiled**, import the two files and press Play.

The game may not take you back to the launcher when it closes: open it again.

To update, use the Updates page of the launcher, or copy the new `switch` folder over the old one. To uninstall, delete
`/switch/Sonic4Recompiled`; the saves are in `game/gamedata` inside it.

## Import

In the launcher, choose a ZIP with PKG + RAP, or the two files separately. You do not need to provide a `.keys` file. The first import needs a network connection.

RecompLauncher can run the same import as Easy Setup. See [RECOMPLAUNCHER.md](RECOMPLAUNCHER.md).
