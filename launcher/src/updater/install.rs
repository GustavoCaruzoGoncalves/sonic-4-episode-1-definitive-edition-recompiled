//! Replaces the portable install without touching user data.
//!
//! The running launcher is not overwritten in-process. A copy of the current
//! executable waits for the UI to exit, swaps the allowlisted files, and
//! restores the backup if a copy fails.

use crate::updater::archive::{PackageFile, LAUNCHER_EXE};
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
        return Err(ApplyError("Nenhum arquivo para instalar.".into()));
    }
    if same_dir(req.install_dir, req.staging_dir) || same_dir(req.install_dir, req.backup_dir) {
        return Err(ApplyError("Pasta de instalação inválida.".into()));
    }
    fs::create_dir_all(req.backup_dir).map_err(|e| ApplyError(e.to_string()))?;

    let mut done: Vec<Done> = Vec::new();
    for (index, file) in req.files.iter().enumerate() {
        if !is_installable(&file.relative) {
            return rollback_err(
                &done,
                req,
                format!("Arquivo fora da lista permitida: {}", file.relative),
            );
        }
        if req.fail_before == Some(index) {
            return rollback_err(&done, req, "Falha injetada depois do staging.".to_string());
        }
        let src = join_rel(req.staging_dir, &file.relative);
        let dest = join_rel(req.install_dir, &file.relative);
        if !src.is_file() {
            return rollback_err(
                &done,
                req,
                format!("Arquivo de staging ausente: {}", file.relative),
            );
        }
        let kind = if dest.exists() {
            let backup = join_rel(req.backup_dir, &file.relative);
            if let Some(parent) = backup.parent() {
                fs::create_dir_all(parent).map_err(|e| ApplyError(e.to_string()))?;
            }
            fs::copy(&dest, &backup)
                .map_err(|e| ApplyError(format!("Backup falhou ({}): {e}", file.relative)))?;
            BackupKind::Replaced
        } else {
            BackupKind::Created
        };
        if let Err(err) = replace_file(&src, &dest) {
            let _ = restore(&done, req);
            return Err(ApplyError(format!(
                "Falha ao instalar {}: {err}",
                file.relative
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
                    .map_err(|e| ApplyError(format!("Rollback falhou: {e}")))?;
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
                "arquivo de destino bloqueado",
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
                return Err(format!("manifest recusado: {}", file.relative));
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
            Ok(()) => "Atualização concluída.".to_string(),
            Err(err) => {
                format!("Falha na atualização. A instalação anterior foi restaurada. {err}")
            }
        },
    };
    if let Some(path) = result {
        let _ = write_result(Path::new(path), &applied);
    }
    if relaunch {
        if let Some(install) = install {
            let exe = Path::new(install).join(LAUNCHER_EXE);
            let _ = Command::new(exe).spawn();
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
fn wait_for_pid(_pid: u32) {
    // Linux: no equivalent wait-by-pid; the helper just proceeds.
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
        fs::write(
            install.join("Runtime").join("ps3-native-module.exe"),
            b"OLD-RUNTIME",
        )
        .unwrap();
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
        fs::write(
            staging.join("Runtime").join("ps3-native-module.exe"),
            b"NEW-RUNTIME",
        )
        .unwrap();

        let files = vec![file(LAUNCHER_EXE), file("Runtime/ps3-native-module.exe")];
        let err = apply_plan(&ApplyRequest {
            install_dir: &install,
            staging_dir: &staging,
            backup_dir: &backup,
            files: &files,
            fail_before: Some(1),
        })
        .unwrap_err();
        assert!(err.0.contains("Falha"), "{}", err.0);
        assert_eq!(
            fs::read(install.join(LAUNCHER_EXE)).unwrap(),
            b"OLD-LAUNCHER"
        );
        assert_eq!(
            fs::read(install.join("Runtime").join("ps3-native-module.exe")).unwrap(),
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
            fs::read(install.join("Runtime").join("ps3-native-module.exe")).unwrap(),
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
