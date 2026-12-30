//! The account, inside the game: sign in or create one, change to another, friends, privacy.
//!
//! A thread of its own does everything. It paints one picture, the sheet, which holds the badge
//! of the title screen and the panel; the game copies the rows that changed and passes the
//! buttons on. The words and the player's own pictures come from the launcher's description.

mod canvas;
mod pages;
mod view;

use crate::bridge::{lock, Bridge};
use serde::Deserialize;
use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::mpsc::{channel, RecvTimeoutError, Sender, TryRecvError};
use std::sync::Mutex;
use std::time::Duration;

/* As in sonic4_online.h. */
pub const SHEET_W: usize = 1320;
pub const SHEET_H: usize = 1048;
const BADGE_Y: usize = 16;
const BADGE_H: usize = 126;
const PANEL_Y: usize = 146;
const PANEL_H: usize = 900;
const THERE: u32 = 1;
const OPEN: u32 = 2;
const TYPING: u32 = 4;
const SIGNED_IN: u32 = 8;
const ONLINE: u32 = 16;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Key {
    Up,
    Down,
    Left,
    Right,
    Confirm,
    Back,
    Delete,
    Shift,
    Done,
}

impl Key {
    pub fn from(n: u32) -> Option<Key> {
        use Key::*;
        [Up, Down, Left, Right, Confirm, Back, Delete, Shift, Done].get(n as usize).copied()
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Reason {
    Title,
    Rankings,
    /// The title is back with another profile: bring its progress.
    Changed,
}

pub enum Event {
    Open(u32),
    Key(Key),
    Text(String),
    Icon(u32, Option<Vec<u8>>),
    /// Something in the background finished.
    Wake,
}

/// What the launcher writes for the panel.
#[derive(Deserialize, Default, Clone)]
#[serde(default)]
pub struct Description {
    pub lang: String,
    pub words: HashMap<String, String>,
    /// data.cpk of the player's game.
    pub art: Option<PathBuf>,
    /// Where replaced saves are kept.
    pub backups: PathBuf,
    pub auto_sync: bool,
    pub device_name: String,
    pub launcher_version: String,
    /// False where the console's user decides the account.
    pub several: bool,
    /// The console user's name, and a file with their picture: width, height, RGBA.
    pub console_name: Option<String>,
    pub console_picture: Option<PathBuf>,
}

impl Description {
    pub fn t(&self, key: &str) -> String {
        self.words.get(key).cloned().unwrap_or_else(|| key.to_string())
    }
    pub fn tf(&self, key: &str, args: &[(&str, &str)]) -> String {
        args.iter().fold(self.t(key), |s, (name, value)| s.replace(&format!("{{{name}}}"), value))
    }
}

struct Sheet {
    px: Vec<u32>,
    dirty: Option<(usize, usize)>,
}

static STATE: AtomicU32 = AtomicU32::new(0);
/// Asked to open, and not yet in STATE.
static OPENING: AtomicU32 = AtomicU32::new(0);
static BADGE_WIDTH: AtomicU32 = AtomicU32::new(0);
/// Of the field being written: its name, what is in it, and whether it is a password.
static FIELD: Mutex<Option<(String, String, bool)>> = Mutex::new(None);
static SHEET: Mutex<Sheet> = Mutex::new(Sheet { px: Vec::new(), dirty: None });
static POST: Mutex<Option<Sender<Event>>> = Mutex::new(None);

pub fn state() -> u32 {
    let opening = OPENING.load(Ordering::SeqCst) > 0;
    STATE.load(Ordering::SeqCst) | if opening { OPEN } else { 0 }
}
pub fn field() -> Option<(String, String, bool)> {
    lock(&FIELD).clone()
}
pub fn badge_width() -> u32 {
    BADGE_WIDTH.load(Ordering::SeqCst)
}
pub fn post(event: Event) {
    if let Some(post) = &*lock(&POST) {
        // Shown as open at once, so the game does not go on in the meantime.
        if matches!(event, Event::Open(_)) {
            OPENING.fetch_add(1, Ordering::SeqCst);
        }
        if post.send(event).is_err() {
            OPENING.store(0, Ordering::SeqCst);
            STATE.store(0, Ordering::SeqCst);
        }
    }
}

#[cfg(switch)]
extern "C" {
    /// runtime/switch/online/nx_online.c
    fn nx_panel_thread();
}

/// Never waits for the painter: then it is the next frame's turn.
pub fn take_sheet(out: &mut [u32]) -> bool {
    let Ok(mut sheet) = SHEET.try_lock() else { return false };
    let Some((from, to)) = sheet.dirty.take() else { return false };
    let range = from * SHEET_W..to * SHEET_W;
    out[range.clone()].copy_from_slice(&sheet.px[range]);
    true
}

/// Puts a painted part in the sheet, row by row where it differs.
fn publish(c: &canvas::Canvas, at: usize, rows: std::ops::Range<i32>) {
    let mut row = vec![0u32; c.w as usize];
    let mut changed = Vec::new();
    // Only this thread writes, so reading in short turns is safe.
    for y in rows.start.max(0) as usize..rows.end.min(c.h) as usize {
        c.row(y as i32, &mut row);
        row.iter_mut().for_each(|p| *p = p.to_be());
        let start = (at + y) * SHEET_W;
        if lock(&SHEET).px[start..start + row.len()] != row[..] {
            changed.push((y, row.clone()));
        }
    }
    let (Some(first), Some(last)) = (changed.first(), changed.last()) else { return };
    let (first, last) = (at + first.0, at + last.0 + 1);
    let mut sheet = lock(&SHEET);
    for (y, row) in &changed {
        let start = (at + y) * SHEET_W;
        sheet.px[start..start + row.len()].copy_from_slice(row);
    }
    sheet.dirty = Some(sheet.dirty.map_or((first, last), |(a, b)| (a.min(first), b.max(last))));
}

pub fn start(bridge: &'static Bridge, description: PathBuf) {
    let (sender, inbox) = channel();
    {
        let mut post = lock(&POST);
        if post.is_some() {
            return;
        }
        *post = Some(sender.clone());
    }
    let work = move || {
        #[cfg(switch)]
        // SAFETY: only changes the thread that calls it.
        unsafe {
            nx_panel_thread()
        };
        let Some(d) = sonic4_online_client::files::read_json::<Description>(&description) else {
            eprintln!("[panel] {} not read; accounts stay in the launcher", description.display());
            return;
        };
        {
            let mut sheet = lock(&SHEET);
            sheet.px = vec![0; SHEET_W * SHEET_H];
            sheet.px[4 * SHEET_W..9 * SHEET_W].fill(u32::MAX);
            sheet.dirty = Some((0, SHEET_H));
        }
        let mut panel = pages::Panel::new(bridge, d.clone(), sender);
        let mut painter = view::Painter::new(d);
        let mut account = None;
        let mut opened = 0;
        loop {
            let now = panel.account();
            if account.as_ref() != Some(&now) || painter.icons_changed {
                publish(&painter.badge(&now, panel.online()), BADGE_Y, 0..BADGE_H as i32);
                BADGE_WIDTH.store(painter.badge_width, Ordering::SeqCst);
                account = Some(now);
                panel.look_again();
            }
            if panel.open {
                painter.panel(&mut panel);
            } else if painter.icons_changed {
                // Now, not when the player asks: it reads the game's pictures and draws many letters.
                panel.rehearse(|p| painter.panel(p));
            }
            let (parts, page) = painter.changed();
            parts.into_iter().for_each(|r| publish(page, PANEL_Y, r[1]..r[3]));
            painter.icons_changed = false;
            *lock(&FIELD) = panel.written();
            let flag = |on: bool, bit: u32| if on { bit } else { 0 };
            STATE.store(
                THERE | flag(panel.open, OPEN) | flag(panel.typing.is_some(), TYPING) | flag(panel.signed_in(), SIGNED_IN)
                    | flag(panel.online(), ONLINE),
                Ordering::SeqCst,
            );
            OPENING.fetch_sub(std::mem::take(&mut opened), Ordering::SeqCst);
            // Every key counts; the picture is painted once they are all in.
            let mut next = loop {
                match inbox.try_recv() {
                    Ok(event) => break Some(event),
                    Err(TryRecvError::Disconnected) => return,
                    Err(TryRecvError::Empty) if painter.prepare() => {}
                    Err(TryRecvError::Empty) => match inbox.recv_timeout(Duration::from_secs(2)) {
                        Ok(event) => break Some(event),
                        Err(RecvTimeoutError::Timeout) => {
                            panel.look_again();
                            break None;
                        }
                        Err(RecvTimeoutError::Disconnected) => return,
                    },
                }
            };
            while let Some(event) = next {
                match event {
                    Event::Icon(which, rgba) => painter.icon(which, rgba),
                    Event::Open(reason) => {
                        opened += 1;
                        panel.with_new_rows(|p| p.show(match reason {
                            1 => Reason::Rankings,
                            2 => Reason::Changed,
                            _ => Reason::Title,
                        }));
                    }
                    Event::Key(key @ (Key::Up | Key::Down)) => panel.key(key),
                    Event::Key(key) if panel.typing.is_some() => panel.key(key),
                    Event::Key(key) => panel.with_new_rows(|p| p.key(key)),
                    Event::Text(text) => panel.text(&text),
                    Event::Wake => {}
                }
                next = inbox.try_recv().ok();
            }
            if panel.busy() {
                panel.with_new_rows(|p| p.poll());
            }
        }
    };
    let spawned = std::thread::Builder::new().name("online-panel".into()).stack_size(4 << 20).spawn(work);
    if spawned.is_err() {
        *lock(&POST) = None;
    }
}
