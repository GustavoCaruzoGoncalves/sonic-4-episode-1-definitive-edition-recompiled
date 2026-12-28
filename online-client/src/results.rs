//! Results on their way to the rankings.
//!
//! Each one is a small file until the server answers, so a lost connection, a crash or a closed
//! game loses nothing. The game and the launcher may both send the same file: the server knows
//! each result by its ID. A result belongs to the account that was signed in when it was made.

use crate::files;
use crate::http::{Client, Error};
use crate::task::Cancel;
use sonic4_online_contracts::api::*;
use sonic4_online_contracts::rankings::MAX_BATCH;
use std::path::{Path, PathBuf};
use uuid::Uuid;

fn folder(client: &Client, user: Uuid) -> PathBuf {
    client.data_dir().join("results").join(user.to_string())
}

/// Oldest first: the names start with the time.
fn waiting(dir: &Path) -> Vec<PathBuf> {
    let mut found: Vec<PathBuf> = std::fs::read_dir(dir)
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e == "json"))
        .collect();
    found.sort();
    found
}

/// Keeps the result on this device. `SignedOut` when there is no account to give it to.
pub fn keep(client: &Client, result: &StageResult) -> Result<(), Error> {
    let user = client.session().ok_or(Error::SignedOut)?.user.id;
    let name = format!("{:015}-{}.json", result.achieved_at.max(0), result.id.simple());
    Ok(files::write_json(&folder(client, user).join(name), result)?)
}

/// Results of the signed-in account that the server has not confirmed, oldest first.
pub fn pending(client: &Client) -> Vec<StageResult> {
    let Some(session) = client.session() else { return vec![] };
    waiting(&folder(client, session.user.id)).iter().filter_map(|p| files::read_json(p)).collect()
}

/// Sends what is waiting. A file goes away only after the server answered for it.
pub fn send_pending(client: &Client, cancel: &Cancel) -> Result<SubmitResultsResponse, Error> {
    let mut all = SubmitResultsResponse { results: vec![], unlocked: vec![] };
    let Some(session) = client.session() else { return Err(Error::SignedOut) };
    let dir = folder(client, session.user.id);
    let mut batch: Vec<(PathBuf, StageResult)> = Vec::new();
    for file in waiting(&dir) {
        match files::read_json(&file) {
            Some(result) => batch.push((file, result)),
            // Unreadable: it can never be sent. Set aside, not deleted.
            None => set_aside(&file),
        }
    }
    let mut size = MAX_BATCH;
    while !batch.is_empty() {
        let part = &batch[..size.min(batch.len())];
        match client.submit_results(cancel, part.iter().map(|(_, r)| r.clone()).collect()) {
            Ok(answer) => {
                for (file, result) in part {
                    if answer.results.iter().any(|o| o.id == result.id) {
                        let _ = std::fs::remove_file(file);
                    }
                }
                let sent = part.len();
                batch.drain(..sent);
                all.results.extend(answer.results);
                all.unlocked.extend(answer.unlocked);
            }
            // The server cannot read one of them: find it, and let the others through.
            Err(Error::Refused { status: 400 | 422, .. }) if part.len() > 1 => size = 1,
            Err(Error::Refused { status: 400 | 422, .. }) => {
                set_aside(&part[0].0);
                batch.remove(0);
            }
            Err(e) => return Err(e),
        }
    }
    Ok(all)
}

fn set_aside(file: &Path) {
    let _ = std::fs::rename(file, file.with_extension("refused"));
}
