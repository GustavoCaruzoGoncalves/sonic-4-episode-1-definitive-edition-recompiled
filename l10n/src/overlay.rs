//! Builds the overlay for one language: redraws the text textures and packs the
//! changed archives so that the original data.cpk never has to be modified.
//!
//! File format (little endian):
//!   "S4LP0001"  u64 cpk size  u64 toc offset  u64 toc length  u64 toc FNV-1a
//!   char[16] language  u32 segment count  u32 reserved
//!   segments: u64 file offset, u64 length, u64 position in this file
//!   data

use crate::amb::{self, Anchor};
use crate::cpk::Cpk;
use crate::raster::Image;
use crate::text::{self, Align, Fit, Fonts, Icons, Spec};
use crate::{catalog, dds, glyphs, layla, slot, style};
use std::collections::BTreeMap;
use std::path::Path;

const LAYOUT: &str = include_str!("../catalog/layout.txt");
const SLOTS: [&str; 6] = ["US", "FR", "GE", "IT", "SP", "JP"];
pub const MAGIC: &[u8; 8] = b"S4LP0001";

#[derive(Debug, Clone)]
pub struct Drawn {
    pub archive: String,
    pub texture: String,
    pub id: String,
    pub style: String,
    pub fit: Fit,
}

#[derive(Default)]
pub struct Report {
    pub drawn: Vec<Drawn>,
    /// Texts without a translation, as "identifier (texture)".
    pub missing: Vec<String>,
    /// Characters without a glyph in the bundled fonts.
    pub no_glyph: Vec<String>,
}

pub struct Built {
    pub patch: Vec<u8>,
    pub report: Report,
    pub textures: Vec<(String, Image)>,
    /// The lines of `glyphs` for the redrawn textures that show buttons.
    pub glyphs: String,
}

#[derive(Debug)]
pub struct Texture {
    pub name: String,
    over: bool,
    ops: Vec<Vec<String>>,
}

#[derive(Debug)]
pub struct Archive {
    pub path: String,
    pub textures: Vec<Texture>,
}

/// The layout for a slot; lines meant for other slots are dropped.
pub fn layout(slot: &str) -> Result<Vec<Archive>, String> {
    let mut out: Vec<Archive> = Vec::new();
    for (n, line) in LAYOUT.lines().enumerate() {
        let mut w: Vec<String> = line.split_whitespace().map(str::to_string).collect();
        if w.is_empty() || w[0].starts_with('#') {
            continue;
        }
        let err = |m: &str| format!("layout.txt:{}: {m}", n + 1);
        if let Some(only) = w[0].strip_prefix('[').and_then(|s| s.strip_suffix(']')) {
            let applies = only.split(',').any(|s| s == slot);
            w.remove(0);
            if !applies {
                continue;
            }
        }
        match w[0].as_str() {
            "A" => out.push(Archive { path: w[1].replace('@', slot), textures: vec![] }),
            "T" => {
                let a = out.last_mut().ok_or_else(|| err("texture before archive"))?;
                a.textures.push(Texture {
                    name: w[1].clone(),
                    over: w.get(2).is_some_and(|s| s == "over"),
                    ops: vec![],
                });
            }
            _ => out
                .last_mut()
                .and_then(|a| a.textures.last_mut())
                .ok_or_else(|| err("operation before texture"))?
                .ops
                .push(w),
        }
    }
    Ok(out)
}

impl Texture {
    pub fn ids(&self) -> impl Iterator<Item = (&str, &str)> {
        self.ops.iter().filter(|o| o[0] == "+").map(|o| (o[1].as_str(), o[2].as_str()))
    }
}

/// Finds a texture by base name, preferring the one of the slot.
fn find_texture(files: &[amb::Entry], base: &str, slot: &str) -> Option<usize> {
    let stem = |e: &amb::Entry| {
        let n = e.name.rsplit(['/', '\\']).next().unwrap_or("").to_ascii_uppercase();
        n.strip_suffix(".DDS").map(str::to_string)
    };
    let pick = |want: &str| files.iter().position(|e| stem(e).as_deref() == Some(want));
    // Some per-language archives keep the "_JP" names of the archive they were made from.
    pick(&format!("{base}_{slot}"))
        .or_else(|| pick(base))
        .or_else(|| SLOTS.iter().find_map(|s| pick(&format!("{base}_{s}"))))
}

fn nums<T: std::str::FromStr>(w: &[String]) -> Result<Vec<T>, String> {
    w.iter().map(|s| s.parse().map_err(|_| format!("layout: bad number {s}"))).collect()
}

struct Job<'a> {
    lang: &'a str,
    slot: &'a str,
    fonts: &'a Fonts,
    texts: &'a BTreeMap<String, String>,
    partial: bool,
}

struct Outcome {
    data: Vec<u8>,
    changed: bool,
    report: Report,
    textures: Vec<(String, Image)>,
    glyphs: String,
}

fn paint(job: &Job, archive: &Archive, mut data: Vec<u8>) -> Result<Outcome, String> {
    let files = amb::walk(&data).map_err(|e| format!("{}: {e}", archive.path))?;
    let mut report = Report::default();
    let mut textures = Vec::new();
    let mut prompts = String::new();
    let mut changed = false;
    // Words that a slot does not use have no text left (and no real texture). `blank`
    // is the exception: it hides a word on purpose.
    let draws = |t: &&Texture| t.ops.iter().any(|o| o[0] == "+" || o[0] == "blank");
    for tex in archive.textures.iter().filter(draws) {
        let at = |e: String| format!("{}/{}: {e}", archive.path, tex.name);
        let missing: Vec<&str> =
            tex.ids().map(|(id, _)| id).filter(|id| !job.texts.contains_key(*id)).collect();
        if !missing.is_empty() {
            // The retail Japanese set is complete except for the texts we list.
            if !job.partial {
                report.missing.extend(missing.iter().map(|id| format!("{id} ({})", tex.name)));
            }
            continue;
        }
        let i = find_texture(&files, &tex.name, job.slot)
            .ok_or_else(|| at("texture not found in this game version".into()))?;
        let range = files[i].start..files[i].start + files[i].len;
        let original = dds::decode(&data[range.clone()]).map_err(at)?;
        let mut img =
            if tex.over { original.clone() } else { Image::new(original.w, original.h) };
        let mut icons = Icons::new();
        let mut fits: BTreeMap<&str, Fit> = BTreeMap::new();
        let retail = glyphs::is_retail(glyphs::key(&data[range.clone()]).map_err(at)?.0);
        for op in &tex.ops {
            match op[0].as_str() {
                "keep" => {
                    let v: Vec<usize> = nums(&op[1..5])?;
                    img.put(&original.crop(v[0], v[1], v[2], v[3]), v[0], v[1]);
                }
                "blank" => img = Image::new(original.w, original.h),
                "clear" => {
                    let v: Vec<usize> = nums(&op[1..5])?;
                    img.put(&Image::new(v[2], v[3]), v[0], v[1]);
                }
                "hfill" => {
                    let v: Vec<usize> = nums(&op[1..6])?;
                    let col = img.crop(v[4], v[1], 1, v[3]);
                    (v[0]..v[0] + v[2]).for_each(|x| img.put(&col, x, v[1]));
                }
                "vfill" => {
                    let v: Vec<usize> = nums(&op[1..5])?;
                    let (top, end) = (img.crop(v[0], v[1] - 1, v[2], 1), img.crop(v[0], v[1] + v[3], v[2], 1));
                    for y in 0..v[3] {
                        let k = (y + 1) as f32 / (v[3] + 1) as f32;
                        for x in 0..v[2] {
                            let (a, b) = (top.get(x, 0), end.get(x, 0));
                            let mix = |c: usize| (a[c] as f32 * (1.0 - k) + b[c] as f32 * k).round() as u8;
                            img.px[(v[1] + y) * original.w + v[0] + x] = std::array::from_fn(mix);
                        }
                    }
                }
                "icon" => {
                    for c in op[2..].chunks(5).filter(|c| c[0] == job.slot) {
                        let v: Vec<usize> = nums(&c[1..5])?;
                        icons.insert(op[1].clone(), original.crop(v[0], v[1], v[2], v[3]));
                    }
                }
                "+" => {
                    let (id, look) = (op[1].as_str(), op[2].as_str());
                    let st = style::style(look).ok_or_else(|| at(format!("unknown style {look}")))?;
                    let v: Vec<f32> = nums(&op[3].split(',').map(String::from).collect::<Vec<_>>())?;
                    let size = |v: f32, o: f32, full: usize| if v > 0.0 { v } else { full as f32 - o + v };
                    let mut s = Spec {
                        style: &st,
                        x: v[0],
                        y: v[1],
                        w: size(v[2], v[0], original.w),
                        h: size(v[3], v[1], original.h).min(original.h as f32 - v[1]),
                        base: 0.0,
                        pitch: 35.0,
                        lines: 1,
                        align: match op[4].as_str() {
                            "l" => Align::Left,
                            "c" => Align::Center,
                            "r" => Align::Right,
                            "bl" => Align::Block,
                            o => return Err(at(format!("unknown alignment {o}"))),
                        },
                        middle: false,
                    };
                    for o in &op[5..] {
                        let value = |s: &str| s.parse::<f32>().map_err(|_| at(format!("bad option {o}")));
                        match o.split_once('=') {
                            Some(("b", n)) => s.base = value(n)?,
                            Some(("p", n)) => s.pitch = value(n)?,
                            Some(("n", n)) => s.lines = value(n)? as usize,
                            None if o == "mid" => s.middle = true,
                            _ => return Err(at(format!("bad option {o}"))),
                        }
                    }
                    let t = &job.texts[id];
                    let lost = job.fonts.missing(st.role, t);
                    if !lost.is_empty() {
                        report.no_glyph.push(format!("{id} ({}): {lost:?}", tex.name));
                    }
                    let fit = text::draw(&mut img, job.fonts, &icons, t, &s);
                    fits.insert(id, fit.clone());
                    report.drawn.push(Drawn {
                        archive: archive.path.clone(),
                        texture: tex.name.clone(),
                        id: id.into(),
                        style: look.into(),
                        fit,
                    });
                }
                "region" => {
                    let anchor = match op[2].as_str() {
                        "c" => Anchor::Center,
                        "r" => Anchor::Right,
                        _ => Anchor::Full,
                    };
                    // Twice the left margin keeps centred words centred.
                    let f = fits.get(op[3].as_str()).ok_or_else(|| at("region before its text".into()))?;
                    let width = f.right + if anchor == Anchor::Center { f.left.min(8.0) } else { 3.0 };
                    // "o": the word is left-aligned in its texture and the sprite is placed so
                    // that the official word looks centred; do the same for ours.
                    let by = (op[2] == "o").then(|| {
                        let c = original.columns(op.get(4).and_then(|v| v.parse().ok()).unwrap_or(original.h));
                        ((c.0 + c.1) as f32 / 2.0 - (f.left + f.right) / 2.0).round()
                    });
                    let mut done = false;
                    for a in files.iter().filter(|a| {
                        a.name.to_ascii_uppercase().ends_with(".AMA")
                            && (archive.path.contains(&format!("_{}.", job.slot))
                                || a.name.contains(&format!("_{}.", job.slot)))
                    }) {
                        let ama = &mut data[a.start..a.start + a.len];
                        done |= match by {
                            Some(by) => amb::shift(ama, &op[1], by),
                            None => amb::widen(ama, &op[1], anchor, width, (original.w, original.h)),
                        };
                    }
                    if !done {
                        return Err(at(format!("sprite {} not found", op[1])));
                    }
                }
                o => return Err(at(format!("unknown operation {o}"))),
            }
        }
        img.bleed();
        dds::encode_into(&mut data[range.clone()], &img).map_err(at)?;
        let buttons: Vec<glyphs::Rect> = fits
            .values()
            .flat_map(|f| &f.icons)
            .filter_map(|i| Some((glyphs::button(&i.0)?.to_string(), i.1, i.2, i.3, i.4)))
            .collect();
        if !buttons.is_empty() {
            prompts += &glyphs::line(&data[range.clone()], &buttons, retail).map_err(at)?;
        }
        textures.push((tex.name.clone(), dds::decode(&data[range]).map_err(at)?));
        changed = true;
    }
    if changed && !archive.path.contains(&format!("_{}.", job.slot)) {
        // Shared archives hold every language; the ones never shown in this session
        // are emptied, which leaves room for the new textures.
        let own = |n: &str| n.contains(&format!("_{}.", job.slot)) || n.contains("_US.");
        for e in &files {
            let n = e.name.rsplit('/').next().unwrap_or("").to_ascii_uppercase();
            let other = SLOTS.iter().any(|s| n.ends_with(&format!("_{s}.DDS")));
            let family = n.starts_with("G_RSLT_") || n.starts_with("G_START_TEX_") || n.starts_with("G_OVER_")
                || n.starts_with("G_MSG_TEX_") || n.starts_with("D_LOAD_TEXT_") || n.starts_with("G_FIX_SP_TEX_");
            if other && family && !own(&n) && e.len > 128 {
                data[e.start + 128..e.start + e.len].fill(0);
            }
        }
    }
    let _ = job.lang;
    Ok(Outcome { data, changed, report, textures, glyphs: prompts })
}

/// Splits the layout's archives between the available cores.
fn paint_all(job: &Job, list: &[Archive], data: Vec<Vec<u8>>) -> Result<Vec<(Outcome, Vec<u8>)>, String> {
    let n = list.len();
    let next = std::sync::atomic::AtomicUsize::new(0);
    let input: Vec<_> = data.into_iter().map(|d| std::sync::Mutex::new(Some(d))).collect();
    let output: Vec<_> = (0..n).map(|_| std::sync::Mutex::new(None)).collect();
    let workers = std::thread::available_parallelism().map_or(2, |v| v.get()).min(n);
    std::thread::scope(|s| {
        for _ in 0..workers {
            s.spawn(|| loop {
                let i = next.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                if i >= n {
                    break;
                }
                let d = input[i].lock().unwrap().take().unwrap();
                let r = paint(job, &list[i], d).map(|o| {
                    let packed = if o.changed { layla::compress(&o.data) } else { None };
                    let packed = packed.unwrap_or_else(|| o.data.clone());
                    (o, packed)
                });
                *output[i].lock().unwrap() = Some(r);
            });
        }
    });
    output.into_iter().map(|m| m.into_inner().unwrap().unwrap()).collect()
}

pub fn fnv1a(b: &[u8]) -> u64 {
    b.iter().fold(0xcbf2_9ce4_8422_2325, |h, &c| (h ^ c as u64).wrapping_mul(0x100_0000_01b3))
}

/// `Ok(None)` when the retail textures already cover the language.
pub fn build(path: &Path, lang: &str) -> Result<Option<Built>, String> {
    let texts = catalog::texts(lang).ok_or_else(|| format!("unsupported language {lang}"))?;
    let slot = slot(lang).ok_or_else(|| format!("unsupported language {lang}"))?;
    if !slot.redraw {
        return Ok(None);
    }
    let fonts = Fonts::new(lang);
    let job = Job { lang, slot: slot.suffix, fonts: &fonts, texts: &texts, partial: lang == "ja" };
    let list = layout(slot.suffix)?;
    let mut cpk = Cpk::open(path)?;
    let identity = (cpk.len, cpk.toc_at, cpk.toc.len() as u64, fnv1a(&cpk.stored_toc()));
    let mut index = Vec::new();
    let mut data = Vec::new();
    for a in &list {
        let i = cpk.find(&a.path).ok_or_else(|| format!("{} not found in data.cpk", a.path))?;
        index.push(i);
        data.push(cpk.read(i)?);
    }
    let results = paint_all(&job, &list, data)?;

    // Free space: the archives of the languages that this session never opens.
    let step = cpk.alignment();
    let up = |v: u64| v.div_ceil(step) * step;
    let mut donors: Vec<(u64, u64, usize, usize)> = Vec::new();
    for (k, a) in list.iter().enumerate() {
        let tag = format!("_{}.", slot.suffix);
        for other in SLOTS.iter().filter(|s| **s != "US" && **s != slot.suffix) {
            if !a.path.contains(&tag) {
                break;
            }
            if let Some(d) = cpk.find(&a.path.replace(&tag, &format!("_{other}."))) {
                let e = &cpk.entries[d];
                donors.push((up(e.offset), e.offset + e.size, d, k));
            }
        }
    }
    donors.sort_by_key(|d| std::cmp::Reverse(d.1.saturating_sub(d.0)));
    let mut used = vec![false; donors.len()];
    let mut segments: Vec<(u64, Vec<u8>)> = Vec::new();
    let mut report = Report::default();
    let mut textures = Vec::new();
    let mut order: Vec<usize> = (0..list.len()).filter(|&k| results[k].0.changed).collect();
    order.sort_by_key(|&k| std::cmp::Reverse(results[k].1.len()));
    for k in order {
        let packed = &results[k].1;
        let own = cpk.entries[index[k]].clone();
        let size = packed.len() as u64;
        let at = if size <= own.size {
            own.offset
        } else {
            let d = (0..donors.len())
                .rev()
                .find(|&d| donors[d].0 + size <= donors[d].1)
                .ok_or_else(|| format!("{}: no room for the localised version", list[k].path))?;
            let at = donors[d].0;
            donors[d].0 = up(at + size);
            used[d] = true;
            at
        };
        cpk.redirect(index[k], at, size, results[k].0.data.len() as u64)?;
        segments.push((at, packed.clone()));
    }
    for (d, _) in used.iter().enumerate().filter(|(_, u)| **u) {
        // Whatever still asks for the replaced language gets the current one.
        let e = cpk.entries[index[donors[d].3]].clone();
        cpk.redirect(donors[d].2, e.offset, e.size, e.extract)?;
    }
    segments.push((cpk.toc_at, cpk.stored_toc()));
    segments.sort_by_key(|s| s.0);
    let mut prompts = String::new();
    for (o, _) in results {
        prompts += &o.glyphs;
        report.drawn.extend(o.report.drawn);
        report.missing.extend(o.report.missing);
        report.no_glyph.extend(o.report.no_glyph);
        textures.extend(o.textures);
    }

    let mut out = Vec::new();
    out.extend_from_slice(MAGIC);
    for v in [identity.0, identity.1, identity.2, identity.3] {
        out.extend_from_slice(&v.to_le_bytes());
    }
    let mut tag = [0u8; 16];
    tag[..lang.len()].copy_from_slice(lang.as_bytes());
    out.extend_from_slice(&tag);
    out.extend_from_slice(&(segments.len() as u32).to_le_bytes());
    out.extend_from_slice(&0u32.to_le_bytes());
    let mut at = (out.len() + 24 * segments.len()) as u64;
    for (o, d) in &segments {
        for v in [*o, d.len() as u64, at] {
            out.extend_from_slice(&v.to_le_bytes());
        }
        at += d.len() as u64;
    }
    segments.iter().for_each(|(_, d)| out.extend_from_slice(d));
    Ok(Some(Built { patch: out, report, textures, glyphs: prompts }))
}
