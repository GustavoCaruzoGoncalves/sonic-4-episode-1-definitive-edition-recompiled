//! Paints the badge and the pages, with the pieces and the lettering of the game's options screen.

use super::canvas::{meet, Align, Art, Canvas, Letters, Rect};
use super::pages::{Account, Panel, Row, COLUMNS, F, TOOLS};
use super::{Description, BADGE_H, PANEL_H, SHEET_W};
use sonic4_l10n::raster::Image;

const W: f32 = SHEET_W as f32;
const H: f32 = PANEL_H as f32;
const LEFT: f32 = 60.0;
/// On a phone the touch buttons stand over the right edge.
const RIGHT: f32 = if cfg!(target_os = "android") { 150.0 } else { LEFT };
const WIDE: f32 = W - LEFT - RIGHT;
const TOP: f32 = 126.0;
const BOTTOM: f32 = 768.0;
/// Where the rows end while the letters are shown.
const ABOVE_KEYS: f32 = 420.0;
const LINE: f32 = 40.0;

/* What s4on_panel_icon tells. */
const OPEN: usize = 0;
const CONFIRM: usize = 1;
const BACK: usize = 2;
const DELETE: usize = 3;
const CAPITALS: usize = 4;
const DONE: usize = 5;

fn look(on: bool) -> &'static str {
    if on { "label" } else { "body_shadow" }
}

const KEY_W: f32 = 112.0;
const KEY_H: f32 = 68.0;
/// Left, top and width of a key; the fifth row has the tools.
fn key_place(x: usize, y: usize) -> (f32, f32, f32) {
    let all = KEY_W * COLUMNS as f32;
    let w = if y == 4 { all / TOOLS as f32 } else { KEY_W };
    ((W - all) / 2.0 + w * x as f32, 440.0 + KEY_H * y as f32, w)
}

/// One thing on the page. While its words are the same it stays as it was painted.
#[derive(Clone, PartialEq, Debug)]
struct Piece {
    place: Rect,
    what: What,
    /// What it shows beyond `what`.
    look: String,
}
#[derive(Clone, PartialEq, Debug)]
enum What {
    Head,
    Row { row: Row, y: f32, h: f32, on: bool },
    Bar { bottom: f32, y: f32, h: f32 },
    /// A letter, or in the last row a tool.
    Key { x: usize, y: usize, on: bool },
    Note { lines: Vec<String>, bad: bool, y: f32, h: f32 },
    Hints,
}

fn place(x: f32, y: f32, w: f32, h: f32) -> Rect {
    [x.floor() as i32, y.floor() as i32, (x + w).ceil() as i32, (y + h).ceil() as i32]
}

pub struct Painter {
    /// The window without anything in it, the page, and what is on it.
    empty: Canvas,
    page: Canvas,
    pieces: Vec<Piece>,
    /// Painted and not yet taken.
    new: Vec<Rect>,
    /// Texts the next keys will ask for.
    soon: Vec<(&'static str, String)>,
    d: Description,
    art: Option<Art>,
    letters: Letters,
    icons: [Option<Image>; 6],
    pub icons_changed: bool,
    /// How often one arrived.
    icons_seen: u32,
    picture: Option<Image>,
    pub badge_width: u32,
}

fn image(w: usize, h: usize, rgba: &[u8]) -> Option<Image> {
    (w > 0 && h > 0 && rgba.len() == w * h * 4)
        .then(|| Image { w, h, px: rgba.chunks_exact(4).map(|p| [p[0], p[1], p[2], p[3]]).collect() })
}

/// Width, height (little endian), RGBA.
fn read_picture(path: &std::path::Path) -> Option<Image> {
    let b = std::fs::read(path).ok()?;
    let side = |at: usize| Some(u32::from_le_bytes(b.get(at..at + 4)?.try_into().ok()?) as usize);
    let (w, h) = (side(0)?, side(4)?);
    if w > 512 || h > 512 {
        return None;
    }
    image(w, h, &b[8..])
}

impl Painter {
    pub fn new(d: Description) -> Self {
        Self {
            empty: Canvas::new(0, 0),
            page: Canvas::new(0, 0),
            pieces: Vec::new(),
            new: Vec::new(),
            soon: Vec::new(),
            letters: Letters::new(&d.lang),
            picture: d.console_picture.as_deref().and_then(read_picture),
            d,
            art: None,
            icons: Default::default(),
            icons_changed: true,
            icons_seen: 0,
            badge_width: 0,
        }
    }

    pub fn icon(&mut self, which: u32, rgba: Option<Vec<u8>>) {
        if let Some(slot) = self.icons.get_mut(which as usize) {
            *slot = rgba.and_then(|b| image(96, 96, &b));
            self.icons_changed = true;
            self.icons_seen += 1;
        }
    }

    /// The player's picture, or the first letter of the name.
    fn face(&mut self, c: &mut Canvas, name: &str, x: f32, y: f32, d: f32) {
        c.round(x - 3.0, y - 3.0, d + 6.0, d + 6.0, d, 0xffe880, 0xe09000, 1.0, None);
        if let Some(img) = &self.picture {
            c.disc(img, x, y, d);
            return;
        }
        c.round(x, y, d, d, d, 0x2f86ff, 0x0a2c9c, 1.0, None);
        let first: String = name.chars().take(1).flat_map(char::to_uppercase).collect();
        let first = if first.is_empty() { "?".into() } else { first };
        self.letters.draw(c, "label", &first, x + d / 2.0, y + d / 2.0, Align::Centre, d, d / 46.0, 1.0);
    }

    /// Beside the title: who is playing, and the button that changes it.
    pub fn badge(&mut self, account: &Account, online: bool) -> Canvas {
        let h = BADGE_H as f32;
        let nick = self.d.console_name.clone().filter(|n| !n.is_empty());
        let (big, small) = match (&account.username, nick) {
            (Some(name), Some(nick)) => (nick, name.clone()),
            (Some(name), None) => (name.clone(), self.d.t(if self.d.several { "accounts.switch" } else { "online.tab.account" })),
            (None, Some(nick)) => (nick, self.d.t(if online { "accounts.enter" } else { "saves.title" })),
            (None, None) if !online => (self.d.t("accounts.none"), self.d.t("saves.title")),
            (None, None) => (self.d.t("accounts.enter"), self.d.t("accounts.enter_why")),
        };
        let room = 480.0;
        let text = self.letters.width("option_on", &big, 1.0).max(self.letters.width("small_shadow", &small, 1.0)).min(room);
        let icon = if self.icons[OPEN].is_some() { 70.0 } else { 0.0 };
        let w = (24.0 + 82.0 + 20.0 + text + icon + 30.0).min(W);
        let mut c = Canvas::new(SHEET_W as i32, BADGE_H as i32);
        c.round(2.0, 6.0, w - 4.0, h - 12.0, 57.0, 0x0a3a78, 0x041a3c, 0.86, None);
        c.round(2.0, 6.0, w - 4.0, h - 12.0, 57.0, 0xffffff, 0x58a8ff, 0.95, Some(3.0));
        self.face(&mut c, account.username.as_deref().unwrap_or(&self.d.console_name.clone().unwrap_or_default()), 24.0, (h - 78.0) / 2.0, 78.0);
        self.letters.draw(&mut c, "option_on", &big, 126.0, 46.0, Align::Left, room, 1.0, 1.0);
        self.letters.draw(&mut c, "small_shadow", &small, 126.0, 84.0, Align::Left, room, 1.0, 0.9);
        if let Some(img) = &self.icons[OPEN] {
            c.picture(img, [0.0, 0.0, 96.0, 96.0], w - 30.0 - 54.0, (h - 54.0) / 2.0, 54.0, 54.0, 1.0);
        }
        self.badge_width = w.ceil() as u32;
        c
    }

    fn height(&mut self, row: &Row) -> f32 {
        match row {
            Row::Text(words) => self.letters.wrap("body_shadow", words, WIDE - 40.0, 1.0).len() as f32 * LINE + 16.0,
            Row::Head(_) => 56.0,
            Row::Button(..) => 80.0,
            Row::Field(..) => 76.0,
            Row::Item { .. } | Row::Toggle(..) => 66.0,
        }
    }

    /// Brings the page up to date; `changed` has where. A key moves two rows of it, and a console
    /// needs a tenth of a second and more for all.
    pub fn panel(&mut self, p: &mut Panel) {
        let art = self.art.take().unwrap_or_else(|| self.d.art.as_deref().map(Art::load).unwrap_or_default());
        if self.empty.w == 0 {
            self.empty = Canvas::new(SHEET_W as i32, PANEL_H as i32);
            art.window(&mut self.empty, 0.0, 0.0, W, H);
            self.page = self.empty.clone();
            self.new.push([0, 0, SHEET_W as i32, PANEL_H as i32]);
        }
        let next = self.pieces_of(p);
        let was = std::mem::take(&mut self.pieces);
        let mut page = std::mem::replace(&mut self.page, Canvas::new(0, 0));
        let changed: Vec<Rect> = was.iter().filter(|o| !next.contains(o)).chain(next.iter().filter(|n| !was.contains(n))).map(|c| c.place).collect();
        for (i, part) in changed.iter().enumerate() {
            if changed[..i].contains(part) {
                continue;
            }
            page.only(*part);
            page.restore(&self.empty);
            for piece in next.iter().filter(|n| meet(n.place, *part)) {
                self.paint(&mut page, &art, p, piece);
            }
            self.new.push(*part);
        }
        #[cfg(debug_assertions)]
        {
            let mut all = self.empty.clone();
            next.iter().for_each(|piece| self.paint(&mut all, &art, p, piece));
            assert!(all.px == page.px, "a part of the page is not up to date");
        }
        self.soon = next.iter().filter_map(|n| match &n.what {
            What::Row { row, on, .. } => Some((row, !on)),
            _ => None,
        }).flat_map(|(row, on)| match row {
            Row::Button(words, _) => vec![(if on { "option_on" } else { "option_off" }, words.clone())],
            Row::Item { left, .. } => vec![(look(on), left.clone())],
            Row::Toggle(words, ..) | Row::Field(_, words) => vec![(look(on), words.clone())],
            _ => vec![],
        }).collect();
        self.pieces = next;
        self.page = page;
        self.art = Some(art);
    }

    /// Where the page is new since the last time, and the page.
    pub fn changed(&mut self) -> (Vec<Rect>, &Canvas) {
        (std::mem::take(&mut self.new), &self.page)
    }

    /// One text for later, while there is nothing else to do. False when all are there.
    pub fn prepare(&mut self) -> bool {
        while let Some((look, words)) = self.soon.pop() {
            if self.letters.prepare(look, &words) {
                return true;
            }
        }
        false
    }

    fn pieces_of(&mut self, p: &mut Panel) -> Vec<Piece> {
        let name = p.account().username.or_else(|| self.d.console_name.clone());
        let mut out = vec![Piece { place: place(20.0, 18.0, W - 40.0, 92.0), what: What::Head, look: format!("{} {name:?}", p.title()) }];
        let bottom = if p.typing.is_some() { ABOVE_KEYS } else { BOTTOM };
        self.rows(&mut out, p, bottom);
        if let Some(typing) = &p.typing {
            let b = &typing.board;
            for y in 0..5 {
                for x in 0..if y == 4 { TOOLS } else { COLUMNS } {
                    let on = b.y == y && if y == 4 { b.x / 2 == x } else { b.x == x };
                    let (px, py, w) = key_place(x, y);
                    out.push(Piece { place: place(px, py, w, KEY_H), what: What::Key { x, y, on }, look: b.layer.to_string() });
                }
            }
        }
        let said = if p.busy() { Some((self.d.t("online.loading"), false)) } else { p.note.clone() };
        if let Some((words, bad)) = said.filter(|_| p.typing.is_none()) {
            let mut lines = self.letters.wrap("body_shadow", &words, WIDE - 40.0, 0.95);
            lines.truncate(3);
            let h = 20.0 + 34.0 * lines.len() as f32;
            let y = H - 76.0 - h;
            out.push(Piece { place: place(LEFT - 14.0, y - 2.0, WIDE + 28.0, h + 4.0), what: What::Note { lines, bad, y, h }, look: String::new() });
        }
        let look = format!("{} {} {}", p.busy(), p.typing.is_some(), self.icons_seen);
        out.push(Piece { place: place(0.0, H - 70.0, W, 62.0), what: What::Hints, look });
        out
    }

    fn paint(&mut self, c: &mut Canvas, art: &Art, p: &Panel, piece: &Piece) {
        match &piece.what {
            What::Head => self.head(c, p),
            What::Row { row, y, h, on } => self.row(c, art, p, row, *y, *h, *on),
            What::Bar { bottom, y, h } => {
                c.round(W - 34.0, TOP, 8.0, bottom - TOP, 4.0, 0x1c3a44, 0x1c3a44, 1.0, None);
                c.round(W - 34.0, *y, 8.0, *h, 4.0, 0x7ce8e0, 0x2aa6a0, 1.0, None);
            }
            What::Key { x, y, on } => self.key(c, p, *x, *y, *on),
            What::Note { lines, bad, y, h } => {
                let (top, bottom) = if *bad { (0xa8281c, 0x6c1008) } else { (0x0c7a54, 0x064a34) };
                c.round(LEFT - 12.0, *y, WIDE + 24.0, *h, 12.0, top, bottom, 0.98, None);
                for (i, line) in lines.iter().enumerate() {
                    self.letters.draw(c, "body_shadow", line, W / 2.0, y + 10.0 + 34.0 * (i as f32 + 0.5), Align::Centre, WIDE, 0.95, 1.0);
                }
            }
            What::Hints => self.hints(c, p),
        }
    }

    fn head(&mut self, c: &mut Canvas, p: &Panel) {
        c.round(24.0, 22.0, W - 48.0, 84.0, 16.0, 0x1668e0, 0x0a2f94, 0.92, None);
        self.letters.draw(c, "option_on", &p.title(), LEFT, 64.0, Align::Left, 700.0, 1.35, 1.0);
        let name = p.account().username.or_else(|| self.d.console_name.clone());
        if let Some(name) = name {
            let w = self.letters.width("label", &name, 1.0).min(380.0);
            self.letters.draw(c, "label", &name, W - LEFT, 64.0, Align::Right, 380.0, 1.0, 1.0);
            self.face(c, &name, W - LEFT - w - 74.0, 36.0, 56.0);
        }
    }

    fn rows(&mut self, out: &mut Vec<Piece>, p: &mut Panel, bottom: f32) {
        let rows = p.rows();
        let on = p.standing(&rows);
        let mut tops = Vec::with_capacity(rows.len());
        let mut all = 0.0;
        for row in &rows {
            tops.push(all);
            all += self.height(row);
        }
        let view = bottom - TOP;
        let scroll = p.stack.last_mut().map_or(0.0, |f| {
            if let Some(i) = on {
                let (a, b) = (tops[i], tops.get(i + 1).copied().unwrap_or(all));
                // What stands above the first choice belongs to it.
                let a = if f.at == 0 { 0.0 } else { a };
                if a < f.scroll || b - a > view {
                    f.scroll = a;
                }
                if b > f.scroll + view {
                    f.scroll = b - view;
                }
            }
            f.scroll = f.scroll.clamp(0.0, (all - view).max(0.0));
            f.scroll
        });
        // A short page stands in the middle.
        let start = TOP + if all < view && p.typing.is_none() { ((view - all) / 2.0).min(90.0) } else { 0.0 } - scroll;
        for (i, row) in rows.iter().enumerate() {
            let (y, h) = (start + tops[i], tops.get(i + 1).copied().unwrap_or(all) - tops[i]);
            if y < TOP - 1.0 || y + h > bottom + 1.0 {
                continue;
            }
            let look = match row {
                Row::Field(f, _) => format!("{} {}", p.field(*f), p.typing.as_ref().is_some_and(|t| t.field == *f)),
                _ => String::new(),
            };
            let what = What::Row { row: row.clone(), y, h, on: on == Some(i) };
            // The letters of a heading stand lower than its middle.
            let below = if matches!(row, Row::Head(_)) { 5.0 } else { 0.0 };
            out.push(Piece { place: place(LEFT - 16.0, y, WIDE + 32.0, h + below), what, look });
        }
        if all > view {
            let part = view * view / all;
            let what = What::Bar { bottom, y: TOP + (view - part) * scroll / (all - view), h: part };
            out.push(Piece { place: place(W - 37.0, TOP - 2.0, 14.0, view + 4.0), what, look: String::new() });
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn row(&mut self, c: &mut Canvas, art: &Art, p: &Panel, row: &Row, y: f32, h: f32, on: bool) {
        let middle = y + h / 2.0;
        let bar = |c: &mut Canvas| {
            if on {
                c.round(LEFT - 12.0, y + 3.0, WIDE + 24.0, h - 6.0, 12.0, 0x2b8cff, 0x0a3cc0, 1.0, None);
                c.round(LEFT - 12.0, y + 3.0, WIDE + 24.0, h - 6.0, 12.0, 0xffffff, 0x9cd0ff, 0.9, Some(2.5));
            }
        };
        match row {
            Row::Text(words) => {
                for (i, line) in self.letters.wrap("body_shadow", words, WIDE - 40.0, 1.0).iter().enumerate() {
                    self.letters.draw(c, "body_shadow", line, W / 2.0, y + 8.0 + LINE * (i as f32 + 0.5), Align::Centre, WIDE, 1.0, 1.0);
                }
            }
            Row::Head(words) => {
                self.letters.draw(c, "manual_title", words, LEFT, middle + 4.0, Align::Left, WIDE, 1.0, 1.0);
                c.round(LEFT, y + h - 5.0, WIDE, 2.0, 1.0, 0x2aa6a0, 0x2aa6a0, 0.8, None);
            }
            Row::Button(words, _) => {
                let w = 720.0;
                art.button(c, (W - w) / 2.0, y + 4.0, w, h - 8.0, on, 1.0);
                self.letters.draw(c, if on { "option_on" } else { "option_off" }, words, W / 2.0, middle - 1.0, Align::Centre, w - 150.0, 1.0, 1.0);
            }
            Row::Item { left, right, lit, .. } => {
                bar(c);
                let dot = if *lit { (0x7dff8a, 0x12b83a) } else { (0x8090a0, 0x506070) };
                c.round(LEFT + 6.0, middle - 9.0, 18.0, 18.0, 9.0, dot.0, dot.1, 1.0, None);
                self.letters.draw(c, look(on), left, LEFT + 44.0, middle, Align::Left, 430.0, 1.0, 1.0);
                self.letters.draw(c, look(on), right, LEFT + WIDE - 8.0, middle, Align::Right, WIDE - 500.0, 0.95, 0.95);
            }
            Row::Toggle(words, set, _) => {
                bar(c);
                self.letters.draw(c, look(on), words, LEFT + 8.0, middle, Align::Left, WIDE - 150.0, 1.0, 1.0);
                let (x, w, h) = (LEFT + WIDE - 100.0, 88.0, 40.0);
                let colour = if *set { (0x4be08a, 0x0c9a4c) } else { (0x59636e, 0x333b44) };
                c.round(x, middle - h / 2.0, w, h, h / 2.0, colour.0, colour.1, 1.0, None);
                c.round(if *set { x + w - 37.0 } else { x + 3.0 }, middle - 17.0, 34.0, 34.0, 17.0, 0xffffff, 0xd8d8d8, 1.0, None);
            }
            Row::Field(f, words) => {
                let writing = p.typing.as_ref().is_some_and(|t| t.field == *f);
                if !writing {
                    bar(c);
                }
                self.letters.draw(c, look(on), words, LEFT + 8.0, middle, Align::Left, 400.0, 1.0, 1.0);
                let (x, w) = (LEFT + 430.0, WIDE - 440.0);
                c.round(x, y + 11.0, w, h - 22.0, 10.0, 0x02101a, 0x082232, 1.0, None);
                let edge = if writing { 0xffe400 } else if on { 0xffffff } else { 0x3c7c88 };
                c.round(x, y + 11.0, w, h - 22.0, 10.0, edge, edge, 1.0, Some(2.5));
                self.value(c, p, *f, writing, x + 16.0, middle, w - 40.0);
            }
        }
    }

    /// The end of what was written stays in sight.
    #[allow(clippy::too_many_arguments)]
    fn value(&mut self, c: &mut Canvas, p: &Panel, f: F, writing: bool, x: f32, y: f32, room: f32) {
        let typed: Vec<char> = p.field(f).chars().collect();
        let mut shown: Vec<char> = if f.secret() {
            // With a pad one has to see which letter was hit.
            typed.iter().enumerate().map(|(i, c)| if writing && i + 1 == typed.len() { *c } else { '*' }).collect()
        } else {
            typed
        };
        shown = shown.split_off(shown.len().saturating_sub(60));
        while shown.len() > 1 && self.letters.width("label", &shown.iter().collect::<String>(), 1.0) > room {
            shown.remove(0);
        }
        let shown: String = shown.into_iter().collect();
        self.letters.draw(c, "label", &shown, x, y, Align::Left, room, 1.0, 1.0);
        if writing {
            let at = x + self.letters.width("label", &shown, 1.0) + 3.0;
            c.round(at, y - 19.0, 4.0, 38.0, 2.0, 0xffe400, 0xffe400, 1.0, None);
        }
    }

    fn key(&mut self, c: &mut Canvas, p: &Panel, x: usize, y: usize, on: bool) {
        let Some(typing) = &p.typing else { return };
        let b = &typing.board;
        let (px, py, w) = key_place(x, y);
        let (top, bottom) = if on { (0x2b8cff, 0x0a3cc0) } else { (0x12384a, 0x0a222e) };
        c.round(px + 4.0, py + 4.0, w - 8.0, KEY_H - 8.0, 10.0, top, bottom, 1.0, None);
        if on {
            c.round(px + 4.0, py + 4.0, w - 8.0, KEY_H - 8.0, 10.0, 0xffffff, 0x9cd0ff, 1.0, Some(3.0));
        }
        let (words, room, size) = match (y, x) {
            (4, 0) => (self.d.t(if b.layer == 1 { "keys.small" } else { "keys.capitals" }), w - 30.0, 0.85),
            (4, 1) => (self.d.t(if b.layer == 2 { "keys.letters" } else { "keys.signs" }), w - 30.0, 0.85),
            (4, 2) => (self.d.t("keys.space"), w - 30.0, 0.85),
            (4, 3) => (self.d.t("online.delete"), w - 30.0, 0.85),
            (4, _) => (self.d.t("keys.done"), w - 30.0, 0.85),
            _ => (b.letter(x, y).map(String::from).unwrap_or_default(), w, 1.15),
        };
        self.letters.draw(c, "label", &words, px + w / 2.0, py + KEY_H / 2.0, Align::Centre, room, size, 1.0);
    }

    fn hints(&mut self, c: &mut Canvas, p: &Panel) {
        let hints: &[(usize, &str)] = match (p.busy(), p.typing.is_some()) {
            (true, _) => &[(BACK, "online.cancel")],
            (_, true) => &[(CONFIRM, "online.confirm"), (DELETE, "online.delete"), (CAPITALS, "keys.capitals"), (DONE, "keys.done"), (BACK, "online.cancel")],
            _ => &[(CONFIRM, "online.confirm"), (BACK, "online.back")],
        };
        let mut x = W - RIGHT;
        for (icon, key) in hints.iter().rev() {
            let words = self.d.t(key);
            x -= self.letters.width("back", &words, 1.0);
            self.letters.draw(c, "back", &words, x, H - 40.0, Align::Left, 400.0, 1.0, 1.0);
            if let Some(img) = &self.icons[*icon] {
                x -= 52.0;
                c.picture(img, [0.0, 0.0, 96.0, 96.0], x, H - 62.0, 44.0, 44.0, 1.0);
            }
            x -= 34.0;
        }
    }
}
