# Android game prompt icons

> **Replaced.** Since the controller visual system
> ([docs/CONTROLLER_VISUAL_SYSTEM](CONTROLLER_VISUAL_SYSTEM/PLATFORM_INTEGRATION.md)) the launcher no longer changes
> `data.cpk`: the game draws the prompts for the device in use while it runs. Copies already
> patched by the method below keep working, because their textures are recognised too. The code
> stays only for its tests, which describe those textures.

The Android launcher (`launcher/src/platform/prompt_overrides.rs`) applies an Android-only override to the prepared
`data.cpk` (both on fresh game import before `install.json` is written and as an
idempotent migration when tapping **Play** on existing installs). It does not
change the shared preparation crate, the renderer, the Android touch HUD
overlay, or any Windows/Linux assets.

## Containers patched

The recursive `#AMB` parser reads the true `#AMB` header layout (`+0x10` file
count, `+0x14` entry table offset, `+0x1c` 32-byte name table offset), handles
both uncompressed 32-bit **BGRA** and **DXT5 (BC3)** textures (including partial
4×4 block patching so surrounding text remains untouched), and covers all six
languages (`US`, `FR`, `GE`, `IT`, `JP`, `SP`):

| CPK archive | Texture(s) | Replacement |
| --- | --- | --- |
| `G_COM/MENU/G_PAUSE_P.AMB` | `G_PAUSE_BUT01_O.DDS`, `G_PAUSE_BUT01_X.DDS` | Circle → Back arrow; Cross → Jump (`icon_jump.png`) |
| `DEMO/CMN/D_CMN_BTN.AMB` | `D_CMN_BTN_X.DDS`, `D_CMN_BTN_Y.DDS`, `D_CMN_CANCEL_BTN.DDS`, `D_CMN_BTN_LB.DDS`, `D_CMN_BTN_LR.DDS` | Square → Action star; Triangle → Super Sonic; Cross → Jump; Circle/Back → Back arrow; L1/R1 → Android pill badges |
| `G_COM/CPIT/CPIT_MAIN.AMB` (`G_RSLT.AMB`) | `G_RSLT_BUTTON.DDS` | Green Triangle → Super Sonic |
| `DEMO/RANKING/D_RANK.AMB` | `D_RANK_BUT04.DDS` | L1/R1 → Android pill badges |
| `DEMO/MANUAL/D_MANUAL.AMB` | `D_MANUAL_BUT01.DDS`, `D_MANUAL_ICON_PAGE.DDS`, `D_MANUAL_CNT01.DDS`, `D_MANUAL_CNT03.DDS` | Cross → Jump; Circle/Back → Back arrow; D-Pad page icon (arrow preserved); Android diagram overlays (buttons, D-Pad, Analog, L1/L2/R1/R2, Select, Pause); handheld tilt silhouettes (yellow curved arrows preserved) |
| `DEMO/OPTION/D_OPTION.AMB` | `D_OPT_CONT01.DDS` | Android Controls diagram overlays with original yellow callout rings/lines preserved |
| `G_SS/MSG/G_MSG_SS.AMB` | `G_MSG_TEX_SS_2_{US,FR,GE,IT,JP,SP}.DDS` | Inline Analog, D-Pad, Circle (Back arrow), Cross |
| `DEMO/OPTION/D_OPTION_{lang}.AMB` | `D_OPT_S_TEX_EX_{lang}.DDS` | Inline Cross, Circle (Back arrow), D-Pad Down, Analog Down |
| `DEMO/STGSLCT/D_STGSLCT_{lang}.AMB` | `D_STGSLCT_TEX_MES05_{lang}.DDS` | Inline Square (Action star), Triangle (Super Sonic) |
| `DEMO/MANUAL/D_MANUAL_{lang}.AMB` | `D_MANUAL_TEX_EX03_{lang}.DDS`, `D_MANUAL_TEX_EX05_{lang}.DDS` | Inline D-Pad LR/Down, Analog/Analog Down, Cross, Circle (Back arrow) |

## Circle mapping

All Circle prompts across menus, tutorials, manuals, Special Stage, and controller
diagrams use the custom **Back arrow** matching `TouchButton.drawBackArrow` on the
Android touch overlay.

## Pipeline & idempotency

- Uses PNGs already bundled in `android/app/src/main/res/raw/` (plus the rendered Back arrow for Circle).
- Recompresses updated AMBs with a fixed-memory CRILAYLA LZ77 hash-chain compressor.
- Applies all updates in a single atomic pass (`temp file` → `fsync` → `rename` → directory `fsync`).
- Entries whose recompressed payload fits their existing CPK slot are written in place; entries that outgrow their slot are relocated after the content area (aligned to `Align` = 2048 bytes) with `TOC` `FileOffset`/`FileSize` and header `EtocOffset`/`ContentSize` updated and `ETOC` preserved intact.
- Writes a versioned stamp file (`.data.cpk.prompt-overrides.stamp`, schema version `3`) containing the file length and FNV-1a fingerprint of the CPK header + TOC so subsequent launches skip re-scanning in milliseconds.

## Host-side verification

```sh
cargo test --manifest-path launcher/Cargo.toml prompt_overrides
SONIC4_TEST_CPK=/path/to/disposable/data.cpk \
  cargo test --release --manifest-path launcher/Cargo.toml \
  transforms_real_game_cpk_and_is_idempotent -- --ignored --nocapture
```

The integration test mutates its input CPK, so only point it at a disposable copy.
