//! GitHub update checks for the Windows launcher.
//!
//! Network work runs off the UI thread. Automatic checks are single-flight and
//! reuse a short-lived cache so opening the launcher repeatedly does not hammer
//! the unauthenticated GitHub API (60 requests/hour).

#[cfg_attr(any(target_os = "android", switch), allow(dead_code))] // Android installs one APK
mod archive;
#[cfg(any(switch, test))]
mod card;
mod checksum;
pub(crate) mod github;
mod http;
pub mod install;
pub mod platform;
mod version;

use crate::config::UpdateSettings;
use crate::logging::{AppLogger, LogCategory};
#[cfg(not(any(target_os = "android", switch)))]
use crate::updater::archive::PackageFile;
use crate::updater::checksum::{
    expected_sha256, integrity_of, lookup_sums, parse_sha256sums, sha256_file, Integrity,
};
use crate::updater::github::{
    evaluate_releases, format_published, DecisionKind, ReleaseOffer, UpdateDecision,
};
use crate::updater::http::{download_file, https_get, HttpResponse, NetError, USER_AGENT};
use crate::updater::install::ApplyResult;
#[cfg(not(any(target_os = "android", switch)))]
use crate::updater::install::spawn_helper;
use crate::updater::version::SemVer;
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};

const CACHE_SCHEMA: u32 = 1;
const STARTUP_DELAY: Duration = Duration::from_millis(1500);
const CACHE_FRESH: Duration = Duration::from_secs(10 * 60);
const PERIODIC: Duration = Duration::from_secs(4 * 60 * 60);
const RETRY_AFTER_FAILURE: Duration = Duration::from_secs(15 * 60);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum UpdateStatus {
    Idle,
    Checking,
    UpToDate,
    UpdateAvailable,
    Downloading,
    Verifying,
    Installing,
    Completed,
    Failed,
    Unavailable,
}

#[derive(Debug, Clone)]
pub struct Progress {
    pub received: u64,
    pub total: Option<u64>,
}

#[derive(Debug, Clone)]
pub struct UpdateSnapshot {
    pub status: UpdateStatus,
    pub status_line: String,
    pub detail: String,
    pub installed: String,
    pub installed_note: String,
    pub latest_version: String,
    pub latest_title: String,
    pub latest_notes: String,
    pub published_label: String,
    pub html_url: String,
    pub experimental: bool,
    pub replaces_stable: bool,
    pub asset_ready: bool,
    pub checksum_note: String,
    pub checksum_unverified: bool,
    pub last_checked: String,
    pub progress: Option<Progress>,
    pub skipped_prerelease: String,
}

impl Default for UpdateSnapshot {
    fn default() -> Self {
        Self {
            status: UpdateStatus::Idle,
            status_line: crate::i18n::t("updates.st_checking"),
            detail: String::new(),
            installed: env!("CARGO_PKG_VERSION").to_string(),
            installed_note: String::new(),
            latest_version: String::new(),
            latest_title: String::new(),
            latest_notes: String::new(),
            published_label: String::new(),
            html_url: String::new(),
            experimental: false,
            replaces_stable: false,
            asset_ready: false,
            checksum_note: String::new(),
            checksum_unverified: false,
            last_checked: String::new(),
            progress: None,
            skipped_prerelease: String::new(),
        }
    }
}

struct Shared {
    snapshot: UpdateSnapshot,
    body: Option<String>,
    etag: Option<String>,
    evaluated_prerelease: bool,
    exit_requested: bool,
    toast: Option<(String, bool)>,
    offer: Option<ReleaseOffer>,
    schedule_retry: bool,
}

#[derive(Serialize, Deserialize)]
struct UpdateCache {
    schema: u32,
    checked_at: String,
    etag: Option<String>,
    body: String,
    allow_prerelease: bool,
}

pub struct UpdateController {
    shared: Arc<Mutex<Shared>>,
    busy: Arc<AtomicBool>,
    cancel: Arc<AtomicBool>,
    updates_dir: PathBuf,
    install_dir: PathBuf,
    installed: SemVer,
    created: Instant,
    auto_armed: bool,
    next_check: Option<Instant>,
    pub confirm_experimental: bool,
    pub confirm_unverified: bool,
}

impl UpdateController {
    pub fn new(updates_dir: PathBuf, install_dir: PathBuf, settings: &UpdateSettings) -> Self {
        // An installation that was interrupted ends before anything else.
        #[cfg(switch)]
        let install_dir = {
            let _ = install_dir;
            let root = PathBuf::from(crate::platform::switch::ROOT);
            if let Some(result) = card::resume(&updates_dir, &root) {
                let _ = install::write_result(&updates_dir.join("last_result.json"), &result);
            }
            root
        };
        let (installed, note) = resolve_installed(&install_dir);
        let mut snapshot = UpdateSnapshot {
            installed: installed.display(),
            installed_note: note,
            status_line: if settings.automatic_checks {
                crate::i18n::t("updates.st_checking")
            } else {
                crate::i18n::t("updates.auto_off")
            },
            ..UpdateSnapshot::default()
        };
        let mut body = None;
        let mut etag = None;
        let mut offer = None;
        let mut evaluated = settings.include_prereleases;
        let mut next_check = Some(Instant::now() + STARTUP_DELAY);
        if let Some(cache) = load_cache(&updates_dir.join("cache.json")) {
            if let Ok(decision) =
                evaluate_releases(&cache.body, &installed, settings.include_prereleases)
            {
                apply_decision(&mut snapshot, &decision, &cache.checked_at);
                offer = decision.release;
                body = Some(cache.body);
                etag = cache.etag;
                evaluated = settings.include_prereleases;
                if cache_age(&cache.checked_at).unwrap_or(CACHE_FRESH) < CACHE_FRESH {
                    next_check = Some(Instant::now() + PERIODIC);
                }
            }
        }
        if let Some(result) = install::read_result(&updates_dir.join("last_result.json")) {
            apply_result(&mut snapshot, &result);
            let _ = fs::remove_file(updates_dir.join("last_result.json"));
        }
        Self {
            shared: Arc::new(Mutex::new(Shared {
                snapshot,
                body,
                etag,
                evaluated_prerelease: evaluated,
                exit_requested: false,
                toast: None,
                offer,
                schedule_retry: false,
            })),
            busy: Arc::new(AtomicBool::new(false)),
            cancel: Arc::new(AtomicBool::new(false)),
            updates_dir,
            install_dir,
            installed,
            created: Instant::now(),
            auto_armed: false,
            next_check,
            confirm_experimental: false,
            confirm_unverified: false,
        }
    }

    pub fn snapshot(&self) -> UpdateSnapshot {
        self.shared
            .lock()
            .map(|g| g.snapshot.clone())
            .unwrap_or_default()
    }

    pub fn take_toast(&mut self) -> Option<(String, bool)> {
        self.shared.lock().ok().and_then(|mut g| g.toast.take())
    }

    pub fn exit_requested(&self) -> bool {
        self.shared
            .lock()
            .map(|g| g.exit_requested)
            .unwrap_or(false)
    }

    pub fn tick(&mut self, settings: &UpdateSettings, logger: &AppLogger) {
        if crate::platform::hosted_by_recomplauncher() {
            return;
        }
        self.recompute_if_channel_changed(settings);
        if let Ok(mut guard) = self.shared.lock() {
            if guard.schedule_retry {
                guard.schedule_retry = false;
                self.next_check = Some(Instant::now() + RETRY_AFTER_FAILURE);
            }
        }
        if !settings.automatic_checks {
            return;
        }
        let due = self
            .next_check
            .map(|t| Instant::now() >= t)
            .unwrap_or(false);
        if !self.auto_armed {
            if self.created.elapsed() >= STARTUP_DELAY && due {
                self.auto_armed = true;
                self.start_check(settings, logger, false);
            }
            return;
        }
        if due {
            self.start_check(settings, logger, false);
        }
    }

    pub fn check_now(&mut self, settings: &UpdateSettings, logger: &AppLogger) {
        if crate::platform::hosted_by_recomplauncher() {
            return;
        }
        self.start_check(settings, logger, true);
    }

    pub fn cancel_download(&self) {
        self.cancel.store(true, Ordering::Relaxed);
    }

    pub fn notification_visible(&self, settings: &UpdateSettings) -> bool {
        if crate::platform::hosted_by_recomplauncher() {
            return false;
        }
        let snap = self.snapshot();
        if snap.status != UpdateStatus::UpdateAvailable || snap.latest_version.is_empty() {
            return false;
        }
        let tagged = format!("v{}", snap.latest_version);
        match settings.dismissed_tag.as_deref() {
            Some(tag) if tag == snap.latest_version || tag == tagged => false,
            _ => true,
        }
    }

    pub fn dismiss_tag(&self) -> Option<String> {
        let snap = self.snapshot();
        if snap.latest_version.is_empty() {
            None
        } else {
            Some(format!("v{}", snap.latest_version))
        }
    }

    pub fn start_install(
        &mut self,
        settings: &UpdateSettings,
        logger: &AppLogger,
        game_running: bool,
    ) -> Result<(), String> {
        if crate::platform::hosted_by_recomplauncher() {
            return Err(crate::i18n::t("updates.hosted"));
        }
        if game_running {
            return Err(crate::i18n::t("updates.err_game_running"));
        }
        let offer = self.shared.lock().ok().and_then(|g| g.offer.clone());
        let Some(offer) = offer else {
            return Err(crate::i18n::t("updates.err_none"));
        };
        if offer.replaces_stable && !self.confirm_experimental {
            return Err(crate::i18n::t("updates.err_exp"));
        }
        if offer.asset.is_none() {
            return Err(crate::i18n::t("updates.err_zip"));
        }
        let unverified =
            offer.asset.as_ref().and_then(|a| a.sha256).is_none() && offer.sums.is_none();
        if unverified && !self.confirm_unverified {
            return Err(crate::i18n::t("updates.err_checksum"));
        }
        if self.busy.load(Ordering::Acquire) {
            return Err(crate::i18n::t("updates.err_busy"));
        }
        let _ = settings;
        self.cancel.store(false, Ordering::Relaxed);
        if !self
            .busy
            .compare_exchange(false, true, Ordering::AcqRel, Ordering::Acquire)
            .is_ok()
        {
            return Err(crate::i18n::t("updates.err_busy"));
        }
        self.set_status(
            UpdateStatus::Downloading,
            &crate::i18n::t("updates.st_downloading"),
            &crate::i18n::t("updates.dl_started"),
        );
        let shared = Arc::clone(&self.shared);
        let cancel = Arc::clone(&self.cancel);
        let busy = Arc::clone(&self.busy);
        let updates = self.updates_dir.clone();
        let install = self.install_dir.clone();
        let logger = logger.clone();
        let allow_unverified = self.confirm_unverified;
        thread::spawn(move || {
            let outcome = download_and_stage(
                &offer,
                &updates,
                &install,
                &cancel,
                &shared,
                allow_unverified,
                &logger,
            );
            if let Ok(mut guard) = shared.lock() {
                match outcome {
                    Ok(()) => {
                        guard.snapshot.status = UpdateStatus::Installing;
                        guard.snapshot.status_line = crate::i18n::t("updates.st_installing");
                        if crate::platform::IS_ANDROID {
                            // The user may still decline in the system dialog, so offer it again.
                            guard.snapshot.status = UpdateStatus::UpdateAvailable;
                            guard.snapshot.status_line = crate::i18n::t("updates.available_line");
                            guard.snapshot.detail = crate::i18n::t("updates.android_confirm");
                            guard.snapshot.progress = None;
                        } else {
                            guard.snapshot.detail = crate::i18n::t("updates.install_close");
                            #[cfg(switch)]
                            crate::platform::switch::restart_launcher();
                            guard.exit_requested = !crate::platform::IS_SWITCH;
                        }
                    }
                    Err(message) => {
                        let cancelled = message == crate::i18n::t("updates.dl_cancelled")
                            || message.to_ascii_lowercase().contains("cancel");
                        if cancelled {
                            if let Some(offer) = guard.offer.clone() {
                                fill_offer(&mut guard.snapshot, &offer);
                                guard.snapshot.status = UpdateStatus::UpdateAvailable;
                                guard.snapshot.status_line = crate::i18n::t("updates.available_line");
                            }
                            guard.snapshot.detail = crate::i18n::t("updates.dl_cancelled");
                            guard.snapshot.progress = None;
                        } else {
                            guard.snapshot.status = UpdateStatus::Failed;
                            guard.snapshot.status_line = crate::i18n::t("updates.st_failed");
                            guard.snapshot.detail = message.clone();
                            guard.snapshot.progress = None;
                        }
                        guard.toast = Some((guard.snapshot.detail.clone(), !cancelled));
                    }
                }
            }
            busy.store(false, Ordering::Release);
        });
        Ok(())
    }

    fn recompute_if_channel_changed(&mut self, settings: &UpdateSettings) {
        let mut guard = match self.shared.lock() {
            Ok(g) => g,
            Err(_) => return,
        };
        if guard.evaluated_prerelease == settings.include_prereleases {
            return;
        }
        let Some(body) = guard.body.clone() else {
            guard.evaluated_prerelease = settings.include_prereleases;
            return;
        };
        let checked = guard.snapshot.last_checked.clone();
        if let Ok(decision) =
            evaluate_releases(&body, &self.installed, settings.include_prereleases)
        {
            apply_decision(&mut guard.snapshot, &decision, &checked);
            guard.offer = decision.release;
            guard.evaluated_prerelease = settings.include_prereleases;
        }
    }

    fn start_check(&mut self, settings: &UpdateSettings, logger: &AppLogger, manual: bool) {
        if self.busy.load(Ordering::Acquire) {
            return;
        }
        if !manual {
            if let Ok(guard) = self.shared.lock() {
                if let Some(age) = cache_age_from_label(&guard.snapshot.last_checked) {
                    if age < CACHE_FRESH
                        && guard.snapshot.status != UpdateStatus::Idle
                        && guard.snapshot.status != UpdateStatus::Failed
                    {
                        self.next_check = Some(Instant::now() + PERIODIC);
                        self.auto_armed = true;
                        return;
                    }
                }
            }
        }
        if self
            .busy
            .compare_exchange(false, true, Ordering::AcqRel, Ordering::Acquire)
            .is_err()
        {
            return;
        }
        self.set_status(
            UpdateStatus::Checking,
            &crate::i18n::t("updates.st_checking"),
            &crate::i18n::t("updates.checking_github"),
        );
        self.next_check = Some(Instant::now() + PERIODIC);
        let shared = Arc::clone(&self.shared);
        let busy = Arc::clone(&self.busy);
        let updates = self.updates_dir.clone();
        let installed = self.installed.clone();
        let allow_pre = settings.include_prereleases;
        let logger = logger.clone();
        let etag = self.shared.lock().ok().and_then(|g| g.etag.clone());
        thread::spawn(move || {
            let result = fetch_decision(&installed, allow_pre, etag.as_deref(), &updates);
            if let Ok(mut guard) = shared.lock() {
                match result {
                    Ok(Fetched {
                        decision,
                        body,
                        etag,
                        checked_at,
                    }) => {
                        apply_decision(&mut guard.snapshot, &decision, &checked_at);
                        guard.offer = decision.release.clone();
                        guard.body = Some(body);
                        guard.etag = etag;
                        guard.evaluated_prerelease = allow_pre;
                        if decision.kind == DecisionKind::UpdateAvailable {
                            let tag = decision
                                .release
                                .as_ref()
                                .map(|r| r.tag.clone())
                                .unwrap_or_default();
                            guard.toast = Some((
                                crate::i18n::tf("updates.available_tag", &[("tag", &tag)]),
                                false,
                            ));
                        }
                        logger.info(
                            LogCategory::Launcher,
                            crate::i18n::tf(
                                "updates.log_status",
                                &[("line", &guard.snapshot.status_line)],
                            ),
                        );
                    }
                    Err(err) => {
                        let (line, detail) = failure_text(&err);
                        guard.snapshot.status = UpdateStatus::Unavailable;
                        guard.snapshot.status_line = line.clone();
                        guard.snapshot.detail = detail;
                        guard.snapshot.progress = None;
                        logger.warn(
                            LogCategory::Launcher,
                            crate::i18n::tf(
                                "updates.log_status_err",
                                &[("line", &line), ("err", &err.to_string())],
                            ),
                        );
                        guard.schedule_retry = true;
                    }
                }
            }
            busy.store(false, Ordering::Release);
        });
        if !manual {
            self.auto_armed = true;
        }
    }

    fn set_status(&self, status: UpdateStatus, line: &str, detail: &str) {
        if let Ok(mut guard) = self.shared.lock() {
            guard.snapshot.status = status;
            guard.snapshot.status_line = line.to_string();
            guard.snapshot.detail = detail.to_string();
        }
    }
}

struct Fetched {
    decision: UpdateDecision,
    body: String,
    etag: Option<String>,
    checked_at: String,
}

fn fetch_decision(
    installed: &SemVer,
    allow_pre: bool,
    etag: Option<&str>,
    updates_dir: &Path,
) -> Result<Fetched, NetError> {
    let _ = fs::create_dir_all(updates_dir);
    let mut headers = vec![
        ("Accept", "application/vnd.github+json"),
        ("X-GitHub-Api-Version", "2022-11-28"),
        ("User-Agent", USER_AGENT),
    ];
    let etag_owned = etag.unwrap_or("").to_string();
    if !etag_owned.is_empty() {
        headers.push(("If-None-Match", etag_owned.as_str()));
    }
    let response = https_get(&github::releases_api_url(), &headers, 2_000_000, 20_000)?;
    let checked_at = chrono::Utc::now().to_rfc3339();
    if response.status == 304 {
        let cache = load_cache(&updates_dir.join("cache.json")).ok_or(NetError::Unavailable {
            status: Some(304),
            detail: "cache missing".into(),
        })?;
        let decision = evaluate_releases(&cache.body, installed, allow_pre).map_err(|e| {
            NetError::Unavailable {
                status: Some(304),
                detail: e.0,
            }
        })?;
        return Ok(Fetched {
            decision,
            body: cache.body,
            etag: cache.etag,
            checked_at,
        });
    }
    let etag = response_etag(&response);
    let status = response.status;
    let body = String::from_utf8(response.body).map_err(|_| NetError::Unavailable {
        status: Some(status),
        detail: crate::i18n::t("net.not_utf8"),
    })?;
    let decision =
        evaluate_releases(&body, installed, allow_pre).map_err(|e| NetError::Unavailable {
            status: Some(status),
            detail: e.0,
        })?;
    let _ = save_cache(
        &updates_dir.join("cache.json"),
        &UpdateCache {
            schema: CACHE_SCHEMA,
            checked_at: checked_at.clone(),
            etag: etag.clone(),
            body: body.clone(),
            allow_prerelease: allow_pre,
        },
    );
    Ok(Fetched {
        decision,
        body,
        etag,
        checked_at,
    })
}

fn response_etag(response: &HttpResponse) -> Option<String> {
    response
        .headers
        .iter()
        .find(|(k, _)| k.eq_ignore_ascii_case("etag"))
        .map(|(_, v)| v.clone())
}

fn download_and_stage(
    offer: &ReleaseOffer,
    updates: &Path,
    install: &Path,
    cancel: &AtomicBool,
    shared: &Arc<Mutex<Shared>>,
    allow_unverified: bool,
    logger: &AppLogger,
) -> Result<(), String> {
    let asset = offer
        .asset
        .as_ref()
        .ok_or_else(|| crate::i18n::t("updates.zip_missing"))?;
    if !github::is_trusted_download_url(&asset.url) {
        return Err(crate::i18n::t("updates.dl_unsafe"));
    }
    let downloads = updates.join("downloads");
    let partial = downloads.join(format!("{}.partial", asset.name));
    let final_zip = downloads.join(&asset.name);
    let _ = fs::remove_file(&partial);
    let progress_state = Arc::clone(shared);
    let mut progress = move |received: u64, total: Option<u64>| {
        if let Ok(mut guard) = progress_state.lock() {
            guard.snapshot.status = UpdateStatus::Downloading;
            guard.snapshot.status_line = crate::i18n::t("updates.st_downloading");
            guard.snapshot.progress = Some(Progress { received, total });
            let pct = total
                .filter(|t| *t > 0)
                .map(|t| received.saturating_mul(100) / t);
            guard.snapshot.detail = match (pct, total) {
                (Some(p), Some(t)) => crate::i18n::tf(
                    "updates.dl_progress_pct",
                    &[
                        ("pct", &p.to_string()),
                        ("got", &format_bytes(received)),
                        ("total", &format_bytes(t)),
                    ],
                ),
                (_, Some(t)) => crate::i18n::tf(
                    "updates.dl_progress_of",
                    &[
                        ("got", &format_bytes(received)),
                        ("total", &format_bytes(t)),
                    ],
                ),
                _ => crate::i18n::tf(
                    "updates.dl_progress_got",
                    &[("got", &format_bytes(received))],
                ),
            };
        }
    };
    download_file(
        &asset.url,
        &partial,
        &[
            ("Accept", "application/octet-stream"),
            ("User-Agent", USER_AGENT),
        ],
        cancel,
        &mut progress,
    )
    .map_err(|e| net_to_user(&e))?;
    if cancel.load(Ordering::Relaxed) {
        let _ = fs::remove_file(&partial);
        return Err(crate::i18n::t("updates.dl_cancelled"));
    }
    let _ = fs::rename(&partial, &final_zip);

    if let Ok(mut guard) = shared.lock() {
        guard.snapshot.status = UpdateStatus::Verifying;
        guard.snapshot.status_line = crate::i18n::t("updates.st_verifying");
        guard.snapshot.detail = crate::i18n::t("updates.verifying_detail");
        guard.snapshot.progress = None;
    }

    let sums_entry = match &offer.sums {
        Some(sums) if github::is_trusted_download_url(&sums.url) => {
            let sums_path = downloads.join("SHA256SUMS.txt");
            let mut ignored = |_: u64, _: Option<u64>| {};
            match download_file(
                &sums.url,
                &sums_path,
                &[("User-Agent", USER_AGENT)],
                cancel,
                &mut ignored,
            ) {
                Ok(()) => {
                    let text = fs::read_to_string(&sums_path).unwrap_or_default();
                    lookup_sums(&parse_sha256sums(&text), &asset.name)
                }
                Err(NetError::Cancelled) => return Err(crate::i18n::t("updates.dl_cancelled")),
                Err(_) => None,
            }
        }
        _ => None,
    };

    let expected = match expected_sha256(asset, sums_entry) {
        Err(_) => {
            let _ = fs::remove_file(&final_zip);
            return Err(
                crate::i18n::t("updates.digest_mismatch"),
            );
        }
        Ok(value) => value,
    };
    let actual = sha256_file(&final_zip)
        .map_err(|e| crate::i18n::tf("updates.zip_read", &[("err", &e.to_string())]))?;
    match integrity_of(actual, expected) {
        Integrity::Verified => {}
        Integrity::Mismatch => {
            let _ = fs::remove_file(&final_zip);
            return Err(crate::i18n::tf(
                "updates.sha_mismatch",
                &[
                    (
                        "expected",
                        &expected.map(hex::encode).unwrap_or_default(),
                    ),
                    ("actual", &hex::encode(actual)),
                ],
            ));
        }
        Integrity::Conflict => {
            let _ = fs::remove_file(&final_zip);
            return Err(crate::i18n::t("updates.checksum_conflict"));
        }
        Integrity::Missing => {
            if !allow_unverified {
                let _ = fs::remove_file(&final_zip);
                return Err(crate::i18n::t("updates.no_sha_block"));
            }
            logger.warn(
                LogCategory::Launcher,
                crate::i18n::t("updates.log_unverified"),
            );
        }
    }

    // Android replaces the app itself: the system installer asks the user and restarts it.
    #[cfg(target_os = "android")]
    {
        let _ = install;
        return crate::platform::android::install_apk(&final_zip);
    }
    #[cfg(switch)]
    {
        let files = card::stage(&final_zip, updates, crate::platform::switch::ROOT)?;
        card::commit(updates, &files)?;
        let result = card::resume(updates, install);
        let _ = fs::remove_file(&final_zip);
        return match result {
            Some(result) if !result.ok => Err(crate::i18n::tf("pipeline.error", &[("err", &result.message)])),
            result => {
                if let Some(result) = result {
                    let _ = install::write_result(&updates.join("last_result.json"), &result);
                }
                Ok(())
            }
        };
    }
    #[cfg(not(any(target_os = "android", switch)))]
    stage_desktop(offer, updates, install, &final_zip, logger)
}

#[cfg(not(any(target_os = "android", switch)))]
fn stage_desktop(
    offer: &ReleaseOffer,
    updates: &Path,
    install: &Path,
    final_zip: &Path,
    logger: &AppLogger,
) -> Result<(), String> {
    let kind = crate::updater::platform::detect();
    let staging = updates.join("staging");
    let stamp = chrono::Local::now().format("%Y%m%d-%H%M%S").to_string();
    let backup = updates.join("backup").join(&stamp);
    let manifest = updates.join("manifest.json");
    let current = std::env::current_exe().map_err(|e| e.to_string())?;
    let helper = updates.join("helper").join(if cfg!(windows) {
        "Sonic4RecompUpdater.exe"
    } else {
        "Sonic4RecompUpdater"
    });
    let result = updates.join("last_result.json");

    match kind {
        crate::updater::platform::InstallKind::LinuxDeb
        | crate::updater::platform::InstallKind::LinuxRpm => {
            apply_package_manager_update(kind, final_zip)?;
        }
        crate::updater::platform::InstallKind::LinuxAppImage => {
            let target = crate::updater::platform::appimage_path()
                .ok_or_else(|| "AppImage path is unavailable".to_string())?;
            install::replace_file_after_exit(&current, &helper, final_zip, &target, &backup, &result)
                .map_err(|e| crate::i18n::tf("updates.helper_fail", &[("err", &e.to_string())]))?;
        }
        crate::updater::platform::InstallKind::WindowsInstalled => {
            install::launch_windows_setup_after_exit(&current, &helper, final_zip, &result)
                .map_err(|e| crate::i18n::tf("updates.helper_fail", &[("err", &e.to_string())]))?;
        }
        crate::updater::platform::InstallKind::LinuxPortable => {
            let files: Vec<PackageFile> = archive::inspect_and_extract_tar_gz(
                final_zip,
                &staging,
                &offer.version.display(),
            )
            .map_err(|e| {
                let _ = fs::remove_dir_all(&staging);
                e.0
            })?;
            install::write_manifest(&manifest, &files).map_err(|e| e.to_string())?;
            spawn_helper(
                &current, &helper, &staging, install, &backup, &manifest, &result,
            )
            .map_err(|e| crate::i18n::tf("updates.helper_fail", &[("err", &e.to_string())]))?;
        }
        crate::updater::platform::InstallKind::AndroidApk | crate::updater::platform::InstallKind::SwitchCard => {
            return Err(crate::i18n::t("updates.zip_missing"));
        }
        crate::updater::platform::InstallKind::WindowsPortable => {
            let files: Vec<PackageFile> =
                archive::inspect_and_extract(final_zip, &staging, &offer.version.display()).map_err(
                    |e| {
                        let _ = fs::remove_dir_all(&staging);
                        e.0
                    },
                )?;
            install::write_manifest(&manifest, &files).map_err(|e| e.to_string())?;
            spawn_helper(
                &current, &helper, &staging, install, &backup, &manifest, &result,
            )
            .map_err(|e| crate::i18n::tf("updates.helper_fail", &[("err", &e.to_string())]))?;
        }
    }
    logger.info(
        LogCategory::Launcher,
        crate::i18n::tf("updates.log_helper", &[("tag", &offer.tag)]),
    );
    Ok(())
}

#[cfg(not(any(target_os = "android", switch)))]
fn apply_package_manager_update(
    kind: crate::updater::platform::InstallKind,
    package: &Path,
) -> Result<(), String> {
    let package = package
        .canonicalize()
        .map_err(|e| format!("downloaded package is unavailable: {e}"))?;
    let (program, args): (&str, Vec<String>) = match kind {
        crate::updater::platform::InstallKind::LinuxDeb => {
            if command_exists("pkexec") {
                (
                    "pkexec",
                    vec![
                        "apt-get".into(),
                        "install".into(),
                        "-y".into(),
                        package.display().to_string(),
                    ],
                )
            } else {
                return Err(format!(
                    "Installing the .deb package needs authorization. Run: sudo apt install {}",
                    package.display()
                ));
            }
        }
        crate::updater::platform::InstallKind::LinuxRpm => {
            if command_exists("pkexec") {
                (
                    "pkexec",
                    vec![
                        "dnf".into(),
                        "install".into(),
                        "-y".into(),
                        package.display().to_string(),
                    ],
                )
            } else {
                return Err(format!(
                    "Installing the .rpm package needs authorization. Run: sudo dnf install {}",
                    package.display()
                ));
            }
        }
        _ => return Err("unexpected package format".into()),
    };
    let status = std::process::Command::new(program)
        .args(&args)
        .status()
        .map_err(|e| format!("could not start the package manager: {e}"))?;
    if status.success() {
        Ok(())
    } else {
        Err(format!(
            "The package-manager update did not finish. Run this manually with authorization: {}",
            package.display()
        ))
    }
}

#[cfg(not(any(target_os = "android", switch)))]
fn command_exists(name: &str) -> bool {
    std::process::Command::new("sh")
        .args(["-c", &format!("command -v {name} >/dev/null 2>&1")])
        .status()
        .map(|s| s.success())
        .unwrap_or(false)
}

fn net_to_user(err: &NetError) -> String {
    match err {
        NetError::Cancelled => crate::i18n::t("updates.dl_cancelled"),
        NetError::Offline => crate::i18n::t("updates.dl_offline"),
        NetError::Timeout => crate::i18n::t("updates.dl_timeout"),
        NetError::RateLimited => crate::i18n::t("updates.dl_rate"),
        NetError::UnsafeUrl => crate::i18n::t("updates.dl_unsafe"),
        NetError::Unavailable { detail, .. } => {
            crate::i18n::tf("updates.dl_interrupted", &[("detail", detail)])
        }
    }
}

fn failure_text(err: &NetError) -> (String, String) {
    let line = crate::i18n::t("updates.st_unavailable");
    let detail = match err {
        NetError::Offline => crate::i18n::t("updates.offline"),
        NetError::Timeout => crate::i18n::t("updates.timeout"),
        NetError::RateLimited => crate::i18n::t("updates.rate"),
        NetError::Unavailable {
            status: Some(403),
            detail,
        } => format!("HTTP 403. {detail}"),
        NetError::Unavailable {
            status: Some(code),
            detail,
        } => format!("HTTP {code}. {detail}"),
        NetError::Unavailable { detail, .. } => detail.clone(),
        NetError::Cancelled => crate::i18n::t("updates.cancelled_check"),
        NetError::UnsafeUrl => crate::i18n::t("updates.unsafe_api"),
    };
    (line, detail)
}

fn apply_decision(snapshot: &mut UpdateSnapshot, decision: &UpdateDecision, checked_at: &str) {
    snapshot.status = match decision.kind {
        DecisionKind::UpToDate => UpdateStatus::UpToDate,
        DecisionKind::UpdateAvailable => UpdateStatus::UpdateAvailable,
    };
    snapshot.status_line = decision.status_line.to_string();
    snapshot.detail = decision.detail.clone();
    snapshot.last_checked = format_published(checked_at);
    snapshot.progress = None;
    snapshot.skipped_prerelease = decision
        .skipped_prerelease
        .as_ref()
        .map(|r| r.tag.clone())
        .unwrap_or_default();
    if let Some(offer) = &decision.release {
        fill_offer(snapshot, offer);
    } else {
        snapshot.latest_version.clear();
        snapshot.latest_notes.clear();
        snapshot.asset_ready = false;
        snapshot.experimental = false;
        snapshot.replaces_stable = false;
    }
}

fn fill_offer(snapshot: &mut UpdateSnapshot, offer: &ReleaseOffer) {
    snapshot.latest_version = offer.version.display();
    snapshot.latest_title = offer.title.clone();
    snapshot.latest_notes = offer.body.clone();
    snapshot.published_label = format_published(&offer.published_at);
    snapshot.html_url = offer.html_url.clone();
    snapshot.experimental = offer.experimental;
    snapshot.replaces_stable = offer.replaces_stable;
    snapshot.asset_ready = offer.asset.is_some();
    snapshot.checksum_unverified =
        offer.asset.as_ref().and_then(|a| a.sha256).is_none() && offer.sums.is_none();
    snapshot.checksum_note = match offer.asset.as_ref().and_then(|a| a.sha256) {
        Some(_) => crate::i18n::t("updates.checksum_asset"),
        None if offer.sums.is_some() => crate::i18n::t("updates.checksum_sums"),
        None => crate::i18n::t("updates.checksum_missing"),
    };
}

fn apply_result(snapshot: &mut UpdateSnapshot, result: &ApplyResult) {
    if result.ok {
        snapshot.status = UpdateStatus::Completed;
        snapshot.status_line = crate::i18n::t("updates.st_done");
    } else {
        snapshot.status = UpdateStatus::Failed;
        snapshot.status_line = crate::i18n::t("updates.st_failed");
    }
    snapshot.detail = result.message.clone();
}

fn resolve_installed(install_dir: &Path) -> (SemVer, String) {
    let embedded = SemVer::parse(env!("CARGO_PKG_VERSION")).expect("CARGO_PKG_VERSION is semver");
    let path = install_dir.join("version.json");
    if !path.is_file() {
        return (
            embedded,
            crate::i18n::t("updates.note_embedded"),
        );
    }
    match fs::read_to_string(&path).ok().as_deref().and_then(archive::version_from_metadata) {
        Some(text) => match SemVer::parse(&text) {
            Ok(parsed) if parsed == embedded => (embedded, crate::i18n::t("updates.note_match")),
            Ok(_) => (embedded, crate::i18n::t("updates.note_mismatch")),
            Err(_) => (embedded, crate::i18n::t("updates.note_bad")),
        },
        None => (embedded, crate::i18n::t("updates.note_empty")),
    }
}

fn load_cache(path: &Path) -> Option<UpdateCache> {
    let text = fs::read_to_string(path).ok()?;
    let cache: UpdateCache = serde_json::from_str(&text).ok()?;
    if cache.schema != CACHE_SCHEMA || cache.body.is_empty() {
        return None;
    }
    Some(cache)
}

fn save_cache(path: &Path, cache: &UpdateCache) -> std::io::Result<()> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    let text = serde_json::to_string_pretty(cache)
        .map_err(|e| std::io::Error::new(std::io::ErrorKind::Other, e.to_string()))?;
    fs::write(path, text)
}

fn cache_age(rfc3339: &str) -> Option<Duration> {
    let dt = chrono::DateTime::parse_from_rfc3339(rfc3339).ok()?;
    let seconds = chrono::Utc::now().signed_duration_since(dt).num_seconds();
    if seconds < 0 {
        return Some(Duration::from_secs(0));
    }
    Some(Duration::from_secs(seconds as u64))
}

fn cache_age_from_label(label: &str) -> Option<Duration> {
    // Display labels are local; freshness for the scheduler uses the cache file.
    let _ = label;
    None
}

pub fn format_bytes(n: u64) -> String {
    const KB: u64 = 1024;
    const MB: u64 = 1024 * 1024;
    if n >= MB {
        format!("{} MB", crate::i18n::format_decimal(n as f64 / MB as f64, 1))
    } else if n >= KB {
        format!("{} KB", crate::i18n::format_decimal(n as f64 / KB as f64, 1))
    } else {
        format!("{n} B")
    }
}

pub fn open_release(url: &str) -> bool {
    if !github::is_trusted_release_page(url) {
        return false;
    }
    crate::platform::open_url(url)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn missing_version_file_uses_embedded_semver() {
        let _guard = crate::i18n::test_lock();
        let dir = std::env::temp_dir().join("sonic4_no_version_json");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let (ver, _note) = resolve_installed(&dir);
        assert_eq!(ver.display(), env!("CARGO_PKG_VERSION"));
        crate::i18n::set_language("pt-BR");
        let (ver, note) = resolve_installed(&dir);
        assert_eq!(ver.display(), env!("CARGO_PKG_VERSION"));
        assert!(note.to_ascii_lowercase().contains("version.json"));
        fs::write(
            dir.join("version.json"),
            r#"{"version":"deadbeefcafebabe","built_at":"20261204"}"#,
        )
        .unwrap();
        let (ver, note) = resolve_installed(&dir);
        assert_eq!(ver.display(), env!("CARGO_PKG_VERSION"));
        assert!(
            note.to_ascii_lowercase().contains("ignored") || note.contains("ignorado"),
            "{note}"
        );
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn failure_messages_cover_offline_and_rate_limit() {
        let _guard = crate::i18n::test_lock();
        crate::i18n::set_language("en");
        let (line, detail) = failure_text(&NetError::Offline);
        assert_eq!(line, crate::i18n::t("updates.st_unavailable"));
        assert!(detail.to_ascii_lowercase().contains("connection") || detail.contains("conexão"));
        let (line, detail) = failure_text(&NetError::RateLimited);
        assert_eq!(line, crate::i18n::t("updates.st_unavailable"));
        assert!(detail.contains("403") || detail.contains("429"));
    }
}
