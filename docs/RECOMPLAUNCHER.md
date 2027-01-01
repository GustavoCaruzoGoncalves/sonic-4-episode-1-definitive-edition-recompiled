# RecompLauncher integration

Sonic 4 Episode I Recompiled can be installed, set up and started from
[RecompLauncher](https://recomplauncher.com). The launcher reads
`recomplauncher.json` from the release, not from this repository alone.

This page describes what is implemented, what RecompLauncher itself provides,
and what still depends on a published release or on store approval.

## What is integrated

| Feature | How it works |
|---|---|
| Easy Setup | The player picks the PSN `.pkg` of any edition, or a ZIP. Only a European `.pkg` also needs its `.rap`. No `.keys` file is requested. |
| Setup step | `Sonic4RecompLauncher --recomplauncher-prepare` decrypts and prepares the copy with no window, printing `progress` lines. |
| Play | `--recomplauncher-play` starts the prepared game and waits until it exits. It starts with the automatic graphics and the player's online account, as from the graphical launcher. Skip Easy Setup still opens the existing graphical launcher. |
| Settings | RecompLauncher edits `{data}/Config/launcher_config.toml` for display, backend, resolution, V-Sync, anti-aliasing, audio and the gameplay options. |
| Save backups | PC saves live under `{data}/Games/<title ID>/Prepared/state/dev_hdd0/home/00000001/savedata`. Android uses the official save door for the private save folder. |
| Player copy check | `check.ids` has the four editions. RecompLauncher reads that title ID from the PKG content ID. The prepare step also validates the PKG and RAP locally. |
| Updates | When `RECOMPLAUNCHER=1`, the built-in updater stays off. RecompLauncher installs later GitHub releases. |
| Mods | The Mods tab lists the game's page on GameBanana (6595). Each mod goes in a folder of its own in `{data}/Mods` and is on from the next start; see [MODS.md](MODS.md). |
| Achievements | The game's own trophies are reported as they are earned, see [below](#achievements). |
| Exit codes | `20`: the game is not set up. `21`: it could not be started. |

The first import still needs a network connection so the preparer can fetch the
public RPCS3 `key_vault` sources. Later imports reuse the local cache under
`{data}/cache`.

## Achievements

When RecompLauncher gives an address in `RL_SESSION`, `launcher/src/recomp_channel.rs` connects to it and reports each trophy of the game with
its PlayStation 3 id (`native` messages). Trophies earned before are reported as such. While RecompLauncher shows the messages, the game does not
show its own. The session is marked as casual with *Beta Levels* on, because two acts are not those of the final game, with other physics, and with mods that change the play. Without `RL_SESSION` nothing
of this runs. The trophies in the game and in its own online service work as before.

The list has to be hosted by RecompLauncher: [recompachievements.json](recompachievements.json) is ready to be sent to its developer hub. Until
they accept it, nothing is shown there. *Contender* is not in it, because it needs the network. The set has no platinum trophy: id 0 is a normal one.

On Android the address comes with the intent. The messages can arrive only when the player leaves the game, because the system may pause the launcher
while the game is in front.

## Requirements

- A legal copy of Sonic the Hedgehog 4: Episode I, of any edition
  ([REGIONS.md](REGIONS.md)). To turn a trial into the full game, pick a ZIP
  with the trial, its *Unlock Key* `.pkg` and the `.rap`.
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
RecompLauncher downloads. The store listing has to match the names of the current release.

## Install and setup flow

1. RecompLauncher installs the matching release file.
2. Easy Setup asks for the `.pkg` or ZIP. A European `.pkg` also needs the `.rap`.
3. The prepare step checks the files, decrypts the package, extracts the game
   and keeps a local copy under `{data}/Games/<title ID>` so a later rebuild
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
| `.pkg` is refused | Confirm that its title ID is in [REGIONS.md](REGIONS.md) and, for the European one, that the matching `.rap` is selected. |
| First setup fails offline | Connect to the network once so the public `key_vault` sources can be cached. |
| Play says the game is not prepared | Run setup again. The prepare step ends by writing `{data}/Launcher/setup.json`. |
| Saves are missing after a standalone install | Standalone data is still in the old user folder. Hosted installs use `{data}`. |

## Known limitations

- There is no verified Redump CRC list, so the JSON does not declare `dumps`.
- The shaders and programs of PC mods are left out; see [MODS.md](MODS.md).
- Store listing changes for filenames, Linux and the Easy Setup ticks
  depend on RecompLauncher review after the matching release is published.
- Easy Setup, launcher settings and save backups appear for players only after
  that review accepts a release that contains `recomplauncher.json`.
