# Updating — Sonic 4 Recompiled

The launcher checks GitHub Releases, compares the installed version and downloads only the artifact for the format in use.

Before applying any file, the updater requires HTTPS and SHA-256. A corrupt file or a mismatched checksum is discarded.

## Linux

| Format | How it updates |
|---|---|
| Portable | Downloads the `.tar.gz`, verifies it, replaces the binaries and restarts. |
| AppImage | Downloads the AppImage, verifies it, replaces the file and keeps the executable bit. |
| `.deb` | Downloads the package, verifies it and asks for authorization (`pkexec apt-get install`). If authorization is unavailable, it shows `sudo apt install …`. |
| `.rpm` | The same flow with `dnf`. |

The updater does not write to protected directories without authorization.

## Windows

- Portable: the launcher exits, a helper replaces the files and reopens the program.
- Installed: the launcher exits and starts the verified installer. The running executable does not overwrite itself.

## Android

The app downloads the APK, checks SHA-256 and the signature, and opens the system installer. Android asks for confirmation. If the signature is incompatible, the update stops and the installed version remains.

## From a beta

The betas offer 1.0.0 like any other update. From 1.0.0 on, the launcher looks only for stable releases; experimental ones can be turned on in Settings.

## Nintendo Switch

The launcher downloads the ZIP, verifies it and replaces its files; open it again afterwards. Copying the `switch` folder of the new ZIP over the old one also works.

## From 1.0.0

The Windows ZIP, the Linux tar.gz and the Switch version of 1.0.0 cannot install an update. Do it by hand once, with the new package. From
1.0.1 on they update from the launcher.

## Preserved data

Settings, library, saves, cache and language are not part of the update package.

When the game is started from RecompLauncher, the built-in updater stays off and RecompLauncher installs later releases. See [RECOMPLAUNCHER.md](RECOMPLAUNCHER.md).
