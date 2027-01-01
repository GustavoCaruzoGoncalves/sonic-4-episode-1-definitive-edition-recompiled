# Editions of other regions

The game was sold in several regions, and each one is a different program. This page says which ones
work, what differs, how the project handles it and how to add another.

## State

| Edition | Title ID | What you need | State |
|---|---|---|---|
| Europe | `NPEB00153` | `.pkg` and `.rap` | The reference. Everything in this project was made and measured on it. |
| United States | `NPUB30127` | the trial `.pkg` (free licence); for the full game, also the *Unlock Key* `.pkg` and its `.rap` | See [what was tested](#what-was-tested). |
| Japan | `NPJB00035` | the same, of that edition | Tested as a trial: no unlock key was available to test with. |
| Asia | `NPHB00187` | the same, of that edition | Tested as a trial: no unlock key was available to test with. |

Every feature of the project is in all four: online account and rankings, mods, abilities, physics, Beta Levels, the menu inside the game and trophies.

The US, Japanese and Asian games were sold as a trial that a second, small package unlocks. Until that package
is installed the game itself decides what a trial may play. The project never pretends that there is a licence:
without the unlock key, the game is told that there is none.

## What differs

Compared from the packages themselves:

- `data.cpk`, trophies, pictures and sounds are byte for byte the same in the four editions.
- `PARAM.SFO`: other IDs, other parental levels, and a title in one more language (Italian) outside Europe.
- `EBOOT.BIN`: another program. The US one shows the ESRB notice and the Japanese one its own legal notice.
  About 49 stretches of code differ and the rest moved, so nearly every address after them is another one, and the
  order of the variables in memory changes too.
- The SPU program is the same, at another place of the file.
- Licence: type 2 (needs a `.rap`) in Europe, type 3 (free) for the trials.

## How it works

The runtime is compiled from one exact program, and hooks, abilities, mods and the menu inside the game name
functions by address. So **each edition has a runtime of its own**, and never starts with that of another.

- The sources keep one address, the European one. `runtime/regions/<title ID>.json` pairs it with the address in the other
  edition. It holds numbers only, nothing of the game.
- `tools/regions/region_sources.py` makes a copy of `runtime/common` (and of `runtime/switch`) with the addresses changed, in the
  build folder. **An address without a pair stops the build**, because a wrong one would write over something else in silence.
- The European build does not use any of this: it compiles the sources as they are.
- `toc` in the map is what register `r2` holds. It has its own entry because it points past the table it is for, at
  unrelated data that moved by another distance.
- The launcher knows the editions in `launcher/src/catalog.rs`, and `prep/src/catalog.rs` has the hash of each program.

| | Runtime of another edition |
|---|---|
| Linux | `Runtime/ps3-native-<title ID>` |
| Windows | `Runtime/ps3-native-module-<title ID>.exe` |
| Android | `libmain_<title ID>.so` in the APK |
| Nintendo Switch | `sonic4-game-<title ID>.nro` |

On the computer several editions can be installed side by side; the launcher shows a choice when there are two. A phone or a
Switch holds one at a time.

### Limits

- **Online**: the account has one progress, for every edition. Two editions on one computer keep a save each and agree with the account
  each on its own, as two devices do; a trial with less progress never replaces what the account has.
- **Mods**: an address that a script computes by adding numbers is not changed to that of the edition. See [MOD_SDK.md](MOD_SDK.md).

## Building

You need the decrypted program of that edition (`sonic4-prep eboot`, see [KEYS.md](KEYS.md)).

```bash
scripts/build-linux.sh --region NPUB30127 --elf US.elf
scripts/build-windows-runtime.sh --region NPUB30127 --elf US.elf
python3 tools/regions/game_code.py --android --region NPUB30127 --elf US.elf --out build/android-aot-NPUB30127
REGIONS="NPUB30127" scripts/build-android.sh
NX_REGION=NPUB30127 NX_NATIVE=US.elf scripts/build-switch.sh
```

`REGIONS="NPUB30127 NPJB00035 NPHB00187"` makes `package-linux.sh` and `package-windows.sh` include those runtimes; `package-switch.sh` takes
every `sonic4-game-NP*.nro` in the card folder. The PowerShell build scripts make the European edition only.

## Adding an edition

1. Decrypt its program and list its functions (`ppu_loader.py` of `external/ps3recomp`, as `build-linux.sh` does; it leaves `input.functions.json` in `build/linux-aot-<title ID>/ppu`).
2. Make the map:

   ```bash
   python3 tools/regions/make_region_map.py --eu EU.elf --eu-functions EU.functions.json \
       --elf NEW.elf --functions NEW.functions.json --region NAME --title-id NPXX00000 \
       --out runtime/regions/NPXX00000.json
   ```

   Give both lists of functions: without them, functions that moved on their own are not found and the map comes out smaller.
3. Add it to `prep/src/catalog.rs` and `launcher/src/catalog.rs`.
4. Build. Each address that stops the build has to be looked at in both programs and written in `by_hand`, with the reason.
5. Run the checks below on it.

## What was tested

On 2026-12-31 and 2027-01-01, on one computer, two phones and one console. "Not run" means exactly that.

| | Europe | United States | Japan | Asia |
|---|---|---|---|---|
| Import of the real packages by the launcher | yes | yes: trial, then unlock key | yes: trial | yes: trial |
| Linux, final AppImage: import, title screen, quick menu | yes | yes | yes | yes |
| Linux: Splash Hill 1 to the goal, opened by the launcher: results, trophies | yes | yes | yes | yes |
| Linux: `play_tests.py` of the abilities, 71 checks | pass | pass | pass | pass |
| Linux: classic physics, 12 routines compared step by step with its reference | pass | pass | pass | pass |
| Linux: a mod with hooks, events, patches and calls to functions of the game | pass | pass | pass | pass |
| Linux: Classic iPhone Sonic, Phone Version Textures, both Beta Levels | yes | yes | yes | yes |
| Windows, under Wine 9: Splash Hill 1 | yes | yes | yes | yes |
| Android: import by the launcher | installed before | yes: trial, then unlock key (Moto G9 Play) | yes (Moto G9 Play) | yes (Moto G42) |
| Android: Splash Hill 1, touch controls, pause menu | Moto G9 Play | Moto G9 Play, as trial | Moto G9 Play | Moto G42 |
| Nintendo Switch | import from PKG and RAP, a saved game continued, Splash Hill 1, pause and quick menus | import, Splash Hill 1, pause and quick menus, as trial | import, Splash Hill 1, pause and quick menus | import, Splash Hill 1, pause and quick menus |

The comparisons of the Linux rows use a build with scripted play; the game code is the same as in the packages.

Progress of one account in the four editions is checked by an automatic test with a server and a database.

Not tested: the full game of the Japanese and Asian editions, for which there was no unlock key; long play in an edition other than the
European one.
