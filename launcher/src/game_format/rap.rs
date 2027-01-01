use crate::catalog::SupportedTitleSpec;
use std::path::{Path, PathBuf};

/// Validated metadata about a user-supplied `.RAP` license file.
/// Intentionally NEVER stores or logs raw RAP bytes in diagnostics or UI strings.
#[derive(Debug, Clone)]
pub struct RapValidation {
    #[allow(dead_code)]
    pub path: PathBuf,
    pub filename: String,
    pub size_bytes: u64,
    pub is_valid_structure: bool,
    pub matches_content_id: bool,
    pub summary: String,
    pub warning: Option<String>,
}

/// A license is 16 bytes; anything longer is rejected by the size check below.
pub fn read_source(path: &Path) -> std::io::Result<Vec<u8>> {
    use std::io::Read;
    let mut bytes = Vec::new();
    crate::platform::open_source(path)?.take(4096).read_to_end(&mut bytes)?;
    Ok(bytes)
}

/// Validates a `.RAP` license file locally without exposing its raw bytes.
pub fn validate_rap(path: &Path, spec: &SupportedTitleSpec) -> Result<RapValidation, String> {
    let expected_content_id = spec.licensed_content_id();
    if !crate::platform::source_is_file(path) {
        return Err(crate::i18n::t("rap.missing"));
    }

    let filename = path
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("unknown.rap")
        .to_string();

    let ext_ok = path
        .extension()
        .and_then(|e| e.to_str())
        .map(|e| e.eq_ignore_ascii_case("rap"))
        .unwrap_or(false);

    if !ext_ok {
        return Err(crate::i18n::tf("rap.bad_ext", &[("name", &filename)]));
    }

    let bytes = read_source(path)
        .map_err(|e| crate::i18n::tf("rap.read_fail", &[("err", &e.to_string())]))?;
    let size_bytes = bytes.len() as u64;

    if size_bytes != 16 {
        return Err(crate::i18n::tf("rap.bad_size", &[("n", &size_bytes.to_string())]));
    }

    let all_zero = bytes.iter().all(|&b| b == 0);
    let all_ff = bytes.iter().all(|&b| b == 0xFF);
    if all_zero || all_ff {
        return Err(crate::i18n::t("rap.empty"));
    }

    let stem = path.file_stem().and_then(|s| s.to_str()).unwrap_or("");
    let matches_exact = stem.eq_ignore_ascii_case(expected_content_id);
    let matches_tid = stem.to_ascii_uppercase().contains(spec.title_id);

    let matches_content_id = matches_exact || matches_tid;
    let warning = if !matches_content_id {
        Some(crate::i18n::tf(
            "rap.name_mismatch",
            &[("name", &filename), ("id", expected_content_id)],
        ))
    } else {
        None
    };

    let summary = if matches_exact {
        crate::i18n::tf("rap.ok_exact", &[("id", expected_content_id)])
    } else if matches_tid {
        crate::i18n::tf("rap.ok_tid", &[("tid", spec.title_id)])
    } else {
        crate::i18n::t("rap.struct_only")
    };

    Ok(RapValidation {
        path: path.to_path_buf(),
        filename,
        size_bytes,
        is_valid_structure: true,
        matches_content_id,
        summary,
        warning,
    })
}
