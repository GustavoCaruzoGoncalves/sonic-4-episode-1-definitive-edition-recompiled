//! Puts a new version in place on the Switch's card.
//!
//! The ZIP of the release is unpacked in the launcher's own folder and every file is checked
//! against the `SHA256SUMS` inside it. Only then a list of the files is written, and each one
//! is renamed into place, the launcher last. The console reads a program whole before it runs,
//! so the running launcher can be renamed too.
//!
//! The card's file system has no rename over a file, and the power can go at any moment. The
//! list stays until all is done, and `resume` carries on from wherever it stopped: what is no
//! longer in the staging folder is already in place. Between its two renames the launcher is
//! `sonic4-launcher-previous.nro`, which the homebrew menu shows and which finishes the work.

use crate::updater::checksum::{hashes_equal, lookup_sums, parse_sha256sums, sha256_file};
use crate::updater::install::ApplyResult;
use sonic4_prep::util::{copy_blocks, in_blocks};
use std::fs::{self, File};
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use zip::ZipArchive;

pub const LAUNCHER: &str = "sonic4-launcher.nro";
const PREVIOUS: &str = "sonic4-launcher-previous.nro";
const GAME: &str = "sonic4-game.nro";
const SUMS: &str = "SHA256SUMS";
const LIST: &str = "install.list";
const MAX_FILES: usize = 128;
const MAX_BYTES: u64 = 512 * 1024 * 1024;

fn staging(updates: &Path) -> PathBuf {
    updates.join("staging")
}

/// The game for an edition other than the European: `sonic4-game-NPUB30127.nro`.
fn is_edition(name: &str) -> bool {
    crate::catalog::SUPPORTED_TITLES.iter().any(|s| name == format!("sonic4-game-{}.nro", s.title_id))
}

/// What a release may put in the application's folder. The player's files are in `game`, where
/// only the list of pipelines to prepare belongs to the release.
fn allowed(name: &str) -> bool {
    let plain = |s: &str| !s.is_empty() && !s.starts_with('.') && s.bytes().all(|b| b.is_ascii_alphanumeric() || b"._-+ ()".contains(&b));
    match name.split_once('/') {
        None => [LAUNCHER, GAME, SUMS].contains(&name) || is_edition(name),
        Some(("LICENSES", file)) => plain(file),
        Some(("game", file)) => file == "pipeline_seed.list",
        _ => false,
    }
}

fn bad(name: &str) -> String {
    crate::i18n::tf("archive.unexpected", &[("name", name)])
}
fn failed(e: impl std::fmt::Display) -> String {
    crate::i18n::tf("pipeline.error", &[("err", &e.to_string())])
}

/// Unpacks and checks the package. `root` is the application's folder as the console names it,
/// `/switch/Sonic4Recompiled`: the programs know their folder from the build, so a package for
/// another one would not find the player's files. Returns the files, the launcher last.
pub fn stage(package: &Path, updates: &Path, root: &str) -> Result<Vec<String>, String> {
    let result = unpack(package, updates, root);
    if result.is_err() {
        let _ = fs::remove_dir_all(staging(updates));
    }
    result
}

fn unpack(package: &Path, updates: &Path, root: &str) -> Result<Vec<String>, String> {
    let staging = staging(updates);
    if staging.exists() {
        fs::remove_dir_all(&staging).map_err(failed)?;
    }
    fs::create_dir_all(&staging).map_err(failed)?;
    let file = File::open(package).map_err(|e| crate::i18n::tf("archive.open_fail", &[("err", &e.to_string())]))?;
    let mut archive = ZipArchive::new(in_blocks(file)).map_err(|_| crate::i18n::t("archive.invalid"))?;
    if archive.len() > MAX_FILES {
        return Err(crate::i18n::t("archive.too_many"));
    }
    let folder = format!("{}/", root.trim_matches('/'));
    let (mut files, mut total) = (Vec::<String>::new(), 0u64);
    for i in 0..archive.len() {
        let mut entry = archive.by_index(i).map_err(|_| crate::i18n::t("archive.invalid"))?;
        let full = entry.name().to_string();
        // Beside the folder there is only a README for who copies the files by hand.
        if full.ends_with('/') || !full.contains('/') {
            continue;
        }
        let Some(name) = full.strip_prefix(&folder) else {
            return Err(crate::i18n::tf("updates.switch", &[("folder", root)]));
        };
        if entry.encrypted() || entry.is_symlink() || !allowed(name) {
            return Err(bad(&full));
        }
        if files.iter().any(|f| f.eq_ignore_ascii_case(name)) {
            return Err(crate::i18n::tf("archive.duplicate", &[("name", name)]));
        }
        let to = staging.join(name);
        if let Some(parent) = to.parent() {
            fs::create_dir_all(parent).map_err(failed)?;
        }
        let mut out = File::create(&to).map_err(failed)?;
        // The size in the ZIP's directory is a claim: count what really comes out.
        total += copy_blocks(&mut (&mut entry).take(MAX_BYTES - total + 1), &mut out).map_err(failed)?;
        if total > MAX_BYTES {
            return Err(crate::i18n::t("archive.too_big"));
        }
        out.sync_all().map_err(failed)?;
        files.push(name.to_string());
    }
    for (needed, text) in [(LAUNCHER, "archive.missing_launcher"), (GAME, "archive.missing_runtime"), (SUMS, "archive.invalid")] {
        if !files.iter().any(|f| f == needed) {
            return Err(crate::i18n::t(text));
        }
    }
    let sums = fs::read_to_string(staging.join(SUMS)).map_err(failed)?;
    let sums = parse_sha256sums(&sums);
    for name in files.iter().filter(|f| *f != SUMS) {
        let told = lookup_sums(&sums, name).or_else(|| lookup_sums(&sums, &format!("./{name}")));
        let found = sha256_file(&staging.join(name)).map_err(failed)?;
        if !told.is_some_and(|told| hashes_equal(told, found)) {
            return Err(crate::i18n::tf("updates.zip_read", &[("err", name)]));
        }
    }
    for name in files.iter().filter(|f| f.ends_with(".nro")) {
        let mut start = [0u8; 20];
        File::open(staging.join(name)).and_then(|mut f| f.read_exact(&mut start)).map_err(failed)?;
        if &start[16..] != b"NRO0" {
            return Err(bad(name));
        }
    }
    files.sort_by_key(|f| (f == LAUNCHER, f == GAME, f == SUMS));
    Ok(files)
}

/// From here on the update happens, now or at the next start.
pub fn commit(updates: &Path, files: &[String]) -> Result<(), String> {
    let write = || {
        let new = updates.join("install.list.new");
        let mut f = File::create(&new)?;
        writeln!(f, "{}\nend", files.join("\n"))?;
        f.sync_all()?;
        drop(f); // the console refuses to rename a file that is open
        fs::rename(new, updates.join(LIST))
    };
    write().map_err(failed)
}

/// Finishes an installation that was committed. None: there was none.
pub fn resume(updates: &Path, install: &Path) -> Option<ApplyResult> {
    let list = updates.join(LIST);
    let text = fs::read_to_string(&list).ok()?;
    let mut files: Vec<&str> = text.lines().collect();
    // A list without its end was cut: nothing had been touched yet.
    let whole = files.pop() == Some("end") && files.iter().all(|f| allowed(f));
    let done = if whole { files.iter().try_for_each(|name| place(&staging(updates).join(name), &install.join(name))) } else { Ok(()) };
    if let Err(e) = done {
        return Some(ApplyResult { ok: false, rolled_back: false, message: e.to_string() });
    }
    let _ = fs::remove_file(&list);
    let _ = fs::remove_dir_all(staging(updates));
    let _ = fs::remove_file(install.join(PREVIOUS));
    whole.then(|| ApplyResult { ok: true, rolled_back: false, message: String::new() })
}

fn place(from: &Path, to: &Path) -> io::Result<()> {
    if !from.is_file() {
        // Put in place before the interruption.
        return if to.is_file() { Ok(()) } else { Err(io::Error::new(io::ErrorKind::NotFound, to.display().to_string())) };
    }
    if let Some(parent) = to.parent() {
        fs::create_dir_all(parent)?;
    }
    if to.is_file() {
        if to.file_name().is_some_and(|n| n == LAUNCHER) {
            let previous = to.with_file_name(PREVIOUS);
            if previous.exists() {
                fs::remove_file(&previous)?;
            }
            fs::rename(to, previous)?;
        } else {
            fs::remove_file(to)?;
        }
    }
    fs::rename(from, to)
}

#[cfg(test)]
mod tests {
    use super::*;
    use sha2::{Digest, Sha256};
    use std::sync::atomic::{AtomicU32, Ordering};
    use zip::write::SimpleFileOptions;

    const ROOT: &str = "/switch/Sonic4Recompiled";

    struct Card(PathBuf);
    impl Card {
        /// A card with version 1 and a player's files.
        fn new() -> Self {
            static N: AtomicU32 = AtomicU32::new(0);
            let at = std::env::temp_dir().join(format!("sonic4-card-{}-{}", std::process::id(), N.fetch_add(1, Ordering::Relaxed)));
            let card = Self(at);
            for (name, text) in [(LAUNCHER, "old launcher"), (GAME, "old game"), (SUMS, "old"), ("LICENSES/A.txt", "old"), ("game/save.bin", "mine"), ("game/pipeline_seed.list", "old"), ("mine.pkg", "mine")] {
                let to = card.0.join(name);
                fs::create_dir_all(to.parent().unwrap()).unwrap();
                fs::write(to, text).unwrap();
            }
            fs::create_dir_all(card.updates()).unwrap();
            card
        }
        fn updates(&self) -> PathBuf {
            self.0.join("game/Launcher/Updates")
        }
        fn read(&self, name: &str) -> Option<String> {
            fs::read_to_string(self.0.join(name)).ok()
        }
        fn package(&self, change: impl Fn(&mut Vec<(String, Vec<u8>)>)) -> PathBuf {
            let nro = |s: &str| [b"0123456789abcdefNRO0".as_slice(), s.as_bytes()].concat();
            let mut files: Vec<(String, Vec<u8>)> = vec![
                (LAUNCHER.into(), nro("new launcher")),
                (GAME.into(), nro("new game")),
                ("LICENSES/A.txt".into(), b"new".to_vec()),
                ("LICENSES/B.txt".into(), b"new".to_vec()),
                ("game/pipeline_seed.list".into(), b"new".to_vec()),
            ];
            let sums: String = files.iter().map(|(n, d)| format!("{}  ./{n}\n", hex::encode(Sha256::digest(d)))).collect();
            files.push((SUMS.into(), sums.into_bytes()));
            files.iter_mut().for_each(|f| f.0 = format!("switch/Sonic4Recompiled/{}", f.0));
            files.push(("README.txt".into(), b"by hand".to_vec()));
            change(&mut files);
            let to = self.updates().join("new.zip");
            let mut zip = zip::ZipWriter::new(File::create(&to).unwrap());
            for (name, data) in files {
                zip.start_file(name, SimpleFileOptions::default()).unwrap();
                zip.write_all(&data).unwrap();
            }
            zip.finish().unwrap();
            to
        }
        fn check_new(&self) {
            assert!(self.read(LAUNCHER).unwrap().ends_with("new launcher"));
            assert!(self.read(GAME).unwrap().ends_with("new game"));
            for name in ["LICENSES/A.txt", "LICENSES/B.txt", "game/pipeline_seed.list"] {
                assert_eq!(self.read(name).as_deref(), Some("new"), "{name}");
            }
            self.check_mine();
            assert!(!self.0.join(PREVIOUS).exists() && !staging(&self.updates()).exists() && !self.updates().join(LIST).exists());
        }
        fn check_mine(&self) {
            assert_eq!((self.read("game/save.bin").as_deref(), self.read("mine.pkg").as_deref()), (Some("mine"), Some("mine")));
        }
        fn check_old(&self) {
            assert_eq!((self.read(LAUNCHER).as_deref(), self.read(GAME).as_deref()), (Some("old launcher"), Some("old game")));
            self.check_mine();
        }
    }
    impl Drop for Card {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    #[test]
    fn installs_and_keeps_what_is_the_players() {
        let card = Card::new();
        let files = stage(&card.package(|_| {}), &card.updates(), ROOT).unwrap();
        assert_eq!(files.last().unwrap(), LAUNCHER);
        card.check_old();
        assert!(resume(&card.updates(), &card.0).is_none(), "nothing happens before the commit");
        commit(&card.updates(), &files).unwrap();
        assert!(resume(&card.updates(), &card.0).unwrap().ok);
        card.check_new();
        assert!(resume(&card.updates(), &card.0).is_none());
    }

    /// The power goes after every single step of the installation; the next start finishes it.
    #[test]
    fn an_interruption_anywhere_is_finished_at_the_next_start() {
        for stop in 0..12 {
            for between in [false, true] {
                let card = Card::new();
                let files = stage(&card.package(|_| {}), &card.updates(), ROOT).unwrap();
                commit(&card.updates(), &files).unwrap();
                for (i, name) in files.iter().enumerate() {
                    let (from, to) = (staging(&card.updates()).join(name), card.0.join(name));
                    if i < stop {
                        place(&from, &to).unwrap();
                    } else if i == stop && between {
                        // The old file is gone and the new one is not there yet.
                        if name == LAUNCHER {
                            fs::rename(&to, to.with_file_name(PREVIOUS)).unwrap();
                        } else {
                            let _ = fs::remove_file(&to);
                        }
                        assert!(card.0.join(LAUNCHER).exists() || card.0.join(PREVIOUS).exists(), "a launcher to start");
                    }
                }
                assert!(resume(&card.updates(), &card.0).unwrap().ok, "step {stop}");
                card.check_new();
            }
        }
    }

    #[test]
    fn a_list_that_was_cut_changes_nothing() {
        let card = Card::new();
        stage(&card.package(|_| {}), &card.updates(), ROOT).unwrap();
        fs::write(card.updates().join(LIST), "LICENSES/A.txt\nsonic4-ga").unwrap();
        assert!(resume(&card.updates(), &card.0).is_none());
        card.check_old();
    }

    #[test]
    fn refuses_what_is_not_this_release() {
        type Change = fn(&mut Vec<(String, Vec<u8>)>);
        let cases: [(&str, Change); 9] = [
            ("another folder", |f| f.iter_mut().for_each(|f| f.0 = f.0.replace("Sonic4Recompiled", "Other"))),
            ("a player's file", |f| f.push(("switch/Sonic4Recompiled/game/save.bin".into(), vec![1]))),
            ("a way out", |f| f.push(("switch/Sonic4Recompiled/LICENSES/../../x.nro".into(), vec![1]))),
            ("another program", |f| f.push(("switch/Sonic4Recompiled/other.nro".into(), vec![1]))),
            ("a changed file", |f| f[1].1.push(0)),
            ("a file without a sum", |f| f.push(("switch/Sonic4Recompiled/LICENSES/C.txt".into(), vec![1]))),
            ("no launcher", |f| drop(f.remove(0))),
            ("no sums", |f| drop(f.remove(5))),
            ("nothing", |f| f.clear()),
        ];
        for (what, change) in cases {
            let card = Card::new();
            assert!(stage(&card.package(change), &card.updates(), ROOT).is_err(), "{what}");
            assert!(!staging(&card.updates()).exists(), "{what}: left behind");
            card.check_old();
        }
    }

    /// The package that is published: SONIC4_SWITCH_ZIP=<file> cargo test published
    #[test]
    fn the_published_package_is_accepted() {
        let Some(zip) = std::env::var_os("SONIC4_SWITCH_ZIP") else { return };
        let card = Card::new();
        let files = stage(Path::new(&zip), &card.updates(), ROOT).unwrap();
        commit(&card.updates(), &files).unwrap();
        assert!(resume(&card.updates(), &card.0).unwrap().ok);
        assert!(files.len() > 5 && fs::metadata(card.0.join(LAUNCHER)).unwrap().len() > 10 << 20);
        card.check_mine();
    }
}
