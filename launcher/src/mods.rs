//! Mods of the PC version: installing them from a ZIP, the list, which are on and in
//! what order. What they change is in `sonic4_l10n::mods`. See docs/MODS.md.
//!
//! `Mods/<folder>/mod.ini` and `Mods/mods.ini` are those of the PC mod loader, so its
//! folders can be copied as they are.

use crate::logging::{AppLogger, LogCategory};
use sonic4_l10n::mods::{self, Mod, Report};
use std::collections::BTreeSet;
use std::fs;
use std::io::{Read, Seek};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

const MOST_FILES: usize = 20_000;
const MOST_BYTES: u64 = 2 << 30;

pub fn folder(data_root: &Path) -> PathBuf {
    data_root.join("Mods")
}

#[derive(Clone, Debug, PartialEq)]
pub struct Item {
    pub info: Mod,
    pub on: bool,
}

/// The mods that are on, the one that counts most first, and then the others.
pub fn list(data_root: &Path) -> Vec<Item> {
    let mut found = mods::list(&folder(data_root));
    let mut out = Vec::new();
    for name in fs::read_to_string(folder(data_root).join("mods.ini")).unwrap_or_default().lines() {
        let name = name.trim().trim_start_matches('\u{feff}');
        if let Some(i) = found.iter().position(|m| m.folder.eq_ignore_ascii_case(name)) {
            out.push(Item { info: found.remove(i), on: true });
        }
    }
    out.extend(found.into_iter().map(|info| Item { info, on: false }));
    out
}

pub fn save(data_root: &Path, items: &[Item]) -> Result<(), String> {
    let text: String = items.iter().filter(|i| i.on).map(|i| format!("{}\n", i.info.folder)).collect();
    let (to, tmp) = (folder(data_root).join("mods.ini"), folder(data_root).join("mods.ini.tmp"));
    fs::create_dir_all(folder(data_root))
        .and_then(|()| fs::write(&tmp, text))
        .and_then(|()| fs::rename(&tmp, &to))
        .map_err(|e| format!("{}: {e}", to.display()))
}

/// Turns on the folders that another launcher has put here since the last time: there,
/// installing is asking for it. One that the player turned off stays off (`mods.seen`).
pub fn accept_new(data_root: &Path) {
    let dir = folder(data_root);
    for d in fs::read_dir(&dir).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| p.is_dir()) {
        let inside: Vec<String> =
            fs::read_dir(&d).into_iter().flatten().flatten().map(|e| e.file_name().to_string_lossy().into_owned()).collect();
        let Some(name) = d.file_name().map(|n| n.to_string_lossy()) else { continue };
        if !name.starts_with('.') && inside.iter().any(|n| is_game_folder(n)) && !inside.iter().any(|n| n.eq_ignore_ascii_case("mod.ini")) {
            let _ = fs::write(d.join("mod.ini"), format!("Name={name}\n"));
        }
    }
    let seen_file = dir.join("mods.seen");
    let seen = fs::read_to_string(&seen_file).unwrap_or_default();
    let mut items = list(data_root);
    let is_new = |i: &Item| !i.on && !seen.lines().any(|s| s.eq_ignore_ascii_case(&i.info.folder));
    if items.iter().any(is_new) {
        items.sort_by_key(|i| (!is_new(i), !i.on));
        items.iter_mut().filter(|i| is_new(i)).for_each(|i| i.on = true);
        if save(data_root, &items).is_err() {
            return;
        }
    }
    let now: String = items.iter().map(|i| format!("{}\n", i.info.folder)).collect();
    if now != seen && dir.is_dir() {
        let _ = fs::write(seen_file, now);
    }
}

/// The folders for the game, in the order that `sonic4_l10n::prepare_mods` takes. The
/// first Sonic of the phone version and its textures go last: a mod that changes the same
/// things counts more.
pub fn active(data_root: &Path) -> Vec<PathBuf> {
    let phone = crate::classic_sonic::active(data_root).into_iter().chain(crate::phone_textures::active(data_root));
    list(data_root).into_iter().filter(|i| i.on).map(|i| folder(data_root).join(i.info.folder)).chain(phone).collect()
}

/// What the last start said about the mods.
pub fn report(l10n_cache: &Path) -> Report {
    Report::parse(&fs::read_to_string(l10n_cache.join(sonic4_l10n::MODS_REPORT)).unwrap_or_default())
}

pub fn remove(data_root: &Path, name: &str) -> Result<(), String> {
    // Only ever a folder the list has given.
    let item = list(data_root).into_iter().find(|i| i.info.folder == name).ok_or("no such mod")?;
    let dir = folder(data_root).join(item.info.folder);
    fs::remove_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))?;
    let left = list(data_root);
    save(data_root, &left)
}

#[derive(Debug)]
pub enum InstallError {
    /// A RAR or 7-Zip file.
    Packed,
    /// No mod of this game in it.
    NoMod,
    Other(String),
}

impl From<String> for InstallError {
    fn from(e: String) -> Self {
        InstallError::Other(e)
    }
}

/// A folder name that every system takes, also the SD card of a console.
fn tidy(name: &str) -> String {
    let s: String = name.chars().map(|c| if c.is_control() || "<>:\"/\\|?*".contains(c) { '_' } else { c }).take(80).collect();
    match s.trim().trim_end_matches('.').trim() {
        "" => "Mod".into(),
        s => s.into(),
    }
}

/// The top folders of the game's archive.
fn is_game_folder(name: &str) -> bool {
    let n = name.to_ascii_uppercase();
    ["DEMO", "MSG", "SOUND", "NNSTDSHADER"].contains(&n.as_str()) || n.starts_with("G_")
}

/// Where the mods are in a ZIP: the folders with a mod.ini, or else the one that has the
/// folders of the game.
fn roots(names: &[String]) -> BTreeSet<String> {
    let of = |n: &str| n.rfind('/').map_or(String::new(), |i| n[..=i].to_string());
    let with_ini: BTreeSet<String> =
        names.iter().filter(|n| n.rsplit('/').next().is_some_and(|f| f.eq_ignore_ascii_case("mod.ini"))).map(|n| of(n)).collect();
    if !with_ini.is_empty() {
        // One inside another is a copy that was packed by mistake: the outer one counts.
        return with_ini.iter().filter(|r| !with_ini.iter().any(|o| o != *r && r.starts_with(o.as_str()))).cloned().collect();
    }
    names
        .iter()
        .filter_map(|n| {
            let parts: Vec<&str> = n.split('/').collect();
            let at = parts[..parts.len() - 1].iter().position(|p| is_game_folder(p))?;
            Some(parts[..at].iter().map(|p| format!("{p}/")).collect())
        })
        .collect()
}

/// Unpacks the mods of a ZIP and gives their folders. One of the same name is replaced.
pub fn install(source: impl Read + Seek, file_name: &str, data_root: &Path) -> Result<Vec<String>, InstallError> {
    let mut source = source;
    let mut magic = [0u8; 6];
    let n = source.read(&mut magic).map_err(|e| e.to_string())?;
    if magic[..n].starts_with(b"Rar!") || magic[..n].starts_with(b"7z\xbc\xaf") {
        return Err(InstallError::Packed);
    }
    source.rewind().map_err(|e| e.to_string())?;
    let mut zip = zip::ZipArchive::new(source).map_err(|_| InstallError::NoMod)?;
    if zip.len() > MOST_FILES {
        return Err(InstallError::Other("too many files".into()));
    }
    let mut names = Vec::new();
    let mut index = Vec::new();
    for i in 0..zip.len() {
        let f = zip.by_index(i).map_err(|e| e.to_string())?;
        if f.is_dir() || f.is_symlink() {
            continue;
        }
        // Some tools for Windows store "\\".
        let name = f.name().replace('\\', "/");
        let safe = !name.starts_with('/') && !name.contains(':') && !name.split('/').any(|p| p.is_empty() || p == "." || p == "..");
        if safe && !name.starts_with("__MACOSX/") {
            names.push(name);
            index.push(i);
        }
    }
    let roots = roots(&names);
    if roots.is_empty() {
        return Err(InstallError::NoMod);
    }
    let base = folder(data_root);
    let staging = base.join(".new");
    let at = |p: &Path, e: std::io::Error| format!("{}: {e}", p.display());
    // Only ever holds what an installation that was interrupted left.
    if staging.exists() {
        fs::remove_dir_all(&staging).map_err(|e| at(&staging, e))?;
    }
    let stem = Path::new(file_name).file_stem().map_or(String::new(), |s| s.to_string_lossy().into_owned());
    let mut unpack = || -> Result<Vec<String>, InstallError> {
        let mut made = Vec::new();
        let mut total = 0u64;
        for root in &roots {
            let own = root.trim_end_matches('/').rsplit('/').next().unwrap_or("");
            let mut name = tidy(if own.is_empty() { &stem } else { own });
            while made.iter().any(|m: &String| m.eq_ignore_ascii_case(&name)) {
                name.push('_');
            }
            let dir = staging.join(&name);
            fs::create_dir_all(&dir).map_err(|e| at(&dir, e))?;
            for (n, i) in names.iter().zip(&index).filter(|(n, _)| n.starts_with(root.as_str())) {
                let to = dir.join(&n[root.len()..]);
                if let Some(p) = to.parent() {
                    fs::create_dir_all(p).map_err(|e| at(p, e))?;
                }
                let f = zip.by_index(*i).map_err(|e| format!("{n}: {e}"))?;
                let mut out = fs::File::create(&to).map_err(|e| at(&to, e))?;
                total += std::io::copy(&mut f.take(MOST_BYTES - total + 1), &mut out).map_err(|e| at(&to, e))?;
                if total > MOST_BYTES {
                    return Err(InstallError::Other("too large".into()));
                }
            }
            let has_ini = names.iter().any(|n| n.strip_prefix(root.as_str()).is_some_and(|r| r.eq_ignore_ascii_case("mod.ini")));
            if !has_ini {
                fs::write(dir.join("mod.ini"), format!("Name={}\n", stem.replace(['\r', '\n'], " "))).map_err(|e| at(&dir, e))?;
            }
            made.push(name);
        }
        for name in &made {
            let to = base.join(name);
            if to.exists() {
                fs::remove_dir_all(&to).map_err(|e| at(&to, e))?;
            }
            fs::rename(staging.join(name), &to).map_err(|e| at(&to, e))?;
        }
        Ok(made)
    };
    let done = unpack();
    let _ = fs::remove_dir_all(&staging);
    let made = done?;
    // Installing is asking for it, and the newest counts most.
    let mut items = list(data_root);
    let is_new = |i: &Item| made.contains(&i.info.folder);
    items.iter_mut().filter(|i| is_new(i)).for_each(|i| i.on = true);
    items.sort_by_key(|i| (!is_new(i), !i.on));
    save(data_root, &items)?;
    Ok(made)
}

// ---------------------------------------------------------------- from the page

#[derive(Default)]
enum Job {
    #[default]
    None,
    Running,
    Done(Result<String, String>),
}

static JOB: Mutex<Job> = Mutex::new(Job::None);

pub fn installing() -> bool {
    JOB.lock().is_ok_and(|j| matches!(*j, Job::Running))
}

/// What an installation that has just ended has to say, once.
pub fn finished() -> Option<Result<String, String>> {
    let mut job = JOB.lock().ok()?;
    match std::mem::take(&mut *job) {
        Job::Done(r) => Some(r),
        other => {
            *job = other;
            None
        }
    }
}

pub fn start_install(source: PathBuf, data_root: PathBuf, logger: AppLogger) {
    match JOB.lock() {
        Ok(mut job) if !matches!(*job, Job::Running) => *job = Job::Running,
        _ => return,
    }
    std::thread::spawn(move || {
        let name = source.file_name().map_or(String::new(), |n| n.to_string_lossy().into_owned());
        let result = crate::platform::open_source(&source)
            .map_err(|e| InstallError::Other(e.to_string()))
            .and_then(|f| install(f, &name, &data_root));
        let result = match result {
            Ok(made) => {
                logger.info(LogCategory::Import, format!("mods installed: {}", made.join(", ")));
                Ok(crate::i18n::tf("mods.installed", &[("name", &made.join(", "))]))
            }
            Err(e) => {
                logger.warn(LogCategory::Import, format!("mod {name}: {e:?}"));
                Err(match e {
                    InstallError::Packed => crate::i18n::t("mods.packed"),
                    InstallError::NoMod => crate::i18n::t("mods.no_mod"),
                    InstallError::Other(err) => crate::i18n::tf("mods.error", &[("err", &err)]),
                })
            }
        };
        if let Ok(mut job) = JOB.lock() {
            *job = Job::Done(result);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Cursor, Write};

    fn zip_of(files: &[(&str, &[u8])]) -> Cursor<Vec<u8>> {
        let mut z = zip::ZipWriter::new(Cursor::new(Vec::new()));
        for (n, b) in files {
            z.start_file(*n, zip::write::SimpleFileOptions::default()).unwrap();
            z.write_all(b).unwrap();
        }
        z.finish().unwrap()
    }

    fn dir(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("s4-mods-{name}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    fn state(d: &Path) -> Vec<(String, bool)> {
        list(d).into_iter().map(|i| (i.info.name, i.on)).collect()
    }

    #[test]
    fn install_order_and_remove() {
        let d = dir("list");
        assert!(list(&d).is_empty() && active(&d).is_empty());
        let a = zip_of(&[("Pack/One/mod.ini", b"Name=First"), ("Pack/One/G_COM/A.AMB/x.DDS", b"1"), ("Pack/readme.txt", b"")]);
        assert_eq!(install(a, "a.zip", &d).unwrap(), ["One"]);
        // Without a mod.ini, and packed on Windows.
        let b = zip_of(&[("SOUND\\SND_FX\\a\\Intro.adx", b"2")]);
        assert_eq!(install(b, "My: songs.zip", &d).unwrap(), ["My_ songs"]);
        assert_eq!(state(&d), [("My: songs".into(), true), ("First".into(), true)]);
        assert!(folder(&d).join("One/G_COM/A.AMB/x.DDS").is_file());
        let mut l = list(&d);
        l.swap(0, 1);
        l[1].on = false;
        save(&d, &l).unwrap();
        assert_eq!(list(&d), l);
        assert_eq!(active(&d), [folder(&d).join("One")]);
        // The same one again replaces it.
        install(zip_of(&[("One/Mod.ini", b"Name=Second")]), "a.zip", &d).unwrap();
        assert!(!folder(&d).join("One/G_COM").exists());
        remove(&d, "One").unwrap();
        assert!(remove(&d, "../x").is_err());
        assert_eq!(state(&d), [("My: songs".into(), false)]);
        fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn what_is_not_a_mod_changes_nothing() {
        let d = dir("bad");
        assert!(matches!(install(Cursor::new(b"Rar!\x1a\x07\x01".to_vec()), "a.rar", &d), Err(InstallError::Packed)));
        assert!(matches!(install(Cursor::new(b"7z\xbc\xaf\x27\x1c".to_vec()), "a.7z", &d), Err(InstallError::Packed)));
        assert!(matches!(install(zip_of(&[("a/b.txt", b"")]), "a.zip", &d), Err(InstallError::NoMod)));
        assert!(matches!(install(zip_of(&[("../mod.ini", b""), ("/G_COM/x", b"")]), "a.zip", &d), Err(InstallError::NoMod)));
        assert!(!folder(&d).exists() || fs::read_dir(folder(&d)).unwrap().next().is_none());
        let twice = zip_of(&[("m/mod.ini", b"Name=Outer"), ("m/m/mod.ini", b"Name=Inner")]);
        assert_eq!(install(twice, "a.zip", &d).unwrap(), ["m"]);
        assert_eq!(state(&d), [("Outer".into(), true)]);
        fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn folders_from_another_launcher_are_on_until_turned_off() {
        let d = std::env::temp_dir().join(format!("s4-mods-accept-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        accept_new(&d);
        assert!(!folder(&d).exists());
        fs::create_dir_all(folder(&d).join("Red/G_COM/PLY")).unwrap();
        fs::create_dir_all(folder(&d).join("Not a mod/docs")).unwrap();
        accept_new(&d);
        let mut items = list(&d);
        assert_eq!((items.len(), items[0].on, items[0].info.name.as_str()), (1, true, "Red"));
        items[0].on = false;
        save(&d, &items).unwrap();
        fs::create_dir_all(folder(&d).join("Blue/SOUND")).unwrap();
        accept_new(&d);
        assert_eq!(active(&d), [folder(&d).join("Blue")]);
        fs::remove_dir_all(&d).unwrap();
    }
}
