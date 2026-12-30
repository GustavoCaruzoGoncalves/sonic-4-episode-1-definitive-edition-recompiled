//! The last answers seen, so the screens have something to show without a connection.

use crate::files;
use crate::http::Client;
use serde::{de::DeserializeOwned, Deserialize, Serialize};
use std::path::PathBuf;

#[derive(Serialize, Deserialize)]
pub struct Cached<T> {
    pub saved_at: chrono::DateTime<chrono::Utc>,
    pub value: T,
}

/// Private entries belong to the signed-in account and go away with the session.
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Scope {
    Public,
    Private,
}

fn file(client: &Client, scope: Scope, name: &str) -> Option<PathBuf> {
    debug_assert!(name.bytes().all(|b| b.is_ascii_lowercase() || b == b'_'));
    let dir = client.data_dir().join("cache");
    Some(match scope {
        Scope::Public => dir.join(format!("{name}.json")),
        Scope::Private => dir.join("account").join(client.session()?.user.id.to_string()).join(format!("{name}.json")),
    })
}

pub fn put<T: Serialize>(client: &Client, scope: Scope, name: &str, value: &T) {
    if let Some(file) = file(client, scope, name) {
        let _ = files::write_json(&file, &serde_json::json!({ "saved_at": chrono::Utc::now(), "value": value }));
    }
}

pub fn get<T: DeserializeOwned>(client: &Client, scope: Scope, name: &str) -> Option<Cached<T>> {
    files::read_json(&file(client, scope, name)?)
}

pub(crate) fn clear_private(client: &Client) {
    clear_private_in(client.data_dir());
}

pub(crate) fn clear_private_in(dir: &std::path::Path) {
    let _ = std::fs::remove_dir_all(dir.join("cache").join("account"));
}
