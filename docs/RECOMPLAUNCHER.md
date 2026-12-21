# RecompLauncher integration

Sonic 4 Episode I Recompiled can be installed, set up and started from
[RecompLauncher](https://recomplauncher.com). The launcher reads
`recomplauncher.json` from the release, not from this repository alone.

This page describes what is implemented, what RecompLauncher itself provides,
and what still depends on a published release or on store approval.

## What is integrated

| Feature | How it works |
|---|---|
| Easy Setup | The player picks the EU PSN `.pkg` plus `.rap`, or a ZIP that contains both. No `.keys` file is requested. |
| Setup step | `Sonic4RecompLauncher --recomplauncher-prepare` decrypts and prepares the copy with no window, printing `progress` lines. |
| Play | `--recomplauncher-play` starts the prepared game and waits until it exits. Skip Easy Setup still opens the existing graphical launcher. |
| Settings | RecompLauncher edits `{data}/Config/launcher_config.toml` for display, backend, resolution, V-Sync and audio. |
| Save backups | PC saves live under `{data}/Games/NPEB00153/Prepared/state/dev_hdd0/home/00000001/savedata`. Android uses the official save door for the private save folder. |
| Player copy check | `check.ids` is `NPEB00153`. RecompLauncher reads that title ID from the PKG content ID. The prepare step also validates the PKG and RAP locally. |
| Updates | When `RECOMPLAUNCHER=1`, the built-in updater stays off. RecompLauncher installs later GitHub releases. |
| Mods | `"mods": false`. This project has no mod loader and no store page. |

The first import still needs a network connection so the preparer can fetch the
public RPCS3 `key_vault` sources. Later imports reuse the local cache under
`{data}/cache`.

## Requirements

- A legal copy of Sonic the Hedgehog 4: Episode I EU (`NPEB00153`): the `.pkg`
  and its `.rap`.
- A RecompLauncher release that actually contains `recomplauncher.json`.
  Windows and Linux portable archives ship the file next to the executable.
  The AppImage ships it at the AppDir root.
- Android uses the APK. The APK has no JSON; save backup uses the save door,
  and Easy Setup on the phone uses the PC release file.

Standalone installs keep the existing user-data folders:

| System | Standalone data |
|---|---|
| Linux | `~/.local/share/Sonic4Recomp` |
| Windows | `%LOCALAPPDATA%\Sonic4Recomp` |
| Android | the app private storage |

When RecompLauncher starts the game, `RECOMPLAUNCHER_DATA` wins and every
write stays under `{install}` and `{data}`.

## Credentials

The game integration does not use a RecompLauncher API token, webhook secret
or VirusTotal key. Do not commit those values if you add them later in the
developer panel.

Android release signing still uses `SONIC4_KEYSTORE`,
`SONIC4_KEYSTORE_PASSWORD`, `SONIC4_KEY_ALIAS` and `SONIC4_KEY_PASSWORD`.
Those values stay outside the repository.

## Release files RecompLauncher should download

| System | File |
|---|---|
| Windows | `Sonic4-Recompiled-Windows-x64-Portable-v*.zip` |
| Linux | `Sonic4-Recompiled-Linux-x86_64-v*.AppImage`. The store listing keeps one Linux file; the portable `.tar.gz` stays a standalone download and the unpack fallback if an AppImage cannot be extracted. |
| Android | `Sonic4-Recompiled-Android-ARM64-v*.apk` |

The Windows setup `.exe`, the `.deb`, the `.rpm` and `SHA256SUMS.txt` are not
RecompLauncher downloads. The store listing has to name the Beta files; the
older Alpha names no longer match the current release.

## Install and setup flow

1. RecompLauncher installs the matching release file.
2. Easy Setup asks for the `.pkg` or ZIP. A `.pkg` also asks for the `.rap`.
3. The prepare step checks the files, decrypts the package, extracts the game
   and keeps a local copy under `{data}/Games/NPEB00153` so a later rebuild
   does not need the original files again.
4. Settings are written to `{data}/Config/launcher_config.toml`.
5. Play starts the prepared runtime.

A wrong file prints `wrong-input <id> <reason>` and setup asks again. The
prepare step never uploads the PKG, RAP, EBOOT or saves.

## Updates

Standalone players keep the existing GitHub updater described in
[UPDATE.md](UPDATE.md). Inside RecompLauncher the same program refuses to
self-update, because RecompLauncher already replaces the release files and
keeps `{data}`.

A new release makes RecompLauncher run the prepare step again. If the build
stamp matches the current launcher version and the same source hash, the step
prints `progress 1 Already built` and exits.

## Save backups

RecompLauncher copies the save folder after each session. Re-preparing the
game copies existing `savedata` into the new prepared tree, so a rebuild does
not wipe saves.

Android saves stay in the app private folder
`files/dev_hdd0/home/00000001/savedata`. `RecompSaveDoor` exposes only that
folder, and only to RecompLauncher.

## Security and privacy

- PKG, RAP, decrypted game files and saves stay on the player machine.
- Logs may mention file names and truncated hashes. They do not print RAP
  bytes or key material.
- The hosted CLI accepts only the documented flags and local paths chosen by
  the player or by RecompLauncher.
- No webhook receiver is included, because this integration does not need one.

## Troubleshooting

| Symptom | What to check |
|---|---|
| Easy Setup is missing | The installed release has no `recomplauncher.json`, or the store has not yet read that release. |
| Setup asks for `.keys` | That is not this project. Cancel and use a build that ships the current JSON. |
| `.pkg` is refused | Confirm the title ID is `NPEB00153` and the matching `.rap` is selected. |
| First setup fails offline | Connect to the network once so the public `key_vault` sources can be cached. |
| Play says the game is not prepared | Run setup again. The prepare step writes `{data}/Games/NPEB00153/Prepared/self/EU_Retail.ELF`. |
| Saves are missing after a standalone install | Standalone data is still in the old user folder. Hosted installs use `{data}`. |

## Known limitations

- Only the EU edition is supported.
- Online / PSN features do not work.
- There is no verified Redump CRC list, so the JSON does not declare `dumps`.
- Mods are not supported.
- The published `v0.9.0-beta.1` binaries were built before this integration.
  Players receive Easy Setup only after a new release ships the JSON and the
  prepare/play flags.
- Android save-door support needs a newly signed APK. Signing secrets were not
  available in this workspace.
- Store listing changes for Beta filenames, Linux and the Easy Setup ticks
  depend on RecompLauncher review after the matching release is published.
