//! Textures of the iPhone and iPad version, from the player's own copy of it. What is taken
//! and how is in `sonic4_l10n::mobile`. See docs/PHONE_TEXTURES.md.
//!
//! They are converted once, to a folder like that of a mod. `crate::mods::active` puts it
//! after the player's mods, so those count more.

use crate::logging::{AppLogger, LogCategory};
use sonic4_l10n::mobile;
use std::fs;
use std::io::{Read, Seek};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

/// The application's archive in the .ipa, and a limit well above its 78 MB.
const PACKAGE: &str = "resources.dz";
const MOST_BYTES: u64 = 512 << 20;

pub fn folder(data_root: &Path) -> PathBuf {
    data_root.join("PhoneTextures")
}

/// There while the player has them turned off. Beside the textures, so that every way of
/// starting the game sees the same.
fn off(data_root: &Path) -> PathBuf {
    folder(data_root).join("off.ini")
}

/// Only a complete folder ever gets this name.
pub fn installed(data_root: &Path) -> bool {
    folder(data_root).is_dir()
}

pub fn enabled(data_root: &Path) -> bool {
    installed(data_root) && !off(data_root).exists()
}

pub fn enable(data_root: &Path, on: bool) -> Result<(), String> {
    let file = off(data_root);
    let done = match (on, file.exists()) {
        (true, true) => fs::remove_file(&file),
        (false, false) => fs::write(&file, ""),
        _ => Ok(()),
    };
    done.map_err(|e| format!("{}: {e}", file.display()))
}

#[derive(Debug)]
pub enum ImportError {
    /// Not an .ipa of this game, or another version of it.
    WrongFile(String),
    Other(String),
}

impl From<String> for ImportError {
    fn from(e: String) -> Self {
        ImportError::Other(e)
    }
}

pub fn import(source: impl Read + Seek, data_root: &Path) -> Result<(), ImportError> {
    let staging = data_root.join("PhoneTextures.new");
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

fn extract(source: impl Read + Seek, staging: &Path) -> Result<(), ImportError> {
    let wrong = |e: zip::result::ZipError| match e {
        zip::result::ZipError::Io(e) => ImportError::Other(e.to_string()),
        e => ImportError::WrongFile(e.to_string()),
    };
    let mut zip = zip::ZipArchive::new(source).map_err(wrong)?;
    let inside = |n: &str| n.starts_with("Payload/") && n.ends_with(&format!(".app/{PACKAGE}"));
    let name = zip.file_names().find(|n| inside(n)).map(str::to_string);
    let name = name.ok_or_else(|| ImportError::WrongFile(format!("no {PACKAGE}")))?;
    let scratch = staging.join("package.tmp");
    let at = |e: std::io::Error| format!("{}: {e}", scratch.display());
    let mut to = fs::File::create(&scratch).map_err(at)?;
    let size = std::io::copy(&mut zip.by_name(&name).map_err(wrong)?.take(MOST_BYTES + 1), &mut to).map_err(at)?;
    if size > MOST_BYTES {
        return Err(ImportError::WrongFile(format!("{PACKAGE} is too large")));
    }
    drop(to);
    mobile::convert(fs::File::open(&scratch).map_err(at)?, staging).map_err(|e| match e {
        mobile::Error::Wrong(why) => ImportError::WrongFile(why),
        mobile::Error::Other(why) => ImportError::Other(why),
    })?;
    Ok(fs::remove_file(&scratch).map_err(at)?)
}

/// Deletes the converted textures. The player's own file is somewhere else and stays.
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
        let file = crate::platform::open_source(&source).map_err(|e| ImportError::Other(e.to_string()));
        let result = file.and_then(|f| import(f, &data_root)).map_err(|e| match e {
            ImportError::WrongFile(why) => {
                logger.warn(LogCategory::Import, format!("phone textures: {why}"));
                crate::i18n::t("phone.wrong_file")
            }
            ImportError::Other(why) => {
                logger.error(LogCategory::Import, format!("phone textures: {why}"));
                crate::i18n::tf("phone.error", &[("err", &why)])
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
    use std::io::{Cursor, Write};

    fn dir(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("s4-phone-{name}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    fn ipa(name: &str, data: &[u8]) -> Cursor<Vec<u8>> {
        let mut z = zip::ZipWriter::new(Cursor::new(Vec::new()));
        z.start_file(name, zip::write::SimpleFileOptions::default()).unwrap();
        z.write_all(data).unwrap();
        z.finish().unwrap()
    }

    #[test]
    fn a_wrong_file_changes_nothing() {
        let d = dir("wrong");
        fs::create_dir_all(folder(&d)).unwrap();
        fs::write(folder(&d).join("kept"), b"x").unwrap();
        for bad in [
            Cursor::new(b"not an ipa".to_vec()),
            // The first version for the iPad has its files loose.
            ipa("Payload/hog.app/G_COM/PLY/SON_TEX.AMB", b"#AMB"),
            ipa("Payload/Game.app/resources.dz", b"DTRZ\x01\0\x01\0\0A\0\0\0\xff\xff\0\0\0\0"),
        ] {
            assert!(matches!(import(bad, &d), Err(ImportError::WrongFile(_))));
        }
        assert!(folder(&d).join("kept").is_file() && !d.join("PhoneTextures.new").exists());
        fs::remove_dir_all(&d).unwrap();
    }

    /// After the player's mods, which therefore win, and only while they are on.
    #[test]
    fn on_off_and_remove() {
        let d = dir("state");
        assert!(!installed(&d) && !enabled(&d) && crate::mods::active(&d).is_empty());
        fs::create_dir_all(folder(&d).join("G_COM")).unwrap();
        fs::create_dir_all(d.join("Mods/One")).unwrap();
        fs::write(d.join("Mods/One/mod.ini"), "Name=One").unwrap();
        fs::write(d.join("Mods/mods.ini"), "One\n").unwrap();
        assert_eq!(crate::mods::active(&d), [d.join("Mods/One"), folder(&d)]);
        enable(&d, false).unwrap();
        enable(&d, false).unwrap();
        assert!(installed(&d) && !enabled(&d));
        assert_eq!(crate::mods::active(&d), [d.join("Mods/One")]);
        enable(&d, true).unwrap();
        assert!(enabled(&d));
        remove(&d).unwrap();
        remove(&d).unwrap();
        assert!(!installed(&d) && crate::mods::list(&d).len() == 1);
        fs::remove_dir_all(&d).unwrap();
    }

    /// With the player's own copy: S4_IPA=<the .ipa of version 1.5.2>
    #[test]
    fn imports_the_real_one() {
        let Some(source) = std::env::var_os("S4_IPA") else { return };
        let d = dir("real");
        import(fs::File::open(source).unwrap(), &d).unwrap();
        assert!(enabled(&d) && fs::read_dir(folder(&d)).unwrap().count() == 6, "the game's folders and nothing else");
        fs::remove_dir_all(&d).unwrap();
    }
}
