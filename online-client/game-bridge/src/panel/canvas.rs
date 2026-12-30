//! What the panel is painted on, and the pieces of the game's own menus it is painted with.

use sonic4_l10n::raster::Image;
use sonic4_l10n::{amb, cpk, dds, style, text};
use std::collections::HashMap;
use std::path::Path;

/// Pixels per unit of the game's 960x720 canvas, as in its options screen.
pub const SCALE: f32 = 1.5;
pub type Rgb = u32;

fn parts(c: Rgb) -> [f32; 3] {
    [(c >> 16 & 255) as f32, (c >> 8 & 255) as f32, (c & 255) as f32]
}

/// Colour already multiplied by its alpha.
#[derive(Clone)]
pub struct Canvas {
    pub w: i32,
    pub h: i32,
    pub px: Vec<[u8; 4]>,
    /// Nothing is painted outside: left, top, right, bottom.
    clip: Rect,
}

pub type Rect = [i32; 4];
pub fn meet(a: Rect, b: Rect) -> bool {
    a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3]
}

impl Canvas {
    pub fn new(w: i32, h: i32) -> Self {
        Self { w, h, px: vec![[0; 4]; (w * h) as usize], clip: [0, 0, w, h] }
    }

    /// Paints only in this part from now on.
    pub fn only(&mut self, r: Rect) {
        self.clip = [r[0].max(0), r[1].max(0), r[2].min(self.w), r[3].min(self.h)];
    }

    /// The part one may paint in, as it is in `other`.
    pub fn restore(&mut self, other: &Canvas) {
        let [x0, y0, x1, y1] = self.clip.map(|v| v.max(0) as usize);
        for y in y0..y1.max(y0) {
            let row = y * self.w as usize;
            self.px[row + x0..row + x1.max(x0)].copy_from_slice(&other.px[row + x0..row + x1.max(x0)]);
        }
    }

    fn over(&mut self, x: i32, y: i32, c: [f32; 3], a: f32) {
        if a <= 0.002 || x < self.clip[0] || y < self.clip[1] || x >= self.clip[2] || y >= self.clip[3] {
            return;
        }
        let p = &mut self.px[(y * self.w + x) as usize];
        let keep = 1.0 - a;
        for i in 0..3 {
            p[i] = (c[i] * a + p[i] as f32 * keep + 0.5) as u8;
        }
        p[3] = (255.0 * a + p[3] as f32 * keep + 0.5) as u8;
    }

    /// A box with round corners, from `top` to `bottom` in colour. `line`: only its edge.
    #[allow(clippy::too_many_arguments)]
    pub fn round(&mut self, x: f32, y: f32, w: f32, h: f32, r: f32, top: Rgb, bottom: Rgb, alpha: f32, line: Option<f32>) {
        let (a, b) = (parts(top), parts(bottom));
        let r = r.min(w / 2.0).min(h / 2.0);
        for py in (y.floor() as i32 - 1).max(self.clip[1])..((y + h).ceil() as i32 + 1).min(self.clip[3]) {
            let t = ((py as f32 + 0.5 - y) / h).clamp(0.0, 1.0);
            let c = [0, 1, 2].map(|i| a[i] + (b[i] - a[i]) * t);
            for px in (x.floor() as i32 - 1).max(self.clip[0])..((x + w).ceil() as i32 + 1).min(self.clip[2]) {
                let dx = ((px as f32 + 0.5 - x - w / 2.0).abs() - w / 2.0 + r).max(0.0);
                let dy = ((py as f32 + 0.5 - y - h / 2.0).abs() - h / 2.0 + r).max(0.0);
                let straight = ((px as f32 + 0.5 - x - w / 2.0).abs() - w / 2.0).max((py as f32 + 0.5 - y - h / 2.0).abs() - h / 2.0);
                let d = if dx > 0.0 && dy > 0.0 { (dx * dx + dy * dy).sqrt() - r } else { straight };
                let mut cover = (0.5 - d).clamp(0.0, 1.0);
                if let Some(line) = line {
                    cover = cover.min((d + line + 0.5).clamp(0.0, 1.0));
                }
                self.over(px, py, c, cover * alpha);
            }
        }
    }

    /// `part` of the picture (x, y, w, h) stretched over a place.
    pub fn picture(&mut self, img: &Image, part: [f32; 4], x: f32, y: f32, w: f32, h: f32, alpha: f32) {
        if w <= 0.0 || h <= 0.0 || img.w == 0 || img.h == 0 {
            return;
        }
        let at = |ix: i32, iy: i32| img.get(ix.clamp(0, img.w as i32 - 1) as usize, iy.clamp(0, img.h as i32 - 1) as usize);
        for py in (y.round() as i32).max(self.clip[1])..((y + h).round() as i32).min(self.clip[3]) {
            let sy = part[1] + (py as f32 + 0.5 - y) / h * part[3] - 0.5;
            for px in (x.round() as i32).max(self.clip[0])..((x + w).round() as i32).min(self.clip[2]) {
                let sx = part[0] + (px as f32 + 0.5 - x) / w * part[2] - 0.5;
                let (fx, fy) = (sx - sx.floor(), sy - sy.floor());
                let (mut c, mut a) = ([0.0f32; 3], 0.0f32);
                for (ox, oy, k) in [(0, 0, (1.0 - fx) * (1.0 - fy)), (1, 0, fx * (1.0 - fy)), (0, 1, (1.0 - fx) * fy), (1, 1, fx * fy)] {
                    let p = at(sx.floor() as i32 + ox, sy.floor() as i32 + oy);
                    let pa = p[3] as f32 / 255.0 * k;
                    a += pa;
                    (0..3).for_each(|i| c[i] += p[i] as f32 * pa);
                }
                if a > 0.0 {
                    self.over(px, py, c.map(|v| v / a), a * alpha);
                }
            }
        }
    }

    /// Pixel for pixel.
    pub fn stamp(&mut self, img: &Image, x: i32, y: i32, alpha: f32) {
        if !meet(self.clip, [x, y, x + img.w as i32, y + img.h as i32]) {
            return;
        }
        for j in 0..img.h {
            for i in 0..img.w {
                let p = img.get(i, j);
                self.over(x + i as i32, y + j as i32, [p[0] as f32, p[1] as f32, p[2] as f32], p[3] as f32 / 255.0 * alpha);
            }
        }
    }

    /// A round picture, as the console shows its users.
    pub fn disc(&mut self, img: &Image, x: f32, y: f32, d: f32) {
        if !meet(self.clip, [x as i32, y as i32, (x + d) as i32 + 1, (y + d) as i32 + 1]) {
            return;
        }
        let mut own = Canvas::new(d.ceil() as i32, d.ceil() as i32);
        own.picture(img, [0.0, 0.0, img.w as f32, img.h as f32], 0.0, 0.0, d, d, 1.0);
        for j in 0..own.h {
            for i in 0..own.w {
                let (dx, dy) = (i as f32 + 0.5 - d / 2.0, j as f32 + 0.5 - d / 2.0);
                let cover = (d / 2.0 - (dx * dx + dy * dy).sqrt() + 0.5).clamp(0.0, 1.0);
                let p = own.px[(j * own.w + i) as usize];
                if p[3] > 0 {
                    let a = p[3] as f32;
                    self.over(x as i32 + i, y as i32 + j, [0, 1, 2].map(|k| p[k] as f32 * 255.0 / a), a / 255.0 * cover);
                }
            }
        }
    }

    /// One row as the game takes it: alpha, red, green, blue, not multiplied.
    pub fn row(&self, y: i32, out: &mut [u32]) {
        let from = (y * self.w) as usize;
        for (o, p) in out.iter_mut().zip(&self.px[from..from + self.w as usize]) {
            let a = p[3] as u32;
            let c = |v: u8| (v as u32 * 255 + a / 2).checked_div(a).unwrap_or(0).min(255);
            *o = a << 24 | c(p[0]) << 16 | c(p[1]) << 8 | c(p[2]);
        }
    }
}

/// Pictures of the options screen, read from the player's own copy of the game. Without them
/// everything is drawn with plain shapes.
#[derive(Default)]
pub struct Art {
    pub window: Option<Image>,
    pub button_on: Option<Image>,
    pub button_off: Option<Image>,
    pub title: Option<Image>,
}

impl Art {
    pub fn load(data: &Path) -> Art {
        let mut art = Art::default();
        let mut read = || -> Result<(), String> {
            let mut cpk = cpk::Cpk::open(data)?;
            let at = cpk.entries.iter().position(|e| e.path.to_ascii_uppercase().ends_with("/D_OPTION.AMB")).ok_or("no D_OPTION.AMB")?;
            let archive = cpk.read(at)?;
            for e in amb::walk(&archive)? {
                let name = e.name.rsplit('/').next().unwrap_or_default().to_ascii_uppercase();
                let slot = match name.as_str() {
                    "D_OPT_TAB01.DDS" => &mut art.window,
                    "D_OPT_A_TAB02ON.DDS" => &mut art.button_on,
                    "D_OPT_A_TAB02OFF.DDS" => &mut art.button_off,
                    "D_OPT_TAB02.DDS" => &mut art.title,
                    _ => continue,
                };
                *slot = dds::decode(&archive[e.start..e.start + e.len]).ok();
            }
            Ok(())
        };
        if let Err(e) = read() {
            eprintln!("[panel] pictures of the game not read: {e}");
        }
        art
    }

    /// The window of the Settings screen: one corner, turned to the four sides.
    pub fn window(&self, c: &mut Canvas, x: f32, y: f32, w: f32, h: f32) {
        c.round(x, y, w, h, 20.0, 0x06283a, 0x041622, 0.90, None);
        let Some(img) = &self.window else {
            c.round(x, y, w, h, 20.0, 0x2aa6a0, 0x147a78, 1.0, Some(3.0));
            return;
        };
        let (k, iw, ih) = (24.0, img.w as f32, img.h as f32);
        let (xs, ys) = ([x, x + k, x + w - k, x + w], [y, y + k, y + h - k, y + h]);
        let cut = |i: usize, all: f32| match i {
            0 => (0.0, all * 0.97),
            1 => (all * 0.97, 0.001),
            _ => (all * 0.97, -all * 0.97),
        };
        for j in 0..3 {
            for i in 0..3 {
                let ((u, uw), (v, vh)) = (cut(i, iw), cut(j, ih));
                c.picture(img, [u, v, uw, vh], xs[i], ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j], 0.85);
            }
        }
    }

    pub fn button(&self, c: &mut Canvas, x: f32, y: f32, w: f32, h: f32, on: bool, alpha: f32) {
        match if on { &self.button_on } else { &self.button_off } {
            // The picture of the button ends at 0.8086 of its texture; its ends keep their shape.
            Some(img) => {
                let (iw, ih) = (img.w as f32 * 0.8086, img.h as f32);
                let end = (h / ih * iw * 0.16).min(w / 3.0);
                let cut = iw * 0.16;
                c.picture(img, [0.0, 0.0, cut, ih], x, y, end, h, alpha);
                c.picture(img, [cut, 0.0, iw - 2.0 * cut, ih], x + end, y, w - 2.0 * end, h, alpha);
                c.picture(img, [iw - cut, 0.0, cut, ih], x + w - end, y, end, h, alpha);
            }
            None => {
                let (top, bottom) = if on { (0x1a6cf0, 0x0838b0) } else { (0x122a50, 0x081428) };
                c.round(x, y, w, h, 12.0, top, bottom, alpha, None);
                c.round(x, y, w, h, 12.0, 0xffffff, if on { 0x9cd0ff } else { 0x405070 }, alpha, Some(2.5));
            }
        }
    }
}

/// Texts in the lettering of the game's textures. The same text is drawn once.
pub struct Letters {
    lang: String,
    fonts: HashMap<String, text::Fonts>,
    drawn: HashMap<(&'static str, String, u32), Image>,
    wrapped: HashMap<(&'static str, String, u32, u32), Vec<String>>,
}

pub enum Align {
    Left,
    Centre,
    Right,
}

const LINE: usize = 56;

impl Letters {
    pub fn new(lang: &str) -> Self {
        Self { lang: lang.into(), fonts: HashMap::new(), drawn: HashMap::new(), wrapped: HashMap::new() }
    }

    /// The language whose letters can write it: a name may be in another alphabet.
    fn language(&mut self, words: &str) -> String {
        let mut best = (usize::MAX, self.lang.clone());
        for lang in [self.lang.as_str(), "ja", "zh-CN", "zh-TW", "ko"].map(str::to_string) {
            let missing = self.fonts.entry(lang.clone()).or_insert_with(|| text::Fonts::new(&lang)).missing_anywhere(words).len();
            if missing < best.0 {
                best = (missing, lang);
            }
            if best.0 == 0 {
                break;
            }
        }
        best.1
    }

    fn image(&mut self, look: &'static str, words: &str, size: f32) -> &Image {
        // Braces name icons there.
        let words: String = words.chars().filter(|c| !c.is_control()).map(|c| match c { '{' => '(', '}' => ')', c => c }).collect();
        let key = (look, words, (size * 100.0) as u32);
        if self.drawn.len() > 400 {
            self.drawn.clear();
        }
        if !self.drawn.contains_key(&key) {
            let lang = self.language(&key.1);
            let height = (LINE as f32 * size).ceil() as usize;
            let made = style::style(look).and_then(|s| text::line(&self.fonts[&lang], &s, &key.1, SCALE * size, height));
            self.drawn.insert(key.clone(), made.unwrap_or_else(|| Image::new(1, height)));
        }
        &self.drawn[&key]
    }

    pub fn width(&mut self, look: &'static str, words: &str, size: f32) -> f32 {
        if words.is_empty() { 0.0 } else { self.image(look, words, size).w as f32 }
    }

    /// Makes the picture of a text before it is needed. False: it was there.
    pub fn prepare(&mut self, look: &'static str, words: &str) -> bool {
        let before = self.drawn.len();
        self.width(look, words, 1.0);
        self.drawn.len() != before
    }

    /// `y` is the middle of the line. A text wider than `room` is narrowed.
    #[allow(clippy::too_many_arguments)]
    pub fn draw(&mut self, c: &mut Canvas, look: &'static str, words: &str, x: f32, y: f32, align: Align, room: f32, size: f32, alpha: f32) {
        if words.trim().is_empty() {
            return;
        }
        let img = self.image(look, words, size);
        let (w, h) = (img.w as f32, img.h as f32);
        let k = if w > room { room / w } else { 1.0 };
        let left = match align {
            Align::Left => x,
            Align::Centre => x - w * k / 2.0,
            Align::Right => x - w * k,
        };
        if k == 1.0 {
            c.stamp(img, left.round() as i32, (y - h / 2.0).round() as i32, alpha);
        } else {
            c.picture(img, [0.0, 0.0, w, h], left, y - h * k.max(0.8) / 2.0, w * k, h * k.max(0.8), alpha);
        }
    }

    /// Cut into lines of at most `width` pixels.
    pub fn wrap(&mut self, look: &'static str, words: &str, width: f32, size: f32) -> Vec<String> {
        let key = (look, words.to_string(), width as u32, (size * 100.0) as u32);
        if let Some(lines) = self.wrapped.get(&key) {
            return lines.clone();
        }
        if self.wrapped.len() > 100 {
            self.wrapped.clear();
        }
        let lines = self.cut(look, words, width, size);
        self.wrapped.insert(key, lines.clone());
        lines
    }

    fn cut(&mut self, look: &str, words: &str, width: f32, size: f32) -> Vec<String> {
        let lang = self.language(words);
        let Some(s) = style::style(look) else { return vec![words.into()] };
        text::lines(&self.fonts[&lang], &s, words, width / (SCALE * size))
    }
}
