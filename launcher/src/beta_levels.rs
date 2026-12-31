//! The second acts of Casino Street and Lost Labyrinth as in the February 2010 prototype,
//! from the player's own copy of it. See docs/BETA_LEVELS.md.
//!
//! Importing keeps only the twelve map files of those acts. `extras` hands them to the
//! preparation of the game's archive, where `runtime/common/beta_levels` finds them.

use crate::logging::{AppLogger, LogCategory};
use sha2::{Digest, Sha256};
use sonic4_l10n::cpk::Cpk;
use sonic4_l10n::overlay::{Content, Extras};
use sonic4_prep::error::ErrorKind;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::Mutex;

/// Tells the runtime that the maps are in the archive.
pub const VARIABLE: &str = "SONIC4_BETA_LEVELS";

/// SHA-256 of the files, one after the other.
const MAPS: &str = "636ee65868062a8d367266bea74559cb3d7625cb1a92c57b6538533f18d2f592";

pub fn folder(data_root: &Path) -> PathBuf {
    data_root.join("BetaLevels")
}

/// (path in the prototype, path in the game's archive)
fn files() -> impl Iterator<Item = (String, String)> {
    [2, 3].into_iter().flat_map(|z| {
        [format!("{z}2_MAP"), format!("{z}_M"), format!("{z}_T"), format!("{z}_ATTR"), format!("{z}_M_M"), format!("{z}_M_V")]
            .map(|f| (format!("G_ZONE{z}/MAP/ZONE{f}.AMB"), format!("G_BETA{z}/MAP/ZONE{f}.AMB")))
    })
}

pub fn installed(data_root: &Path) -> bool {
    files().all(|(_, to)| folder(data_root).join(to).is_file())
}

pub fn extras(data_root: &Path) -> Extras {
    Extras { files: files().map(|(_, to)| (to.clone(), Content::File(folder(data_root).join(to)))).collect(), ..Extras::default() }
}

pub enum ImportError {
    /// Not the prototype, or another build of it.
    WrongFile(String),
    Other(String),
}

impl From<String> for ImportError {
    fn from(e: String) -> Self {
        ImportError::Other(e)
    }
}

pub fn import(source: &Path, data_root: &Path) -> Result<(), ImportError> {
    let staging = data_root.join("BetaLevels.new");
    let at = |p: &Path, e: std::io::Error| format!("{}: {e}", p.display());
    // Only ever holds what an import that was interrupted left.
    if staging.exists() {
        fs::remove_dir_all(&staging).map_err(|e| at(&staging, e))?;
    }
    fs::create_dir_all(&staging).map_err(|e| at(&staging, e))?;
    let done = extract(source, &staging).and_then(|()| {
        remove(data_root)?;
        Ok(fs::rename(&staging, folder(data_root)).map_err(|e| at(&staging, e))?)
    });
    if done.is_err() {
        let _ = fs::remove_dir_all(&staging);
    }
    done
}

fn extract(source: &Path, staging: &Path) -> Result<(), ImportError> {
    let scratch = staging.join("package.tmp");
    let file = crate::platform::open_source(source).map_err(|e| e.to_string())?;
    let archive = sonic4_prep::prototype::open_archive(file, &scratch).map_err(|e| match e.kind {
        ErrorKind::UnsupportedGame | ErrorKind::InvalidPkg => ImportError::WrongFile(e.message),
        _ => ImportError::Other(e.message),
    })?;
    let mut cpk = Cpk::read_from(Box::new(archive))?;
    let mut sum = Sha256::new();
    for (from, to) in files() {
        let i = cpk.find(&from).ok_or_else(|| ImportError::WrongFile(format!("no {from}")))?;
        let data = cpk.read(i)?;
        sum.update(&data);
        let to = staging.join(to);
        fs::create_dir_all(to.parent().unwrap_or(staging))
            .and_then(|()| fs::write(&to, &data))
            .map_err(|e| format!("{}: {e}", to.display()))?;
    }
    drop(cpk);
    if scratch.exists() {
        fs::remove_file(&scratch).map_err(|e| format!("{}: {e}", scratch.display()))?;
    }
    match hex::encode(sum.finalize()) {
        s if s == MAPS => Ok(()),
        s => Err(ImportError::WrongFile(format!("maps {s}"))),
    }
}

/// Deletes the imported maps. The player's own file is somewhere else and stays.
pub fn remove(data_root: &Path) -> Result<(), String> {
    let dir = folder(data_root);
    if !dir.exists() {
        return Ok(());
    }
    fs::remove_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))
}

// ---------------------------------------------------------------- the import from the page

#[derive(Default)]
enum Job {
    #[default]
    None,
    Running,
    Done(Result<(), String>),
}

static JOB: Mutex<Job> = Mutex::new(Job::None);

pub fn importing() -> bool {
    JOB.lock().is_ok_and(|j| matches!(*j, Job::Running))
}

/// The result of an import that has just ended, once.
pub fn finished() -> Option<Result<(), String>> {
    let mut job = JOB.lock().ok()?;
    match std::mem::take(&mut *job) {
        Job::Done(r) => Some(r),
        other => {
            *job = other;
            None
        }
    }
}

pub fn start_import(source: PathBuf, data_root: PathBuf, logger: AppLogger) {
    match JOB.lock() {
        Ok(mut job) if !matches!(*job, Job::Running) => *job = Job::Running,
        _ => return,
    }
    std::thread::spawn(move || {
        let result = import(&source, &data_root).map_err(|e| match e {
            ImportError::WrongFile(why) => {
                logger.warn(LogCategory::Import, format!("beta levels: {why}"));
                crate::i18n::t("beta.wrong_file")
            }
            ImportError::Other(why) => {
                logger.error(LogCategory::Import, format!("beta levels: {why}"));
                crate::i18n::tf("beta.error", &[("err", &why)])
            }
        });
        if let Ok(mut job) = JOB.lock() {
            *job = Job::Done(result);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    fn dir(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("s4-beta-{name}-{}", std::process::id()));
        fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn a_wrong_file_changes_nothing() {
        let d = dir("wrong");
        fs::write(d.join("a.pkg"), b"not a package").unwrap();
        fs::create_dir_all(folder(&d)).unwrap();
        fs::write(folder(&d).join("kept"), b"x").unwrap();
        assert!(matches!(import(&d.join("a.pkg"), &d), Err(ImportError::WrongFile(_))));
        assert!(matches!(import(&d.join("absent.pkg"), &d), Err(ImportError::Other(_))));
        assert!(folder(&d).join("kept").is_file() && !d.join("BetaLevels.new").exists() && !installed(&d));
        fs::remove_dir_all(&d).unwrap();
    }

    /// The names are the ones the game is pointed to.
    #[test]
    fn names_match_the_runtime() {
        let runtime = include_str!("../../runtime/common/beta_levels/guest_hooks.cpp");
        assert!(runtime.contains(r#"memcpy(path + 2, "BETA", 4)"#));
        assert!(include_str!("../../runtime/common/beta_levels/beta_levels.c").contains(VARIABLE));
        assert!(files().all(|(from, to)| to == from.replacen("G_ZONE", "G_BETA", 1)));
        assert_eq!(files().count(), 12);
    }

    /// With the player's own copy: S4_PROTOTYPE=<the .zip or .pkg>
    #[test]
    fn imports_the_prototype() {
        let Some(source) = std::env::var_os("S4_PROTOTYPE").map(PathBuf::from) else { return };
        let d = dir("real");
        assert!(import(&source, &d).is_ok());
        assert!(installed(&d) && fs::read_dir(folder(&d)).unwrap().count() == 2);
        assert_eq!(extras(&d).files.len(), 12);
        remove(&d).unwrap();
        assert!(!installed(&d));
        fs::remove_dir_all(&d).unwrap();
    }
}
