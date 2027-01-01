//! Where the pieces of a prepared installation live inside `prepared_dir`.
//!
//! On Android the native runtime (`android_sdl_main.cpp`) resolves everything from the
//! app's internal `files/` folder, so `prepared_dir` *is* that folder and also holds
//! saves, trophies and settings. Never remove it as a whole there: use [`remove_game_files`].

use crate::platform::HANDHELD;
use std::fs;
use std::io;
use std::path::{Path, PathBuf};

pub fn vfs_root(prepared: &Path) -> PathBuf {
    prepared.join(if HANDHELD { "vfs" } else { "runtime_disc_root" })
}

pub fn elf_path(prepared: &Path) -> PathBuf {
    if HANDHELD {
        prepared.join(HANDHELD_ELF)
    } else {
        prepared.join("self").join("EU_Retail.ELF")
    }
}

pub fn state_dir(prepared: &Path) -> PathBuf {
    if HANDHELD {
        prepared.to_path_buf()
    } else {
        prepared.join("state")
    }
}

/// Where the runtimes that read the data folder itself expect the game's program.
const HANDHELD_ELF: &str = if crate::platform::IS_SWITCH { "self/EU_Retail.ELF" } else { "EBOOT.elf" };

const PIPELINE_CACHE: &str = if crate::platform::IS_SWITCH { "pipeline.cache" } else { "ps3recomp_pipeline.cache" };

/// Game files and caches derived from them, relative to an Android `files/` folder.
/// Saves (`dev_hdd0/home`), trophies (`gamedata`) and `Config` are deliberately absent.
const ANDROID_GAME_FILES: &[&str] =
    &["install.json", HANDHELD_ELF, "vfs", "import.pkg.tmp", "spirv_cache", PIPELINE_CACHE];

fn game_dir(title_id: &str) -> String {
    format!("dev_hdd0/game/{title_id}")
}

/// These folders hold one game at a time, of any edition.
fn every_game_dir() -> impl Iterator<Item = String> {
    crate::catalog::SUPPORTED_TITLES.iter().map(|s| game_dir(s.title_id))
}

fn remove_any(path: &Path) -> io::Result<()> {
    match fs::symlink_metadata(path) {
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(()),
        Err(e) => Err(e),
        // Links (vfs data.cpk) are removed without following them.
        Ok(m) if m.is_dir() => fs::remove_dir_all(path),
        Ok(_) => fs::remove_file(path),
    }
}

pub fn remove_android_game_files(files: &Path) -> io::Result<()> {
    for rel in ANDROID_GAME_FILES.iter().map(|r| r.to_string()).chain(every_game_dir()) {
        remove_any(&files.join(rel))?;
    }
    Ok(())
}

/// Moves a finished import from `staging` into `files`. The previous game is set aside
/// first and put back if any step fails; `install.json` is removed at the start and
/// written last, so an interrupted import is never mistaken for a playable one.
#[cfg(any(target_os = "android", switch, test))]
pub fn activate_android(staging: &Path, files: &Path, title_id: &str, marker_json: &str) -> io::Result<()> {
    let marker = files.join("install.json");
    let old_marker = fs::read(&marker).ok();
    let aside = staging.with_file_name("Prepared.previous");
    remove_any(&aside)?;
    remove_any(&marker)?;
    let common = || [HANDHELD_ELF.to_string(), "vfs".to_string()].into_iter();
    let mut set_aside = Vec::new();
    let mut installed = Vec::new();
    let result = (|| {
        for rel in common().chain(every_game_dir()) {
            let current = files.join(&rel);
            if fs::symlink_metadata(&current).is_ok() {
                let keep = aside.join(&rel);
                fs::create_dir_all(keep.parent().unwrap_or(&aside))?;
                fs::rename(&current, &keep)?;
                set_aside.push(rel);
            }
        }
        for rel in common().chain([game_dir(title_id)]) {
            let target = files.join(&rel);
            fs::create_dir_all(target.parent().unwrap_or(files))?;
            fs::rename(staging.join(&rel), &target)?;
            installed.push(rel);
        }
        // The link made during the import points into the staging folder.
        let link = files.join("vfs/PS3_GAME/USRDIR/data.cpk");
        remove_any(&link)?;
        #[cfg(all(unix, not(switch)))]
        std::os::unix::fs::symlink(files.join(game_dir(title_id)).join("USRDIR/data.cpk"), &link)?;
        // The license goes beside existing saves without touching them.
        let exdata = files.join("dev_hdd0/home/00000001/exdata");
        fs::create_dir_all(&exdata)?;
        fs::create_dir_all(files.join("dev_hdd0/home/00000001/savedata"))?;
        if let Ok(licenses) = fs::read_dir(staging.join("dev_hdd0/home/00000001/exdata")) {
            for entry in licenses.flatten() {
                fs::copy(entry.path(), exdata.join(entry.file_name()))?;
            }
        }
        for sub in ["dev_hdd1", "dev_flash2", "dev_flash3", "gamedata"] {
            fs::create_dir_all(files.join(sub))?;
        }
        for cache in ["spirv_cache", PIPELINE_CACHE, "import.pkg.tmp"] {
            remove_any(&files.join(cache))?;
        }
        fs::write(&marker, marker_json)
    })();
    if let Err(error) = result {
        for rel in installed {
            let _ = remove_any(&files.join(rel));
        }
        for rel in set_aside {
            let _ = fs::rename(aside.join(&rel), files.join(&rel));
        }
        if let Some(bytes) = old_marker {
            let _ = fs::write(&marker, bytes);
        }
        return Err(error);
    }
    let _ = remove_any(&aside);
    let _ = remove_any(staging);
    Ok(())
}

/// Removes an installation. The desktop keeps each game in its own folder; Android keeps
/// saves, trophies and configuration beside the game files and must preserve them.
pub fn remove_game_files(prepared: &Path) -> io::Result<()> {
    if HANDHELD {
        remove_android_game_files(prepared)
    } else if prepared.is_dir() {
        fs::remove_dir_all(prepared)
    } else {
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn put(root: &Path, rel: &str, text: &str) {
        let p = root.join(rel);
        fs::create_dir_all(p.parent().unwrap()).unwrap();
        fs::write(p, text).unwrap();
    }

    fn staged_import(root: &Path) -> PathBuf {
        let staging = root.join("Games/NPEB00153/Prepared.staging");
        put(&staging, "EBOOT.elf", "new");
        put(&staging, "vfs/PS3_GAME/PARAM.SFO", "new");
        put(&staging, "vfs/PS3_GAME/USRDIR/data.cpk", "placeholder for the staging link");
        put(&staging, "dev_hdd0/game/NPEB00153/USRDIR/data.cpk", "new cpk");
        put(&staging, "dev_hdd0/home/00000001/exdata/a.rap", "rap");
        staging
    }

    #[test]
    #[cfg(unix)]
    fn android_activation_replaces_the_game_and_keeps_saves() {
        let root = std::env::temp_dir().join(format!("s4-activate-{}", std::process::id()));
        let _ = fs::remove_dir_all(&root);
        put(&root, "EBOOT.elf", "old");
        put(&root, "vfs/old.bin", "old");
        // Another edition was there: this folder has room for one.
        put(&root, "dev_hdd0/game/NPUB30127/USRDIR/data.cpk", "old");
        put(&root, "dev_hdd0/home/00000001/savedata/S/DATA", "save");
        put(&root, "spirv_cache/x", "old");
        let staging = staged_import(&root);
        activate_android(&staging, &root, "NPEB00153", "{}").unwrap();
        assert_eq!(fs::read_to_string(root.join("EBOOT.elf")).unwrap(), "new");
        assert_eq!(
            fs::read_to_string(root.join("vfs/PS3_GAME/USRDIR/data.cpk")).unwrap(),
            "new cpk"
        );
        assert!(!root.join("vfs/old.bin").exists());
        assert!(!root.join("dev_hdd0/game/NPUB30127").exists());
        assert!(!root.join("spirv_cache").exists());
        assert!(root.join("dev_hdd0/home/00000001/savedata/S/DATA").is_file());
        assert!(root.join("dev_hdd0/home/00000001/exdata/a.rap").is_file());
        assert!(root.join("install.json").is_file());
        assert!(!staging.exists());
        fs::remove_dir_all(&root).unwrap();
    }

    #[test]
    #[cfg(unix)]
    fn failed_android_activation_restores_the_previous_game() {
        let root = std::env::temp_dir().join(format!("s4-rollback-{}", std::process::id()));
        let _ = fs::remove_dir_all(&root);
        put(&root, "EBOOT.elf", "old");
        put(&root, "vfs/old.bin", "old");
        put(&root, "install.json", "old");
        let staging = staged_import(&root);
        fs::remove_dir_all(staging.join("dev_hdd0/game")).unwrap();
        assert!(activate_android(&staging, &root, "NPEB00153", "{}").is_err());
        assert_eq!(fs::read_to_string(root.join("EBOOT.elf")).unwrap(), "old");
        assert!(root.join("vfs/old.bin").is_file());
        assert_eq!(fs::read_to_string(root.join("install.json")).unwrap(), "old");
        fs::remove_dir_all(&root).unwrap();
    }

    #[test]
    fn android_removal_keeps_saves_trophies_and_config() {
        let root = std::env::temp_dir().join(format!("s4-prepared-{}", std::process::id()));
        let _ = fs::remove_dir_all(&root);
        let keep = [
            "dev_hdd0/home/00000001/savedata/SAVE/DATA",
            "gamedata/trophies/NPWR00000.json",
            "Config/launcher_config.toml",
        ];
        let gone = ["EBOOT.elf", "vfs/PS3_GAME/PARAM.SFO", "dev_hdd0/game/NPEB00153/USRDIR/data.cpk"];
        for rel in keep.iter().chain(&gone) {
            let p = root.join(rel);
            fs::create_dir_all(p.parent().unwrap()).unwrap();
            fs::write(p, b"x").unwrap();
        }
        remove_android_game_files(&root).unwrap();
        for rel in keep {
            assert!(root.join(rel).is_file(), "{rel} must survive");
        }
        for rel in gone {
            assert!(!root.join(rel).exists(), "{rel} must be removed");
        }
        fs::remove_dir_all(&root).unwrap();
    }
}
