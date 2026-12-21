# Installation — Sonic 4 Recompiled Beta

This is a **Beta** and is still in development. It does not include game files, RAP licences or keys.

You need your own legal copy of *Sonic the Hedgehog 4: Episode I* (EU, `NPEB00153`): the `.pkg` and the `.rap`.

Personal data stays separate from the program:

| System | User data |
|---|---|
| Linux | `~/.local/share/Sonic4Recomp` (or `$XDG_DATA_HOME/Sonic4Recomp`) |
| Windows | `%LOCALAPPDATA%\Sonic4Recomp` |
| Android | the app's private storage |

Updating or uninstalling the launcher **does not delete** settings, the game library, saves, cache or language.

## Linux portable

1. Download `Sonic4-Recompiled-Linux-x86_64-Portable-v0.9.0-beta.2.tar.gz`.
2. Extract it and run `Sonic4RecompLauncher`.
3. If the game does not start, run `./check-deps.sh`.

## Linux AppImage

```bash
chmod +x Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.2.AppImage
./Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.2.AppImage
```

## Linux Debian / Ubuntu / Mint

```bash
sudo apt install ./Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.2.deb
```

The launcher appears in the menu as **Sonic 4 Recompiled**.

Dependencies: `libsdl2-2.0-0`, `libvulkan1`, `libgl1`, `libopengl0`, `libspirv-cross-c-shared0`.

Uninstall:

```bash
sudo apt remove sonic4-recompiled
```

## Linux Fedora

```bash
sudo dnf install ./Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.2.rpm
```

Dependencies: `SDL2`, `vulkan-loader`, `mesa-libGL`, `spirv-cross`.

## Windows portable

Extract `Sonic4-Recompiled-Windows-x64-Portable-v0.9.0-beta.2.zip` and open `Sonic4RecompLauncher.exe`.

## Windows installer

Run `Sonic4-Recompiled-Windows-x64-Setup-v0.9.0-beta.2.exe`. Installation is per-user, into `%LOCALAPPDATA%\Programs\Sonic4Recomp`, with a Start-menu shortcut. Uninstall removes the program and keeps `%LOCALAPPDATA%\Sonic4Recomp`.

## Android

Install `Sonic4-Recompiled-Android-ARM64-v0.9.0-beta.2.apk`. Later updates need the same signature. If the signature differs, the app reports the error and **does not** uninstall the existing version.

## Import

In the launcher, choose a ZIP with PKG + RAP, or the two files separately. You do not need to provide a `.keys` file. The first import needs a network connection.

RecompLauncher can run the same import as Easy Setup. See [RECOMPLAUNCHER.md](RECOMPLAUNCHER.md).
