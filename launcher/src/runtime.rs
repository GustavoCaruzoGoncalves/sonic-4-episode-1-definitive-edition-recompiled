use crate::catalog::{default_title, InstalledGameRecord};
use crate::config::{AudioConfig, DisplayMode, GraphicsConfig, InputConfig, LinuxOverlayConfig};
use crate::logging::{AppLogger, LogCategory};
use crate::paths::{AppPaths, DiscoveredToolchain};
use chrono::Local;
use std::fs::{self, File};
#[cfg(target_os = "windows")]
use std::os::windows::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};

#[cfg(target_os = "windows")]
const CREATE_NO_WINDOW: u32 = 0x0800_0000;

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
    child: Arc<Mutex<Option<Child>>>,
}

impl RuntimeController {
    pub fn new() -> Self {
        Self {
            session: Arc::new(Mutex::new(None)),
            child: Arc::new(Mutex::new(None)),
        }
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

    /// Validates installation and launches the native Windows runtime executable directly
    /// (without shell interpolation, hidden console for stdout/stderr, visible game window).
    #[allow(clippy::too_many_arguments)]
    pub fn launch_game(
        &self,
        record: &InstalledGameRecord,
        graphics: &GraphicsConfig,
        audio: &AudioConfig,
        input: &InputConfig,
        keys_file: Option<&Path>,
        overlay: &LinuxOverlayConfig,
        paths: &AppPaths,
        toolchain: &DiscoveredToolchain,
        logger: &AppLogger,
    ) -> Result<u32, String> {
        if self.is_running() || is_runtime_process_already_running() {
            #[cfg(target_os = "windows")]
            let proc_name = "ps3-native-module.exe";
            #[cfg(target_os = "linux")]
            let proc_name = "ps3-native";
            #[cfg(not(any(target_os = "windows", target_os = "linux")))]
            let proc_name = "runtime";
            return Err(
                format!("Já existe uma instância do jogo ({proc_name}) em execução. Feche-a antes de iniciar novamente.")
                    .to_string(),
            );
        }

        // Pre-launch integrity checks + auto-sync the runtime bundled with this launcher if it changed
        let exe_path = PathBuf::from(&record.runtime_exe_path);
        if let Some(ref bundled_exe) = toolchain.promoted_runtime_exe {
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
                            "Runtime do jogo atualizado automaticamente para a versão mais recente empacotada no launcher.",
                        );
                    }
                }
                // The OpenGL build imports spirv-cross-c-shared.dll at load time.
                // Windows looks next to the prepared exe, not next to the launcher.
                if let (Some(src_dir), Some(dst_dir)) = (bundled_exe.parent(), exe_path.parent()) {
                    if let Ok(entries) = fs::read_dir(src_dir) {
                        for entry in entries.flatten() {
                            let src = entry.path();
                            let is_dll = src
                                .extension()
                                .and_then(|e| e.to_str())
                                .map(|e| e.eq_ignore_ascii_case("dll"))
                                .unwrap_or(false);
                            if !is_dll {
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
            return Err(format!(
                "Executável do runtime não encontrado: {}. Execute a preparação novamente.",
                exe_path.display()
            ));
        }
        if !elf_path.is_file() {
            return Err(format!(
                "Arquivo ELF decriptado não encontrado: {}. Execute a preparação novamente.",
                elf_path.display()
            ));
        }
        let disc_cpk = vfs_root.join("PS3_GAME").join("USRDIR").join("data.cpk");
        if !disc_cpk.is_file() {
            return Err(
                "Assets do jogo ausentes (PS3_GAME/USRDIR/data.cpk). Reimporte ou repare a instalação."
                    .to_string(),
            );
        }

        #[cfg(target_os = "windows")]
        if let Some(missing) = missing_vc_runtime(exe_path.parent()) {
            return Err(format!(
                "Microsoft Visual C++ Redistributable 2015-2022 (x64) não encontrado ({missing}). \
                 Instale-o a partir de https://aka.ms/vs/17/release/vc_redist.x64.exe e tente novamente."
            ));
        }

        fs::create_dir_all(&state_dir)
            .map_err(|e| format!("Falha ao garantir pasta de estado: {e}"))?;

        // Ensure PSN HDD content (/dev_hdd0/game/<TITLE_ID>/USRDIR/data.cpk) is populated before launch.
        // Without this file, cellGameContentPermit resolves an empty USRDIR and the game stays on a black screen.
        let hdd_usrdir = state_dir
            .join("dev_hdd0")
            .join("game")
            .join(&record.title_id)
            .join("USRDIR");
        let hdd_cpk = hdd_usrdir.join("data.cpk");
        if !hdd_cpk.is_file() {
            fs::create_dir_all(&hdd_usrdir).map_err(|e| {
                format!(
                    "Falha ao preparar dev_hdd0/game/{}/USRDIR: {e}",
                    record.title_id
                )
            })?;
            if fs::hard_link(&disc_cpk, &hdd_cpk).is_err() {
                fs::copy(&disc_cpk, &hdd_cpk).map_err(|e| {
                    format!(
                        "Falha ao vincular data.cpk em dev_hdd0/game/{}/USRDIR: {e}",
                        record.title_id
                    )
                })?;
            }
            logger.info(
                LogCategory::Runtime,
                format!(
                    "Conteúdo HDD restaurado automaticamente: dev_hdd0/game/{}/USRDIR/data.cpk",
                    record.title_id
                ),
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
        if let Some(keys_path) = keys_file.filter(|k| k.is_file()) {
            let spec = crate::catalog::default_title();
            let rap_path = paths
                .game_license_dir(&record.title_id)
                .join(spec.expected_rap_filename);
            if rap_path.is_file() {
                if let (Ok(keys), Ok(rap_raw)) = (
                    sonic4_prep::keys::KeyStore::load(keys_path),
                    fs::read(&rap_path),
                ) {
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
                                            format!(
                                                "Licença retail aplicada: {}",
                                                side.display()
                                            ),
                                        );
                                    }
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
            .map_err(|e| format!("Falha ao criar pasta de logs da sessão: {e}"))?;

        let stdout_path = run_dir.join("stdout.log");
        let stderr_path = run_dir.join("stderr.log");
        let framelog_path = run_dir.join("framelog.txt");

        let stdout_file =
            File::create(&stdout_path).map_err(|e| format!("Falha ao criar stdout.log: {e}"))?;
        let stderr_file =
            File::create(&stderr_path).map_err(|e| format!("Falha ao criar stderr.log: {e}"))?;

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
        // EDAT/SDAT readers in the runtime take keys only from the user's file.
        if let Some(k) = keys_file.filter(|k| k.is_file()) {
            cmd.env("PS3RECOMP_KEYS_FILE", k);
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

        // Graphics configuration (Vulkan / OpenGL; default remains Vulkan)
        cmd.env("PS3RECOMP_GRAPHICS_BACKEND", graphics.backend.env_value())
            .env("PS3RECOMP_VK_WINDOW", "1")
            .env("PS3RECOMP_VK_WIDTH", graphics.width.to_string())
            .env("PS3RECOMP_VK_HEIGHT", graphics.height.to_string())
            .env(
                "PS3_VIDEO_RES",
                graphics.ps3_video_res.env_value().unwrap_or(if graphics.height >= 1080 {
                    "1080p"
                } else {
                    "720p"
                }),
            )
            .env("PS3RECOMP_GL_WINDOW", "1")
            .env("PS3RECOMP_GL_WIDTH", graphics.width.to_string())
            .env("PS3RECOMP_GL_HEIGHT", graphics.height.to_string())
            .env(
                "PS3RECOMP_GL_GUEST_PROGRAMS",
                if graphics.guest_shader_programs {
                    "1"
                } else {
                    "0"
                },
            )
            .env(
                "PS3RECOMP_GL_ANISO",
                if graphics.anisotropic_filter >= 2 {
                    graphics.anisotropic_filter.to_string()
                } else {
                    "auto".to_string()
                },
            )
            .env(
                "PS3RECOMP_GL_FPS",
                if graphics.fps_logging { "1" } else { "0" },
            )
            .env("PS3RECOMP_ASPECT_RATIO", graphics.aspect_ratio.env_value())
            .env(
                "PS3RECOMP_VK_OUTPUT_FILTER",
                graphics.output_filter.env_value(),
            )
            .env(
                "PS3RECOMP_VK_GUEST_PROGRAMS",
                if graphics.guest_shader_programs {
                    "1"
                } else {
                    "0"
                },
            )
            .env(
                "PS3RECOMP_VK_DIRECT_PRESENT",
                if graphics.direct_present { "1" } else { "0" },
            )
            .env(
                "PS3RECOMP_VK_FPS",
                if graphics.fps_logging { "1" } else { "0" },
            )
            .env("PS3RECOMP_OVERLAY", "0")
            .env("RSX_VK_PRESENT_MODE", graphics.present_mode.env_value())
            .env(
                "RSX_VK_SYNC",
                if graphics.gpu_sync_strict { "1" } else { "0" },
            )
            .env(
                "VK_DRAW_BATCH",
                if graphics.draw_batching { "1" } else { "0" },
            )
            .env(
                "VK_DRAW_BATCH_FULL_BARRIER",
                if graphics.draw_batch_full_barrier {
                    "1"
                } else {
                    "0"
                },
            );

        // Validated RPCS3-style graphics features (runtime C/C++ verified in Splash Hill Act 1)
        cmd.env(
            "PS3RECOMP_VK_ANISO",
            if graphics.anisotropic_filter >= 2 {
                graphics.anisotropic_filter.to_string()
            } else {
                "auto".to_string()
            },
        )
        .env("PS3RECOMP_VK_MSAA", graphics.anti_aliasing.env_value())
        .env("PS3RECOMP_GL_MSAA", graphics.anti_aliasing.env_value())
        .env("PS3RECOMP_VK_SHADER_MODE", graphics.shader_mode.env_value())
        .env(
            "PS3RECOMP_VK_SHADER_QUALITY",
            graphics.shader_quality.env_value(),
        )
        .env(
            "PS3RECOMP_RSX_WCB",
            if graphics.write_color_buffers {
                "1"
            } else {
                "0"
            },
        )
        .env(
            "PS3RECOMP_RSX_WDB",
            if graphics.write_depth_buffer {
                "1"
            } else {
                "0"
            },
        )
        .env(
            "PS3RECOMP_RSX_RCB",
            if graphics.read_color_buffers {
                "1"
            } else {
                "0"
            },
        )
        .env(
            "PS3RECOMP_RSX_RDB",
            if graphics.read_depth_buffer { "1" } else { "0" },
        )
        .env(
            "PS3RECOMP_RSX_STRICT",
            if graphics.strict_rendering_mode {
                "1"
            } else {
                "0"
            },
        )
        .env(
            "PS3RECOMP_RSX_MT",
            if graphics.multithreaded_rsx { "1" } else { "0" },
        );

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
        }

        if !graphics.vulkan_device_override.trim().is_empty() {
            cmd.env(
                "PS3RECOMP_VK_DEVICE",
                graphics.vulkan_device_override.trim(),
            );
        }

        if graphics.frame_wait_ms > 0 {
            cmd.env("PS3_FRAME_WAIT", graphics.frame_wait_ms.to_string());
        }

        // Audio configuration (real cellAudio.c variables)
        cmd.env(
            "PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1",
            if audio.downmixer_enabled { "1" } else { "0" },
        );
        if !audio.enabled {
            cmd.env("PS3_NO_AUDIO", "1");
        }
        if audio.muted {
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

        // MangoHud stays out of the process unless this launch asked for it.
        // LD_PRELOAD keeps the game as the child the launcher already tracks.
        #[cfg(target_os = "linux")]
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
                    "MangoHud ativo só neste processo do jogo.",
                );
            } else {
                cmd.env_remove("MANGOHUD");
            }
        }
        #[cfg(not(target_os = "linux"))]
        {
            let _ = overlay;
        }

        logger.info(
            LogCategory::Runtime,
            format!(
                "Iniciando {} ({}) | {} | PS3_PRIO_START=1",
                record.title,
                record.title_id,
                graphics.summary_line()
            ),
        );

        let child = cmd
            .spawn()
            .map_err(|e| format!("Falha ao iniciar o executável do jogo: {e}"))?;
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
        let expected_key = default_title().expected_audio_notify_key.to_string();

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
                                    format!(
                                        "AUDIO_KEY=OK ({}) — sessão válida com áudio e dados.",
                                        found_key
                                    ),
                                );
                                AudioKeyVerdict::Ok(found_key)
                            } else {
                                logger_bg.error(
                                    LogCategory::Runtime,
                                    format!(
                                        "AUDIO_KEY=FAIL ({}) — sessão inválida (sem som / fases pretas). Feche e tente novamente.",
                                        found_key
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
                            format!(
                                "Resolução da janela do jogo ajustada para {}×{} (swapchain Vulkan atualizado).",
                                target_w, target_h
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
                        format!(
                            "Processo do jogo (PID {}) encerrado com código {}.",
                            pid, code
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
            "Jogo encerrado pelo usuário via launcher.",
        );
        Ok(())
    }
}

fn extract_audio_notify_key(stdout: &str) -> Option<String> {
    let marker = "SetNotifyEventQueue(key=";
    let pos = stdout.find(marker)?;
    let rest = &stdout[pos + marker.len()..];
    let end = rest.find(')')?;
    Some(rest[..end].trim().to_string())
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

/// Opens a folder or file in Windows Explorer safely (no shell string concatenation).
#[cfg(target_os = "windows")]
pub fn open_in_explorer(path: &Path) {
    if path.exists() {
        let _ = Command::new("explorer.exe").arg(path).spawn();
    }
}

#[cfg(target_os = "linux")]
fn set_process_high_priority(_pid: u32) { /* Linux scheduling priority requires privileges; keep normal priority. */
}

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
fn resize_game_window(_pid: u32, _client_w: i32, _client_h: i32) -> bool {
    false
}

#[cfg(target_os = "linux")]
fn send_wm_close_to_pid(pid: u32) {
    let _ = std::process::Command::new("kill")
        .args(["-TERM", &pid.to_string()])
        .spawn();
}

#[cfg(target_os = "linux")]
pub fn open_in_explorer(path: &Path) {
    if path.exists() {
        let _ = Command::new("xdg-open").arg(path).spawn();
    }
}
