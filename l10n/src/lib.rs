//! Global localisation of Sonic 4 Recompiled.
//!
//! The launcher's language is the only setting. `prepare` turns it into the
//! environment described in `docs/global-localization/CONTRACT.md`, which the
//! runtime reads once at start-up on every platform.

pub mod amb;
pub mod catalog;
pub mod classic;
pub mod cpk;
pub mod dds;
pub mod glyphs;
mod layla;
mod lzma;
pub mod mobile;
pub mod mods;
pub mod nn;
pub mod sdk;
pub mod overlay;
mod pvr;
pub mod raster;
pub mod style;
pub mod text;
pub mod utf;
pub mod wii;

use std::fs;
use std::path::{Path, PathBuf};

pub struct Slot {
    /// Value of PS3_LANG: the retail language the game itself runs in.
    pub ps3_lang: &'static str,
    /// Suffix of that language's resources.
    pub suffix: &'static str,
    /// Whether textures have to be redrawn over the retail ones.
    pub redraw: bool,
}

/// The retail language set each language is built on. Languages with
/// subject-verb-object word order use the Spanish layout of the results screen
/// ("SONIC / cleared / the act"), the others the German one ("act / cleared").
pub fn slot(lang: &str) -> Option<Slot> {
    let s = |ps3_lang, suffix, redraw| Some(Slot { ps3_lang, suffix, redraw });
    match lang {
        "en" => s("en", "US", false),
        "fr" => s("fr", "FR", false),
        "de" => s("de", "GE", false),
        "it" => s("it", "IT", false),
        "es" => s("es", "SP", false),
        "ja" => s("ja", "JP", true),
        "pt-BR" | "pt-PT" | "ru" | "uk" | "pl" | "zh-CN" | "zh-TW" => s("es", "SP", true),
        "nl" | "tr" | "ko" => s("de", "GE", true),
        _ => None,
    }
}

/// Font for text the runtime draws itself (the trophy notification).
fn runtime_font(lang: &str) -> &'static [u8] {
    match lang {
        "ja" => include_bytes!("../fonts/cjk-ja-regular.otf"),
        "ko" => include_bytes!("../fonts/cjk-ko-regular.otf"),
        "zh-CN" => include_bytes!("../fonts/cjk-zh-CN-regular.otf"),
        "zh-TW" => include_bytes!("../fonts/cjk-zh-TW-regular.otf"),
        _ => include_bytes!("../fonts/body.ttf"),
    }
}

/// Every variable `prepare` may set. A caller that reuses an environment must
/// drop these first, so that nothing left over overrides the user's choice.
pub const ENVIRONMENT: [&str; 9] = [
    "SONIC4_LANG",
    "PS3_LANG",
    "SONIC4_L10N_PATCH",
    "SONIC4_L10N_TEXT",
    "SONIC4_FONT",
    LARGE_MEMORY[0].0,
    LARGE_MEMORY[1].0,
    "SONIC4_MODS_RUN",
    MODS_PLAY,
];

/// Main and video memory for mods with larger textures, in MB. The game gives itself
/// 128 of one and the console has 249 of the other.
pub const LARGE_MEMORY: [(&str, &str); 2] = [("SONIC4_HEAP_MB", "192"), ("SONIC4_VIDEO_MB", "480")];

pub struct Prepared {
    pub env: Vec<(&'static str, String)>,
    /// One line for the log.
    pub note: String,
}

fn write_if_changed(path: &Path, data: &[u8]) -> Result<(), String> {
    if fs::read(path).is_ok_and(|old| old == data) {
        return Ok(());
    }
    let tmp = path.with_extension("tmp");
    fs::write(&tmp, data)
        .and_then(|_| fs::rename(&tmp, path))
        .map_err(|e| format!("{}: {e}", path.display()))
}

fn write_patch(path: &Path, patch: &overlay::Patch) -> Result<(), String> {
    let tmp = path.with_extension("tmp");
    let at = |e: String| format!("{}: {e}", path.display());
    let file = fs::File::create(&tmp).map_err(|e| at(e.to_string()))?;
    patch.write(&mut std::io::BufWriter::with_capacity(1 << 20, mods::Counted::new(file, patch.size().map_err(at)?))).map_err(at)?;
    fs::rename(&tmp, path).map_err(|e| at(e.to_string()))
}

/// What the overlay was built from. The CPK is identified by size and time stamp
/// (the Android launcher edits button icons inside it) and by its own location.
fn stamp(cpk: &Path, lang: &str) -> Result<String, String> {
    let m = fs::metadata(cpk).map_err(|e| format!("{}: {e}", cpk.display()))?;
    let t = m
        .modified()
        .ok()
        .and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok())
        .map_or(0, |d| d.as_nanos());
    Ok(format!("{lang} {} {t} {}", m.len(), build_id()))
}

/// Changes whenever the catalogues, layout, fonts or drawing code change.
fn build_id() -> &'static str {
    concat!(env!("CARGO_PKG_VERSION"), "-", env!("L10N_BUILD_ID"))
}

/// Prepares the files for `lang` in `cache` and returns the runtime environment.
///
/// On an error the caller should still start the game with `fallback` and tell the
/// user: the menus then appear in the retail language named in the message.
pub fn prepare(cpk: &Path, lang: &str, cache: &Path) -> Result<Prepared, String> {
    prepare_with(cpk, lang, cache, overlay::Extras::default())
}

/// The same with other changes to the game's files (`overlay::Extras`).
pub fn prepare_with(cpk: &Path, lang: &str, cache: &Path, extras: overlay::Extras) -> Result<Prepared, String> {
    prepare_mods(cpk, lang, cache, extras, &[])
}

/// Set when the mods change more than looks and sounds: no result goes to the rankings.
pub const MODS_PLAY: &str = "SONIC4_MODS_PLAY";
/// What `mods::build` said about the mods of the overlay in `cache`.
pub const MODS_REPORT: &str = "mods.report";
/// The scripts of the mods, for the runtime (`sdk::run_file`).
pub const MODS_RUN: &str = "mods.run";

/// The same with mods (`mods::build`), the one that counts most first.
pub fn prepare_mods(cpk: &Path, lang: &str, cache: &Path, mut extras: overlay::Extras, mods: &[PathBuf]) -> Result<Prepared, String> {
    let slot = slot(lang).ok_or_else(|| format!("unsupported language {lang}"))?;
    fs::create_dir_all(cache).map_err(|e| format!("{}: {e}", cache.display()))?;
    let mut env = base_env(lang, cache)?;
    let mut note = format!("language {lang}: retail texts ({})", slot.suffix);
    let run = cache.join(MODS_RUN);
    let _ = fs::remove_file(cache.join(format!("{MODS_RUN}.log")));
    match sdk::run_file(mods)? {
        Some(text) => {
            env.push((MODS_PLAY, "1".into()));
            write_if_changed(&run, text.as_bytes())?;
            env.push(("SONIC4_MODS_RUN", text_path(&run)));
        }
        None => drop(fs::remove_file(&run)),
    }
    if slot.redraw || !extras.is_empty() || !mods.is_empty() {
        let patch = cache.join(format!("{lang}.s4lp"));
        let mark = cache.join(format!("{lang}.stamp"));
        let want = stamp(cpk, lang)? + &extras.stamp()? + &mods::stamp(mods)?;
        let fresh = patch.is_file() && patch.with_extension("glyphs").is_file() && fs::read_to_string(&mark).is_ok_and(|s| s == want);
        if fresh {
            note = format!("language {lang}: overlay up to date");
        } else {
            let _ = fs::remove_file(&mark);
            let report = cache.join(MODS_REPORT);
            let _ = fs::remove_file(&report);
            if !mods.is_empty() {
                let (found, told) = mods::build(cpk, mods)?;
                extras.add(found);
                fs::write(&report, told.text()).map_err(|e| format!("{}: {e}", report.display()))?;
            }
            let Some(built) = overlay::build_with(cpk, lang, extras)? else {
                // Mods without a file for this game, in a language that needs nothing.
                return Ok(Prepared { env, note });
            };
            write_patch(&patch, &built.patch)?;
            // Read by the runtime from the same place: where the buttons are in these textures.
            write_if_changed(&patch.with_extension("glyphs"), built.glyphs.as_bytes())?;
            fs::write(&mark, &want).map_err(|e| format!("{}: {e}", mark.display()))?;
            note = format!(
                "language {lang}: overlay built, {} texts, {} missing",
                built.report.drawn.len(),
                built.report.missing.len()
            );
            if !built.report.missing.is_empty() {
                note += &format!(" ({})", built.report.missing.join(", "));
            }
        }
        env.push(("SONIC4_L10N_PATCH", text_path(&patch)));
        let told = fs::read_to_string(cache.join(MODS_REPORT)).unwrap_or_default();
        let told = if mods.is_empty() { mods::Report::default() } else { mods::Report::parse(&told) };
        if told.larger {
            env.extend(LARGE_MEMORY.map(|(k, v)| (k, v.to_string())));
        }
        if told.plays && !env.iter().any(|(k, _)| *k == MODS_PLAY) {
            env.push((MODS_PLAY, "1".into()));
        }
    }
    Ok(Prepared { env, note })
}

/// Retail language shown when the redrawn textures of `lang` are unavailable.
pub fn fallback_language(lang: &str) -> &'static str {
    match slot(lang) {
        Some(s) if !s.redraw || s.ps3_lang == lang => s.ps3_lang,
        _ => "en",
    }
}

/// Environment without the redrawn textures: the menus use `fallback_language`,
/// text the runtime draws itself (trophies) stays in `lang`.
pub fn fallback(lang: &str, cache: &Path) -> Vec<(&'static str, String)> {
    let _ = fs::create_dir_all(cache);
    let mut env = base_env(lang, cache).unwrap_or_default();
    env.retain(|(key, _)| *key != "PS3_LANG");
    env.push(("PS3_LANG", fallback_language(lang).into()));
    env
}

fn text_path(p: &Path) -> String {
    p.to_string_lossy().into_owned()
}

fn base_env(lang: &str, cache: &Path) -> Result<Vec<(&'static str, String)>, String> {
    let slot = slot(lang).ok_or_else(|| format!("unsupported language {lang}"))?;
    let font: PathBuf = cache.join(format!("{lang}.font"));
    write_if_changed(&font, runtime_font(lang))?;
    // Texts drawn by the runtime: "identifier<TAB>text" lines, read once.
    let table = cache.join(format!("{lang}.txt"));
    let rows: String = catalog::texts(lang)
        .unwrap_or_default()
        .iter()
        .filter(|(k, _)| catalog::runtime_text(k))
        .map(|(k, v)| format!("{k}\t{v}\n"))
        .collect();
    write_if_changed(&table, rows.as_bytes())?;
    Ok(vec![
        ("SONIC4_LANG", lang.to_string()),
        ("PS3_LANG", slot.ps3_lang.to_string()),
        ("SONIC4_L10N_TEXT", text_path(&table)),
        ("SONIC4_FONT", text_path(&font)),
    ])
}
