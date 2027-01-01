//! Save synchronisation between this device and the account.
//!
//! Three states decide everything: the local file, the revision this device last synced and the
//! newest revision online. No clock is compared. A local save is replaced only after a copy was
//! kept, never while the game runs, and never when both sides changed: then the player chooses.

use crate::files;
use crate::http::{Client, Error};
use crate::task::Cancel;
use base64::prelude::{Engine, BASE64_STANDARD};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use sonic4_online_contracts::api::*;
use sonic4_online_contracts::save::{self, SaveSummary};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

const SDATA: &str = "SDATA000.DAT";
const SFO: &str = "PARAM.SFO";
/// The runtime keeps the names of secure files here, one per line.
const PFD: &str = "PARAM.PFD";
const KEEP_BACKUPS: usize = 20;

pub struct LocalSave {
    /// Which of the games in progress it is.
    pub slot: u8,
    /// The game's savedata folder, `.../savedata/NPEB00153_0`.
    pub dir: PathBuf,
    /// Where replaced saves are kept.
    pub backups: PathBuf,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Synced {
    pub revision: i64,
    pub sha256: String,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Action {
    Nothing,
    InSync,
    Upload { base: Option<i64> },
    Download,
    /// This device synced before and the account no longer has any save.
    ClearedOnline,
    Conflict,
}

/// `local` and the others are SHA-256 of the save data.
pub fn decide(local: Option<&str>, last: Option<&Synced>, head: Option<&Synced>) -> Action {
    match (local, last, head) {
        (None, _, None) => Action::Nothing,
        (None, _, Some(_)) => Action::Download,
        (Some(_), None, None) => Action::Upload { base: None },
        (Some(_), Some(_), None) => Action::ClearedOnline,
        (Some(l), _, Some(h)) if l == h.sha256 => Action::InSync,
        (Some(_), None, Some(_)) => Action::Conflict,
        (Some(l), Some(last), Some(_)) if l == last.sha256 => Action::Download,
        (Some(_), Some(last), Some(h)) if last == h => Action::Upload { base: Some(h.revision) },
        (Some(_), Some(_), Some(_)) => Action::Conflict,
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Mode {
    /// Started by the launcher. Leaves anything unusual for the player.
    Automatic,
    Manual,
    /// The player compared both saves; `seen` is the online revision that was on screen.
    KeepLocal { seen: i64 },
    KeepOnline { seen: i64 },
    /// Both go on, the local one as another game ([`crate::slots`]).
    KeepBoth,
}

#[derive(Debug, Clone)]
pub enum Outcome {
    NothingToSync,
    InSync(SaveVersion),
    Uploaded(SaveVersion),
    Downloaded(SaveVersion),
    /// The online saves were deleted from another device; a manual sync uploads again.
    ClearedOnline,
    Conflict { local: Box<SaveSummary>, online: Box<SaveVersion> },
    /// The local save took the place of the synced one and lacks what that had reached: a new
    /// game. Nothing was sent. [`crate::slots`] gives it a place of its own.
    StartedAnew { local: Box<SaveSummary>, online: Box<SaveVersion> },
}

struct Local {
    sdata: Vec<u8>,
    sfo: Option<Vec<u8>>,
    sha256: String,
    summary: SaveSummary,
}

fn sha(bytes: &[u8]) -> String {
    hex::encode(Sha256::digest(bytes))
}

fn read_optional(path: &Path) -> Result<Option<Vec<u8>>, Error> {
    match std::fs::read(path) {
        Ok(b) => Ok(Some(b)),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(e) => Err(Error::Local(format!("{}: {e}", path.display()))),
    }
}

/// The account keeps saves as the European edition writes them: versions before 1.2.0 know no other.
const ACCOUNT_EDITION: &str = "NPEB00153";

/// PARAM.SFO names the folder it is for, such as `NPEB00153_0`. The saves of every edition of
/// Episode I are the same but for that name (docs/REGIONS.md).
fn for_edition(mut sfo: Vec<u8>, title_id: &str) -> Vec<u8> {
    let is_id = |w: &[u8]| {
        w.starts_with(b"NP") && w[2].is_ascii_uppercase() && w[3] == b'B' && w[4..9].iter().all(u8::is_ascii_digit) && w[9..] == *b"_0\0"
    };
    if title_id.len() == 9 {
        for at in 0..sfo.len().saturating_sub(11) {
            if is_id(&sfo[at..at + 12]) {
                sfo[at..at + 9].copy_from_slice(title_id.as_bytes());
            }
        }
    }
    sfo
}

impl LocalSave {
    /// Of the edition that the folder belongs to.
    fn title_id(&self) -> String {
        let name = self.dir.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        name.strip_suffix("_0").unwrap_or(ACCOUNT_EDITION).to_string()
    }

    fn read(&self) -> Result<Option<Local>, Error> {
        let Some(sdata) = read_optional(&self.dir.join(SDATA))? else { return Ok(None) };
        let summary = save::parse(&sdata).map_err(|e| Error::Local(format!("the local save is not valid: {e}")))?;
        let sfo = read_optional(&self.dir.join(SFO))?.filter(|b| save::check_param_sfo(b).is_ok());
        Ok(Some(Local { sha256: sha(&sdata), sdata, sfo, summary }))
    }

    /// The local save as the player sees it. None when the game has not saved yet.
    pub fn summary(&self) -> Result<Option<SaveSummary>, Error> {
        Ok(self.read()?.map(|l| l.summary))
    }

    pub fn exists(&self) -> bool {
        self.dir.join(SDATA).exists()
    }

    /// Every file of it, pictures too.
    pub(crate) fn copy_to(&self, other: &LocalSave) -> Result<(), Error> {
        for entry in std::fs::read_dir(&self.dir)?.flatten() {
            if entry.file_type()?.is_file() {
                files::write(&other.dir.join(entry.file_name()), &std::fs::read(entry.path())?)?;
            }
        }
        Ok(())
    }

    /// Copies the current save aside, whatever its state.
    fn back_up(&self) -> Result<(), Error> {
        if !self.dir.join(SDATA).exists() {
            return Ok(());
        }
        let stamp = chrono::Utc::now().format("%Y%m%dT%H%M%S%3fZ");
        let target = self.backups.join(format!("save-{stamp}"));
        std::fs::create_dir_all(&target)?;
        for name in [SDATA, SFO, PFD] {
            if let Some(bytes) = read_optional(&self.dir.join(name))? {
                files::write(&target.join(name), &bytes)?;
            }
        }
        let mut old: Vec<_> = std::fs::read_dir(&self.backups)?
            .flatten()
            .map(|e| e.path())
            .filter(|p| p.is_dir() && p.file_name().is_some_and(|n| n.to_string_lossy().starts_with("save-")))
            .collect();
        old.sort();
        for dir in old.iter().rev().skip(KEEP_BACKUPS) {
            let _ = std::fs::remove_dir_all(dir);
        }
        Ok(())
    }

    /// `expected` is the hash the decision was based on; a save written since then stays.
    fn replace(&self, content: &SaveContent, expected: Option<&str>, playing: &dyn Fn() -> bool) -> Result<(), Error> {
        let decode = |text: &str| BASE64_STANDARD.decode(text).map_err(|_| Error::Local("the downloaded save is damaged".into()));
        let sdata = decode(&content.sdata)?;
        if sha(&sdata) != content.version.sha256 || save::parse(&sdata).is_err() {
            return Err(Error::Local("the downloaded save is damaged".into()));
        }
        let sfo = content.param_sfo.as_deref().map(decode).transpose()?.filter(|b| save::check_param_sfo(b).is_ok());
        // Without PARAM.SFO the game would take the folder for an empty one and start over.
        if sfo.is_none() && !self.dir.join(SFO).exists() {
            return Err(Error::Local("this online save has no PARAM.SFO and cannot be installed on a new device".into()));
        }
        self.back_up()?;
        if playing() {
            return Err(Error::Local("close the game before replacing its save".into()));
        }
        if read_optional(&self.dir.join(SDATA))?.map(|b| sha(&b)).as_deref() != expected {
            return Err(Error::Local("the local save changed meanwhile; synchronise again".into()));
        }
        if let Some(sfo) = sfo {
            files::write(&self.dir.join(SFO), &for_edition(sfo, &self.title_id()))?;
        }
        files::write(&self.dir.join(PFD), format!("{SDATA}\n").as_bytes())?;
        files::write(&self.dir.join(SDATA), &sdata)?;
        Ok(())
    }
}

/// One synchronisation at a time in this process.
static TURN: Mutex<()> = Mutex::new(());

/// Two editions on one computer have a save each, and agree with the account each on its own,
/// as two devices do.
fn state_file(client: &Client, save: &LocalSave) -> Result<PathBuf, Error> {
    let user = client.session().ok_or(Error::SignedOut)?.user.id;
    let slot = if save.slot == 0 { String::new() } else { format!("-{}", save.slot) };
    let title = save.title_id();
    let edition = if title == ACCOUNT_EDITION { String::new() } else { format!("-{title}") };
    Ok(client.data_dir().join("sync").join(format!("{user}{slot}{edition}.json")))
}

/// What this device last agreed on with the account.
pub fn last_synced(client: &Client, save: &LocalSave) -> Option<Synced> {
    files::read_json(&state_file(client, save).ok()?)
}

fn mark(v: &SaveVersion) -> Synced {
    Synced { revision: v.revision, sha256: v.sha256.clone() }
}

pub fn synchronize(
    client: &Client,
    cancel: &Cancel,
    save: &LocalSave,
    mode: Mode,
    playing: &dyn Fn() -> bool,
) -> Result<Outcome, Error> {
    let _turn = TURN.lock().unwrap_or_else(|e| e.into_inner());
    if playing() {
        return Err(Error::Local("close the game before synchronising".into()));
    }
    let state = state_file(client, save)?;
    let local = save.read()?;
    let head = if save.slot == 0 {
        client.save_head(cancel, 0)?.head
    } else {
        // A server that knows only one game would take this one for that.
        let Some(all) = client.save_slots(cancel)? else { return Ok(Outcome::NothingToSync) };
        all.slots.into_iter().find(|s| s.slot == save.slot).map(|s| s.head)
    };
    let last: Option<Synced> = files::read_json(&state);
    let head_mark = head.as_ref().map(mark);
    let mut action = decide(local.as_ref().map(|l| l.sha256.as_str()), last.as_ref(), head_mark.as_ref());

    match (mode, action) {
        (Mode::Manual, Action::ClearedOnline) => action = Action::Upload { base: None },
        // The choice holds only for the revision the player was looking at.
        (Mode::KeepLocal { seen }, Action::Conflict) if head_mark.as_ref().is_some_and(|h| h.revision == seen) => {
            action = Action::Upload { base: Some(seen) }
        }
        (Mode::KeepOnline { seen }, Action::Conflict) if head_mark.as_ref().is_some_and(|h| h.revision == seen) => {
            action = Action::Download
        }
        (Mode::KeepOnline { seen }, Action::Upload { base: Some(base) }) if base == seen => action = Action::Download,
        _ => {}
    }
    if let (Action::Upload { base: Some(_) } | Action::Conflict, Some(l), Some(h)) = (action, &local, &head) {
        let anew = matches!(mode, Mode::Automatic | Mode::Manual) && action != Action::Conflict && !l.summary.covers(&h.summary);
        if anew || mode == Mode::KeepBoth {
            return Ok(Outcome::StartedAnew { local: Box::new(l.summary.clone()), online: Box::new(h.clone()) });
        }
    }

    let (outcome, agreed) = match (action, local, head) {
        (Action::InSync, _, Some(v)) => (Outcome::InSync(v.clone()), v),
        (Action::Upload { base }, Some(l), _) => {
            let request = UploadSaveRequest {
                base_revision: base,
                sdata: BASE64_STANDARD.encode(&l.sdata),
                param_sfo: l.sfo.as_ref().map(|b| BASE64_STANDARD.encode(for_edition(b.clone(), ACCOUNT_EDITION))),
                resolves_conflict: matches!(mode, Mode::KeepLocal { .. }),
            };
            match client.upload_save(cancel, save.slot, &request) {
                Ok(v) => (Outcome::Uploaded(v.clone()), v),
                // Another device was faster.
                Err(Error::Conflict(c)) => {
                    return Ok(Outcome::Conflict { local: Box::new(l.summary), online: Box::new(c.remote) })
                }
                Err(e) => return Err(e),
            }
        }
        (Action::Download, l, Some(v)) => {
            let content = client.save_content(cancel, save.slot, v.revision)?;
            save.replace(&content, l.as_ref().map(|l| l.sha256.as_str()), playing)?;
            (Outcome::Downloaded(content.version.clone()), content.version)
        }
        (Action::Conflict, Some(l), Some(v)) => {
            return Ok(Outcome::Conflict { local: Box::new(l.summary), online: Box::new(v) })
        }
        (Action::ClearedOnline, ..) => return Ok(Outcome::ClearedOnline),
        _ => return Ok(Outcome::NothingToSync),
    };
    files::write_json(&state, &mark(&agreed))?;
    Ok(outcome)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_save_belongs_to_the_folder_of_its_edition() {
        let sfo = |id: &str| [b"\0PSF....Sonic the Hedgehog 4\0".as_slice(), id.as_bytes(), b"_0\0\0\0NPEB00153 stays"].concat();
        for id in ["NPUB30127", "NPJB00035", "NPHB00187", "NPEB00153"] {
            assert_eq!(for_edition(sfo("NPEB00153"), id), sfo(id));
            assert_eq!(for_edition(sfo(id), ACCOUNT_EDITION), sfo("NPEB00153"));
            let save = LocalSave { slot: 0, dir: format!("a/savedata/{id}_0").into(), backups: PathBuf::new() };
            assert_eq!(save.title_id(), id);
        }
        assert_eq!(for_edition(b"\0PSF".to_vec(), "NPUB30127"), b"\0PSF");
    }

    #[test]
    fn decisions() {
        let at = |revision, sha: &str| Synced { revision, sha256: sha.into() };
        let (r1, r2) = (at(1, "a"), at(2, "b"));
        let t = |l, last, head, want| assert_eq!(decide(l, last, head), want, "{l:?} {last:?} {head:?}");
        t(None, None, None, Action::Nothing);
        t(None, None, Some(&r1), Action::Download);
        t(Some("a"), None, None, Action::Upload { base: None });
        t(Some("a"), None, Some(&r1), Action::InSync);
        t(Some("x"), None, Some(&r1), Action::Conflict);
        t(Some("a"), Some(&r1), Some(&r1), Action::InSync);
        t(Some("x"), Some(&r1), Some(&r1), Action::Upload { base: Some(1) });
        t(Some("a"), Some(&r1), Some(&r2), Action::Download);
        t(Some("x"), Some(&r1), Some(&r2), Action::Conflict);
        t(Some("b"), Some(&r1), Some(&r2), Action::InSync);
        t(Some("a"), Some(&r1), None, Action::ClearedOnline);
        // History deleted and restarted elsewhere: same number, other content.
        t(Some("x"), Some(&r1), Some(&at(1, "z")), Action::Conflict);
    }
}
