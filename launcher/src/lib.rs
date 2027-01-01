//! Sonic 4 Recomp launcher: one egui application shared by Windows, Linux, Android and the Switch.
//! Platform differences are isolated in [`platform`].

#[cfg(switch)]
extern crate nx_eframe as eframe;

pub mod app;
#[cfg(not(switch))]
pub mod auto_graphics;
pub mod catalog;
pub mod config;
#[cfg(not(switch))]
pub mod device;
pub mod diagnostics;
pub mod beta_levels;
pub mod gameplay;
pub mod game_format;
pub mod game_menu;
pub mod mod_archive;
pub mod mods;
pub mod glyphs;
pub mod graphics_options;
pub mod hardware;
pub mod i18n;
pub mod input;
pub mod logging;
pub mod online;
pub mod paths;
pub mod perf_overlay;
pub mod pipeline;
pub mod classic_sonic;
pub mod phone_textures;
pub mod platform;
#[cfg(not(any(target_os = "android", switch)))]
pub mod quick_menu;
#[cfg(not(any(target_os = "android", switch)))]
pub mod recomp_cli;
pub mod recomp_channel;
pub mod retroachievements;
pub mod runtime;
#[cfg(target_os = "android")]
#[path = "runtime_android.rs"]
mod runtime_handheld;
#[cfg(switch)]
#[path = "runtime_switch.rs"]
mod runtime_handheld;
#[cfg(any(switch, test))]
mod touch_conf;
pub mod trophies;
pub mod ui;
pub mod updater;

#[cfg(not(any(target_os = "android", switch)))]
use app::LauncherApp;
#[cfg(not(any(target_os = "android", switch)))]
use eframe::egui;

#[cfg(not(any(target_os = "android", switch)))]
pub fn run_desktop() -> eframe::Result<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    if args.iter().any(|a| a == "--apply-update") {
        std::process::exit(updater::install::run_helper(&args));
    }
    if let Some(code) = recomp_cli::try_run(&args) {
        std::process::exit(code);
    }

    let default_paths = paths::AppPaths::new(paths::AppPaths::default_data_root());
    let (config, _) = config::LauncherConfig::load_or_default(&default_paths.config_file());
    if let Some(lang) = config.language.as_deref() {
        i18n::set_language(lang);
    } else {
        i18n::set_language(&i18n::detect_os_language());
    }

    let icon = window_icon();
    let native_options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title(i18n::t("app.title"))
            .with_inner_size([1240.0, 780.0])
            .with_min_inner_size([960.0, 620.0])
            .with_drag_and_drop(true)
            .with_icon(icon),
        ..Default::default()
    };

    eframe::run_native(
        "Sonic 4 Recomp Launcher",
        native_options,
        Box::new(|cc| {
            platform::install_fonts(&cc.egui_ctx);
            Ok(Box::new(LauncherApp::new(cc)))
        }),
    )
}

#[cfg(target_os = "android")]
mod android_entry;
#[cfg(target_os = "android")]
pub use android_entry::run_android;

#[cfg(not(any(target_os = "android", switch)))]
fn window_icon() -> egui::IconData {
    let image = image::load_from_memory(include_bytes!("../assets/branding/app-icon.png")).expect("bundled icon").to_rgba8();
    egui::IconData { width: image.width(), height: image.height(), rgba: image.into_raw() }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::{Path, PathBuf};

    fn env_file(name: &str) -> Option<PathBuf> {
        std::env::var_os(name)
            .map(PathBuf::from)
            .filter(|p| p.is_file())
    }

    #[test]
    fn test_config_roundtrip_and_presets() {
        let tmp = std::env::temp_dir().join("sonic4_launcher_cfg_test");
        let _ = std::fs::remove_dir_all(&tmp);
        std::fs::create_dir_all(&tmp).unwrap();
        let cfg_path = tmp.join("launcher_config.toml");

        let mut cfg = config::LauncherConfig::default();
        cfg.global_graphics
            .apply_preset(config::GraphicsPreset::Quality);
        cfg.keys_file = Some("C:/keys/sonic4.keys".to_string());
        assert!(cfg.global_graphics.ultrawide, "on by default");
        assert_eq!(cfg.global_graphics.aspect_env_value(), "auto");
        cfg.global_graphics.ultrawide = false;
        assert_eq!(cfg.global_graphics.fps_limit, 60);
        cfg.global_graphics.fps_limit = 144;
        assert_eq!(cfg.global_graphics.width, 2560);
        assert_eq!(
            cfg.global_graphics.present_mode,
            config::PresentModeSetting::Fifo
        );

        cfg.save_atomic(&cfg_path).unwrap();
        let (loaded, warn) = config::LauncherConfig::load_or_default(&cfg_path);
        assert!(warn.is_none());
        assert_eq!(loaded.global_graphics.width, 2560);
        assert!(!loaded.global_graphics.ultrawide);
        assert_eq!(loaded.global_graphics.fps_limit, 144);
        assert!(!loaded.global_graphics.fps_custom);
        // Custom, unlimited, out of range, and a value from an older file.
        for (saved, expected, custom) in [(75, 75, true), (0, 0, false), (5, 30, true), (5000, 1000, true), (240, 240, false)] {
            cfg.global_graphics.fps_limit = saved;
            cfg.global_graphics.clamp();
            cfg.save_atomic(&cfg_path).unwrap();
            let g = config::LauncherConfig::load_or_default(&cfg_path).0.global_graphics;
            assert_eq!((g.fps_limit, g.fps_custom), (expected, custom), "saved {saved}");
            cfg.global_graphics.fps_custom = false;
        }
        assert_eq!(loaded.global_graphics.aspect_env_value(), "16:9");
        assert!(loaded.keys_file.is_none(), "legacy keys_file must not be written back");
        let _ = std::fs::remove_dir_all(&tmp);
    }

    /// End-to-end import with real user files. Skipped unless
    /// SONIC4_TEST_PKG, SONIC4_TEST_RAP and SONIC4_RUNTIME_EXE are set.
    #[test]
    fn test_end_to_end_pipeline_with_user_files() {
        let (Some(pkg), Some(rap)) = (
            env_file("SONIC4_TEST_PKG"),
            env_file("SONIC4_TEST_RAP"),
        ) else {
            eprintln!("skipped: SONIC4_TEST_PKG / SONIC4_TEST_RAP not set");
            return;
        };
        let toolchain = paths::DiscoveredToolchain::discover_with_options(None, true);
        if toolchain.promoted_runtime_exe.is_none() {
            eprintln!("skipped: SONIC4_RUNTIME_EXE not set");
            return;
        }
        let tmp_root = std::env::temp_dir().join("sonic4_launcher_e2e_test");
        let _ = std::fs::remove_dir_all(&tmp_root);
        let paths = paths::AppPaths::new(tmp_root.clone());
        let logger = logging::AppLogger::new(paths.launcher_logs_dir());
        let req = pipeline::PipelineRequest {
            input: pipeline::PipelineInput::Manual {
                source_path: pkg,
                rap_path: Some(rap),
            },
            paths: paths.clone(),
            toolchain,
            installed: Default::default(),
        };
        let handle = pipeline::start_preparation_async(req, logger);
        loop {
            let snap = handle.progress.lock().unwrap().clone();
            if !snap.running {
                assert_eq!(
                    snap.stage,
                    pipeline::PipelineStage::Completed,
                    "{:?} | {:?}",
                    snap.error,
                    snap.log_lines
                );
                let rec = snap.result.expect("record");
                assert_eq!(rec.title_id, "NPEB00153");
                assert_eq!(rec.elf_sha256, catalog::default_title().expected_elf_sha256);
                assert!(Path::new(&rec.runtime_exe_path).is_file());
                let hdd_cpk =
                    Path::new(&rec.state_dir).join("dev_hdd0/game/NPEB00153/USRDIR/data.cpk");
                assert!(hdd_cpk.metadata().unwrap().len() > 100_000_000);

                let zip_path = tmp_root.join("diag.zip");
                let mut cfg = config::LauncherConfig::default();
                cfg.installed_games
                    .insert(rec.title_id.clone(), rec.clone());
                let hw = hardware::HardwareReport::detect();
                diagnostics::export_diagnostic_bundle(&zip_path, &cfg, &hw, &paths, None).unwrap();
                let mut archive =
                    zip::ZipArchive::new(std::fs::File::open(&zip_path).unwrap()).unwrap();
                for i in 0..archive.len() {
                    let name = archive.by_index(i).unwrap().name().to_ascii_lowercase();
                    assert!(
                        !name.ends_with(".rap") && !name.ends_with(".keys"),
                        "private file in diagnostics: {name}"
                    );
                }
                break;
            }
            std::thread::sleep(std::time::Duration::from_millis(100));
        }
        let _ = std::fs::remove_dir_all(&tmp_root);
    }

    fn make_synthetic_pkg_header(cid: &str) -> Vec<u8> {
        let mut buf = vec![0u8; 0x100];
        buf[0..4].copy_from_slice(b"\x7fPKG");
        buf[4..6].copy_from_slice(&0x8000u16.to_be_bytes());
        buf[6..8].copy_from_slice(&0x0001u16.to_be_bytes());
        let cid_b = cid.as_bytes();
        buf[0x30..0x30 + cid_b.len()].copy_from_slice(cid_b);
        buf
    }

    fn write_test_zip(path: &Path, entries: &[(&str, &[u8])]) {
        use std::io::Write;
        let f = std::fs::File::create(path).unwrap();
        let mut zw = zip::ZipWriter::new(f);
        let opts = zip::write::SimpleFileOptions::default()
            .compression_method(zip::CompressionMethod::Deflated);
        for &(name, data) in entries {
            zw.start_file(name, opts).unwrap();
            zw.write_all(data).unwrap();
        }
        zw.finish().unwrap();
    }

    #[test]
    fn test_real_user_zip_inspect_when_provided() {
        let Some(zip_path) = env_file("SONIC4_TEST_ZIP") else {
            eprintln!("skipped: SONIC4_TEST_ZIP not set");
            return;
        };
        let _guard = i18n::test_lock();
        i18n::set_language("en");
        let inspection = game_format::zip_import::inspect_game_zip(&zip_path)
            .unwrap_or_else(|e| panic!("real ZIP rejected: {e}"));
        assert!(inspection.is_ready_to_import());
        assert_eq!(inspection.pkg.title_id, "NPEB00153");
        assert!(inspection.rap.unwrap().candidate.filename.to_ascii_lowercase().ends_with(".rap"));
    }

    /// Full ZIP import with the user's real archive. Skipped unless
    /// SONIC4_TEST_ZIP and SONIC4_RUNTIME_EXE are set.
    #[test]
    fn test_real_user_zip_pipeline_when_provided() {
        let Some(zip_path) = env_file("SONIC4_TEST_ZIP") else {
            eprintln!("skipped: SONIC4_TEST_ZIP not set");
            return;
        };
        let toolchain = paths::DiscoveredToolchain::discover_with_options(None, true);
        if toolchain.promoted_runtime_exe.is_none() {
            eprintln!("skipped: SONIC4_RUNTIME_EXE not set");
            return;
        }
        let inspection = game_format::zip_import::inspect_game_zip(&zip_path)
            .unwrap_or_else(|e| panic!("real ZIP rejected: {e}"));
        assert!(inspection.is_ready_to_import());
        let tmp_root = std::env::temp_dir().join("sonic4_launcher_zip_e2e_test");
        let _ = std::fs::remove_dir_all(&tmp_root);
        let paths = paths::AppPaths::new(tmp_root.clone());
        let logger = logging::AppLogger::new(paths.launcher_logs_dir());
        let req = pipeline::PipelineRequest {
            input: pipeline::PipelineInput::ZipArchive(inspection),
            paths: paths.clone(),
            toolchain,
            installed: Default::default(),
        };
        let handle = pipeline::start_preparation_async(req, logger);
        loop {
            let snap = handle.progress.lock().unwrap().clone();
            if !snap.running {
                assert_eq!(
                    snap.stage,
                    pipeline::PipelineStage::Completed,
                    "{:?} | {:?}",
                    snap.error,
                    snap.log_lines
                );
                let rec = snap.result.expect("record");
                assert_eq!(rec.title_id, "NPEB00153");
                assert_eq!(rec.elf_sha256, catalog::default_title().expected_elf_sha256);
                assert!(Path::new(&rec.runtime_exe_path).is_file());
                break;
            }
            std::thread::sleep(std::time::Duration::from_millis(100));
        }
        let _ = std::fs::remove_dir_all(&tmp_root);
    }

    /// A trial edition and the package that unlocks it, with the user's real archives. Skipped
    /// unless SONIC4_TEST_TRIAL_ZIP and the runtime of that edition are set;
    /// SONIC4_TEST_UNLOCK_ZIP adds the second half.
    #[test]
    fn test_real_trial_edition_when_provided() {
        let Some(trial) = env_file("SONIC4_TEST_TRIAL_ZIP") else {
            eprintln!("skipped: SONIC4_TEST_TRIAL_ZIP not set");
            return;
        };
        let toolchain = paths::DiscoveredToolchain::discover_with_options(None, true);
        let tmp_root = std::env::temp_dir().join("sonic4_launcher_trial_e2e_test");
        let _ = std::fs::remove_dir_all(&tmp_root);
        let paths = paths::AppPaths::new(tmp_root.clone());
        let mut installed = std::collections::BTreeMap::new();
        let run = |zip: &Path, installed: &std::collections::BTreeMap<String, catalog::InstalledGameRecord>| {
            let inspection = game_format::zip_import::inspect_game_zip(zip).unwrap();
            let handle = pipeline::start_preparation_async(
                pipeline::PipelineRequest {
                    input: pipeline::PipelineInput::ZipArchive(inspection),
                    paths: paths.clone(),
                    toolchain: toolchain.clone(),
                    installed: installed.clone(),
                },
                logging::AppLogger::new(paths.launcher_logs_dir()),
            );
            loop {
                let snap = handle.progress.lock().unwrap().clone();
                if !snap.running {
                    return snap.result.ok_or(snap.error);
                }
                std::thread::sleep(std::time::Duration::from_millis(100));
            }
        };
        let unlock = env_file("SONIC4_TEST_UNLOCK_ZIP");
        if let Some(unlock) = &unlock {
            assert!(run(unlock, &installed).is_err(), "unlocked a game that is not installed");
        }
        let rec = run(&trial, &installed).unwrap();
        let spec = rec.spec().unwrap();
        assert!(spec.is_trial() && rec.is_locked_trial());
        assert_eq!(rec.elf_sha256, spec.expected_elf_sha256);
        installed.insert(rec.title_id.clone(), rec.clone());
        if let Some(unlock) = &unlock {
            let full = run(unlock, &installed).unwrap();
            assert!(!full.is_locked_trial());
            let edat = format!("dev_hdd0/home/00000001/exdata/{}.edat", spec.unlock_content_id.unwrap());
            assert!(Path::new(&full.state_dir).join(edat).is_file());
            // Importing the game again does not lose the licence.
            assert!(!run(&trial, &installed).unwrap().is_locked_trial());
        }
        let _ = std::fs::remove_dir_all(&tmp_root);
    }

    #[test]
    fn test_zip_import_edge_cases_and_security() {
        let dir = std::env::temp_dir().join("sonic4_zip_unit_tests");
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();

        let eu_pkg = make_synthetic_pkg_header("EP0177-NPEB00153_00-SONICDL000000000");
        let us_pkg = make_synthetic_pkg_header("UP0177-NPUB30127_00-SONICDLTRIAL0000");
        let valid_rap = [0x12u8; 16];
        let zero_rap = [0x00u8; 16];

        // 1. Root PKG + RAP
        let z_root = dir.join("root.zip");
        write_test_zip(
            &z_root,
            &[
                ("game.pkg", &eu_pkg),
                ("EP0177-NPEB00153_00-SONICDL000000000.rap", &valid_rap),
            ],
        );
        let r = game_format::zip_import::inspect_game_zip(&z_root).unwrap();
        assert!(r.is_ready_to_import());

        // 2. Nested folder + uppercase extensions + spaces + non-ASCII
        let z_nested = dir.join("nested.zip");
        write_test_zip(
            &z_nested,
            &[
                ("Sonic 4 (Édition Europe)/Sub Dir/SONIC 4 EU.PKG", &eu_pkg),
                (
                    "Sonic 4 (Édition Europe)/Licenças/EP0177-NPEB00153_00-SONICDL000000000.RAP",
                    &valid_rap,
                ),
                ("Sonic 4 (Édition Europe)/readme.txt", b"extra"),
            ],
        );
        let r2 = game_format::zip_import::inspect_game_zip(&z_nested).unwrap();
        assert!(r2.is_ready_to_import());
        assert_eq!(r2.extra_files_count, 1);

        // 3. Missing PKG
        let z_no_pkg = dir.join("no_pkg.zip");
        write_test_zip(
            &z_no_pkg,
            &[("EP0177-NPEB00153_00-SONICDL000000000.rap", &valid_rap)],
        );
        assert!(game_format::zip_import::inspect_game_zip(&z_no_pkg).is_err());

        // 4. Missing RAP
        let z_no_rap = dir.join("no_rap.zip");
        write_test_zip(&z_no_rap, &[("game.pkg", &eu_pkg)]);
        assert!(game_format::zip_import::inspect_game_zip(&z_no_rap).is_err());

        // 5. Multiple ambiguous EU PKGs
        let z_multi_pkg = dir.join("multi_pkg.zip");
        write_test_zip(
            &z_multi_pkg,
            &[
                ("a/game1.pkg", &eu_pkg),
                ("b/game2.pkg", &eu_pkg),
                ("EP0177-NPEB00153_00-SONICDL000000000.rap", &valid_rap),
            ],
        );
        assert!(game_format::zip_import::inspect_game_zip(&z_multi_pkg).is_err());

        // 6. Multiple ambiguous EU RAPs
        let z_multi_rap = dir.join("multi_rap.zip");
        write_test_zip(
            &z_multi_rap,
            &[
                ("game.pkg", &eu_pkg),
                ("a/EP0177-NPEB00153_00-SONICDL000000000.rap", &valid_rap),
                ("b/EP0177-NPEB00153_00-SONICDL000000000.rap", &valid_rap),
            ],
        );
        assert!(game_format::zip_import::inspect_game_zip(&z_multi_rap).is_err());

        // 7. The trial editions: alone, with the key that unlocks them, and the key by itself
        let us_key = make_synthetic_pkg_header("UP0177-NPUB30127_00-SONICDLLICENSE00");
        let us_rap = ("UP0177-NPUB30127_00-SONICDLLICENSE00.rap", &valid_rap[..]);
        let us = |name: &str, entries: &[(&str, &[u8])]| {
            let zip = dir.join(name);
            write_test_zip(&zip, entries);
            game_format::zip_import::inspect_game_zip(&zip)
        };
        let trial = us("us.zip", &[("us.pkg", &us_pkg)]).unwrap();
        assert!(trial.is_ready_to_import() && trial.rap.is_none() && trial.unlock.is_none());
        let full = us("us_full.zip", &[("us.pkg", &us_pkg), ("key.pkg", &us_key), us_rap]).unwrap();
        assert_eq!(full.pkg.title_id, "NPUB30127");
        assert!(!full.pkg.is_unlock() && full.unlock.is_some() && full.rap.is_some());
        let key = us("us_key.zip", &[("key.pkg", &us_key), us_rap]).unwrap();
        assert!(key.is_ready_to_import() && key.pkg.is_unlock());
        assert!(us("us_key_no_rap.zip", &[("key.pkg", &us_key)]).is_err());

        let asia = make_synthetic_pkg_header("HP0177-NPHB00187_00-SONICDLTRIAL0000");
        let asia = us("asia.zip", &[("asia.pkg", &asia)]).unwrap();
        assert!(asia.is_ready_to_import() && asia.rap.is_none() && asia.pkg.title_id == "NPHB00187");
        let other = make_synthetic_pkg_header("HP0177-NPHB00000_00-SONICDLTRIAL0000");
        assert!(us("other.zip", &[("other.pkg", &other)]).unwrap_err().contains("NPHB00187"));

        // 8. Invalid / zero RAP
        let z_bad_rap = dir.join("bad_rap.zip");
        write_test_zip(
            &z_bad_rap,
            &[
                ("game.pkg", &eu_pkg),
                ("EP0177-NPEB00153_00-SONICDL000000000.rap", &zero_rap),
            ],
        );
        assert!(game_format::zip_import::inspect_game_zip(&z_bad_rap).is_err());

        // 9. Corrupted / non-ZIP file
        let z_corrupt = dir.join("corrupt.zip");
        std::fs::write(&z_corrupt, b"NOT A ZIP ARCHIVE AT ALL").unwrap();
        assert!(game_format::zip_import::inspect_game_zip(&z_corrupt).is_err());

        // 10. Path traversal / ZIP Slip validation
        assert!(game_format::zip_import::validate_zip_entry_path("../evil.pkg").is_err());
        assert!(game_format::zip_import::validate_zip_entry_path("foo/../../evil.pkg").is_err());
        assert!(game_format::zip_import::validate_zip_entry_path("/etc/passwd").is_err());
        assert!(game_format::zip_import::validate_zip_entry_path("C:/Windows/evil.dll").is_err());

        // 11. Duplicate filenames (case-insensitive)
        let z_dup = dir.join("dup.zip");
        write_test_zip(
            &z_dup,
            &[
                ("game.pkg", &eu_pkg),
                ("GAME.PKG", &eu_pkg),
                ("EP0177-NPEB00153_00-SONICDL000000000.rap", &valid_rap),
            ],
        );
        assert!(game_format::zip_import::inspect_game_zip(&z_dup).is_err());

        let _ = std::fs::remove_dir_all(&dir);
    }
}
