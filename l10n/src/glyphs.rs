//! Where the game's textures have pictures of buttons.
//!
//! The renderer redraws those with the icons of the controller in use and finds them by the
//! content of the texture, so whoever makes a texture has to say what is in it:
//!
//!   * the retail ones are listed here by name; `sonic4-l10n prompts` turns that into the table
//!     compiled into the runtime (`runtime/common/glyphs/prompts.inc`);
//!   * the ones `overlay` draws are written to `<language>.glyphs` beside the overlay.
//!
//! One line per texture: `key flag width height kind [button x y w h]...`, see
//! `runtime/common/glyphs/glyph_prompts.c`.

use crate::cpk::Cpk;
use crate::{amb, dds};
use std::path::Path;

/// Button and rectangle in the texture.
pub type Rect = (String, i32, i32, i32, i32);

const RETAIL: &str = "\
G_PAUSE_BUT01_O  east 0 0 32 32
G_PAUSE_BUT01_X  south 0 0 32 32
D_CMN_BTN_X  west 0 0 32 32
D_CMN_BTN_Y  north 0 0 32 32
G_RSLT_BUTTON  north 0 0 32 32
D_CMN_CANCEL_BTN  south 0 0 32 32  east 0 32 32 32
D_MANUAL_BUT01  south 0 0 32 32  east 0 32 32 32
D_CMN_BTN_LB  l1 0 0 35 25
D_CMN_BTN_LR  l1 1 0 41 27  r1 65 0 40 27
D_RANK_BUT04  l1 0 0 41 26  r1 65 0 41 26
D_MANUAL_ICON_PAGE  dpad 0 0 32 32
D_OPT_CONT01  =pad
D_MANUAL_CNT01  =padsmall
D_MANUAL_CNT03  =tilt
G_MSG_TEX_SS_2_US  stick 101 24 38 29  dpad 166 26 34 29  east 284 56 28 28  south 350 56 28 28
G_MSG_TEX_SS_2_FR  stick 153 25 38 29  dpad 224 24 34 30  east 141 86 29 28  south 207 86 29 28
G_MSG_TEX_SS_2_GE  stick 350 23 37 30  dpad 153 54 34 30  east 240 86 29 29  south 329 86 28 29
G_MSG_TEX_SS_2_IT  stick 103 26 37 29  dpad 164 25 34 30  east 169 86 28 28  south 222 86 29 28
G_MSG_TEX_SS_2_JP  stick 185 0 38 29  dpad 270 0 34 29  east 66 59 28 28  south 100 59 29 28
G_MSG_TEX_SS_2_SP  stick 110 25 37 29  dpad 176 24 34 29  east 176 86 29 28  south 229 86 28 28
D_OPT_S_TEX_EX_US  south 118 61 28 28  east 156 61 28 28  down 4 181 30 35  stickdown 46 181 37 33  south 111 185 28 28  east 151 186 29 28  down 140 217 30 33  stickdown 182 217 37 33
D_OPT_S_TEX_EX_FR  south 111 81 25 25  east 145 81 26 25  down 124 188 25 28  stickdown 158 187 33 27  south 208 189 25 25  east 240 189 25 25  down 157 221 25 28  stickdown 193 223 32 27
D_OPT_S_TEX_EX_GE  south 79 44 28 28  east 120 44 28 28  down 142 150 30 34  stickdown 186 151 37 33  south 6 190 28 28  east 52 190 29 28  down 5 221 30 34  stickdown 53 221 38 33
D_OPT_S_TEX_EX_IT  south 68 80 28 28  east 108 80 28 28  down 71 183 30 33  stickdown 110 183 37 33  south 171 186 28 28  east 208 186 28 28  down 125 216 30 34  stickdown 164 217 38 33
D_OPT_S_TEX_EX_JP  south 0 44 28 28  east 53 44 29 28  down 3 156 30 34  stickdown 48 156 38 33  south 118 158 28 28  east 161 158 28 28  down 3 192 30 34  stickdown 48 190 38 33
D_OPT_S_TEX_EX_SP  south 102 79 28 28  east 142 79 29 28  down 0 182 30 34  stickdown 41 183 38 33  south 112 184 28 28  east 156 184 28 28  down 96 217 30 34  stickdown 138 218 38 33
D_STGSLCT_TEX_MES05_US  west 314 88 29 28  north 364 88 28 28
D_STGSLCT_TEX_MES05_FR  west 299 88 29 28  north 349 88 28 28
D_STGSLCT_TEX_MES05_GE  west 281 88 28 28  north 330 88 28 28
D_STGSLCT_TEX_MES05_IT  west 301 88 29 28  north 351 88 28 28
D_STGSLCT_TEX_MES05_JP  west 106 88 29 28  north 152 88 28 28
D_STGSLCT_TEX_MES05_SP  west 303 89 29 28  north 353 89 28 28
D_MANUAL_TEX_EX03_US  leftright 114 2 39 29  stick 180 2 37 29  south 181 65 28 28  east 246 65 28 28
D_MANUAL_TEX_EX03_FR  leftright 192 3 37 29  stick 260 3 37 29  south 175 96 29 28  east 243 96 28 28
D_MANUAL_TEX_EX03_GE  leftright 111 4 37 29  stick 204 4 37 29  south 166 65 28 28  east 255 65 29 28
D_MANUAL_TEX_EX03_IT  leftright 129 3 39 29  stick 185 3 37 29  south 148 96 28 28  east 202 96 29 28
D_MANUAL_TEX_EX03_JP  leftright 1 5 36 29  stick 65 5 37 29  south 0 65 28 28  east 58 65 29 28
D_MANUAL_TEX_EX03_SP  leftright 146 2 39 29  stick 203 2 37 29  south 48 96 28 28  east 102 96 28 28
D_MANUAL_TEX_EX05_US  south 129 31 28 28  east 177 31 28 28  down 3 158 30 34  stickdown 50 158 37 33  south 121 160 28 28  east 171 160 28 29  down 155 195 30 33  stickdown 198 194 37 34
D_MANUAL_TEX_EX05_FR  south 5 66 28 28  east 55 66 28 28  down 174 157 30 34  stickdown 218 157 37 33  south 293 159 29 29  east 341 159 28 29  down 187 193 30 34  stickdown 230 193 37 33
D_MANUAL_TEX_EX05_GE  south 83 32 28 28  east 132 32 28 28  down 136 130 30 34  stickdown 180 129 37 34  south 5 166 28 28  east 56 166 28 28  down 4 199 30 33  stickdown 48 199 37 33
D_MANUAL_TEX_EX05_IT  south 5 67 28 28  east 54 67 28 28  down 80 157 30 34  stickdown 125 157 37 33  south 201 159 28 29  east 249 159 28 29  down 147 193 30 34  stickdown 192 193 37 33
D_MANUAL_TEX_EX05_JP  south 247 0 28 28  east 286 0 28 28  down 2 130 30 34  stickdown 49 130 37 33  south 125 131 28 28  east 176 133 28 28  down 273 130 30 34  stickdown 320 130 37 33
D_MANUAL_TEX_EX05_SP  south 103 32 28 28  east 151 32 29 28  down 4 158 30 34  stickdown 49 158 37 33  south 123 160 28 29  east 169 160 28 29  down 95 193 30 34  stickdown 140 193 37 33
";

/// The buttons of `catalog/layout.txt`; its other icons are not buttons.
pub fn button(icon: &str) -> Option<&'static str> {
    Some(match icon {
        "X" => "south",
        "O" => "east",
        "SQ" => "west",
        "TRI" => "north",
        "DPAD" => "dpad",
        "DLR" => "leftright",
        "DDOWN" => "down",
        "L" => "stick",
        "LDOWN" => "stickdown",
        _ => return None,
    })
}

/// FNV-1a over 32-bit words: of the RGBA pixels, or of the blocks of a compressed texture.
pub fn key(d: &[u8]) -> Result<(u64, dds::Info), String> {
    let i = dds::info(d)?;
    let bytes: Vec<u8> = match i.format {
        dds::Format::Bgra => dds::decode(d)?.px.iter().flatten().copied().collect(),
        dds::Format::Dxt5 => d[128..128 + i.w.div_ceil(4) * i.h.div_ceil(4) * 16].to_vec(),
    };
    let word = |c: &[u8]| u32::from_le_bytes([c[0], c[1], c[2], c[3]]) as u64;
    let h = bytes.chunks_exact(4).fold(0xcbf2_9ce4_8422_2325, |h: u64, c| (h ^ word(c)).wrapping_mul(0x100_0000_01b3));
    Ok((h, i))
}

/// Whether the texture still has the PlayStation 3 buttons of the disc.
pub fn is_retail(key: u64) -> bool {
    include_str!("../../runtime/common/glyphs/prompts.inc").contains(&format!("{key:016x} o "))
}

pub fn line(d: &[u8], rects: &[Rect], retail: bool) -> Result<String, String> {
    let (key, i) = key(d)?;
    let mut s = format!("{key:016x} {} {} {} rects", if retail { 'o' } else { '-' }, i.w, i.h);
    for (name, x, y, w, h) in rects {
        s += &format!(" {name} {x} {y} {w} {h}");
    }
    Ok(s + "\n")
}

/// The table for the runtime: the first archive is the retail one, the others are versions of
/// it whose buttons were already replaced (Android did that up to schema 3).
pub fn table(archives: &[&str]) -> Result<String, String> {
    let mut out = String::from("/* Made by `sonic4-l10n prompts`: l10n/src/glyphs.rs. */\n");
    let mut seen = std::collections::BTreeSet::new();
    let mut found = std::collections::BTreeSet::new();
    for (n, path) in archives.iter().enumerate() {
        let mut cpk = Cpk::open(Path::new(path))?;
        for i in 0..cpk.entries.len() {
            if !cpk.entries[i].path.to_ascii_uppercase().ends_with(".AMB") {
                continue;
            }
            let Ok(data) = cpk.read(i) else { continue };
            let Ok(files) = amb::walk(&data) else { continue };
            for e in files {
                let name = e.name.rsplit(['/', '\\']).next().unwrap_or("").to_ascii_uppercase();
                let Some(rest) = RETAIL.lines().find_map(|l| {
                    let (stem, rest) = l.split_once("  ")?;
                    (name.strip_suffix(".DDS") == Some(stem)).then_some(rest)
                }) else {
                    continue;
                };
                let (key, i) = key(&data[e.start..e.start + e.len]).map_err(|m| format!("{name}: {m}"))?;
                found.insert(name.clone());
                if !seen.insert(key) {
                    continue;
                }
                let kind = match rest.strip_prefix('=') {
                    Some(kind) => kind.to_string(),
                    None => format!("rects {}", rest.replace("  ", " ")),
                };
                let flag = if n == 0 { 'o' } else { '-' };
                out += &format!("\"{key:016x} {flag} {} {} {kind}\\n\"    /* {name} */\n", i.w, i.h);
            }
        }
    }
    for l in RETAIL.lines() {
        let stem = l.split("  ").next().unwrap();
        if !found.contains(&format!("{stem}.DDS")) {
            return Err(format!("{stem} not found"));
        }
    }
    Ok(out)
}
