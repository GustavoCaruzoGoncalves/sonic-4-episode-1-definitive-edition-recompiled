//! The signed-in session on this device, kept in one owner-only file.

use crate::files;
use serde::{Deserialize, Serialize};
use sonic4_online_contracts::api::{Me, TokenPair};
use std::path::{Path, PathBuf};
use uuid::Uuid;

#[derive(Clone, Serialize, Deserialize)]
pub struct Session {
    /// Address the tokens belong to. They are never sent anywhere else.
    pub server: String,
    pub tokens: TokenPair,
    pub user: Me,
}

/// Random identifiers made on first use. None comes from the hardware.
#[derive(Clone, Copy, Serialize, Deserialize)]
pub struct Installation {
    /// Names this device to its own account.
    pub device_id: Uuid,
    /// Sent with problem reports. Separate, so an anonymous report does not lead to an account.
    pub report_id: Uuid,
}

pub(crate) struct Store {
    dir: PathBuf,
}

impl Store {
    pub fn new(dir: PathBuf) -> Self {
        Self { dir }
    }
    pub fn dir(&self) -> &Path {
        &self.dir
    }
    fn session_file(&self) -> PathBuf {
        self.dir.join("session.json")
    }
    pub fn load(&self, server: &str) -> Option<Session> {
        files::read_json::<Session>(&self.session_file()).filter(|s| s.server == server)
    }
    pub fn save(&self, session: &Session) -> std::io::Result<()> {
        files::write_json(&self.session_file(), session)
    }
    pub fn clear(&self) {
        let _ = std::fs::remove_file(self.session_file());
    }
    /// Held while the tokens are renewed: the launcher and the game are two processes with one
    /// session. None where the system has no file locks, as on the Switch, or after a while.
    #[cfg(not(switch))]
    pub fn lock_named(&self, name: &str, cancelled: &dyn Fn() -> bool) -> Option<std::fs::File> {
        std::fs::create_dir_all(&self.dir).ok()?;
        let file = std::fs::File::create(self.dir.join(name)).ok()?;
        for _ in 0..600 {
            match file.try_lock() {
                Ok(()) => return Some(file),
                Err(std::fs::TryLockError::WouldBlock) if !cancelled() => {
                    std::thread::sleep(std::time::Duration::from_millis(50));
                }
                Err(_) => return None,
            }
        }
        None
    }
    #[cfg(switch)]
    pub fn lock_named(&self, _: &str, _: &dyn Fn() -> bool) -> Option<std::fs::File> {
        None
    }
    pub fn lock(&self, cancelled: &dyn Fn() -> bool) -> Option<std::fs::File> {
        self.lock_named("session.lock", cancelled)
    }
    pub fn installation(&self) -> std::io::Result<Installation> {
        let file = self.dir.join("installation.json");
        if let Some(found) = files::read_json(&file) {
            return Ok(found);
        }
        let new = Installation { device_id: Uuid::new_v4(), report_id: Uuid::new_v4() };
        files::write_json(&file, &new)?;
        Ok(new)
    }
}
