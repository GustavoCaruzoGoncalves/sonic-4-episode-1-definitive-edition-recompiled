use crate::catalog::{find_by_package, supported_editions, SupportedTitleSpec};
use sonic4_prep::util::{in_blocks, next_block};
use std::collections::HashSet;
use std::fs::{self, File};
use std::io::{Read, Write};
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use zip::ZipArchive;

/// Maximum allowed `.zip` archive size on disk (2 GiB).
pub const MAX_ZIP_FILE_BYTES: u64 = 2 * 1024 * 1024 * 1024;
/// Maximum allowed extracted payload size (2 GiB).
pub const MAX_EXTRACTED_BYTES: u64 = 2 * 1024 * 1024 * 1024;
/// Maximum number of entries in an archive.
pub const MAX_ZIP_ENTRIES: usize = 4096;
/// Maximum compression ratio for large entries (>16 MiB) to defend against zip bombs.
pub const MAX_COMPRESSION_RATIO: u64 = 100;

#[derive(Debug, Clone)]
pub struct ZipCandidateFile {
    pub archive_index: usize,
    pub archive_path: String,
    pub filename: String,
    pub size: u64,
}

#[derive(Debug, Clone)]
pub struct ZipPkgSummary {
    pub candidate: ZipCandidateFile,
    pub content_id: String,
    pub title_id: String,
    pub is_retail_ps3: bool,
    pub supported_spec: Option<&'static SupportedTitleSpec>,
}

impl ZipPkgSummary {
    /// Not the game: the package that unlocks an installed trial edition.
    pub fn is_unlock(&self) -> bool {
        self.supported_spec.is_some_and(|s| s.is_unlock_package(&self.content_id))
    }
}

#[derive(Debug, Clone)]
pub struct ZipRapSummary {
    pub candidate: ZipCandidateFile,
    pub is_valid_structure: bool,
    pub matches_content_id: bool,
    pub status_note: String,
}

#[derive(Debug, Clone)]
pub struct ZipInspectionResult {
    pub zip_path: PathBuf,
    pub zip_size_bytes: u64,
    pub entry_count: usize,
    pub pkg: ZipPkgSummary,
    /// The package that unlocks `pkg`, when the ZIP has both.
    pub unlock: Option<ZipPkgSummary>,
    /// None for a trial edition alone: it opens without a licence.
    pub rap: Option<ZipRapSummary>,
    pub total_required_extract_bytes: u64,
    pub extra_files_count: usize,
}

impl ZipInspectionResult {
    pub fn is_ready_to_import(&self) -> bool {
        self.pkg.supported_spec.is_some()
            && self.pkg.is_retail_ps3
            && self.rap.as_ref().is_none_or(|r| r.is_valid_structure)
    }
}

/// Validates an archive entry path against ZIP Slip, absolute paths, drive prefixes, and NUL bytes.
pub fn validate_zip_entry_path(raw_name: &str) -> Result<String, String> {
    if raw_name.is_empty() {
        return Err(crate::i18n::t("zip.empty_entry"));
    }
    if raw_name.contains('\0') {
        return Err(crate::i18n::t("zip.nul_name"));
    }
    let normalized = raw_name.replace('\\', "/");
    if normalized.starts_with('/') || normalized.starts_with("//") {
        return Err(crate::i18n::tf("zip.abs_path", &[("name", raw_name)]));
    }
    // Reject Windows drive letters like "C:/..."
    let bytes = normalized.as_bytes();
    if bytes.len() >= 2 && bytes[0].is_ascii_alphabetic() && bytes[1] == b':' {
        return Err(crate::i18n::tf("zip.drive_path", &[("name", raw_name)]));
    }

    for comp in Path::new(&normalized).components() {
        match comp {
            Component::ParentDir | Component::RootDir | Component::Prefix(_) => {
                return Err(crate::i18n::tf("zip.slip", &[("name", raw_name)]));
            }
            Component::Normal(_) | Component::CurDir => {}
        }
    }
    Ok(normalized)
}

/// Inspects a user-selected `.zip` archive safely without extracting large files to disk.
pub fn inspect_game_zip(zip_path: &Path) -> Result<ZipInspectionResult, String> {
    if !crate::platform::source_is_file(zip_path) {
        return Err(crate::i18n::t("zip.missing"));
    }
    let zip_size_bytes = crate::platform::source_size(zip_path).unwrap_or(0);
    if zip_size_bytes == 0 {
        return Err(crate::i18n::t("zip.empty"));
    }
    if zip_size_bytes > MAX_ZIP_FILE_BYTES {
        return Err(crate::i18n::tf(
            "zip.too_big",
            &[("n", &(MAX_ZIP_FILE_BYTES / (1024 * 1024 * 1024)).to_string())],
        ));
    }

    let file =
        crate::platform::open_source(zip_path).map_err(|e| crate::i18n::tf("zip.open_fail", &[("err", &e.to_string())]))?;
    let mut archive =
        ZipArchive::new(file).map_err(|e| crate::i18n::tf("zip.invalid", &[("err", &e.to_string())]))?;

    let entry_count = archive.len();
    if entry_count == 0 {
        return Err(crate::i18n::t("zip.no_files"));
    }
    if entry_count > MAX_ZIP_ENTRIES {
        return Err(crate::i18n::tf(
            "zip.too_many",
            &[
                ("n", &entry_count.to_string()),
                ("max", &MAX_ZIP_ENTRIES.to_string()),
            ],
        ));
    }

    let mut seen_paths_lower: HashSet<String> = HashSet::new();
    let mut pkg_candidates: Vec<ZipCandidateFile> = Vec::new();
    let mut rap_candidates: Vec<ZipCandidateFile> = Vec::new();
    let mut total_uncompressed: u64 = 0;
    let mut file_entries = 0usize;

    for i in 0..entry_count {
        let entry = archive.by_index(i).map_err(|e| {
            crate::i18n::tf(
                "zip.entry_fail",
                &[("n", &i.to_string()), ("err", &e.to_string())],
            )
        })?;

        let raw_name = entry.name().to_string();
        let safe_path = validate_zip_entry_path(&raw_name)?;

        // Reject Unix symlinks inside ZIP
        if let Some(mode) = entry.unix_mode() {
            if (mode & 0o170000) == 0o120000 {
                return Err(crate::i18n::tf("zip.symlink", &[("name", &raw_name)]));
            }
        }

        if entry.is_dir() {
            continue;
        }

        let lower_key = safe_path.to_ascii_lowercase();
        if !seen_paths_lower.insert(lower_key) {
            return Err(crate::i18n::tf("zip.duplicate", &[("name", &safe_path)]));
        }

        let uncomp = entry.size();
        let comp = entry.compressed_size();

        // Zip-bomb safeguards
        if uncomp > 16 * 1024 * 1024 && comp > 0 && (uncomp / comp) > MAX_COMPRESSION_RATIO {
            return Err(crate::i18n::tf("zip.bomb", &[("name", &safe_path)]));
        }
        total_uncompressed = total_uncompressed
            .checked_add(uncomp)
            .ok_or_else(|| crate::i18n::t("zip.uncomp_limit"))?;
        if total_uncompressed > MAX_EXTRACTED_BYTES {
            return Err(crate::i18n::tf(
                "zip.uncomp_big",
                &[("n", &(MAX_EXTRACTED_BYTES / (1024 * 1024 * 1024)).to_string())],
            ));
        }

        file_entries += 1;
        let filename = Path::new(&safe_path)
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or(&safe_path)
            .to_string();
        let ext = Path::new(&filename)
            .extension()
            .and_then(|e| e.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();

        let cand = ZipCandidateFile {
            archive_index: i,
            archive_path: safe_path,
            filename,
            size: uncomp,
        };
        if ext == "pkg" {
            pkg_candidates.push(cand);
        } else if ext == "rap" {
            rap_candidates.push(cand);
        }
    }

    if pkg_candidates.is_empty() {
        return Err(crate::i18n::tf("zip.no_pkg", &[("editions", &supported_editions())]));
    }

    // Inspect each PKG candidate header (first 0x80 bytes only — fast, no disk extraction)
    let mut pkg_summaries: Vec<ZipPkgSummary> = Vec::new();
    for cand in pkg_candidates {
        let mut entry = archive
            .by_index(cand.archive_index)
            .map_err(|e| {
                crate::i18n::tf(
                    "zip.read_fail",
                    &[("name", &cand.archive_path), ("err", &e.to_string())],
                )
            })?;
        let mut hdr = [0u8; 0x80];
        entry
            .read_exact(&mut hdr)
            .map_err(|e| {
                crate::i18n::tf(
                    "zip.read_fail",
                    &[("name", &cand.filename), ("err", &e.to_string())],
                )
            })?;

        if &hdr[0..4] != b"\x7fPKG" {
            return Err(crate::i18n::tf("zip.pkg_sig", &[("name", &cand.filename)]));
        }

        let pkg_rev = u16::from_be_bytes([hdr[0x04], hdr[0x05]]);
        let pkg_type = u16::from_be_bytes([hdr[0x06], hdr[0x07]]);
        let is_retail_ps3 = (pkg_rev & 0x8000) != 0 && pkg_type == 0x0001;

        let cid_raw = &hdr[0x30..0x54];
        let cid_end = cid_raw
            .iter()
            .position(|&b| b == 0)
            .unwrap_or(cid_raw.len());
        let content_id = String::from_utf8_lossy(&cid_raw[..cid_end])
            .trim()
            .to_string();
        let title_id = extract_title_id_from_cid(&content_id);
        let supported_spec = find_by_package(&content_id);

        pkg_summaries.push(ZipPkgSummary {
            candidate: cand,
            content_id,
            title_id,
            is_retail_ps3,
            supported_spec,
        });
    }

    // A trial edition and the package that unlocks it can come together.
    let mut unlock = None;
    if pkg_summaries.len() > 1 {
        if let Some(at) = pkg_summaries.iter().position(|p| {
            p.is_retail_ps3
                && p.is_unlock()
                && pkg_summaries.iter().any(|g| g.title_id == p.title_id && g.supported_spec.is_some() && !g.is_unlock())
        }) {
            unlock = Some(pkg_summaries.remove(at));
        }
    }

    // Resolve PKG selection (never pick arbitrarily if ambiguous)
    let selected_pkg = if pkg_summaries.len() == 1 {
        let only = pkg_summaries.remove(0);
        if only.supported_spec.is_none() {
            return Err(crate::i18n::tf(
                "zip.unsupported",
                &[("tid", &only.title_id), ("cid", &only.content_id), ("editions", &supported_editions())],
            ));
        }
        if !only.is_retail_ps3 {
            return Err(crate::i18n::tf(
                "zip.not_retail",
                &[("name", &only.candidate.filename)],
            ));
        }
        only
    } else {
        let mut supported: Vec<ZipPkgSummary> = pkg_summaries
            .into_iter()
            .filter(|p| p.supported_spec.is_some() && p.is_retail_ps3)
            .collect();
        if supported.is_empty() {
            return Err(crate::i18n::tf("zip.multi_pkg_none", &[("editions", &supported_editions())]));
        }
        if supported.len() > 1 {
            let names: Vec<String> = supported
                .iter()
                .map(|p| p.candidate.archive_path.clone())
                .collect();
            return Err(crate::i18n::tf("zip.multi_pkg", &[("names", &names.join(", "))]));
        }
        supported.remove(0)
    };

    let trial = selected_pkg.supported_spec.is_some_and(SupportedTitleSpec::is_trial);
    if trial && unlock.is_none() && !selected_pkg.is_unlock() {
        return Ok(ZipInspectionResult {
            zip_path: zip_path.to_path_buf(),
            zip_size_bytes,
            entry_count,
            total_required_extract_bytes: selected_pkg.candidate.size,
            extra_files_count: file_entries.saturating_sub(1),
            pkg: selected_pkg,
            unlock: None,
            rap: None,
        });
    }
    if rap_candidates.is_empty() {
        return Err(crate::i18n::tf(
            "zip.no_rap",
            &[
                ("name", &selected_pkg.candidate.filename),
                ("tid", &selected_pkg.title_id),
                (
                    "rap",
                    selected_pkg
                        .supported_spec
                        .map(|s| s.expected_rap_filename)
                        .unwrap_or(".rap"),
                ),
            ],
        ));
    }

    let expected_cid = selected_pkg
        .supported_spec
        .map(|s| s.licensed_content_id())
        .unwrap_or(&selected_pkg.content_id);

    // Inspect each RAP candidate in memory (NEVER log or store raw bytes)
    let mut rap_summaries: Vec<ZipRapSummary> = Vec::new();
    for cand in rap_candidates {
        let entry = archive
            .by_index(cand.archive_index)
            .map_err(|e| {
                crate::i18n::tf(
                    "zip.read_fail",
                    &[("name", &cand.archive_path), ("err", &e.to_string())],
                )
            })?;

        let mut buf = Vec::new();
        // Cap read at 64 bytes so we never allocate blindly on a bogus .rap
        entry
            .take(64)
            .read_to_end(&mut buf)
            .map_err(|e| {
                crate::i18n::tf(
                    "zip.read_fail",
                    &[("name", &cand.filename), ("err", &e.to_string())],
                )
            })?;

        let is_len_ok = cand.size == 16 && buf.len() == 16;
        let non_trivial = !buf.iter().all(|&b| b == 0) && !buf.iter().all(|&b| b == 0xFF);
        let is_valid_structure = is_len_ok && non_trivial;

        let stem = Path::new(&cand.filename)
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("");
        let matches_exact = stem.eq_ignore_ascii_case(expected_cid);
        let matches_tid = stem.to_ascii_uppercase().contains(&selected_pkg.title_id);
        let matches_content_id = matches_exact || matches_tid;

        let status_note = if !is_valid_structure {
            crate::i18n::tf("zip.rap_bad_size", &[("n", &cand.size.to_string())])
        } else if matches_exact {
            crate::i18n::t("zip.rap_ok_cid")
        } else if matches_tid {
            crate::i18n::tf("zip.rap_ok_tid", &[("tid", &selected_pkg.title_id)])
        } else {
            crate::i18n::tf(
                "zip.rap_name",
                &[("name", &cand.filename), ("id", expected_cid)],
            )
        };

        rap_summaries.push(ZipRapSummary {
            candidate: cand,
            is_valid_structure,
            matches_content_id,
            status_note,
        });
    }

    // Resolve RAP selection (never pick arbitrarily if ambiguous)
    let selected_rap = if rap_summaries.len() == 1 {
        let only = rap_summaries.remove(0);
        if !only.is_valid_structure {
            return Err(crate::i18n::tf(
                "zip.rap_bad",
                &[("name", &only.candidate.filename), ("note", &only.status_note)],
            ));
        }
        only
    } else {
        let mut matching: Vec<ZipRapSummary> = rap_summaries
            .into_iter()
            .filter(|r| r.is_valid_structure && r.matches_content_id)
            .collect();
        if matching.is_empty() {
            return Err(crate::i18n::tf("zip.multi_rap_none", &[("id", expected_cid)]));
        }
        if matching.len() > 1 {
            let names: Vec<String> = matching
                .iter()
                .map(|r| r.candidate.archive_path.clone())
                .collect();
            return Err(crate::i18n::tf("zip.multi_rap", &[("names", &names.join(", "))]));
        }
        matching.remove(0)
    };

    let total_required_extract_bytes = selected_pkg
        .candidate
        .size
        .saturating_add(unlock.as_ref().map_or(0, |u| u.candidate.size))
        .saturating_add(selected_rap.candidate.size);
    let extra_files_count = file_entries.saturating_sub(2 + usize::from(unlock.is_some()));

    Ok(ZipInspectionResult {
        zip_path: zip_path.to_path_buf(),
        zip_size_bytes,
        entry_count,
        pkg: selected_pkg,
        unlock,
        rap: Some(selected_rap),
        total_required_extract_bytes,
        extra_files_count,
    })
}

/// What [`extract_selected`] wrote.
#[derive(Debug, Clone)]
pub struct ExtractedFiles {
    pub pkg: PathBuf,
    pub unlock: Option<PathBuf>,
    pub rap: Option<PathBuf>,
}

/// Extracts ONLY the validated packages and `.rap` from the ZIP into a safe temporary directory,
/// with disk-space check, strict byte-limit enforcement, and cancellation support.
pub fn extract_selected<F>(
    inspection: &ZipInspectionResult,
    temp_dir: &Path,
    cancel: &AtomicBool,
    mut on_progress: F,
) -> Result<ExtractedFiles, String>
where
    F: FnMut(u64, u64, &str),
{
    if cancel.load(Ordering::Relaxed) {
        return Err(crate::i18n::t("pipeline.cancelled_user"));
    }

    fs::create_dir_all(temp_dir)
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;

    // Disk space check: need space for extracted PKG + extracted game tree + margin
    let required_bytes = inspection
        .total_required_extract_bytes
        .saturating_mul(2)
        .saturating_add(64 * 1024 * 1024);
    if let Some(free) = available_disk_space_bytes(temp_dir) {
        if free < required_bytes {
            return Err(crate::i18n::tf(
                "zip.disk",
                &[
                    ("path", &temp_dir.display().to_string()),
                    ("need", &(required_bytes / (1024 * 1024)).to_string()),
                    ("free", &(free / (1024 * 1024)).to_string()),
                ],
            ));
        }
    }

    let file = crate::platform::open_source(&inspection.zip_path)
        .map_err(|e| crate::i18n::tf("zip.open_fail", &[("err", &e.to_string())]))?;
    let mut archive =
        ZipArchive::new(in_blocks(file)).map_err(|e| crate::i18n::tf("zip.invalid", &[("err", &e.to_string())]))?;

    let total = inspection.total_required_extract_bytes.max(1);
    let mut written_total: u64 = 0;

    // Safe deterministic filenames inside temp_dir (prevents any weird filename issues)
    let out_pkg = temp_dir.join("imported_game.pkg");
    let out_rap = temp_dir.join(
        inspection
            .pkg
            .supported_spec
            .map(|s| s.expected_rap_filename)
            .unwrap_or("license.rap"),
    );

    // 1. Extract RAP first (16 bytes)
    if let Some(rap) = &inspection.rap {
        let entry = archive
            .by_index(rap.candidate.archive_index)
            .map_err(|e| crate::i18n::tf("zip.read_fail", &[("name", ".RAP"), ("err", &e.to_string())]))?;
        let mut rap_buf = Vec::with_capacity(16);
        entry
            .take(32)
            .read_to_end(&mut rap_buf)
            .map_err(|e| crate::i18n::tf("zip.read_fail", &[("name", ".RAP"), ("err", &e.to_string())]))?;
        if rap_buf.len() != 16 {
            return Err(crate::i18n::t("zip.rap_extract_size"));
        }
        fs::write(&out_rap, &rap_buf)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        written_total += 16;
        on_progress(written_total, total, &rap.candidate.filename);
    }

    // 2. Stream-extract the packages with cancellation & byte-count guard
    let out_unlock = inspection.unlock.as_ref().map(|u| (u, temp_dir.join("imported_unlock.pkg")));
    for (package, out_pkg) in std::iter::once((&inspection.pkg, &out_pkg)).chain(out_unlock.iter().map(|(u, p)| (*u, p))) {
        let mut entry = archive
            .by_index(package.candidate.archive_index)
            .map_err(|e| crate::i18n::tf("zip.read_fail", &[("name", ".PKG"), ("err", &e.to_string())]))?;
        let mut out =
            File::create(out_pkg)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        let mut buf = Vec::new();
        let mut pkg_written: u64 = 0;
        let expected_pkg_size = package.candidate.size;

        loop {
            if cancel.load(Ordering::Relaxed) {
                drop(out);
                let _ = fs::remove_dir_all(temp_dir);
                return Err(crate::i18n::t("pipeline.cancelled_user"));
            }
            let n = next_block(&mut entry, &mut buf)
                .map_err(|e| crate::i18n::tf("zip.read_fail", &[("name", ".PKG"), ("err", &e.to_string())]))?;
            if n == 0 {
                break;
            }
            pkg_written = pkg_written.saturating_add(n as u64);
            if pkg_written > MAX_EXTRACTED_BYTES
                || pkg_written > expected_pkg_size.saturating_add(1024)
            {
                drop(out);
                let _ = fs::remove_dir_all(temp_dir);
                return Err(crate::i18n::t("zip.bomb_stream"));
            }
            out.write_all(&buf)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
            written_total = written_total.saturating_add(n as u64);
            on_progress(written_total, total, &package.candidate.filename);
        }
        let _ = out.flush();
    }

    Ok(ExtractedFiles {
        pkg: out_pkg,
        unlock: out_unlock.map(|(_, p)| p),
        rap: inspection.rap.is_some().then_some(out_rap),
    })
}

fn extract_title_id_from_cid(cid: &str) -> String {
    if let Some(after_dash) = cid.split('-').nth(1) {
        if let Some(tid) = after_dash.split('_').next() {
            return tid.to_ascii_uppercase();
        }
    }
    String::new()
}

#[cfg(target_os = "windows")]
fn available_disk_space_bytes(path: &Path) -> Option<u64> {
    use std::os::windows::ffi::OsStrExt;
    use windows_sys::Win32::Storage::FileSystem::GetDiskFreeSpaceExW;

    let mut wide: Vec<u16> = path.as_os_str().encode_wide().collect();
    wide.push(0);
    let mut free_avail: u64 = 0;
    let mut total: u64 = 0;
    let mut total_free: u64 = 0;
    let ok =
        unsafe { GetDiskFreeSpaceExW(wide.as_ptr(), &mut free_avail, &mut total, &mut total_free) };
    if ok != 0 {
        Some(free_avail)
    } else {
        None
    }
}

#[cfg(not(windows))]
fn available_disk_space_bytes(path: &Path) -> Option<u64> {
    use std::ffi::CString;
    use std::os::unix::ffi::OsStrExt;
    let path = CString::new(path.as_os_str().as_bytes()).ok()?;
    let mut stats = std::mem::MaybeUninit::<libc::statvfs>::uninit();
    let result = unsafe { libc::statvfs(path.as_ptr(), stats.as_mut_ptr()) };
    if result != 0 {
        return None;
    }
    let stats = unsafe { stats.assume_init() };
    Some((stats.f_bavail as u64).saturating_mul(stats.f_frsize as u64))
}
