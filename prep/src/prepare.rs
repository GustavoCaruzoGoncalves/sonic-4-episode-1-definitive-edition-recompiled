//! End-to-end preparation: PKG + RAP + platform crypto material -> runnable game layout.
//!
//! The EBOOT is decrypted and checked against the expected hash before the
//! large data files are extracted, so a wrong license fails in seconds.

use crate::catalog::{self, TitleSpec};
use crate::error::{ErrorKind, PrepError, PrepResult};
use crate::keys::{KeyStore, PKG_AES_KEY};
use crate::{edat, pkg, rap, selfdec};
use serde::{Deserialize, Serialize};
use std::fs::{self, File};
use std::io::{Read, Seek, SeekFrom};
use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicBool;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Stage {
    Validating,
    DecryptingEboot,
    Extracting,
    Installing,
    Done,
}

impl Stage {
    pub fn code(self) -> &'static str {
        match self {
            Stage::Validating => "validating",
            Stage::DecryptingEboot => "decrypting",
            Stage::Extracting => "extracting",
            Stage::Installing => "installing",
            Stage::Done => "done",
        }
    }
}

/// How the shared `data.cpk` is exposed both under the disc tree and under `dev_hdd0`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CpkPlacement {
    /// Keep it in `PS3_GAME/USRDIR` and hard-link (or copy) it into `dev_hdd0`.
    HardLinkOrCopy,
    /// Move it into `dev_hdd0` and leave a symbolic link in `PS3_GAME/USRDIR` (Android).
    MoveAndSymlink,
}

#[derive(Debug, Clone)]
pub struct OutputLayout {
    pub ps3_game_dir: PathBuf,
    pub elf_path: PathBuf,
    pub hdd0_dir: PathBuf,
    pub cpk: CpkPlacement,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PreparedGame {
    pub title_id: String,
    pub content_id: String,
    pub title: String,
    pub app_version: String,
    pub elf_sha256: String,
    pub self_key_revision: u16,
    pub prep_version: String,
}

pub struct Inspected {
    pub contents: pkg::PkgContents,
    pub spec: &'static TitleSpec,
    pub title: String,
    pub app_version: String,
}

fn find_entry<'a>(c: &'a pkg::PkgContents, name: &str) -> Option<&'a pkg::PkgEntry> {
    c.entries.iter().find(|e| e.name.eq_ignore_ascii_case(name))
}

/// One small file of the package, decrypted.
fn read_entry(f: &mut File, contents: &pkg::PkgContents, entry: &pkg::PkgEntry, key: &[u8; 16]) -> PrepResult<Vec<u8>> {
    use aes::cipher::{KeyIvInit, StreamCipher, StreamCipherSeek};
    let mut data = vec![0u8; entry.data_size as usize];
    f.seek(SeekFrom::Start(contents.header.data_offset + entry.data_offset)).map_err(|e| PrepError::io("PKG", e))?;
    f.read_exact(&mut data).map_err(|e| PrepError::io(format!("read {}", entry.name), e))?;
    let mut c = ctr::Ctr128BE::<aes::Aes128>::new(key.into(), (&contents.header.iv).into());
    c.seek(entry.data_offset);
    c.apply_keystream(&mut data);
    Ok(data)
}

/// Header + entry table + support/required-file checks. Needs `PKG_AES_KEY` for full validation.
pub fn inspect_pkg(pkg_path: &Path, keys: Option<&KeyStore>) -> PrepResult<Inspected> {
    inspect_pkg_file(&mut open_pkg(pkg_path)?, keys)
}

fn open_pkg(pkg_path: &Path) -> PrepResult<File> {
    File::open(pkg_path).map_err(|e| PrepError::io("open PKG", e))
}

/// Same as [`inspect_pkg`] on an already open package (e.g. an Android SAF descriptor,
/// which cannot be reopened by path without storage permissions).
pub fn inspect_pkg_file(f: &mut File, keys: Option<&KeyStore>) -> PrepResult<Inspected> {
    let header = pkg::read_header(f)?;
    let spec = catalog::find_by_content_id(&header.content_id).ok_or_else(|| {
        PrepError::new(
            ErrorKind::UnsupportedGame,
            format!(
                "unsupported package {} ({}). Supported: Sonic the Hedgehog 4: Episode I, {}",
                header.content_id,
                catalog::title_id_from_content_id(&header.content_id),
                catalog::SUPPORTED.iter().map(|t| t.title_id).collect::<Vec<_>>().join(", ")
            ),
        )
    })?;
    if let Some(keys) = keys {
        let key = keys.require16(PKG_AES_KEY)?;
        let contents = pkg::read_contents(f, &key)?;
        let missing: Vec<&str> =
            spec.required_files.iter().copied().filter(|r| find_entry(&contents, r).is_none()).collect();
        if !missing.is_empty() {
            return Err(PrepError::new(ErrorKind::MissingFiles, format!("the package is missing {}", missing.join(", "))));
        }
        if let Some(tid) = &contents.sfo_title_id {
            if !tid.eq_ignore_ascii_case(spec.title_id) {
                return Err(PrepError::new(ErrorKind::UnsupportedGame, format!("PARAM.SFO title ID is {tid}")));
            }
        }
        let title = contents.title.clone().unwrap_or_else(|| spec.display_title.to_string());
        let app_version = contents.app_version.clone().unwrap_or_else(|| "01.00".to_string());
        Ok(Inspected { contents, spec, title, app_version })
    } else {
        // Without keys, only validate header
        let title = spec.display_title.to_string();
        let app_version = "01.00".to_string();
        // We can't read contents without PKG_AES_KEY
        let contents = pkg::PkgContents {
            header: header.clone(),
            entries: Vec::new(),
            sfo_title_id: None,
            title: Some(title.clone()),
            app_version: Some(app_version.clone()),
        };
        Ok(Inspected { contents, spec, title, app_version })
    }
}

/// Decrypts `USRDIR/EBOOT.BIN` straight from the package and checks it against the catalog hash.
pub fn decrypt_eboot(pkg_path: &Path, insp: &Inspected, rap_bytes: Option<&[u8; 16]>, keys: &KeyStore) -> PrepResult<selfdec::DecryptedElf> {
    decrypt_eboot_file(&mut open_pkg(pkg_path)?, insp, rap_bytes, keys)
}

pub fn decrypt_eboot_file(
    f: &mut File,
    insp: &Inspected,
    rap_bytes: Option<&[u8; 16]>,
    keys: &KeyStore,
) -> PrepResult<selfdec::DecryptedElf> {
    let key = keys.require16(PKG_AES_KEY)?;
    let entry = find_entry(&insp.contents, "USRDIR/EBOOT.BIN")
        .ok_or_else(|| PrepError::new(ErrorKind::MissingFiles, "the package has no USRDIR/EBOOT.BIN"))?;
    if entry.data_size > 256 * 1024 * 1024 {
        return Err(PrepError::new(ErrorKind::InvalidSelf, "EBOOT.BIN is unexpectedly large"));
    }
    let eboot = read_entry(f, &insp.contents, entry, &key)?;

    let info = selfdec::inspect(&eboot)?;
    if let Some(npd) = &info.npdrm {
        if !npd.content_id.eq_ignore_ascii_case(insp.spec.content_id) {
            return Err(PrepError::new(
                ErrorKind::UnsupportedGame,
                format!("EBOOT content ID {} does not match {}", npd.content_id, insp.spec.content_id),
            ));
        }
    }
    let missing = keys.missing_entries(Some(info.key_revision));
    if !missing.is_empty() {
        return Err(PrepError::new(ErrorKind::MissingKeys, format!("the platform crypto material is missing: {}", missing.join(", "))));
    }
    let klic = rap_bytes.map(|rap| rap::rap_to_klicensee(rap, keys)).transpose()?;
    let elf = selfdec::decrypt(&eboot, klic.as_ref(), keys)?;
    selfdec::validate_ppc64_elf(&elf.bytes)?;
    if !elf.sha256.eq_ignore_ascii_case(insp.spec.expected_elf_sha256) {
        return Err(PrepError::new(
            ErrorKind::HashMismatch,
            format!(
                "the decrypted EBOOT (SHA-256 {}) is not the {} build the runtime was recompiled from",
                elf.sha256, insp.spec.title_id
            ),
        ));
    }
    Ok(elf)
}

/// Decrypts EBOOT when keys are provided (for import pipeline)
pub fn decrypt_eboot_with_keys(
    pkg_path: &Path,
    insp: &Inspected,
    rap_bytes: Option<&[u8; 16]>,
    keys: Option<&KeyStore>,
) -> PrepResult<selfdec::DecryptedElf> {
    let keys = keys.ok_or_else(|| PrepError::new(ErrorKind::MissingKeys, "platform crypto material required for EBOOT decryption"))?;
    decrypt_eboot_file(&mut open_pkg(pkg_path)?, insp, rap_bytes, keys)
}

fn link_or_copy(src: &Path, dst: &Path) -> PrepResult<()> {
    if dst.exists() {
        fs::remove_file(dst).map_err(|e| PrepError::io(format!("replace {}", dst.display()), e))?;
    }
    if fs::hard_link(src, dst).is_err() {
        fs::copy(src, dst).map_err(|e| PrepError::io(format!("copy {}", dst.display()), e))?;
    }
    Ok(())
}

/// The Switch's SD card has no links; its runtime reads the copy in `dev_hdd0`.
#[cfg(switch)]
fn symlink(_target: &Path, _link: &Path) -> std::io::Result<()> {
    Ok(())
}

#[cfg(all(unix, not(switch)))]
fn symlink(target: &Path, link: &Path) -> std::io::Result<()> {
    std::os::unix::fs::symlink(target, link)
}

#[cfg(not(unix))]
fn symlink(target: &Path, link: &Path) -> std::io::Result<()> {
    fs::copy(target, link).map(|_| ())
}

/// Full preparation into `layout`. `rap_bytes` is the licence of the game itself; a trial
/// edition takes none, and [`install_unlock`] turns it into the full game. `progress(stage, fraction 0..1, detail)`.
pub fn prepare<F>(
    pkg_path: &Path,
    rap_bytes: Option<&[u8; 16]>,
    rap_file_name: &str,
    keys: &KeyStore,
    layout: &OutputLayout,
    cancel: &AtomicBool,
    progress: F,
) -> PrepResult<PreparedGame>
where
    F: FnMut(Stage, f32, &str),
{
    prepare_file(&mut open_pkg(pkg_path)?, rap_bytes, rap_file_name, Some(keys), layout, cancel, progress)
}

/// Full preparation with optional keys (for import pipeline)
pub fn prepare_with_keys<F>(
    pkg_path: &Path,
    rap_bytes: Option<&[u8; 16]>,
    rap_file_name: &str,
    keys: Option<&KeyStore>,
    layout: &OutputLayout,
    cancel: &AtomicBool,
    progress: F,
) -> PrepResult<PreparedGame>
where
    F: FnMut(Stage, f32, &str),
{
    prepare_file(&mut open_pkg(pkg_path)?, rap_bytes, rap_file_name, keys, layout, cancel, progress)
}

/// Same as [`prepare`] on an already open package.
pub fn prepare_file<F>(
    f: &mut File,
    rap_bytes: Option<&[u8; 16]>,
    rap_file_name: &str,
    keys: Option<&KeyStore>,
    layout: &OutputLayout,
    cancel: &AtomicBool,
    mut progress: F,
) -> PrepResult<PreparedGame>
where
    F: FnMut(Stage, f32, &str),
{
    progress(Stage::Validating, 0.0, "Reading package");
    let insp = inspect_pkg_file(f, keys)?;
    let _ = rap_file_name;

    // Keys are mandatory for the initial import (EBOOT and PKG decryption).
    let Some(keys) = keys else {
        return Err(PrepError::new(ErrorKind::MissingKeys, "platform crypto material required for initial game import"));
    };
    let (elf_sha256, self_key_revision) = {
        progress(Stage::DecryptingEboot, 0.05, if rap_bytes.is_some() { "Decrypting EBOOT.BIN with the .rap license" } else { "Decrypting EBOOT.BIN" });
        let elf = decrypt_eboot_file(f, &insp, rap_bytes, keys)?;

        progress(Stage::Extracting, 0.10, "Extracting game files");
        let key = keys.require16(PKG_AES_KEY)?;
        pkg::extract(f, &insp.contents, &key, &layout.ps3_game_dir, cancel, |done, total, name| {
            let frac = 0.10 + 0.80 * (done as f32 / total.max(1) as f32);
            progress(Stage::Extracting, frac, name);
        })?;

        progress(Stage::Installing, 0.92, "Installing runtime layout");
        if let Some(p) = layout.elf_path.parent() {
            fs::create_dir_all(p).map_err(|e| PrepError::io("create ELF folder", e))?;
        }
        fs::write(&layout.elf_path, &elf.bytes).map_err(|e| PrepError::io("write EBOOT.elf", e))?;

        let tid = insp.spec.title_id;
        let usrdir = layout.ps3_game_dir.join("USRDIR");
        let hdd_game = layout.hdd0_dir.join("game").join(tid);
        let hdd_usrdir = hdd_game.join("USRDIR");
        let home = layout.hdd0_dir.join("home").join("00000001");
        for d in [&hdd_usrdir, &home.join("exdata"), &home.join("savedata")] {
            fs::create_dir_all(d).map_err(|e| PrepError::io(format!("create {}", d.display()), e))?;
        }
        let disc_cpk = usrdir.join("data.cpk");
        let hdd_cpk = hdd_usrdir.join("data.cpk");
        match layout.cpk {
            CpkPlacement::HardLinkOrCopy => link_or_copy(&disc_cpk, &hdd_cpk)?,
            CpkPlacement::MoveAndSymlink => {
                if hdd_cpk.exists() {
                    fs::remove_file(&hdd_cpk).map_err(|e| PrepError::io("replace data.cpk", e))?;
                }
                fs::rename(&disc_cpk, &hdd_cpk).map_err(|e| PrepError::io("move data.cpk", e))?;
                symlink(&hdd_cpk, &disc_cpk).map_err(|e| PrepError::io("link data.cpk", e))?;
            }
        }
        let key_edat = usrdir.join("key.edat");
        if key_edat.is_file() {
            link_or_copy(&key_edat, &hdd_usrdir.join("key.edat"))?;
        }
        /* key.edat is NPD license-type 2: the FS EDAT reader needs the RIF key
         * (rap2rifkey / klicensee) as a sidecar. Without it the guest opens
         * ciphertext, gsTrial stays in DEMO/BUY_SCREEN, and SurMixer never
         * reaches a valid AUDIO_KEY session (mute title + black New Game). */
        if let Some(rap_bytes) = rap_bytes {
            let klic = rap::rap_to_klicensee(rap_bytes, keys)?;
            for dir in [&usrdir, &hdd_usrdir] {
                if dir.join("key.edat").is_file() {
                    fs::write(dir.join("key.edat.rifkey"), klic)
                        .map_err(|e| PrepError::io(format!("write {}.rifkey", dir.join("key.edat").display()), e))?;
                }
            }
            fs::write(home.join("exdata").join(insp.spec.expected_rap_filename), rap_bytes)
                .map_err(|e| PrepError::io("install .rap", e))?;
        }
        let sfo = layout.ps3_game_dir.join("PARAM.SFO");
        if sfo.is_file() {
            fs::copy(&sfo, hdd_game.join("PARAM.SFO")).map_err(|e| PrepError::io("copy PARAM.SFO", e))?;
        }
        (elf.sha256.clone(), elf.info.key_revision)
    };

    let game = PreparedGame {
        title_id: insp.spec.title_id.to_string(),
        content_id: insp.spec.content_id.to_string(),
        title: insp.title.clone(),
        app_version: insp.app_version.clone(),
        elf_sha256,
        self_key_revision,
        prep_version: crate::VERSION.to_string(),
    };
    progress(Stage::Done, 1.0, "Ready");
    Ok(game)
}

/// Which trial edition the open package unlocks, if it is one of those packages.
pub fn unlock_target(f: &mut File) -> PrepResult<Option<&'static TitleSpec>> {
    Ok(catalog::find_by_unlock_content_id(&pkg::read_header(f)?.content_id))
}

/// Installs the licence that turns a trial edition into the full game, as the console does:
/// `<content id>.edat` in `exdata`, here with the key derived from the buyer's `.rap` beside
/// it, because the runtime cannot derive one. The runtime decrypts it on every start. A
/// `.rap` that does not open this licence is refused before anything is written.
pub fn install_unlock(f: &mut File, rap_bytes: &[u8; 16], keys: &KeyStore, spec: &TitleSpec, hdd0_dir: &Path) -> PrepResult<()> {
    let content_id = spec
        .unlock_content_id
        .ok_or_else(|| PrepError::new(ErrorKind::UnsupportedGame, format!("{} is already the full game", spec.title_id)))?;
    let key = keys.require16(PKG_AES_KEY)?;
    let contents = pkg::read_contents(f, &key)?;
    if !contents.header.content_id.eq_ignore_ascii_case(content_id) {
        return Err(PrepError::new(
            ErrorKind::UnsupportedGame,
            format!("{} does not unlock {}", contents.header.content_id, spec.title_id),
        ));
    }
    let name = format!("{content_id}.edat");
    let entry = find_entry(&contents, &name)
        .ok_or_else(|| PrepError::new(ErrorKind::MissingFiles, format!("the package is missing {name}")))?;
    if entry.data_size > 1024 * 1024 {
        return Err(PrepError::new(ErrorKind::InvalidPkg, "the licence file is unexpectedly large"));
    }
    let edat = read_entry(f, &contents, entry, &key)?;
    let klic = rap::rap_to_klicensee(rap_bytes, keys)?;
    if !edat::opens_with(&edat, content_id, &klic)? {
        return Err(PrepError::new(ErrorKind::RapMismatch, format!("the .rap licence does not open {name}")));
    }
    let exdata = hdd0_dir.join("home").join("00000001").join("exdata");
    fs::create_dir_all(&exdata).map_err(|e| PrepError::io("create exdata", e))?;
    // The licence itself goes last: without it, what is there is still a trial.
    for (file, bytes) in
        [(spec.expected_rap_filename.to_string(), &rap_bytes[..]), (format!("{name}.rifkey"), &klic[..]), (name, &edat[..])]
    {
        fs::write(exdata.join(&file), bytes).map_err(|e| PrepError::io(format!("install {file}"), e))?;
    }
    Ok(())
}
