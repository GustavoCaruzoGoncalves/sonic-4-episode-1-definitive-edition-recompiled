#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod app;
mod catalog;
mod config;
mod diagnostics;
mod game_format;
mod hardware;
mod i18n;
mod input;
mod logging;
mod paths;
mod pipeline;
mod recomp_cli;
mod runtime;
mod ui;
mod updater;

use app::LauncherApp;
use eframe::egui;

fn main() -> eframe::Result<()> {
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

    let icon = build_window_icon(64);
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
            egui_extras::install_image_loaders(&cc.egui_ctx);
            install_cjk_fonts(&cc.egui_ctx);
            Ok(Box::new(LauncherApp::new(cc)))
        }),
    )
}

fn install_cjk_fonts(ctx: &egui::Context) {
    let candidates = [
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\msyh.ttf",
        "C:\\Windows\\Fonts\\msjh.ttc",
        "C:\\Windows\\Fonts\\YuGothR.ttc",
        "C:\\Windows\\Fonts\\msgothic.ttc",
        "C:\\Windows\\Fonts\\malgun.ttf",
        "C:\\Windows\\Fonts\\NotoSansCJK-Regular.ttc",
    ];
    let Some(path) = candidates.iter().find(|p| std::path::Path::new(p).is_file()) else {
        return;
    };
    let Ok(bytes) = std::fs::read(path) else {
        return;
    };
    let mut fonts = egui::FontDefinitions::default();
    fonts.font_data.insert(
        "noto_cjk".to_owned(),
        egui::FontData::from_owned(bytes).into(),
    );
    if let Some(family) = fonts.families.get_mut(&egui::FontFamily::Proportional) {
        family.push("noto_cjk".to_owned());
    }
    if let Some(family) = fonts.families.get_mut(&egui::FontFamily::Monospace) {
        family.push("noto_cjk".to_owned());
    }
    ctx.set_fonts(fonts);
}

/// Generates an original Sonic-inspired Golden Ring window icon (RGBA) in memory.
fn build_window_icon(size: u32) -> egui::IconData {
    let mut rgba = Vec::with_capacity((size * size * 4) as usize);
    let cx = (size as f32 - 1.0) * 0.5;
    let cy = (size as f32 - 1.0) * 0.5;
    let max_r = size as f32 * 0.48;

    for y_i in 0..size {
        let y = y_i as f32;
        for x_i in 0..size {
            let x = x_i as f32;
            let dx = (x - cx) / max_r;
            let dy = (y - cy) / max_r;
            let dist = (dx * dx + dy * dy).sqrt();

            let corner_x = (dx.abs() - 0.62).max(0.0);
            let corner_y = (dy.abs() - 0.62).max(0.0);
            let badge_sdf = (corner_x * corner_x + corner_y * corner_y).sqrt() - 0.36;

            if badge_sdf > 0.04 {
                rgba.extend_from_slice(&[0, 0, 0, 0]);
                continue;
            }

            let alpha = ((0.04 - badge_sdf) / 0.08).clamp(0.0, 1.0);
            let t = ((dy + 1.0) * 0.5).clamp(0.0, 1.0);
            let mut r = 10.0 + (1.0 - t) * 20.0;
            let mut g = 46.0 + (1.0 - t) * 76.0;
            let mut b = 148.0 + (1.0 - t) * 92.0;

            let ring_d = (dist - 0.55).abs();
            if ring_d < 0.22 {
                let cov = ((0.20 - ring_d) / 0.08).clamp(0.0, 1.0);
                let light = ((-dx * 0.6 - dy * 0.8) * 0.5 + 0.5).clamp(0.0, 1.0);
                let gr = (210.0 + 45.0 * light).min(255.0);
                let gg = (155.0 + 75.0 * light).min(255.0);
                let gb = (18.0 + 55.0 * light * light).min(255.0);
                r = r * (1.0 - cov) + gr * cov;
                g = g * (1.0 - cov) + gg * cov;
                b = b * (1.0 - cov) + gb * cov;
            }

            rgba.push(r.clamp(0.0, 255.0) as u8);
            rgba.push(g.clamp(0.0, 255.0) as u8);
            rgba.push(b.clamp(0.0, 255.0) as u8);
            rgba.push((alpha * 255.0).clamp(0.0, 255.0) as u8);
        }
    }

    egui::IconData {
        rgba,
        width: size,
        height: size,
    }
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
        assert_eq!(cfg.global_graphics.width, 2560);
        assert_eq!(
            cfg.global_graphics.present_mode,
            config::PresentModeSetting::Fifo
        );

        cfg.save_atomic(&cfg_path).unwrap();
        let (loaded, warn) = config::LauncherConfig::load_or_default(&cfg_path);
        assert!(warn.is_none());
        assert_eq!(loaded.global_graphics.width, 2560);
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
                rap_path: rap,
            },
            paths: paths.clone(),
            toolchain,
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
        assert!(inspection.rap.candidate.filename.to_ascii_lowercase().ends_with(".rap"));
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

        // 7. Wrong region (US)
        let z_us = dir.join("us.zip");
        write_test_zip(
            &z_us,
            &[
                ("us.pkg", &us_pkg),
                ("UP0177-NPUB30127_00-SONICDLTRIAL0000.rap", &valid_rap),
            ],
        );
        let us_err = game_format::zip_import::inspect_game_zip(&z_us).unwrap_err();
        assert!(us_err.contains("EU Retail"), "Unexpected error: {}", us_err);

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
