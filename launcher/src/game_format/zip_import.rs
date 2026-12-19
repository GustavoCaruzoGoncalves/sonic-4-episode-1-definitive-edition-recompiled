use crate::catalog::{find_by_content_id, find_by_title_id, SupportedTitleSpec};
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
    pub rap: ZipRapSummary,
    pub total_required_extract_bytes: u64,
    pub extra_files_count: usize,
}

impl ZipInspectionResult {
    pub fn is_ready_to_import(&self) -> bool {
        self.pkg.supported_spec.is_some()
            && self.pkg.is_retail_ps3
            && self.rap.is_valid_structure
            && self.rap.matches_content_id
    }
}

/// Validates an archive entry path against ZIP Slip, absolute paths, drive prefixes, and NUL bytes.
pub fn validate_zip_entry_path(raw_name: &str) -> Result<String, String> {
    if raw_name.is_empty() {
        return Err("Entrada vazia no arquivo ZIP.".to_string());
    }
    if raw_name.contains('\0') {
        return Err("Nome de arquivo inválido (byte nulo) detectado no ZIP.".to_string());
    }
    let normalized = raw_name.replace('\\', "/");
    if normalized.starts_with('/') || normalized.starts_with("//") {
        return Err(format!(
            "Caminho absoluto rejeitado no ZIP (proteção ZIP Slip): '{}'",
            raw_name
        ));
    }
    // Reject Windows drive letters like "C:/..."
    let bytes = normalized.as_bytes();
    if bytes.len() >= 2 && bytes[0].is_ascii_alphabetic() && bytes[1] == b':' {
        return Err(format!(
            "Caminho com prefixo de unidade rejeitado no ZIP: '{}'",
            raw_name
        ));
    }

    for comp in Path::new(&normalized).components() {
        match comp {
            Component::ParentDir | Component::RootDir | Component::Prefix(_) => {
                return Err(format!(
                    "Tentativa de path traversal (ZIP Slip) rejeitada: '{}'",
                    raw_name
                ));
            }
            Component::Normal(_) | Component::CurDir => {}
        }
    }
    Ok(normalized)
}

/// Inspects a user-selected `.zip` archive safely without extracting large files to disk.
pub fn inspect_game_zip(zip_path: &Path) -> Result<ZipInspectionResult, String> {
    if !zip_path.is_file() {
        return Err("O arquivo ZIP selecionado não existe.".to_string());
    }
    let meta = fs::metadata(zip_path)
        .map_err(|e| format!("Não foi possível ler metadados do ZIP: {e}"))?;
    let zip_size_bytes = meta.len();
    if zip_size_bytes == 0 {
        return Err("O arquivo ZIP selecionado está vazio.".to_string());
    }
    if zip_size_bytes > MAX_ZIP_FILE_BYTES {
        return Err(format!(
            "O arquivo ZIP excede o limite de segurança de {} GiB.",
            MAX_ZIP_FILE_BYTES / (1024 * 1024 * 1024)
        ));
    }

    let file =
        File::open(zip_path).map_err(|e| format!("Não foi possível abrir o arquivo ZIP: {e}"))?;
    let mut archive =
        ZipArchive::new(file).map_err(|e| format!("Arquivo ZIP inválido ou corrompido: {e}"))?;

    let entry_count = archive.len();
    if entry_count == 0 {
        return Err("O arquivo ZIP não contém nenhum arquivo.".to_string());
    }
    if entry_count > MAX_ZIP_ENTRIES {
        return Err(format!(
            "O arquivo ZIP possui {} entradas (limite máximo seguro: {}).",
            entry_count, MAX_ZIP_ENTRIES
        ));
    }

    let mut seen_paths_lower: HashSet<String> = HashSet::new();
    let mut pkg_candidates: Vec<ZipCandidateFile> = Vec::new();
    let mut rap_candidates: Vec<ZipCandidateFile> = Vec::new();
    let mut total_uncompressed: u64 = 0;
    let mut file_entries = 0usize;

    for i in 0..entry_count {
        let entry = archive.by_index(i).map_err(|e| {
            format!(
                "Erro ao ler entrada #{} do ZIP (arquivo corrompido?): {e}",
                i
            )
        })?;

        let raw_name = entry.name().to_string();
        let safe_path = validate_zip_entry_path(&raw_name)?;

        // Reject Unix symlinks inside ZIP
        if let Some(mode) = entry.unix_mode() {
            if (mode & 0o170000) == 0o120000 {
                return Err(format!(
                    "Links simbólicos não são permitidos dentro do ZIP: '{}'",
                    raw_name
                ));
            }
        }

        if entry.is_dir() {
            continue;
        }

        let lower_key = safe_path.to_ascii_lowercase();
        if !seen_paths_lower.insert(lower_key) {
            return Err(format!(
                "Arquivo duplicado detectado no ZIP: '{}'",
                safe_path
            ));
        }

        let uncomp = entry.size();
        let comp = entry.compressed_size();

        // Zip-bomb safeguards
        if uncomp > 16 * 1024 * 1024 && comp > 0 && (uncomp / comp) > MAX_COMPRESSION_RATIO {
            return Err(format!(
                "Taxa de compressão suspeita detectada em '{}' (proteção contra zip bomb).",
                safe_path
            ));
        }
        total_uncompressed = total_uncompressed
            .checked_add(uncomp)
            .ok_or_else(|| "Tamanho total descomprimido excede o limite suportado.".to_string())?;
        if total_uncompressed > MAX_EXTRACTED_BYTES {
            return Err(format!(
                "O conteúdo descomprimido do ZIP excede o limite de segurança de {} GiB.",
                MAX_EXTRACTED_BYTES / (1024 * 1024 * 1024)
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
        return Err(
            "Nenhum arquivo .PKG encontrado dentro do ZIP. Selecione um ZIP contendo o .PKG e o .RAP de Sonic the Hedgehog 4: Episode I (EU Retail — NPEB00153)."
                .to_string(),
        );
    }

    // Inspect each PKG candidate header (first 0x80 bytes only — fast, no disk extraction)
    let mut pkg_summaries: Vec<ZipPkgSummary> = Vec::new();
    for cand in pkg_candidates {
        let mut entry = archive
            .by_index(cand.archive_index)
            .map_err(|e| format!("Falha ao ler '{}' no ZIP: {e}", cand.archive_path))?;
        let mut hdr = [0u8; 0x80];
        entry
            .read_exact(&mut hdr)
            .map_err(|e| format!("Falha ao ler cabeçalho de '{}': {e}", cand.filename))?;

        if &hdr[0..4] != b"\x7fPKG" {
            return Err(format!(
                "O arquivo '{}' dentro do ZIP não possui assinatura PS3 PKG (\\x7fPKG) válida.",
                cand.filename
            ));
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
        let supported_spec =
            find_by_content_id(&content_id).or_else(|| find_by_title_id(&title_id));

        pkg_summaries.push(ZipPkgSummary {
            candidate: cand,
            content_id,
            title_id,
            is_retail_ps3,
            supported_spec,
        });
    }

    // Resolve PKG selection (never pick arbitrarily if ambiguous)
    let selected_pkg = if pkg_summaries.len() == 1 {
        let only = pkg_summaries.remove(0);
        if only.supported_spec.is_none() {
            return Err(format!(
                "Versão/região não suportada no ZIP: detectado Title ID '{}' (Content ID '{}'). Apenas Sonic the Hedgehog 4: Episode I — EU Retail (NPEB00153) é suportado atualmente.",
                only.title_id, only.content_id
            ));
        }
        if !only.is_retail_ps3 {
            return Err(format!(
                "O arquivo '{}' no ZIP não é um pacote PS3 Retail válido.",
                only.candidate.filename
            ));
        }
        only
    } else {
        let mut supported: Vec<ZipPkgSummary> = pkg_summaries
            .into_iter()
            .filter(|p| p.supported_spec.is_some() && p.is_retail_ps3)
            .collect();
        if supported.is_empty() {
            return Err(
                "O ZIP contém múltiplos arquivos .PKG, mas nenhum corresponde à edição suportada Sonic the Hedgehog 4: Episode I — EU Retail (NPEB00153)."
                    .to_string(),
            );
        }
        if supported.len() > 1 {
            let names: Vec<String> = supported
                .iter()
                .map(|p| p.candidate.archive_path.clone())
                .collect();
            return Err(format!(
                "Arquivo ZIP ambíguo: foram encontrados múltiplos pacotes .PKG compatíveis ({}). Use a importação manual ou forneça um ZIP com apenas um .PKG.",
                names.join(", ")
            ));
        }
        supported.remove(0)
    };

    if rap_candidates.is_empty() {
        return Err(format!(
            "Pacote '{}' ({}) encontrado no ZIP, mas nenhum arquivo de licença .RAP foi encontrado. Inclua o arquivo {} no ZIP ou use a importação manual.",
            selected_pkg.candidate.filename,
            selected_pkg.title_id,
            selected_pkg
                .supported_spec
                .map(|s| s.expected_rap_filename)
                .unwrap_or("EP0177-NPEB00153_00-SONICDL000000000.rap")
        ));
    }

    let expected_cid = selected_pkg
        .supported_spec
        .map(|s| s.content_id)
        .unwrap_or(&selected_pkg.content_id);

    // Inspect each RAP candidate in memory (NEVER log or store raw bytes)
    let mut rap_summaries: Vec<ZipRapSummary> = Vec::new();
    for cand in rap_candidates {
        let mut entry = archive
            .by_index(cand.archive_index)
            .map_err(|e| format!("Falha ao ler '{}' no ZIP: {e}", cand.archive_path))?;

        let mut buf = Vec::new();
        // Cap read at 64 bytes so we never allocate blindly on a bogus .rap
        entry
            .take(64)
            .read_to_end(&mut buf)
            .map_err(|e| format!("Falha ao ler bytes de '{}': {e}", cand.filename))?;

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
            format!(
                "Estrutura inválida ({} bytes; esperado 16 bytes não-nulos).",
                cand.size
            )
        } else if matches_exact {
            "Estrutura (16 bytes) e associação de Content ID válidas. Validação criptográfica será confirmada na decriptação do EBOOT.BIN.".to_string()
        } else if matches_tid {
            "Estrutura (16 bytes) e Title ID válidos. Validação criptográfica será confirmada na decriptação do EBOOT.BIN.".to_string()
        } else {
            format!(
                "Estrutura de 16 bytes, mas nome '{}' não corresponde ao Content ID '{}'.",
                cand.filename, expected_cid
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
            return Err(format!(
                "Arquivo .RAP '{}' inválido dentro do ZIP: {}",
                only.candidate.filename, only.status_note
            ));
        }
        if !only.matches_content_id {
            return Err(format!(
                "O arquivo .RAP '{}' encontrado no ZIP não corresponde ao Content ID esperado '{}'.",
                only.candidate.filename, expected_cid
            ));
        }
        only
    } else {
        let mut matching: Vec<ZipRapSummary> = rap_summaries
            .into_iter()
            .filter(|r| r.is_valid_structure && r.matches_content_id)
            .collect();
        if matching.is_empty() {
            return Err(format!(
                "O ZIP contém múltiplos arquivos .RAP, mas nenhum corresponde à licença válida para '{}'.",
                expected_cid
            ));
        }
        if matching.len() > 1 {
            let names: Vec<String> = matching
                .iter()
                .map(|r| r.candidate.archive_path.clone())
                .collect();
            return Err(format!(
                "Arquivo ZIP ambíguo: múltiplos arquivos .RAP compatíveis encontrados ({}). Use a importação manual ou forneça um ZIP com apenas um .RAP.",
                names.join(", ")
            ));
        }
        matching.remove(0)
    };

    let total_required_extract_bytes = selected_pkg
        .candidate
        .size
        .saturating_add(selected_rap.candidate.size);
    let extra_files_count = file_entries.saturating_sub(2);

    Ok(ZipInspectionResult {
        zip_path: zip_path.to_path_buf(),
        zip_size_bytes,
        entry_count,
        pkg: selected_pkg,
        rap: selected_rap,
        total_required_extract_bytes,
        extra_files_count,
    })
}

/// Extracts ONLY the validated `.pkg` and `.rap` from the ZIP into a safe temporary directory,
/// with disk-space check, strict byte-limit enforcement, and cancellation support.
pub fn extract_selected_pkg_and_rap<F>(
    inspection: &ZipInspectionResult,
    temp_dir: &Path,
    cancel: &AtomicBool,
    mut on_progress: F,
) -> Result<(PathBuf, PathBuf), String>
where
    F: FnMut(u64, u64, &str),
{
    if cancel.load(Ordering::Relaxed) {
        return Err("Importação cancelada pelo usuário.".to_string());
    }

    fs::create_dir_all(temp_dir)
        .map_err(|e| format!("Falha ao criar diretório temporário de extração ZIP: {e}"))?;

    // Disk space check: need space for extracted PKG + extracted game tree + margin
    let required_bytes = inspection
        .total_required_extract_bytes
        .saturating_mul(2)
        .saturating_add(64 * 1024 * 1024);
    if let Some(free) = available_disk_space_bytes(temp_dir) {
        if free < required_bytes {
            return Err(format!(
                "Espaço em disco insuficiente em '{}': necessário ~{} MiB, disponível ~{} MiB.",
                temp_dir.display(),
                required_bytes / (1024 * 1024),
                free / (1024 * 1024)
            ));
        }
    }

    let file = File::open(&inspection.zip_path)
        .map_err(|e| format!("Falha ao abrir ZIP para extração: {e}"))?;
    let mut archive =
        ZipArchive::new(file).map_err(|e| format!("Falha ao ler arquivo ZIP: {e}"))?;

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
    {
        let mut entry = archive
            .by_index(inspection.rap.candidate.archive_index)
            .map_err(|e| format!("Falha ao ler .RAP do ZIP: {e}"))?;
        let mut rap_buf = Vec::with_capacity(16);
        entry
            .take(32)
            .read_to_end(&mut rap_buf)
            .map_err(|e| format!("Falha ao extrair .RAP do ZIP: {e}"))?;
        if rap_buf.len() != 16 {
            return Err("Tamanho inesperado ao extrair .RAP do ZIP.".to_string());
        }
        fs::write(&out_rap, &rap_buf)
            .map_err(|e| format!("Falha ao gravar .RAP temporário: {e}"))?;
        written_total += 16;
        on_progress(written_total, total, &inspection.rap.candidate.filename);
    }

    // 2. Stream-extract PKG with cancellation & byte-count guard
    {
        let mut entry = archive
            .by_index(inspection.pkg.candidate.archive_index)
            .map_err(|e| format!("Falha ao ler .PKG do ZIP: {e}"))?;
        let mut out =
            File::create(&out_pkg).map_err(|e| format!("Falha ao criar .PKG temporário: {e}"))?;
        let mut buf = vec![0u8; 256 * 1024];
        let mut pkg_written: u64 = 0;
        let expected_pkg_size = inspection.pkg.candidate.size;

        loop {
            if cancel.load(Ordering::Relaxed) {
                drop(out);
                let _ = fs::remove_dir_all(temp_dir);
                return Err("Importação cancelada pelo usuário.".to_string());
            }
            let n = entry
                .read(&mut buf)
                .map_err(|e| format!("Erro ao descomprimir .PKG do ZIP: {e}"))?;
            if n == 0 {
                break;
            }
            pkg_written = pkg_written.saturating_add(n as u64);
            if pkg_written > MAX_EXTRACTED_BYTES
                || pkg_written > expected_pkg_size.saturating_add(1024)
            {
                drop(out);
                let _ = fs::remove_dir_all(temp_dir);
                return Err(
                    "O fluxo descomprimido excedeu o tamanho declarado no cabeçalho ZIP (proteção contra zip bomb)."
                        .to_string(),
                );
            }
            out.write_all(&buf[..n])
                .map_err(|e| format!("Erro ao gravar .PKG temporário: {e}"))?;
            written_total = written_total.saturating_add(n as u64);
            on_progress(written_total, total, &inspection.pkg.candidate.filename);
        }
        let _ = out.flush();
    }

    Ok((out_pkg, out_rap))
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

#[cfg(target_os = "linux")]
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
