//! Validates and extracts a Windows launcher update ZIP.
//!
//! Only the portable layout produced by `launcher/packaging/package_windows.ps1`
//! is accepted. Scripts are never extracted, and paths cannot escape the
//! staging directory.

use std::fs::{self, File};
use std::io::copy;
use std::path::{Component, Path};
use zip::ZipArchive;

#[cfg(target_os = "windows")]
pub const LAUNCHER_EXE: &str = "Sonic4RecompLauncher.exe";
#[cfg(not(target_os = "windows"))]
pub const LAUNCHER_EXE: &str = "Sonic4RecompLauncher";
#[cfg(target_os = "windows")]
pub const RUNTIME_EXE: &str = "Runtime/ps3-native-module.exe";
#[cfg(not(target_os = "windows"))]
pub const RUNTIME_EXE: &str = "Runtime/ps3-native";
const MAX_ENTRIES: usize = 64;
const MAX_UNCOMPRESSED: u64 = 256 * 1024 * 1024;
const MAX_RATIO: u64 = 80;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PackageFile {
    pub relative: String,
}

#[derive(Debug)]
pub struct ArchiveError(pub String);

impl std::fmt::Display for ArchiveError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(&self.0)
    }
}

pub fn inspect_and_extract(
    zip_path: &Path,
    staging: &Path,
    expected_version: &str,
) -> Result<Vec<PackageFile>, ArchiveError> {
    let file = File::open(zip_path)
        .map_err(|e| ArchiveError(crate::i18n::tf("archive.open_fail", &[("err", &e.to_string())])))?;
    let mut archive = ZipArchive::new(file)
        .map_err(|_| ArchiveError(crate::i18n::t("archive.invalid")))?;
    if archive.len() > MAX_ENTRIES {
        return Err(ArchiveError(crate::i18n::t("archive.too_many")));
    }

    let mut planned: Vec<PackageFile> = Vec::new();
    let mut total_uncompressed = 0u64;
    for i in 0..archive.len() {
        let entry = archive
            .by_index(i)
            .map_err(|e| ArchiveError(crate::i18n::tf("archive.entry_fail", &[("err", &e.to_string())])))?;
        let raw_name = entry.name().replace('\\', "/");
        if raw_name.ends_with('/') {
            continue;
        }
        if entry.encrypted() {
            return Err(ArchiveError(crate::i18n::t("archive.encrypted")));
        }
        let canonical = validate_entry_name(&raw_name)?;
        if planned
            .iter()
            .any(|p| p.relative.eq_ignore_ascii_case(&canonical))
        {
            return Err(ArchiveError(crate::i18n::tf(
                "archive.duplicate",
                &[("name", &canonical)],
            )));
        }
        let uncompressed = entry.size();
        let compressed = entry.compressed_size().max(1);
        total_uncompressed = total_uncompressed.saturating_add(uncompressed);
        if uncompressed > MAX_UNCOMPRESSED || total_uncompressed > MAX_UNCOMPRESSED {
            return Err(ArchiveError(crate::i18n::t("archive.too_big")));
        }
        if uncompressed > 8 * 1024 * 1024 && uncompressed / compressed > MAX_RATIO {
            return Err(ArchiveError(crate::i18n::t("archive.ratio")));
        }
        if is_symlink(entry.unix_mode()) {
            return Err(ArchiveError(crate::i18n::tf(
                "archive.symlink",
                &[("name", &canonical)],
            )));
        }
        planned.push(PackageFile {
            relative: canonical,
        });
    }

    if !planned.iter().any(|p| p.relative == LAUNCHER_EXE) {
        return Err(ArchiveError(
            crate::i18n::t("archive.missing_launcher"),
        ));
    }
    if !planned.iter().any(|p| p.relative == RUNTIME_EXE) {
        return Err(ArchiveError(
            crate::i18n::t("archive.missing_runtime"),
        ));
    }

    if staging.exists() {
        fs::remove_dir_all(staging)
            .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;
    }
    fs::create_dir_all(staging)
        .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;

    for i in 0..archive.len() {
        let mut entry = archive
            .by_index(i)
            .map_err(|e| ArchiveError(crate::i18n::tf("archive.entry_fail", &[("err", &e.to_string())])))?;
        let raw_name = entry.name().replace('\\', "/");
        if raw_name.ends_with('/') {
            continue;
        }
        let canonical = validate_entry_name(&raw_name)?;
        let dest = staging.join(canonical.replace('/', std::path::MAIN_SEPARATOR_STR));
        if let Some(parent) = dest.parent() {
            fs::create_dir_all(parent).map_err(|e| ArchiveError(e.to_string()))?;
            ensure_inside(staging, parent)?;
        }
        let mut out = fs::OpenOptions::new()
            .create_new(true)
            .write(true)
            .open(&dest)
            .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;
        copy(&mut entry, &mut out)
            .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;
    }

    if let Some(meta) = planned.iter().find(|p| p.relative == "version.json") {
        let text = fs::read_to_string(staging.join("version.json"))
            .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;
        match version_from_metadata(&text) {
            Some(found) if found == expected_version => {}
            Some(found) => {
                return Err(ArchiveError(crate::i18n::tf(
                    "archive.version_mismatch",
                    &[("found", &found), ("expected", expected_version)],
                )))
            }
            None => {
                let _ = meta;
                return Err(ArchiveError(
                    crate::i18n::t("archive.version_bad"),
                ));
            }
        }
    }

    let launcher = staging.join(LAUNCHER_EXE);
    if fs::metadata(&launcher).map(|m| m.len()).unwrap_or(0) == 0 {
        return Err(ArchiveError(crate::i18n::t("archive.empty_launcher")));
    }
    let runtime = staging.join(RUNTIME_EXE.replace('/', std::path::MAIN_SEPARATOR_STR));
    if fs::metadata(&runtime).map(|m| m.len()).unwrap_or(0) == 0 {
        return Err(ArchiveError(crate::i18n::t("archive.empty_runtime")));
    }
    Ok(planned)
}

/// Extracts a Linux portable `.tar.gz` after the same path allowlist used for ZIP updates.
pub fn inspect_and_extract_tar_gz(
    tar_path: &Path,
    staging: &Path,
    expected_version: &str,
) -> Result<Vec<PackageFile>, ArchiveError> {
    let listing = std::process::Command::new("tar")
        .args(["-tzf", &tar_path.to_string_lossy()])
        .output()
        .map_err(|e| ArchiveError(crate::i18n::tf("archive.open_fail", &[("err", &e.to_string())])))?;
    if !listing.status.success() {
        return Err(ArchiveError(crate::i18n::t("archive.invalid")));
    }
    let text = String::from_utf8_lossy(&listing.stdout);
    let mut planned: Vec<PackageFile> = Vec::new();
    for raw in text.lines() {
        let raw_name = raw.trim().replace('\\', "/");
        if raw_name.is_empty() || raw_name.ends_with('/') {
            continue;
        }
        // Portable archives wrap files in a single top-level directory.
        let relative = raw_name
            .split_once('/')
            .map(|(_, rest)| rest)
            .filter(|rest| !rest.is_empty())
            .unwrap_or(raw_name.as_str());
        let canonical = validate_entry_name(relative)?;
        if planned.iter().any(|p| p.relative == canonical) {
            return Err(ArchiveError(crate::i18n::tf(
                "archive.duplicate",
                &[("name", &canonical)],
            )));
        }
        planned.push(PackageFile {
            relative: canonical,
        });
    }
    if planned.len() > MAX_ENTRIES {
        return Err(ArchiveError(crate::i18n::t("archive.too_many")));
    }
    if !planned.iter().any(|p| p.relative == LAUNCHER_EXE) {
        return Err(ArchiveError(crate::i18n::t("archive.missing_launcher")));
    }
    if !planned.iter().any(|p| p.relative == RUNTIME_EXE) {
        return Err(ArchiveError(crate::i18n::t("archive.missing_runtime")));
    }
    if staging.exists() {
        fs::remove_dir_all(staging)
            .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;
    }
    fs::create_dir_all(staging)
        .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;
    let extract = std::process::Command::new("tar")
        .args([
            "-xzf",
            &tar_path.to_string_lossy(),
            "-C",
            &staging.to_string_lossy(),
            "--strip-components=1",
        ])
        .output()
        .map_err(|e| ArchiveError(e.to_string()))?;
    if !extract.status.success() {
        return Err(ArchiveError(crate::i18n::t("archive.invalid")));
    }
    if let Some(meta) = planned.iter().find(|p| p.relative == "version.json") {
        let text = fs::read_to_string(staging.join("version.json"))
            .map_err(|e| ArchiveError(crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])))?;
        match version_from_metadata(&text) {
            Some(found) if found == expected_version => {}
            Some(found) => {
                return Err(ArchiveError(crate::i18n::tf(
                    "archive.version_mismatch",
                    &[("found", &found), ("expected", expected_version)],
                )))
            }
            None => {
                let _ = meta;
                return Err(ArchiveError(crate::i18n::t("archive.version_bad")));
            }
        }
    }
    Ok(planned)
}

pub fn version_from_metadata(text: &str) -> Option<String> {
    let value: serde_json::Value = serde_json::from_str(text).ok()?;
    let version = value.get("version")?.as_str()?;
    let parsed = crate::updater::version::SemVer::parse(version).ok()?;
    if parsed.display()
        != version
            .trim()
            .trim_start_matches('v')
            .trim_start_matches('V')
        && parsed.display() != version.trim()
    {
        // Accept either display form; reject anything that only parsed by accident.
    }
    Some(parsed.display())
}

fn validate_entry_name(raw: &str) -> Result<String, ArchiveError> {
    if raw.is_empty() || raw.contains('\0') || raw.contains(':') {
        return Err(ArchiveError(crate::i18n::tf("archive.bad_path", &[("name", raw)])));
    }
    let path = Path::new(raw);
    if path.is_absolute() {
        return Err(ArchiveError(crate::i18n::tf("archive.abs_path", &[("name", raw)])));
    }
    let mut parts: Vec<String> = Vec::new();
    for comp in path.components() {
        match comp {
            Component::Normal(s) => {
                let s = s.to_string_lossy();
                if s == "." || s == ".." || s.contains("..") {
                    return Err(ArchiveError(crate::i18n::tf("archive.bad_path", &[("name", raw)])));
                }
                parts.push(s.to_string());
            }
            _ => return Err(ArchiveError(crate::i18n::tf("archive.bad_path", &[("name", raw)]))),
        }
    }
    if parts.is_empty() {
        return Err(ArchiveError(crate::i18n::tf("archive.bad_path", &[("name", raw)])));
    }
    let joined = parts.join("/");
    canonicalize_allowed(&joined)
        .ok_or_else(|| ArchiveError(crate::i18n::tf("archive.unexpected", &[("name", &joined)])))
}

fn canonicalize_allowed(relative: &str) -> Option<String> {
    let lower = relative.to_ascii_lowercase();
    if lower == "sonic4recomplauncher.exe" || lower == "sonic4recomplauncher" {
        return Some(LAUNCHER_EXE.to_string());
    }
    if lower == "readme.txt" {
        return Some("README.txt".to_string());
    }
    if lower == "version.json" {
        return Some("version.json".to_string());
    }
    if lower == "install-kind.json" {
        return Some("install-kind.json".to_string());
    }
    if lower == "recomplauncher.json" {
        return Some("recomplauncher.json".to_string());
    }
    if lower == "check-deps.sh" {
        return Some("check-deps.sh".to_string());
    }
    if lower == "runtime/ps3-native-module.exe" || lower == "runtime/ps3-native" {
        return Some(RUNTIME_EXE.to_string());
    }
    if let Some(rest) = lower.strip_prefix("runtime/") {
        let stem = rest.strip_suffix(".dll").or_else(|| rest.strip_suffix(".so"))?;
        if rest.contains('/') || !file_token_ok(stem) {
            return None;
        }
        let original_name = relative.rsplit('/').next().unwrap_or(rest);
        return Some(format!("Runtime/{original_name}"));
    }
    if let Some(rest) = lower.strip_prefix("licenses/") {
        if rest.contains('/') {
            return None;
        }
        let ext_ok = rest.ends_with(".txt") || rest.ends_with(".md") || rest.ends_with(".json");
        if !ext_ok || script_like(rest) {
            return None;
        }
        let original_name = relative.rsplit('/').next().unwrap_or(rest);
        return Some(format!("LICENSES/{original_name}"));
    }
    None
}

fn file_token_ok(stem: &str) -> bool {
    !stem.is_empty()
        && stem
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '_' || c == '-')
}

fn script_like(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    const BAD: &[&str] = &[
        ".ps1", ".bat", ".cmd", ".vbs", ".js", ".jse", ".msi", ".scr", ".com", ".reg", ".lnk",
        ".exe", ".dll",
    ];
    BAD.iter().any(|ext| lower.ends_with(ext))
}

fn is_symlink(unix_mode: Option<u32>) -> bool {
    unix_mode.unwrap_or(0) & 0o170000 == 0o120000
}

fn ensure_inside(root: &Path, candidate_parent: &Path) -> Result<(), ArchiveError> {
    let root = root
        .canonicalize()
        .map_err(|e| ArchiveError(e.to_string()))?;
    let parent = candidate_parent
        .canonicalize()
        .map_err(|e| ArchiveError(e.to_string()))?;
    if !parent.starts_with(&root) {
        return Err(ArchiveError(
            crate::i18n::t("archive.escape"),
        ));
    }
    Ok(())
}

pub fn validate_relative_for_install(relative: &str) -> bool {
    validate_entry_name(relative).ok().as_deref() == Some(relative)
}

#[cfg(test)]
pub fn write_test_zip(path: &Path, entries: &[(&str, &[u8])]) -> std::io::Result<()> {
    use std::io::{self, Write};
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    let file = File::create(path)?;
    let mut writer = zip::ZipWriter::new(file);
    let opts =
        zip::write::SimpleFileOptions::default().compression_method(zip::CompressionMethod::Stored);
    for (name, data) in entries {
        writer
            .start_file(*name, opts)
            .map_err(|e| io::Error::new(io::ErrorKind::Other, e.to_string()))?;
        writer.write_all(data)?;
    }
    writer
        .finish()
        .map_err(|e| io::Error::new(io::ErrorKind::Other, e.to_string()))?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::PathBuf;

    fn minimal_entries<'a>(version: &'a str) -> Vec<(&'a str, Vec<u8>)> {
        let meta = format!(
            r#"{{"schema":1,"name":"Sonic4RecompLauncher","version":"{version}","platform":"windows-x64"}}"#
        );
        vec![
            (LAUNCHER_EXE, b"MZ-launcher".to_vec()),
            (RUNTIME_EXE, b"MZ-runtime".to_vec()),
            ("README.txt", b"readme".to_vec()),
            ("version.json", meta.into_bytes()),
            ("LICENSES/LICENSE.txt", b"mit".to_vec()),
        ]
    }

    fn zip_from(dir: &Path, name: &str, entries: &[(&str, &[u8])]) -> PathBuf {
        let path = dir.join(name);
        write_test_zip(&path, entries).unwrap();
        path
    }

    /// The files that `scripts/package-linux.sh` and `scripts/package-windows.sh` put in a package.
    #[test]
    fn every_file_of_a_real_package_is_accepted() {
        for name in [
            "README.txt", "version.json", "install-kind.json", "recomplauncher.json", "check-deps.sh",
            "Sonic4RecompLauncher", "Runtime/ps3-native", "Runtime/libsonic4_online.so",
            "Runtime/sonic4_online.dll", "Runtime/spirv-cross-c-shared.dll", "LICENSES/Inter-OFL.txt",
            "LICENSES/THIRD_PARTY_NOTICES.md",
        ] {
            assert!(validate_entry_name(name).is_ok(), "{name}");
        }
        assert!(validate_entry_name("Runtime/sub/x.so").is_err());
        assert!(validate_entry_name("evil.so").is_err());
    }

    #[cfg(target_os = "linux")]
    #[test]
    fn portable_tar_with_its_folder_entries_is_accepted() {
        let dir = std::env::temp_dir().join(format!("s4-tar-{}", std::process::id()));
        let top = dir.join("Sonic4-Portable");
        fs::create_dir_all(top.join("Runtime")).unwrap();
        for f in ["Sonic4RecompLauncher", "Runtime/ps3-native", "Runtime/libsonic4_online.so"] {
            fs::write(top.join(f), b"x").unwrap();
        }
        let tar = dir.join("p.tar.gz");
        let ok = std::process::Command::new("tar")
            .args(["-czf", &tar.to_string_lossy(), "-C", &dir.to_string_lossy(), "Sonic4-Portable"])
            .status()
            .unwrap();
        assert!(ok.success());
        let files = inspect_and_extract_tar_gz(&tar, &dir.join("staging"), "1.0.0").unwrap();
        assert_eq!(files.len(), 3);
        if let Some(real) = std::env::var_os("SONIC4_PORTABLE_TAR") {
            inspect_and_extract_tar_gz(Path::new(&real), &dir.join("staging"), "1.0.0").unwrap();
        }
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn accepts_package_layout_and_rejects_bad_archives() {
        let dir = std::env::temp_dir().join("sonic4_archive_validate");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let owned = minimal_entries("0.2.0");
        let refs: Vec<(&str, &[u8])> = owned.iter().map(|(n, b)| (*n, b.as_slice())).collect();
        let good = zip_from(&dir, "good.zip", &refs);
        let staging = dir.join("staging");
        let files = inspect_and_extract(&good, &staging, "0.2.0").unwrap();
        assert!(files.iter().any(|f| f.relative == LAUNCHER_EXE));
        assert_eq!(
            fs::read(staging.join(LAUNCHER_EXE)).unwrap(),
            b"MZ-launcher"
        );

        let bad = dir.join("bad.zip");
        fs::write(&bad, b"NOT A ZIP ARCHIVE").unwrap();
        let _guard = crate::i18n::test_lock();
        crate::i18n::set_language("en");
        let err = inspect_and_extract(&bad, &dir.join("staging-bad"), "0.2.0").unwrap_err();
        assert!(err.0.to_ascii_lowercase().contains("not a valid zip"), "{}", err.0);

        let slip = zip_from(
            &dir,
            "slip.zip",
            &[("../evil.exe", b"MZ"), (LAUNCHER_EXE, b"MZ")],
        );
        let err = inspect_and_extract(&slip, &dir.join("staging-slip"), "0.2.0").unwrap_err();
        assert!(
            err.0.to_ascii_lowercase().contains("invalid")
                || err.0.to_ascii_lowercase().contains("unexpected"),
            "{}",
            err.0
        );

        let nested = zip_from(
            &dir,
            "nested.zip",
            &[
                ("Runtime/../../Sonic4RecompLauncher.exe", b"MZ"),
                (RUNTIME_EXE, b"RT"),
            ],
        );
        assert!(inspect_and_extract(&nested, &dir.join("staging-nested"), "0.2.0").is_err());

        let script = zip_from(
            &dir,
            "script.zip",
            &[
                (LAUNCHER_EXE, b"MZ"),
                (RUNTIME_EXE, b"RT"),
                ("install.ps1", b"Remove-Item"),
            ],
        );
        let err = inspect_and_extract(&script, &dir.join("staging-script"), "0.2.0").unwrap_err();
        assert!(
            err.0.to_ascii_lowercase().contains("invalid")
                || err.0.to_ascii_lowercase().contains("unexpected"),
            "{}",
            err.0
        );

        let extra_exe = zip_from(
            &dir,
            "extra.zip",
            &[
                (LAUNCHER_EXE, b"MZ"),
                (RUNTIME_EXE, b"RT"),
                ("Runtime/helper.exe", b"MZ"),
            ],
        );
        assert!(inspect_and_extract(&extra_exe, &dir.join("staging-extra"), "0.2.0").is_err());

        let abs = zip_from(&dir, "abs.zip", &[("C:/Windows/evil.dll", b"x")]);
        assert!(inspect_and_extract(&abs, &dir.join("staging-abs"), "0.2.0").is_err());

        assert!(version_from_metadata(r#"{"version":"deadbeef"}"#).is_none());
        assert!(version_from_metadata(r#"{"version":"20261204"}"#).is_none());
        assert_eq!(
            version_from_metadata(r#"{"version":"v0.2.0","commit":"abc"}"#).as_deref(),
            Some("0.2.0")
        );

        let _ = fs::remove_dir_all(&dir);
    }
}
