//! The small menu over the game on a PC: its texts, as pictures in the lettering of the game.
//! `runtime/common/quick_menu/quick_menu_draw.c` reads them and has the same order.

use crate::i18n::{self, t};
use crate::paths::AppPaths;
use sonic4_l10n::{style, text};
use std::path::PathBuf;
use std::{fs, io};

/// Names the file for the runtime.
pub const KEY: &str = "SONIC4_QUICK_MENU";
const SCALE: f32 = 1.5;
const HEIGHT: usize = 56;

pub fn file(paths: &AppPaths) -> PathBuf {
    paths.config_dir().join("quick_menu.bin")
}

fn pictures(lang: &str, words: impl Fn(&str) -> String) -> Option<Vec<u8>> {
    let rows = ["quick.resume", "quick.overlay_show", "quick.overlay_hide", "quick.launcher"];
    let mut texts = vec![("option_on", words("quick.title")), ("label_small", words("quick.note"))];
    texts.extend(rows.iter().flat_map(|key| [("label", words(key)), ("option_on", words(key))]));
    let fonts = text::Fonts::new(lang);
    let mut out = b"S4QM".to_vec();
    out.extend((texts.len() as u32).to_le_bytes());
    for (name, words) in &texts {
        let image = text::line(&fonts, &style::style(name)?, words, SCALE, HEIGHT)?;
        out.extend((image.w as u16).to_le_bytes());
        out.extend((image.h as u16).to_le_bytes());
        out.extend(image.px.iter().flatten());
    }
    Some(out)
}

/// Before a start of the game. Without the file, Esc closes the game as it did before.
pub fn write(paths: &AppPaths) -> io::Result<()> {
    let bytes = pictures(&i18n::current_language(), t).ok_or(io::ErrorKind::InvalidData)?;
    let file = file(paths);
    if fs::read(&file).is_ok_and(|old| old == bytes) {
        return Ok(());
    }
    fs::write(file.with_extension("part"), bytes)?;
    fs::rename(file.with_extension("part"), file)
}

#[cfg(test)]
mod tests {
    #[test]
    fn every_language_has_its_menu() {
        let _lock = crate::i18n::test_lock();
        let before = crate::i18n::current_language();
        for (lang, _) in crate::i18n::supported_languages() {
            crate::i18n::set_language(lang);
            let words = |key: &str| crate::i18n::t(key);
            let bytes = super::pictures(lang, words).unwrap();
            assert_eq!((&bytes[..4], bytes[4]), (&b"S4QM"[..], 10), "{lang}");
            let fonts = sonic4_l10n::text::Fonts::new(lang);
            for key in ["quick.title", "quick.note", "quick.resume", "quick.overlay_show", "quick.overlay_hide", "quick.launcher"] {
                assert_eq!(fonts.missing_anywhere(&words(key)), Vec::<char>::new(), "{lang} {key}");
            }
        }
        crate::i18n::set_language(&before);
    }
}
