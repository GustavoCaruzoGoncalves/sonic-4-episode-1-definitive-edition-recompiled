//! Headless entry points used by RecompLauncher Easy Setup.
//!
//! These flags are ignored unless RecompLauncher (or a developer) passes them.
//! Without them the graphical launcher starts exactly as before.

use crate::catalog::{default_title, GameInstallStatus};
use crate::config::LauncherConfig;
use crate::game_format::zip_import;
use crate::logging::{AppLogger, LogCategory};
use crate::paths::{AppPaths, DiscoveredToolchain};
use crate::pipeline::{self, PipelineInput, PipelineRequest, PipelineStage};
use crate::runtime::RuntimeController;
use std::fs;
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::thread;
use std::time::Duration;

const BUILD_STAMP: &str = "recomp-build.json";

/// Explained to the player by `exit_codes` in recomplauncher.json.
const EXIT_NOT_READY: i32 = 20;
const EXIT_NOT_STARTED: i32 = 21;

/// Returns `Some(exit_code)` when the process should not open the GUI.
pub fn try_run(args: &[String]) -> Option<i32> {
    if args.iter().any(|a| a == "--help" || a == "-h") && wants_cli(args) {
        print_help();
        return Some(0);
    }
    if args.iter().any(|a| a == "--recomplauncher-prepare") {
        attach_cli_console();
        return Some(run_prepare(args));
    }
    if args.iter().any(|a| a == "--recomplauncher-play") {
        attach_cli_console();
        return Some(run_play(args));
    }
    None
}

fn wants_cli(args: &[String]) -> bool {
    args.iter()
        .any(|a| a == "--recomplauncher-prepare" || a == "--recomplauncher-play")
}

fn print_help() {
    println!(
        "Sonic 4 Recomp Launcher\n\
         --recomplauncher-prepare --game=<pkg|zip> [--rap=<rap>] [--data=<dir>]\n\
         --recomplauncher-play [--data=<dir>]\n\
         Without these flags the graphical launcher starts."
    );
}

fn run_prepare(args: &[String]) -> i32 {
    init_cli_language();
    let data = match resolve_data_dir(args) {
        Ok(p) => p,
        Err(msg) => {
            eprintln!("{msg}");
            return 2;
        }
    };
    std::env::set_var("RECOMPLAUNCHER_DATA", &data);
    let paths = AppPaths::new(data.clone());
    if let Err(e) = paths.ensure_base_dirs() {
        eprintln!("Could not create the data folder: {e}");
        return 2;
    }
    let logger = AppLogger::new(paths.launcher_logs_dir());
    progress(0.02, "Checking your copy");

    let game = flag_value(args, "--game");
    let rap = flag_value(args, "--rap");
    let stamp_path = paths.game_root(default_title().title_id).join(BUILD_STAMP);
    let elf = prepared_elf(&paths);

    if game.is_none() {
        if already_built(&paths, &stamp_path, &elf) {
            println!("progress 1 Already built");
            let _ = io::stdout().flush();
            return 0;
        }
        match kept_copy(&paths) {
            Some((kept_game, kept_rap)) => {
                let ext = kept_game
                    .extension()
                    .and_then(|e| e.to_str())
                    .unwrap_or("")
                    .to_ascii_lowercase();
                if ext == "zip" {
                    return prepare_from_zip(&paths, &logger, &kept_game, &stamp_path);
                }
                return prepare_from_files(&paths, &logger, &kept_game, Some(kept_rap), &stamp_path);
            }
            None => {
                println!("wrong-input game Choose your Sonic 4 Episode I EU .pkg, or a ZIP with the .pkg and .rap.");
                eprintln!("The prepared game is missing and the original copy is no longer in the data folder.");
                return 3;
            }
        }
    }

    let game_path = PathBuf::from(game.unwrap());
    if !game_path.is_file() {
        println!(
            "wrong-input game That file is not there. Choose the .pkg or the ZIP that holds your copy."
        );
        return 3;
    }

    let ext = game_path
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    match ext.as_str() {
        "zip" => prepare_from_zip(&paths, &logger, &game_path, &stamp_path),
        "pkg" => {
            let Some(rap_path) = rap.map(PathBuf::from) else {
                println!("wrong-input rap A .pkg needs its matching .rap licence.");
                return 3;
            };
            if !rap_path.is_file() {
                println!("wrong-input rap That .rap file is not there. Choose the licence that came with your copy.");
                return 3;
            }
            prepare_from_files(&paths, &logger, &game_path, Some(rap_path), &stamp_path)
        }
        _ => {
            println!("wrong-input game Choose a .pkg or a ZIP that contains the .pkg and .rap.");
            3
        }
    }
}

fn prepare_from_zip(
    paths: &AppPaths,
    logger: &AppLogger,
    zip_path: &Path,
    stamp_path: &Path,
) -> i32 {
    progress(0.08, "Reading the ZIP");
    match zip_import::inspect_game_zip(zip_path) {
        Ok(info) if info.is_ready_to_import() && info.pkg.title_id == default_title().title_id => {
            run_pipeline_with_progress(
                paths,
                logger,
                PipelineInput::ZipArchive(info),
                stamp_path,
                zip_path,
            )
        }
        Ok(_) => {
            println!("wrong-input game That ZIP does not contain a supported Sonic 4 Episode I EU PKG and RAP.");
            3
        }
        Err(err) => {
            println!("wrong-input game {err}");
            3
        }
    }
}

fn prepare_from_files(
    paths: &AppPaths,
    logger: &AppLogger,
    pkg: &Path,
    rap: Option<PathBuf>,
    stamp_path: &Path,
) -> i32 {
    let Some(rap_path) = rap else {
        println!("wrong-input rap A .pkg needs its matching .rap licence.");
        return 3;
    };
    // recomplauncher.json names the files of the European edition; the others are imported in the
    // launcher itself (docs/REGIONS.md).
    match crate::game_format::inspect_game_source(pkg, None) {
        Ok(found) if found.content_id == default_title().content_id => {}
        Ok(found) => {
            println!("wrong-input game That is {}. This setup takes the EU copy ({}).", found.title_id, default_title().title_id);
            return 3;
        }
        Err(err) => {
            println!("wrong-input game {err}");
            return 3;
        }
    }
    run_pipeline_with_progress(
        paths,
        logger,
        PipelineInput::Manual {
            source_path: pkg.to_path_buf(),
            rap_path: Some(rap_path),
        },
        stamp_path,
        pkg,
    )
}

fn run_pipeline_with_progress(
    paths: &AppPaths,
    logger: &AppLogger,
    input: PipelineInput,
    stamp_path: &Path,
    source_for_stamp: &Path,
) -> i32 {
    if already_built(paths, stamp_path, &prepared_elf(paths))
        && stamp_matches_source(stamp_path, source_for_stamp)
    {
        println!("progress 1 Already built");
        let _ = io::stdout().flush();
        return 0;
    }

    progress(0.12, "Preparing the game from your copy");
    let req = PipelineRequest {
        input,
        paths: paths.clone(),
        toolchain: DiscoveredToolchain::discover(),
        // Setup there installs a game; it does not unlock a trial.
        installed: Default::default(),
    };
    if req.toolchain.promoted_runtime_exe.is_none() {
        eprintln!("The native runtime is missing from this install.");
        return 4;
    }

    let zip = matches!(req.input, PipelineInput::ZipArchive(_));
    let handle = pipeline::start_preparation_async(req, logger.clone());
    let mut last = String::new();
    loop {
        let snap = handle.progress.lock().ok().map(|s| s.clone());
        if let Some(snap) = snap {
            if snap.detail != last {
                progress(snap.progress.max(0.12), &snap.detail);
                last = snap.detail.clone();
            }
            if !snap.running {
                if let Some(err) = snap.error {
                    if let Some(input) = snap.failed_at.and_then(|at| wrong_input(at, zip)) {
                        println!("wrong-input {input} {}", err.replace(['\n', '\r'], " "));
                        return 3;
                    }
                    eprintln!("{err}");
                    return 5;
                }
                if let Some(record) = snap.result {
                    if record.status != GameInstallStatus::PreparedReady {
                        eprintln!("Preparation finished without a playable game.");
                        return 5;
                    }
                    if let Err(e) = persist_record(paths, &record) {
                        eprintln!("Could not save the library record: {e}");
                        return 5;
                    }
                    if let Err(e) = keep_player_copy(paths, source_for_stamp) {
                        eprintln!("Could not keep a local copy of your files for later rebuilds: {e}");
                        return 5;
                    }
                    if let Err(e) = write_stamp(stamp_path, source_for_stamp) {
                        eprintln!("Could not write the build stamp: {e}");
                        return 5;
                    }
                    progress(1.0, "Ready to play");
                    return 0;
                }
                eprintln!("Preparation stopped without a result.");
                return 5;
            }
        }
        thread::sleep(Duration::from_millis(200));
    }
}

/// The input to ask for again when the preparation ends at `stage`. A ZIP holds both files.
fn wrong_input(stage: PipelineStage, zip: bool) -> Option<&'static str> {
    match stage {
        PipelineStage::InputValidation | PipelineStage::GameIdentification => Some("game"),
        PipelineStage::LicenseValidation => Some(if zip { "game" } else { "rap" }),
        _ => None,
    }
}

fn run_play(args: &[String]) -> i32 {
    crate::recomp_channel::start();
    init_cli_language();
    let data = match resolve_data_dir(args) {
        Ok(p) => p,
        Err(msg) => {
            eprintln!("{msg}");
            return 2;
        }
    };
    std::env::set_var("RECOMPLAUNCHER_DATA", &data);
    let paths = AppPaths::new(data);
    let _ = paths.ensure_base_dirs();
    let logger = AppLogger::new(paths.launcher_logs_dir());
    let (mut config, _) = LauncherConfig::load_or_default(&paths.config_file());
    let title = default_title().title_id;
    let Some(record) = config.installed_games.get(title).cloned().or_else(|| {
        recover_record(&paths)
    }) else {
        eprintln!("The game is not prepared yet. Run setup and pick your PKG and RAP.");
        return EXIT_NOT_READY;
    };
    if record.status != GameInstallStatus::PreparedReady {
        eprintln!("The game is not ready to play. Run setup again.");
        return EXIT_NOT_READY;
    }

    // A record recovered from the manifest is not in the configuration yet.
    config.selected_title_id = title.to_string();
    config.installed_games.insert(title.to_string(), record.clone());

    // The messages above stay in English for the host. The game's trophy text
    // follows the saved preference, then the system language, as in the GUI.
    match config.language.as_deref() {
        Some(lang) => crate::i18n::set_language(lang),
        None => crate::i18n::set_language(&crate::i18n::detect_os_language()),
    }
    let runtime = RuntimeController::new();
    let hardware = crate::hardware::HardwareReport::detect();
    let device = crate::device::Device::detect(&hardware, &config.global_graphics.vulkan_device_override);
    let mut measured = crate::auto_graphics::Store::load(&paths, device);
    crate::game_menu::prepare(&paths, &config, &hardware, &runtime, &measured, &logger);
    crate::mods::accept_new(&paths.data_root);
    let toolchain = DiscoveredToolchain::discover();
    let mut online = crate::online::Online::new(&paths);
    online.find_game(&config, &paths);
    online.game_starting();
    if let Err(e) = online.describe_to_game(&config, &paths) {
        logger.warn(LogCategory::Launcher, format!("online: no accounts in the game: {e}"));
    }
    let mut variables = crate::auto_graphics::play_variables(&config.global_graphics, &measured.device, &paths);
    variables.extend(online.game_variables(toolchain.promoted_runtime_exe.as_deref()));
    runtime.set_extra(variables);
    let mut achievements = config.achievements.clone();
    let user_data = online.game.as_ref().map(|g| g.user_data.clone());
    achievements.notifications &= !crate::recomp_channel::game_starts(&record, &config, user_data);
    if let Err(err) = runtime.launch_game(
        &record,
        &config.global_graphics,
        &config.global_audio,
        &config.global_input,
        &config.linux_overlay,
        &achievements,
        &paths,
        &toolchain,
        &logger,
    ) {
        eprintln!("{err}");
        return EXIT_NOT_STARTED;
    }
    measured.play_started(&paths);

    loop {
        if !runtime.is_running() {
            measured.tick(&mut config.global_graphics, &paths, false);
            let code = runtime
                .current_session()
                .and_then(|s| s.exit_code)
                .unwrap_or(0);
            return if code == 0 { 0 } else { code };
        }
        thread::sleep(Duration::from_millis(250));
    }
}

fn persist_record(
    paths: &AppPaths,
    record: &crate::catalog::InstalledGameRecord,
) -> Result<(), String> {
    let (mut config, _) = LauncherConfig::load_or_default(&paths.config_file());
    config.first_launch_completed = true;
    config
        .installed_games
        .insert(record.title_id.clone(), record.clone());
    config.selected_title_id = record.title_id.clone();
    config.save_atomic(&paths.config_file())
}

fn recover_record(paths: &AppPaths) -> Option<crate::catalog::InstalledGameRecord> {
    let (config, _) = LauncherConfig::load_or_default(&paths.config_file());
    if let Some(record) = config.installed_games.get(default_title().title_id).cloned() {
        return Some(record);
    }
    let manifest = paths
        .game_prepared_dir(default_title().title_id)
        .join("manifest.json");
    let text = fs::read_to_string(manifest).ok()?;
    serde_json::from_str(&text).ok()
}

fn already_built(paths: &AppPaths, stamp_path: &Path, elf: &Path) -> bool {
    elf.is_file()
        && stamp_path.is_file()
        && stamp_version(stamp_path).as_deref() == Some(env!("CARGO_PKG_VERSION"))
        && paths
            .game_prepared_dir(default_title().title_id)
            .join("runtime_disc_root")
            .join("PS3_GAME")
            .join("USRDIR")
            .join("data.cpk")
            .is_file()
}

fn prepared_elf(paths: &AppPaths) -> PathBuf {
    paths
        .game_prepared_dir(default_title().title_id)
        .join("self")
        .join("EU_Retail.ELF")
}

fn keep_player_copy(paths: &AppPaths, source: &Path) -> Result<(), String> {
    paths
        .ensure_game_dirs(default_title().title_id)
        .map_err(|e| e.to_string())?;
    let dest_dir = paths.game_source_dir(default_title().title_id);
    let name = source
        .file_name()
        .ok_or_else(|| "The copy has no file name.".to_string())?;
    let dest = dest_dir.join(name);
    if dest != source {
        fs::copy(source, &dest).map_err(|e| e.to_string())?;
    }
    let license_dir = paths.game_license_dir(default_title().title_id);
    let stored_rap = license_dir.join(default_title().expected_rap_filename);
    if stored_rap.is_file() {
        let kept_rap = dest_dir.join(default_title().expected_rap_filename);
        if kept_rap != stored_rap {
            fs::copy(&stored_rap, &kept_rap).map_err(|e| e.to_string())?;
        }
    }
    Ok(())
}

fn kept_copy(paths: &AppPaths) -> Option<(PathBuf, PathBuf)> {
    let source_dir = paths.game_source_dir(default_title().title_id);
    let license_dir = paths.game_license_dir(default_title().title_id);
    let game = first_with_ext(&source_dir, "pkg").or_else(|| first_with_ext(&source_dir, "zip"))?;
    let rap = license_dir.join(default_title().expected_rap_filename);
    if rap.is_file() {
        Some((game, rap))
    } else {
        first_with_ext(&license_dir, "rap").map(|r| (game, r))
    }
}

fn first_with_ext(dir: &Path, ext: &str) -> Option<PathBuf> {
    let entries = fs::read_dir(dir).ok()?;
    for entry in entries.flatten() {
        let path = entry.path();
        if path
            .extension()
            .and_then(|e| e.to_str())
            .map(|e| e.eq_ignore_ascii_case(ext))
            .unwrap_or(false)
        {
            return Some(path);
        }
    }
    None
}

fn write_stamp(stamp_path: &Path, source: &Path) -> Result<(), String> {
    if let Some(parent) = stamp_path.parent() {
        fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    }
    let sha = crate::game_format::sha256_file(source).unwrap_or_default();
    let body = format!(
        "{{\n  \"version\": \"{}\",\n  \"source_sha256\": \"{}\"\n}}\n",
        env!("CARGO_PKG_VERSION"),
        sha
    );
    fs::write(stamp_path, body).map_err(|e| e.to_string())
}

fn stamp_version(stamp_path: &Path) -> Option<String> {
    let text = fs::read_to_string(stamp_path).ok()?;
    let value: serde_json::Value = serde_json::from_str(&text).ok()?;
    value.get("version")?.as_str().map(|s| s.to_string())
}

fn stamp_matches_source(stamp_path: &Path, source: &Path) -> bool {
    let Ok(text) = fs::read_to_string(stamp_path) else {
        return false;
    };
    let Ok(value) = serde_json::from_str::<serde_json::Value>(&text) else {
        return false;
    };
    let Some(expected) = value.get("source_sha256").and_then(|v| v.as_str()) else {
        return false;
    };
    crate::game_format::sha256_file(source)
        .map(|got| got.eq_ignore_ascii_case(expected))
        .unwrap_or(false)
}

fn resolve_data_dir(args: &[String]) -> Result<PathBuf, String> {
    if let Some(raw) = flag_value(args, "--data") {
        let path = PathBuf::from(raw);
        if path.as_os_str().is_empty() {
            return Err("The data folder is empty.".into());
        }
        return Ok(path);
    }
    if let Ok(raw) = std::env::var("RECOMPLAUNCHER_DATA") {
        if !raw.trim().is_empty() {
            return Ok(PathBuf::from(raw));
        }
    }
    Ok(AppPaths::default_data_root())
}

fn flag_value(args: &[String], name: &str) -> Option<String> {
    let prefix = format!("{name}=");
    for (i, arg) in args.iter().enumerate() {
        if let Some(rest) = arg.strip_prefix(&prefix) {
            if !rest.is_empty() {
                return Some(rest.to_string());
            }
        }
        if arg == name {
            if let Some(next) = args.get(i + 1) {
                if !next.starts_with('-') {
                    return Some(next.clone());
                }
            }
        }
    }
    None
}

fn progress(amount: f32, text: &str) {
    let clipped = amount.clamp(0.0, 1.0);
    let clean = text.replace(['\n', '\r'], " ");
    println!("progress {clipped:.2} {clean}");
    let _ = io::stdout().flush();
}

fn init_cli_language() {
    crate::i18n::set_language("en");
}

#[cfg(windows)]
fn attach_cli_console() {
    use std::os::windows::io::AsRawHandle;
    use windows_sys::Win32::System::Console::{
        AttachConsole, SetStdHandle, ATTACH_PARENT_PROCESS, STD_ERROR_HANDLE, STD_OUTPUT_HANDLE,
    };
    unsafe {
        let _ = AttachConsole(ATTACH_PARENT_PROCESS);
    }
    if let Ok(out) = fs::OpenOptions::new().write(true).open("CONOUT$") {
        unsafe {
            SetStdHandle(STD_OUTPUT_HANDLE, out.as_raw_handle() as _);
            SetStdHandle(STD_ERROR_HANDLE, out.as_raw_handle() as _);
        }
        std::mem::forget(out);
    }
}

#[cfg(not(windows))]
fn attach_cli_console() {}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn flag_value_reads_equals_and_separated() {
        let args = vec![
            "--recomplauncher-prepare".into(),
            "--game=/tmp/game.pkg".into(),
            "--rap".into(),
            "/tmp/game.rap".into(),
        ];
        assert_eq!(flag_value(&args, "--game").as_deref(), Some("/tmp/game.pkg"));
        assert_eq!(flag_value(&args, "--rap").as_deref(), Some("/tmp/game.rap"));
        assert!(flag_value(&args, "--data").is_none());
    }

    #[test]
    fn a_wrong_file_is_asked_for_again() {
        assert_eq!(wrong_input(PipelineStage::InputValidation, false), Some("game"));
        assert_eq!(wrong_input(PipelineStage::LicenseValidation, false), Some("rap"));
        assert_eq!(wrong_input(PipelineStage::LicenseValidation, true), Some("game"));
        assert_eq!(wrong_input(PipelineStage::ExtractingOrStaging, false), None);
    }

    #[test]
    fn try_run_ignores_plain_gui_args() {
        assert!(try_run(&[]).is_none());
        assert!(try_run(&["--fullscreen".into()]).is_none());
    }
}
