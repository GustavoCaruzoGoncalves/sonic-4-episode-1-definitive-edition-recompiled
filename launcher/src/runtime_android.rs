//! Starting, watching and stopping the game on Android.
//!
//! The runtime is `libmain.so` inside `Sonic4Activity`, in the `:game` process. Its
//! settings go through `bench.env`; its life is read from `runtime_session.json`, which
//! the activity writes, and from the process itself.

use crate::catalog::{default_title, InstalledGameRecord};
use crate::config::{AchievementConfig, AudioConfig, GraphicsConfig, InputConfig, LinuxOverlayConfig};
use crate::i18n;
use crate::logging::{AppLogger, LogCategory};
use crate::paths::{AppPaths, DiscoveredToolchain};
use crate::platform::{android, bench_env};
use crate::runtime::{extract_audio_notify_key, game_language, ActiveSession, AudioKeyVerdict, RuntimeController};
use serde_json::Value;
use std::fs;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

/// How long the activity may take to report itself after `startActivity`.
const START_TIMEOUT: Duration = Duration::from_secs(20);

#[derive(Default)]
pub struct Watch {
    last_check: Option<Instant>,
    starting_since: Option<Instant>,
    stopping_since: Option<Instant>,
}

struct Reported {
    active: bool,
    pid: u32,
    title_id: String,
    started_at: i64,
}

fn read_report(files: &Path) -> Option<Reported> {
    let v: Value =
        serde_json::from_str(&fs::read_to_string(files.join("runtime_session.json")).ok()?).ok()?;
    Some(Reported {
        active: v.get("state")?.as_str()? == "active",
        pid: v.get("pid")?.as_u64()? as u32,
        title_id: v.get("title_id").and_then(Value::as_str).unwrap_or_default().to_string(),
        started_at: v.get("started_at").and_then(Value::as_i64).unwrap_or(0),
    })
}

/// A crashed game leaves "active" behind, so the process itself decides.
fn game_process_alive(pid: u32) -> bool {
    fs::read(format!("/proc/{pid}/cmdline"))
        .is_ok_and(|c| c.split(|b| *b == 0).next().is_some_and(|name| name.ends_with(b":game")))
}

fn new_session(files: &Path, r: &Reported, running: bool) -> ActiveSession {
    let started = chrono::DateTime::from_timestamp_millis(r.started_at)
        .map(|t| t.with_timezone(&chrono::Local))
        .unwrap_or_else(chrono::Local::now);
    let log = files.join("sonic4.log");
    ActiveSession {
        pid: r.pid,
        title_id: r.title_id.clone(),
        started_at: started.to_rfc3339(),
        run_dir: files.to_path_buf(),
        stdout_log: log.clone(),
        stderr_log: log,
        framelog: PathBuf::new(),
        running,
        exit_code: None,
        audio_key: AudioKeyVerdict::Pending,
        window_resized: false,
    }
}

impl RuntimeController {
    #[allow(clippy::too_many_arguments)]
    pub fn launch_game(
        &self,
        record: &InstalledGameRecord,
        graphics: &GraphicsConfig,
        audio: &AudioConfig,
        input: &InputConfig,
        _overlay: &LinuxOverlayConfig,
        achievements: &AchievementConfig,
        paths: &AppPaths,
        toolchain: &DiscoveredToolchain,
        logger: &AppLogger,
    ) -> Result<u32, String> {
        if self.is_running() {
            return Err(i18n::tf("launch.already_running", &[("name", "Sonic4Activity")]));
        }
        let files = &paths.data_root;
        if toolchain.runtime_for(&record.title_id).is_none() {
            return Err(i18n::tf("launch.runtime_missing", &[("path", "libmain.so")]));
        }
        if !Path::new(&record.elf_path).is_file() {
            return Err(i18n::tf("launch.elf_missing", &[("path", &record.elf_path)]));
        }
        let cpk = files
            .join("dev_hdd0/game")
            .join(&record.title_id)
            .join("USRDIR/data.cpk");
        if !cpk.is_file() || !Path::new(&record.vfs_root).join("PS3_GAME/PARAM.SFO").is_file() {
            return Err(i18n::t("launch.assets_missing"));
        }
        let language = i18n::current_language();
        let supplement = files.join("trophy_supplement.json");
        let supplement = crate::trophies::supplementary_for(&language)
            .and_then(crate::trophies::supplementary_text)
            .filter(|text| fs::write(&supplement, text).is_ok())
            .map(|_| supplement);
        let l10n_cache = paths.game_cache_dir(&record.title_id).join("l10n");
        let beta = input.gameplay.beta_levels.then_some(paths.data_root.as_path());
        let (localization, notice) = game_language(&cpk, &language, &l10n_cache, beta, &crate::mods::active(&paths.data_root), logger);
        if let Ok(mut slot) = self.notice.lock() {
            *slot = notice;
        }
        bench_env::write(
            &files.join("bench.env"),
            &bench_env::Settings {
                live_file: Some(&paths.live_graphics_file()),
                menu_file: Some(crate::game_menu::file(paths)),
                graphics,
                audio,
                input,
                achievements,
                language: &language,
                trophy_supplement: supplement.as_deref(),
                localization: &localization,
            },
        )
        .and_then(|()| {
            let extra = self.extra.lock().map(|mut e| std::mem::take(&mut *e)).unwrap_or_default();
            bench_env::add(&files.join("bench.env"), &extra)
        })
        .map_err(|e| i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;

        android::start_game()?;
        let pending = Reported {
            active: true,
            pid: 0,
            title_id: record.title_id.clone(),
            started_at: chrono::Local::now().timestamp_millis(),
        };
        if let (Ok(mut session), Ok(mut watch)) = (self.session.lock(), self.watch.lock()) {
            *session = Some(new_session(files, &pending, true));
            *watch = Watch { starting_since: Some(Instant::now()), ..Watch::default() };
        }
        logger.info(LogCategory::Runtime, i18n::t("runtime.log_started_android"));
        Ok(0)
    }

    pub fn stop_game(&self, logger: &AppLogger) -> Result<(), String> {
        android::stop_game()?;
        if let Ok(mut watch) = self.watch.lock() {
            watch.stopping_since = Some(Instant::now());
        }
        logger.info(LogCategory::Runtime, i18n::t("runtime.log_stopped"));
        Ok(())
    }

    /// Called every frame; looks at the session file at most twice a second.
    pub fn refresh(&self, paths: &AppPaths, logger: &AppLogger) {
        let (Ok(mut session), Ok(mut watch)) = (self.session.lock(), self.watch.lock()) else {
            return;
        };
        if watch.last_check.is_some_and(|t| t.elapsed() < Duration::from_millis(500)) {
            return;
        }
        // Android may discard the launcher while the game plays; the first check of a new
        // process recovers the session.
        let first = watch.last_check.is_none();
        watch.last_check = Some(Instant::now());
        if !first && !session.as_ref().is_some_and(|s| s.running) {
            return;
        }
        let files = &paths.data_root;
        let Some(report) = read_report(files) else {
            if watch.starting_since.is_some_and(|t| t.elapsed() > START_TIMEOUT) {
                *session = None;
                watch.starting_since = None;
            }
            return;
        };
        let alive = report.active && game_process_alive(report.pid);
        if let Some(since) = watch.starting_since {
            let launched_at = session
                .as_ref()
                .and_then(|s| chrono::DateTime::parse_from_rfc3339(&s.started_at).ok())
                .map_or(0, |t| t.timestamp_millis());
            if report.started_at < launched_at && since.elapsed() < START_TIMEOUT {
                return; // still the previous session's report
            }
            watch.starting_since = None;
            *session = None;
        }
        let was_running = session.as_ref().is_some_and(|s| s.running);
        let current = session.get_or_insert_with(|| new_session(files, &report, alive));
        current.running = alive;
        if current.audio_key == AudioKeyVerdict::Pending {
            let log = fs::read(&current.stdout_log).unwrap_or_default();
            if let Some(key) = extract_audio_notify_key(&String::from_utf8_lossy(&log)) {
                current.audio_key = if key.eq_ignore_ascii_case(default_title().expected_audio_notify_key) {
                    AudioKeyVerdict::Ok(key)
                } else {
                    AudioKeyVerdict::Failed(key)
                };
            }
        }
        if alive && watch.stopping_since.is_some_and(|t| t.elapsed() > Duration::from_secs(4)) {
            // SAFETY: the pid was just confirmed to be this app's own game process.
            unsafe { libc::kill(report.pid as i32, libc::SIGKILL) };
            watch.stopping_since = None;
        }
        if was_running && !alive {
            let code = if report.active { i18n::t("runtime.unexpected_end") } else { "0".into() };
            current.exit_code = (!report.active).then_some(0);
            logger.info(
                LogCategory::Runtime,
                i18n::tf("runtime.log_exited", &[("pid", &report.pid.to_string()), ("code", &code)]),
            );
        }
    }
}
