//! Original PS3 trophy pack reader and local unlock persistence.
//! Metadata comes from the user's TROPHY.TRP. Unlock state stays in the
//! runtime JSON under Prepared/state/gamedata/trophies.

use crate::platform::prepared;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};

pub const COMM_ID: &str = "NPWR00954";
pub const TROPHY_REL: &str = "PS3_GAME/TROPDIR/NPWR00954_00/TROPHY.TRP";

/// Languages that have dedicated SFM files inside TROPHY.TRP (native TRP text).
const NATIVE_TRP_LANGS: &[&str] = &["ja", "en", "fr", "es", "de", "it"];

/// Languages that need supplementary trophy translations from external JSON.
/// Key is the language code (or base code), value is the filename in launcher/data/.
const SUPPLEMENTARY_LANGS: &[(&str, &str)] = &[
    ("pt-BR", "trophy_pt-BR.json"),
    ("pt-PT", "trophy_pt-PT.json"),
    ("pt", "trophy_pt.json"),
    ("ko", "trophy_ko.json"),
    ("zh-CN", "trophy_zh-CN.json"),
    ("zh-TW", "trophy_zh-TW.json"),
    ("ru", "trophy_ru.json"),
    ("nl", "trophy_nl.json"),
    ("pl", "trophy_pl.json"),
    ("tr", "trophy_tr.json"),
    ("uk", "trophy_uk.json"),
];

/// Compiled in, like the locale catalogs: an installed launcher has no source
/// tree to read `launcher/data` from.
const SUPPLEMENTARY_DATA: &[(&str, &str)] = &[
    ("trophy_pt-BR.json", include_str!("../data/trophy_pt-BR.json")),
    ("trophy_pt-PT.json", include_str!("../data/trophy_pt-PT.json")),
    ("trophy_pt.json", include_str!("../data/trophy_pt.json")),
    ("trophy_ko.json", include_str!("../data/trophy_ko.json")),
    ("trophy_zh-CN.json", include_str!("../data/trophy_zh-CN.json")),
    ("trophy_zh-TW.json", include_str!("../data/trophy_zh-TW.json")),
    ("trophy_ru.json", include_str!("../data/trophy_ru.json")),
    ("trophy_nl.json", include_str!("../data/trophy_nl.json")),
    ("trophy_pl.json", include_str!("../data/trophy_pl.json")),
    ("trophy_tr.json", include_str!("../data/trophy_tr.json")),
    ("trophy_uk.json", include_str!("../data/trophy_uk.json")),
];

/// Mapping from language to the TRP SFM file that provides its native text.
fn native_sfm(lang: &str) -> Option<&'static str> {
    match lang.split('-').next().unwrap_or(lang) {
        "ja" => Some("TROP_00.SFM"),
        "en" => Some("TROP_01.SFM"),
        "fr" => Some("TROP_02.SFM"),
        "es" => Some("TROP_03.SFM"),
        "de" => Some("TROP_04.SFM"),
        "it" => Some("TROP_05.SFM"),
        _ => None,
    }
}

/// Contender asks for a score and a time of every act registered in the online rankings. The
/// game's own condition is untouched: it is earned through the rankings of the online account.
pub const CONTENDER_ID: u32 = 6;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TrophyGrade {
    Bronze,
    Silver,
    Gold,
    Platinum,
}

impl TrophyGrade {
    pub fn from_ttype(t: char) -> Self {
        match t {
            'P' | 'p' => Self::Platinum,
            'G' | 'g' => Self::Gold,
            'S' | 's' => Self::Silver,
            _ => Self::Bronze,
        }
    }

    pub fn key(self) -> &'static str {
        match self {
            Self::Bronze => "bronze",
            Self::Silver => "silver",
            Self::Gold => "gold",
            Self::Platinum => "platinum",
        }
    }
}

#[derive(Debug, Clone)]
pub struct TrophyDef {
    pub id: u32,
    pub grade: TrophyGrade,
    pub hidden: bool,
    pub name: String,
    pub detail: String,
    pub icon_png: Vec<u8>,
}

#[derive(Debug, Clone)]
pub struct TrophyPack {
    pub title: String,
    pub description: String,
    pub set_version: String,
    pub trophies: Vec<TrophyDef>,
}

impl TrophyPack {
    pub fn bronze_count(&self) -> usize {
        self.trophies.iter().filter(|t| t.grade == TrophyGrade::Bronze).count()
    }
    pub fn silver_count(&self) -> usize {
        self.trophies.iter().filter(|t| t.grade == TrophyGrade::Silver).count()
    }
    pub fn gold_count(&self) -> usize {
        self.trophies.iter().filter(|t| t.grade == TrophyGrade::Gold).count()
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct UnlockRecord {
    pub id: u32,
    pub timestamp: u64,
    #[serde(default = "default_origin")]
    pub origin: String,
}

fn default_origin() -> String {
    "game".into()
}

#[derive(Debug, Clone, Default)]
pub struct TrophyProgress {
    pub unlocked: BTreeMap<u32, UnlockRecord>,
    pub recovered_from_backup: bool,
    pub corrupt: bool,
}

fn be32(b: &[u8]) -> u32 {
    u32::from_be_bytes([b[0], b[1], b[2], b[3]])
}
fn be64(b: &[u8]) -> u64 {
    u64::from_be_bytes([b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]])
}

fn lang_file(lang: &str) -> &'static str {
    if lang.starts_with("ja") {
        "TROP_00.SFM"
    } else if lang.starts_with("en") {
        "TROP_01.SFM"
    } else if lang.starts_with("fr") {
        "TROP_02.SFM"
    } else if lang.starts_with("es") {
        "TROP_03.SFM"
    } else if lang.starts_with("de") {
        "TROP_04.SFM"
    } else if lang.starts_with("it") {
        "TROP_05.SFM"
    } else {
        "TROP.SFM"
    }
}

/// Supplementary trophy metadata from an external JSON file.
/// Used for languages not present in the original TROPHY.TRP.
#[derive(Debug, Clone, Default)]
pub struct SupplementaryPack {
    pub trophies: BTreeMap<u32, (String, String)>, // id -> (name, detail)
    pub source_lang: String, // which TRP language was supplemented (e.g. "en")
}

impl SupplementaryPack {
    /// Returns true if this supplementary pack covers a trophy ID.
    pub fn has(&self, id: u32) -> bool {
        self.trophies.contains_key(&id)
    }

    /// Get the localized name/detail for a trophy ID, if available.
    pub fn get(&self, id: u32) -> Option<(&str, &str)> {
        self.trophies.get(&id).map(|(n, d)| (n.as_str(), d.as_str()))
    }
}

/// Raw JSON of an embedded supplement. The runtime gets it as a file.
pub fn supplementary_text(filename: &str) -> Option<&'static str> {
    SUPPLEMENTARY_DATA
        .iter()
        .find(|(name, _)| *name == filename)
        .map(|(_, text)| *text)
}

/// Load the supplementary trophy translations with this filename.
/// Returns None if there is no such supplement.
pub fn load_supplementary_file(filename: &str) -> Option<SupplementaryPack> {
    parse_supplementary(supplementary_text(filename)?)
}

/// None on any malformed entry, so a set is never half translated.
fn parse_supplementary(text: &str) -> Option<SupplementaryPack> {
    let json: serde_json::Value = serde_json::from_str(text).ok()?;
    let mut pack = SupplementaryPack {
        source_lang: "en".to_string(),
        ..Default::default()
    };
    let arr = json.get("trophies")?.as_array()?;
    for item in arr {
        let id = item.get("id")?.as_u64()? as u32;
        let name = item.get("name")?.as_str()?.to_string();
        let detail = item.get("detail")?.as_str()?.to_string();
        pack.trophies.insert(id, (name, detail));
    }
    Some(pack)
}

/// Returns the supplementary filename for a language, if available.
/// Checks both exact language code and base language code (before hyphen).
pub fn supplementary_for(lang: &str) -> Option<&'static str> {
    let base = lang.split('-').next().unwrap_or(lang);
    // Try exact match first, then base language match
    let code = SUPPLEMENTARY_LANGS.iter()
        .find(|(c, _)| *c == lang || *c == base)?
        .1;
    Some(code)
}

/// Returns true if the given language has native TRP text (no supplementary needed).
pub fn has_native_trp_text(lang: &str) -> bool {
    let base = lang.split('-').next().unwrap_or(lang);
    NATIVE_TRP_LANGS.contains(&base)
}

pub fn decode_xml_entities(input: &str) -> String {
    if !input.contains('&') {
        return input.to_string();
    }
    let mut out = String::with_capacity(input.len());
    let mut rest = input;
    while let Some(amp) = rest.find('&') {
        out.push_str(&rest[..amp]);
        let after = &rest[amp..];
        if let Some(semi) = after.find(';') {
            let ent = &after[1..semi];
            let decoded: Option<char> = match ent {
                "amp" => Some('&'),
                "lt" => Some('<'),
                "gt" => Some('>'),
                "quot" => Some('"'),
                "apos" => Some('\''),
                s if s.starts_with("#x") || s.starts_with("#X") => {
                    u32::from_str_radix(&s[2..], 16).ok().and_then(char::from_u32)
                }
                s if s.starts_with('#') => s[1..].parse::<u32>().ok().and_then(char::from_u32),
                _ => None,
            };
            if let Some(ch) = decoded {
                out.push(ch);
                rest = &after[semi + 1..];
                continue;
            }
        }
        out.push('&');
        rest = &after[1..];
    }
    out.push_str(rest);
    out
}

fn tag_text(xml: &str, tag: &str) -> String {
    let open = format!("<{tag}>");
    let close = format!("</{tag}>");
    let Some(a) = xml.find(&open) else {
        return String::new();
    };
    let rest = &xml[a + open.len()..];
    let Some(b) = rest.find(&close) else {
        return String::new();
    };
    decode_xml_entities(rest[..b].trim())
}

fn attr<'a>(tag: &'a str, key: &str) -> Option<&'a str> {
    let pat = format!("{key}=\"");
    let i = tag.find(&pat)?;
    let rest = &tag[i + pat.len()..];
    let end = rest.find('"')?;
    Some(&rest[..end])
}

struct TrpFile {
    name: String,
    data: Vec<u8>,
}

fn parse_trp(bytes: &[u8]) -> Result<Vec<TrpFile>, String> {
    if bytes.len() < 64 {
        return Err("TRP too small".into());
    }
    if be32(&bytes[0..4]) != 0xDCA2_4D00 {
        return Err("TRP magic mismatch".into());
    }
    if be32(&bytes[4..8]) != 1 {
        return Err("unsupported TRP version".into());
    }
    let declared = be64(&bytes[8..16]) as usize;
    let count = be32(&bytes[16..20]) as usize;
    let elem = be32(&bytes[20..24]) as usize;
    if declared != bytes.len() || elem != 64 || count == 0 || 64 + count * 64 > bytes.len() {
        return Err("TRP header is inconsistent".into());
    }
    let mut files = Vec::new();
    for i in 0..count {
        let e = &bytes[64 + i * 64..64 + (i + 1) * 64];
        let name = String::from_utf8_lossy(&e[..32])
            .trim_end_matches('\0')
            .to_string();
        let off = be64(&e[32..40]) as usize;
        let size = be64(&e[40..48]) as usize;
        if off.checked_add(size).map(|end| end > bytes.len()).unwrap_or(true) {
            return Err(format!("TRP entry {name} is out of range"));
        }
        files.push(TrpFile {
            name,
            data: bytes[off..off + size].to_vec(),
        });
    }
    Ok(files)
}

fn find_file<'a>(files: &'a [TrpFile], name: &str) -> Option<&'a TrpFile> {
    files.iter().find(|f| f.name == name)
}

pub fn load_pack(trp_path: &Path, lang: &str) -> Result<TrophyPack, String> {
    let bytes = fs::read(trp_path).map_err(|e| e.to_string())?;
    let files = parse_trp(&bytes)?;
    let conf = find_file(&files, "TROPCONF.SFM").ok_or("TROPCONF.SFM missing")?;
    let localized = find_file(&files, lang_file(lang))
        .or_else(|| find_file(&files, "TROP.SFM"))
        .or_else(|| find_file(&files, "TROP_01.SFM"))
        .ok_or("TROP.SFM missing")?;
    let conf_xml = String::from_utf8_lossy(&conf.data);
    let loc_xml = String::from_utf8_lossy(&localized.data);

    let mut trophies = Vec::new();
    for chunk in conf_xml.split("<trophy ").skip(1) {
        let tag = chunk.split('>').next().unwrap_or("");
        let id: u32 = attr(tag, "id").and_then(|s| s.parse().ok()).unwrap_or(u32::MAX);
        if id == u32::MAX {
            continue;
        }
        let grade = TrophyGrade::from_ttype(attr(tag, "ttype").and_then(|s| s.chars().next()).unwrap_or('B'));
        let hidden = attr(tag, "hidden") == Some("yes");
        trophies.push(TrophyDef {
            id,
            grade,
            hidden,
            name: String::new(),
            detail: String::new(),
            icon_png: Vec::new(),
        });
    }

    for chunk in loc_xml.split("<trophy ").skip(1) {
        let tag_end = chunk.find('>').unwrap_or(0);
        let tag = &chunk[..tag_end];
        let id: u32 = attr(tag, "id").and_then(|s| s.parse().ok()).unwrap_or(u32::MAX);
        let body = chunk.split("</trophy>").next().unwrap_or("");
        if let Some(t) = trophies.iter_mut().find(|t| t.id == id) {
            t.name = tag_text(body, "name");
            t.detail = tag_text(body, "detail");
        }
    }

    for t in &mut trophies {
        let png_name = format!("TROP{:03}.PNG", t.id);
        if let Some(png) = find_file(&files, &png_name) {
            t.icon_png = png.data.clone();
        }
    }

    // Apply supplementary translations for languages not natively in the TRP.
    // Languages with dedicated TRP SFM files (ja, en, fr, es, de, it) are skipped.
    // All other languages (including Portuguese, which falls back to TROP.SFM)
    // receive supplementary translations when available.
    if !has_native_trp_text(lang) {
        if let Some(filename) = supplementary_for(lang) {
            if let Some(sup) = load_supplementary_file(filename) {
                for t in &mut trophies {
                    if let Some((name, detail)) = sup.get(t.id) {
                        if !name.is_empty() {
                            t.name = name.to_string();
                        }
                        if !detail.is_empty() {
                            t.detail = detail.to_string();
                        }
                    }
                }
            }
        }
    }

    Ok(TrophyPack {
        title: tag_text(&loc_xml, "title-name"),
        description: tag_text(&loc_xml, "title-detail"),
        set_version: tag_text(&conf_xml, "trophyset-version"),
        trophies,
    })
}

pub fn trophy_trp_path(prepared_dir: &Path) -> PathBuf {
    prepared::vfs_root(prepared_dir).join(TROPHY_REL)
}

/// `user_data`: the game data folder, or the part of it that belongs to one player.
pub fn unlock_json_path(user_data: &Path) -> PathBuf {
    user_data.join("trophies").join(format!("{COMM_ID}.json"))
}

pub fn rich_json_path(user_data: &Path) -> PathBuf {
    user_data.join("trophies").join(format!("{COMM_ID}.achievements.json"))
}

fn parse_unlocks(text: &str) -> Result<BTreeMap<u32, UnlockRecord>, String> {
    let value: serde_json::Value = serde_json::from_str(text).map_err(|e| e.to_string())?;
    let mut out = BTreeMap::new();
    let Some(arr) = value.get("trophies").and_then(|v| v.as_array()) else {
        return Err("missing trophies array".into());
    };
    for item in arr {
        let id = item.get("id").and_then(|v| v.as_u64()).unwrap_or(u64::MAX) as u32;
        if id == u32::MAX {
            continue;
        }
        let timestamp = item.get("timestamp").and_then(|v| v.as_u64()).unwrap_or(0);
        let origin = item
            .get("origin")
            .and_then(|v| v.as_str())
            .unwrap_or("game")
            .to_string();
        out.insert(
            id,
            UnlockRecord {
                id,
                timestamp,
                origin,
            },
        );
    }
    Ok(out)
}

/// The trophies earned, for a look while the game may be writing them: `None` if the file
/// cannot be read right now. Changes nothing.
pub fn peek(user_data: &Path) -> Option<std::collections::BTreeSet<u32>> {
    let text = fs::read_to_string(unlock_json_path(user_data)).ok()?;
    Some(parse_unlocks(&text).ok()?.into_keys().collect())
}

pub fn load_progress(user_data: &Path) -> TrophyProgress {
    let primary = unlock_json_path(user_data);
    let rich = rich_json_path(user_data);
    let backup = primary.with_extension("json.bak");
    for (path, from_backup) in [(&primary, false), (&rich, false), (&backup, true)] {
        if !path.is_file() {
            continue;
        }
        match fs::read_to_string(path) {
            Ok(text) => match parse_unlocks(&text) {
                Ok(unlocked) => {
                    return TrophyProgress {
                        unlocked,
                        recovered_from_backup: from_backup,
                        corrupt: false,
                    }
                }
                Err(_) => {
                    let bak = path.with_extension("json.corrupt.bak");
                    let _ = fs::copy(path, bak);
                }
            },
            Err(_) => {}
        }
    }
    TrophyProgress {
        unlocked: BTreeMap::new(),
        recovered_from_backup: false,
        corrupt: primary.is_file(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_supplementary_trophy_pack_for_non_native_langs() {
        // Load each supplementary file standalone and verify structure.
        // The TRP may or may not have native text; supplementary ensures
        // all 12 trophies have non-empty names/descriptions for every launcher language.
        let languages = [
            ("ko", "trophy_ko.json", "이야기의 시작", "SPLASH HILL ZONE 액트 1을 클리어하세요."),
            ("zh-CN", "trophy_zh-CN.json", "故事的开端", "完成SPLASH HILL ZONE ACT 1。"),
            ("zh-TW", "trophy_zh-TW.json", "故事揭幕", "完成SPLASH HILL ZONE ACT 1。"),
            ("ru", "trophy_ru.json", "Начало истории", "Пройдите акт 1 зоны SPLASH HILL."),
            ("nl", "trophy_nl.json", "Het begin van het verhaal", "Voltooi Act 1 van SPLASH HILL ZONE."),
            ("pl", "trophy_pl.json", "Początek historii", "Ukończ Akt 1 strefy SPLASH HILL."),
            ("tr", "trophy_tr.json", "Hikâyenin Başlangıcı", "SPLASH HILL ZONE, Act 1'i tamamla."),
            ("uk", "trophy_uk.json", "Початок історії", "Пройдіть акт 1 зони SPLASH HILL."),
            ("pt", "trophy_pt.json", "A História Começa", "Conclua o ATO 1 da SPLASH HILL ZONE."),
        ];
        for (code, filename, exp_name, exp_detail) in languages {
            let sup = load_supplementary_file(filename)
                .unwrap_or_else(|| panic!("{code} supplementary file missing"));
            assert_eq!(sup.trophies.len(), 12, "{code} has all 12 trophies");
            for id in 0..12 {
                assert!(sup.has(id), "{code} missing trophy id={}", id);
                let (name, detail) = sup.get(id).unwrap();
                assert!(!name.is_empty(), "{code} empty name id={}", id);
                assert!(!detail.is_empty(), "{code} empty detail id={}", id);
                assert!(!name.contains("??"), "{code} ?? in name id={}", id);
                assert!(!detail.contains("??"), "{code} ?? in detail id={}", id);
            }
            // Spot-check trophy 0 and 1 against known supplementary translations.
            assert_eq!(sup.get(0).map(|s| s.0), Some(exp_name),
                "{code} trophy 0 name matches");
            assert_eq!(sup.get(0).map(|s| s.1), Some(exp_detail),
                "{code} trophy 0 detail matches");
            // All supplementary files have source_lang "en".
            assert_eq!(sup.source_lang, "en", "{code} source lang is en");
        }
    }

    #[test]
    fn supplementary_file_loads_and_has_all_12_trophies() {
        let sup = load_supplementary_file("trophy_pt.json").expect("supplementary file");
        assert_eq!(sup.source_lang, "en");
        assert_eq!(sup.trophies.len(), 12);
        for id in 0..12 {
            assert!(sup.has(id), "missing supplementary entry for id={}", id);
            let (name, detail) = sup.get(id).unwrap();
            assert!(!name.is_empty(), "empty name for id={}", id);
            assert!(!detail.is_empty(), "empty detail for id={}", id);
            assert!(!name.contains("??"), "?? in name for id={}", id);
            assert!(!detail.contains("??"), "?? in detail for id={}", id);
        }
        assert_eq!(sup.get(0).map(|s| s.0), Some("A História Começa"));
        assert_eq!(sup.get(11).map(|s| s.1), Some("Conclua a E.G.G. STATION ZONE sem sofrer nenhum dano."));
    }

    #[test]
    fn supplementary_files_all_exist_and_are_valid() {
        let languages = [
            ("ko", "trophy_ko.json", "이야기의 시작", "SPLASH HILL ZONE 액트 1을 클리어하세요."),
            ("zh-CN", "trophy_zh-CN.json", "故事的开端", "完成SPLASH HILL ZONE ACT 1。"),
            ("zh-TW", "trophy_zh-TW.json", "故事揭幕", "完成SPLASH HILL ZONE ACT 1。"),
            ("ru", "trophy_ru.json", "Начало истории", "Пройдите акт 1 зоны SPLASH HILL."),
            ("nl", "trophy_nl.json", "Het begin van het verhaal", "Voltooi Act 1 van SPLASH HILL ZONE."),
            ("pl", "trophy_pl.json", "Początek historii", "Ukończ Akt 1 strefy SPLASH HILL."),
            ("tr", "trophy_tr.json", "Hikâyenin Başlangıcı", "SPLASH HILL ZONE, Act 1'i tamamla."),
            ("uk", "trophy_uk.json", "Початок історії", "Пройдіть акт 1 зони SPLASH HILL."),
        ];
        for (code, filename, exp_name, exp_detail) in languages {
            let sup = load_supplementary_file(filename)
                .unwrap_or_else(|| panic!("{code} supplementary file missing"));
            assert_eq!(sup.trophies.len(), 12, "{code} has all 12 trophies");
            for id in 0..12 {
                assert!(sup.has(id), "{code} missing trophy id={}", id);
                let (name, detail) = sup.get(id).unwrap();
                assert!(!name.is_empty(), "{code} empty name id={}", id);
                assert!(!detail.is_empty(), "{code} empty detail id={}", id);
                assert!(!name.contains("??"), "{code} ?? in name id={}", id);
                assert!(!detail.contains("??"), "{code} ?? in detail id={}", id);
            }
            assert_eq!(sup.get(0).map(|s| s.0), Some(exp_name),
                "{code} trophy 0 name matches");
            assert_eq!(sup.get(0).map(|s| s.1), Some(exp_detail),
                "{code} trophy 0 detail matches");
        }
    }

    #[test]
    fn has_native_trp_text_detects_correctly() {
        assert!(has_native_trp_text("ja"));
        assert!(has_native_trp_text("en"));
        assert!(has_native_trp_text("fr"));
        assert!(has_native_trp_text("es"));
        assert!(has_native_trp_text("de"));
        assert!(has_native_trp_text("it"));
        assert!(has_native_trp_text("ja-JP"));
        assert!(has_native_trp_text("en-US"));
        assert!(has_native_trp_text("fr-FR"));
        assert!(!has_native_trp_text("pt"));
        assert!(!has_native_trp_text("pt-BR"));
        assert!(!has_native_trp_text("ko"));
        assert!(!has_native_trp_text("zh-CN"));
        assert!(!has_native_trp_text("ru"));
        assert!(!has_native_trp_text("nl"));
        assert!(!has_native_trp_text("pl"));
        assert!(!has_native_trp_text("tr"));
        assert!(!has_native_trp_text("uk"));
    }

    #[test]
    fn supplementary_trophy_conditions_match_real_ids() {
        let checks = [
            ("ko", "1,000", "99", ""),
            ("zh-CN", "1,000", "99", "伤害"),
            ("zh-TW", "1,000", "99", "傷害"),
            ("ru", "1 000", "99", "повреж"),
            ("nl", "1.000", "99", "schade"),
            ("pl", "1 000", "99", "obrażeń"),
            ("tr", "1.000", "99", "hasar"),
            ("uk", "1 000", "99", "шкоди"),
            ("pt-BR", "1.000", "99", "dano"),
            ("pt-PT", "1000", "99", "danos"),
        ];

        for (code, enemy_token, life_token, damage_token) in checks {
            let filename = supplementary_for(code).expect("supplement should exist");
            let supplement = load_supplementary_file(filename).expect("supplement should load");
            let (_, enemy_detail) = supplement.get(3).expect("enemy trophy");
            assert!(enemy_detail.contains(enemy_token), "{code} id=3 wrong enemy condition: {enemy_detail}");
            let (_, life_detail) = supplement.get(8).expect("life trophy");
            assert!(life_detail.contains(life_token), "{code} id=8 wrong life condition: {life_detail}");
            let (_, damage_detail) = supplement.get(11).expect("damage trophy");
            assert!(damage_detail.to_lowercase().contains(&damage_token.to_lowercase()),
                "{code} id=11 wrong damage condition: {damage_detail}");
        }
    }

    #[test]
    fn launcher_language_matrix_covers_every_trophy() {
        let languages = crate::i18n::supported_languages();
        assert!(languages.len() >= 2, "launcher language catalog must not be empty");

        for (code, _) in languages {
            if has_native_trp_text(code) {
                continue;
            }
            let filename = supplementary_for(code)
                .unwrap_or_else(|| panic!("{code} is missing a supplement and native TRP text"));
            let supplement = load_supplementary_file(filename)
                .unwrap_or_else(|| panic!("{code} supplement could not be loaded: {filename}"));
            assert_eq!(supplement.trophies.len(), 12, "{code} supplement trophy count");
            for id in 0..12 {
                let (name, detail) = supplement.get(id)
                    .unwrap_or_else(|| panic!("{code} missing trophy id={id}"));
                assert!(!name.trim().is_empty(), "{code} empty name id={id}");
                assert!(!detail.trim().is_empty(), "{code} empty detail id={id}");
                assert!(!name.contains("??"), "{code} corrupted name id={id}");
                assert!(!detail.contains("??"), "{code} corrupted detail id={id}");
            }
        }
    }

    #[test]
    fn supplementary_for_returns_correct_filenames() {
        assert_eq!(supplementary_for("pt"), Some("trophy_pt.json"));
        assert_eq!(supplementary_for("pt-BR"), Some("trophy_pt-BR.json"));
        assert_eq!(supplementary_for("pt-PT"), Some("trophy_pt-PT.json"));
        assert_eq!(supplementary_for("ko"), Some("trophy_ko.json"));
        assert_eq!(supplementary_for("zh-CN"), Some("trophy_zh-CN.json"));
        assert_eq!(supplementary_for("zh-TW"), Some("trophy_zh-TW.json"));
        assert_eq!(supplementary_for("ru"), Some("trophy_ru.json"));
        assert_eq!(supplementary_for("nl"), Some("trophy_nl.json"));
        assert_eq!(supplementary_for("pl"), Some("trophy_pl.json"));
        assert_eq!(supplementary_for("tr"), Some("trophy_tr.json"));
        assert_eq!(supplementary_for("uk"), Some("trophy_uk.json"));
        assert_eq!(supplementary_for("en"), None);
        assert_eq!(supplementary_for("ja"), None);
        assert_eq!(supplementary_for("fr"), None);
        assert_eq!(supplementary_for("xx"), None);
    }

    #[test]
    fn decodes_xml_entities_cleanly() {
        assert_eq!(decode_xml_entities("Sonic &amp; Knuckles"), "Sonic & Knuckles");
        assert_eq!(decode_xml_entities("Speed&#39;s My Game"), "Speed's My Game");
        assert_eq!(decode_xml_entities("Sonic 4 &#x00B7; Ep I"), "Sonic 4 · Ep I");
        assert_eq!(decode_xml_entities("&lt;ACT&gt; &quot;1&quot; &apos;A&apos;"), "<ACT> \"1\" 'A'");
    }

    #[test]
    fn recovers_from_corrupt_primary_json_using_backup() {
        let dir = std::env::temp_dir().join("s4-trophy-recover-test");
        let _ = fs::remove_dir_all(&dir);
        let trophies = dir.join("trophies");
        fs::create_dir_all(&trophies).unwrap();
        fs::write(trophies.join("NPWR00954.json"), "{ invalid json").unwrap();
        fs::write(
            trophies.join("NPWR00954.json.bak"),
            "{\n  \"trophies\": [ { \"id\": 5, \"timestamp\": 1797661234 } ]\n}\n",
        )
        .unwrap();
        let progress = load_progress(&dir);
        assert!(progress.recovered_from_backup);
        assert!(!progress.corrupt);
        assert_eq!(progress.unlocked.len(), 1);
        assert!(progress.unlocked.contains_key(&5));
        assert!(trophies.join("NPWR00954.json.corrupt.bak").is_file());
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn loads_rich_achievements_json_when_primary_missing() {
        let dir = std::env::temp_dir().join("s4-trophy-rich-test");
        let _ = fs::remove_dir_all(&dir);
        let trophies = dir.join("trophies");
        fs::create_dir_all(&trophies).unwrap();
        fs::write(
            trophies.join("NPWR00954.achievements.json"),
            "{\n  \"format_version\": 1,\n  \"trophies\": [ { \"id\": 11, \"unlocked\": true, \"timestamp\": 1797669999, \"origin\": \"game\" } ]\n}\n",
        )
        .unwrap();
        let progress = load_progress(&dir);
        assert!(!progress.corrupt);
        assert_eq!(progress.unlocked.len(), 1);
        assert_eq!(progress.unlocked[&11].origin, "game");
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn migrates_legacy_unlock_json() {
        let dir = std::env::temp_dir().join("s4-trophy-progress-test");
        let _ = fs::remove_dir_all(&dir);
        let trophies = dir.join("trophies");
        fs::create_dir_all(&trophies).unwrap();
        fs::write(
            trophies.join("NPWR00954.json"),
            "{\n  \"trophies\": [\n    { \"id\": 0, \"timestamp\": 1797659926 },\n    { \"id\": 2, \"timestamp\": 1797660008 }\n  ]\n}\n",
        )
        .unwrap();
        let progress = load_progress(&dir);
        assert_eq!(progress.unlocked.len(), 2);
        assert!(progress.unlocked.contains_key(&0));
        assert!(progress.unlocked.contains_key(&2));
        let _ = fs::remove_dir_all(&dir);
    }

    /// The user's own pack; the tests that need it are skipped without it.
    fn real_trp() -> Option<PathBuf> {
        let path = std::env::var("SONIC4_TROPHY_TRP").map(PathBuf::from).unwrap_or_else(|_| {
            let paths = crate::paths::AppPaths::new(crate::paths::AppPaths::default_data_root());
            trophy_trp_path(&paths.game_prepared_dir("NPEB00153"))
        });
        if path.is_file() {
            Some(path)
        } else {
            eprintln!("SKIP: no TROPHY.TRP at {}", path.display());
            None
        }
    }

    #[test]
    fn real_pack_resolves_every_launcher_language_by_id() {
        let Some(trp) = real_trp() else { return };
        let en = load_pack(&trp, "en").unwrap();
        for (code, _) in crate::i18n::supported_languages() {
            let pack = load_pack(&trp, code).unwrap();
            assert_eq!(pack.trophies.len(), 12, "{code}");
            assert_eq!((pack.bronze_count(), pack.silver_count(), pack.gold_count()), (8, 3, 1));
            let sup = supplementary_for(code).map(|f| load_supplementary_file(f).unwrap());
            for (i, t) in pack.trophies.iter().enumerate() {
                assert_eq!(t.id as usize, i, "{code}");
                assert!(!t.icon_png.is_empty());
                assert_eq!(t.icon_png, en.trophies[i].icon_png);
                if *code != "en" {
                    assert_ne!(t.detail, en.trophies[i].detail, "{code} id={i} is still English");
                }
                if let Some(sup) = &sup {
                    assert_eq!(sup.get(t.id), Some((t.name.as_str(), t.detail.as_str())), "{code}");
                }
            }
            // The numbers in the unlock conditions stay on their own trophy.
            let digits = |i: usize| -> String {
                pack.trophies[i].detail.chars().filter(char::is_ascii_digit).collect()
            };
            assert_eq!(digits(3), "1000", "{code}");
            assert_eq!(digits(8), "99", "{code}");
            assert!(pack.trophies[0].detail.contains("SPLASH"), "{code}");
            assert!(pack.trophies[10].detail.contains("SPLASH"), "{code}");
            assert!(pack.trophies[11].detail.contains("E.G.G."), "{code}");
        }
        let unknown = load_pack(&trp, "xx").unwrap();
        for (a, b) in unknown.trophies.iter().zip(&en.trophies) {
            assert_eq!((&a.name, &a.detail), (&b.name, &b.detail), "unknown language falls back");
        }
    }

    #[test]
    fn missing_or_corrupt_trp_is_an_error() {
        let dir = std::env::temp_dir().join(format!("s4-trophy-badtrp-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        assert!(load_pack(&dir.join("none.trp"), "en").is_err());
        let bad = dir.join("bad.trp");
        fs::write(&bad, vec![0u8; 256]).unwrap();
        assert!(load_pack(&bad, "en").is_err());
        if let Some(trp) = real_trp() {
            let bytes = fs::read(trp).unwrap();
            fs::write(&bad, &bytes[..bytes.len() / 2]).unwrap();
            assert!(load_pack(&bad, "en").is_err());
        }
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn malformed_supplement_is_rejected_whole() {
        let text = supplementary_text("trophy_ru.json").unwrap();
        assert_eq!(parse_supplementary(text).unwrap().trophies.len(), 12);
        assert!(parse_supplementary(&text[..text.find("\"id\": 6").unwrap()]).is_none());
        assert!(parse_supplementary("{ invalid").is_none());
        assert!(parse_supplementary(
            r#"{"trophies":[{"id":0,"name":"a","detail":"b"},{"id":1,"name":"c"}]}"#
        )
        .is_none());
    }

    #[test]
    fn generic_portuguese_matches_brazilian() {
        let a = load_supplementary_file("trophy_pt.json").unwrap();
        let b = load_supplementary_file("trophy_pt-BR.json").unwrap();
        assert_eq!(a.trophies, b.trophies);
    }
}
