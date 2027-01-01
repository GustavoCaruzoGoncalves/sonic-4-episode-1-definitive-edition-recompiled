# Classic iPhone Sonic

An option that gives the game the Sonic of its first iPhone version: a model of few triangles, in the style of the Nintendo DS games, with its own
animations. When he is left standing, he takes out a phone and listens to music.

It is on the *Graphics* page of the launcher on Windows, Linux, Android and Nintendo Switch. It is independent of the
[Phone Version Textures](PHONE_TEXTURES.md), and both can be on.

## What the player needs

Their own copy of the first iPhone version, without "HD" in its name, as an `.ipa`. Nothing of it comes with this project, and there are no links
to it. It was made with version 1.0.

**The version and the name of the file do not matter.** The launcher looks for the model and the animations themselves, so any copy that has
them works: loose files in any folder of an `.ipa`, `.apk` or ZIP file, or one of the archives (`.dz`, `.obb`) of later versions. If something
is missing, it says so and changes nothing. The HD versions have a model with the same name and another skeleton, and are refused.

*Choose .ipa File* takes five small files out of the copy and keeps them in the `ClassicSonic` folder of the launcher's data. Nothing
in the copy is run. The option can be turned off and on, and *Remove Classic Sonic* deletes the folder. Changes count from the next start of the game.

## What changes

- Sonic and Super Sonic, with their ball, everywhere in the game: 4 models, 209 animations and their textures.
- All three ways of waiting become the one with the phone. He takes it out once and goes on dancing.

What to know:

- Some animations of the console did not exist on the phone. With the torch in Lost Labyrinth he moves as without it, and the torch stays in his
  hand. The few others stand still or use the nearest one.
- A mod that changes any file of Sonic or Super Sonic counts more, and the classic Sonic then stays out: half of each would not fit together
  ([MODS.md](MODS.md)).

## How it works

`launcher/src/classic_sonic.rs` finds the files; `l10n/src/classic.rs` checks them and makes the console's files when the game is
prepared, from the player's own game.

- **Bones.** He has 17, the console's Sonic 106. The game puts the torch and effects on a bone by its number, so the new model keeps those 106
  numbers, each fixed to the old bone that moves that part of the body. The old bones come after them, and the animations are changed to
  those numbers.
- **The phone.** The iPhone version swaps the whole model while he waits. Here both pairs of hands are in one model, on bones of their own.
  At rest the hands with the phone have no size, and the waiting animations turn the sizes round. The game's program is not changed.
  The hands are numbered right after the arm they hang from: the game goes through the tracks of an animation once, in the order of the bones.
- **Light.** He uses the console's material. His own is made for another light and leaves him too dark.

## Tests

```bash
cargo test --release --manifest-path l10n/Cargo.toml classic
cargo test --manifest-path launcher/Cargo.toml --lib classic
```

With the player's own files: `S4_IPA_OLD=<.ipa with the classic Sonic>` and `S4_IPA=<.ipa of 1.5.2>` for the launcher, and
`S4_CLASSIC=<the ClassicSonic folder>` with `S4_CPK=<data.cpk>` for `l10n`.
