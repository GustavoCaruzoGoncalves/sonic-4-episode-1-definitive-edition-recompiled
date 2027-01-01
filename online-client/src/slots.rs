//! The games a player has in progress. Each is a save of its own, here and in the account;
//! achievements, rankings and the total progress are the account's and do not depend on them.
//!
//! The first one is the save that was always there. A game started anew over it, which the game
//! itself allows, is noticed at the next synchronisation and moved to a place of its own, so
//! the progress made before is not lost on the other devices.

use crate::files;
use crate::http::{Client, Error};
use crate::sync::{self, LocalSave, Mode, Outcome};
use crate::task::Cancel;
use serde::{Deserialize, Serialize};
use sonic4_online_contracts::api::SAVE_SLOTS;
use std::path::{Path, PathBuf};

/// Every edition of the game (docs/REGIONS.md) names its folder after its title ID.
fn save_folder(title_id: &str) -> String {
    format!("dev_hdd0/home/00000001/savedata/{title_id}_0")
}

#[derive(Serialize, Deserialize, Default)]
struct State {
    active: u8,
}

#[derive(Clone)]
pub struct Slots {
    /// `Profiles::dir`.
    pub dir: PathBuf,
    /// `Profiles::game_data`.
    pub data: PathBuf,
    pub backups: PathBuf,
    pub title_id: String,
}

impl Slots {
    fn file(&self) -> PathBuf {
        self.dir.join("slots.json")
    }
    pub fn active(&self) -> u8 {
        files::read_json::<State>(&self.file()).map(|s| s.active).filter(|s| *s < SAVE_SLOTS).unwrap_or(0)
    }
    pub fn activate(&self, slot: u8) -> Result<(), Error> {
        if slot >= SAVE_SLOTS {
            return Err(Error::Local("there is no such slot".into()));
        }
        Ok(files::write_json(&self.file(), &State { active: slot })?)
    }
    /// Below the data folder of the profile; empty for the first.
    pub fn path(slot: u8) -> String {
        if slot == 0 { String::new() } else { format!("slots/{slot}") }
    }
    /// What the runtime gets as the root of its saves.
    pub fn save_root(&self, slot: u8) -> PathBuf {
        if slot == 0 { self.data.clone() } else { self.data.join(Self::path(slot)) }
    }
    pub fn save(&self, slot: u8) -> LocalSave {
        let backups = if slot == 0 { self.backups.clone() } else { self.backups.join(format!("slot-{slot}")) };
        LocalSave { slot, dir: self.save_root(slot).join(save_folder(&self.title_id)), backups }
    }
    pub fn exists(&self, slot: u8) -> bool {
        self.save(slot).exists()
    }
    /// A game has the same place in every edition installed here.
    fn any_edition(&self, slot: u8) -> bool {
        let saves = self.save_root(slot).join("dev_hdd0/home/00000001/savedata");
        std::fs::read_dir(saves).is_ok_and(|d| d.flatten().any(|e| e.path().join("SDATA000.DAT").is_file()))
    }
    /// A place with nothing in it, here or online. `online`: the slots the account uses.
    pub fn free(&self, online: &[u8]) -> Option<u8> {
        (0..SAVE_SLOTS).find(|s| !online.contains(s) && !self.any_edition(*s))
    }

    /// The active game. True when it was a new one that now has a place of its own.
    pub fn synchronize(&self, client: &Client, cancel: &Cancel, mode: Mode, playing: &dyn Fn() -> bool) -> Result<(Outcome, bool), Error> {
        let slot = self.active();
        let outcome = sync::synchronize(client, cancel, &self.save(slot), mode, playing)?;
        let Outcome::StartedAnew { local, online } = outcome else { return Ok((outcome, false)) };
        let used: Option<Vec<u8>> = client.save_slots(cancel)?.map(|s| s.slots.iter().map(|s| s.slot).collect());
        // Neither may be lost, so without a place for both the player decides.
        let Some(new) = used.and_then(|used| self.free(&used)) else { return Ok((Outcome::Conflict { local, online }, false)) };
        if playing() {
            return Err(Error::Local("close the game before synchronising".into()));
        }
        self.save(slot).copy_to(&self.save(new))?;
        self.activate(new)?;
        // From here on nothing can be lost: the new game is in two places.
        sync::synchronize(client, cancel, &self.save(slot), Mode::KeepOnline { seen: online.revision }, playing)?;
        Ok((sync::synchronize(client, cancel, &self.save(new), Mode::Automatic, playing)?, true))
    }
}

/// `backups`: the folder for all profiles.
pub fn of(profile: &str, profiles: &crate::profiles::Profiles, gamedata: &Path, backups: &Path, title_id: &str) -> Slots {
    Slots {
        dir: profiles.dir(profile),
        data: crate::profiles::Profiles::game_data(profile, gamedata),
        backups: if profile == crate::profiles::MAIN { backups.to_path_buf() } else { backups.join(profile) },
        title_id: title_id.to_string(),
    }
}
