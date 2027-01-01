//! Mods of the PC version: installing them from a ZIP, RAR or 7-Zip file, the list, which are on and in
//! what order. What they change is in `sonic4_l10n::mods`. See docs/MODS.md.
//!
//! `Mods/<folder>/mod.ini` and `Mods/mods.ini` are those of the PC mod loader, so its
//! folders can be copied as they are.

use crate::updater::github::{GITHUB_OWNER, GITHUB_REPO};
use crate::logging::{AppLogger, LogCategory};
use crate::mod_archive::Archive;
use sonic4_l10n::mods::{self, Mod, Report};
use sonic4_l10n::sdk;
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::io::{Read, Seek};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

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

/// The options of the mods, with what the player chose. A value that is the default is not
/// written, so a new version of the mod can change it.
pub fn choose(data_root: &Path, name: &str, option: &sdk::Choice, value: &str) -> Result<(), String> {
    let dir = folder(data_root);
    let mut all = sdk::choices(&dir);
    let mine = all.entry(name.into()).or_default();
    if option.valid(value) == option.default {
        mine.remove(&option.key);
    } else {
        mine.insert(option.key.clone(), option.valid(value));
    }
    all.retain(|_, m| !m.is_empty());
    sdk::save_choices(&dir, &all).map_err(|e| format!("{}: {e}", dir.display()))
}

/// A new mod with an example, off until it is turned on. Gives its folder.
pub fn create(data_root: &Path) -> Result<PathBuf, String> {
    let dir = folder(data_root);
    let name = (1..).map(|n| if n == 1 { "My mod".to_string() } else { format!("My mod {n}") }).find(|n| !dir.join(n).exists());
    let name = name.unwrap_or_default();
    sdk::create(&dir.join(&name), &name, "")?;
    // Not one that another launcher has put here.
    let seen = dir.join("mods.seen");
    let _ = fs::write(&seen, fs::read_to_string(&seen).unwrap_or_default() + &name + "\n");
    Ok(dir.join(name))
}

/// The page that teaches how to make a mod, in the player's language when there is one.
pub fn guide() -> String {
    let lang = if crate::i18n::current_language().starts_with("pt") { ".pt-BR" } else { "" };
    format!("https://github.com/{GITHUB_OWNER}/{GITHUB_REPO}/blob/main/docs/MAKE_A_MOD{lang}.md")
}

/// Packs a mod as a ZIP to give to others, in `Mods packed` beside the folder of the mods.
pub fn pack(data_root: &Path, name: &str) -> Result<PathBuf, String> {
    let item = list(data_root).into_iter().find(|i| i.info.folder == name).ok_or("no such mod")?;
    let to_dir = data_root.join("Mods packed");
    fs::create_dir_all(&to_dir).map_err(|e| format!("{}: {e}", to_dir.display()))?;
    let to = to_dir.join(format!("{}.zip", item.info.folder));
    sdk::pack(&folder(data_root).join(&item.info.folder), &to)?;
    Ok(to)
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

/// Where the mods are in an archive: the folders with a mod.ini, or else the one that has the
/// folders of the game.
fn roots(names: &[String]) -> BTreeSet<String> {
    let of = |n: &str| n.rfind('/').map_or(String::new(), |i| n[..=i].to_string());
    let with_ini: BTreeSet<String> =
        names.iter().filter(|n| n.rsplit('/').next().is_some_and(|f| f.eq_ignore_ascii_case("mod.ini"))).map(|n| of(n)).collect();
    if !with_ini.is_empty() {
        // One inside another is a copy that was packed by mistake: the outer one counts.
        return with_ini.iter().filter(|r| !with_ini.iter().any(|o| o != *r && r.starts_with(o.as_str()))).cloned().collect();
    }
    let folders: BTreeSet<String> = names
        .iter()
        .filter_map(|n| {
            let parts: Vec<&str> = n.split('/').collect();
            let at = parts[..parts.len() - 1].iter().position(|p| is_game_folder(p))?;
            Some(parts[..at].iter().map(|p| format!("{p}/")).collect())
        })
        .collect();
    if !folders.is_empty() {
        return folders;
    }
    // Textures for the WiiWare version, in as many folders as whoever made them liked.
    let textures: Vec<String> = names.iter().filter(|n| sonic4_l10n::wii::is_texture(n)).map(|n| of(n)).collect();
    if let Some(first) = textures.first() {
        let common = |a: &str, b: &str| a.split_inclusive('/').zip(b.split_inclusive('/')).take_while(|(x, y)| x == y).map(|(x, _)| x).collect::<String>();
        return [textures.iter().fold(first.clone(), |a, b| common(&a, b))].into();
    }
    // Only a patch for the program of the PC version: what is known of those works.
    names.iter().filter(|n| [".ips", ".jvd"].iter().any(|x| n.to_ascii_lowercase().ends_with(x))).map(|n| of(n)).collect()
}

/// Unpacks the mods of a ZIP, RAR or 7-Zip file and gives their folders. One of the same
/// name is replaced.
pub fn install(source: impl Read + Seek, file_name: &str, data_root: &Path) -> Result<Vec<String>, InstallError> {
    let base = folder(data_root);
    let staging = base.join(".new");
    let clear = || match staging.exists() {
        // Only ever holds what an installation that was interrupted left.
        true => fs::remove_dir_all(&staging).map_err(|e| format!("{}: {e}", staging.display())),
        false => Ok(()),
    };
    clear()?;
    let made = unpack(source, file_name, &staging, true).and_then(|made| {
        for name in &made {
            let to = base.join(name);
            let at = |e: std::io::Error| format!("{}: {e}", to.display());
            if to.exists() {
                fs::remove_dir_all(&to).map_err(at)?;
            }
            fs::rename(staging.join(name), &to).map_err(at)?;
        }
        Ok(made)
    });
    let _ = clear();
    let made = made?;
    // Installing is asking for it, and the newest counts most.
    let mut items = list(data_root);
    let is_new = |i: &Item| made.contains(&i.info.folder);
    items.iter_mut().filter(|i| is_new(i)).for_each(|i| i.on = true);
    items.sort_by_key(|i| (!is_new(i), !i.on));
    save(data_root, &items)?;
    Ok(made)
}

/// The mods of an archive as folders of `staging`. With `inner`, those of the archives in it
/// when it has none itself.
fn unpack(source: impl Read + Seek, file_name: &str, staging: &Path, inner: bool) -> Result<Vec<String>, InstallError> {
    let mut archive = Archive::open(source)?.ok_or(InstallError::NoMod)?;
    let files = archive.files()?;
    let names: Vec<String> = files.iter().map(|(_, n)| n.clone()).collect();
    let roots = roots(&names);
    let stem = Path::new(file_name).file_stem().map_or(String::new(), |s| s.to_string_lossy().into_owned());
    let mut made: Vec<String> = Vec::new();
    if roots.is_empty() {
        let packed = |n: &str| [".zip", ".rar", ".7z"].iter().any(|e| n.to_ascii_lowercase().ends_with(e));
        let to: BTreeMap<usize, PathBuf> =
            files.iter().filter(|(_, n)| inner && packed(n)).map(|(i, _)| (*i, staging.join(format!(".{i}")))).collect();
        archive.unpack(&to)?;
        for (i, path) in &to {
            let name = files.iter().find(|(j, _)| j == i).map_or("", |(_, n)| n.rsplit('/').next().unwrap_or(n));
            let part = staging.join(format!(".{i}.d"));
            let f = fs::File::open(path).map_err(|e| format!("{name}: {e}"))?;
            let name = if name.split('.').next().is_some_and(is_wii_id) { file_name } else { name };
            match unpack(sonic4_prep::util::in_blocks(f), name, &part, false) {
                Ok(new) => {
                    for own in new {
                        let name = free_name(own.clone(), &made);
                        fs::rename(part.join(own), staging.join(&name)).map_err(|e| format!("{name}: {e}"))?;
                        made.push(name);
                    }
                }
                Err(InstallError::NoMod) => {}
                Err(e) => return Err(e),
            }
        }
        return if made.is_empty() { Err(InstallError::NoMod) } else { Ok(made) };
    }
    let mut to = BTreeMap::new();
    for root in &roots {
        // The emulator's name for the WiiWare version says nothing.
        let own = root.split('/').rfind(|p| !p.is_empty() && !is_wii_id(p)).unwrap_or("");
        let name = free_name(tidy(if own.is_empty() { &stem } else { own }), &made);
        let dir = staging.join(&name);
        fs::create_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))?;
        let mut has_ini = false;
        for (i, n) in &files {
            if let Some(rest) = n.strip_prefix(root.as_str()) {
                has_ini |= rest.eq_ignore_ascii_case("mod.ini");
                to.insert(*i, dir.join(rest));
            }
        }
        if !has_ini {
            fs::write(dir.join("mod.ini"), format!("Name={}\n", stem.replace(['\r', '\n'], " ")))
                .map_err(|e| format!("{}: {e}", dir.display()))?;
        }
        made.push(name);
    }
    archive.unpack(&to)?;
    Ok(made)
}

fn is_wii_id(name: &str) -> bool {
    name.len() <= 6 && name.get(..3).is_some_and(|n| n.eq_ignore_ascii_case("WSN"))
}

fn free_name(mut name: String, taken: &[String]) -> String {
    while taken.iter().any(|m| m.eq_ignore_ascii_case(&name)) {
        name.push('_');
    }
    name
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

fn begin() -> bool {
    match JOB.lock() {
        Ok(mut job) if !matches!(*job, Job::Running) => {
            *job = Job::Running;
            true
        }
        _ => false,
    }
}

/// Packs or checks a mod; what it says comes from `finished`.
pub fn start_task(work: impl FnOnce() -> Result<String, String> + Send + 'static) {
    if begin() {
        std::thread::spawn(move || {
            let result = work();
            if let Ok(mut job) = JOB.lock() {
                *job = Job::Done(result);
            }
        });
    }
}

pub fn start_install(source: PathBuf, data_root: PathBuf, logger: AppLogger) {
    if !begin() {
        return;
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
    fn making_a_mod_and_its_options() {
        let d = dir("make");
        let made = create(&d).unwrap();
        assert_eq!((made.file_name().unwrap().to_str().unwrap(), state(&d)), ("My mod", vec![("My mod".into(), false)]));
        accept_new(&d);
        assert_eq!(state(&d), [("My mod".into(), false)]);
        assert!(create(&d).unwrap().ends_with("My mod 2"));
        let rings = sdk::Sdk::read(&made).options.remove(0);
        choose(&d, "My mod", &rings, "50").unwrap();
        assert_eq!(sdk::choices(&folder(&d))["My mod"]["rings"], "50");
        choose(&d, "My mod", &rings, &rings.default).unwrap();
        assert!(sdk::choices(&folder(&d)).is_empty());
        fs::create_dir_all(made.join("G_COM/A.AMB")).unwrap();
        fs::write(made.join("G_COM/A.AMB/x.DDS"), b"1").unwrap();
        let zip = pack(&d, "My mod").unwrap();
        remove(&d, "My mod").unwrap();
        assert_eq!(install(fs::File::open(zip).unwrap(), "My mod.zip", &d).unwrap(), ["My mod"]);
        assert!(made.join("G_COM/A.AMB/x.DDS").is_file() && made.join("script.lua").is_file());
        // A patch of the PC version on its own.
        assert_eq!(install(zip_of(&[("begone/x.ips", b"PATCHEOF"), ("begone/readme.txt", b"")]), "No homing.zip", &d).unwrap(), ["begone"]);
        fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn what_is_not_a_mod_changes_nothing() {
        let d = dir("bad");
        // Cut short.
        assert!(matches!(install(Cursor::new(b"Rar!\x1a\x07\x01".to_vec()), "a.rar", &d), Err(InstallError::Other(_))));
        assert!(matches!(install(Cursor::new(b"7z\xbc\xaf\x27\x1c".to_vec()), "a.7z", &d), Err(InstallError::Other(_))));
        assert!(matches!(install(zip_of(&[("a/b.txt", b"")]), "a.zip", &d), Err(InstallError::NoMod)));
        assert!(matches!(install(zip_of(&[("../mod.ini", b""), ("/G_COM/x", b"")]), "a.zip", &d), Err(InstallError::NoMod)));
        assert!(!folder(&d).exists() || fs::read_dir(folder(&d)).unwrap().next().is_none());
        let twice = zip_of(&[("m/mod.ini", b"Name=Outer"), ("m/m/mod.ini", b"Name=Inner")]);
        assert_eq!(install(twice, "a.zip", &d).unwrap(), ["m"]);
        assert_eq!(state(&d), [("Outer".into(), true)]);
        // Archives in an archive.
        let one = zip_of(&[("Red/mod.ini", b"Name=Red")]).into_inner();
        let two = zip_of(&[("SOUND/a.adx", b"")]).into_inner();
        let both = zip_of(&[("a/one.zip", &one), ("a/two.ZIP", &two), ("a/readme.txt", b"")]);
        assert_eq!(install(both, "pack.zip", &d).unwrap(), ["Red", "two"]);
        assert!(!folder(&d).join(".new").exists());
        fs::remove_dir_all(&d).unwrap();
    }

    /// `S4_MODS=<folder>`: installs every archive under it, as downloaded.
    #[test]
    #[ignore = "needs downloaded mods"]
    fn archives_of_a_folder() {
        let from = std::env::var("S4_MODS").unwrap();
        let d = dir("real");
        for e in fs::read_dir(from).unwrap().flatten().flat_map(|e| fs::read_dir(e.path()).into_iter().flatten().flatten()) {
            let name = e.file_name().to_string_lossy().into_owned();
            if [".zip", ".rar", ".7z"].iter().any(|x| name.ends_with(x)) {
                let t = std::time::Instant::now();
                let r = install(fs::File::open(e.path()).unwrap(), &name, &d);
                println!("{} {name}: {r:?} {:.1}s", e.path().parent().unwrap().file_name().unwrap().to_string_lossy(), t.elapsed().as_secs_f32());
            }
        }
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
