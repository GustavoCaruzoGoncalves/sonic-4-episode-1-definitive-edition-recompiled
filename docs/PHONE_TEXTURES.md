# Phone Version Textures

An option that gives the game the textures of its version for iPhone, iPad and Android. Sonic, the enemies and the bosses are painted with
light, shadow and detail there, where the PlayStation 3 version has flat colours.

It is on the *Graphics* page of the launcher on Windows, Linux, Android and Nintendo Switch.

## What the player needs

Their own copy of one of these. Nothing of them comes with this project, and there are no links to them.

| System | Version | File |
| --- | --- | --- |
| iPhone and iPad | 1.5.2 | the `.ipa` |
| Android | 1.5.0 | the `.obb` (`main.6200011.com.sega.sonic4epi.obb`), or a ZIP file with it |

The `.apk` alone does not have the textures. Both versions have the same models and the same paintings, compressed in different ways, so it
does not matter which one it is.

*Choose .ipa or .obb File* converts the textures once and keeps them in the `PhoneTextures` folder of the launcher's data. The file itself is
not kept or changed, and nothing in it is run. *Remove Textures* deletes the folder.

## The three choices

They count from the next start of the game.

- **All original (PlayStation 3).** Nothing changes.
- **Mixed: the best of both.** 57 textures, each compared with the one of the console: Sonic and Super Sonic, all enemies, Eggman and all
  bosses; the item boxes and the rope of Splash Hill, at twice the width and height (the extra life shows another drawing of Sonic there);
  and two pictures of bubbles in Lost Labyrinth.
- **All from the phone version.** 744 more, for stages, decoration, objects and effects.

The stages have the same paintings on the phone, mostly at three quarters of the width and height, so they are less sharp than the console's.
That is why the mixed choice leaves them out. It also leaves out most effects, whose compression on the phone leaves them blurred or blocky.

What stays as it is even with *All from the phone version*:

- Menus and the display during the game, which have touch buttons and texts of their own on the phone.
- Textures without a match that is certain. The phone packs the stages in large sheets, and some pieces are not in them or are drawn in
  another way, like the ball of the fourth boss. Since the paintings are the same, they fit beside the others.
- The shape of transparent parts of the stages, so that edges stay where the console's models need them.

The light changes with them. The console shades characters in steps (`..toon..` textures), and the phone does not, because its textures have the
shading painted in. Models that get these textures show them without the console's light (`painted.ini`, `nn::painted`). If a mod changes
that character, it keeps the console's light.

Two details keep the result even:

- In Casino Street the phone still has the flat Eggman. He gets the painted textures of the other zones, which are for the same model.
- An enemy of that zone has glass parts that are solid on the phone. It keeps the transparency of the console, with the phone's colours.

A mod that changes the same texture counts more ([MODS.md](MODS.md)).

## How it works

1. `launcher/src/phone_textures.rs` takes `resources.dz` out of the `.ipa`, or the `.obb`, which is an archive of the same kind.
2. `l10n/src/mobile.rs` reads that archive (LZMA, `lzma.rs`, or stored pieces), the archives in it and their PVR textures (PVRTC, ETC1 or
   plain pixels, `pvr.rs`), and writes them as DDS files. The pictures are stored the other way up, so they are turned over.
3. The list of the mixed choice is in `mobile.rs`; the other one, with the place of each piece in its sheet, in `mobile_rest.txt`. They
   become the folders `best` and `rest`.
4. The folders have the form of mods. `launcher/src/mods.rs` puts those of the choice after the player's mods, and `l10n/src/mods.rs` does
   the rest. The game sees a longer `data.cpk`; the file on disk is never changed.

## Tests

```bash
cargo test --release --manifest-path l10n/Cargo.toml
cargo test --manifest-path launcher/Cargo.toml --lib phone
```

With the player's own files: `S4_IPA=<.ipa>` and `S4_OBB=<.obb or ZIP>` for the launcher, and `S4_PHONE=<resources.dz or .obb>` with
`S4_CPK=<data.cpk>` for `l10n`.
