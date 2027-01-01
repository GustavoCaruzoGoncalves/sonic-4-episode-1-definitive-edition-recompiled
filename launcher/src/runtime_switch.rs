//! Starting the game on the Switch, and what it left behind.
//!
//! One program runs at a time: the launcher writes `play.env`, ends, and the homebrew loader
//! opens `sonic4-game.nro`. When the game ends the application starts again, so the launcher
//! learns how it went from the game's log.

use crate::catalog::{default_title, InstalledGameRecord};
use crate::config::{AchievementConfig, AudioConfig, GraphicsConfig, InputConfig, LinuxOverlayConfig};
use crate::i18n;
use crate::logging::{AppLogger, LogCategory};
use crate::paths::{AppPaths, DiscoveredToolchain};
use crate::platform::{bench_env, switch};
use crate::runtime::{extract_audio_notify_key, game_language, ActiveSession, AudioKeyVerdict, RuntimeController};
use std::fs;
use std::path::{Path, PathBuf};

/// Present between the start of the game and the launcher's next start.
const SESSION: &str = "launcher_session.txt";

#[derive(Default)]
pub struct Watch {
    looked: bool,
}

/// "[switch] exit code=0" is the last thing the game writes. Without it, it was cut short.
fn exit_code(log: &str) -> Option<i32> {
    let (_, rest) = log.rsplit_once("[switch] exit code=")?;
    rest.lines().next()?.trim().parse().ok()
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
        let files = &paths.data_root;
        if toolchain.runtime_for(&record.title_id).is_none() {
            let path = switch::game_program().display().to_string();
            return Err(i18n::tf("launch.runtime_missing", &[("path", &path)]));
        }
        if !Path::new(&record.elf_path).is_file() {
            return Err(i18n::tf("launch.elf_missing", &[("path", &record.elf_path)]));
        }
        let cpk = files.join("dev_hdd0/game").join(&record.title_id).join("USRDIR/data.cpk");
        if !cpk.is_file() || !Path::new(&record.vfs_root).join("PS3_GAME/PARAM.SFO").is_file() {
            return Err(i18n::t("launch.assets_missing"));
        }
        let error = |e: std::io::Error| i18n::tf("pipeline.error", &[("err", &e.to_string())]);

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
            &files.join("play.env"),
            &bench_env::Settings {
                live_file: None,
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
            bench_env::add(&files.join("play.env"), &extra)
        })
        .map_err(error)?;
        fs::write(files.join(SESSION), chrono::Local::now().to_rfc3339()).map_err(error)?;
        logger.info(LogCategory::Runtime, i18n::t("runtime.log_started_android"));
        crate::platform::start_game()?;
        Ok(0)
    }

    /// The launcher is not there while the game runs.
    pub fn stop_game(&self, _logger: &AppLogger) -> Result<(), String> {
        Ok(())
    }

    /// Once per start: the game that ran before this one, if any.
    pub fn refresh(&self, paths: &AppPaths, logger: &AppLogger) {
        let (Ok(mut session), Ok(mut watch)) = (self.session.lock(), self.watch.lock()) else { return };
        if std::mem::replace(&mut watch.looked, true) {
            return;
        }
        let marker = paths.data_root.join(SESSION);
        let Ok(started_at) = fs::read_to_string(&marker) else { return };
        let _ = fs::remove_file(&marker);
        crate::ui::touch_switch::end_edit();
        let log = switch::game_log(paths);
        let text = String::from_utf8_lossy(&fs::read(&log).unwrap_or_default()).into_owned();
        let code = exit_code(&text);
        let expected = default_title().expected_audio_notify_key;
        *session = Some(ActiveSession {
            pid: 0,
            title_id: default_title().title_id.to_string(),
            started_at,
            run_dir: paths.data_root.clone(),
            stdout_log: log.clone(),
            stderr_log: log,
            framelog: PathBuf::new(),
            running: false,
            exit_code: Some(code.unwrap_or(-1)),
            audio_key: match extract_audio_notify_key(&text) {
                None => AudioKeyVerdict::Pending,
                Some(key) if key.eq_ignore_ascii_case(expected) => AudioKeyVerdict::Ok(key),
                Some(key) => AudioKeyVerdict::Failed(key),
            },
            window_resized: false,
        });
        let code = code.map_or_else(|| i18n::t("runtime.unexpected_end"), |c| c.to_string());
        logger.info(LogCategory::Runtime, i18n::tf("runtime.log_exited", &[("pid", "0"), ("code", &code)]));
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn exit_code_is_the_last_one_in_the_log() {
        assert_eq!(super::exit_code("a\n[switch] exit code=0\n[switch] exit code=134\nb"), Some(134));
        assert_eq!(super::exit_code("[switch-crash] pc=0\n"), None);
    }
}
