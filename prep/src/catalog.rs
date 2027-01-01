//! The editions of the game that have a runtime. docs/REGIONS.md
//!
//! Europe sold the full game: its EBOOT needs the buyer's `.rap`. In North America and
//! Japan the store had one package for everybody, a trial, and sold a second package that
//! unlocks it. Those open without a licence; the unlock package and its `.rap` are optional
//! and, without them, the game is the trial it always was.

#[derive(Debug, Clone)]
pub struct TitleSpec {
    pub title_id: &'static str,
    pub content_id: &'static str,
    pub display_title: &'static str,
    pub region_code: &'static str,
    /// The licence of the game or, in a trial edition, of the package that unlocks it.
    pub expected_rap_filename: &'static str,
    /// Trial editions: the content ID of the package that unlocks the full game.
    pub unlock_content_id: Option<&'static str>,
    /// SHA-256 of the EBOOT ELF that the shipped native runtime was recompiled from.
    pub expected_elf_sha256: &'static str,
    pub expected_audio_notify_key: &'static str,
    pub required_files: &'static [&'static str],
}

impl TitleSpec {
    pub fn is_trial(&self) -> bool {
        self.unlock_content_id.is_some()
    }
}

const REQUIRED_FILES: &[&str] = &["PARAM.SFO", "USRDIR/EBOOT.BIN", "USRDIR/data.cpk"];

pub const SONIC4_EU: TitleSpec = TitleSpec {
    title_id: "NPEB00153",
    content_id: "EP0177-NPEB00153_00-SONICDL000000000",
    display_title: "Sonic the Hedgehog 4: Episode I",
    region_code: "EU",
    expected_rap_filename: "EP0177-NPEB00153_00-SONICDL000000000.rap",
    unlock_content_id: None,
    expected_elf_sha256: "d212badebbeb2eb0ea0f08604fb44a7c7fb1953d69f7a4b58879cec54e7221ce",
    expected_audio_notify_key: "0x8000CAFE02460300",
    required_files: REQUIRED_FILES,
};

pub const SONIC4_US: TitleSpec = TitleSpec {
    title_id: "NPUB30127",
    content_id: "UP0177-NPUB30127_00-SONICDLTRIAL0000",
    display_title: "Sonic the Hedgehog 4: Episode I",
    region_code: "US",
    expected_rap_filename: "UP0177-NPUB30127_00-SONICDLLICENSE00.rap",
    unlock_content_id: Some("UP0177-NPUB30127_00-SONICDLLICENSE00"),
    expected_elf_sha256: "bc9c54860945c4f5e8d6f318348ee786465f5f780003b664f59a8a6117d9df69",
    expected_audio_notify_key: "0x8000CAFE02460300",
    required_files: REQUIRED_FILES,
};

pub const SONIC4_JP: TitleSpec = TitleSpec {
    title_id: "NPJB00035",
    content_id: "JP0177-NPJB00035_00-SONICDLTRIAL0000",
    display_title: "Sonic the Hedgehog 4: Episode I",
    region_code: "JP",
    expected_rap_filename: "JP0177-NPJB00035_00-SONICDLLICENSE00.rap",
    unlock_content_id: Some("JP0177-NPJB00035_00-SONICDLLICENSE00"),
    expected_elf_sha256: "eaccd5aca3dc673b435ce5c93a3c2853fa050385ac700f89967967bc6f2900e3",
    expected_audio_notify_key: "0x8000CAFE02460300",
    required_files: REQUIRED_FILES,
};

pub const SUPPORTED: &[TitleSpec] = &[SONIC4_EU, SONIC4_US, SONIC4_JP];

/// Editions known to exist whose program nobody has recompiled yet, so that the refusal
/// can say what the package is. An edition moves to `SUPPORTED` with its map in
/// `runtime/regions` and the hash of its ELF.
pub const NOT_YET: &[(&str, &str)] = &[("NPHB00187", "Sonic the Hedgehog 4: Episode I, Asia")];

pub fn not_yet(title_id: &str) -> Option<&'static str> {
    NOT_YET.iter().find(|(t, _)| t.eq_ignore_ascii_case(title_id.trim())).map(|(_, name)| *name)
}

/// The edition that the package with this content ID unlocks.
pub fn find_by_unlock_content_id(content_id: &str) -> Option<&'static TitleSpec> {
    let c = content_id.trim();
    SUPPORTED.iter().find(|s| s.unlock_content_id.is_some_and(|u| u.eq_ignore_ascii_case(c)))
}

/// Why a package was refused, for `ErrorKind::UnsupportedGame`.
pub fn unsupported_message(content_id: &str) -> String {
    let tid = title_id_from_content_id(content_id);
    if let Some(name) = not_yet(&tid) {
        return format!("{name} ({tid}) is not supported yet");
    }
    let ids: Vec<&str> = SUPPORTED.iter().map(|s| s.title_id).collect();
    format!("unsupported package {content_id} ({tid}). Supported: Sonic the Hedgehog 4: Episode I, {}", ids.join(", "))
}

pub fn find_by_content_id(content_id: &str) -> Option<&'static TitleSpec> {
    let c = content_id.trim();
    SUPPORTED.iter().find(|s| s.content_id.eq_ignore_ascii_case(c))
}

pub fn find_by_title_id(title_id: &str) -> Option<&'static TitleSpec> {
    let t = title_id.trim();
    SUPPORTED.iter().find(|s| s.title_id.eq_ignore_ascii_case(t))
}

/// `EP0177-NPEB00153_00-SONICDL000000000` -> `NPEB00153`.
pub fn title_id_from_content_id(cid: &str) -> String {
    cid.split('-')
        .nth(1)
        .and_then(|s| s.split('_').next())
        .map(|s| s.to_ascii_uppercase())
        .unwrap_or_default()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn title_id_parsing() {
        assert_eq!(title_id_from_content_id(SONIC4_EU.content_id), "NPEB00153");
        assert_eq!(title_id_from_content_id("garbage"), "");
        assert!(find_by_content_id("ep0177-npeb00153_00-sonicdl000000000").is_some());
        assert!(find_by_title_id("NPUB00000").is_none());
    }

    #[test]
    fn editions_are_consistent() {
        for s in SUPPORTED {
            assert_eq!(title_id_from_content_id(s.content_id), s.title_id);
            assert_eq!(s.expected_elf_sha256.len(), 64);
            assert_eq!(s.expected_rap_filename, format!("{}.rap", s.unlock_content_id.unwrap_or(s.content_id)));
            assert!(not_yet(s.title_id).is_none());
            // A package that unlocks a game is never taken for the game.
            if let Some(unlock) = s.unlock_content_id {
                assert!(find_by_content_id(unlock).is_none());
                assert_eq!(find_by_unlock_content_id(unlock).unwrap().title_id, s.title_id);
            }
        }
        assert!(unsupported_message("HP0177-NPHB00187_00-SONICDLTRIAL0000").contains("not supported yet"));
    }
}
