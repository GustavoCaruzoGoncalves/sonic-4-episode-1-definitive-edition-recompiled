use crate::catalog::{find_by_content_id, GameInstallStatus, InstalledGameRecord, SupportedTitleSpec};
use crate::game_format::zip_import::{self, ZipInspectionResult};
use crate::game_format::{rap, sha256_file};
use crate::logging::{AppLogger, LogCategory};
use crate::paths::{AppPaths, DiscoveredToolchain};
use crate::platform::{self, prepared};
use chrono::Local;
use sonic4_prep::keys::KeyStore;
use sonic4_prep::keyvault;
use sonic4_prep::prepare::{self, CpkPlacement, OutputLayout, Stage};
use std::collections::BTreeMap;
use std::fs::{self, File, OpenOptions};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PipelineStage {
    Idle,
    ExtractingZip,
    InputValidation,
    GameIdentification,
    LicenseValidation,
    DecryptingSelf,
    ExtractingOrStaging,
    RuntimeConfiguration,
    FinalValidation,
    Completed,
    Cancelled,
    Failed,
}

impl PipelineStage {
    pub fn label_pt(self) -> String {
        match self {
            Self::Idle => crate::i18n::t("pipeline.idle"),
            Self::ExtractingZip => crate::i18n::t("pipeline.zip"),
            Self::InputValidation => crate::i18n::t("pipeline.input"),
            Self::GameIdentification => crate::i18n::t("pipeline.identify"),
            Self::LicenseValidation => crate::i18n::t("pipeline.license"),
            Self::DecryptingSelf => crate::i18n::t("pipeline.decrypt"),
            Self::ExtractingOrStaging => crate::i18n::t("pipeline.extract"),
            Self::RuntimeConfiguration => crate::i18n::t("pipeline.runtime"),
            Self::FinalValidation => crate::i18n::t("pipeline.final"),
            Self::Completed => crate::i18n::t("pipeline.done"),
            Self::Cancelled => crate::i18n::t("pipeline.cancelled"),
            Self::Failed => crate::i18n::t("pipeline.failed"),
        }
    }
}

#[derive(Debug, Clone)]
pub enum PipelineInput {
    Manual {
        source_path: PathBuf,
        /// None for a trial edition, which opens without a licence.
        rap_path: Option<PathBuf>,
    },
    ZipArchive(ZipInspectionResult),
}

#[derive(Debug, Clone)]
pub struct PipelineRequest {
    pub input: PipelineInput,
    pub paths: AppPaths,
    pub toolchain: DiscoveredToolchain,
    /// What is installed now: an unlock package changes one of these.
    pub installed: BTreeMap<String, InstalledGameRecord>,
}

#[derive(Debug, Clone)]
pub struct PipelineProgress {
    pub stage: PipelineStage,
    pub progress: f32, // 0.0..=1.0
    pub detail: String,
    pub log_lines: Vec<String>,
    pub error: Option<String>,
    /// The stage that ended with `error`.
    pub failed_at: Option<PipelineStage>,
    pub result: Option<InstalledGameRecord>,
    pub running: bool,
}

impl Default for PipelineProgress {
    fn default() -> Self {
        Self {
            stage: PipelineStage::Idle,
            progress: 0.0,
            detail: String::new(),
            log_lines: Vec::new(),
            error: None,
            failed_at: None,
            result: None,
            running: false,
        }
    }
}

pub struct PipelineHandle {
    pub progress: Arc<Mutex<PipelineProgress>>,
    pub cancel_flag: Arc<AtomicBool>,
}

impl PipelineHandle {
    pub fn request_cancel(&self) {
        self.cancel_flag.store(true, Ordering::Relaxed);
    }
}

pub fn start_preparation_async(req: PipelineRequest, logger: AppLogger) -> PipelineHandle {
    let state = Arc::new(Mutex::new(PipelineProgress {
        stage: PipelineStage::InputValidation,
        progress: 0.02,
        detail: crate::i18n::t("pipeline.start"),
        log_lines: Vec::new(),
        error: None,
        failed_at: None,
        result: None,
        running: true,
    }));
    let cancel_flag = Arc::new(AtomicBool::new(false));

    let state_bg = Arc::clone(&state);
    let cancel_bg = Arc::clone(&cancel_flag);
    thread::spawn(
        move || match run_pipeline(&req, &state_bg, &cancel_bg, &logger) {
            Ok(record) => {
                if let Ok(mut s) = state_bg.lock() {
                    s.stage = PipelineStage::Completed;
                    s.progress = 1.0;
                    s.detail = crate::i18n::t("pipeline.ok");
                    s.result = Some(record);
                    s.running = false;
                }
            }
            Err(err) => {
                let was_cancelled = cancel_bg.load(Ordering::Relaxed);
                if was_cancelled {
                    logger.warn(LogCategory::Import, crate::i18n::t("pipeline.log_cancelled"));
                } else {
                    logger.error(
                        LogCategory::Import,
                        crate::i18n::tf("pipeline.log_failed", &[("err", &err)]),
                    );
                }
                if let Ok(mut s) = state_bg.lock() {
                    s.failed_at = Some(s.stage);
                    s.stage = if was_cancelled {
                        PipelineStage::Cancelled
                    } else {
                        PipelineStage::Failed
                    };
                    s.error = Some(err.clone());
                    s.detail = if was_cancelled {
                        crate::i18n::t("pipeline.cancelled_keep")
                    } else {
                        crate::i18n::tf("pipeline.error", &[("err", &err)])
                    };
                    s.running = false;
                }
            }
        },
    );

    PipelineHandle {
        progress: state,
        cancel_flag,
    }
}

fn check_cancelled(cancel: &AtomicBool) -> Result<(), String> {
    if cancel.load(Ordering::Relaxed) {
        Err(crate::i18n::t("pipeline.cancelled_user"))
    } else {
        Ok(())
    }
}

fn push_step(
    state: &Arc<Mutex<PipelineProgress>>,
    logger: &AppLogger,
    cat: LogCategory,
    stage: PipelineStage,
    progress: f32,
    detail: impl Into<String>,
    log_file: Option<&Path>,
) {
    let detail_str = detail.into();
    logger.info(cat, detail_str.clone());
    if let Some(lf) = log_file {
        if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(lf) {
            let _ = writeln!(f, "[{}] {}", Local::now().format("%H:%M:%S"), detail_str);
        }
    }
    if let Ok(mut s) = state.lock() {
        s.stage = stage;
        s.progress = progress.clamp(0.0, 1.0);
        s.detail = detail_str.clone();
        s.log_lines.push(detail_str);
    }
}

/// Removes temporary staging/zip directories on failure or cancellation.
struct StagingCleanupGuard {
    paths: Vec<PathBuf>,
    disarmed: bool,
}

impl StagingCleanupGuard {
    fn new() -> Self {
        Self {
            paths: Vec::new(),
            disarmed: false,
        }
    }

    fn track(&mut self, p: PathBuf) {
        self.paths.push(p);
    }

    fn disarm(&mut self) {
        self.disarmed = true;
    }
}

impl Drop for StagingCleanupGuard {
    fn drop(&mut self) {
        if !self.disarmed {
            for p in &self.paths {
                if p.exists() {
                    let _ = fs::remove_dir_all(p);
                }
            }
        }
    }
}

fn prep_err(e: sonic4_prep::PrepError) -> String {
    use sonic4_prep::error::ErrorKind as K;
    let hint = match e.kind {
        K::MissingKeys | K::InvalidKeys => crate::i18n::t("pipeline.hint_crypto"),
        K::DecryptFailed | K::InvalidRap | K::RapMismatch => crate::i18n::t("pipeline.hint_rap"),
        K::UnsupportedGame => crate::i18n::tf("pipeline.hint_game", &[("editions", &crate::catalog::supported_editions())]),
        _ => String::new(),
    };
    if hint.is_empty() {
        e.message
    } else {
        format!("{} {}", e.message, hint)
    }
}

/// Copies the runtime executable and its libraries beside the prepared game. Android runs
/// the library inside the installed APK instead.
#[cfg(not(any(target_os = "android", switch)))]
fn copy_runtime(runtime_src: &Path, staging_runtime_dir: &Path) -> Result<(), String> {
    fs::create_dir_all(staging_runtime_dir)
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    fs::copy(runtime_src, staging_runtime_dir.join(RUNTIME_NAME))
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    if let Some(src_parent) = runtime_src.parent() {
        if let Ok(entries) = fs::read_dir(src_parent) {
            for entry in entries.flatten() {
                let p = entry.path();
                let ext = p.extension().and_then(|e| e.to_str()).unwrap_or("");
                let is_lib = ext.eq_ignore_ascii_case("dll") || ext.eq_ignore_ascii_case("so");
                if is_lib {
                    if let Some(name) = p.file_name() {
                        let _ = fs::copy(&p, staging_runtime_dir.join(name));
                    }
                }
            }
        }
    }
    Ok(())
}

#[cfg(target_os = "windows")]
const RUNTIME_NAME: &str = "ps3-native-module.exe";
#[cfg(not(any(target_os = "windows", target_os = "android", switch)))]
const RUNTIME_NAME: &str = "ps3-native";

/// Carries saves and trophies into the new installation, keeps the old one as a backup and
/// swaps the folders.
#[cfg(not(any(target_os = "android", switch)))]
fn activate_desktop(
    req: &PipelineRequest,
    title_id: &str,
    staging_dir: &Path,
    final_prepared: &Path,
) -> Result<(), String> {
    let staging_state = staging_dir.join("state");
    for sub in ["dev_hdd1", "dev_flash2", "dev_flash3"] {
        fs::create_dir_all(staging_state.join(sub))
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    }

    let existing_savedata = final_prepared
        .join("state")
        .join("dev_hdd0")
        .join("home")
        .join("00000001")
        .join("savedata");
    if existing_savedata.is_dir() {
        let _ = copy_dir_recursive(
            &existing_savedata,
            &staging_state
                .join("dev_hdd0")
                .join("home")
                .join("00000001")
                .join("savedata"),
        );
    }
    let existing_gamedata = final_prepared.join("state").join("gamedata");
    if existing_gamedata.is_dir() {
        let _ = copy_dir_recursive(&existing_gamedata, &staging_state.join("gamedata"));
    }

    if final_prepared.exists() {
        let backup_dest = req.paths.backups_dir().join(format!(
            "{}_backup_{}",
            title_id,
            Local::now().format("%Y%m%d_%H%M%S")
        ));
        fs::rename(final_prepared, &backup_dest)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    }
    fs::rename(staging_dir, final_prepared)
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    Ok(())
}

/// The key of a trial edition is kept beside the other licences, so that importing the game
/// again does not ask for it. Copies the three files, or nothing.
fn copy_unlock(spec: &SupportedTitleSpec, from: &Path, to: &Path) -> bool {
    let Some(id) = spec.unlock_content_id else { return false };
    let files = [format!("{id}.rap"), format!("{id}.edat.rifkey"), format!("{id}.edat")];
    files.iter().all(|f| from.join(f).is_file())
        && fs::create_dir_all(to).is_ok()
        && files.iter().all(|f| fs::copy(from.join(f), to.join(f)).is_ok())
}

fn exdata(hdd0: &Path) -> PathBuf {
    hdd0.join("home").join("00000001").join("exdata")
}

fn read_rap(path: &Path, spec: &SupportedTitleSpec, logger: &AppLogger) -> Result<[u8; 16], String> {
    let info = rap::validate_rap(path, spec)?;
    if let Some(w) = &info.warning {
        logger.warn(LogCategory::Import, w.clone());
    }
    let raw = rap::read_source(path).map_err(|e| crate::i18n::tf("pipeline.rap_read", &[("err", &e.to_string())]))?;
    sonic4_prep::rap::validate_structure(&raw).map_err(prep_err)
}

/// Makes an installed trial edition the full game. Nothing else of it changes.
fn unlock_installed(
    req: &PipelineRequest,
    spec: &'static SupportedTitleSpec,
    package: &mut File,
    rap_bytes: &[u8; 16],
    keys: &KeyStore,
) -> Result<InstalledGameRecord, String> {
    let mut record = req
        .installed
        .get(spec.title_id)
        .filter(|r| r.status == GameInstallStatus::PreparedReady)
        .cloned()
        .ok_or_else(|| crate::i18n::tf("pipeline.unlock_first", &[("game", &spec.edition_name())]))?;
    let hdd0 = Path::new(&record.state_dir).join("dev_hdd0");
    install_unlock(package, rap_bytes, keys, spec, &hdd0)?;
    let _ = copy_unlock(spec, &exdata(&hdd0), &req.paths.game_license_dir(spec.title_id));
    record.rap_filename = Some(spec.expected_rap_filename.to_string());
    record.rap_valid = true;
    if let Ok(json) = serde_json::to_string_pretty(&record) {
        let _ = fs::write(Path::new(&record.prepared_dir).join("manifest.json"), json);
    }
    Ok(record)
}

fn install_unlock(package: &mut File, rap: &[u8; 16], keys: &KeyStore, spec: &SupportedTitleSpec, hdd0: &Path) -> Result<(), String> {
    let edition = sonic4_prep::catalog::find_by_title_id(spec.title_id)
        .ok_or_else(|| crate::i18n::tf("pipeline.unsupported_ver", &[("id", spec.content_id)]))?;
    prepare::install_unlock(package, rap, keys, edition, hdd0).map_err(prep_err)
}

fn run_pipeline(
    req: &PipelineRequest,
    state: &Arc<Mutex<PipelineProgress>>,
    cancel: &AtomicBool,
    logger: &AppLogger,
) -> Result<InstalledGameRecord, String> {
    req.paths
        .ensure_base_dirs()
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;

    // Decrypting a retail PKG/RAP needs platform crypto constants. The launcher
    // never asks for a keys file and never searches the computer for one: it
    // loads RPCS3's public key_vault sources into the application cache.
    let keys = {
        let cache = req.paths.platform_cache_dir();
        let ini = req.paths.platform_runtime_ini();
        let ks = keyvault::load_with_runtime_ini(&cache, &ini, None).map_err(|e| {
            format!("{}: {}", crate::i18n::t("pipeline.keys_missing"), prep_err(e))
        })?;
        let missing = ks.missing_entries(None);
        if !missing.is_empty() {
            return Err(crate::i18n::t("pipeline.keys_invalid"));
        }
        ks
    };

    let mut cleanup = StagingCleanupGuard::new();

    let (source_path, rap_path, unlock_path, display_source_path, display_source_kind) = match &req.input {
        PipelineInput::Manual {
            source_path,
            rap_path,
        } => (
            source_path.clone(),
            rap_path.clone(),
            None,
            platform::display_path(source_path),
            "PKG".to_string(),
        ),
        PipelineInput::ZipArchive(zip_info) => {
            check_cancelled(cancel)?;
            let tid = zip_info
                .pkg
                .supported_spec
                .map(|s| s.title_id)
                .unwrap_or("import");
            let zip_temp = req.paths.game_root(tid).join("_zip_staging");
            if zip_temp.exists() {
                let _ = fs::remove_dir_all(&zip_temp);
            }
            cleanup.track(zip_temp.clone());
            push_step(
                state,
                logger,
                LogCategory::Import,
                PipelineStage::ExtractingZip,
                0.04,
                crate::i18n::tf(
                    "pipeline.extracting_zip",
                    &[
                        ("pkg", &zip_info.pkg.candidate.filename),
                        ("rap", zip_info.rap.as_ref().map_or("—", |r| r.candidate.filename.as_str())),
                    ],
                ),
                None,
            );
            let files = zip_import::extract_selected(
                zip_info,
                &zip_temp,
                cancel,
                |done, total, name| {
                    if let Ok(mut s) = state.lock() {
                        s.progress = 0.04 + 0.14 * (done as f32 / total.max(1) as f32);
                        s.detail = crate::i18n::tf(
                            "pipeline.unzip",
                            &[
                                ("name", name),
                                ("done", &format!("{:.1}", done as f64 / (1024.0 * 1024.0))),
                                ("total", &format!("{:.1}", total as f64 / (1024.0 * 1024.0))),
                            ],
                        );
                    }
                },
            )?;
            (
                files.pkg,
                files.rap,
                files.unlock,
                platform::display_path(&zip_info.zip_path),
                "ZIP".to_string(),
            )
        }
    };

    check_cancelled(cancel)?;
    push_step(
        state,
        logger,
        LogCategory::Import,
        PipelineStage::InputValidation,
        0.20,
        crate::i18n::tf("pipeline.validating_pkg", &[("path", &display_source_path)]),
        None,
    );
    let mut pkg_file = platform::open_source(&source_path)
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    if let Some(edition) = prepare::unlock_target(&mut pkg_file).map_err(prep_err)? {
        let spec = crate::catalog::find_by_title_id(edition.title_id)
            .ok_or_else(|| crate::i18n::tf("pipeline.unsupported_ver", &[("id", edition.title_id)]))?;
        let detail = crate::i18n::tf("pipeline.unlocking", &[("game", &spec.edition_name())]);
        push_step(state, logger, LogCategory::Import, PipelineStage::LicenseValidation, 0.5, detail, None);
        let rap = rap_path.as_deref().ok_or_else(|| crate::i18n::t("rap.missing"))?;
        let record = unlock_installed(req, spec, &mut pkg_file, &read_rap(rap, spec, logger)?, &keys)?;
        push_step(state, logger, LogCategory::Import, PipelineStage::Completed, 1.0, crate::i18n::t("pipeline.unlocked"), None);
        return Ok(record);
    }
    let insp = prepare::inspect_pkg_file(&mut pkg_file, Some(&keys)).map_err(prep_err)?;
    let spec = find_by_content_id(insp.spec.content_id)
        .ok_or_else(|| {
            crate::i18n::tf(
                "pipeline.unsupported_ver",
                &[("id", &insp.contents.header.content_id)],
            )
        })?;
    push_step(
        state,
        logger,
        LogCategory::Import,
        PipelineStage::GameIdentification,
        0.24,
        crate::i18n::tf(
            "pipeline.detected",
            &[
                ("title", &insp.title),
                ("tid", spec.title_id),
                ("cid", spec.content_id),
                ("ver", &insp.app_version),
            ],
        ),
        None,
    );

    req.paths
        .ensure_game_dirs(spec.title_id)
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    let import_log = req.paths.game_logs_dir(spec.title_id).join("import.log");

    check_cancelled(cancel)?;
    let rap_name = rap_path.as_deref().and_then(Path::file_name).and_then(|n| n.to_str()).unwrap_or_default().to_string();
    let rap_bytes = match &rap_path {
        Some(path) => {
            push_step(
                state,
                logger,
                LogCategory::Import,
                PipelineStage::LicenseValidation,
                0.28,
                crate::i18n::tf("pipeline.rap_validate", &[("name", &rap_name)]),
                Some(&import_log),
            );
            Some(read_rap(path, spec, logger)?)
        }
        None if spec.is_trial() => None,
        None => return Err(crate::i18n::t("rap.missing")),
    };
    // In a trial edition the licence is of the package that unlocks it, not of the game.
    let (game_rap, unlock_rap) = if spec.is_trial() { (None, rap_bytes) } else { (rap_bytes, None) };
    let license_dir = req.paths.game_license_dir(spec.title_id);
    if let Some(bytes) = game_rap {
        fs::write(license_dir.join(spec.expected_rap_filename), bytes)
            .map_err(|e| crate::i18n::tf("pipeline.rap_store", &[("err", &e.to_string())]))?;
    }

    let source_sha256 = sha256_file(&source_path)?;

    let staging_dir = req.paths.game_staging_dir(spec.title_id);
    if staging_dir.exists() {
        fs::remove_dir_all(&staging_dir)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    }
    cleanup.track(staging_dir.clone());
    let layout = OutputLayout {
        ps3_game_dir: prepared::vfs_root(&staging_dir).join("PS3_GAME"),
        elf_path: prepared::elf_path(&staging_dir),
        hdd0_dir: prepared::state_dir(&staging_dir).join("dev_hdd0"),
        // Android denies hard links, and a second copy of data.cpk wastes phone storage.
        cpk: if platform::HANDHELD {
            CpkPlacement::MoveAndSymlink
        } else {
            CpkPlacement::HardLinkOrCopy
        },
    };

    let mut last_stage = None;
    let game = prepare::prepare_file(
            &mut pkg_file,
            game_rap.as_ref(),
            &rap_name,
            Some(&keys),
            &layout,
            cancel,
            |st, frac, detail| {
                let stage = match st {
                    Stage::Validating => PipelineStage::LicenseValidation,
                    Stage::DecryptingEboot => PipelineStage::DecryptingSelf,
                    Stage::Extracting => PipelineStage::ExtractingOrStaging,
                    Stage::Installing | Stage::Done => PipelineStage::RuntimeConfiguration,
                };
                let overall = 0.30 + 0.55 * frac;
                if last_stage != Some(st) {
                    last_stage = Some(st);
                    push_step(
                        state,
                        logger,
                        LogCategory::Recomp,
                        stage,
                        overall,
                        detail.to_string(),
                        Some(&import_log),
                    );
                } else if let Ok(mut s) = state.lock() {
                    s.progress = overall;
                    s.detail = format!("{}: {}", stage.label_pt(), detail);
                }
            },
        )
        .map_err(|e| {
            if e.kind == sonic4_prep::error::ErrorKind::Cancelled {
                crate::i18n::t("pipeline.cancelled_user")
            } else {
                prep_err(e)
            }
        })?;
    if let (Some(package), Some(rap)) = (&unlock_path, &unlock_rap) {
        let mut package = platform::open_source(package)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        install_unlock(&mut package, rap, &keys, spec, &layout.hdd0_dir)?;
        copy_unlock(spec, &exdata(&layout.hdd0_dir), &license_dir);
    }
    let licensed = !spec.is_trial() || unlock_path.is_some() || copy_unlock(spec, &license_dir, &exdata(&layout.hdd0_dir));
    push_step(
        state,
        logger,
        LogCategory::Recomp,
        PipelineStage::DecryptingSelf,
        0.86,
        crate::i18n::tf(
            "pipeline.eboot_ok",
            &[
                ("head", &game.elf_sha256[..12]),
                ("tail", &game.elf_sha256[game.elf_sha256.len() - 8..]),
                ("rev", &format!("{:04X}", game.self_key_revision)),
            ],
        ),
        Some(&import_log),
    );

    check_cancelled(cancel)?;
    let runtime_src = req.toolchain.runtime_for(spec.title_id).ok_or_else(|| {
        #[cfg(target_os = "windows")]
        let name = "ps3-native-module.exe";
        #[cfg(all(target_os = "linux", not(switch)))]
        let name = "ps3-native";
        #[cfg(target_os = "android")]
        let name = "libmain.so";
        #[cfg(switch)]
        let name = "sonic4-game.nro";
        #[cfg(not(any(target_os = "windows", target_os = "linux", target_os = "android", switch)))]
        let name = "runtime";
        let edition = if spec.title_id == crate::catalog::default_title().title_id { String::new() } else { format!(" ({})", spec.title_id) };
        crate::i18n::tf("pipeline.runtime_missing", &[("name", &format!("{name}{edition}"))])
    })?;
    let runtime_src_sha = sha256_file(runtime_src)?.to_ascii_uppercase();
    #[cfg(not(any(target_os = "android", switch)))]
    copy_runtime(runtime_src, &staging_dir.join("runtime"))?;
    #[cfg(target_os = "windows")]
    let runtime_label = "Runtime Windows x64";
    #[cfg(all(target_os = "linux", not(switch)))]
    let runtime_label = "Runtime Linux x64";
    #[cfg(target_os = "android")]
    let runtime_label = "Runtime Android ARM64";
    #[cfg(switch)]
    let runtime_label = "Runtime Nintendo Switch";
    #[cfg(not(any(target_os = "windows", target_os = "linux", target_os = "android", switch)))]
    let runtime_label = "Runtime";
    push_step(
        state,
        logger,
        LogCategory::Recomp,
        PipelineStage::RuntimeConfiguration,
        0.90,
        crate::i18n::tf(
            "pipeline.runtime_ok",
            &[("label", runtime_label), ("hash", &runtime_src_sha[..12])],
        ),
        Some(&import_log),
    );

    let final_prepared = req.paths.game_prepared_dir(spec.title_id);
    check_cancelled(cancel)?;
    push_step(
        state,
        logger,
        LogCategory::Recomp,
        PipelineStage::FinalValidation,
        0.96,
        crate::i18n::t("pipeline.activating"),
        Some(&import_log),
    );
    #[cfg(any(target_os = "android", switch))]
    {
        let marker = serde_json::to_string_pretty(&game).unwrap_or_default();
        prepared::activate_android(&staging_dir, &final_prepared, spec.title_id, &marker)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    }
    #[cfg(not(any(target_os = "android", switch)))]
    activate_desktop(req, spec.title_id, &staging_dir, &final_prepared)?;
    let zip_temp = req.paths.game_root(spec.title_id).join("_zip_staging");
    if zip_temp.exists() {
        let _ = fs::remove_dir_all(&zip_temp);
    }
    cleanup.disarm();

    let final_ps3_game = prepared::vfs_root(&final_prepared).join("PS3_GAME");
    let art = |name: &str| {
        let p = final_ps3_game.join(name);
        p.is_file().then(|| p.to_string_lossy().to_string())
    };
    let build_identity = if !spec.promoted_runtime_sha256.is_empty()
        && runtime_src_sha.eq_ignore_ascii_case(spec.promoted_runtime_sha256)
    {
        crate::i18n::tf(
            "pipeline.build_verified",
            &[("ver", env!("CARGO_PKG_VERSION"))],
        )
    } else {
        format!("custom-{}", &runtime_src_sha[..12])
    };

    let record = InstalledGameRecord {
        title_id: spec.title_id.to_string(),
        content_id: spec.content_id.to_string(),
        title: spec.display_title.to_string(),
        region: spec.region,
        app_version: game.app_version.clone(),
        source_path: display_source_path,
        source_kind: display_source_kind,
        source_sha256,
        rap_filename: licensed.then(|| spec.expected_rap_filename.to_string()),
        rap_valid: licensed,
        prepared_dir: final_prepared.to_string_lossy().to_string(),
        elf_path: prepared::elf_path(&final_prepared).to_string_lossy().to_string(),
        elf_sha256: game.elf_sha256.clone(),
        #[cfg(any(target_os = "android", switch))]
        runtime_exe_path: runtime_src.to_string_lossy().to_string(),
        #[cfg(not(any(target_os = "android", switch)))]
        runtime_exe_path: final_prepared
            .join("runtime")
            .join(RUNTIME_NAME)
            .to_string_lossy()
            .to_string(),
        runtime_exe_sha256: runtime_src_sha,
        vfs_root: prepared::vfs_root(&final_prepared).to_string_lossy().to_string(),
        state_dir: prepared::state_dir(&final_prepared).to_string_lossy().to_string(),
        build_identity,
        prepared_at: Local::now().format("%Y-%m-%d %H:%M:%S").to_string(),
        status: GameInstallStatus::PreparedReady,
        last_error: None,
        icon_path: art("ICON0.PNG"),
        pic1_path: art("PIC1.PNG"),
    };
    if let Ok(json) = serde_json::to_string_pretty(&record) {
        let _ = fs::write(final_prepared.join("manifest.json"), json);
    }
    push_step(
        state,
        logger,
        LogCategory::Import,
        PipelineStage::Completed,
        1.0,
        crate::i18n::t("pipeline.ready"),
        Some(&import_log),
    );
    Ok(record)
}

#[cfg(not(any(target_os = "android", switch)))]
fn copy_dir_recursive(src: &Path, dst: &Path) -> Result<(), String> {
    fs::create_dir_all(dst).map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    let rd = fs::read_dir(src).map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    for entry in rd {
        let entry = entry.map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        let ty = entry
            .file_type()
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        let from = entry.path();
        let to = dst.join(entry.file_name());
        if ty.is_dir() {
            copy_dir_recursive(&from, &to)?;
        } else if ty.is_file() {
            fs::copy(&from, &to)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        }
    }
    Ok(())
}
