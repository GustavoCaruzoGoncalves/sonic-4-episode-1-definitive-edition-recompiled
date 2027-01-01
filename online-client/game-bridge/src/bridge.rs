//! Who is playing, and what happens for them in the background: results, presence, friends.

use crate::{answer, Answer, Status};
use sonic4_online_client::cache::{self, Scope};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::presence::Reporter;
use sonic4_online_client::profiles::Profiles;
use sonic4_online_client::task::{Cancel, Task};
use sonic4_online_client::slots::{self, Slots};
use sonic4_online_client::{results, trophies, Client, Error};
use std::collections::HashMap;
use std::ffi::c_int;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU32, Ordering};
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex, MutexGuard, OnceLock};
use std::time::{Duration, Instant};

const FIRST_RETRY: Duration = Duration::from_secs(20);
const LAST_RETRY: Duration = Duration::from_secs(300);
const FRIENDS_EVERY: Duration = Duration::from_secs(300);
/// The launcher may sign in or out while the game runs.
const LOOK_EVERY: Duration = Duration::from_secs(10);

pub enum Post {
    Result(Arc<Client>, Box<StageResult>),
    /// Another account: what earlier games left for it.
    Look,
}

pub struct Bridge {
    pub profiles: Profiles,
    pub server: String,
    pub agent: String,
    pub game_version: String,
    /// PS3_GAMEDATA_ROOT.
    pub gamedata: PathBuf,
    current: Mutex<(String, Arc<Client>)>,
    /// Grows when another save is the active one, or the account has achievements the game lacks.
    pub epoch: AtomicU32,
    pub post: Mutex<Sender<Post>>,
    pub requests: Mutex<(i32, HashMap<i32, Task<Answer>>)>,
    /// Stage on the screen, -1 for none.
    pub stage: AtomicI32,
    news: AtomicBool,
    pub friends: Mutex<Vec<String>>,
    /// Earned on other devices: number and Unix time.
    pub unlocked: Mutex<Vec<(u32, u64)>>,
}

pub static BRIDGE: OnceLock<Bridge> = OnceLock::new();

pub fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

impl Bridge {
    /// Once per process; later calls answer the one that runs.
    pub fn start(dir: PathBuf, server: String, game_version: String, gamedata: PathBuf) -> &'static Bridge {
        let mut inbox = None;
        let bridge = BRIDGE.get_or_init(|| {
            let agent = format!("Sonic4Recompiled/{game_version} ({})", std::env::consts::OS);
            let profiles = Profiles::new(dir);
            let id = profiles.active().id;
            let client = Arc::new(Client::new(Some(&server), profiles.dir(&id), &agent));
            let (post, receiver) = channel();
            inbox = Some(receiver);
            let friends = Mutex::new(known_friends(&client));
            Bridge {
                profiles,
                server,
                agent,
                game_version,
                current: Mutex::new((id, client)),
                epoch: AtomicU32::new(1),
                post: Mutex::new(post),
                requests: Mutex::default(),
                stage: AtomicI32::new(-1),
                news: AtomicBool::new(true),
                friends,
                gamedata,
                unlocked: Mutex::default(),
            }
        });
        if let Some(inbox) = inbox {
            let _ = std::thread::Builder::new().name("online-results".into()).spawn(move || deliver(bridge, inbox));
            let _ = std::thread::Builder::new().name("online-presence".into()).spawn(move || accompany(bridge));
        }
        bridge
    }

    pub fn client(&self) -> Arc<Client> {
        lock(&self.current).1.clone()
    }
    pub fn profile(&self) -> String {
        lock(&self.current).0.clone()
    }

    /// The registry or a session changed: take over the active profile. True when it is another.
    pub fn follow(&self) -> bool {
        let id = self.profiles.active().id;
        let other = {
            let mut current = lock(&self.current);
            let other = current.0 != id;
            if other {
                *current = (id.clone(), Arc::new(Client::new(Some(&self.server), self.profiles.dir(&id), &self.agent)));
            } else {
                current.1.reload();
            }
            other
        };
        if other {
            lock(&self.unlocked).clear();
            self.save_changed();
        }
        self.account_changed();
        other
    }

    /// The game reads its save and achievements from where they are now.
    pub fn save_changed(&self) {
        self.epoch.fetch_add(1, Ordering::SeqCst);
    }
    pub fn slots(&self, backups: &std::path::Path) -> Slots {
        // Set by whatever starts the game; the runtime names the save after the same edition.
        let title = std::env::var("PS3_NATIVE_CONTENT_ID").unwrap_or_else(|_| "NPEB00153".into());
        slots::of(&self.profile(), &self.profiles, &self.gamedata, backups, &title)
    }

    /// Tells the account what was earned here and learns what was earned elsewhere.
    fn exchange_achievements(&self, client: &Client) {
        let here = self.slots(std::path::Path::new("")).data;
        let Ok(list) = client.sync_achievements(&Cancel::default(), trophies::claims(&here)) else { return };
        cache::put(client, Scope::Private, "achievements", &list);
        let new = trophies::missing(&here, &list);
        if !new.is_empty() && *lock(&self.unlocked) != new {
            if let Err(e) = trophies::mark_brought(&here, &new) {
                return eprintln!("[online] achievements stay with the account: {e}");
            }
            eprintln!("[online] {} achievement(s) from other devices", new.len());
            *lock(&self.unlocked) = new;
            self.save_changed();
        }
    }

    pub fn account_changed(&self) {
        *lock(&self.friends) = known_friends(&self.client());
        self.news.store(true, Ordering::SeqCst);
        let _ = lock(&self.post).send(Post::Look);
    }

    pub fn keep_friends(&self, client: &Client, list: &FriendList) {
        cache::put(client, Scope::Private, "friends", list);
        if client.session().map(|s| s.user.id) == self.client().session().map(|s| s.user.id) {
            *lock(&self.friends) = names(list);
        }
    }

    pub fn ask(&self, work: impl FnOnce(&Client, &Cancel) -> Result<Answer, Error> + Send + 'static) -> c_int {
        let client = self.client();
        let task = Task::spawn(|| {}, move |cancel| {
            Ok(work(&client, cancel).unwrap_or_else(|e| {
                eprintln!("[online] ranking request: {e}");
                answer(match e {
                    Error::SignedOut => Status::SignedOut,
                    Error::Refused { .. } | Error::RateLimited { .. } => Status::Refused,
                    _ => Status::Offline,
                })
            }))
        });
        let mut requests = lock(&self.requests);
        requests.0 = requests.0.checked_add(1).unwrap_or(1);
        let id = requests.0;
        requests.1.insert(id, task);
        id
    }
}

fn names(list: &FriendList) -> Vec<String> {
    list.friends.iter().map(|f| f.player.username.clone()).collect()
}

fn known_friends(client: &Client) -> Vec<String> {
    cache::get::<FriendList>(client, Scope::Private, "friends").map(|c| names(&c.value)).unwrap_or_default()
}

/// Tells friends where the player is and keeps the list the game's own Friends ranking uses.
fn accompany(bridge: &'static Bridge) {
    let start = Instant::now() + Duration::from_secs(5); // the game starts first
    let mut reporter = Reporter::new(start);
    let (mut friends_at, mut look_at) = (start, start);
    loop {
        std::thread::sleep(Duration::from_secs(1));
        let now = Instant::now();
        if now < start {
            continue;
        }
        let client = bridge.client();
        if now >= look_at {
            look_at = now + LOOK_EVERY;
            if client.reload() {
                bridge.account_changed();
            }
        }
        if bridge.news.swap(false, Ordering::SeqCst) {
            reporter.again(now);
            friends_at = now;
            if client.session().is_some() {
                bridge.exchange_achievements(&client);
            }
        }
        reporter.see(u8::try_from(bridge.stage.load(Ordering::Relaxed)).ok(), now);
        if client.session().is_none() {
            continue;
        }
        if now >= friends_at {
            friends_at = now + FRIENDS_EVERY;
            if let Ok(list) = client.friends(&Cancel::default()) {
                bridge.keep_friends(&client, &list);
            }
        }
        if let Some(update) = reporter.due(now) {
            let answer = client.send_presence(&Cancel::default(), &update);
            reporter.sent(answer.ok().map(|a| a.shared), Instant::now());
        }
    }
}

/// Keeps new results and sends what is waiting, now or when the connection returns.
fn deliver(bridge: &'static Bridge, inbox: Receiver<Post>) {
    let mut retry = FIRST_RETRY;
    let mut wait = Duration::from_secs(5); // what earlier games left; the game starts first
    loop {
        match inbox.recv_timeout(wait) {
            Ok(Post::Result(client, result)) => {
                match results::keep(&client, &result) {
                    Ok(()) => eprintln!("[online] stage {} {} {} kept, sending", result.stage, result.metric.as_str(), result.value),
                    Err(e) => eprintln!("[online] result not kept: {e}"),
                }
                (retry, wait) = (FIRST_RETRY, Duration::from_millis(200));
                continue; // several results of one act travel together
            }
            Ok(Post::Look) => {
                (retry, wait) = (FIRST_RETRY, Duration::from_secs(2));
                continue;
            }
            Err(RecvTimeoutError::Timeout) => {}
            Err(RecvTimeoutError::Disconnected) => return,
        }
        let client = bridge.client();
        if results::pending(&client).is_empty() {
            wait = Duration::from_secs(3600);
            continue;
        }
        match results::send_pending(&client, &Cancel::default()) {
            Ok(sent) => {
                for r in &sent.results {
                    eprintln!(
                        "[online] result {}: {}{}{}", r.id, r.status.as_str(),
                        r.reason.as_ref().map(|w| format!(" ({w})")).unwrap_or_default(),
                        r.rank.map(|n| format!(", rank {n}")).unwrap_or_default(),
                    );
                }
                if !sent.unlocked.is_empty() {
                    eprintln!("[online] achievements confirmed by the server: {:?}", sent.unlocked);
                }
                wait = Duration::from_secs(3600);
            }
            Err(e) => {
                eprintln!("[online] results stay on this device for now: {e}");
                wait = match e {
                    Error::RateLimited { seconds } => Duration::from_secs(seconds.clamp(5, 900)),
                    _ => retry,
                };
                retry = (retry * 2).min(LAST_RETRY);
            }
        }
    }
}
