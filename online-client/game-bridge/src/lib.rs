//! `include/sonic4_online.h`: the shared client behind a few C functions, for the game.
//!
//! The game's threads only leave a message here. One thread keeps and sends results; each
//! ranking request has its own short-lived thread, as in the launchers.

mod bridge;
pub mod panel;

use bridge::{lock, Bridge, Post, BRIDGE};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::task::Cancel;
use sonic4_online_client::{profiles, uuid::Uuid, Client, Error};
use std::ffi::{c_char, c_int, CStr};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::Ordering;
use std::time::{SystemTime, UNIX_EPOCH};

const ABI: u32 = 2;
const ROWS: usize = 101;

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

/// A panic must not cross into C.
fn guard<T>(fallback: T, work: impl FnOnce() -> Option<T>) -> T {
    catch_unwind(AssertUnwindSafe(work)).ok().flatten().unwrap_or(fallback)
}

fn now_ms() -> i64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_millis() as i64)
}

fn result(bridge: &Bridge, r: &GameResult, source: ResultSource) -> Option<StageResult> {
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
        game_version: bridge.game_version.clone(),
    })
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
pub unsafe extern "C" fn s4on_start(dir: *const c_char, server: *const c_char, game_version: *const c_char, gamedata: *const c_char) -> c_int {
    guard(0, || {
        let (dir, server) = (text(dir)?, text(server)?);
        let game_version = text(game_version).unwrap_or_default();
        let bridge = Bridge::start(dir.into(), server, game_version, text(gamedata).unwrap_or_default().into());
        Some(bridge.client().session().is_some().into())
    })
}

unsafe fn give(value: &str, out: *mut c_char, size: u32) -> Option<()> {
    let n = value.len().min((size as usize).checked_sub(1)?);
    std::ptr::copy_nonoverlapping(value.as_ptr().cast(), out, n);
    *out.add(n) = 0;
    Some(())
}

/// # Safety
/// `out` has room for `size` bytes.
#[no_mangle]
pub unsafe extern "C" fn s4on_name(out: *mut c_char, size: u32) -> c_int {
    guard(0, || {
        give(&BRIDGE.get()?.client().session()?.user.username, out, size).map(|()| 1)
    })
}

/// # Safety
/// `result` points to a valid structure.
#[no_mangle]
pub unsafe extern "C" fn s4on_act_result(result: *const GameResult) {
    guard((), || {
        let bridge = BRIDGE.get()?;
        let result = self::result(bridge, result.as_ref()?, ResultSource::ActResult)?;
        let _ = lock(&bridge.post).send(Post::Result(bridge.client(), Box::new(result)));
        Some(())
    })
}

/// # Safety
/// `result` points to a valid structure.
#[no_mangle]
pub unsafe extern "C" fn s4on_upload(result: *const GameResult) -> c_int {
    guard(0, || {
        let bridge = BRIDGE.get()?;
        let result = self::result(bridge, result.as_ref()?, ResultSource::RankingUpload)?;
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

// ---- friends ----

/// The player and their friends, best first.
#[no_mangle]
pub extern "C" fn s4on_friends_ranking(board: u32) -> c_int {
    guard(0, || {
        let board = u16::try_from(board).ok()?;
        Some(BRIDGE.get()?.ask(move |client, cancel| {
            let page = client.friends_ranking(cancel, board)?;
            Ok(listing(page.board.players, page.entries.iter()))
        }))
    })
}

#[no_mangle]
pub extern "C" fn s4on_friend_count() -> u32 {
    guard(0, || Some(lock(&BRIDGE.get()?.friends).len() as u32))
}

/// # Safety
/// `out` has room for `size` bytes.
#[no_mangle]
pub unsafe extern "C" fn s4on_friend_name(index: u32, out: *mut c_char, size: u32) -> c_int {
    guard(0, || {
        let name = lock(&BRIDGE.get()?.friends).get(index as usize)?.clone();
        give(&name, out, size).map(|()| 1)
    })
}

/// The stage on the screen as the rankings count it, or -1.
#[no_mangle]
pub extern "C" fn s4on_stage(stage: c_int) {
    if let Some(bridge) = BRIDGE.get() {
        bridge.stage.store(stage, Ordering::Relaxed);
    }
}

/// Where the active profile keeps its trophies, below the folder of the game data: empty for
/// the first one. Answers a number that grows when that, the save or the list of
/// `s4on_unlocked` changes.
///
/// # Safety
/// `out` has room for `size` bytes.
#[no_mangle]
pub unsafe extern "C" fn s4on_profile(out: *mut c_char, size: u32) -> u32 {
    guard(0, || {
        let bridge = BRIDGE.get()?;
        let epoch = bridge.epoch.load(Ordering::SeqCst);
        let id = bridge.profile();
        give(&if id == profiles::MAIN { String::new() } else { format!("profiles/{id}") }, out, size)?;
        Some(epoch)
    })
}

/// The folder with the save in it, one of several per profile, below the same folder.
///
/// # Safety
/// `out` has room for `size` bytes.
#[no_mangle]
pub unsafe extern "C" fn s4on_save_path(out: *mut c_char, size: u32) -> c_int {
    guard(0, || {
        let bridge = BRIDGE.get()?;
        let slots = bridge.slots(std::path::Path::new(""));
        let folder = slots.save(slots.active()).dir;
        let below = folder.parent()?.strip_prefix(&bridge.gamedata).ok()?.to_str()?.replace('\\', "/");
        give(&below, out, size).map(|()| 1)
    })
}

/// Achievements of the account that this device lacked when it asked.
///
/// # Safety
/// `id` and `time` can be written.
#[no_mangle]
pub unsafe extern "C" fn s4on_unlocked(index: u32, id: *mut u32, time: *mut u64) -> c_int {
    guard(0, || {
        let one = *lock(&BRIDGE.get()?.unlocked).get(index as usize)?;
        (*id.as_mut()?, *time.as_mut()?) = one;
        Some(1)
    })
}

// ---- the panel ----

/// `description`: a file written by the launcher. The panel is there once `s4on_panel_state`
/// says so.
///
/// # Safety
/// A NUL-terminated string or null.
#[no_mangle]
pub unsafe extern "C" fn s4on_panel_start(description: *const c_char) {
    guard((), || {
        panel::start(BRIDGE.get()?, text(description)?.into());
        Some(())
    })
}
#[no_mangle]
pub extern "C" fn s4on_panel_open(reason: u32) {
    guard((), || Some(panel::post(panel::Event::Open(reason))))
}
#[no_mangle]
pub extern "C" fn s4on_panel_key(key: u32) {
    guard((), || Some(panel::post(panel::Event::Key(panel::Key::from(key)?))))
}
/// # Safety
/// A NUL-terminated string or null.
#[no_mangle]
pub unsafe extern "C" fn s4on_panel_text(typed: *const c_char) {
    guard((), || Some(panel::post(panel::Event::Text(text(typed)?))))
}
/// For a keyboard that shows the text itself: what is being written now. 0: nothing, 1: a text,
/// 2: a password, whose content is not told.
///
/// # Safety
/// `name` and `value` have room for `size` bytes each.
#[no_mangle]
pub unsafe extern "C" fn s4on_panel_field(name: *mut c_char, value: *mut c_char, size: u32) -> c_int {
    guard(0, || {
        let (what, now, secret) = panel::field()?;
        give(&what, name, size)?;
        give(&now, value, size)?;
        Some(if secret { 2 } else { 1 })
    })
}
#[no_mangle]
pub extern "C" fn s4on_panel_state() -> u32 {
    panel::state()
}
/// # Safety
/// `rgba`: 96x96 pixels, or null when the button has no picture.
#[no_mangle]
pub unsafe extern "C" fn s4on_panel_icon(which: u32, rgba: *const u8) {
    guard((), || {
        let picture = (!rgba.is_null()).then(|| std::slice::from_raw_parts(rgba, 96 * 96 * 4).to_vec());
        Some(panel::post(panel::Event::Icon(which, picture)))
    })
}
#[no_mangle]
pub extern "C" fn s4on_badge_width() -> u32 {
    panel::badge_width()
}
/// Copies the rows of the picture that changed. 0: nothing did.
///
/// # Safety
/// `picture` has room for S4ON_SHEET_W x S4ON_SHEET_H pixels.
#[no_mangle]
pub unsafe extern "C" fn s4on_sheet(picture: *mut u32) -> c_int {
    guard(0, || {
        if picture.is_null() {
            return None;
        }
        Some(panel::take_sheet(std::slice::from_raw_parts_mut(picture, panel::SHEET_W * panel::SHEET_H)).into())
    })
}
