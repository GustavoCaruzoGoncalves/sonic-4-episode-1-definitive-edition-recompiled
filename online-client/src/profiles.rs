//! The accounts of this device, each with a save, achievements and a session of its own.
//!
//! The first profile, [`MAIN`], is what a device had before there were several: its files stay
//! where they always were. Every other one lives in a folder named by a random identifier.
//! Nothing here deletes a save: a profile taken off the list keeps its files, and signing in to
//! its account brings it back.

use crate::files;
use crate::http::{Client, Error};
use crate::session::{Session, Store};
use crate::task::Cancel;
use serde::{Deserialize, Serialize};
use sonic4_online_contracts::api::{DeviceInfo, Me};
use std::path::{Path, PathBuf};
use uuid::Uuid;

pub const MAIN: &str = "main";

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Profile {
    pub id: String,
    /// The account it belongs to, also while signed out. None: played without an account.
    #[serde(default)]
    pub user_id: Option<Uuid>,
    #[serde(default)]
    pub username: String,
    /// The console's own user it belongs to, where the console has several.
    #[serde(default)]
    pub console_user: Option<String>,
    #[serde(default)]
    pub hidden: bool,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
struct Registry {
    active: String,
    profiles: Vec<Profile>,
}

/// Reads the list anew each time: the launcher and the game both change it.
#[derive(Clone)]
pub struct Profiles {
    base: PathBuf,
}

fn fresh(id: String) -> Profile {
    Profile { id, user_id: None, username: String::new(), console_user: None, hidden: false }
}

fn valid(id: &str) -> bool {
    id == MAIN || (id.len() == 12 && id.bytes().all(|b| b.is_ascii_hexdigit()))
}

impl Profiles {
    /// `base`: the folder of the online client, which is also the one of the first profile.
    pub fn new(base: PathBuf) -> Self {
        Self { base }
    }

    fn file(&self) -> PathBuf {
        self.base.join("profiles.json")
    }

    fn read(&self) -> Registry {
        let mut r = files::read_json::<Registry>(&self.file()).unwrap_or(Registry { active: MAIN.into(), profiles: vec![] });
        r.profiles.retain(|p| valid(&p.id));
        if !r.profiles.iter().any(|p| p.id == MAIN) {
            r.profiles.insert(0, fresh(MAIN.into()));
        }
        // The session of a device from before there were profiles.
        let main = r.profiles.iter_mut().find(|p| p.id == MAIN).expect("just added");
        if main.user_id.is_none() {
            if let Some(s) = files::read_json::<Session>(&self.base.join("session.json")) {
                (main.user_id, main.username) = (Some(s.user.id), s.user.username);
            }
        }
        if !r.profiles.iter().any(|p| p.id == r.active) {
            r.active = MAIN.into();
        }
        r
    }

    fn change<T>(&self, change: impl FnOnce(&mut Registry) -> T) -> Result<T, Error> {
        let _turn = Store::new(self.base.clone()).lock_named("profiles.lock", &|| false);
        let mut r = self.read();
        let value = change(&mut r);
        files::write_json(&self.file(), &r)?;
        Ok(value)
    }

    /// Those to choose from, in the order they were added.
    pub fn list(&self) -> Vec<Profile> {
        let r = self.read();
        // Played on without an account and left behind: nothing to tell it by, but it has a save.
        r.profiles.into_iter().filter(|p| !p.hidden || p.id == r.active).collect()
    }

    pub fn active(&self) -> Profile {
        let r = self.read();
        r.profiles.into_iter().find(|p| p.id == r.active).unwrap_or_else(|| fresh(MAIN.into()))
    }

    pub fn activate(&self, id: &str) -> Result<(), Error> {
        self.change(|r| {
            if let Some(p) = r.profiles.iter_mut().find(|p| p.id == id) {
                p.hidden = false;
                r.active = id.into();
            }
        })
    }

    /// Where its session, results and cache are.
    pub fn dir(&self, id: &str) -> PathBuf {
        if id == MAIN || !valid(id) { self.base.clone() } else { self.base.join("profiles").join(id) }
    }

    /// Where its save and achievements are, inside the game's data folder.
    pub fn game_data(id: &str, gamedata: &Path) -> PathBuf {
        if id == MAIN || !valid(id) { gamedata.to_path_buf() } else { gamedata.join("profiles").join(id) }
    }

    /// Whether somebody is signed in there, without asking the server.
    pub fn signed_in(&self, id: &str, server: &str) -> bool {
        Store::new(self.dir(id)).load(server).is_some()
    }

    /// The profile for this account: the one it already has, the active one if that belongs to
    /// nobody, or a new one. So no account ever plays on another one's save.
    fn place_for(&self, r: &mut Registry, user: &Me) -> String {
        if let Some(p) = r.profiles.iter().find(|p| p.user_id == Some(user.id)) {
            return p.id.clone();
        }
        if let Some(p) = r.profiles.iter().find(|p| p.id == r.active && p.user_id.is_none()) {
            return p.id.clone();
        }
        let id = Uuid::new_v4().simple().to_string()[..12].to_string();
        r.profiles.push(fresh(id.clone()));
        id
    }

    /// Signs in and makes the profile of that account the active one. Whoever is signed in on
    /// the others stays so. `client` only carries the request; reconnect to `dir` of the answer.
    pub fn sign_in(&self, client: &Client, cancel: &Cancel, login: &str, password: &str, device: DeviceInfo) -> Result<(String, Me), Error> {
        let session = client.authenticate(cancel, login, password, device)?;
        let user = session.user.clone();
        let id = self.change(|r| {
            let id = match r.profiles.iter().find(|p| p.id == r.active) {
                // There the user of the console decides which profile it is.
                Some(p) if p.console_user.is_some() => p.id.clone(),
                _ => self.place_for(r, &user),
            };
            for p in r.profiles.iter_mut().filter(|p| p.id == id) {
                (p.user_id, p.username, p.hidden) = (Some(user.id), user.username.clone(), false);
            }
            r.active = id.clone();
            id
        })?;
        let store = Store::new(self.dir(&id));
        if store.load(&session.server).is_some_and(|old| old.user.id != user.id) {
            crate::cache::clear_private_in(store.dir());
        }
        store.save(&session)?;
        client.reload();
        Ok((id, user))
    }

    /// The account no longer exists: the save stays, and belongs to nobody.
    pub fn account_deleted(&self, id: &str) -> Result<(), Error> {
        self.change(|r| {
            for p in r.profiles.iter_mut().filter(|p| p.id == id) {
                (p.user_id, p.username) = (None, String::new());
            }
        })
    }

    /// Takes the profile off the list. Its files stay. The next one becomes active, or a new one
    /// without an account. Sign out of it first.
    pub fn remove(&self, id: &str) -> Result<(), Error> {
        self.change(|r| {
            for p in r.profiles.iter_mut().filter(|p| p.id == id) {
                p.hidden = true;
            }
            if r.active != id {
                return;
            }
            r.active = match r.profiles.iter().find(|p| !p.hidden) {
                Some(next) => next.id.clone(),
                None => {
                    let new = Uuid::new_v4().simple().to_string()[..12].to_string();
                    r.profiles.push(fresh(new.clone()));
                    new
                }
            }
        })
    }

    // ---- consoles with users of their own ----

    /// Makes the profile of this console user the active one. False when there is none yet.
    pub fn activate_console_user(&self, user: &str) -> Result<bool, Error> {
        self.change(|r| match r.profiles.iter().find(|p| p.console_user.as_deref() == Some(user)) {
            Some(p) => {
                r.active = p.id.clone();
                true
            }
            None => false,
        })
    }

    /// The first profile is from before the console's users were told apart, and nobody has
    /// said yet whose it is.
    pub fn unclaimed(&self) -> Option<Profile> {
        self.read().profiles.into_iter().find(|p| p.id == MAIN && p.console_user.is_none())
    }

    /// Gives the first profile (`existing`) or a new one to this console user, and activates it.
    pub fn assign_console_user(&self, user: &str, existing: bool) -> Result<(), Error> {
        self.change(|r| {
            if r.profiles.iter().any(|p| p.console_user.as_deref() == Some(user)) {
                return;
            }
            let id = if existing && r.profiles.iter().any(|p| p.id == MAIN && p.console_user.is_none()) {
                MAIN.to_string()
            } else {
                let id = Uuid::new_v4().simple().to_string()[..12].to_string();
                r.profiles.push(fresh(id.clone()));
                id
            };
            for p in r.profiles.iter_mut().filter(|p| p.id == id) {
                p.console_user = Some(user.into());
            }
            r.active = id;
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn at() -> (PathBuf, Profiles) {
        let dir = std::env::temp_dir().join(format!("s4prof_{}", Uuid::new_v4().simple()));
        (dir.clone(), Profiles::new(dir))
    }
    fn me(name: &str) -> Me {
        serde_json::from_value(serde_json::json!({
            "id": Uuid::new_v4(), "username": name, "email": "a@b.c", "email_verified": true, "role": "user",
            "created_at": "2026-01-01T00:00:00Z",
            "profile": { "display_name": name, "bio": "", "visibility": "public", "show_achievements": true, "show_progress": true }
        }))
        .unwrap()
    }
    fn arrive(p: &Profiles, user: &Me) -> String {
        p.change(|r| {
            let id = p.place_for(r, user);
            for x in r.profiles.iter_mut().filter(|x| x.id == id) {
                (x.user_id, x.username, x.hidden) = (Some(user.id), user.username.clone(), false);
            }
            r.active = id.clone();
            id
        })
        .unwrap()
    }

    #[test]
    fn each_account_has_its_own_place() {
        let (dir, p) = at();
        assert_eq!(p.active().id, MAIN);
        let (a, b) = (me("Sonic"), me("Tails"));
        // The save that was already here goes to the first account that signs in.
        assert_eq!(arrive(&p, &a), MAIN);
        let second = arrive(&p, &b);
        assert_ne!(second, MAIN);
        assert_eq!(arrive(&p, &a), MAIN);
        assert_eq!(arrive(&p, &b), second);
        assert_eq!(p.list().len(), 2);
        let data = Path::new("/g");
        assert_eq!(Profiles::game_data(MAIN, data), data);
        assert_eq!(Profiles::game_data(&second, data), data.join("profiles").join(&second));
        assert_eq!(Profiles::game_data("../x", data), data);

        p.remove(&second).unwrap();
        assert_eq!((p.active().id.as_str(), p.list().len()), (MAIN, 1));
        assert_eq!(arrive(&p, &b), second, "its save comes back with it");
        p.remove(&second).unwrap();
        p.remove(MAIN).unwrap();
        assert!(p.active().user_id.is_none() && p.active().id != MAIN);
        assert_eq!(arrive(&p, &a), MAIN);
        p.account_deleted(MAIN).unwrap();
        assert!(p.active().user_id.is_none());
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn a_console_user_keeps_one_profile() {
        let (dir, p) = at();
        assert!(!p.activate_console_user("u1").unwrap());
        assert!(p.unclaimed().is_some());
        p.assign_console_user("u1", true).unwrap();
        assert!(p.unclaimed().is_none() && p.active().id == MAIN);
        p.assign_console_user("u2", true).unwrap();
        let second = p.active().id;
        assert_ne!(second, MAIN);
        assert!(p.activate_console_user("u1").unwrap() && p.active().id == MAIN);
        assert!(p.activate_console_user("u2").unwrap() && p.active().id == second);
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn a_damaged_list_starts_over_without_losing_the_first_profile() {
        let (dir, p) = at();
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("profiles.json"), r#"{"active":"../../etc","profiles":[{"id":"../../etc"}]}"#).unwrap();
        assert_eq!(p.active().id, MAIN);
        std::fs::write(dir.join("profiles.json"), "no").unwrap();
        assert_eq!(p.list().len(), 1);
        std::fs::remove_dir_all(dir).unwrap();
    }
}
