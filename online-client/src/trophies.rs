//! The achievements of the player as the game keeps them (`sceNpTrophy.c`): one small file, read
//! when the game starts.
//!
//! The account knows what was earned on other devices. Unless that is written here too, the game
//! takes those achievements for locked and gives them again.

use crate::files;
use serde_json::{json, Value};
use sonic4_online_contracts::achievements::COMM_ID;
use sonic4_online_contracts::api::{AchievementList, UnlockClaim};
use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};

fn file(user_data: &Path) -> PathBuf {
    user_data.join("trophies").join(format!("{COMM_ID}.json"))
}

fn read_one(path: &Path) -> Option<BTreeMap<u32, u64>> {
    let all: Value = files::read_json(path)?;
    let list = all.get("trophies")?.as_array()?;
    Some(list.iter().filter_map(|t| Some((u32::try_from(t.get("id")?.as_u64()?).ok()?, t.get("timestamp").and_then(Value::as_u64).unwrap_or(0)))).collect())
}

/// Achievement and Unix time. Tries the files in the order the game does.
/// `user_data`: the folder with `trophies` in it.
pub fn read(user_data: &Path) -> BTreeMap<u32, u64> {
    let main = file(user_data);
    let rich = main.with_file_name(format!("{COMM_ID}.achievements.json"));
    let backup = main.with_file_name(format!("{COMM_ID}.json.bak"));
    [main, rich, backup].iter().find_map(|p| read_one(p)).unwrap_or_default()
}

/// Achievements that came from an account and were not earned here. Kept apart: the game rewrites its own files.
fn brought_file(user_data: &Path) -> PathBuf {
    file(user_data).with_file_name(format!("{COMM_ID}.account.json"))
}

fn brought(user_data: &Path) -> BTreeSet<u32> {
    files::read_json(&brought_file(user_data)).unwrap_or_default()
}

/// Call before the game or the launcher takes these over from the account.
pub fn mark_brought(user_data: &Path, new: &[(u32, u64)]) -> std::io::Result<()> {
    let mut all = brought(user_data);
    all.extend(new.iter().map(|(id, _)| *id));
    files::write_json(&brought_file(user_data), &all)
}

/// What was earned on this device. What an account brought is left out, or it would pass to the next account that
/// signs in here.
pub fn claims(user_data: &Path) -> Vec<UnlockClaim> {
    let brought = brought(user_data);
    read(user_data).into_iter().filter(|(id, _)| !brought.contains(id)).map(|(id, at)| UnlockClaim { id, unlocked_at: at as i64 }).collect()
}

/// What the account has and this device lacks.
pub fn missing(user_data: &Path, account: &AchievementList) -> Vec<(u32, u64)> {
    let here = read(user_data);
    account
        .achievements
        .iter()
        .filter(|a| a.unlocked && !here.contains_key(&a.id))
        .map(|a| (a.id, a.unlocked_at.map_or(0, |t| t.timestamp().max(0) as u64)))
        .collect()
}

/// Gives this device the achievements of the account. Nothing is ever taken away. Only while the
/// game is closed: it writes the same file. Answers how many were new here.
pub fn bring(user_data: &Path, account: &AchievementList) -> std::io::Result<usize> {
    let new = missing(user_data, account);
    if new.is_empty() {
        return Ok(0);
    }
    mark_brought(user_data, &new)?;
    let mut all = read(user_data);
    all.extend(new.iter().copied());
    // One achievement per line: the game reads the file that way.
    let lines: Vec<String> = all.iter().map(|(id, at)| format!("    {{ \"id\": {id}, \"timestamp\": {at} }}")).collect();
    let main = file(user_data);
    files::write(&main, format!("{{\n  \"trophies\": [\n{}\n  ]\n}}\n", lines.join(",\n")).as_bytes())?;
    let rich: Vec<String> = all
        .iter()
        .map(|(id, at)| {
            let origin = if new.iter().any(|(n, _)| n == id) { "account" } else { "game" };
            format!("    {}", json!({ "id": id, "unlocked": true, "timestamp": at, "origin": origin }))
        })
        .collect();
    let text = format!(
        "{{\n  \"format_version\": 1,\n  \"comm_id\": \"{COMM_ID}\",\n  \"set_version\": \"\",\n  \"trophies\": [\n{}\n  ],\n  \"sync\": {{ \"retroachievements\": {{ \"supported\": false }} }}\n}}\n",
        rich.join(",\n")
    );
    files::write(&main.with_file_name(format!("{COMM_ID}.achievements.json")), text.as_bytes())?;
    Ok(new.len())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_new_device_gets_what_the_account_has() {
        let dir = std::env::temp_dir().join(format!("s4tro_{}", uuid::Uuid::new_v4().simple()));
        let one = |id: u32, at: Option<&str>| json!({ "id": id, "grade": "B", "unlocked": at.is_some(), "unlocked_at": at, "recorded_at": at, "evidence": null, "server_verified": false, "progress": null, "target": null });
        let list: AchievementList = serde_json::from_value(json!({
            "set_id": COMM_ID, "unlocked": 2, "total": 3,
            "achievements": [one(0, Some("2026-01-01T00:00:00Z")), one(1, None), one(6, Some("2026-01-02T00:00:00Z"))]
        }))
        .unwrap();
        assert_eq!(bring(&dir, &list).unwrap(), 2);
        assert_eq!(read(&dir), BTreeMap::from([(0, 1_767_225_600), (6, 1_767_312_000)]));
        assert_eq!(bring(&dir, &list).unwrap(), 0);
        // Its own date and its own achievement stay.
        std::fs::write(file(&dir), "{\n  \"trophies\": [\n    { \"id\": 0, \"timestamp\": 5 },\n    { \"id\": 1, \"timestamp\": 7 }\n  ]\n}\n").unwrap();
        assert_eq!(bring(&dir, &list).unwrap(), 1);
        assert_eq!(read(&dir), BTreeMap::from([(0, 5), (1, 7), (6, 1_767_312_000)]));
        // Only what was earned here goes to an account.
        assert_eq!(claims(&dir).iter().map(|c| c.id).collect::<Vec<_>>(), [1]);
        // The parser of the game reads line by line.
        let text = std::fs::read_to_string(file(&dir)).unwrap();
        assert_eq!(text.lines().filter(|l| l.contains("\"id\": ") && l.contains("\"timestamp\": ")).count(), 3);
        std::fs::remove_dir_all(dir).unwrap();
    }
}
