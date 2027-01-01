//! Finds the PKG and RAP inside a user ZIP (nested folders allowed) and extracts only those two files.

use crate::catalog::{self, TitleSpec};
use crate::error::{ErrorKind, PrepError, PrepResult};
use crate::rap;
use crate::util::safe_relative_path;
use std::collections::HashSet;
use std::fs::File;
use std::io::{Read, Seek, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use zip::ZipArchive;

pub const MAX_ZIP_ENTRIES: usize = 4096;
pub const MAX_EXTRACTED_BYTES: u64 = 4 * 1024 * 1024 * 1024;
pub const MAX_RATIO: u64 = 100;

#[derive(Debug, Clone)]
pub struct ZipPick {
    pub index: usize,
    pub path: String,
    pub file_name: String,
    pub size: u64,
}

#[derive(Debug, Clone)]
pub struct ZipInspection {
    pub pkg: ZipPick,
    /// None in a trial edition, whose package needs no licence.
    pub rap: Option<ZipPick>,
    pub content_id: String,
    pub spec: &'static TitleSpec,
    pub entry_count: usize,
}

fn zerr(msg: impl Into<String>) -> PrepError {
    PrepError::new(ErrorKind::InvalidZip, msg)
}

fn file_name(p: &str) -> String {
    p.rsplit('/').next().unwrap_or(p).to_string()
}

pub fn inspect<R: Read + Seek>(reader: R) -> PrepResult<ZipInspection> {
    let mut ar = ZipArchive::new(reader).map_err(|e| zerr(format!("not a valid ZIP archive: {e}")))?;
    let n = ar.len();
    if n == 0 {
        return Err(zerr("the ZIP archive is empty"));
    }
    if n > MAX_ZIP_ENTRIES {
        return Err(zerr(format!("the ZIP archive has {n} entries (limit {MAX_ZIP_ENTRIES})")));
    }
    let mut seen = HashSet::new();
    let mut pkgs = Vec::new();
    let mut raps = Vec::new();
    let mut total = 0u64;
    for i in 0..n {
        let e = ar.by_index(i).map_err(|e| zerr(format!("damaged ZIP entry #{i}: {e}")))?;
        let path = safe_relative_path(e.name())?;
        if let Some(mode) = e.unix_mode() {
            if mode & 0o170000 == 0o120000 {
                return Err(PrepError::new(ErrorKind::UnsafePath, format!("symbolic link in ZIP: '{path}'")));
            }
        }
        if e.is_dir() {
            continue;
        }
        if !seen.insert(path.to_ascii_lowercase()) {
            return Err(zerr(format!("duplicate file in ZIP: '{path}'")));
        }
        let (size, comp) = (e.size(), e.compressed_size());
        if size > 16 * 1024 * 1024 && comp > 0 && size / comp > MAX_RATIO {
            return Err(zerr(format!("suspicious compression ratio in '{path}'")));
        }
        total = total.saturating_add(size);
        if total > MAX_EXTRACTED_BYTES {
            return Err(zerr("the ZIP contents are larger than 4 GiB"));
        }
        let lower = path.to_ascii_lowercase();
        let pick = ZipPick { index: i, file_name: file_name(&path), path, size };
        if lower.ends_with(".pkg") {
            pkgs.push(pick);
        } else if lower.ends_with(".rap") {
            raps.push(pick);
        }
    }
    if pkgs.is_empty() {
        return Err(zerr("no .pkg file was found in the ZIP"));
    }

    let mut supported = Vec::new();
    let mut seen_ids = Vec::new();
    for p in pkgs {
        let mut e = ar.by_index(p.index).map_err(|e| zerr(e.to_string()))?;
        let mut h = [0u8; 0x80];
        if e.read_exact(&mut h).is_err() || &h[0..4] != b"\x7fPKG" {
            continue;
        }
        let cid_raw = &h[0x30..0x54];
        let end = cid_raw.iter().position(|&b| b == 0).unwrap_or(cid_raw.len());
        let cid = String::from_utf8_lossy(&cid_raw[..end]).trim().to_string();
        match catalog::find_by_content_id(&cid) {
            Some(spec) => supported.push((p, cid, spec)),
            None => seen_ids.push(cid),
        }
    }
    let (pkg, content_id, spec) = match supported.len() {
        0 if seen_ids.is_empty() => return Err(zerr("the .pkg files in the ZIP are not PS3 packages")),
        0 => {
            return Err(PrepError::new(
                ErrorKind::UnsupportedGame,
                seen_ids.iter().map(|id| catalog::unsupported_message(id)).collect::<Vec<_>>().join("; "),
            ))
        }
        1 => supported.remove(0),
        _ => return Err(zerr("the ZIP has more than one supported .pkg; keep only one")),
    };

    if spec.is_trial() {
        return Ok(ZipInspection { pkg, rap: None, content_id, spec, entry_count: n });
    }
    if raps.is_empty() {
        return Err(PrepError::new(
            ErrorKind::InvalidRap,
            format!("no .rap license was found in the ZIP (expected {})", spec.expected_rap_filename),
        ));
    }
    let mut matching: Vec<ZipPick> =
        raps.iter().filter(|r| r.size == 16 && rap::name_matches(&r.file_name, spec.content_id, spec.title_id)).cloned().collect();
    if matching.is_empty() {
        let sized: Vec<ZipPick> = raps.iter().filter(|r| r.size == 16).cloned().collect();
        if sized.len() == 1 {
            matching = sized;
        }
    }
    let rap = match matching.len() {
        0 => {
            return Err(PrepError::new(
                ErrorKind::RapMismatch,
                format!("no .rap in the ZIP matches {}", spec.content_id),
            ))
        }
        1 => matching.remove(0),
        _ => return Err(zerr("the ZIP has more than one matching .rap; keep only one")),
    };
    Ok(ZipInspection { pkg, rap: Some(rap), content_id, spec, entry_count: n })
}

/// Extracts the chosen PKG (streamed to `pkg_out`) and returns the RAP bytes.
pub fn extract<R, F>(
    reader: R,
    insp: &ZipInspection,
    pkg_out: &Path,
    cancel: &AtomicBool,
    mut progress: F,
) -> PrepResult<(PathBuf, Option<[u8; 16]>)>
where
    R: Read + Seek,
    F: FnMut(u64, u64),
{
    let mut ar = ZipArchive::new(crate::util::in_blocks(reader)).map_err(|e| zerr(e.to_string()))?;
    let mut rap_bytes = None;
    if let Some(rap) = &insp.rap {
        let mut e = ar.by_index(rap.index).map_err(|e| zerr(e.to_string()))?;
        let mut buf = Vec::new();
        (&mut e).take(64).read_to_end(&mut buf).map_err(|e| PrepError::io("read .rap", e))?;
        rap_bytes = Some(rap::validate_structure(&buf)?);
    }
    let mut e = ar.by_index(insp.pkg.index).map_err(|e| zerr(e.to_string()))?;
    let mut out = File::create(pkg_out).map_err(|e| PrepError::io("create temporary PKG", e))?;
    let mut buf = Vec::new();
    let mut written = 0u64;
    loop {
        if cancel.load(Ordering::Relaxed) {
            return Err(PrepError::new(ErrorKind::Cancelled, "import cancelled"));
        }
        let n = crate::util::next_block(&mut e, &mut buf).map_err(|e| PrepError::io("decompress PKG", e))?;
        if n == 0 {
            break;
        }
        written += n as u64;
        if written > insp.pkg.size.saturating_add(1024) {
            return Err(zerr("the PKG stream is larger than its declared size"));
        }
        out.write_all(&buf).map_err(|e| PrepError::io("write temporary PKG", e))?;
        progress(written, insp.pkg.size);
    }
    out.flush().map_err(|e| PrepError::io("write temporary PKG", e))?;
    Ok((pkg_out.to_path_buf(), rap_bytes))
}
