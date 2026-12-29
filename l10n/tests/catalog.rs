//! The catalogues: complete, consistent, and drawable with the bundled fonts.

use sonic4_l10n::{catalog, overlay, slot, text::Fonts};
use std::collections::{BTreeMap, BTreeSet};

const REDRAWN: [&str; 10] = ["pt-BR", "pt-PT", "ko", "zh-CN", "zh-TW", "ru", "nl", "pl", "tr", "uk"];

fn all() -> BTreeMap<&'static str, BTreeMap<String, String>> {
    catalog::LANGUAGES.iter().map(|l| (*l, catalog::texts(l).unwrap())).collect()
}

fn icons(t: &str) -> Vec<&str> {
    let mut v: Vec<&str> = t.split('{').skip(1).map(|p| p.split('}').next().unwrap()).collect();
    v.sort();
    v
}

#[test]
fn every_language_of_the_launcher_is_supported() {
    let i18n = std::fs::read_to_string(concat!(env!("CARGO_MANIFEST_DIR"), "/../launcher/src/i18n.rs")).unwrap();
    for l in catalog::LANGUAGES {
        assert!(slot(l).is_some(), "{l}");
        assert!(i18n.contains(&format!("\"{l}\"")), "{l} is not in the launcher");
        assert!(std::path::Path::new(&format!("{}/../launcher/locales/{l}.json", env!("CARGO_MANIFEST_DIR"))).is_file());
    }
    let locales = std::fs::read_dir(concat!(env!("CARGO_MANIFEST_DIR"), "/../launcher/locales")).unwrap();
    for f in locales.flatten().filter(|f| f.path().extension().is_some_and(|e| e == "json")) {
        let l = f.path().file_stem().unwrap().to_string_lossy().into_owned();
        assert!(catalog::LANGUAGES.contains(&l.as_str()), "the game does not know the launcher language {l}");
    }
}

#[test]
fn nothing_is_missing_or_empty() {
    let index = catalog::index();
    let used: BTreeSet<String> = ["SP", "GE", "JP"]
        .iter()
        .flat_map(|s| overlay::layout(s).unwrap())
        .flat_map(|a| a.textures)
        .flat_map(|t| t.ids().map(|(i, _)| i.to_string()).collect::<Vec<_>>())
        .collect();
    for id in &used {
        assert!(index.contains_key(id), "{id} is drawn but not in index.json");
    }
    for id in index.keys().filter(|i| !catalog::runtime_text(i)) {
        assert!(used.contains(id), "{id} is never drawn");
    }
    for (lang, texts) in all() {
        for (id, t) in &texts {
            assert!(index.contains_key(id), "{lang}: unknown {id}");
            assert!(!t.trim().is_empty() && t.trim() == t, "{lang}: {id} is empty or padded");
            assert!(!t.contains("  ") && !t.contains('\u{fffd}'), "{lang}: {id}");
        }
        let must: Vec<&String> =
            index.keys().filter(|i| REDRAWN.contains(&lang) || catalog::runtime_text(i)).collect();
        let missing: Vec<_> = must.iter().filter(|i| !texts.contains_key(**i)).collect();
        assert!(missing.is_empty(), "{lang}: missing {missing:?}");
    }
}

#[test]
fn placeholders_and_numbers_survive() {
    let index = catalog::index();
    let digits = |t: &str| -> String { t.chars().filter(char::is_ascii_digit).collect() };
    for (lang, texts) in all() {
        for (id, t) in &texts {
            // The German layout has no logo in this line; "a Chaos Emerald was won" needs none.
            if id != "result.emerald" {
                assert_eq!(icons(t), icons(&index[id].text), "{lang}: {id}: {t}");
            }
            let (a, b) = (digits(&index[id].text), digits(t));
            // More digits are fine ("1UP", "1, 2 and 3"); none of the original may be lost.
            let mut rest = b.chars();
            assert!(a.chars().all(|c| rest.any(|d| d == c)), "{lang}: {id}: numbers {a} / {b}: {t}");
        }
    }
}

#[test]
fn scripts_are_not_mixed() {
    // Names that stay in Latin letters everywhere.
    let plain = |t: &str| {
        let mut s = t.to_string();
        while let (Some(a), Some(b)) = (s.find('{'), s.find('}')) {
            s.replace_range(a..=b, " ");
        }
        s
    };
    let cyr = |c: char| ('\u{400}'..='\u{4ff}').contains(&c);
    let han = |c: char| ('\u{4e00}'..='\u{9fff}').contains(&c);
    let kana = |c: char| ('\u{3040}'..='\u{30ff}').contains(&c) && c != '・' && c != 'ー';
    let hangul = |c: char| ('\u{ac00}'..='\u{d7a3}').contains(&c);
    for (lang, texts) in all() {
        for (id, t) in &texts {
            let t = plain(t);
            let has = |f: &dyn Fn(char) -> bool| t.chars().any(f);
            let (c, h, k, g) = (has(&cyr), has(&han), has(&kana), has(&hangul));
            let ok = match lang {
                "ru" | "uk" => !h && !k && !g,
                "zh-CN" | "zh-TW" => !c && !k && !g,
                "ja" => !c && !g,
                "ko" => !c && !h && !k,
                _ => !c && !h && !k && !g,
            };
            assert!(ok, "{lang}: {id}: {t}");
            // Letters of the sister language.
            if lang == "ru" {
                assert!(!t.chars().any(|c| "іїєґІЇЄҐ".contains(c)), "{id}: {t}");
            }
            if lang == "uk" {
                assert!(!t.chars().any(|c| "ыэёъЫЭЁЪ".contains(c)), "{id}: {t}");
            }
            // No single word may mix Latin and Cyrillic look-alikes.
            for w in t.split(|c: char| !c.is_alphabetic()) {
                assert!(!(w.chars().any(cyr) && w.chars().any(|c| c.is_ascii_alphabetic())), "{lang}: {id}: {w}");
            }
        }
    }
}

#[test]
fn untranslated_english_is_deliberate() {
    let index = catalog::index();
    for lang in REDRAWN {
        let texts = catalog::texts(lang).unwrap();
        let same: Vec<&String> = texts
            .iter()
            .filter(|(id, t)| **t == index[*id].text && t.split(' ').count() > 2 && t.chars().any(char::is_lowercase))
            .map(|(id, _)| id)
            .collect();
        assert!(same.is_empty(), "{lang}: still English: {same:?}");
    }
}

#[test]
fn fonts_hold_every_character() {
    for (lang, texts) in all() {
        let fonts = Fonts::new(lang);
        let mut lost = BTreeSet::new();
        for t in texts.values() {
            lost.extend(fonts.missing_anywhere(t));
        }
        let extra = format!("{}/../launcher/data/trophy_{lang}.json", env!("CARGO_MANIFEST_DIR"));
        if let Ok(t) = std::fs::read_to_string(extra) {
            let v: serde_json::Value = serde_json::from_str(&t).unwrap();
            for e in v["trophies"].as_array().unwrap() {
                lost.extend(fonts.missing_anywhere(e["name"].as_str().unwrap()));
                lost.extend(fonts.missing_anywhere(e["detail"].as_str().unwrap()));
            }
        }
        assert!(lost.is_empty(), "{lang}: run tools/build_fonts.py, no glyph for {lost:?}");
    }
}

#[test]
fn trophies_use_the_words_of_the_game() {
    // (identifier, stem) pairs: the trophy list and the menus must agree.
    for (lang, words) in [
        ("pt-BR", ["Fase Especial", "Esmeralda", "Anéis"]),
        ("pt-PT", ["Nível Especial", "Esmeralda", "Anéis"]),
        ("ru", ["Особ", "Изумруд", "кольц"]),
        ("uk", ["Особлив", "Смарагд", "кіл"]),
        ("pl", ["Specjaln", "Szmaragd", "pierścieni"]),
        ("nl", ["speciaal level", "Emerald", "ringen"]),
        ("tr", ["Özel Bölüm", "Zümrü", "halka"]),
        ("ko", ["스페셜 스테이지", "카오스 에메랄드", "링"]),
        ("zh-CN", ["特殊关卡", "混沌翡翠", "金环"]),
        ("zh-TW", ["特殊關卡", "混沌翡翠", "金環"]),
    ] {
        let game: String = catalog::texts(lang).unwrap().values().cloned().collect::<Vec<_>>().join("\n");
        let path = format!("{}/../launcher/data/trophy_{lang}.json", env!("CARGO_MANIFEST_DIR"));
        let trophies = std::fs::read_to_string(path).unwrap();
        for w in words {
            assert!(game.contains(w), "{lang}: game lacks {w}");
            assert!(trophies.contains(w), "{lang}: trophies lack {w}");
        }
    }
}

#[test]
fn the_three_runtimes_share_the_same_files() {
    let read = |os: &str, f: &str| {
        let p = format!("{}/../runtime/{os}/ps3-native/external/ps3recomp/{f}", env!("CARGO_MANIFEST_DIR"));
        std::fs::read(&p).unwrap_or_else(|e| panic!("{p}: {e}"))
    };
    for f in [
        "runtime/ppu/s4_l10n_overlay.h",
        "libs/network/trophy_text.h",
        "libs/network/trophy_overlay.c",
        "libs/network/trophy_pack.c",
        "libs/network/sceNpTrophy.c",
    ] {
        for os in ["windows", "android"] {
            assert!(read("linux", f) == read(os, f), "{f} differs between linux and {os}");
        }
    }
    for os in ["linux", "windows", "android"] {
        let fs = String::from_utf8(read(os, "runtime/ppu/ppu_fs.cpp")).unwrap();
        let hooks = fs.matches("s4_overlay_read(").count();
        assert_eq!(hooks, if os == "linux" { 3 } else { 4 }, "{os}");
        assert_eq!(fs.matches("s4_overlay_open(").count(), 1, "{os}");
    }
}
