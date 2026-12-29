//! Translations, one JSON object per language: identifier to text.

use std::collections::BTreeMap;

pub const LANGUAGES: [&str; 16] = [
    "pt-BR", "pt-PT", "en", "es", "fr", "de", "it", "ja", "ko", "zh-CN", "zh-TW", "ru", "nl", "pl",
    "tr", "uk",
];

pub struct Source {
    pub text: String,
    pub context: String,
}

/// Every identifier with the original English text and where it is used.
pub fn index() -> BTreeMap<String, Source> {
    let v: serde_json::Value =
        serde_json::from_str(include_str!("../catalog/index.json")).expect("index.json");
    let s = |v: &serde_json::Value| v.as_str().unwrap_or_default().to_string();
    v.as_object()
        .expect("index.json")
        .iter()
        .map(|(k, v)| (k.clone(), Source { text: s(&v["text"]), context: s(&v["context"]) }))
        .collect()
}

/// Texts the runtime draws itself, with the font of the language, instead of a texture.
pub fn runtime_text(id: &str) -> bool {
    id.starts_with("trophy.") || id.starts_with("motion.")
}

pub fn texts(lang: &str) -> Option<BTreeMap<String, String>> {
    macro_rules! load {
        ($($l:literal),*) => {
            match lang {
                $($l => include_str!(concat!("../catalog/", $l, ".json")),)*
                _ => return None,
            }
        };
    }
    let json = load!(
        "pt-BR", "pt-PT", "en", "es", "fr", "de", "it", "ja", "ko", "zh-CN", "zh-TW", "ru", "nl",
        "pl", "tr", "uk"
    );
    Some(serde_json::from_str(json).expect("catalogue JSON"))
}
