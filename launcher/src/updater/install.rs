//! Replaces the portable install without touching user data.
//!
//! The running launcher is not overwritten in-process. A copy of the current
//! executable waits for the UI to exit, swaps the allowlisted files, and
//! restores the backup if a copy fails.

use crate::updater::archive::{PackageFile, LAUNCHER_EXE};
#[cfg(test)]
use crate::updater::archive::RUNTIME_EXE;
use std::fs::{self, File};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::process::Command;

#[derive(Debug)]
pub struct ApplyError(pub String);

#[derive(Clone, Copy)]
enum BackupKind {
    Replaced,
    Created,
}

struct Done {
    relative: String,
    kind: BackupKind,
}

pub struct ApplyRequest<'a> {
    pub install_dir: &'a Path,
    pub staging_dir: &'a Path,
    pub backup_dir: &'a Path,
    pub files: &'a [PackageFile],
    /// Test hook: fail before applying this zero-based file, after earlier files.
    pub fail_before: Option<usize>,
}

pub fn apply_plan(req: &ApplyRequest<'_>) -> Result<(), ApplyError> {
    if req.files.is_empty() {
        return Err(ApplyError(crate::i18n::t("install.no_files")));
    }
    if same_dir(req.install_dir, req.staging_dir) || same_dir(req.install_dir, req.backup_dir) {
        return Err(ApplyError(crate::i18n::t("install.bad_dir")));
    }
    fs::create_dir_all(req.backup_dir).map_err(|e| ApplyError(e.to_string()))?;

    let mut done: Vec<Done> = Vec::new();
    for (index, file) in req.files.iter().enumerate() {
        if !is_installable(&file.relative) {
            return rollback_err(
                &done,
                req,
                crate::i18n::tf("install.not_allowed", &[("name", &file.relative)]),
            );
        }
        if req.fail_before == Some(index) {
            return rollback_err(&done, req, crate::i18n::t("install.injected"));
        }
        let src = join_rel(req.staging_dir, &file.relative);
        let dest = join_rel(req.install_dir, &file.relative);
        if !src.is_file() {
            return rollback_err(
                &done,
                req,
                crate::i18n::tf("install.missing_stage", &[("name", &file.relative)]),
            );
        }
        let kind = if dest.exists() {
            let backup = join_rel(req.backup_dir, &file.relative);
            if let Some(parent) = backup.parent() {
                fs::create_dir_all(parent).map_err(|e| ApplyError(e.to_string()))?;
            }
            fs::copy(&dest, &backup)
                .map_err(|e| {
                    ApplyError(crate::i18n::tf(
                        "install.backup_fail",
                        &[("name", &file.relative), ("err", &e.to_string())],
                    ))
                })?;
            BackupKind::Replaced
        } else {
            BackupKind::Created
        };
        if let Err(err) = replace_file(&src, &dest) {
            let _ = restore(&done, req);
            return Err(ApplyError(crate::i18n::tf(
                "install.apply_fail",
                &[("name", &file.relative), ("err", &err.to_string())],
            )));
        }
        done.push(Done {
            relative: file.relative.clone(),
            kind,
        });
    }
    Ok(())
}

fn rollback_err(done: &[Done], req: &ApplyRequest<'_>, message: String) -> Result<(), ApplyError> {
    let _ = restore(done, req);
    Err(ApplyError(message))
}

fn restore(done: &[Done], req: &ApplyRequest<'_>) -> Result<(), ApplyError> {
    for item in done.iter().rev() {
        let dest = join_rel(req.install_dir, &item.relative);
        match item.kind {
            BackupKind::Replaced => {
                let backup = join_rel(req.backup_dir, &item.relative);
                replace_file(&backup, &dest)
                    .map_err(|e| {
                        ApplyError(crate::i18n::tf("install.rollback_fail", &[("err", &e.to_string())]))
                    })?;
            }
            BackupKind::Created => {
                let _ = fs::remove_file(&dest);
            }
        }
    }
    Ok(())
}

fn replace_file(src: &Path, dest: &Path) -> io::Result<()> {
    if let Some(parent) = dest.parent() {
        fs::create_dir_all(parent)?;
    }
    let tmp = dest.with_extension("updating");
    fs::copy(src, &tmp)?;
    if dest.exists() {
        fs::remove_file(dest).or_else(|_| {
            // A locked file surfaces here. Leave the temp name and report the error.
            Err(io::Error::new(
                io::ErrorKind::PermissionDenied,
                crate::i18n::t("install.locked"),
            ))
        })?;
    }
    match fs::rename(&tmp, dest) {
        Ok(()) => Ok(()),
        Err(err) => {
            let copied = fs::copy(&tmp, dest);
            let _ = fs::remove_file(&tmp);
            copied.map(|_| ()).map_err(|_| err)
        }
    }
}

pub fn is_installable(relative: &str) -> bool {
    crate::updater::archive::validate_relative_for_install(relative)
}

fn join_rel(root: &Path, relative: &str) -> PathBuf {
    root.join(relative.replace('/', std::path::MAIN_SEPARATOR_STR))
}

fn same_dir(a: &Path, b: &Path) -> bool {
    a == b
}

#[derive(serde::Serialize, serde::Deserialize)]
struct Manifest {
    files: Vec<String>,
}

pub fn write_manifest(path: &Path, files: &[PackageFile]) -> io::Result<()> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    let manifest = Manifest {
        files: files.iter().map(|f| f.relative.clone()).collect(),
    };
    let text = serde_json::to_string_pretty(&manifest)
        .map_err(|e| io::Error::new(io::ErrorKind::Other, e.to_string()))?;
    fs::write(path, text)
}

#[derive(Debug, serde::Serialize, serde::Deserialize)]
pub struct ApplyResult {
    pub ok: bool,
    pub rolled_back: bool,
    pub message: String,
}

pub fn write_result(path: &Path, result: &ApplyResult) -> io::Result<()> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    let text = serde_json::to_string_pretty(result).unwrap_or_else(|_| "{\"ok\":false}".into());
    let mut file = File::create(path)?;
    file.write_all(text.as_bytes())?;
    Ok(())
}

pub fn read_result(path: &Path) -> Option<ApplyResult> {
    let text = fs::read_to_string(path).ok()?;
    serde_json::from_str(&text).ok()
}

/// Copies the trusted running executable and asks it to apply the staged files
/// after this process exits. The downloaded ZIP is never executed.
pub fn spawn_helper(
    current_exe: &Path,
    helper_path: &Path,
    staging: &Path,
    install: &Path,
    backup: &Path,
    manifest: &Path,
    result: &Path,
) -> io::Result<std::process::Child> {
    if let Some(parent) = helper_path.parent() {
        fs::create_dir_all(parent)?;
    }
    if helper_path.exists() {
        let _ = fs::remove_file(helper_path);
    }
    fs::copy(current_exe, helper_path)?;
    Command::new(helper_path)
        .arg("--apply-update")
        .arg("--staging")
        .arg(staging)
        .arg("--install")
        .arg(install)
        .arg("--backup")
        .arg(backup)
        .arg("--manifest")
        .arg(manifest)
        .arg("--wait-pid")
        .arg(std::process::id().to_string())
        .arg("--result")
        .arg(result)
        .arg("--relaunch")
        .spawn()
}

pub fn run_helper(args: &[String]) -> i32 {
    let staging = arg(args, "--staging");
    let install = arg(args, "--install");
    let backup = arg(args, "--backup");
    let manifest = arg(args, "--manifest");
    let result = arg(args, "--result");
    let pid = arg(args, "--wait-pid").and_then(|p| p.parse::<u32>().ok());
    let relaunch = args.iter().any(|a| a == "--relaunch");
    let relaunch_file = arg(args, "--relaunch-file");

    if let Some(setup) = arg(args, "--run-setup") {
        if let Some(pid) = pid {
            wait_for_pid(pid);
        }
        let outcome = Command::new(setup).status().map_err(|e| e.to_string());
        let applied = ApplyResult {
            ok: matches!(&outcome, Ok(status) if status.success()),
            rolled_back: false,
            message: match &outcome {
                Ok(status) if status.success() => crate::i18n::t("install.done"),
                Ok(_) => "O instalador da atualização não concluiu.".into(),
                Err(err) => err.clone(),
            },
        };
        if let Some(path) = result {
            let _ = write_result(Path::new(path), &applied);
        }
        return if applied.ok { 0 } else { 1 };
    }

    if let (Some(staged), Some(target)) = (arg(args, "--replace-file"), arg(args, "--target")) {
        if let Some(pid) = pid {
            wait_for_pid(pid);
        }
        let outcome = (|| -> Result<(), String> {
            let backup_dir = backup.ok_or("backup ausente")?;
            fs::create_dir_all(backup_dir).map_err(|e| e.to_string())?;
            let target_path = Path::new(target);
            if target_path.exists() {
                let backup_file = Path::new(backup_dir).join(
                    target_path
                        .file_name()
                        .unwrap_or_else(|| std::ffi::OsStr::new("previous.AppImage")),
                );
                fs::copy(target_path, &backup_file).map_err(|e| e.to_string())?;
            }
            let tmp = target_path.with_extension("updating");
            fs::copy(staged, &tmp).map_err(|e| e.to_string())?;
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                let mut perms = fs::metadata(&tmp).map_err(|e| e.to_string())?.permissions();
                perms.set_mode(0o755);
                fs::set_permissions(&tmp, perms).map_err(|e| e.to_string())?;
            }
            fs::rename(&tmp, target_path).map_err(|e| e.to_string())?;
            Ok(())
        })();
        let applied = ApplyResult {
            ok: outcome.is_ok(),
            rolled_back: outcome.is_err(),
            message: match &outcome {
                Ok(()) => crate::i18n::t("install.done"),
                Err(err) => crate::i18n::tf("install.failed_restored", &[("err", err)]),
            },
        };
        if let Some(path) = result {
            let _ = write_result(Path::new(path), &applied);
        }
        if applied.ok {
            if let Some(file) = relaunch_file {
                let _ = Command::new(file).spawn();
            }
            return 0;
        }
        return 1;
    }

    let outcome = (|| -> Result<(), String> {
        let staging = staging.ok_or("staging ausente")?;
        let install = install.ok_or("install ausente")?;
        let backup = backup.ok_or("backup ausente")?;
        let manifest_path = manifest.ok_or("manifest ausente")?;
        if pid.is_none() {
            return Err("pid ausente".into());
        }
        wait_for_pid(pid.unwrap_or(0));
        let text = fs::read_to_string(manifest_path).map_err(|e| e.to_string())?;
        let manifest: Manifest = serde_json::from_str(&text).map_err(|e| e.to_string())?;
        let files: Vec<PackageFile> = manifest
            .files
            .iter()
            .cloned()
            .map(|relative| PackageFile { relative })
            .collect();
        for file in &files {
            if !is_installable(&file.relative) {
                return Err(crate::i18n::tf(
                    "install.manifest_rejected",
                    &[("name", &file.relative)],
                ));
            }
        }
        apply_plan(&ApplyRequest {
            install_dir: Path::new(install),
            staging_dir: Path::new(staging),
            backup_dir: Path::new(backup),
            files: &files,
            fail_before: None,
        })
        .map_err(|e| e.0)
    })();

    let applied = ApplyResult {
        ok: outcome.is_ok(),
        rolled_back: outcome.is_err(),
        message: match &outcome {
            Ok(()) => crate::i18n::t("install.done"),
            Err(err) => crate::i18n::tf("install.failed_restored", &[("err", err)]),
        },
    };
    if let Some(path) = result {
        let _ = write_result(Path::new(path), &applied);
    }
    if relaunch {
        if let Some(install) = install {
            let exe = Path::new(install).join(LAUNCHER_EXE);
            let _ = Command::new(&exe).spawn();
            let _ = exe;
        }
    }
    if applied.ok {
        0
    } else {
        1
    }
}

fn arg<'a>(args: &'a [String], name: &str) -> Option<&'a str> {
    args.iter()
        .position(|a| a == name)
        .and_then(|i| args.get(i + 1))
        .map(String::as_str)
}

#[cfg(target_os = "windows")]
fn wait_for_pid(pid: u32) {
    if pid == 0 {
        return;
    }
    unsafe {
        use windows_sys::Win32::Foundation::CloseHandle;
        use windows_sys::Win32::System::Threading::{
            OpenProcess, WaitForSingleObject, PROCESS_SYNCHRONIZE,
        };
        let handle = OpenProcess(PROCESS_SYNCHRONIZE, 0, pid);
        if handle.is_null() {
            return;
        }
        WaitForSingleObject(handle, 120_000);
        CloseHandle(handle);
    }
}

#[cfg(not(target_os = "windows"))]
fn wait_for_pid(pid: u32) {
    if pid == 0 {
        return;
    }
    let proc_path = format!("/proc/{pid}");
    for _ in 0..1200 {
        if !Path::new(&proc_path).exists() {
            return;
        }
        std::thread::sleep(std::time::Duration::from_millis(100));
    }
}

/// Replaces a single verified file (AppImage) after the UI exits, keeping a backup.
pub fn replace_file_after_exit(
    current_exe: &Path,
    helper_path: &Path,
    staged_file: &Path,
    target: &Path,
    backup_dir: &Path,
    result: &Path,
) -> io::Result<std::process::Child> {
    if let Some(parent) = helper_path.parent() {
        fs::create_dir_all(parent)?;
    }
    fs::copy(current_exe, helper_path)?;
    Command::new(helper_path)
        .arg("--apply-update")
        .arg("--replace-file")
        .arg(staged_file)
        .arg("--target")
        .arg(target)
        .arg("--backup")
        .arg(backup_dir)
        .arg("--wait-pid")
        .arg(std::process::id().to_string())
        .arg("--result")
        .arg(result)
        .arg("--relaunch-file")
        .arg(target)
        .spawn()
}

/// Starts the verified Windows setup after this process exits so the installer
/// never overwrites a running executable.
pub fn launch_windows_setup_after_exit(
    current_exe: &Path,
    helper_path: &Path,
    setup: &Path,
    result: &Path,
) -> io::Result<std::process::Child> {
    if let Some(parent) = helper_path.parent() {
        fs::create_dir_all(parent)?;
    }
    fs::copy(current_exe, helper_path)?;
    Command::new(helper_path)
        .arg("--apply-update")
        .arg("--run-setup")
        .arg(setup)
        .arg("--wait-pid")
        .arg(std::process::id().to_string())
        .arg("--result")
        .arg(result)
        .spawn()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    fn file(relative: &str) -> PackageFile {
        PackageFile {
            relative: relative.to_string(),
        }
    }

    #[test]
    fn failed_install_restores_previous_files_and_keeps_user_data() {
        let root = std::env::temp_dir().join("sonic4_install_rollback");
        let _ = fs::remove_dir_all(&root);
        let install = root.join("install");
        let staging = root.join("staging");
        let backup = root.join("backup");
        let user = root.join("user");
        fs::create_dir_all(install.join("Runtime")).unwrap();
        fs::create_dir_all(install.join("recordings")).unwrap();
        fs::create_dir_all(staging.join("Runtime")).unwrap();
        fs::create_dir_all(user.join("Games").join("NPEB00153")).unwrap();
        fs::create_dir_all(user.join("Config")).unwrap();
        fs::create_dir_all(user.join("diagnostics")).unwrap();

        fs::write(install.join(LAUNCHER_EXE), b"OLD-LAUNCHER").unwrap();
        fs::write(install.join(RUNTIME_EXE), b"OLD-RUNTIME").unwrap();
        fs::write(install.join("keep.txt"), b"KEEP").unwrap();
        fs::write(install.join("recordings").join("game.rec"), b"RECORDING").unwrap();
        let vulkan = r#"backend = "Vulkan""#;
        let opengl = r#"backend = "OpenGL""#;
        fs::write(user.join("Config").join("launcher_config.toml"), vulkan).unwrap();
        fs::write(user.join("Config").join("opengl.toml"), opengl).unwrap();
        fs::write(
            user.join("Games").join("NPEB00153").join("pad_stage1.rec"),
            b"PAD",
        )
        .unwrap();
        fs::write(user.join("diagnostics").join("report.md"), b"DIAG").unwrap();

        fs::write(staging.join(LAUNCHER_EXE), b"NEW-LAUNCHER").unwrap();
        fs::write(staging.join(RUNTIME_EXE), b"NEW-RUNTIME").unwrap();

        let files = vec![file(LAUNCHER_EXE), file(RUNTIME_EXE)];
        let _guard = crate::i18n::test_lock();
        crate::i18n::set_language("en");
        let err = apply_plan(&ApplyRequest {
            install_dir: &install,
            staging_dir: &staging,
            backup_dir: &backup,
            files: &files,
            fail_before: Some(1),
        })
        .unwrap_err();
        assert!(
            err.0.to_ascii_lowercase().contains("injected")
                || err.0.to_ascii_lowercase().contains("fail"),
            "{}",
            err.0
        );
        assert_eq!(
            fs::read(install.join(LAUNCHER_EXE)).unwrap(),
            b"OLD-LAUNCHER"
        );
        assert_eq!(
            fs::read(install.join(RUNTIME_EXE)).unwrap(),
            b"OLD-RUNTIME"
        );
        assert_eq!(fs::read(install.join("keep.txt")).unwrap(), b"KEEP");
        assert_eq!(
            fs::read(install.join("recordings").join("game.rec")).unwrap(),
            b"RECORDING"
        );
        assert_eq!(
            fs::read(user.join("Config").join("launcher_config.toml")).unwrap(),
            vulkan.as_bytes()
        );
        assert_eq!(
            fs::read(user.join("Config").join("opengl.toml")).unwrap(),
            opengl.as_bytes()
        );
        assert_eq!(
            fs::read(user.join("Games").join("NPEB00153").join("pad_stage1.rec")).unwrap(),
            b"PAD"
        );
        assert_eq!(
            fs::read(user.join("diagnostics").join("report.md")).unwrap(),
            b"DIAG"
        );

        apply_plan(&ApplyRequest {
            install_dir: &install,
            staging_dir: &staging,
            backup_dir: &backup,
            files: &files,
            fail_before: None,
        })
        .unwrap();
        assert_eq!(
            fs::read(install.join(LAUNCHER_EXE)).unwrap(),
            b"NEW-LAUNCHER"
        );
        assert_eq!(
            fs::read(install.join(RUNTIME_EXE)).unwrap(),
            b"NEW-RUNTIME"
        );
        assert_eq!(fs::read(install.join("keep.txt")).unwrap(), b"KEEP");
        assert_eq!(
            fs::read(install.join("recordings").join("game.rec")).unwrap(),
            b"RECORDING"
        );
        assert_eq!(
            fs::read(user.join("Config").join("launcher_config.toml")).unwrap(),
            vulkan.as_bytes()
        );
        assert_eq!(
            fs::read(user.join("Config").join("opengl.toml")).unwrap(),
            opengl.as_bytes()
        );

        let _ = fs::remove_dir_all(&root);
    }
}
