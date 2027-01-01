//! The first Sonic of the phone version, with his animations, from the player's own copy
//! of it. What is taken and how is in `sonic4_l10n::classic`. See docs/CLASSIC_SONIC.md.
//!
//! Any file that has him will do: what counts is the model and the animations inside, not
//! the version or the name of the file.

use crate::logging::{AppLogger, LogCategory};
use crate::phone_textures::{Archive, ImportError, Importer};
use sonic4_l10n::{classic, mobile};
use sonic4_prep::util::{copy_blocks, in_blocks};
use std::fs;
use std::io::{Read, Seek};
use std::path::{Path, PathBuf};

/// Well above the size of any of his files, and of an archive of the application.
const MOST_FILE: u64 = 32 << 20;
const MOST_ARCHIVE: u64 = 1 << 30;

pub fn folder(data_root: &Path) -> PathBuf {
    data_root.join("ClassicSonic")
}

fn off(data_root: &Path) -> PathBuf {
    folder(data_root).join("off.ini")
}

/// Only a complete folder ever gets this name.
pub fn installed(data_root: &Path) -> bool {
    folder(data_root).is_dir()
}

pub fn is_on(data_root: &Path) -> bool {
    installed(data_root) && !off(data_root).exists()
}

pub fn set_on(data_root: &Path, on: bool) -> Result<(), String> {
    let file = off(data_root);
    let done = match on {
        true if !file.exists() => Ok(()),
        true => fs::remove_file(&file),
        false => fs::write(&file, "off\n"),
    };
    done.map_err(|e| format!("{}: {e}", file.display()))
}

pub fn active(data_root: &Path) -> Option<PathBuf> {
    is_on(data_root).then(|| folder(data_root))
}

pub fn import(source: impl Read + Seek + Send, data_root: &Path) -> Result<(), ImportError> {
    let staging = data_root.join("ClassicSonic.new");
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

/// `source` is an application or any other ZIP file with his files loose or in an archive
/// of the game, or such an archive by itself.
fn extract(mut source: impl Read + Seek + Send, staging: &Path) -> Result<(), ImportError> {
    let of = |e: mobile::Error| match e {
        mobile::Error::Wrong(why) => ImportError::WrongFile(why),
        mobile::Error::Other(why) => ImportError::Other(why),
    };
    let io = |e: std::io::Error| ImportError::Other(e.to_string());
    let mut magic = Vec::new();
    source.by_ref().take(4).read_to_end(&mut magic).map_err(io)?;
    source.rewind().map_err(io)?;
    if magic == b"DTRZ" {
        return classic::extract_archive(&mut source as &mut dyn Archive, staging).map_err(of);
    }
    let wrong = |e: zip::result::ZipError| match e {
        zip::result::ZipError::Io(e) => ImportError::Other(e.to_string()),
        e => ImportError::WrongFile(e.to_string()),
    };
    let mut zip = zip::ZipArchive::new(in_blocks(source)).map_err(wrong)?;
    let names: Vec<String> = zip.file_names().map(str::to_string).collect();
    let find = |end: &str| names.iter().find(|n| n.replace('\\', "/").to_ascii_uppercase().ends_with(end));
    let mut why = ImportError::WrongFile("no model of Sonic".into());
    let first = format!("/{}", classic::MODEL);
    if find(&first).is_some() {
        let read = |path: &str| {
            let mut b = Vec::new();
            zip.by_name(find(&format!("/{path}"))?).ok()?.take(MOST_FILE).read_to_end(&mut b).ok()?;
            Some(b)
        };
        match classic::extract(read, staging).map_err(of) {
            Err(e @ ImportError::WrongFile(_)) => why = e,
            done => return done,
        }
    }
    for name in names.iter().filter(|n| [".DZ", ".OBB"].iter().any(|x| n.to_ascii_uppercase().ends_with(x))) {
        let scratch = staging.join("package.tmp");
        let at = |e: std::io::Error| format!("{}: {e}", scratch.display());
        let mut to = fs::File::create(&scratch).map_err(at)?;
        let size = copy_blocks(&mut zip.by_name(name).map_err(wrong)?.take(MOST_ARCHIVE + 1), &mut to).map_err(at)?;
        drop(to);
        let done = match size > MOST_ARCHIVE {
            true => Err(ImportError::WrongFile(format!("{name} is too large"))),
            false => classic::extract_archive(fs::File::open(&scratch).map_err(at)?, staging).map_err(of),
        };
        fs::remove_file(&scratch).map_err(at)?;
        match done {
            Err(e @ ImportError::WrongFile(_)) => why = e,
            done => return done,
        }
    }
    Err(why)
}

/// Deletes what was taken. The player's own file is somewhere else and stays.
pub fn remove(data_root: &Path) -> Result<(), String> {
    let dir = folder(data_root);
    if !dir.exists() {
        return Ok(());
    }
    fs::remove_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))
}

pub static IMPORT: Importer = Importer::new();

pub fn start_import(source: PathBuf, data_root: PathBuf, logger: AppLogger) {
    IMPORT.start(move || {
        let file = crate::platform::open_source(&source).map_err(|e| ImportError::Other(e.to_string()));
        file.and_then(|f| import(f, &data_root)).map_err(|e| match e {
            ImportError::Other(why) => {
                logger.error(LogCategory::Import, format!("classic Sonic: {why}"));
                crate::i18n::tf("classic.error", &[("err", &why)])
            }
            ImportError::WrongFile(why) => {
                logger.warn(LogCategory::Import, format!("classic Sonic: {why}"));
                crate::i18n::t("classic.wrong_file")
            }
            ImportError::NoObb => crate::i18n::t("classic.wrong_file"),
        })
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Cursor, Write};

    fn dir(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("s4-classic-{name}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    fn zipped(files: &[(&str, &[u8])]) -> Cursor<Vec<u8>> {
        let mut z = zip::ZipWriter::new(Cursor::new(Vec::new()));
        for (name, data) in files {
            z.start_file(*name, zip::write::SimpleFileOptions::default()).unwrap();
            z.write_all(data).unwrap();
        }
        z.finish().unwrap()
    }

    #[test]
    fn a_wrong_file_changes_nothing() {
        let d = dir("wrong");
        fs::create_dir_all(folder(&d)).unwrap();
        fs::write(folder(&d).join("kept"), b"x").unwrap();
        let bad = b"DTRZ\x01\0\x01\0\0A\0\0\0\xff\xff\0\0\0\0";
        for source in [
            Cursor::new(b"not an ipa".to_vec()),
            Cursor::new(bad.to_vec()),
            zipped(&[("AndroidManifest.xml", b"x")]),
            zipped(&[("Payload/hog.app/G_COM/PLY/SON_MDL.AMB", b"#AMB")]),
            zipped(&[("Payload/a.app/resources.dz", bad), ("b/main.obb", b"?")]),
        ] {
            assert!(matches!(import(source, &d), Err(ImportError::WrongFile(_))));
        }
        assert!(folder(&d).join("kept").is_file() && !d.join("ClassicSonic.new").exists());
        fs::remove_dir_all(&d).unwrap();
    }

    /// After the player's mods and before the textures of the phone version.
    #[test]
    fn on_off_and_remove() {
        let d = dir("state");
        assert!(!installed(&d) && !is_on(&d) && crate::mods::active(&d).is_empty());
        for p in [folder(&d), d.join("PhoneTextures"), d.join("Mods/One")] {
            fs::create_dir_all(p).unwrap();
        }
        fs::write(d.join("Mods/One/mod.ini"), "Name=One").unwrap();
        fs::write(d.join("Mods/mods.ini"), "One\n").unwrap();
        let all = [d.join("Mods/One"), folder(&d), d.join("PhoneTextures/best")];
        assert_eq!(crate::mods::active(&d), all);
        for _ in 0..2 {
            set_on(&d, false).unwrap();
            assert!(!is_on(&d) && installed(&d));
        }
        assert_eq!(crate::mods::active(&d), [all[0].clone(), all[2].clone()]);
        for _ in 0..2 {
            set_on(&d, true).unwrap();
            assert!(is_on(&d));
        }
        remove(&d).unwrap();
        remove(&d).unwrap();
        assert!(!installed(&d) && crate::mods::list(&d).len() == 1);
        fs::remove_dir_all(&d).unwrap();
    }

    /// With the player's own copies: S4_IPA_OLD=<one with the first Sonic>, S4_IPA=<one
    /// with the HD version>, and the first one in other forms.
    #[test]
    fn imports_the_real_one() {
        let Some(source) = std::env::var_os("S4_IPA_OLD") else { return };
        let d = dir("real");
        import(fs::File::open(&source).unwrap(), &d).unwrap();
        assert!(is_on(&d) && folder(&d).join(classic::MARK).is_file());

        // Another version might have its files in other places.
        let mut z = zip::ZipArchive::new(fs::File::open(&source).unwrap()).unwrap();
        let mut files = Vec::new();
        for i in 0..z.len() {
            let mut f = z.by_index(i).unwrap();
            if let Some((_, n)) = f.name().to_string().split_once("/G_COM/PLY/").filter(|(_, n)| n.starts_with('S')) {
                let mut b = Vec::new();
                f.read_to_end(&mut b).unwrap();
                files.push((format!("Other/Data/g_com/ply/{}", n.to_lowercase()), b));
            }
        }
        remove(&d).unwrap();
        let list: Vec<(&str, &[u8])> = files.iter().map(|(n, b)| (n.as_str(), &b[..])).collect();
        import(zipped(&list), &d).unwrap();
        assert!(is_on(&d));
        // Without the animations it is not him.
        let less: Vec<_> = list.iter().filter(|(n, _)| !n.contains("mtn")).copied().collect();
        assert!(matches!(import(zipped(&less), &d), Err(ImportError::WrongFile(_))));
        if let Some(hd) = std::env::var_os("S4_IPA") {
            assert!(matches!(import(fs::File::open(hd).unwrap(), &d), Err(ImportError::WrongFile(_))));
        }
        assert!(is_on(&d), "what was there stays");
        fs::remove_dir_all(&d).unwrap();
    }
}
