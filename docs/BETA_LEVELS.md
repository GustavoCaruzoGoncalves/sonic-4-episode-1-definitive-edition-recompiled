# Beta Levels

An option, off by default, that plays two acts as they were in the prototype of February 9, 2010:

| Act | Final game | Prototype |
| --- | --- | --- |
| Casino Street, Act 2 | Road of Cards | a pinball act: Sonic is a ball from the start |
| Lost Labyrinth, Act 2 | World of Darkness, with a torch | a mine cart act |

It works the same on Windows, Linux, Android and Nintendo Switch.

## What the player needs

Their own copy of the prototype, `EP0177-NPEB00153_00-SONICDL000000000.pkg`, or a ZIP with it. Nothing of the prototype comes with
this project, and there are no links to it.

*Gameplay > Beta Levels > Choose Prototype File* reads twelve map files from it, checks them and keeps them in the `BetaLevels` folder of the
launcher's data (33 MB). The package itself is not kept or changed. *Remove Maps* deletes that folder.

## How it works

1. `prep/src/prototype.rs` reads the package. It is a debug package, so no platform key is needed.
2. `launcher/src/beta_levels.rs` takes `G_ZONE2/MAP` and `G_ZONE3/MAP` of Act 2 out of its archive.
3. `l10n/src/overlay.rs` adds them as `G_BETA2/MAP` and `G_BETA3/MAP`. The game sees a longer `data.cpk` with twelve more files; the file
   on disk is never changed. The same patch file has the texts of the chosen language.
4. The launcher sets `SONIC4_BETA_LEVELS=1` only if that worked. If not, it says so and the final acts are played.
5. `runtime/common/beta_levels/guest_hooks.cpp` points the file list of the two acts to the new names. The other acts of the same zones
   keep the final maps.

Everything the maps place still exists in the final game. What the final game had lost are the rules of these acts:

- Casino Street 2 starts with Sonic as a ball, also after a retry and when Super Sonic ends, and gives the normal Sonic back at the goal.
- Lost Labyrinth 2 has no darkness, and its scenery is drawn everywhere.

The cart has no engine. Left and right on the D-pad or the stick, or leaning a controller or phone with a motion sensor, turn the whole act, and the cart
rolls down the rails to either side. Jump works as on foot. Lean too far and it tips over. This is how the prototype plays it: its code turns "down" with the
sensor, and the retail game kept everything that follows that angle except what turns it, the rolling, and the camera (`runtime/common/beta_levels/guest_hooks.cpp`).
The prototype only listens to the sensor; the buttons and the stick are an addition.

## What is different from what players may expect

- **There is no ending at 100,000 points.** Neither the code nor the data of this prototype has such a rule, so none was made up. The act
  ends at the goal.
- The title card still shows the subtitle of the final act.
- The results of these two acts are not sent to the online rankings, neither at the end of the act nor later from the game's Rankings screen.
  The records kept in the save are the same as those of the final acts.

## Tests

```bash
cargo test --manifest-path prep/Cargo.toml prototype
S4_PROTOTYPE=<package or ZIP> cargo test --manifest-path launcher/Cargo.toml --lib beta
S4_CPK=<data.cpk> cargo test --release --manifest-path l10n/Cargo.toml
```
