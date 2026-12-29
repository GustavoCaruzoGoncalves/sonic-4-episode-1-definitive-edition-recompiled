//! Turns a string into pixels: glyph lookup with fallback, wrapping, fitting.

use crate::raster::{Image, Mask};
use crate::style::{Layer, Role, Style};
use ab_glyph_rasterizer::{point, Point, Rasterizer};
use std::collections::BTreeMap;
use ttf_parser::{Face, GlyphId, OutlineBuilder};

/// Letters may be narrowed this far before the size is reduced. The official
/// translations go further ("JEFE FINAL", "Clasificación global").
const MIN_CONDENSE: f32 = 0.72;
/// Last resort for a single text that is still too long; never applied globally.
const MIN_SIZE: f32 = 0.72;

macro_rules! font {
    ($f:literal) => {
        include_bytes!(concat!("../fonts/", $f)) as &'static [u8]
    };
}

pub struct Fonts {
    body: Face<'static>,
    ui: Face<'static>,
    heavy: Face<'static>,
    cjk: Option<(Face<'static>, Face<'static>)>,
}

impl Fonts {
    pub fn new(lang: &str) -> Fonts {
        let f = |d: &'static [u8]| Face::parse(d, 0).expect("bundled font");
        let cjk = match lang {
            "ja" => Some((font!("cjk-ja-regular.otf"), font!("cjk-ja-bold.otf"))),
            "ko" => Some((font!("cjk-ko-regular.otf"), font!("cjk-ko-bold.otf"))),
            "zh-CN" => Some((font!("cjk-zh-CN-regular.otf"), font!("cjk-zh-CN-bold.otf"))),
            "zh-TW" => Some((font!("cjk-zh-TW-regular.otf"), font!("cjk-zh-TW-bold.otf"))),
            _ => None,
        };
        Fonts {
            body: f(font!("body.ttf")),
            ui: f(font!("ui.ttf")),
            heavy: f(font!("heavy.ttf")),
            cjk: cjk.map(|(r, b)| (f(r), f(b))),
        }
    }

    /// The face and glyph for a character, or `None` when no bundled font has it.
    fn find(&self, role: Role, c: char) -> Option<(&Face<'static>, GlyphId, bool)> {
        let latin = match role {
            Role::Body => &self.body,
            Role::Ui => &self.ui,
            Role::Heavy => &self.heavy,
        };
        let cjk = self.cjk.as_ref().map(|(r, b)| if role == Role::Body { r } else { b });
        let from_cjk = || cjk.and_then(|f| f.glyph_index(c).map(|g| (f, g, true)));
        let from_latin = || latin.glyph_index(c).map(|g| (latin, g, false));
        // Punctuation has a different width and position in East Asian type.
        if c as u32 >= 0x2000 {
            from_cjk().or_else(from_latin)
        } else {
            from_latin().or_else(from_cjk)
        }
    }

    /// Characters that at least one of the styles could not draw.
    pub fn missing_anywhere(&self, text: &str) -> Vec<char> {
        [Role::Body, Role::Ui, Role::Heavy].iter().flat_map(|r| self.missing(*r, text)).collect()
    }

    pub fn missing(&self, role: Role, text: &str) -> Vec<char> {
        plain(text).chars().filter(|&c| c != '\n' && self.find(role, c).is_none()).collect()
    }
}

fn plain(text: &str) -> String {
    let mut out = String::new();
    let mut skip = false;
    for c in text.chars() {
        match c {
            '{' => skip = true,
            '}' => skip = false,
            _ if !skip => out.push(c),
            _ => {}
        }
    }
    out
}

#[derive(Clone, Debug, PartialEq)]
enum Item {
    Ch(char),
    Icon(String),
}

fn items(text: &str) -> Vec<Item> {
    let mut out = Vec::new();
    let mut it = text.chars();
    while let Some(c) = it.next() {
        if c == '{' {
            out.push(Item::Icon(it.by_ref().take_while(|&c| c != '}').collect()));
        } else {
            out.push(Item::Ch(c));
        }
    }
    out
}

fn is_cjk(c: char) -> bool {
    // Hangul is excluded: Korean separates words with spaces.
    matches!(c as u32, 0x2e80..=0x30ff | 0x3400..=0x9fff | 0xff00..=0xffef)
}

/// Characters that may not start, or may not end, a line.
fn no_start(c: char) -> bool {
    "、。，．・：；？！）」』】〉》ー…·%,.:;?!)]ぁぃぅぇぉっゃゅょァィゥェォッャュョ".contains(c)
}
fn no_end(c: char) -> bool {
    "（「『【〈《([".contains(c)
}

pub type Icons = BTreeMap<String, Image>;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Align {
    Left,
    Center,
    Right,
    /// Lines start at the same column and the block as a whole is centred.
    Block,
}

pub struct Spec<'a> {
    pub style: &'a Style,
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
    /// Baseline of the first line, relative to the texture.
    pub base: f32,
    pub pitch: f32,
    pub lines: usize,
    pub align: Align,
    /// Centre the lines vertically inside the box instead of using `base`.
    pub middle: bool,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Fit {
    pub condense: f32,
    pub size: f32,
    pub lines: usize,
    pub overflow: bool,
    pub left: f32,
    pub right: f32,
    /// Where the icons went: name, x, y, width, height.
    pub icons: Vec<(String, i32, i32, i32, i32)>,
}

struct Pen<'a> {
    r: &'a mut Rasterizer,
    x: f32,
    y: f32,
    sx: f32,
    sy: f32,
    skew: f32,
    at: Point,
    start: Point,
}

impl Pen<'_> {
    fn map(&self, x: f32, y: f32) -> Point {
        let up = y * self.sy;
        point(self.x + x * self.sx + up * self.skew, self.y - up)
    }
}

impl OutlineBuilder for Pen<'_> {
    fn move_to(&mut self, x: f32, y: f32) {
        self.at = self.map(x, y);
        self.start = self.at;
    }
    fn line_to(&mut self, x: f32, y: f32) {
        let p = self.map(x, y);
        self.r.draw_line(self.at, p);
        self.at = p;
    }
    fn quad_to(&mut self, x1: f32, y1: f32, x: f32, y: f32) {
        let (c, p) = (self.map(x1, y1), self.map(x, y));
        self.r.draw_quad(self.at, c, p);
        self.at = p;
    }
    fn curve_to(&mut self, x1: f32, y1: f32, x2: f32, y2: f32, x: f32, y: f32) {
        let (a, b, p) = (self.map(x1, y1), self.map(x2, y2), self.map(x, y));
        self.r.draw_cubic(self.at, a, b, p);
        self.at = p;
    }
    fn close(&mut self) {
        self.r.draw_line(self.at, self.start);
        self.at = self.start;
    }
}

struct Setter<'a> {
    fonts: &'a Fonts,
    icons: &'a Icons,
    style: &'a Style,
    size: f32,
    condense: f32,
}

impl Setter<'_> {
    /// Units-to-pixels scale so that every face gives the same capital height.
    fn scale(&self, face: &Face, cjk: bool) -> f32 {
        let cap = face.capital_height().unwrap_or(700).max(1) as f32;
        // Ideographs are taller than capitals; keep display sizes inside the row.
        let k = if !cjk {
            1.0
        } else if self.style.role == Role::Body {
            0.98
        } else {
            0.88
        };
        self.style.cap * self.size * k / cap
    }

    fn advance(&self, it: &Item) -> f32 {
        match it {
            Item::Icon(n) => self.icons.get(n).map_or(0.0, |i| i.w as f32 + 3.0),
            Item::Ch(c) => match self.fonts.find(self.style.role, *c) {
                Some((f, g, cjk)) => {
                    f.glyph_hor_advance(g).unwrap_or(0) as f32
                        * self.scale(f, cjk)
                        * self.condense
                        * if cjk { 1.0 } else { self.style.wide }
                }
                None => 0.0,
            },
        }
    }

    fn width(&self, line: &[Item]) -> f32 {
        line.iter().map(|i| self.advance(i)).sum::<f32>()
            + self.style.skew * self.style.cap * self.size
    }

    /// Greedy wrap. `None` when a piece is wider than the line.
    fn wrap(&self, text: &str, width: f32) -> Option<Vec<Vec<Item>>> {
        let mut out = Vec::new();
        for para in text.split('\n') {
            let all = items(para);
            // Split into unbreakable pieces.
            let mut pieces: Vec<Vec<Item>> = vec![vec![]];
            for (i, it) in all.iter().enumerate() {
                pieces.last_mut().unwrap().push(it.clone());
                let next = all.get(i + 1);
                let brk = match (it, next) {
                    (Item::Ch(' '), _) => true,
                    (Item::Ch(a), Some(Item::Ch(b))) => {
                        (is_cjk(*a) || is_cjk(*b)) && !no_end(*a) && !no_start(*b) && *b != ' '
                    }
                    (Item::Ch(a), Some(Item::Icon(_))) => is_cjk(*a) && !no_end(*a),
                    (Item::Icon(_), Some(Item::Ch(b))) => is_cjk(*b) && !no_start(*b),
                    _ => false,
                };
                if brk {
                    pieces.push(vec![]);
                }
            }
            let mut line: Vec<Item> = Vec::new();
            for p in pieces.into_iter().filter(|p| !p.is_empty()) {
                let mut joined = line.clone();
                joined.extend(p.clone());
                if self.width(trim(&joined)) <= width {
                    line = joined;
                    continue;
                }
                if self.width(trim(&p)) > width {
                    return None;
                }
                out.push(trim(&line).to_vec());
                line = p;
            }
            out.push(trim(&line).to_vec());
        }
        Some(out)
    }
}

fn trim(l: &[Item]) -> &[Item] {
    let mut l = l;
    while let [rest @ .., Item::Ch(' ')] = l {
        l = rest;
    }
    l
}

fn channel(c: u32) -> [f32; 3] {
    [(c >> 16 & 255) as f32, (c >> 8 & 255) as f32, (c & 255) as f32]
}

/// Draws `text` into `img` and reports how it had to be fitted.
pub fn draw(img: &mut Image, fonts: &Fonts, icons: &Icons, text: &str, s: &Spec) -> Fit {
    // Choose the gentlest setting that fits: narrower first, then smaller.
    let mut steps: Vec<(f32, f32)> = Vec::new();
    let mut c = 1.0;
    while c > MIN_CONDENSE {
        steps.push((1.0, c));
        c -= 0.03;
    }
    let mut z = 0.97;
    while z >= MIN_SIZE {
        steps.push((z, MIN_CONDENSE + 0.03));
        steps.push((z, MIN_CONDENSE));
        z -= 0.03;
    }
    let make = |(size, condense)| Setter { fonts, icons, style: s.style, size, condense };
    let mut chosen = None;
    for &st in &steps {
        let set = make(st);
        if let Some(l) = set.wrap(text, s.w) {
            if l.len() <= s.lines {
                chosen = Some((set, l));
                break;
            }
        }
    }
    let overflow = chosen.is_none();
    let (mut set, mut lines) = chosen.unwrap_or_else(|| {
        let set = make(*steps.last().unwrap());
        let l = text.split('\n').map(items).collect();
        (set, l)
    });
    // Even out ragged centred paragraphs without adding lines.
    if s.align != Align::Left && lines.len() > 1 && !text.contains('\n') && !overflow {
        let mut w = s.w;
        while let Some(l) = set.wrap(text, w - 6.0) {
            if l.len() > lines.len() || w < 60.0 {
                break;
            }
            w -= 6.0;
            lines = l;
        }
    }

    let n = lines.len();
    let mut pitch = s.pitch;
    let cap = s.style.cap;
    // Vertical fit of the ink (accents above capitals, descenders, outlines).
    let grow = s.style.layers.iter().fold(0f32, |g, l| match l {
        Layer::Outline(r, _) => g.max(*r),
        _ => g,
    });
    let extent = |set: &Setter| {
        let (mut top, mut bottom) = (0f32, 0f32);
        for (i, line) in lines.iter().enumerate() {
            for it in line {
                let c = match it {
                    Item::Ch(c) => c,
                    Item::Icon(name) => {
                        // Icons are centred on the capitals and usually taller.
                        let over = icons.get(name).map_or(0.0, |i| (i.h as f32 - cap) / 2.0);
                        if i == 0 {
                            top = top.max(cap + over - grow);
                        }
                        if i == n - 1 {
                            bottom = bottom.max(over - grow);
                        }
                        continue;
                    }
                };
                let Some((f, g, cjk)) = fonts.find(s.style.role, *c) else { continue };
                if let Some(b) = f.glyph_bounding_box(g) {
                    let k = set.scale(f, cjk);
                    if i == 0 {
                        top = top.max(b.y_max as f32 * k);
                    }
                    if i == n - 1 {
                        bottom = bottom.max(-b.y_min as f32 * k);
                    }
                }
            }
        }
        (top + grow, bottom + grow)
    };
    let (mut up, mut down) = extent(&set);
    let mut need = up + down + pitch * (n - 1) as f32;
    if need > s.h && n > 1 {
        // Tighten the leading a little before touching the size.
        pitch = (pitch - (need - s.h) / (n - 1) as f32).max(pitch * 0.82);
        need = up + down + pitch * (n - 1) as f32;
    }
    let mut tall = false;
    if need > s.h + 0.5 {
        let k = ((s.h - pitch * (n - 1) as f32) / (up + down)).max(0.6);
        tall = k <= 0.6;
        set.size *= k;
        set.condense = (set.condense / k).min(1.0);
        while lines.iter().any(|l| set.width(l) > s.w) && set.condense > MIN_CONDENSE {
            set.condense -= 0.02;
        }
        (up, down) = extent(&set);
    }
    let mut base = if s.middle {
        s.y + (s.h - pitch * (n - 1) as f32 + cap * set.size) / 2.0
    } else {
        s.base
    };
    if s.middle && n == 1 && base + down > s.y + s.h {
        base = s.y + s.h - down;
    }
    base = base.min(s.y + s.h - down - pitch * (n - 1) as f32).max(s.y + up).round();

    // Layers extend past the box, so work on the whole texture and clip afterwards.
    let (w, h) = (img.w, img.h);
    let mut mask = Mask::new(w, h);
    let widest = lines.iter().map(|l| set.width(l)).fold(0.0, f32::max);
    let (mut left, mut right) = (f32::MAX, 0f32);
    let mut placed = Vec::new();
    for (i, line) in lines.iter().enumerate() {
        let lw = set.width(line);
        let mut x = match s.align {
            Align::Left => s.x,
            Align::Center => s.x + (s.w - lw) / 2.0,
            Align::Right => s.x + s.w - lw,
            Align::Block => s.x + (s.w - widest) / 2.0,
        };
        let y = base + pitch * i as f32;
        left = left.min(x);
        right = right.max(x + lw);
        let mut r = Rasterizer::new(w, h);
        for it in line {
            match it {
                Item::Icon(name) => {
                    if let Some(icon) = icons.get(name) {
                        placed.push((name, icon, x + 1.0, y - cap / 2.0 - icon.h as f32 / 2.0));
                    }
                }
                Item::Ch(c) => {
                    if let Some((f, g, cjk)) = fonts.find(s.style.role, *c) {
                        let k = set.scale(f, cjk);
                        let sx = k * set.condense * if cjk { 1.0 } else { s.style.wide };
                        let mut pen = Pen {
                            r: &mut r,
                            x,
                            y,
                            sx,
                            sy: k,
                            skew: s.style.skew,
                            at: point(0.0, 0.0),
                            start: point(0.0, 0.0),
                        };
                        f.outline_glyph(g, &mut pen);
                    }
                }
            }
            x += set.advance(it);
        }
        r.for_each_pixel(|p, a| {
            if let Some(v) = mask.a.get_mut(p) {
                *v = v.max(a.min(1.0));
            }
        });
    }

    let clip = |x: i32, y: i32| {
        x as f32 >= s.x - 0.5
            && (x as f32) < s.x + s.w + 0.5
            && y as f32 >= s.y - 0.5
            && (y as f32) < s.y + s.h - 0.01
    };
    let top = base - cap * set.size;
    for layer in s.style.layers.iter() {
        let mut paint = |m: &Mask, rgb: u32, a: f32| {
            for y in 0..h as i32 {
                for x in 0..w as i32 {
                    let v = m.a[y as usize * w + x as usize] * a;
                    if v > 0.003 && clip(x, y) {
                        img.blend(x, y, channel(rgb), v);
                    }
                }
            }
        };
        match *layer {
            Layer::Shadow(dx, dy, r, b, rgb, a) => {
                let d = (dx as f32 * set.size, dy as f32 * set.size);
                paint(&mask.dilate(r).blur(b).offset(d.0.round() as i32, d.1.round() as i32), rgb, a)
            }
            Layer::Glow(r, b, rgb, a) => paint(&mask.dilate(r).blur(b), rgb, a),
            Layer::Outline(r, rgb) => paint(&mask.dilate(r), rgb, 1.0),
            Layer::Fill(stops) => {
                for y in 0..h as i32 {
                    // Position inside the line this row belongs to.
                    let row = ((y as f32 - top) / pitch.max(1.0)).floor().clamp(0.0, (n - 1) as f32);
                    let t = (y as f32 + 0.5 - top - row * pitch) / (cap * set.size);
                    let rgb = gradient(stops, t);
                    for x in 0..w as i32 {
                        let v = mask.a[y as usize * w + x as usize];
                        if v > 0.003 && clip(x, y) {
                            img.blend(x, y, rgb, v);
                        }
                    }
                }
            }
        }
    }
    let mut at = Vec::new();
    for (name, icon, x, y) in placed {
        at.push((name.clone(), x.round() as i32, y.round() as i32, icon.w as i32, icon.h as i32));
        for j in 0..icon.h {
            for i in 0..icon.w {
                let p = icon.get(i, j);
                img.blend(
                    x.round() as i32 + i as i32,
                    y.round() as i32 + j as i32,
                    [p[0] as f32, p[1] as f32, p[2] as f32],
                    p[3] as f32 / 255.0,
                );
            }
        }
    }
    Fit { condense: set.condense, size: set.size, lines: n, overflow: overflow || tall, left, right, icons: at }
}

/// `text` cut into lines of at most `width` pixels of the game's textures.
pub fn lines(fonts: &Fonts, style: &Style, text: &str, width: f32) -> Vec<String> {
    let set = Setter { fonts, icons: &Icons::new(), style, size: 1.0, condense: 1.0 };
    let word = |i: &Item| match i {
        Item::Ch(c) => c.to_string(),
        Item::Icon(name) => format!("{{{name}}}"),
    };
    let cut = set.wrap(text, width);
    cut.map_or_else(|| vec![text.to_string()], |l| l.iter().map(|l| l.iter().map(word).collect()).collect())
}

/// One line of text in a picture of its own, `scale` times the size of the game's textures and
/// `height` pixels high, with the capitals in the middle. `None` when nothing would be seen.
pub fn line(fonts: &Fonts, style: &Style, text: &str, scale: f32, height: usize) -> Option<Image> {
    let style = &style.scaled(scale);
    let icons = Icons::new();
    let set = Setter { fonts, icons: &icons, style, size: 1.0, condense: 1.0 };
    let room = 4.0 * scale;
    let width = set.width(&items(text)).ceil() + 1.0;
    let mut img = Image::new((width + 2.0 * room) as usize, height);
    let h = height as f32;
    let spec = Spec {
        style, x: 0.0, y: 0.0, w: img.w as f32, h, base: ((h + style.cap) / 2.0).round(), pitch: h, lines: 1,
        align: Align::Center, middle: false,
    };
    draw(&mut img, fonts, &icons, text, &spec);
    let seen = |x: &usize| (0..img.h).any(|y| img.get(*x, y)[3] > 0);
    let (from, to) = ((0..img.w).find(seen)?, (0..img.w).rev().find(seen)?);
    Some(img.crop(from, 0, to + 1 - from, img.h))
}

fn gradient(stops: &[(f32, u32)], t: f32) -> [f32; 3] {
    let mut prev = stops[0];
    for &s in stops {
        if t <= s.0 {
            let k = if s.0 > prev.0 { ((t - prev.0) / (s.0 - prev.0)).max(0.0) } else { 1.0 };
            let (a, b) = (channel(prev.1), channel(s.1));
            return [0, 1, 2].map(|i| a[i] + (b[i] - a[i]) * k);
        }
        prev = s;
    }
    channel(prev.1)
}
