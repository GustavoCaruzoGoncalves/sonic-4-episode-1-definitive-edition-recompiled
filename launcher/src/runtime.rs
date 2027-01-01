#[cfg(not(any(target_os = "android", switch)))]
use crate::catalog::default_title;
use crate::catalog::InstalledGameRecord;
#[cfg(not(any(target_os = "android", switch)))]
use crate::config::{AudioConfig, DisplayMode, GraphicsConfig, InputConfig, LinuxOverlayConfig};
use crate::logging::{AppLogger, LogCategory};
use crate::paths::AppPaths;
#[cfg(not(any(target_os = "android", switch)))]
use crate::paths::DiscoveredToolchain;
#[cfg(not(any(target_os = "android", switch)))]
use chrono::Local;
use std::fs::File;
#[cfg(not(any(target_os = "android", switch)))]
use std::fs;
#[cfg(target_os = "windows")]
use std::os::windows::process::CommandExt;
use std::path::{Path, PathBuf};
#[cfg(not(any(target_os = "android", switch)))]
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
#[cfg(not(any(target_os = "android", switch)))]
use std::{
    thread,
    time::{Duration, Instant},
};

/// Shaders of the first stage, for launches that have recorded none yet.
/// Made by scripts/make-shader-seed.py.
#[cfg(not(any(target_os = "android", switch)))]
const SHADER_SEED: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/shader-seed.bin"));

/// Have the runtime build the shaders it knows before the game starts, instead
/// of in the middle of the frame that first needs them.
#[cfg(not(any(target_os = "android", switch)))]
fn prepare_shaders(cmd: &mut Command, dir: &Path) {
    if SHADER_SEED.is_empty() {
        return;
    }
    let seed = dir.join("seed.bin");
    if fs::create_dir_all(dir).is_err() || fs::write(&seed, SHADER_SEED).is_err() {
        return;
    }
    cmd.env("PS3RECOMP_PREP", "1").env("PS3RECOMP_PREP_DIR", dir);
}

#[cfg(target_os = "windows")]
const CREATE_NO_WINDOW: u32 = 0x0800_0000;

/// Set the trophy language and optional supplementary translation file for the runtime.
/// For languages without native TRP text, a supplementary JSON file is passed via
/// SONIC4_TROPHY_SUPPLEMENTARY so the C runtime can provide translations.
/// The JSON is compiled into the launcher and written to `run_dir`; if that fails
/// the runtime shows the English text of the original pack.
#[cfg(not(any(target_os = "android", switch)))]
fn apply_trophy_lang(cmd: &mut Command, trophy_lang: &str, run_dir: &Path) {
    cmd.env("SONIC4_TROPHY_LANG", trophy_lang);
    cmd.env_remove("SONIC4_TROPHY_SUPPLEMENTARY");
    let Some(text) = crate::trophies::supplementary_for(trophy_lang)
        .and_then(crate::trophies::supplementary_text)
    else {
        return;
    };
    let sup_path = run_dir.join("trophy_supplement.json");
    if fs::write(&sup_path, text).is_ok() {
        cmd.env("SONIC4_TROPHY_SUPPLEMENTARY", sup_path);
    }
}

/// Does what `game_language` would have to do for the mods, which can take minutes with large
/// ones, before the game is asked for. False when there is nothing to do.
pub fn prepare_ahead(record: &InstalledGameRecord, beta: bool, paths: &AppPaths, logger: &AppLogger, done: Arc<AtomicBool>) -> bool {
    let mods = crate::mods::active(&paths.data_root);
    let beta = beta && crate::beta_levels::installed(&paths.data_root);
    let root = if cfg!(any(target_os = "android", switch)) { paths.data_root.clone() } else { PathBuf::from(&record.state_dir) };
    let mut cpk = root.join("dev_hdd0/game").join(&record.title_id).join("USRDIR/data.cpk");
    if !cpk.is_file() {
        // Before the first start it is only here, and the same file.
        cpk = Path::new(&record.vfs_root).join("PS3_GAME/USRDIR/data.cpk");
    }
    if (mods.is_empty() && !beta) || !cpk.is_file() {
        return false;
    }
    let (cache, data) = (paths.game_cache_dir(&record.title_id).join("l10n"), paths.data_root.clone());
    let (lang, logger) = (crate::i18n::current_language(), logger.clone());
    std::thread::Builder::new()
        .spawn(move || {
            // Even if it panics, whoever waits goes on.
            struct End(Arc<AtomicBool>);
            impl Drop for End {
                fn drop(&mut self) {
                    self.0.store(true, Ordering::Release);
                }
            }
            let _end = End(done);
            game_language(&cpk, &lang, &cache, beta.then_some(data.as_path()), &mods, &logger);
        })
        .is_ok()
}

/// Environment that makes the whole game follow the launcher language, and a warning
/// for the user when the game texts could not be prepared. With `beta` (the launcher's
/// data folder) the prototype's acts take part, if their maps are there, and with `mods`
/// (`crate::mods::active`) what those change.
/// Contract: `docs/global-localization/CONTRACT.md`.
pub(crate) fn game_language(
    cpk: &Path,
    lang: &str,
    cache: &Path,
    beta: Option<&Path>,
    mods: &[PathBuf],
    logger: &AppLogger,
) -> (Vec<(&'static str, String)>, Option<String>) {
    let mut failed = None;
    let beta = beta.filter(|root| crate::beta_levels::installed(root));
    // Everything the player asked for, then without the mods, then the game as it is.
    let mut tries = vec![(beta, mods)];
    if !mods.is_empty() && beta.is_some() {
        tries.push((beta, &[]));
    }
    for (beta, mods) in tries.into_iter().filter(|(b, m)| b.is_some() || !m.is_empty()) {
        let extras = beta.map(crate::beta_levels::extras).unwrap_or_default();
        match sonic4_l10n::prepare_mods(cpk, lang, cache, extras, mods) {
            Ok(mut ready) => {
                let with = if beta.is_some() { ", with the beta levels" } else { "" };
                logger.info(LogCategory::Runtime, format!("{}{with}, {} mods", ready.note, mods.len()));
                if beta.is_some() {
                    ready.env.push((crate::beta_levels::VARIABLE, "1".into()));
                }
                if ready.env.iter().any(|(k, _)| *k == sonic4_l10n::MODS_PLAY) {
                    crate::recomp_channel::casual("mods");
                }
                return (ready.env, failed);
            }
            Err(err) => {
                let key = if mods.is_empty() { "beta.failed" } else { "mods.failed" };
                let warning = crate::i18n::tf(key, &[("err", &err)]);
                logger.warn(LogCategory::Runtime, warning.clone());
                failed = Some(warning);
            }
        }
    }
    match sonic4_l10n::prepare(cpk, lang, cache) {
        Ok(ready) => {
            logger.info(LogCategory::Runtime, ready.note);
            (ready.env, failed)
        }
        Err(err) => {
            let name = |code: &str| {
                crate::i18n::supported_languages()
                    .iter()
                    .find(|(c, _)| *c == code)
                    .map_or_else(|| code.to_string(), |(_, n)| n.to_string())
            };
            let warning = crate::i18n::tf(
                "runtime.l10n_failed",
                &[
                    ("lang", &name(lang)),
                    ("shown", &name(sonic4_l10n::fallback_language(lang))),
                    ("err", &err),
                ],
            );
            logger.warn(LogCategory::Runtime, warning.clone());
            (sonic4_l10n::fallback(lang, cache), Some(warning))
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum AudioKeyVerdict {
    Pending,
    Ok(String),
    Failed(String),
}

#[derive(Debug, Clone)]
pub struct ActiveSession {
    pub pid: u32,
    pub title_id: String,
    pub started_at: String,
    pub run_dir: PathBuf,
    pub stdout_log: PathBuf,
    pub stderr_log: PathBuf,
    pub framelog: PathBuf,
    pub running: bool,
    pub exit_code: Option<i32>,
    pub audio_key: AudioKeyVerdict,
    pub window_resized: bool,
}

pub struct RuntimeController {
    pub session: Arc<Mutex<Option<ActiveSession>>>,
    /// Warning of the last launch that did not prevent the game from starting.
    pub(crate) notice: Mutex<Option<String>>,
    /// Variables of the next launch on top of the settings: automatic graphics.
    pub(crate) extra: Mutex<Vec<(String, String)>>,
    #[cfg(not(any(target_os = "android", switch)))]
    child: Arc<Mutex<Option<Child>>>,
    #[cfg(any(target_os = "android", switch))]
    pub(crate) watch: Mutex<crate::runtime_handheld::Watch>,
}

impl RuntimeController {
    pub fn new() -> Self {
        Self {
            session: Arc::new(Mutex::new(None)),
            notice: Mutex::default(),
            extra: Mutex::default(),
            #[cfg(not(any(target_os = "android", switch)))]
            child: Arc::new(Mutex::new(None)),
            #[cfg(any(target_os = "android", switch))]
            watch: Mutex::default(),
        }
    }

    pub fn set_extra(&self, variables: Vec<(String, String)>) {
        if let Ok(mut extra) = self.extra.lock() {
            *extra = variables;
        }
    }

    pub fn take_notice(&self) -> Option<String> {
        self.notice.lock().ok().and_then(|mut n| n.take())
    }

    pub fn current_session(&self) -> Option<ActiveSession> {
        self.session.lock().ok().and_then(|s| s.clone())
    }

    pub fn is_running(&self) -> bool {
        self.session
            .lock()
            .ok()
            .and_then(|s| s.as_ref().map(|x| x.running))
            .unwrap_or(false)
    }

    #[cfg(not(any(target_os = "android", switch)))]
    /// Validates installation and launches the native Windows runtime executable directly
    /// (without shell interpolation, hidden console for stdout/stderr, visible game window).
    #[allow(clippy::too_many_arguments)]
    pub fn launch_game(
        &self,
        record: &InstalledGameRecord,
        graphics: &GraphicsConfig,
        audio: &AudioConfig,
        input: &InputConfig,
        overlay: &LinuxOverlayConfig,
        achievements: &crate::config::AchievementConfig,
        paths: &AppPaths,
        toolchain: &DiscoveredToolchain,
        logger: &AppLogger,
    ) -> Result<u32, String> {
        if self.is_running() || is_runtime_process_already_running() {
            #[cfg(target_os = "windows")]
            let proc_name = "ps3-native-module.exe";
            #[cfg(all(target_os = "linux", not(switch)))]
            let proc_name = "ps3-native";
            #[cfg(any(switch, not(any(target_os = "windows", target_os = "linux"))))]
            let proc_name = "runtime";
            return Err(crate::i18n::tf("launch.already_running", &[("name", proc_name)]));
        }

        // Pre-launch integrity checks + auto-sync the runtime bundled with this launcher if it changed
        let exe_path = PathBuf::from(&record.runtime_exe_path);
        if let Some(bundled_exe) = toolchain.runtime_for(&record.title_id) {
            if bundled_exe.is_file() && bundled_exe != &exe_path {
                let needs_sync = match (fs::metadata(bundled_exe), fs::metadata(&exe_path)) {
                    (Ok(src_m), Ok(dst_m)) => {
                        src_m.len() != dst_m.len() || src_m.modified().ok() > dst_m.modified().ok()
                    }
                    (Ok(_), Err(_)) => true,
                    _ => false,
                };
                if needs_sync {
                    if let Some(parent) = exe_path.parent() {
                        let _ = fs::create_dir_all(parent);
                    }
                    if fs::copy(bundled_exe, &exe_path).is_ok() {
                        logger.info(
                            LogCategory::Runtime,
                            crate::i18n::t("runtime.log_updated"),
                        );
                    }
                }
                // The OpenGL build imports spirv-cross-c-shared.dll at load time.
                // Windows looks next to the prepared exe, not next to the launcher.
                if let (Some(src_dir), Some(dst_dir)) = (bundled_exe.parent(), exe_path.parent()) {
                    if let Ok(entries) = fs::read_dir(src_dir) {
                        for entry in entries.flatten() {
                            let src = entry.path();
                            let ext = src.extension().and_then(|e| e.to_str()).unwrap_or("");
                            let is_lib = ext.eq_ignore_ascii_case("dll") || ext.eq_ignore_ascii_case("so");
                            if !is_lib {
                                continue;
                            }
                            let Some(name) = src.file_name() else {
                                continue;
                            };
                            let dest = dst_dir.join(name);
                            let copy = match (fs::metadata(&src), fs::metadata(&dest)) {
                                (Ok(s), Ok(d)) => {
                                    s.len() != d.len() || s.modified().ok() > d.modified().ok()
                                }
                                (Ok(_), Err(_)) => true,
                                _ => false,
                            };
                            if copy {
                                let _ = fs::copy(&src, &dest);
                            }
                        }
                    }
                }
            }
        }
        let elf_path = PathBuf::from(&record.elf_path);
        let vfs_root = PathBuf::from(&record.vfs_root);
        let state_dir = PathBuf::from(&record.state_dir);

        if !exe_path.is_file() {
            return Err(crate::i18n::tf(
                "launch.runtime_missing",
                &[("path", &exe_path.display().to_string())],
            ));
        }
        if !elf_path.is_file() {
            return Err(crate::i18n::tf(
                "launch.elf_missing",
                &[("path", &elf_path.display().to_string())],
            ));
        }
        let disc_cpk = vfs_root.join("PS3_GAME").join("USRDIR").join("data.cpk");
        if !disc_cpk.is_file() {
            return Err(crate::i18n::t("launch.assets_missing"));
        }

        #[cfg(target_os = "windows")]
        if let Some(missing) = missing_vc_runtime(exe_path.parent()) {
            return Err(crate::i18n::tf("launch.vc_missing", &[("missing", &missing)]));
        }

        fs::create_dir_all(&state_dir)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;

        // Ensure PSN HDD content (/dev_hdd0/game/<TITLE_ID>/USRDIR/data.cpk) is populated before launch.
        // Without this file, cellGameContentPermit resolves an empty USRDIR and the game stays on a black screen.
        let hdd_usrdir = state_dir
            .join("dev_hdd0")
            .join("game")
            .join(&record.title_id)
            .join("USRDIR");
        let hdd_cpk = hdd_usrdir.join("data.cpk");
        if !hdd_cpk.is_file() {
            fs::create_dir_all(&hdd_usrdir)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
            if fs::hard_link(&disc_cpk, &hdd_cpk).is_err() {
                fs::copy(&disc_cpk, &hdd_cpk)
                    .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
            }
            logger.info(
                LogCategory::Runtime,
                crate::i18n::tf("runtime.log_hdd_restored", &[("id", &record.title_id)]),
            );
        }

        // cellFs's default /dev_hdd0 map is cwd-relative gamedata/dev_hdd0/.
        // Keep that tree pointed at the real HDD game install so both FS halves
        // see data.cpk/key.edat (mute title + black New Game when they diverge).
        let gamedata_hdd0 = state_dir.join("gamedata").join("dev_hdd0");
        let gamedata_game = gamedata_hdd0.join("game");
        let real_game = state_dir.join("dev_hdd0").join("game");
        if real_game.is_dir() {
            let _ = fs::create_dir_all(&gamedata_hdd0);
            if !gamedata_game.exists() {
                #[cfg(unix)]
                {
                    use std::os::unix::fs::symlink;
                    let _ = symlink("../../dev_hdd0/game", &gamedata_game);
                }
                #[cfg(not(unix))]
                {
                    let _ = fs::create_dir_all(&gamedata_game);
                }
            }
        }

        // Mirror decrypted key sidecar onto the disc USRDIR (Proton parity).
        let disc_usrdir = vfs_root.join("PS3_GAME").join("USRDIR");
        let hdd_dec = hdd_usrdir.join("key.edat.dec");
        let disc_dec = disc_usrdir.join("key.edat.dec");
        if hdd_dec.is_file() && !disc_dec.is_file() {
            let _ = fs::copy(&hdd_dec, &disc_dec);
        }

        // key.edat is NPD license-type 2: without key.edat.rifkey the EDAT layer
        // cannot decrypt it, gsTrial stays in DEMO/BUY_SCREEN, and AUDIO_KEY
        // never validates (mute title + black New Game). Derive from the stored
        // .RAP when the sidecar is missing (older prepares omitted it).
        let runtime_ini = paths.platform_runtime_ini();
        let keys = sonic4_prep::keyvault::load_with_runtime_ini(&paths.platform_cache_dir(), &runtime_ini, None)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        let rap_path = paths
            .game_license_dir(&record.title_id)
            .join(record.spec().unwrap_or_else(default_title).expected_rap_filename);
        if rap_path.is_file() {
            if let Ok(rap_raw) = fs::read(&rap_path) {
                if let Ok(rap) = sonic4_prep::rap::validate_structure(&rap_raw) {
                    if let Ok(klic) = sonic4_prep::rap::rap_to_klicensee(&rap, &keys) {
                        for dir in [
                            vfs_root.join("PS3_GAME").join("USRDIR"),
                            hdd_usrdir.clone(),
                        ] {
                            let edat = dir.join("key.edat");
                            let side = dir.join("key.edat.rifkey");
                            if edat.is_file() && !side.is_file() {
                                if fs::write(&side, klic).is_ok() {
                                    logger.info(
                                        LogCategory::Runtime,
                                        crate::i18n::tf(
                                            "runtime.log_rap_applied",
                                            &[("path", &side.display().to_string())],
                                        ),
                                    );
                                }
                            }
                        }
                    }
                }
            }
        }

        let run_stamp = Local::now().format("%Y%m%d_%H%M%S").to_string();
        let run_dir = paths
            .game_logs_dir(&record.title_id)
            .join(format!("run_{}", run_stamp));
        fs::create_dir_all(&run_dir)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;

        let stdout_path = run_dir.join("stdout.log");
        let stderr_path = run_dir.join("stderr.log");
        let framelog_path = run_dir.join("framelog.txt");

        let stdout_file =
            File::create(&stdout_path)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        let stderr_file =
            File::create(&stderr_path)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;

        let mut cmd = Command::new(&exe_path);
        cmd.arg(&elf_path)
            .current_dir(&state_dir)
            .stdin(Stdio::null())
            .stdout(Stdio::from(stdout_file))
            .stderr(Stdio::from(stderr_file));
        #[cfg(target_os = "windows")]
        cmd.creation_flags(CREATE_NO_WINDOW);

        // Clear hazardous diagnostic env vars that could interfere
        for removed in [
            "PAD_REPLAY",
            "PAD_RECORD",
            "PS3_FRAME_WAIT",
            "PS3RECOMP_KEYS_FILE",
        ] {
            cmd.env_remove(removed);
        }
        // EDAT/SDAT readers take platform constants from the application-generated INI.
        if runtime_ini.is_file() {
            cmd.env("PS3RECOMP_KEYS_FILE", &runtime_ini);
        }

        // Core PS3 VFS & runtime identity (matches verified launch.ps1)
        // PS3_GAMEDATA_ROOT must point at Prepared/state/gamedata — clearing it
        // made saves/trophies fall back to cwd-relative ./gamedata and split the
        // game-data location from PS3_HDD0_ROOT (black New Game / mute title).
        let gamedata_root = state_dir.join("gamedata");
        let _ = fs::create_dir_all(&gamedata_root);
        cmd.env("PS3_VERBOSE", "0")
            .env("PS3_VFS_ROOT", &vfs_root)
            .env("PS3_HDD0_ROOT", state_dir.join("dev_hdd0"))
            .env("PS3_HDD1_ROOT", state_dir.join("dev_hdd1"))
            .env("PS3_FLASH2_ROOT", state_dir.join("dev_flash2"))
            .env("PS3_FLASH3_ROOT", state_dir.join("dev_flash3"))
            .env("PS3_GAMEDATA_ROOT", &gamedata_root)
            .env("PS3_NATIVE_CONTENT_ID", &record.title_id)
            .env("PS3_TITLE", &record.title)
            // Critical race fix for SurMixer audio notify key (0x8000CAFE02460300)
            .env("PS3_PRIO_START", "1")
            .env("PS3_FRAMELOG", &framelog_path)
            // Verified Sonic 4 RSX linear tile flags
            .env("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILES", "1")
            .env("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE10", "1")
            .env("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE9", "1")
            .env("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE5", "1")
            .env("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE7", "1")
            .env("PS3RECOMP_AUDIO_EXPERIMENTAL_SUPPRESS_NOTIFY", "0")
            .env("PS3RECOMP_NATIVE_STOP_HOLD_MS", "600000")
            .env("PS3RECOMP_ENG_VCACHE", "0")
            .env("PS3RECOMP_ENG_VCACHE_STATS", "0")
            .env("PS3RECOMP_ENG_FEEDBACK_PER_PASS", "1")
            // Put stores wake the FIFO walker so a flip executed between
            // vblanks can complete on the next 59.94 Hz edge.
            .env("PS3RECOMP_GCM_PPU_PUT_KICK", "1");

        // Graphics: the variables every platform shares, then what only a desktop window has.
        let live = paths.live_graphics_file();
        match crate::graphics_options::write_live(&live, graphics) {
            Ok(()) => {
                cmd.env(crate::graphics_options::LIVE_FILE_KEY, &live);
            }
            Err(e) => logger.warn(LogCategory::Runtime, format!("{}: {e}", live.display())),
        }
        let shared = crate::graphics_options::variables(graphics);
        for (vulkan, opengl) in [
            ("PS3RECOMP_VK_GUEST_PROGRAMS", "PS3RECOMP_GL_GUEST_PROGRAMS"),
            ("PS3RECOMP_VK_ANISO", "PS3RECOMP_GL_ANISO"),
            ("PS3RECOMP_VK_FPS", "PS3RECOMP_GL_FPS"),
            ("PS3RECOMP_VK_MSAA", "PS3RECOMP_GL_MSAA"),
            ("PS3RECOMP_VK_SHADER_MODE", "PS3RECOMP_GL_SHADER_MODE"),
        ] {
            if let Some((_, value)) = shared.iter().find(|(key, _)| *key == vulkan) {
                cmd.env(opengl, value);
            }
        }
        cmd.envs(shared)
            .env("PS3RECOMP_GRAPHICS_BACKEND", graphics.backend.env_value())
            .env("PS3RECOMP_VK_WINDOW", "1")
            .env("PS3RECOMP_VK_WIDTH", graphics.width.to_string())
            .env("PS3RECOMP_VK_HEIGHT", graphics.height.to_string())
            .env("PS3RECOMP_GL_WINDOW", "1")
            .env("PS3RECOMP_GL_WIDTH", graphics.width.to_string())
            .env("PS3RECOMP_GL_HEIGHT", graphics.height.to_string())
            .env("PS3RECOMP_OVERLAY_CONFIG", paths.perf_overlay_file())
            .env("SONIC4_GLYPHS_CONF", paths.glyphs_file())
            .env("SONIC4_CONFIG_FILE", paths.config_file())
            .env(crate::game_menu::KEY, crate::game_menu::file(paths))
            .env(crate::quick_menu::KEY, crate::quick_menu::file(paths));

        if graphics.display_mode == DisplayMode::BorderlessFullscreen {
            cmd.env("PS3RECOMP_FULLSCREEN", "1")
                .env("PS3RECOMP_VK_FULLSCREEN", "1");
        } else {
            cmd.env("PS3RECOMP_FULLSCREEN", "0")
                .env("PS3RECOMP_VK_FULLSCREEN", "0");
        }

        if graphics.pipeline_cache_enabled {
            let _ = fs::create_dir_all(paths.shader_cache_dir());
            cmd.env("PS3RECOMP_VK_PIPELINE_CACHE", paths.pipeline_cache_file());
            prepare_shaders(&mut cmd, &paths.prepared_shaders_dir());
        } else {
            // Without a value the runtime would keep one in its working folder.
            cmd.env("PS3RECOMP_VK_PIPELINE_CACHE", "off");
        }

        if !graphics.vulkan_device_override.trim().is_empty() {
            cmd.env(
                "PS3RECOMP_VK_DEVICE",
                graphics.vulkan_device_override.trim(),
            );
        }

        // Audio configuration (real cellAudio.c variables)
        cmd.env(
            "PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1",
            if audio.downmixer_enabled { "1" } else { "0" },
        );
        // PS3_NO_AUDIO stops the Windows and Android runtimes; silence at the device works everywhere.
        if !audio.enabled {
            cmd.env("SONIC4_AUDIO_OFF", "1");
        }
        if audio.muted || !audio.enabled {
            cmd.env("PS3_MUTE", "1");
        }
        if audio.buffer_ms > 0 {
            cmd.env("PS3_AUDIO_BUF_MS", audio.buffer_ms.to_string());
        }

        // Input configuration (real cellPad.c variables)
        cmd.env("PS3_ENTER_BUTTON", input.enter_button.env_value());
        if !input.keyboard_enabled {
            cmd.env("PAD_NO_KEYBOARD", "1");
        }
        cmd.envs(input.gameplay.variables());

        // MangoHud stays out of the process unless this launch asked for it.
        // LD_PRELOAD keeps the game as the child the launcher already tracks.
        #[cfg(all(target_os = "linux", not(switch)))]
        {
            if overlay.mangohud {
                let lib = "/usr/$LIB/mangohud/libMangoHud.so";
                let preload = match std::env::var("LD_PRELOAD") {
                    Ok(prev) if !prev.is_empty() => format!("{prev}:{lib}"),
                    _ => lib.to_string(),
                };
                cmd.env("MANGOHUD", "1").env("LD_PRELOAD", preload);
                let cfg = overlay.mangohud_config.trim();
                if !cfg.is_empty() {
                    cmd.env("MANGOHUD_CONFIGFILE", cfg);
                }
                logger.info(
                    LogCategory::Runtime,
                    crate::i18n::t("runtime.log_mangohud"),
                );
            } else {
                cmd.env_remove("MANGOHUD");
            }
        }
        #[cfg(not(target_os = "linux"))]
        {
            let _ = overlay;
        }

        cmd.env(
            "SONIC4_TROPHY_NOTIFY",
            if achievements.notifications { "1" } else { "0" },
        )
        .env(
            "SONIC4_TROPHY_NOTIFY_MS",
            achievements.duration_ms.to_string(),
        )
        .env("SONIC4_TROPHY_SOUND", if achievements.sound { "1" } else { "0" })
        .env(
            "SONIC4_TROPHY_ANIM",
            if achievements.animations { "1" } else { "0" },
        )
        .env(
            "SONIC4_TROPHY_INGAME",
            if achievements.show_during_gameplay {
                "1"
            } else {
                "0"
            },
        );
        let language = crate::i18n::current_language();
        apply_trophy_lang(&mut cmd, &language, &run_dir);
        for key in sonic4_l10n::ENVIRONMENT {
            cmd.env_remove(key);
        }
        let l10n_cache = paths.game_cache_dir(&record.title_id).join("l10n");
        cmd.env_remove(crate::beta_levels::VARIABLE);
        let beta = input.gameplay.beta_levels.then_some(paths.data_root.as_path());
        let (l10n_env, notice) = game_language(&hdd_cpk, &language, &l10n_cache, beta, &crate::mods::active(&paths.data_root), logger);
        cmd.envs(l10n_env);
        if let Ok(mut extra) = self.extra.lock() {
            cmd.envs(extra.drain(..));
        }
        if let Ok(mut slot) = self.notice.lock() {
            *slot = notice;
        }

        logger.info(
            LogCategory::Runtime,
            crate::i18n::tf(
                "runtime.log_starting",
                &[
                    ("title", &record.title),
                    ("id", &record.title_id),
                    ("summary", &graphics.summary_line()),
                ],
            ),
        );

        let child = cmd
            .spawn()
            .map_err(|e| crate::i18n::tf("launch.start_fail", &[("err", &e.to_string())]))?;
        let pid = child.id();

        set_process_high_priority(pid);

        let session = ActiveSession {
            pid,
            title_id: record.title_id.clone(),
            started_at: Local::now().format("%Y-%m-%d %H:%M:%S").to_string(),
            run_dir: run_dir.clone(),
            stdout_log: stdout_path.clone(),
            stderr_log: stderr_path.clone(),
            framelog: framelog_path,
            running: true,
            exit_code: None,
            audio_key: AudioKeyVerdict::Pending,
            window_resized: false,
        };

        if let Ok(mut s) = self.session.lock() {
            *s = Some(session);
        }
        if let Ok(mut c) = self.child.lock() {
            *c = Some(child);
        }

        // Background watcher: verifies AUDIO_KEY=OK, applies requested Windowed resolution via Win32, and tracks exit.
        let session_bg = Arc::clone(&self.session);
        let child_bg = Arc::clone(&self.child);
        let logger_bg = logger.clone();
        let target_w = graphics.width;
        let target_h = graphics.height;
        let want_resize =
            graphics.display_mode == DisplayMode::Windowed && (target_w != 1280 || target_h != 720);
        let expected_key = record.spec().unwrap_or_else(default_title).expected_audio_notify_key.to_string();

        thread::spawn(move || {
            let start = Instant::now();
            let mut key_resolved = false;
            let mut resized = false;

            loop {
                // 1. Check audio key in stdout.log
                if !key_resolved && start.elapsed() < Duration::from_secs(30) {
                    if let Ok(text) = fs::read_to_string(&stdout_path) {
                        if let Some(found_key) = extract_audio_notify_key(&text) {
                            key_resolved = true;
                            let verdict = if found_key.eq_ignore_ascii_case(&expected_key) {
                                logger_bg.info(
                                    LogCategory::Runtime,
                                    crate::i18n::tf(
                                        "runtime.log_audio_ok",
                                        &[("key", &found_key)],
                                    ),
                                );
                                AudioKeyVerdict::Ok(found_key)
                            } else {
                                logger_bg.error(
                                    LogCategory::Runtime,
                                    crate::i18n::tf(
                                        "runtime.log_audio_fail",
                                        &[("key", &found_key)],
                                    ),
                                );
                                AudioKeyVerdict::Failed(found_key)
                            };
                            if let Ok(mut s) = session_bg.lock() {
                                if let Some(ref mut act) = *s {
                                    act.audio_key = verdict;
                                }
                            }
                        }
                    }
                }

                // 2. Apply custom windowed resolution to the game's `ps3recomp_vulkan` Win32 window
                if want_resize && !resized && start.elapsed() < Duration::from_secs(15) {
                    if resize_game_window(pid, target_w as i32, target_h as i32) {
                        resized = true;
                        logger_bg.info(
                            LogCategory::Runtime,
                            crate::i18n::tf(
                                "runtime.log_window_resized",
                                &[
                                    ("w", &target_w.to_string()),
                                    ("h", &target_h.to_string()),
                                ],
                            ),
                        );
                        if let Ok(mut s) = session_bg.lock() {
                            if let Some(ref mut act) = *s {
                                act.window_resized = true;
                            }
                        }
                    }
                }

                // 3. Poll process exit
                let mut exited_code: Option<i32> = None;
                let mut still_present = false;
                if let Ok(mut guard) = child_bg.lock() {
                    if let Some(ref mut ch) = *guard {
                        still_present = true;
                        if let Ok(Some(status)) = ch.try_wait() {
                            exited_code = Some(status.code().unwrap_or(-1));
                            *guard = None;
                        }
                    }
                }

                if let Some(code) = exited_code {
                    logger_bg.info(
                        LogCategory::Runtime,
                        crate::i18n::tf(
                            "runtime.log_exited",
                            &[("pid", &pid.to_string()), ("code", &code.to_string())],
                        ),
                    );
                    if let Ok(mut s) = session_bg.lock() {
                        if let Some(ref mut act) = *s {
                            act.running = false;
                            act.exit_code = Some(code);
                        }
                    }
                    break;
                }
                if !still_present {
                    break;
                }

                thread::sleep(Duration::from_millis(250));
            }
        });

        Ok(pid)
    }

    #[cfg(not(any(target_os = "android", switch)))]
    /// Safely stops the running game process (sends WM_CLOSE first, then terminates if needed).
    pub fn stop_game(&self, logger: &AppLogger) -> Result<(), String> {
        let pid = self
            .session
            .lock()
            .ok()
            .and_then(|s| s.as_ref().filter(|a| a.running).map(|a| a.pid));

        if let Some(pid) = pid {
            send_wm_close_to_pid(pid);
            thread::sleep(Duration::from_millis(500));
        }

        if let Ok(mut guard) = self.child.lock() {
            if let Some(ref mut ch) = *guard {
                if ch.try_wait().ok().flatten().is_none() {
                    let _ = ch.kill();
                    let _ = ch.wait();
                }
                *guard = None;
            }
        }

        if let Ok(mut s) = self.session.lock() {
            if let Some(ref mut act) = *s {
                act.running = false;
                act.exit_code = Some(0);
            }
        }
        logger.info(
            LogCategory::Runtime,
            crate::i18n::t("runtime.log_stopped"),
        );
        Ok(())
    }
}

pub(crate) fn extract_audio_notify_key(stdout: &str) -> Option<String> {
    let marker = "SetNotifyEventQueue(key=";
    let pos = stdout.find(marker)?;
    let rest = &stdout[pos + marker.len()..];
    let end = rest.find(')')?;
    Some(rest[..end].trim().to_string())
}

impl RuntimeController {
    /// What the renderer reported about itself in the last session: chosen device,
    /// swapchain, present mode, effective resolutions and failures.
    pub fn renderer_facts(&self, paths: &AppPaths) -> Vec<String> {
        #[cfg(any(target_os = "android", switch))]
        let logs = vec![crate::platform::host::game_log(paths)];
        #[cfg(not(any(target_os = "android", switch)))]
        let logs = {
            let dir = match self.current_session() {
                Some(session) => Some(session.run_dir),
                // Whichever edition was played last.
                None => crate::catalog::SUPPORTED_TITLES
                    .iter()
                    .filter_map(|s| latest_run_dir(&paths.game_logs_dir(s.title_id)))
                    .max_by_key(|d| d.file_name().map(|n| n.to_owned())),
            };
            dir.map(|d| vec![d.join("stderr.log"), d.join("stdout.log")])
                .unwrap_or_default()
        };
        logs.iter()
            .filter_map(|p| read_head(p, 1024 * 1024))
            .flat_map(|text| renderer_lines(&text))
            .take(40)
            .collect()
    }
}

#[cfg(not(any(target_os = "android", switch)))]
fn latest_run_dir(logs: &Path) -> Option<PathBuf> {
    fs::read_dir(logs)
        .ok()?
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.is_dir() && p.file_name().is_some_and(|n| n.to_string_lossy().starts_with("run_")))
        .max()
}

fn read_head(path: &Path, limit: u64) -> Option<String> {
    use std::io::Read;
    let mut bytes = Vec::new();
    File::open(path).ok()?.take(limit).read_to_end(&mut bytes).ok()?;
    Some(String::from_utf8_lossy(&bytes).into_owned())
}

/// Picks the renderer's own initialisation and failure messages out of a runtime log.
fn renderer_lines(text: &str) -> Vec<String> {
    const FACTS: &[&str] = &[
        "using device",
        "window swapchain",
        "render target",
        "anisotropic filtering",
        "BC texture compression",
        "present mode",
        "pipeline cache",
        "output:",
    ];
    let mut seen: Vec<String> = Vec::new();
    for line in text.lines() {
        // The state of each option (graphics_options::Session); the last word on one counts.
        if let Some(at) = line.find("[graphics] ") {
            let body = line[at..].trim();
            if !body.contains("] live ") {
                let name = |l: &str| l.split_whitespace().nth(1).map(str::to_string);
                seen.retain(|s| !s.starts_with("[graphics] ") || name(s) != name(body));
                seen.push(body.to_string());
            }
            continue;
        }
        let Some(body) = line
            .split_once("[RSX vulkan] ")
            .or_else(|| line.split_once("[RSX gl] "))
            .map(|(_, b)| b.trim())
        else {
            continue;
        };
        if (FACTS.iter().any(|f| body.contains(f)) || is_renderer_problem(body))
            && !seen.iter().any(|s| s == body)
        {
            seen.push(body.to_string());
        }
    }
    seen
}

pub fn is_renderer_problem(line: &str) -> bool {
    ["failed", "FAILED", "unavailable", "disabled, continuing", "no Vulkan", "no device", "no usable", "cannot be", "missing device"]
        .iter()
        .any(|p| line.contains(p))
}

/// The runtime links the dynamic MSVC CRT; it is not bundled with the package.
#[cfg(target_os = "windows")]
fn missing_vc_runtime(runtime_dir: Option<&Path>) -> Option<&'static str> {
    ["vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll"]
        .into_iter()
        .find(|dll| {
            let app_local = runtime_dir.map(|d| d.join(dll).is_file()).unwrap_or(false);
            // SAFETY: loading a system CRT DLL runs only its standard initialisation.
            !app_local && unsafe { libloading::Library::new(dll) }.is_err()
        })
}

#[cfg(target_os = "windows")]
fn set_process_high_priority(pid: u32) {
    use windows_sys::Win32::Foundation::CloseHandle;
    use windows_sys::Win32::System::Threading::{
        OpenProcess, SetPriorityClass, HIGH_PRIORITY_CLASS, PROCESS_SET_INFORMATION,
    };
    unsafe {
        let handle = OpenProcess(PROCESS_SET_INFORMATION, 0, pid);
        if !handle.is_null() {
            SetPriorityClass(handle, HIGH_PRIORITY_CLASS);
            CloseHandle(handle);
        }
    }
}

#[cfg(target_os = "windows")]
fn is_runtime_process_already_running() -> bool {
    use windows_sys::Win32::Foundation::{CloseHandle, INVALID_HANDLE_VALUE};
    use windows_sys::Win32::System::Diagnostics::ToolHelp::{
        CreateToolhelp32Snapshot, Process32FirstW, Process32NextW, PROCESSENTRY32W,
        TH32CS_SNAPPROCESS,
    };

    unsafe {
        let snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if snap == INVALID_HANDLE_VALUE || snap.is_null() {
            return false;
        }
        let mut entry: PROCESSENTRY32W = std::mem::zeroed();
        entry.dwSize = std::mem::size_of::<PROCESSENTRY32W>() as u32;
        let mut found = false;
        if Process32FirstW(snap, &mut entry) != 0 {
            loop {
                let len = entry
                    .szExeFile
                    .iter()
                    .position(|&c| c == 0)
                    .unwrap_or(entry.szExeFile.len());
                let name = String::from_utf16_lossy(&entry.szExeFile[..len]);
                if name.eq_ignore_ascii_case("ps3-native-module.exe") {
                    found = true;
                    break;
                }
                if Process32NextW(snap, &mut entry) == 0 {
                    break;
                }
            }
        }
        CloseHandle(snap);
        found
    }
}

#[cfg(target_os = "windows")]
fn resize_game_window(target_pid: u32, client_w: i32, client_h: i32) -> bool {
    use windows_sys::Win32::Foundation::{BOOL, HWND, LPARAM, RECT};
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        AdjustWindowRect, EnumWindows, GetWindowLongW, GetWindowThreadProcessId, IsWindowVisible,
        SetWindowPos, GWL_STYLE, SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOZORDER,
    };

    struct FindCtx {
        pid: u32,
        hwnd: HWND,
    }

    unsafe extern "system" fn enum_proc(hwnd: HWND, lparam: LPARAM) -> BOOL {
        let ctx = &mut *(lparam as *mut FindCtx);
        let mut pid = 0u32;
        GetWindowThreadProcessId(hwnd, &mut pid);
        if pid == ctx.pid && IsWindowVisible(hwnd) != 0 {
            ctx.hwnd = hwnd;
            return 0; // stop enumeration
        }
        1
    }

    unsafe {
        let mut ctx = FindCtx {
            pid: target_pid,
            hwnd: std::ptr::null_mut(),
        };
        EnumWindows(Some(enum_proc), &mut ctx as *mut FindCtx as LPARAM);
        if ctx.hwnd.is_null() {
            return false;
        }
        let style = GetWindowLongW(ctx.hwnd, GWL_STYLE) as u32;
        let mut rect = RECT {
            left: 0,
            top: 0,
            right: client_w,
            bottom: client_h,
        };
        AdjustWindowRect(&mut rect, style, 0);
        SetWindowPos(
            ctx.hwnd,
            std::ptr::null_mut(),
            0,
            0,
            rect.right - rect.left,
            rect.bottom - rect.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE,
        ) != 0
    }
}

#[cfg(target_os = "windows")]
fn send_wm_close_to_pid(target_pid: u32) {
    use windows_sys::Win32::Foundation::{BOOL, HWND, LPARAM};
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        EnumWindows, GetWindowThreadProcessId, PostMessageW, WM_CLOSE,
    };

    unsafe extern "system" fn enum_proc(hwnd: HWND, lparam: LPARAM) -> BOOL {
        let target = lparam as u32;
        let mut pid = 0u32;
        GetWindowThreadProcessId(hwnd, &mut pid);
        if pid == target {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
        1
    }

    unsafe {
        EnumWindows(Some(enum_proc), target_pid as LPARAM);
    }
}

/// App-private folders cannot be opened by a file manager; Android offers sharing instead.
#[cfg(any(target_os = "android", switch))]
pub fn open_in_explorer(_path: &Path) {}

/// Opens a folder or file in Windows Explorer safely (no shell string concatenation).
#[cfg(target_os = "windows")]
pub fn open_in_explorer(path: &Path) {
    if path.exists() {
        let _ = Command::new("explorer.exe").arg(path).spawn();
    }
}

#[cfg(all(target_os = "linux", not(switch)))]
fn set_process_high_priority(_pid: u32) { /* Linux scheduling priority requires privileges; keep normal priority. */
}

#[cfg(all(target_os = "linux", not(switch)))]
fn is_runtime_process_already_running() -> bool {
    std::fs::read_dir("/proc")
        .ok()
        .into_iter()
        .flatten()
        .flatten()
        .any(|entry| {
            entry
                .file_name()
                .to_string_lossy()
                .parse::<u32>()
                .ok()
                .and_then(|pid| {
                    std::fs::read_link(entry.path().join("exe"))
                        .ok()
                        .map(|exe| (pid, exe))
                })
                .map(|(pid, exe)| {
                    pid != std::process::id()
                        && exe.file_name().map(|n| n == "ps3-native").unwrap_or(false)
                })
                .unwrap_or(false)
        })
}

#[cfg(all(target_os = "linux", not(switch)))]
fn resize_game_window(_pid: u32, _client_w: i32, _client_h: i32) -> bool {
    false
}

#[cfg(all(target_os = "linux", not(switch)))]
fn send_wm_close_to_pid(pid: u32) {
    let _ = std::process::Command::new("kill")
        .args(["-TERM", &pid.to_string()])
        .spawn();
}

#[cfg(all(target_os = "linux", not(switch)))]
pub fn open_in_explorer(path: &Path) {
    if path.exists() {
        let _ = Command::new("xdg-open").arg(path).spawn();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn renderer_facts_keep_configuration_and_failures_only() {
        let log = "[boot] x\n[RSX vulkan] using device 0: Adreno (TM) 610\n[RSX vulkan] fragment program 1: 3 instrs -> ok\n[RSX vulkan] using device 0: Adreno (TM) 610\n[RSX vulkan] vkQueuePresentKHR failed (VkResult -4)\n";
        let facts = renderer_lines(log);
        assert_eq!(facts.len(), 2);
        assert!(!is_renderer_problem(&facts[0]));
        assert!(is_renderer_problem(&facts[1]));
    }

    #[test]
    fn shader_preparation_reaches_the_runtime_environment() {
        let dir = std::env::temp_dir().join(format!("s4-prep-env-{}", std::process::id()));
        let mut cmd = Command::new("true");
        prepare_shaders(&mut cmd, &dir);
        if SHADER_SEED.is_empty() {
            assert_eq!(cmd.get_envs().count(), 0);
            return;
        }
        let has = |key: &str, value: &std::ffi::OsStr| {
            cmd.get_envs().any(|(k, v)| k == key && v == Some(value))
        };
        assert!(has("PS3RECOMP_PREP", "1".as_ref()));
        assert!(has("PS3RECOMP_PREP_DIR", dir.as_os_str()));
        assert_eq!(fs::read(dir.join("seed.bin")).unwrap(), SHADER_SEED);
        let _ = fs::remove_dir_all(&dir);
    }

    /// The list holds shaders already translated by these files. When they
    /// change, record it again (scripts/make-shader-seed.py) and update this.
    #[test]
    fn shader_seed_matches_the_generators() {
        let video = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../runtime/linux/ps3-native/external/ps3recomp/libs/video");
        for (file, sha) in [
            ("rsx_vp_decompiler.c", "6a8fb7a2e203135e2d2ce34d65555bbdec443cc4ac073539a2722efc4cba3420"),
            ("rsx_fp_decompiler.c", "06371c0946bd0326416d36f36c108eac0e3c6eaf4300a6a3fdea40036942842e"),
        ] {
            let now = crate::game_format::sha256_file(&video.join(file)).unwrap();
            assert!(now.eq_ignore_ascii_case(sha), "{file} changed: record the shader list again");
        }
    }

    #[test]
    fn trophy_language_reaches_the_runtime_environment() {
        let dir = std::env::temp_dir().join(format!("s4-trophy-env-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        for (code, _) in crate::i18n::supported_languages() {
            let mut cmd = Command::new("true");
            apply_trophy_lang(&mut cmd, code, &dir);
            let get = |key: &str| {
                cmd.get_envs()
                    .find(|(k, _)| *k == key)
                    .and_then(|(_, v)| v.map(PathBuf::from))
            };
            assert_eq!(get("SONIC4_TROPHY_LANG"), Some(PathBuf::from(code)));
            let sup = get("SONIC4_TROPHY_SUPPLEMENTARY");
            if crate::trophies::has_native_trp_text(code) {
                assert!(sup.is_none(), "{code} has its own text in the pack");
            } else {
                let path = sup.unwrap_or_else(|| panic!("{code} has no supplement"));
                assert!(path.starts_with(&dir));
                let expected = crate::trophies::supplementary_for(code)
                    .and_then(crate::trophies::supplementary_text)
                    .unwrap();
                assert_eq!(fs::read_to_string(path).unwrap(), expected);
            }
        }
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn unprepared_language_is_reported_and_never_silent() {
        let dir = std::env::temp_dir().join(format!("s4-l10n-env-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        let logger = AppLogger::new(dir.clone());
        let absent = dir.join("absent.cpk");
        for (code, _) in crate::i18n::supported_languages() {
            let (env, warning) = game_language(&absent, code, &dir.join("l10n"), None, &[], &logger);
            let get = |key| env.iter().find(|(k, _)| *k == key).map(|(_, v)| v.as_str());
            assert_eq!(get("SONIC4_LANG"), Some(*code));
            assert_eq!(get("PS3_LANG"), Some(sonic4_l10n::fallback_language(code)));
            assert!(get("SONIC4_L10N_PATCH").is_none());
            let redraw = sonic4_l10n::slot(code).expect("every launcher language has a slot").redraw;
            assert_eq!(warning.is_some(), redraw, "{code}");
        }
        let _ = fs::remove_dir_all(&dir);
    }
}
