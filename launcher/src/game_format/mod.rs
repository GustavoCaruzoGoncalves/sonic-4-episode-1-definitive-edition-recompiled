pub mod rap;
pub mod zip_import;

use crate::catalog::{find_by_content_id, find_by_title_id, SupportedTitleSpec};
use sha2::{Digest, Sha256};
use std::io::Read;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone)]
pub struct DetectedGameSource {
    pub path: PathBuf,
    pub title_id: String,
    pub content_id: String,
    pub title: String,
    pub app_version: String,
    pub supported_spec: Option<&'static SupportedTitleSpec>,
    pub missing_files: Vec<String>,
    pub file_count: usize,
}

impl DetectedGameSource {
    pub fn is_supported_and_valid(&self) -> bool {
        self.supported_spec.is_some() && self.missing_files.is_empty()
    }
}

/// Reads the unencrypted PKG header. With platform crypto material the entry
/// table and PARAM.SFO are also checked; without it only the identity is shown.
pub fn inspect_game_source(
    path: &Path,
    keys: Option<&sonic4_prep::keys::KeyStore>,
) -> Result<DetectedGameSource, String> {
    if !crate::platform::source_is_file(path) {
        return Err(crate::i18n::t("pkg.need_pkg"));
    }
    let mut f = crate::platform::open_source(path).map_err(|e| {
        crate::i18n::tf(
            "pkg.open_fail",
            &[("path", &path.display().to_string()), ("err", &e.to_string())],
        )
    })?;
    let header = sonic4_prep::pkg::read_header(&mut f).map_err(String::from)?;
    let title_id = sonic4_prep::catalog::title_id_from_content_id(&header.content_id);
    let spec = find_by_content_id(&header.content_id).or_else(|| find_by_title_id(&title_id));

    let mut det = DetectedGameSource {
        path: path.to_path_buf(),
        title_id,
        content_id: header.content_id.clone(),
        title: spec
            .map(|s| s.display_title.to_string())
            .unwrap_or_else(|| crate::i18n::t("pkg.unknown_title")),
        app_version: "—".to_string(),
        supported_spec: spec,
        missing_files: Vec::new(),
        file_count: header.item_count as usize,
    };

    if let (Some(ks), Some(_)) = (keys, spec) {
        let insp = sonic4_prep::prepare::inspect_pkg_file(&mut f, Some(ks)).map_err(String::from)?;
        det.title = insp.title;
        det.app_version = insp.app_version;
        det.file_count = insp.contents.entries.len();
    }
    Ok(det)
}

pub fn sha256_file(path: &Path) -> Result<String, String> {
    let mut file =
        crate::platform::open_source(path).map_err(|e| {
            crate::i18n::tf(
                "pkg.open_fail",
                &[("path", &path.display().to_string()), ("err", &e.to_string())],
            )
        })?;
    let mut hasher = Sha256::new();
    let mut buf = [0u8; 64 * 1024];
    loop {
        let n = file
            .read(&mut buf)
            .map_err(|e| {
                crate::i18n::tf(
                    "pkg.read_fail",
                    &[("path", &path.display().to_string()), ("err", &e.to_string())],
                )
            })?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    Ok(hex::encode(hasher.finalize()))
}
