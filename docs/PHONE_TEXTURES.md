# iPhone Textures

An option that gives Sonic, the enemies and the bosses the textures of the iPhone and iPad version. They are painted with light, shadow and
detail where the PlayStation 3 version has flat colours.

It works the same on Windows, Linux, Android and Nintendo Switch.

## What the player needs

Their own copy of the iPhone and iPad version **1.5.2**, as an `.ipa` file. Nothing of that version comes with this project, and there are no
links to it.

*Graphics > iPhone Textures > Choose .ipa File* converts the textures once and keeps them in the `PhoneTextures` folder of the launcher's
data. The `.ipa` itself is not kept or changed, and nothing in it is run. The switch turns them on and off for the next start of the game,
and *Remove Textures* deletes the folder.

## What changes

57 textures. Each was compared with the one of the console, and only the better ones are taken:

- Sonic and Super Sonic, all enemies, Eggman and all bosses.
- The item boxes and the rope of Splash Hill, at twice the width and height. The extra life shows another drawing of Sonic there.
- Two pictures of bubbles in Lost Labyrinth, also at twice the size.

What stays as it is:

- **The stages.** The phone has the same paintings in a smaller size, so they would be less sharp.
- **Most effects.** Their compression on the phone leaves them blurred or blocky.
- **The ball of the fourth boss**, which the phone draws in another way.

The light changes with them. The console shades characters in steps (`..toon..` textures), and the phone does not, because its textures have the
shading painted in. Models that get these textures show them without the console's light (`painted.ini`, `nn::painted`). If a mod changes
that character, it keeps the console's light.

Two details keep the result even:

- In Casino Street the phone still has the flat Eggman. He gets the painted textures of the other zones, which are for the same model.
- An enemy of that zone has glass parts that are solid on the phone. It keeps the transparency of the console, with the phone's colours.

A mod that changes the same texture counts more ([MODS.md](MODS.md)).

## How it works

1. `launcher/src/phone_textures.rs` takes `resources.dz` out of the `.ipa`.
2. `l10n/src/mobile.rs` reads that archive (LZMA, `lzma.rs`), the archives in it and their PVR textures (PVRTC or plain pixels, `pvr.rs`),
   turns the pictures over, since they are stored the other way up, and writes them as DDS files. The list of what is taken is there too.
3. The folder has the form of a mod. `launcher/src/mods.rs` puts it after the player's mods, and `l10n/src/mods.rs` does the rest. The game
   sees a longer `data.cpk`; the file on disk is never changed.

## Tests

```bash
cargo test --release --manifest-path l10n/Cargo.toml
cargo test --manifest-path launcher/Cargo.toml --lib phone
```

With the player's own files: `S4_IPA=<.ipa>` for the launcher, and `S4_PHONE=<resources.dz>` with `S4_CPK=<data.cpk>` for `l10n`.
