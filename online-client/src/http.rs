//! Transport: address, timeouts, retries, errors and session renewal.

use crate::session::{Installation, Session, Store};
use crate::task::Cancel;
use serde::{de::DeserializeOwned, Serialize};
use sonic4_online_contracts::api::{ErrorBody, RefreshRequest, SaveConflict, TokenPair};
use sonic4_online_contracts::API_PREFIX;
use std::collections::BTreeMap;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU8, Ordering};
use std::sync::{Mutex, MutexGuard};
use std::time::{Duration, Instant};

const MAX_RESPONSE: u64 = 8 * 1024 * 1024;
const ATTEMPTS: u32 = 3;
const FIRST_BACKOFF: Duration = Duration::from_millis(400);

#[derive(Debug, Clone)]
pub enum Error {
    /// No server address was set in this build or in the settings.
    NotConfigured,
    /// The server could not be reached, or did not answer in time.
    Offline(String),
    /// Nobody is signed in, or the session ended and signing in again is required.
    SignedOut,
    RateLimited { seconds: u64 },
    /// The account has progress this device has not seen.
    Conflict(Box<SaveConflict>),
    /// The server refused. `code` is stable; `fields` names what to correct in a form.
    Refused { status: u16, code: String, message: String, fields: BTreeMap<String, String> },
    /// A problem on this device, such as an unreadable file.
    Local(String),
    Cancelled,
}

impl std::fmt::Display for Error {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::NotConfigured => write!(f, "no online server is configured"),
            Self::Offline(why) => write!(f, "the server cannot be reached: {why}"),
            Self::SignedOut => write!(f, "sign in again"),
            Self::RateLimited { seconds } => write!(f, "too many requests; try again in {seconds} s"),
            Self::Conflict(c) => write!(f, "{}", c.message),
            Self::Refused { message, fields, .. } => {
                write!(f, "{message}")?;
                fields.iter().try_for_each(|(k, v)| write!(f, "; {k}: {v}"))
            }
            Self::Local(why) => write!(f, "{why}"),
            Self::Cancelled => write!(f, "cancelled"),
        }
    }
}
impl std::error::Error for Error {}

impl From<std::io::Error> for Error {
    fn from(e: std::io::Error) -> Self {
        Self::Local(e.to_string())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Connection {
    Unknown,
    Online,
    Offline,
}

/// Accepts `https://host[:port]`, or `http://` on this same machine for development.
pub fn normalize_server(url: &str) -> Result<String, &'static str> {
    let url = url.trim().trim_end_matches('/');
    let (secure, rest) = match (url.strip_prefix("https://"), url.strip_prefix("http://")) {
        (Some(rest), _) => (true, rest),
        (_, Some(rest)) => (false, rest),
        _ => return Err("the address must start with https://"),
    };
    if rest.is_empty() || rest.contains(['/', '@', '?', '#', ' ', '\\']) {
        return Err("use only the server address, such as https://api.example.com");
    }
    let host = if rest.starts_with('[') { rest } else { rest.split(':').next().unwrap_or("") };
    if !secure && host != "localhost" && host != "127.0.0.1" && !rest.starts_with("[::1]") {
        return Err("only https:// is accepted, except for a server on this device");
    }
    Ok(url.to_string())
}

pub struct Client {
    server: Option<String>,
    agent: ureq::Agent,
    pub(crate) store: Store,
    session: Mutex<Option<Session>>,
    /// Held during a renewal, so parallel calls do not spend the same refresh token twice.
    renewing: Mutex<()>,
    connection: AtomicU8,
}

pub(crate) struct Call<'a> {
    pub method: &'static str,
    pub path: &'a str,
    pub query: Vec<(&'static str, String)>,
    pub body: Option<Vec<u8>>,
    /// Safe to send twice.
    pub repeatable: bool,
}

fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

fn pause(length: Duration, cancel: &Cancel) -> Result<(), Error> {
    let end = Instant::now() + length;
    loop {
        if cancel.is_cancelled() {
            return Err(Error::Cancelled);
        }
        let left = end.saturating_duration_since(Instant::now());
        if left.is_zero() {
            return Ok(());
        }
        std::thread::sleep(left.min(Duration::from_millis(50)));
    }
}

/// 0.4 s, 0.8 s... plus up to half, so many launchers do not return at the same instant.
fn backoff(attempt: u32) -> Duration {
    let base = FIRST_BACKOFF * 2u32.pow(attempt);
    base + base.mul_f32(f32::from(uuid::Uuid::new_v4().as_bytes()[0]) / 510.0)
}

impl Client {
    /// `server` None or invalid keeps the client usable; every call answers `NotConfigured`.
    /// `dir` holds the session, the device identifiers and the cache.
    pub fn new(server: Option<&str>, dir: PathBuf, user_agent: &str) -> Self {
        let server = server.and_then(|s| normalize_server(s).ok());
        let agent = ureq::AgentBuilder::new()
            .timeout_connect(Duration::from_secs(8))
            .timeout(Duration::from_secs(25))
            .redirects(0)
            .user_agent(user_agent)
            .build();
        let store = Store::new(dir);
        let session = server.as_deref().and_then(|s| store.load(s));
        Self {
            server,
            agent,
            store,
            session: Mutex::new(session),
            renewing: Mutex::new(()),
            connection: AtomicU8::new(0),
        }
    }

    pub fn server(&self) -> Option<&str> {
        self.server.as_deref()
    }
    pub fn data_dir(&self) -> &Path {
        self.store.dir()
    }
    pub fn session(&self) -> Option<Session> {
        lock(&self.session).clone()
    }
    pub fn installation(&self) -> Result<Installation, Error> {
        Ok(self.store.installation()?)
    }
    /// Outcome of the latest attempt to reach the server.
    pub fn connection(&self) -> Connection {
        match self.connection.load(Ordering::Relaxed) {
            1 => Connection::Online,
            2 => Connection::Offline,
            _ => Connection::Unknown,
        }
    }

    pub(crate) fn set_session(&self, session: Session) -> Result<(), Error> {
        self.store.save(&session)?;
        *lock(&self.session) = Some(session);
        Ok(())
    }
    pub(crate) fn update_user(&self, user: sonic4_online_contracts::api::Me) -> Result<(), Error> {
        let mut guard = lock(&self.session);
        if let Some(s) = guard.as_mut().filter(|s| s.user.id == user.id) {
            s.user = user;
            self.store.save(s)?;
        }
        Ok(())
    }
    /// Forgets the session on this device, with everything cached for the account.
    pub fn forget_session(&self) {
        *lock(&self.session) = None;
        self.store.clear();
        crate::cache::clear_private(self);
    }

    /// Takes over what another program did with the session on this device: the launcher and
    /// the game share it. True when who is signed in changed.
    pub fn reload(&self) -> bool {
        let Some(server) = self.server.as_deref() else { return false };
        let _turn = lock(&self.renewing);
        let saved = self.store.load(server);
        let mut current = lock(&self.session);
        let id = |s: &Option<Session>| s.as_ref().map(|s| s.user.id);
        let changed = id(&saved) != id(&current);
        // Newer tokens are found when they are needed.
        if changed {
            *current = saved;
        }
        changed
    }

    fn token(&self) -> Option<String> {
        lock(&self.session).as_ref().map(|s| s.tokens.access_token.clone())
    }

    /// One exchange, without retries.
    fn exchange(&self, call: &Call, token: Option<&str>) -> Result<Vec<u8>, Error> {
        let server = self.server.as_deref().ok_or(Error::NotConfigured)?;
        let mut request = self.agent.request(call.method, &format!("{server}{API_PREFIX}{}", call.path));
        for (key, value) in &call.query {
            request = request.query(key, value);
        }
        if let Some(token) = token {
            request = request.set("Authorization", &format!("Bearer {token}"));
        }
        let result = match &call.body {
            Some(body) => request.set("Content-Type", "application/json").send_bytes(body),
            None => request.call(),
        };
        let (status, response) = match result {
            Ok(r) => (r.status(), r),
            Err(ureq::Error::Status(status, r)) => (status, r),
            Err(ureq::Error::Transport(t)) => {
                self.connection.store(2, Ordering::Relaxed);
                return Err(Error::Offline(t.kind().to_string()));
            }
        };
        let retry_after = response.header("Retry-After").and_then(|v| v.parse().ok());
        let mut bytes = Vec::new();
        if let Err(e) = response.into_reader().take(MAX_RESPONSE + 1).read_to_end(&mut bytes) {
            self.connection.store(2, Ordering::Relaxed);
            return Err(Error::Offline(e.to_string()));
        }
        // Answers of the proxy while the API is down.
        if matches!(status, 502..=504) {
            self.connection.store(2, Ordering::Relaxed);
            return Err(Error::Offline(format!("HTTP {status}")));
        }
        self.connection.store(1, Ordering::Relaxed);
        if bytes.len() as u64 > MAX_RESPONSE {
            return Err(Error::Local("the answer is too large".into()));
        }
        match status {
            200..=299 => Ok(bytes),
            429 => Err(Error::RateLimited { seconds: retry_after.unwrap_or(60) }),
            409 if serde_json::from_slice::<SaveConflict>(&bytes).is_ok() => {
                Err(Error::Conflict(Box::new(serde_json::from_slice(&bytes).expect("checked above"))))
            }
            _ => {
                let body = serde_json::from_slice(&bytes).unwrap_or(ErrorBody {
                    code: format!("http_{status}"),
                    message: format!("unexpected answer (HTTP {status})"),
                    fields: BTreeMap::new(),
                });
                Err(Error::Refused { status, code: body.code, message: body.message, fields: body.fields })
            }
        }
    }

    fn attempt(&self, call: &Call, token: Option<&str>, cancel: &Cancel) -> Result<Vec<u8>, Error> {
        let attempts = if call.repeatable { ATTEMPTS } else { 1 };
        let mut n = 0;
        loop {
            if cancel.is_cancelled() {
                return Err(Error::Cancelled);
            }
            match self.exchange(call, token) {
                Err(Error::Offline(_)) if n + 1 < attempts => pause(backoff(n), cancel)?,
                other => return other,
            }
            n += 1;
        }
    }

    /// Sends the call with the session, if there is one, and renews an expired session once.
    pub(crate) fn send(&self, call: Call, cancel: &Cancel) -> Result<Vec<u8>, Error> {
        let token = self.token();
        match self.attempt(&call, token.as_deref(), cancel) {
            Err(e) if token.is_some() && token_refused(&e) => {
                let token = self.renew(token.as_deref().unwrap_or_default(), cancel)?;
                match self.attempt(&call, Some(&token), cancel) {
                    Err(e) if token_refused(&e) => {
                        self.forget_session();
                        Err(Error::SignedOut)
                    }
                    other => other,
                }
            }
            other => other,
        }
    }

    /// Without the session, whoever is signed in.
    pub(crate) fn send_anonymous(&self, call: Call, cancel: &Cancel) -> Result<Vec<u8>, Error> {
        self.attempt(&call, None, cancel)
    }

    /// Like `send`, but answers `SignedOut` at once without a session.
    pub(crate) fn send_signed(&self, call: Call, cancel: &Cancel) -> Result<Vec<u8>, Error> {
        if self.server.is_none() {
            return Err(Error::NotConfigured);
        }
        if self.token().is_none() {
            return Err(Error::SignedOut);
        }
        self.send(call, cancel)
    }

    fn renew(&self, stale: &str, cancel: &Cancel) -> Result<String, Error> {
        let _turn = lock(&self.renewing);
        let _process = self.store.lock(&|| cancel.is_cancelled());
        let current = self.session().ok_or(Error::SignedOut)?;
        // Another thread, or another launcher window or the game, may have renewed it already.
        if current.tokens.access_token != stale {
            return Ok(current.tokens.access_token);
        }
        if let Some(saved) = self.server.as_deref().and_then(|s| self.store.load(s)) {
            if saved.user.id == current.user.id && saved.tokens.access_token != stale {
                let token = saved.tokens.access_token.clone();
                *lock(&self.session) = Some(saved);
                return Ok(token);
            }
        }
        let body = to_body(&RefreshRequest { refresh_token: current.tokens.refresh_token.clone() })?;
        // Never repeated: a refresh token used twice ends the session on purpose.
        let call = Call { method: "POST", path: "/auth/refresh", query: vec![], body: Some(body), repeatable: false };
        match self.attempt(&call, None, cancel) {
            Ok(bytes) => {
                let tokens: TokenPair = parse(&bytes)?;
                let token = tokens.access_token.clone();
                self.set_session(Session { tokens, ..current })?;
                Ok(token)
            }
            Err(Error::Refused { status: 400..=403, .. }) => {
                self.forget_session();
                Err(Error::SignedOut)
            }
            Err(other) => Err(other),
        }
    }
}

/// A wrong password is a 401 too, and says nothing about the session.
fn token_refused(e: &Error) -> bool {
    matches!(e, Error::Refused { status: 401, code, .. } if code == "invalid_token" || code == "not_signed_in")
}

pub(crate) fn to_body<T: Serialize>(value: &T) -> Result<Vec<u8>, Error> {
    serde_json::to_vec(value).map_err(|e| Error::Local(e.to_string()))
}

pub(crate) fn parse<T: DeserializeOwned>(bytes: &[u8]) -> Result<T, Error> {
    // 204 answers have no body; `()` is written as null.
    let bytes = if bytes.is_empty() { b"null" } else { bytes };
    serde_json::from_slice(bytes).map_err(|e| Error::Local(format!("unexpected answer: {e}")))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_https_or_this_machine() {
        assert_eq!(normalize_server(" https://api.example.com/ ").unwrap(), "https://api.example.com");
        assert!(normalize_server("http://127.0.0.1:8080").is_ok());
        assert!(normalize_server("http://localhost:8080").is_ok());
        for bad in [
            "http://api.example.com", "http://localhost.evil.com", "http://127.0.0.1@evil.com", "ftp://x",
            "https://", "https://a/b", "api.example.com", "http://127.0.0.1.evil.com",
        ] {
            assert!(normalize_server(bad).is_err(), "{bad}");
        }
    }

    #[test]
    fn unreachable_server_is_offline_after_retries_and_stops_when_cancelled() {
        let dir = std::env::temp_dir().join(uuid::Uuid::new_v4().to_string());
        let client = Client::new(Some("http://127.0.0.1:9"), dir, "test");
        let call = || Call { method: "GET", path: "/x", query: vec![], body: None, repeatable: true };
        let start = Instant::now();
        assert!(matches!(client.send(call(), &Cancel::default()), Err(Error::Offline(_))));
        assert!(start.elapsed() >= Duration::from_millis(1200), "it retried");
        assert_eq!(client.connection(), Connection::Offline);
        let cancel = Cancel::default();
        cancel.cancel();
        assert!(matches!(client.send(call(), &cancel), Err(Error::Cancelled)));
    }
}
