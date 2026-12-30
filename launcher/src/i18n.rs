//! Launcher internationalization. English is the universal fallback.
//! Translation files live in `launcher/locales/` and are compiled in.

use serde_json::Value;
use std::collections::BTreeMap;
use std::sync::{OnceLock, RwLock};

const FALLBACK: &str = "en";

struct Catalog {
    lang: String,
    tables: BTreeMap<String, BTreeMap<String, String>>,
}

static CATALOG: OnceLock<RwLock<Catalog>> = OnceLock::new();

fn catalog() -> &'static RwLock<Catalog> {
    CATALOG.get_or_init(|| {
        let mut tables = BTreeMap::new();
        for (code, raw) in EMBEDDED {
            tables.insert((*code).to_string(), parse_table(raw));
        }
        RwLock::new(Catalog {
            lang: detect_os_language(),
            tables,
        })
    })
}

fn parse_table(raw: &str) -> BTreeMap<String, String> {
    let mut out = BTreeMap::new();
    let Ok(Value::Object(map)) = serde_json::from_str::<Value>(raw) else {
        return out;
    };
    for (k, v) in map {
        if let Some(s) = v.as_str() {
            out.insert(k, s.to_string());
        }
    }
    out
}

const EMBEDDED: &[(&str, &str)] = &[
    ("en", include_str!("../locales/en.json")),
    ("pt-BR", include_str!("../locales/pt-BR.json")),
    ("pt-PT", include_str!("../locales/pt-PT.json")),
    ("es", include_str!("../locales/es.json")),
    ("fr", include_str!("../locales/fr.json")),
    ("de", include_str!("../locales/de.json")),
    ("it", include_str!("../locales/it.json")),
    ("ja", include_str!("../locales/ja.json")),
    ("ko", include_str!("../locales/ko.json")),
    ("zh-CN", include_str!("../locales/zh-CN.json")),
    ("zh-TW", include_str!("../locales/zh-TW.json")),
    ("ru", include_str!("../locales/ru.json")),
    ("nl", include_str!("../locales/nl.json")),
    ("pl", include_str!("../locales/pl.json")),
    ("tr", include_str!("../locales/tr.json")),
    ("uk", include_str!("../locales/uk.json")),
];

pub fn supported_languages() -> &'static [(&'static str, &'static str)] {
    &[
        ("pt-BR", "Português (Brasil)"),
        ("pt-PT", "Português (Portugal)"),
        ("en", "English"),
        ("es", "Español"),
        ("fr", "Français"),
        ("de", "Deutsch"),
        ("it", "Italiano"),
        ("ja", "日本語"),
        ("ko", "한국어"),
        ("zh-CN", "简体中文"),
        ("zh-TW", "繁體中文"),
        ("ru", "Русский"),
        ("nl", "Nederlands"),
        ("pl", "Polski"),
        ("tr", "Türkçe"),
        ("uk", "Українська"),
    ]
}

pub fn detect_os_language() -> String {
    #[cfg(windows)]
    {
        if let Some(raw) = windows_user_locale() {
            return normalize_lang(&raw);
        }
    }
    #[cfg(any(target_os = "android", switch))]
    let raw = crate::platform::host::os_locale();
    #[cfg(not(any(target_os = "android", switch)))]
    let raw = std::env::var("LC_ALL")
        .or_else(|_| std::env::var("LC_MESSAGES"))
        .or_else(|_| std::env::var("LANG"))
        .unwrap_or_else(|_| "en".to_string());
    normalize_lang(&raw)
}

#[cfg(windows)]
fn windows_user_locale() -> Option<String> {
    use windows_sys::Win32::Globalization::GetUserDefaultLocaleName;
    let mut buf = [0u16; 85];
    let n = unsafe { GetUserDefaultLocaleName(buf.as_mut_ptr(), buf.len() as i32) };
    if n <= 1 {
        return None;
    }
    let end = (n as usize).saturating_sub(1);
    Some(String::from_utf16_lossy(&buf[..end]))
}

pub fn normalize_lang(raw: &str) -> String {
    let cleaned = raw.split('.').next().unwrap_or(raw).replace('_', "-");
    let lower = cleaned.to_ascii_lowercase();
    let mapped = match lower.as_str() {
        "pt" | "pt-br" => "pt-BR",
        "pt-pt" => "pt-PT",
        "zh" | "zh-cn" | "zh-hans" | "zh-sg" => "zh-CN",
        "zh-tw" | "zh-hant" | "zh-hk" | "zh-mo" => "zh-TW",
        "en" | "en-us" | "en-gb" => "en",
        other => {
            if let Some((base, _)) = other.split_once('-') {
                return supported_languages()
                    .iter()
                    .find(|(code, _)| code.eq_ignore_ascii_case(other) || *code == base)
                    .map(|(code, _)| (*code).to_string())
                    .unwrap_or_else(|| FALLBACK.to_string());
            }
            other
        }
    };
    if supported_languages().iter().any(|(code, _)| *code == mapped) {
        mapped.to_string()
    } else {
        FALLBACK.to_string()
    }
}

pub fn set_language(code: &str) {
    let lang = normalize_lang(code);
    if let Ok(mut cat) = catalog().write() {
        cat.lang = lang;
    }
}

pub fn current_language() -> String {
    catalog()
        .read()
        .map(|c| c.lang.clone())
        .unwrap_or_else(|_| FALLBACK.to_string())
}

/// Translates `key`. On Android a `<key>_android` entry wins (on the Switch `<key>_switch`, then that one), for texts that would
/// otherwise describe a computer (paths, OpenGL, window handling).
pub fn t(key: &str) -> String {
    #[cfg(switch)]
    if key.starts_with("gameplay.") || key.starts_with("recomp.drop_") {
        return nintendo_buttons(key, &lookup(key));
    }
    #[cfg(any(target_os = "android", switch))]
    for platform in if cfg!(switch) { &["switch", "android"][..] } else { &["android"][..] } {
        let specific = format!("{key}_{platform}");
        let text = lookup(&specific);
        if text != specific {
            return text;
        }
    }
    lookup(key)
}

/// The texts name the buttons as the PlayStation does. On the Switch its X is another button,
/// so a text that says "press X" for the jump would teach the wrong one.
#[cfg(any(switch, test))]
fn nintendo_buttons(key: &str, text: &str) -> String {
    // Longer names first: "Квадрате" before "Квадрат".
    const NAMES: [(&str, &str); 52] = [
        ("Na Cruz", "No B"), ("Karede", "Y’de"), ("Çarpıda", "B’de"), ("Kare", "Y"), ("Çarpı’ya", "B’ye"), ("Çarpı’da", "B’de"),
        ("Çarpı", "B"), ("Üçgen", "X"), ("Quadrado", "Y"), ("Xis", "B"), ("Cruz", "B"), ("X", "B"), ("Triângulo", "X"),
        ("Cuadrado", "Y"), ("Triángulo", "X"), ("Quadrato", "Y"), ("Croce", "B"), ("Triangolo", "X"), ("Quadrat", "Y"),
        ("Kreuz", "B"), ("Dreieck", "X"), ("Square", "Y"), ("Cross", "B"), ("Triangle", "X"), ("Carré", "Y"), ("Croix", "B"),
        ("Vierkant", "Y"), ("Kruis", "B"), ("Driehoek", "X"), ("Kwadracie", "Y"), ("Kwadrat", "Y"), ("Krzyżyku", "B"),
        ("Krzyżyk", "B"), ("Trójkąt", "X"), ("Квадрате", "Y"), ("Квадраті", "Y"), ("Квадрат", "Y"), ("Кресте", "B"),
        ("Крест", "B"), ("Хресті", "B"), ("Хрест", "B"), ("Треугольник", "X"), ("Трикутник", "X"), ("네모", "Y"), ("엑스", "B"),
        ("方块键", "Y 键"), ("叉键", "B 键"), ("方塊鍵", "Y 鍵"), ("叉鍵", "B 鍵"), ("□", "Y"), ("×", "B"), ("△", "X"),
    ];
    // What follows the first sentence there says what the PlayStation names are on other controllers.
    let text = if key == "gameplay.buttons_touch" {
        text.find(['.', '。']).map_or(text, |end| &text[..end + if text[end..].starts_with('。') { 3 } else { 1 }])
    } else {
        text
    };
    let (mut out, mut rest) = (String::new(), text);
    while let Some(c) = rest.chars().next() {
        let inside = out.ends_with(char::is_lowercase);
        let found = NAMES.iter().filter(|_| !inside).find(|(name, _)| {
            rest.strip_prefix(name).is_some_and(|after| !c.is_uppercase() || !after.starts_with(|n: char| n.is_lowercase()))
        });
        if let Some((name, nintendo)) = found {
            out.push_str(nintendo);
            rest = &rest[name.len()..];
        } else {
            out.push(c);
            rest = &rest[c.len_utf8()..];
        }
    }
    out
}

fn lookup(key: &str) -> String {
    let Ok(cat) = catalog().read() else {
        return key.to_string();
    };
    if let Some(table) = cat.tables.get(&cat.lang) {
        if let Some(value) = table.get(key) {
            return value.clone();
        }
    }
    if cat.lang != FALLBACK {
        if let Some(table) = cat.tables.get(FALLBACK) {
            if let Some(value) = table.get(key) {
                return value.clone();
            }
        }
    }
    key.to_string()
}

/// Every text whose key begins with one of `prefixes`, for the game to use.
pub fn group(prefixes: &[&str]) -> BTreeMap<String, String> {
    let keys: Vec<String> = match catalog().read() {
        Ok(cat) => cat.tables.get(FALLBACK).into_iter().flat_map(BTreeMap::keys).filter(|k| prefixes.iter().any(|p| k.starts_with(p))).cloned().collect(),
        Err(_) => Vec::new(),
    };
    keys.into_iter().map(|k| (k.clone(), t(&k))).collect()
}

pub fn tf(key: &str, args: &[(&str, &str)]) -> String {
    let mut out = t(key);
    for (name, value) in args {
        out = out.replace(&format!("{{{name}}}"), value);
    }
    out
}

pub fn datetime_pattern() -> &'static str {
    match current_language().as_str() {
        "en" => "%Y-%m-%d %H:%M:%S",
        "ja" | "zh-CN" | "zh-TW" | "ko" => "%Y/%m/%d %H:%M:%S",
        "de" | "nl" | "pl" | "tr" | "ru" | "uk" => "%d.%m.%Y %H:%M:%S",
        _ => "%d/%m/%Y %H:%M:%S",
    }
}

pub fn format_datetime_local(raw: &str) -> String {
    let parsed = chrono::NaiveDateTime::parse_from_str(raw, "%Y-%m-%d %H:%M:%S")
        .ok()
        .or_else(|| {
            chrono::DateTime::parse_from_rfc3339(raw)
                .ok()
                .map(|dt| dt.with_timezone(&chrono::Local).naive_local())
        });
    parsed
        .map(|dt| dt.format(datetime_pattern()).to_string())
        .unwrap_or_else(|| raw.to_string())
}

pub fn format_decimal(value: f64, digits: usize) -> String {
    let raw = format!("{value:.digits$}");
    match current_language().as_str() {
        "en" | "ja" | "zh-CN" | "zh-TW" | "ko" => raw,
        _ => raw.replace('.', ","),
    }
}

pub fn missing_keys() -> Vec<String> {
    let Ok(cat) = catalog().read() else {
        return vec!["catalog".to_string()];
    };
    let Some(en) = cat.tables.get(FALLBACK) else {
        return vec!["en".to_string()];
    };
    let mut missing = Vec::new();
    for (code, table) in &cat.tables {
        for key in en.keys() {
            if !table.contains_key(key) {
                missing.push(format!("{code}:{key}"));
            }
        }
        for key in table.keys() {
            if !en.contains_key(key) {
                missing.push(format!("{code}:extra:{key}"));
            }
        }
    }
    missing
}

#[cfg(test)]
pub fn test_lock() -> std::sync::MutexGuard<'static, ()> {
    static LOCK: std::sync::Mutex<()> = std::sync::Mutex::new(());
    LOCK.lock().unwrap_or_else(|e| e.into_inner())
}

#[cfg(test)]
mod tests {
    use super::*;

    /// In every language: no PlayStation name is left, and each text names the same buttons as in English.
    #[test]
    fn the_switch_names_its_own_buttons() {
        let count = |text: &str| {
            ["B", "Y", "X"].map(|b| text.split(|c: char| !c.is_ascii_alphanumeric()).filter(|w| *w == b).count())
        };
        let texts = |lang: &str| {
            let table: std::collections::HashMap<String, String> = serde_json::from_str(EMBEDDED.iter().find(|l| l.0 == lang).unwrap().1).unwrap();
            ["mode_new_d", "drop_square", "drop_cross", "drop_square_how", "drop_cross_how", "peel_out_how", "super_button", "buttons_touch"]
                .map(|k| format!("gameplay.{k}"))
                .into_iter()
                .chain(["recomp.drop_square".into(), "recomp.drop_cross".into()])
                .map(|k| (k.clone(), nintendo_buttons(&k, &table[&k])))
                .collect::<Vec<_>>()
        };
        let english = texts("en");
        for (lang, _) in EMBEDDED {
            for ((key, text), (_, en)) in texts(lang).iter().zip(&english) {
                println!("{lang} {text}");
                assert_eq!(count(text), count(en), "{lang} {key}: {text}");
            }
        }
    }

    #[test]
    fn catalogs_share_english_keys() {
        let _guard = test_lock();
        set_language("en");
        assert!(missing_keys().is_empty(), "{:?}", missing_keys());
        assert_eq!(t("nav.home"), "Home");
        set_language("pt-BR");
        assert_eq!(t("nav.home"), "Início");
        set_language("xx");
        assert_eq!(current_language(), "en");
        for (code, _) in supported_languages() {
            set_language(code);
            assert_eq!(current_language(), *code);
            assert!(!t("nav.home").is_empty());
            assert_ne!(t("nav.home"), "nav.home");
            assert!(!t("import.select_zip").is_empty());
            assert_ne!(t("import.select_zip"), "import.select_zip");
        }
        set_language("ja");
        assert!(t("nav.home").chars().any(|c| !c.is_ascii()));
        set_language("zh-CN");
        assert!(t("import.title").chars().any(|c| !c.is_ascii()));
        set_language("ko");
        assert!(t("audio.title").chars().any(|c| !c.is_ascii()));
        set_language("ja");
        assert_eq!(
            format_datetime_local("2026-12-20 17:48:00"),
            "2026/12/20 17:48:00"
        );
        set_language("pt-BR");
        assert_eq!(
            format_datetime_local("2026-12-20 17:48:00"),
            "20/12/2026 17:48:00"
        );
        assert_eq!(format_decimal(12.5, 1), "12,5");
        set_language("en");
        assert_eq!(format_decimal(12.5, 1), "12.5");
    }

    #[test]
    fn achievement_ui_has_no_english_values_in_translated_locales() {
        let _guard = test_lock();
        set_language("en");
        let keys = [
            "achievements.title", "achievements.subtitle", "achievements.total",
            "achievements.unlocked", "achievements.locked", "achievements.percent",
            "achievements.last", "achievements.none_yet", "achievements.filter.all",
            "achievements.filter.unlocked", "achievements.filter.locked",
            "achievements.search", "achievements.locked_state", "achievements.unlocked_state",
            "achievements.unlocked_at", "achievements.origin", "achievements.missing_pack",
        ];
        set_language("en");
        let english: Vec<(String, String)> = keys.iter()
            .map(|key| ((*key).to_string(), t(key)))
            .collect();
        for (code, _) in supported_languages() {
            if *code == "en" { continue; }
            set_language(code);
            for (key, expected_en) in &english {
                let value = t(key);
                assert_ne!(value, *expected_en,
                    "achievement UI key {key} remains English in {code}");
            }
        }
        set_language("en");
    }

    #[test]
    fn catalogs_have_no_empty_translations() {
        let missing = missing_keys();
        assert!(missing.is_empty(), "{missing:?}");
        for (code, raw) in EMBEDDED {
            let table = parse_table(raw);
            for (key, value) in table {
                assert!(!value.trim().is_empty(), "{code}:{key} is empty");
            }
        }
    }
}
