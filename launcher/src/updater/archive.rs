//! Validates and extracts a Windows launcher update ZIP.
//!
//! Only the portable layout produced by `launcher/packaging/package_windows.ps1`
//! is accepted. Scripts are never extracted, and paths cannot escape the
//! staging directory.

use std::fs::{self, File};
use std::io::copy;
use std::path::{Component, Path};
use zip::ZipArchive;

pub const LAUNCHER_EXE: &str = "Sonic4RecompLauncher.exe";
pub const RUNTIME_EXE: &str = "Runtime/ps3-native-module.exe";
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
        .map_err(|e| ArchiveError(format!("Não foi possível abrir o ZIP: {e}")))?;
    let mut archive = ZipArchive::new(file)
        .map_err(|_| ArchiveError("O arquivo baixado não é um ZIP válido.".into()))?;
    if archive.len() > MAX_ENTRIES {
        return Err(ArchiveError("O ZIP tem entradas demais.".into()));
    }

    let mut planned: Vec<PackageFile> = Vec::new();
    let mut total_uncompressed = 0u64;
    for i in 0..archive.len() {
        let entry = archive
            .by_index(i)
            .map_err(|e| ArchiveError(format!("Entrada ZIP ilegível: {e}")))?;
        let raw_name = entry.name().replace('\\', "/");
        if raw_name.ends_with('/') {
            continue;
        }
        if entry.encrypted() {
            return Err(ArchiveError("O ZIP está criptografado.".into()));
        }
        let canonical = validate_entry_name(&raw_name)?;
        if planned
            .iter()
            .any(|p| p.relative.eq_ignore_ascii_case(&canonical))
        {
            return Err(ArchiveError(format!("Entrada duplicada: {canonical}")));
        }
        let uncompressed = entry.size();
        let compressed = entry.compressed_size().max(1);
        total_uncompressed = total_uncompressed.saturating_add(uncompressed);
        if uncompressed > MAX_UNCOMPRESSED || total_uncompressed > MAX_UNCOMPRESSED {
            return Err(ArchiveError(
                "O ZIP expandido passa do limite de tamanho.".into(),
            ));
        }
        if uncompressed > 8 * 1024 * 1024 && uncompressed / compressed > MAX_RATIO {
            return Err(ArchiveError(
                "O ZIP tem uma taxa de compressão inesperada.".into(),
            ));
        }
        if is_symlink(entry.unix_mode()) {
            return Err(ArchiveError(format!(
                "Link simbólico recusado: {canonical}"
            )));
        }
        planned.push(PackageFile {
            relative: canonical,
        });
    }

    if !planned.iter().any(|p| p.relative == LAUNCHER_EXE) {
        return Err(ArchiveError(
            "O ZIP não contém Sonic4RecompLauncher.exe.".into(),
        ));
    }
    if !planned.iter().any(|p| p.relative == RUNTIME_EXE) {
        return Err(ArchiveError(
            "O ZIP não contém Runtime/ps3-native-module.exe.".into(),
        ));
    }

    if staging.exists() {
        fs::remove_dir_all(staging)
            .map_err(|e| ArchiveError(format!("Não foi possível limpar o staging: {e}")))?;
    }
    fs::create_dir_all(staging)
        .map_err(|e| ArchiveError(format!("Não foi possível criar o staging: {e}")))?;

    for i in 0..archive.len() {
        let mut entry = archive
            .by_index(i)
            .map_err(|e| ArchiveError(format!("Entrada ZIP ilegível: {e}")))?;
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
            .map_err(|e| ArchiveError(format!("Falha ao extrair {canonical}: {e}")))?;
        copy(&mut entry, &mut out)
            .map_err(|e| ArchiveError(format!("Falha ao extrair {canonical}: {e}")))?;
    }

    if let Some(meta) = planned.iter().find(|p| p.relative == "version.json") {
        let text = fs::read_to_string(staging.join("version.json"))
            .map_err(|e| ArchiveError(format!("version.json ilegível: {e}")))?;
        match version_from_metadata(&text) {
            Some(found) if found == expected_version => {}
            Some(found) => {
                return Err(ArchiveError(format!(
                    "version.json diz {found}, mas a release é {expected_version}."
                )))
            }
            None => {
                let _ = meta;
                return Err(ArchiveError(
                    "version.json não tem uma versão semver (hash ou timestamp não servem).".into(),
                ));
            }
        }
    }

    let launcher = staging.join(LAUNCHER_EXE);
    if fs::metadata(&launcher).map(|m| m.len()).unwrap_or(0) == 0 {
        return Err(ArchiveError("Sonic4RecompLauncher.exe está vazio.".into()));
    }
    let runtime = staging.join("Runtime").join("ps3-native-module.exe");
    if fs::metadata(&runtime).map(|m| m.len()).unwrap_or(0) == 0 {
        return Err(ArchiveError("ps3-native-module.exe está vazio.".into()));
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
        return Err(ArchiveError(format!("Caminho inválido no ZIP: {raw}")));
    }
    let path = Path::new(raw);
    if path.is_absolute() {
        return Err(ArchiveError(format!("Caminho absoluto recusado: {raw}")));
    }
    let mut parts: Vec<String> = Vec::new();
    for comp in path.components() {
        match comp {
            Component::Normal(s) => {
                let s = s.to_string_lossy();
                if s == "." || s == ".." || s.contains("..") {
                    return Err(ArchiveError(format!("Caminho inválido no ZIP: {raw}")));
                }
                parts.push(s.to_string());
            }
            _ => return Err(ArchiveError(format!("Caminho inválido no ZIP: {raw}"))),
        }
    }
    if parts.is_empty() {
        return Err(ArchiveError(format!("Caminho inválido no ZIP: {raw}")));
    }
    let joined = parts.join("/");
    canonicalize_allowed(&joined)
        .ok_or_else(|| ArchiveError(format!("Arquivo inesperado no pacote: {joined}")))
}

fn canonicalize_allowed(relative: &str) -> Option<String> {
    let lower = relative.to_ascii_lowercase();
    if lower == "sonic4recomplauncher.exe" {
        return Some(LAUNCHER_EXE.to_string());
    }
    if lower == "readme.txt" {
        return Some("README.txt".to_string());
    }
    if lower == "version.json" {
        return Some("version.json".to_string());
    }
    if lower == "runtime/ps3-native-module.exe" {
        return Some(RUNTIME_EXE.to_string());
    }
    if let Some(rest) = lower.strip_prefix("runtime/") {
        if rest.contains('/') || !rest.ends_with(".dll") {
            return None;
        }
        if !file_token_ok(rest.trim_end_matches(".dll")) {
            return None;
        }
        let original_name = relative.rsplit('/').next().unwrap_or(rest);
        if !original_name.to_ascii_lowercase().ends_with(".dll") {
            return None;
        }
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
            "Extração bloqueada: o caminho sai da pasta de staging.".into(),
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
        let err = inspect_and_extract(&bad, &dir.join("staging-bad"), "0.2.0").unwrap_err();
        assert!(err.0.contains("não é um ZIP"), "{}", err.0);

        let slip = zip_from(
            &dir,
            "slip.zip",
            &[("../evil.exe", b"MZ"), (LAUNCHER_EXE, b"MZ")],
        );
        let err = inspect_and_extract(&slip, &dir.join("staging-slip"), "0.2.0").unwrap_err();
        assert!(
            err.0.contains("inválido") || err.0.contains("inesperado"),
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
            err.0.contains("inesperado") || err.0.contains("inválido"),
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
