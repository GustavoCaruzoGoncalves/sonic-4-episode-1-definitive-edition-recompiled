use serde::{Deserialize, Serialize};

/// Supported game region. Designed to be extensible for future releases.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum GameRegion {
    Europe,
    NorthAmerica,
    Japan,
    Asia,
}

impl GameRegion {
    pub fn display_name(self) -> String {
        match self {
            GameRegion::Europe => crate::i18n::t("region.europe"),
            GameRegion::NorthAmerica => crate::i18n::t("region.north_america"),
            GameRegion::Japan => crate::i18n::t("region.japan"),
            GameRegion::Asia => crate::i18n::t("region.asia"),
        }
    }

    #[allow(dead_code)]
    pub fn short_code(self) -> &'static str {
        match self {
            GameRegion::Europe => "EU",
            GameRegion::NorthAmerica => "US",
            GameRegion::Japan => "JP",
            GameRegion::Asia => "AS",
        }
    }
}

/// Static definition of a supported game release.
/// Adding future regions/versions only requires adding entries to `SUPPORTED_TITLES`.
#[derive(Debug, Clone)]
pub struct SupportedTitleSpec {
    pub title_id: &'static str,
    pub content_id: &'static str,
    pub display_title: &'static str,
    #[allow(dead_code)]
    pub subtitle: &'static str,
    pub region: GameRegion,
    #[allow(dead_code)]
    pub release_label: &'static str,
    /// The licence of the game or, in a trial edition, of the package that unlocks it.
    pub expected_rap_filename: &'static str,
    /// Trial editions (docs/REGIONS.md): the package that makes them the full game.
    pub unlock_content_id: Option<&'static str>,
    pub expected_elf_sha256: &'static str,
    pub promoted_runtime_sha256: &'static str,
    pub expected_audio_notify_key: &'static str,
    #[allow(dead_code)]
    pub required_relative_files: &'static [&'static str],
    #[allow(dead_code)]
    pub optional_relative_files: &'static [&'static str],
}

impl SupportedTitleSpec {
    /// The package opens without a licence and is a trial until it is unlocked.
    pub fn is_trial(&self) -> bool {
        self.unlock_content_id.is_some()
    }

    /// What the `.rap` of this edition is for.
    pub fn licensed_content_id(&self) -> &'static str {
        self.unlock_content_id.unwrap_or(self.content_id)
    }

    pub fn is_unlock_package(&self, content_id: &str) -> bool {
        self.unlock_content_id.is_some_and(|u| u.eq_ignore_ascii_case(content_id.trim()))
    }

    /// "Sonic the Hedgehog 4: Episode I · Japan (NPJB00035)"
    pub fn edition_name(&self) -> String {
        format!("{} · {} ({})", self.display_title, self.region.display_name(), self.title_id)
    }
}

pub const SONIC4_EU_RETAIL: SupportedTitleSpec = SupportedTitleSpec {
    title_id: "NPEB00153",
    content_id: "EP0177-NPEB00153_00-SONICDL000000000",
    display_title: "Sonic the Hedgehog 4: Episode I",
    subtitle: "EU Retail — PlayStation 3 Recompilation",
    region: GameRegion::Europe,
    release_label: "EU Retail (NPEB00153)",
    expected_rap_filename: "EP0177-NPEB00153_00-SONICDL000000000.rap",
    unlock_content_id: None,
    expected_elf_sha256: "d212badebbeb2eb0ea0f08604fb44a7c7fb1953d69f7a4b58879cec54e7221ce",
    // Set by packaging/package_windows.ps1 from the runtime it bundles.
    promoted_runtime_sha256: match option_env!("SONIC4_RUNTIME_SHA256") {
        Some(sha) => sha,
        None => "",
    },
    expected_audio_notify_key: "0x8000CAFE02460300",
    required_relative_files: &["PARAM.SFO", "USRDIR/EBOOT.BIN", "USRDIR/data.cpk"],
    optional_relative_files: &[
        "ICON0.PNG",
        "PIC1.PNG",
        "SND0.AT3",
        "USRDIR/key.edat",
        "TROPDIR/NPWR00954_00/TROPHY.TRP",
    ],
};

pub const SONIC4_US: SupportedTitleSpec = SupportedTitleSpec {
    title_id: "NPUB30127",
    content_id: "UP0177-NPUB30127_00-SONICDLTRIAL0000",
    subtitle: "US — PlayStation 3 Recompilation",
    region: GameRegion::NorthAmerica,
    release_label: "US (NPUB30127)",
    expected_rap_filename: "UP0177-NPUB30127_00-SONICDLLICENSE00.rap",
    unlock_content_id: Some("UP0177-NPUB30127_00-SONICDLLICENSE00"),
    expected_elf_sha256: "bc9c54860945c4f5e8d6f318348ee786465f5f780003b664f59a8a6117d9df69",
    promoted_runtime_sha256: match option_env!("SONIC4_RUNTIME_SHA256_NPUB30127") {
        Some(sha) => sha,
        None => "",
    },
    ..SONIC4_EU_RETAIL
};

pub const SONIC4_JP: SupportedTitleSpec = SupportedTitleSpec {
    title_id: "NPJB00035",
    content_id: "JP0177-NPJB00035_00-SONICDLTRIAL0000",
    subtitle: "Japan — PlayStation 3 Recompilation",
    region: GameRegion::Japan,
    release_label: "Japan (NPJB00035)",
    expected_rap_filename: "JP0177-NPJB00035_00-SONICDLLICENSE00.rap",
    unlock_content_id: Some("JP0177-NPJB00035_00-SONICDLLICENSE00"),
    expected_elf_sha256: "eaccd5aca3dc673b435ce5c93a3c2853fa050385ac700f89967967bc6f2900e3",
    promoted_runtime_sha256: match option_env!("SONIC4_RUNTIME_SHA256_NPJB00035") {
        Some(sha) => sha,
        None => "",
    },
    ..SONIC4_EU_RETAIL
};

pub const SONIC4_ASIA: SupportedTitleSpec = SupportedTitleSpec {
    title_id: "NPHB00187",
    content_id: "HP0177-NPHB00187_00-SONICDLTRIAL0000",
    subtitle: "Asia — PlayStation 3 Recompilation",
    region: GameRegion::Asia,
    release_label: "Asia (NPHB00187)",
    expected_rap_filename: "HP0177-NPHB00187_00-SONICDLLICENSE00.rap",
    unlock_content_id: Some("HP0177-NPHB00187_00-SONICDLLICENSE00"),
    expected_elf_sha256: "5080a1ddafe871ce91bb6cb8b20538d835a8bf2790198a65ecabaa465df0a680",
    promoted_runtime_sha256: match option_env!("SONIC4_RUNTIME_SHA256_NPHB00187") {
        Some(sha) => sha,
        None => "",
    },
    ..SONIC4_EU_RETAIL
};

pub const SUPPORTED_TITLES: &[SupportedTitleSpec] = &[SONIC4_EU_RETAIL, SONIC4_US, SONIC4_JP, SONIC4_ASIA];

pub fn find_by_title_id(title_id: &str) -> Option<&'static SupportedTitleSpec> {
    let norm = title_id.trim().to_ascii_uppercase();
    SUPPORTED_TITLES
        .iter()
        .find(|spec| spec.title_id.eq_ignore_ascii_case(&norm))
}

pub fn find_by_content_id(content_id: &str) -> Option<&'static SupportedTitleSpec> {
    let norm = content_id.trim().to_ascii_uppercase();
    SUPPORTED_TITLES
        .iter()
        .find(|spec| spec.content_id.eq_ignore_ascii_case(&norm))
}

/// The edition a package belongs to, whether it is the game or what unlocks it. Another
/// package of the same title (a theme, a demo that is not listed) is not either.
pub fn find_by_package(content_id: &str) -> Option<&'static SupportedTitleSpec> {
    find_by_content_id(content_id).or_else(|| SUPPORTED_TITLES.iter().find(|s| s.is_unlock_package(content_id)))
}

/// "Europe (NPEB00153), ...", for the texts that say what can be imported.
pub fn supported_editions() -> String {
    let names: Vec<String> =
        SUPPORTED_TITLES.iter().map(|s| format!("{} ({})", s.region.display_name(), s.title_id)).collect();
    names.join(", ")
}

pub fn default_title() -> &'static SupportedTitleSpec {
    &SONIC4_EU_RETAIL
}

/// Persisted state of a registered game installation.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum GameInstallStatus {
    NotImported,
    ImportedNotPrepared,
    Preparing,
    PreparedReady,
    PreparationFailed,
    MissingOrInvalidRap,
    UnsupportedVersion,
}

impl GameInstallStatus {
    pub fn label_pt(&self) -> String {
        match self {
            Self::NotImported => crate::i18n::t("status.not_imported"),
            Self::ImportedNotPrepared => crate::i18n::t("status.imported"),
            Self::Preparing => crate::i18n::t("status.preparing"),
            Self::PreparedReady => crate::i18n::t("status.ready"),
            Self::PreparationFailed => crate::i18n::t("status.failed"),
            Self::MissingOrInvalidRap => crate::i18n::t("status.rap_bad"),
            Self::UnsupportedVersion => crate::i18n::t("status.unsupported"),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct InstalledGameRecord {
    pub title_id: String,
    pub content_id: String,
    pub title: String,
    pub region: GameRegion,
    pub app_version: String,
    pub source_path: String,
    pub source_kind: String, // "PKG" or "Directory"
    pub source_sha256: String,
    pub rap_filename: Option<String>,
    pub rap_valid: bool,
    pub prepared_dir: String,
    pub elf_path: String,
    pub elf_sha256: String,
    pub runtime_exe_path: String,
    pub runtime_exe_sha256: String,
    pub vfs_root: String,
    pub state_dir: String,
    pub build_identity: String,
    pub prepared_at: String,
    pub status: GameInstallStatus,
    pub last_error: Option<String>,
    pub icon_path: Option<String>,
    pub pic1_path: Option<String>,
}

impl InstalledGameRecord {
    pub fn spec(&self) -> Option<&'static SupportedTitleSpec> {
        find_by_title_id(&self.title_id)
    }

    /// A trial edition nobody has unlocked here.
    pub fn is_locked_trial(&self) -> bool {
        !self.rap_valid && self.spec().is_some_and(SupportedTitleSpec::is_trial)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The launcher and the preparation library must agree about every edition.
    #[test]
    fn editions_match_the_preparation_library() {
        assert_eq!(SUPPORTED_TITLES.len(), sonic4_prep::catalog::SUPPORTED.len());
        for (a, b) in SUPPORTED_TITLES.iter().zip(sonic4_prep::catalog::SUPPORTED) {
            assert_eq!(
                (a.title_id, a.content_id, a.expected_elf_sha256, a.expected_rap_filename, a.unlock_content_id),
                (b.title_id, b.content_id, b.expected_elf_sha256, b.expected_rap_filename, b.unlock_content_id)
            );
            assert_eq!(a.region.short_code(), b.region_code);
        }
    }

    #[test]
    fn a_package_is_the_game_or_its_key_or_nothing() {
        let us = find_by_package("UP0177-NPUB30127_00-SONICDLLICENSE00").unwrap();
        assert_eq!(us.title_id, "NPUB30127");
        assert!(us.is_unlock_package("up0177-npub30127_00-sonicdllicense00"));
        assert!(!us.is_unlock_package(us.content_id));
        assert!(find_by_package("UP0177-NPUB30127_00-SONICTHEME000000").is_none());
        assert!(!SONIC4_EU_RETAIL.is_trial());
        assert_eq!(SONIC4_EU_RETAIL.licensed_content_id(), SONIC4_EU_RETAIL.content_id);
    }
}
