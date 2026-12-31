# Mods

Mods made for the PC version of the game (Steam) work here as they are: same folders, same `mod.ini`, same `mods.ini`. The option is the same on
Windows, Linux, Android and Nintendo Switch: *Settings > Mods*. Mods made for this version can also have options and scripts: [MOD_SDK.md](MOD_SDK.md).
To make your own, see [How to make a mod, step by step](MAKE_A_MOD.md).

## For players

- **Install a mod** takes the ZIP, RAR or 7-Zip file as it was downloaded.
- A mod is on after it is installed. Changes take effect the next time the game starts.
- When two mods change the same file, the one higher in the list is used.
- The folders are in `Mods`, in the launcher's data. A folder copied there by hand is listed too, but is off.
- The game itself is never changed. Without mods everything is as before.

After a start, the page says how many files of each mod are in use and how many were left out, and why.

| In a mod | Here |
| --- | --- |
| Textures (`.DDS`: DXT1, DXT3, DXT5, 24 and 32 bits, with or without mip levels, up to 4096 x 4096) | used |
| Music and sound effects (`Intro.adx`, `Loop.adx`) | used |
| Models and animations (`.ZNO`, `.ZNM`, `.ZNV`) and effects (`.AME`) | converted to the console's format and used |
| Sprite layouts (`.AMA`) | converted when they have as many sprites as the game's own |
| New textures that a model or a texture list of the mod names | added |
| Pictures (`.PNG`, `.JPG`) that a model names, or with the name of a `.DDS` | converted and used |
| Whole `.AMB`, `.CSB` and `.CPK` archives of the PC version | everything above that is in them is used |
| Shaders (`.VSH`, `.PSH`) | left out: they are programs for Direct3D. The model shows with the game's own shaders |
| Changes of the physics: patches (`.ips`) of the PC program and files (`.JVD`) of the [Physics Editor](https://gamebanana.com/tools/25731) | used: both versions have the same 28 numbers for Sonic and for Super Sonic |
| `.dll`, `.exe` and other patches of the PC program | left out, except a few known ones that have a replacement here |
| Texture packs for the WiiWare version (`tex1_….png`, as Dolphin takes them) | used, except pictures of screens that only that version has. Its model of the character is another one, so Sonic takes the colours of the body and the shoes, not their drawing |
| Files with a name that this version of the game does not have | left out |

Textures can be up to twice as wide and high as the game's own. Larger ones are compressed or made smaller when the game starts, so a "4x" pack works
but shows as 2x; the page says how many. The first start after a change takes longer with such a pack.

Larger textures also need more RAM. On a phone with 4 GB it gets tight: Android closes other apps, and the picture can stutter for a moment while a
stage loads. If the game is closed by the system, turn that mod off or use one with smaller textures.

The PC version takes the models of an archive by their place, not by name. A whole archive of a mod with as many files as the game's own is
therefore read in the same way: some mods have Super Sonic's model in the place of Sonic's.

## The format

```
<mod>/mod.ini                                       Name=, Author=, Version=, Description=
<mod>/G_COM/PLY/SON_TEX.AMB/CHR_SONIC_BODY01_DIF.DDS
<mod>/SOUND/SONICDL_SNG01/Synth/materials/S4EP1_12_Title_Mixed4816_wav.aax/Intro.adx
mods.ini                                            the folders that are on, one per line, the first counts most
```

Archives are folders, with or without their extension or an `_extracted` at the end. Upper and lower case are the same.

Only standard ADX is taken: 4 bits, one or two channels, up to 48000 Hz, not encrypted.

## How it works

1. `launcher/src/mods.rs` unpacks the file (`mod_archive.rs`), keeps the list and gives the folders that are on.
2. `l10n/src/mods.rs` finds the file of the game that each file of a mod belongs to, and makes the new archives: `amb.rs` for textures and models, `utf.rs` for
   the sound banks. `nn.rs` converts models, animations and effects: both versions use Sega's NN library, with another byte order and, for materials
   and vertices, the constants of Direct3D on one side and of the RSX on the other. The number of samples, channels and the rate in the bank follow the new sound.
3. `l10n/src/overlay.rs` writes them after the end of `data.cpk` in the patch file of the language. The songs are in an archive inside that one;
   only its table and the new songs are written, not the other 100 MB.
4. The runtime lays the patch over `data.cpk` while the game reads it (`s4_l10n_overlay.h`).

Results: mods that only change what is seen and heard leave the online rankings as they are. With scripts, patches of memory, or other files (levels,
collision, objects), the launcher sets `SONIC4_MODS_PLAY`: no result of that session is sent, and RecompLauncher is told that its trophies are casual.

Memory: a PlayStation 3 has no room for larger textures. The game loads its files into one heap of 128 MB and has 249 MB of video memory. When a mod has
larger textures, and only then, the launcher sets `SONIC4_HEAP_MB=192` and `SONIC4_VIDEO_MB=480` (`LARGE_MEMORY` in `l10n/src/lib.rs`).
`runtime/common/mods/guest_memory.cpp` asks for the larger heap, and `ps3_extra_memory` in `cellGcmSys.c` grows the video memory over the place of the
thread stacks, which move to 0x90000000. All textures of a zone at twice the size (4 times the bytes, `ROOM` in `l10n/src/mods.rs`) need about 440 MB.

The patch is made again only when a mod, its order, the language or the game changes. Textures with translated words are drawn by the launcher in
some languages; one that a mod replaces stays as the mod has it. If the patch cannot be made, the game starts without mods and the launcher says why.

## Tests

```bash
S4_CPK=<data.cpk> cargo test --release --manifest-path l10n/Cargo.toml
cargo test --manifest-path launcher/Cargo.toml --lib mods
cargo run --release --features tool --manifest-path l10n/Cargo.toml -- mods <data.cpk> <language> <folder for the result> <mod folder>...
```
