//! RetroAchievements Connect client.
//!
//! Sonic 4 Episode I on PlayStation 3 is catalogued as game 42286 and currently
//! has no achievement set. Local PS3 trophies stay independent. This module
//! never maps Wii/Xbox achievements onto the PS3 trophy IDs and never awards
//! a remote achievement from a local unlock.

use serde::{Deserialize, Serialize};
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::Duration;

pub const PS3_GAME_ID: u32 = 42286;
pub const WII_GAME_ID: u32 = 4040;
const CONNECT_URL: &str = "https://retroachievements.org/dorequest.php";

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct RaSession {
    pub username: String,
    pub token: String,
    pub score: u32,
    pub softcore_score: u32,
}

#[derive(Debug, Clone, Default)]
pub struct RaGameStatus {
    pub game_id: u32,
    pub title: String,
    pub achievement_count: u32,
    pub supported: bool,
    pub message: String,
}

#[derive(Debug, Clone, Default)]
pub struct RaSnapshot {
    pub session: Option<RaSession>,
    pub game: RaGameStatus,
    pub last_error: Option<String>,
}

fn session_path(config_dir: &Path) -> PathBuf {
    config_dir.join("retroachievements.json")
}

pub fn load_session(config_dir: &Path) -> Option<RaSession> {
    let text = fs::read_to_string(session_path(config_dir)).ok()?;
    let session: RaSession = serde_json::from_str(&text).ok()?;
    if session.username.is_empty() || session.token.is_empty() {
        None
    } else {
        Some(session)
    }
}

pub fn save_session(config_dir: &Path, session: &RaSession) -> Result<(), String> {
    fs::create_dir_all(config_dir).map_err(|e| e.to_string())?;
    let path = session_path(config_dir);
    let tmp = path.with_extension("json.tmp");
    let body = serde_json::to_string_pretty(session).map_err(|e| e.to_string())?;
    {
        let mut f = fs::File::create(&tmp).map_err(|e| e.to_string())?;
        f.write_all(body.as_bytes()).map_err(|e| e.to_string())?;
        f.sync_all().map_err(|e| e.to_string())?;
    }
    fs::rename(&tmp, &path).map_err(|e| e.to_string())?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let _ = fs::set_permissions(&path, fs::Permissions::from_mode(0o600));
    }
    Ok(())
}

pub fn clear_session(config_dir: &Path) {
    let _ = fs::remove_file(session_path(config_dir));
}

fn agent() -> ureq::Agent {
    ureq::AgentBuilder::new()
        .timeout(Duration::from_secs(12))
        .user_agent("Sonic4RecompLauncher/0.9")
        .build()
}

fn post_form(pairs: &[(&str, &str)]) -> Result<serde_json::Value, String> {
    let response = agent()
        .post(CONNECT_URL)
        .send_form(pairs)
        .map_err(|e| e.to_string())?;
    let text = response.into_string().map_err(|e| e.to_string())?;
    serde_json::from_str(&text).map_err(|e| e.to_string())
}

pub fn login(username: &str, password: &str) -> Result<RaSession, String> {
    if username.trim().is_empty() || password.is_empty() {
        return Err("missing credentials".into());
    }
    let value = post_form(&[("r", "login2"), ("u", username.trim()), ("p", password)])?;
    let ok = value.get("Success").and_then(|v| v.as_bool()).unwrap_or(false);
    if !ok {
        let err = value
            .get("Error")
            .and_then(|v| v.as_str())
            .unwrap_or("authentication failed");
        return Err(err.to_string());
    }
    let token = value
        .get("Token")
        .and_then(|v| v.as_str())
        .unwrap_or("")
        .to_string();
    if token.is_empty() {
        return Err("authentication failed".into());
    }
    Ok(RaSession {
        username: value
            .get("User")
            .and_then(|v| v.as_str())
            .unwrap_or(username)
            .to_string(),
        token,
        score: value.get("Score").and_then(|v| v.as_u64()).unwrap_or(0) as u32,
        softcore_score: value
            .get("SoftcoreScore")
            .and_then(|v| v.as_u64())
            .unwrap_or(0) as u32,
    })
}

pub fn fetch_ps3_set(session: Option<&RaSession>) -> Result<RaGameStatus, String> {
    let mut pairs = vec![("r", "achievementsets"), ("g", "42286")];
    let user;
    let token;
    if let Some(s) = session {
        user = s.username.clone();
        token = s.token.clone();
        pairs.push(("u", user.as_str()));
        pairs.push(("t", token.as_str()));
    }
    let value = post_form(&pairs)?;
    let title = value
        .get("Title")
        .and_then(|v| v.as_str())
        .unwrap_or("Sonic the Hedgehog 4: Episode I")
        .to_string();
    let mut count = 0u32;
    if let Some(sets) = value.get("Sets").and_then(|v| v.as_array()) {
        for set in sets {
            if let Some(achs) = set.get("Achievements").and_then(|v| v.as_array()) {
                count += achs.len() as u32;
            }
        }
    }
    if count == 0 {
        if let Some(achs) = value.get("Achievements").and_then(|v| v.as_array()) {
            count = achs.len() as u32;
        }
    }
    Ok(RaGameStatus {
        game_id: PS3_GAME_ID,
        title,
        achievement_count: count,
        supported: count > 0,
        message: if count == 0 {
            "ps3-set-empty".into()
        } else {
            "ps3-set-ready".into()
        },
    })
}

/// Local trophy IDs must never be submitted as RetroAchievements unlocks
/// unless a verified PS3 set exists and a later mapping is approved.
pub fn local_unlock_may_sync_to_ra() -> bool {
    false
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn never_maps_local_trophies_onto_retroachievements() {
        assert!(!local_unlock_may_sync_to_ra());
        assert_eq!(PS3_GAME_ID, 42286);
        assert_ne!(PS3_GAME_ID, WII_GAME_ID);
    }

    #[test]
    fn session_roundtrip_does_not_store_password() {
        let dir = std::env::temp_dir().join("s4-ra-session-test");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let session = RaSession {
            username: "player".into(),
            token: "token-value".into(),
            score: 10,
            softcore_score: 4,
        };
        save_session(&dir, &session).unwrap();
        let text = fs::read_to_string(session_path(&dir)).unwrap();
        assert!(!text.to_ascii_lowercase().contains("password"));
        let loaded = load_session(&dir).unwrap();
        assert_eq!(loaded.username, "player");
        clear_session(&dir);
        assert!(load_session(&dir).is_none());
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn login_rejects_empty_credentials_without_network() {
        assert!(login("", "x").is_err());
        assert!(login("user", "").is_err());
    }
}
