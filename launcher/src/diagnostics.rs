use crate::config::LauncherConfig;
use crate::hardware::HardwareReport;
use crate::paths::AppPaths;
use crate::runtime::ActiveSession;
use chrono::Local;
use std::fs::{self, File};
use std::io::Write;
use std::path::Path;
use zip::write::SimpleFileOptions;
use zip::ZipWriter;

/// Exports a safe diagnostic ZIP bundle containing launcher info, hardware report,
/// sanitized configuration, and logs.
/// STRICT SECURITY RULE: NEVER includes `.rap` files, license directories, or private keys.
pub fn export_diagnostic_bundle(
    dest_zip: &Path,
    config: &LauncherConfig,
    hw: &HardwareReport,
    paths: &AppPaths,
    last_session: Option<&ActiveSession>,
) -> Result<(), String> {
    let file = File::create(dest_zip)
        .map_err(|e| crate::i18n::tf("diag.export_fail", &[("err", &e.to_string())]))?;
    let mut zip = ZipWriter::new(file);
    let opts = SimpleFileOptions::default().compression_method(zip::CompressionMethod::Deflated);

    // 1. Summary JSON
    let summary = serde_json::json!({
        "generated_at": Local::now().to_rfc3339(),
        "launcher_version": env!("CARGO_PKG_VERSION"),
        "hardware": hw,
        "selected_title_id": config.selected_title_id,
        "graphics": config.global_graphics,
        "audio": config.global_audio,
        "input": config.global_input,
        "last_session": last_session.map(|s| serde_json::json!({
            "pid": s.pid,
            "title_id": s.title_id,
            "started_at": s.started_at,
            "running": s.running,
            "exit_code": s.exit_code,
            "audio_key": format!("{:?}", s.audio_key),
            "window_resized": s.window_resized,
        })),
        "privacy_notice": "No .RAP files, encryption keys, or copyrighted game assets are included in this bundle."
    });
    zip.start_file("diagnostic_summary.json", opts)
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    zip.write_all(
        serde_json::to_string_pretty(&summary)
            .unwrap_or_default()
            .as_bytes(),
    )
    .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;

    // 2. Launcher log
    let launcher_log = paths.launcher_logs_dir().join("launcher.log");
    add_text_file_if_safe(&mut zip, opts, &launcher_log, "logs/launcher.log");

    // 3. Game logs (import.log, recomp.log, latest runtime stdout/stderr/framelog)
    let game_logs = paths.game_logs_dir(&config.selected_title_id);
    add_text_file_if_safe(
        &mut zip,
        opts,
        &game_logs.join("import.log"),
        "logs/import.log",
    );
    add_text_file_if_safe(
        &mut zip,
        opts,
        &game_logs.join("recomp.log"),
        "logs/recomp.log",
    );

    if let Some(sess) = last_session {
        add_text_file_if_safe(&mut zip, opts, &sess.stdout_log, "logs/runtime_stdout.log");
        add_text_file_if_safe(&mut zip, opts, &sess.stderr_log, "logs/runtime_stderr.log");
        add_text_file_if_safe(&mut zip, opts, &sess.framelog, "logs/runtime_framelog.txt");
    }

    zip.finish()
        .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
    Ok(())
}

fn add_text_file_if_safe(
    zip: &mut ZipWriter<File>,
    opts: SimpleFileOptions,
    src: &Path,
    zip_name: &str,
) {
    // Hard guard against ever adding .rap or binary license files
    if src
        .extension()
        .and_then(|e| e.to_str())
        .map(|e| e.eq_ignore_ascii_case("rap") || e.eq_ignore_ascii_case("edat"))
        .unwrap_or(false)
    {
        return;
    }
    if !src.is_file() {
        return;
    }
    if let Ok(mut bytes) = fs::read(src) {
        // Cap individual log files at 2 MiB (keep tail)
        if bytes.len() > 2 * 1024 * 1024 {
            let start = bytes.len() - 2 * 1024 * 1024;
            bytes = bytes[start..].to_vec();
        }
        if zip.start_file(zip_name, opts).is_ok() {
            let _ = zip.write_all(&bytes);
        }
    }
}
