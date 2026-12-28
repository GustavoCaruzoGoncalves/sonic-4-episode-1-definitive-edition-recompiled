//! `include/sonic4_online.h`: the shared client behind a few C functions, for the game.
//!
//! The game's threads only leave a message here. One thread keeps and sends results; each
//! ranking request has its own short-lived thread, as in the launchers.

use sonic4_online_client::contracts::api::*;
use sonic4_online_client::task::{Cancel, Task};
use sonic4_online_client::{results, uuid::Uuid, Client, Error};
use std::collections::HashMap;
use std::ffi::{c_char, c_int, CStr};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::mpsc::{channel, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex, MutexGuard, OnceLock};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

const ABI: u32 = 1;
const ROWS: usize = 32;
const FIRST_RETRY: Duration = Duration::from_secs(20);
const LAST_RETRY: Duration = Duration::from_secs(300);

#[repr(C)]
#[derive(Clone, Copy)]
pub struct GameResult {
    pub stage: u32,
    pub metric: u32,
    pub value: u32,
    pub time_frames: u32,
    pub super_sonic: u32,
    pub abilities: u32,
    pub tag: u32,
    pub has_parts: u32,
    pub base: u32,
    pub ring_bonus: u32,
    pub time_bonus: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Row {
    pub position: u32,
    pub rank: u32,
    pub value: u32,
    pub super_sonic: u32,
    pub tag: u32,
    pub mine: u32,
    pub achieved_ms: u64,
    pub name: [u8; 24],
}

const EMPTY: Row = Row { position: 0, rank: 0, value: 0, super_sonic: 0, tag: 0, mine: 0, achieved_ms: 0, name: [0; 24] };

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Answer {
    pub status: u32,
    pub rank: u32,
    pub players: u32,
    pub count: u32,
    pub rows: [Row; ROWS],
}

#[derive(Clone, Copy)]
#[repr(u32)]
enum Status {
    Ok = 0,
    NotBest = 1,
    Offline = 2,
    SignedOut = 3,
    Refused = 4,
}

fn answer(status: Status) -> Answer {
    Answer { status: status as u32, rank: 0, players: 0, count: 0, rows: [EMPTY; ROWS] }
}

struct Bridge {
    client: Arc<Client>,
    game_version: String,
    results: Sender<StageResult>,
    requests: Mutex<(i32, HashMap<i32, Task<Answer>>)>,
}

static BRIDGE: OnceLock<Bridge> = OnceLock::new();

fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

/// A panic must not cross into C.
fn guard<T>(fallback: T, work: impl FnOnce() -> Option<T>) -> T {
    catch_unwind(AssertUnwindSafe(work)).ok().flatten().unwrap_or(fallback)
}

fn now_ms() -> i64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_millis() as i64)
}

impl Bridge {
    fn result(&self, r: &GameResult, source: ResultSource) -> Option<StageResult> {
        Some(StageResult {
            id: Uuid::new_v4(),
            stage: u8::try_from(r.stage).ok()?,
            source,
            metric: if r.metric == 0 { Metric::Time } else { Metric::Score },
            value: r.value,
            super_sonic: r.super_sonic != 0,
            time_frames: (r.time_frames > 0).then_some(r.time_frames),
            parts: (r.has_parts != 0).then_some(ScoreParts { base: r.base, ring_bonus: r.ring_bonus, time_bonus: r.time_bonus }),
            abilities: r.abilities as u8,
            tag: r.tag as u8,
            achieved_at: now_ms(),
            game_version: self.game_version.clone(),
        })
    }

    fn ask(&self, work: impl FnOnce(&Client, &Cancel) -> Result<Answer, Error> + Send + 'static) -> c_int {
        let client = self.client.clone();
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

/// Keeps new results and sends what is waiting, now or when the connection returns.
fn deliver(client: Arc<Client>) -> Sender<StageResult> {
    let (sender, inbox) = channel::<StageResult>();
    let work = move || {
        let mut retry = FIRST_RETRY;
        let mut wait = Duration::from_secs(5); // what earlier games left; the game starts first
        loop {
            match inbox.recv_timeout(wait) {
                Ok(result) => {
                    match results::keep(&client, &result) {
                        Ok(()) => eprintln!("[online] stage {} {} {} kept, sending", result.stage, result.metric.as_str(), result.value),
                        Err(e) => eprintln!("[online] result not kept: {e}"),
                    }
                    (retry, wait) = (FIRST_RETRY, Duration::from_millis(200));
                    continue; // several results of one act travel together
                }
                Err(RecvTimeoutError::Timeout) => {}
                Err(RecvTimeoutError::Disconnected) => return,
            }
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
    };
    let _ = std::thread::Builder::new().name("online-results".into()).spawn(work);
    sender
}

fn upload(client: &Client, cancel: &Cancel, result: StageResult) -> Result<Answer, Error> {
    let sent = client.submit_results(cancel, vec![result])?;
    let Some(outcome) = sent.results.first() else { return Ok(answer(Status::Refused)) };
    eprintln!("[online] ranking upload: {} rank {:?}", outcome.status.as_str(), outcome.rank);
    let status = match outcome.status {
        ResultStatus::Rejected => Status::Refused,
        ResultStatus::Accepted if outcome.personal_best => Status::Ok,
        // Registered, without a new place. The game takes this as a completed upload.
        _ => Status::NotBest,
    };
    Ok(Answer { rank: outcome.rank.unwrap_or(0) as u32, ..answer(status) })
}

fn row(e: &RankingEntry) -> Row {
    let mut name = [0u8; 24];
    for (to, from) in name[..23].iter_mut().zip(e.username.bytes()) {
        *to = from;
    }
    Row {
        position: e.position as u32,
        rank: e.rank as u32,
        value: u32::try_from(e.value).unwrap_or(u32::MAX),
        super_sonic: e.super_sonic.into(),
        tag: e.tag.into(),
        mine: e.mine.into(),
        achieved_ms: e.achieved_at.timestamp_millis().max(0) as u64,
        name,
    }
}

fn listing<'a>(players: u64, entries: impl Iterator<Item = &'a RankingEntry>) -> Answer {
    let mut out = Answer { players: players as u32, ..answer(Status::Ok) };
    for e in entries.take(ROWS) {
        out.rows[out.count as usize] = row(e);
        out.count += 1;
    }
    out
}

unsafe fn text(p: *const c_char) -> Option<String> {
    if p.is_null() {
        return None;
    }
    CStr::from_ptr(p).to_str().ok().map(str::to_owned)
}

#[no_mangle]
pub extern "C" fn s4on_abi() -> u32 {
    ABI
}

/// # Safety
/// The arguments are NUL-terminated strings or null.
#[no_mangle]
pub unsafe extern "C" fn s4on_start(dir: *const c_char, server: *const c_char, game_version: *const c_char) -> c_int {
    guard(0, || {
        let (dir, server) = (text(dir)?, text(server)?);
        let game_version = text(game_version).unwrap_or_default();
        let bridge = BRIDGE.get_or_init(|| {
            let agent = format!("Sonic4Recompiled/{game_version} ({})", std::env::consts::OS);
            let client = Arc::new(Client::new(Some(&server), dir.into(), &agent));
            Bridge { results: deliver(client.clone()), client, game_version, requests: Mutex::default() }
        });
        Some(bridge.client.session().is_some().into())
    })
}

/// # Safety
/// `out` has room for `size` bytes.
#[no_mangle]
pub unsafe extern "C" fn s4on_name(out: *mut c_char, size: u32) -> c_int {
    guard(0, || {
        let name = BRIDGE.get()?.client.session()?.user.username;
        let n = name.len().min((size as usize).checked_sub(1)?);
        std::ptr::copy_nonoverlapping(name.as_ptr().cast(), out, n);
        *out.add(n) = 0;
        Some(1)
    })
}

/// # Safety
/// `result` points to a valid structure.
#[no_mangle]
pub unsafe extern "C" fn s4on_act_result(result: *const GameResult) {
    guard((), || {
        let bridge = BRIDGE.get()?;
        let _ = bridge.results.send(bridge.result(result.as_ref()?, ResultSource::ActResult)?);
        Some(())
    })
}

/// # Safety
/// `result` points to a valid structure.
#[no_mangle]
pub unsafe extern "C" fn s4on_upload(result: *const GameResult) -> c_int {
    guard(0, || {
        let bridge = BRIDGE.get()?;
        let result = bridge.result(result.as_ref()?, ResultSource::RankingUpload)?;
        Some(bridge.ask(move |client, cancel| upload(client, cancel, result)))
    })
}

#[no_mangle]
pub extern "C" fn s4on_ranking(board: u32, start: u32, count: u32) -> c_int {
    guard(0, || {
        let board = u16::try_from(board).ok()?;
        Some(BRIDGE.get()?.ask(move |client, cancel| {
            let page = client.ranking(cancel, board, start.max(1).into(), count.clamp(1, ROWS as u32).into())?;
            Ok(listing(page.board.players, page.entries.iter()))
        }))
    })
}

#[no_mangle]
pub extern "C" fn s4on_own_entry(board: u32) -> c_int {
    guard(0, || {
        let board = u16::try_from(board).ok()?;
        Some(BRIDGE.get()?.ask(move |client, cancel| {
            let page = client.ranking(cancel, board, 1, 1)?;
            Ok(listing(page.board.players, page.mine.iter()))
        }))
    })
}

/// # Safety
/// `out` points to an answer the caller owns, or is null.
#[no_mangle]
pub unsafe extern "C" fn s4on_poll(request: c_int, out: *mut Answer) -> c_int {
    guard(0, || {
        let mut requests = lock(&BRIDGE.get()?.requests);
        let done = match requests.1.get(&request) {
            Some(task) => task.poll()?,
            None => Err(Error::Cancelled),
        };
        requests.1.remove(&request);
        if let Some(out) = out.as_mut() {
            *out = done.unwrap_or_else(|_| answer(Status::Offline));
        }
        Some(1)
    })
}

/// Forgets the request; its answer is not needed any more.
#[no_mangle]
pub extern "C" fn s4on_drop(request: c_int) {
    guard((), || {
        lock(&BRIDGE.get()?.requests).1.remove(&request);
        Some(())
    })
}
