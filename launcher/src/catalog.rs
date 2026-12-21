use serde::{Deserialize, Serialize};

/// Supported game region. Designed to be extensible for future releases.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum GameRegion {
    Europe,
    #[allow(dead_code)]
    NorthAmerica,
    #[allow(dead_code)]
    Japan,
}

impl GameRegion {
    pub fn display_name(self) -> String {
        match self {
            GameRegion::Europe => crate::i18n::t("region.europe"),
            GameRegion::NorthAmerica => crate::i18n::t("region.north_america"),
            GameRegion::Japan => crate::i18n::t("region.japan"),
        }
    }

    #[allow(dead_code)]
    pub fn short_code(self) -> &'static str {
        match self {
            GameRegion::Europe => "EU",
            GameRegion::NorthAmerica => "US",
            GameRegion::Japan => "JP",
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
    pub expected_rap_filename: &'static str,
    pub expected_elf_sha256: &'static str,
    pub promoted_runtime_sha256: &'static str,
    pub expected_audio_notify_key: &'static str,
    #[allow(dead_code)]
    pub required_relative_files: &'static [&'static str],
    #[allow(dead_code)]
    pub optional_relative_files: &'static [&'static str],
}

pub const SONIC4_EU_RETAIL: SupportedTitleSpec = SupportedTitleSpec {
    title_id: "NPEB00153",
    content_id: "EP0177-NPEB00153_00-SONICDL000000000",
    display_title: "Sonic the Hedgehog 4: Episode I",
    subtitle: "EU Retail — PlayStation 3 Recompilation",
    region: GameRegion::Europe,
    release_label: "EU Retail (NPEB00153)",
    expected_rap_filename: "EP0177-NPEB00153_00-SONICDL000000000.rap",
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

pub const SUPPORTED_TITLES: &[SupportedTitleSpec] = &[SONIC4_EU_RETAIL];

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
