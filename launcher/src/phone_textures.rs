//! Textures of the phone version (iPhone, iPad and Android), from the player's own copy of it. What is taken
//! and how is in `sonic4_l10n::mobile`. See docs/PHONE_TEXTURES.md.
//!
//! They are converted once, to two folders like those of mods: what is better there, and the
//! rest. `crate::mods::active` puts them after the player's mods, so those count more.

use crate::logging::{AppLogger, LogCategory};
use sonic4_l10n::mobile;
use sonic4_prep::util::{copy_blocks, in_blocks};
use std::fs;
use std::io::{Read, Seek};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

/// The application's archive in the .ipa, and a limit well above its 78 MB. The one for
/// Android is 87 MB.
const PACKAGE: &str = "resources.dz";
const MOST_BYTES: u64 = 512 << 20;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Mode {
    /// Everything as on the PlayStation 3.
    Ps3,
    /// What is better in the phone version, and the rest of the PlayStation 3.
    #[default]
    Mixed,
    /// Everything that has a counterpart in the phone version.
    Phone,
}

impl Mode {
    pub const ALL: [Mode; 3] = [Mode::Ps3, Mode::Mixed, Mode::Phone];

    pub fn name(self) -> &'static str {
        match self {
            Mode::Ps3 => "ps3",
            Mode::Mixed => "mixed",
            Mode::Phone => "phone",
        }
    }
}

pub fn folder(data_root: &Path) -> PathBuf {
    data_root.join("PhoneTextures")
}

/// What the player chose. Beside the textures, so that every way of starting the game sees
/// the same.
fn choice(data_root: &Path) -> PathBuf {
    folder(data_root).join("mode.ini")
}

/// Only a complete folder ever gets this name.
pub fn installed(data_root: &Path) -> bool {
    folder(data_root).is_dir()
}

pub fn mode(data_root: &Path) -> Mode {
    if !installed(data_root) {
        return Mode::Ps3;
    }
    let text = fs::read_to_string(choice(data_root)).unwrap_or_default();
    Mode::ALL.into_iter().find(|m| m.name() == text.trim()).unwrap_or_default()
}

pub fn set_mode(data_root: &Path, mode: Mode) -> Result<(), String> {
    let file = choice(data_root);
    fs::write(&file, mode.name()).map_err(|e| format!("{}: {e}", file.display()))
}

/// The folders for the game, the first one counting most.
pub fn active(data_root: &Path) -> Vec<PathBuf> {
    let names: &[&str] = match mode(data_root) {
        Mode::Ps3 => &[],
        Mode::Mixed => &[mobile::BEST],
        Mode::Phone => &[mobile::BEST, mobile::REST],
    };
    names.iter().map(|n| folder(data_root).join(n)).collect()
}

#[derive(Debug)]
pub enum ImportError {
    /// An application for Android without its .obb, where the textures are.
    NoObb,
    /// Not a file of this game, or another version of it.
    WrongFile(String),
    Other(String),
}

impl From<String> for ImportError {
    fn from(e: String) -> Self {
        ImportError::Other(e)
    }
}

pub fn import(source: impl Read + Seek + Send, data_root: &Path) -> Result<(), ImportError> {
    let staging = data_root.join("PhoneTextures.new");
    let at = |p: &Path, e: std::io::Error| format!("{}: {e}", p.display());
    // Only ever holds what an import that was interrupted left.
    if staging.exists() {
        fs::remove_dir_all(&staging).map_err(|e| at(&staging, e))?;
    }
    fs::create_dir_all(&staging).map_err(|e| at(&staging, e))?;
    let before = installed(data_root).then(|| mode(data_root));
    let done = extract(source, &staging).and_then(|()| {
        remove(data_root)?;
        Ok(fs::rename(&staging, folder(data_root)).map_err(|e| at(&staging, e))?)
    });
    if done.is_err() {
        let _ = fs::remove_dir_all(&staging);
    }
    done?;
    Ok(before.map_or(Ok(()), |m| set_mode(data_root, m))?)
}

/// `source` is an .ipa, the .obb of the application for Android, or a ZIP file with it.
fn extract(mut source: impl Read + Seek + Send, staging: &Path) -> Result<(), ImportError> {
    let convert = |from: &mut dyn Archive, to: &Path| {
        mobile::convert(from, to).map_err(|e| match e {
            mobile::Error::Wrong(why) => ImportError::WrongFile(why),
            mobile::Error::Other(why) => ImportError::Other(why),
        })
    };
    let io = |e: std::io::Error| ImportError::Other(e.to_string());
    let mut magic = Vec::new();
    source.by_ref().take(4).read_to_end(&mut magic).map_err(io)?;
    source.rewind().map_err(io)?;
    if magic == b"DTRZ" {
        return convert(&mut source, staging);
    }
    let wrong = |e: zip::result::ZipError| match e {
        zip::result::ZipError::Io(e) => ImportError::Other(e.to_string()),
        e => ImportError::WrongFile(e.to_string()),
    };
    let mut zip = zip::ZipArchive::new(in_blocks(source)).map_err(wrong)?;
    let inside = |n: &str| n.starts_with("Payload/") && n.ends_with(&format!(".app/{PACKAGE}")) || n.to_ascii_lowercase().ends_with(".obb");
    let name = zip.file_names().find(|n| inside(n)).map(str::to_string);
    let android = |n: &str| n == "AndroidManifest.xml" || n.to_ascii_lowercase().ends_with(".apk");
    let name = name.ok_or_else(|| match zip.file_names().any(android) {
        true => ImportError::NoObb,
        false => ImportError::WrongFile(format!("no {PACKAGE}")),
    })?;
    let scratch = staging.join("package.tmp");
    let at = |e: std::io::Error| format!("{}: {e}", scratch.display());
    let mut to = fs::File::create(&scratch).map_err(at)?;
    let size = copy_blocks(&mut zip.by_name(&name).map_err(wrong)?.take(MOST_BYTES + 1), &mut to).map_err(at)?;
    if size > MOST_BYTES {
        return Err(ImportError::WrongFile(format!("{PACKAGE} is too large")));
    }
    drop(to);
    convert(&mut fs::File::open(&scratch).map_err(at)?, staging)?;
    Ok(fs::remove_file(&scratch).map_err(at)?)
}

pub(crate) trait Archive: Read + Seek + Send {}
impl<T: Read + Seek + Send> Archive for T {}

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

/// An import beside the page that started it.
pub struct Importer(Mutex<Job>);

impl Importer {
    #[allow(clippy::new_without_default)]
    pub const fn new() -> Self {
        Importer(Mutex::new(Job::None))
    }

    pub fn running(&self) -> bool {
        self.0.lock().is_ok_and(|j| matches!(*j, Job::Running))
    }

    /// The result of an import that has just ended, once.
    pub fn finished(&self) -> Option<Result<(), String>> {
        let mut job = self.0.lock().ok()?;
        match std::mem::take(&mut *job) {
            Job::Done(r) => Some(r),
            other => {
                *job = other;
                None
            }
        }
    }

    pub fn start(&'static self, work: impl FnOnce() -> Result<(), String> + Send + 'static) {
        match self.0.lock() {
            Ok(mut job) if !matches!(*job, Job::Running) => *job = Job::Running,
            _ => return,
        }
        std::thread::spawn(move || {
            let result = work();
            if let Ok(mut job) = self.0.lock() {
                *job = Job::Done(result);
            }
        });
    }
}

pub static IMPORT: Importer = Importer::new();

pub fn start_import(source: PathBuf, data_root: PathBuf, logger: AppLogger) {
    IMPORT.start(move || {
        let file = crate::platform::open_source(&source).map_err(|e| ImportError::Other(e.to_string()));
        file.and_then(|f| import(f, &data_root)).map_err(|e| match e {
            ImportError::NoObb => crate::i18n::t("phone.no_obb"),
            ImportError::WrongFile(why) => {
                logger.warn(LogCategory::Import, format!("phone textures: {why}"));
                crate::i18n::t("phone.wrong_file")
            }
            ImportError::Other(why) => {
                logger.error(LogCategory::Import, format!("phone textures: {why}"));
                crate::i18n::tf("phone.error", &[("err", &why)])
            }
        })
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

    #[test]
    fn android_needs_its_obb() {
        let d = dir("apk");
        for name in ["AndroidManifest.xml", "base.apk"] {
            assert!(matches!(import(ipa(name, b"x"), &d), Err(ImportError::NoObb)));
        }
        // Found, but not one of this game.
        let bad = b"DTRZ\x01\0\x01\0\0A\0\0\0\xff\xff\0\0\0\0";
        for source in [ipa("com.sega/main.1.com.sega.obb", bad), Cursor::new(bad.to_vec())] {
            assert!(matches!(import(source, &d), Err(ImportError::WrongFile(_))));
        }
        assert!(!installed(&d) && !d.join("PhoneTextures.new").exists());
        fs::remove_dir_all(&d).unwrap();
    }

    /// After the player's mods, which therefore win.
    #[test]
    fn three_modes_and_remove() {
        let d = dir("state");
        assert!(!installed(&d) && mode(&d) == Mode::Ps3 && crate::mods::active(&d).is_empty());
        fs::create_dir_all(folder(&d)).unwrap();
        fs::create_dir_all(d.join("Mods/One")).unwrap();
        fs::write(d.join("Mods/One/mod.ini"), "Name=One").unwrap();
        fs::write(d.join("Mods/mods.ini"), "One\n").unwrap();
        let (one, best, rest) = (d.join("Mods/One"), folder(&d).join("best"), folder(&d).join("rest"));
        assert_eq!(mode(&d), Mode::Mixed, "what a new import starts with");
        for (m, want) in [(Mode::Ps3, vec![&one]), (Mode::Phone, vec![&one, &best, &rest]), (Mode::Mixed, vec![&one, &best])] {
            set_mode(&d, m).unwrap();
            assert_eq!(mode(&d), m);
            assert_eq!(crate::mods::active(&d).iter().collect::<Vec<_>>(), want);
        }
        remove(&d).unwrap();
        remove(&d).unwrap();
        assert!(!installed(&d) && crate::mods::list(&d).len() == 1);
        fs::remove_dir_all(&d).unwrap();
    }

    /// With the player's own copies: S4_IPA=<the .ipa of version 1.5.2>, S4_OBB=<the .obb
    /// for Android, or a ZIP file with it>
    #[test]
    fn imports_the_real_ones() {
        for source in ["S4_IPA", "S4_OBB"].into_iter().filter_map(std::env::var_os) {
            let d = dir("real");
            import(fs::File::open(&source).unwrap(), &d).unwrap();
            set_mode(&d, Mode::Phone).unwrap();
            import(fs::File::open(&source).unwrap(), &d).unwrap();
            assert_eq!(mode(&d), Mode::Phone, "a new import keeps the choice");
            let mut names: Vec<_> = fs::read_dir(folder(&d)).unwrap().map(|e| e.unwrap().file_name()).collect();
            names.sort();
            assert_eq!(names, ["best", "mode.ini", "rest"]);
            fs::remove_dir_all(&d).unwrap();
        }
    }
}
