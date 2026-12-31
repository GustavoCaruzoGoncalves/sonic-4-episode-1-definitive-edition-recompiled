//! Textures of the phone version 1.5 (iPhone, iPad and Android) for the console's files,
//! from the player's own copy. See docs/PHONE_TEXTURES.md.
//!
//! `convert` writes them once as two folders in the form of mods, which `mods::build` then
//! takes like any other: `BEST` with what is better there, `REST` with everything else.

use crate::raster::Image;
use crate::{amb, dds, lzma, pvr};
use std::collections::BTreeMap;
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;
use std::sync::Mutex;

/// What is taken: the archive there, the one here, and the names. Only pictures that were
/// compared and are the better ones: characters, enemies and bosses are painted with
/// light and shadow where the console has flat colours, a few others are twice the size.
/// Every one has its parts where the console's models look for them.
const TAKEN: &[(&str, &str, &[&str])] = &[
    own("G_COM/PLY/SON_TEX.AMB", &[
        "CHR_SONIC_BODY01_DIF", "CHR_SONIC_CLOTH_DIF", "CHR_SONIC_EYE_DIF_L", "CHR_SONIC_EYE_DIF_R", "CHR_SONIC_SHOES_DIF", "CHR_SONIC_SPIN_DEF",
    ]),
    own("G_COM/PLY/SSON_TEX.AMB", &[
        "CHR_SSONIC_BODY01_DIF", "CHR_SSONIC_CLOTH_DIF", "CHR_SSONIC_EYE_DIF", "CHR_SSONIC_EYE_L_DIF", "CHR_SSONIC_SHOES_DIF", "CHR_SSONIC_SPIN_DEF",
    ]),
    own("G_COM/ENE/ENE_HARI_TEX.AMB", &["TEX_HARISENBO", "TEX_HARIASENBO_R"]),
    own("G_COM/GMK/GMK_ITEM_TEX.AMB", &["GMK_ITEM"]),
    own("G_ZONE1/ENE/ENE_GABU_TEX.AMB", &["GABU_DEF"]),
    own("G_ZONE1/ENE/ENE_MEREON_TEX.AMB", &["MEREON_BODY", "MEREON_BODY_ROCKET"]),
    own("G_ZONE1/ENE/ENE_MOTORA_TEX.AMB", &["MOTORA_BODY"]),
    own("G_ZONE1/ENE/ENE_STING_TEX.AMB", &["STINGER_BODY"]),
    own("G_ZONE1/GMK/GMK_T_ROPE_TEX.AMB", &["GMK_T_ROPE"]),
    own("G_ZONE1/BOSS/BOSS01.AMB/BOSS01_TEX.AMB", &["BOSS_01", "EG_BODY", "EG_HEAD", "EG_WRIST_01"]),
    own("G_ZONE2/ENE/ENE_GARDON_TEX.AMB", &["GA-DON"]),
    own("G_ZONE2/ENE/ENE_HARO_TEX.AMB", &["HAROGEN"]),
    own("G_ZONE2/BOSS/BOSS02.AMB/BOSS02_TEX.AMB", &["BOSS_02"]),
    // In this zone alone the phone has the flat Eggman too; the same model gets the
    // painted one of the others.
    ("G_ZONE1/BOSS/BOSS01.AMB/BOSS01_TEX.AMB", "G_ZONE2/BOSS/BOSS02.AMB/BOSS02_TEX.AMB", &["EG_BODY", "EG_HEAD", "EG_WRIST_01"]),
    own("G_ZONE3/ENE/ENE_BUKU_TEX.AMB", &["BUKUBUKU"]),
    own("G_ZONE3/ENE/ENE_MOGU_TEX.AMB", &["MOGURIN_BODY", "MOGURIN_CATERPILLAR"]),
    own("G_ZONE3/ENE/ENE_UNIDES_TEX.AMB", &["UNIDESU_BODY"]),
    own("G_ZONE3/ENE/ENE_UNIUNI_TEX.AMB", &["UNIUNI_BODY"]),
    own("G_ZONE3/EFF/EFF_ZONE3.AMB/EFF_ZONE3_TEX.AMB", &["BUBBLE1", "BUBBLE2"]),
    own("G_ZONE3/BOSS/BOSS03.AMB/BOSS03_TEX.AMB", &["BOSS_01", "EG_BODY", "EG_HEAD", "EG_WRIST_01"]),
    own("G_ZONE4/ENE/ENE_KAMA_TEX.AMB", &["KAMAKILLER"]),
    own("G_ZONE4/ENE/ENE_KANI_TEX.AMB", &["KANIPANCHI"]),
    own("G_ZONE4/ENE/ENE_T_STAR_TEX.AMB", &["TERUSTAR"]),
    // BOSS04_BALL is left out: the phone draws that ball in another way.
    own("G_ZONE4/BOSS/BOSS04.AMB/BOSS04_TEX.AMB", &[
        "BOSS_04", "BOSS_04_CAP", "CHIBI_CAP", "CHIBI_CAP_GIGA", "CHIBI_CAP_HISP", "CHIBI_EGG", "EG_BODY", "EG_HEAD", "EG_WRIST_01",
    ]),
    own("G_ZONEF/BOSS/BOSS05.AMB/BOSS05_TEX.AMB", &["FINAL_BOSS", "FINAL_BOSS_ARM", "FINAL_BOSS_LEG"]),
];

const fn own(path: &'static str, names: &'static [&'static str]) -> (&'static str, &'static str, &'static [&'static str]) {
    (path, path, names)
}

/// Pictures with transparent parts. All others are solid on the console, whatever the
/// phone's compression made of them.
const CLEAR: &[&str] = &["GMK_ITEM", "BUBBLE1", "BUBBLE2"];

/// Glass on the console and solid on the phone: keeps the console's transparency.
const GLASS: &[&str] = &["HAROGEN"];

/// The two folders that `convert` writes.
pub const BEST: &str = "best";
pub const REST: &str = "rest";

/// Everything else that has a place here: pictures of the same name and drawing, and the
/// stages, whose pictures are parts of large sheets there. The places were found by
/// comparing the pictures; what was not found for certain is not in the list.
///
///   /<archive>
///   NAME <how>                      the same archive and name there
///   NAME SHEET x y w h W H <how>    a part of a sheet, and the size it has here
///
/// y counts in the file as it is, where the pictures are the other way up.
/// How: `v` other way up, `m` mirrored, `o` solid, `a` with the console's transparency.
const LIST: &str = include_str!("mobile_rest.txt");

struct Row<'a> {
    name: &'a str,
    from: &'a str,
    /// x, y, width and height there, width and height here.
    part: Option<[usize; 6]>,
    turned: bool,
    mirrored: bool,
    solid: bool,
    keep: bool,
}

/// What to take from one archive for one archive.
struct Job<'a> {
    from: &'a str,
    to: &'a str,
    folder: &'static str,
    rows: Vec<Row<'a>>,
}

fn jobs() -> Vec<Job<'static>> {
    let best = |(from, to, names): &(&'static str, &'static str, &'static [&'static str])| Job {
        from,
        to,
        folder: BEST,
        rows: names
            .iter()
            .map(|n| Row { name: n, from: n, part: None, turned: true, mirrored: false, solid: !CLEAR.contains(n), keep: GLASS.contains(n) })
            .collect(),
    };
    let mut out: Vec<Job> = TAKEN.iter().map(best).collect();
    for line in LIST.lines() {
        if let Some(path) = line.strip_prefix('/') {
            out.push(Job { from: path, to: path, folder: REST, rows: vec![] });
            continue;
        }
        let f: Vec<&str> = line.split(' ').collect();
        let (&[name, .., how], Some(job)) = (&f[..], out.last_mut()) else { continue };
        let part = (f.len() == 9).then(|| [2, 3, 4, 5, 6, 7].map(|i| f[i].parse().unwrap_or(0)));
        let has = |c| how.contains(c);
        let from = if part.is_some() { f[1] } else { name };
        job.rows.push(Row { name, from, part, turned: has('v'), mirrored: has('m'), solid: has('o'), keep: has('a') });
    }
    // A sheet is unpacked once for all its parts.
    out.iter_mut().for_each(|j| j.rows.sort_by_key(|r| r.from));
    out
}

/// How many textures `convert` writes to `BEST` and to `REST`.
pub fn count() -> (usize, usize) {
    let of = |folder| jobs().iter().filter(|j| j.folder == folder).map(|j| j.rows.len()).sum();
    (of(BEST), of(REST))
}

#[derive(Debug, PartialEq)]
pub enum Error {
    /// Another file or another version.
    Wrong(String),
    Other(String),
}

fn word(b: &[u8], o: usize) -> Option<usize> {
    Some(u32::from_le_bytes(b.get(o..o.checked_add(4)?)?.try_into().ok()?) as usize)
}

/// The files of an archive and of those inside it, in both forms the phone versions have:
/// rows of 16 bytes, or of 20 with room for larger places.
pub(crate) fn inside(b: &[u8]) -> Option<Vec<(String, usize, usize)>> {
    let mut out = Vec::new();
    files(b, 0, b.len(), "", 0, &mut out)?;
    Some(out.into_iter().map(|e| (e.name, e.start, e.len)).collect())
}

fn files(b: &[u8], at: usize, len: usize, pre: &str, depth: u32, out: &mut Vec<amb::Entry>) -> Option<()> {
    let a = b.get(at..at.checked_add(len)?)?;
    if a.get(..4)? != b"#AMB" || depth > 6 {
        return None;
    }
    let (row, size, names) = if word(a, 4)? & 0xff == 0x28 { (20, 8, word(a, 0x20)?) } else { (16, 4, word(a, 0x1c)?) };
    let (n, table) = (word(a, 0x10)?, word(a, 0x14)?);
    if n > a.len() / row {
        return None;
    }
    for i in 0..n {
        let (o, l) = (word(a, table.checked_add(row * i)?)?, word(a, table.checked_add(row * i + size)?)?);
        if o == 0 || l == 0 {
            continue;
        }
        let name = if names == 0 {
            i.to_string()
        } else {
            a.get(names.checked_add(32 * i)?..)?.iter().take(32).take_while(|c| **c != 0).map(|&c| c as char).collect()
        };
        let name = format!("{pre}{name}");
        if a.get(o..o.checked_add(l)?)?.starts_with(b"#AMB") {
            files(b, at + o, l, &format!("{name}/"), depth + 1, out)?;
        } else {
            out.push(amb::Entry { name, start: at + o, len: l });
        }
    }
    Some(())
}

fn key(p: &str) -> String {
    let u = p.replace('\\', "/").to_ascii_uppercase();
    u.split('/').filter(|p| !p.is_empty() && *p != ".").collect::<Vec<_>>().join("/")
}

/// The archive with everything of version 1.5 (`resources.dz`, and the .obb of Android):
/// files in pieces, each on its own.
pub(crate) struct Package<R> {
    from: R,
    /// The pieces of each file.
    files: BTreeMap<String, Vec<usize>>,
    /// Place, room up to the next one, size when unpacked, and kind.
    pieces: Vec<(u64, u64, usize, usize)>,
}

const PLAIN: usize = 0x100;
const LZMA: usize = 0x200;

/// In the .obb: the archive with the pictures for good screens. The other one has them
/// at half the size.
const GOOD: &str = "HIGH.DZ";

struct Piece {
    b: Vec<u8>,
    size: usize,
    packed: bool,
}

/// A file from its pieces.
fn unpacked(list: Vec<Piece>) -> Option<Vec<u8>> {
    let mut out = Vec::new();
    for p in list {
        match p.packed {
            true => out.extend(lzma::decode(&p.b, p.size)?),
            false => out.extend_from_slice(p.b.get(..p.size)?),
        }
    }
    Some(out)
}

impl<R: Read + Seek> Package<R> {
    pub(crate) fn open(mut from: R) -> Option<Self> {
        let end = from.seek(SeekFrom::End(0)).ok()?;
        let outer = Self::part(from, 0, end)?;
        let Some(inner) = outer.files.get(GOOD) else { return Some(outer) };
        match (&inner[..], inner.first().and_then(|i| outer.pieces.get(*i))) {
            ([_], Some(&(at, _, size, PLAIN))) if at + size as u64 <= end => Self::part(outer.from, at, at + size as u64),
            _ => None,
        }
    }

    fn part(mut from: R, start: u64, end: u64) -> Option<Self> {
        from.seek(SeekFrom::Start(start)).ok()?;
        let mut head = Vec::new();
        from.by_ref().take(1 << 20).read_to_end(&mut head).ok()?;
        if head.get(..4)? != b"DTRZ" {
            return None;
        }
        let half = |at: &mut usize| {
            *at += 2;
            Some(u16::from_le_bytes(head.get(*at - 2..*at)?.try_into().ok()?) as usize)
        };
        let mut at = 4;
        let (n, dirs) = (half(&mut at)?, half(&mut at)?);
        at += 1; // the version of the format
        let mut names = Vec::new();
        for _ in 0..n + dirs.checked_sub(1)? {
            let len = head.get(at..)?.iter().position(|c| *c == 0)?;
            names.push(String::from_utf8_lossy(&head[at..at + len]).into_owned());
            at += len + 1;
        }
        let mut files = BTreeMap::new();
        for name in &names[..n] {
            let dir = match half(&mut at)? {
                0 => "",
                d => names.get(n + d - 1)?,
            };
            let mut list = Vec::new();
            loop {
                match half(&mut at)? {
                    0xffff => break,
                    piece => list.push(piece),
                }
            }
            files.insert(key(&format!("{dir}/{name}")), list);
        }
        half(&mut at)?;
        let mut pieces = Vec::new();
        for _ in 0..half(&mut at)? {
            let flags = word(&head, at + 12)? & 0xffff;
            pieces.push((start + word(&head, at)? as u64, 0, word(&head, at + 8)?, flags));
            at += 16;
        }
        // The lengths in the table are those of the unpacked data.
        let mut starts: Vec<u64> = pieces.iter().map(|p| p.0).chain([end]).collect();
        starts.sort_unstable();
        for p in &mut pieces {
            p.1 = starts.iter().find(|s| **s > p.0)? - p.0;
        }
        Some(Package { from, files, pieces })
    }

    pub(crate) fn read(&mut self, name: &str) -> Option<Vec<u8>> {
        unpacked(self.packed(&key(name))?)
    }

    /// The pieces of a file as they are stored, with their sizes: reading needs the file,
    /// unpacking can go on beside it.
    fn packed(&mut self, name: &str) -> Option<Vec<Piece>> {
        let list = self.files.get(name)?.clone();
        list.into_iter()
            .map(|i| {
                let (at, room, size, flags) = *self.pieces.get(i)?;
                if flags & (LZMA | PLAIN) == 0 || size > 256 << 20 {
                    return None;
                }
                let mut b = Vec::new();
                self.from.seek(SeekFrom::Start(at)).ok()?;
                self.from.by_ref().take(room).read_to_end(&mut b).ok()?;
                Some(Piece { b, size, packed: flags & LZMA != 0 })
            })
            .collect()
    }
}

/// A part of a picture in another size, between the pixels where it gets larger.
fn part(from: &Image, [x, y, w, h, tw, th]: [usize; 6]) -> Option<Image> {
    if w == 0 || h == 0 || tw == 0 || th == 0 || tw > 4096 || th > 4096 || x + w > from.w || y + h > from.h {
        return None;
    }
    let mut to = Image::new(tw, th);
    let place = |i: usize, n: usize, t: usize| {
        let at = ((i as f32 + 0.5) * n as f32 / t as f32 - 0.5).clamp(0.0, (n - 1) as f32);
        (at as usize, (at as usize + 1).min(n - 1), at.fract())
    };
    for j in 0..th {
        let (y0, y1, v) = place(j, h, th);
        for i in 0..tw {
            let (x0, x1, u) = place(i, w, tw);
            let four = [(x0, y0, (1. - u) * (1. - v)), (x1, y0, u * (1. - v)), (x0, y1, (1. - u) * v), (x1, y1, u * v)];
            let mut sum = [0f32; 4];
            for (a, b, k) in four {
                let p = from.get(x + a, y + b);
                (0..4).for_each(|c| sum[c] += k * p[c] as f32);
            }
            to.px[j * tw + i] = sum.map(|c| (c + 0.5) as u8);
        }
    }
    Some(to)
}

/// The picture as the console has it.
fn picture(sheet: &Image, row: &Row) -> Option<Vec<u8>> {
    let mut to = match row.part {
        None => sheet.crop(0, 0, sheet.w, sheet.h),
        Some(p) if row.keep => {
            // The edges are those of the console, so there has to be colour a bit further.
            let mut own = sheet.crop(p[0], p[1], p[2].min(sheet.w.checked_sub(p[0])?), p[3].min(sheet.h.checked_sub(p[1])?));
            own.bleed();
            part(&own, [0, 0, p[2], p[3], p[4], p[5]])?
        }
        Some(p) => part(sheet, p)?,
    };
    if row.turned {
        let w = to.w;
        let lines: Vec<_> = to.px.chunks_exact(w).rev().flatten().copied().collect();
        to.px = lines;
    }
    if row.mirrored {
        let w = to.w;
        to.px.chunks_exact_mut(w).for_each(|l| l.reverse());
    }
    if row.solid || row.keep {
        to.px.iter_mut().for_each(|p| p[3] = 255);
    }
    let mut d = dds::compressed(&to, 1);
    if row.keep {
        dds::keep_alpha(&mut d);
    }
    Some(d)
}

/// Writes the textures to the folders `BEST` and `REST` in `out`. `package` is the
/// `resources.dz` of the application for iPhone and iPad, or the .obb of the one for Android.
pub fn convert(package: impl Read + Seek + Send, out: &Path) -> Result<(), Error> {
    let wrong = |what: &str| Error::Wrong(what.to_string());
    let package = Mutex::new(Package::open(package).ok_or_else(|| wrong("not a DTRZ archive"))?);
    let list = Mutex::new(jobs().into_iter());
    let next = || list.lock().ok()?.next();
    let one = |job: Job| -> Result<(), Error> {
        let from = job.from;
        let cut = from.find(".AMB").map_or(from.len(), |i| i + 4);
        let packed = package.lock().map_err(|_| wrong("stopped"))?.packed(&from[..cut]).ok_or_else(|| wrong(&from[..cut]))?;
        let data = unpacked(packed).ok_or_else(|| wrong(&from[..cut]))?;
        let mut inside = Vec::new();
        files(&data, 0, data.len(), "", 0, &mut inside).ok_or_else(|| wrong(from))?;
        let folder = from[cut..].trim_start_matches('/');
        let dir = out.join(job.folder).join(job.to);
        std::fs::create_dir_all(&dir).map_err(|e| Error::Other(format!("{}: {e}", dir.display())))?;
        for rows in job.rows.chunk_by(|a, b| a.from == b.from) {
            let name = rows[0].from;
            let want = key(&format!("{folder}/{name}.PVR"));
            let e = inside.iter().find(|e| key(&e.name) == want).ok_or_else(|| wrong(&format!("{from}: no {name}")))?;
            let sheet = pvr::decode(&data[e.start..e.start + e.len]).ok_or_else(|| wrong(&format!("{from}: {name}")))?;
            for row in rows {
                let d = picture(&sheet, row).ok_or_else(|| wrong(&format!("{from}: {}", row.name)))?;
                let at = dir.join(format!("{}.DDS", row.name));
                std::fs::write(&at, d).map_err(|e| Error::Other(format!("{}: {e}", at.display())))?;
            }
        }
        Ok(())
    };
    let work = || std::iter::from_fn(next).try_for_each(one);
    let threads = std::thread::available_parallelism().map_or(1, |n| n.get()).min(4);
    std::thread::scope(|s| {
        let others: Vec<_> = (1..threads).filter_map(|_| std::thread::Builder::new().spawn_scoped(s, work).ok()).collect();
        let mine = work();
        others.into_iter().map(|t| t.join().unwrap_or_else(|_| Err(wrong("stopped")))).fold(mine, |a, b| a.and(b))
    })?;
    for folder in [BEST, REST] {
        let note = out.join(folder).join(crate::mods::PAINTED);
        std::fs::write(&note, "; these textures have light and shadow painted in\n").map_err(|e| Error::Other(format!("{}: {e}", note.display())))?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    #[test]
    fn every_texture_is_taken_once() {
        let mut all: Vec<String> = jobs().iter().flat_map(|j| j.rows.iter().map(|r| format!("{}/{}", j.to, r.name))).collect();
        assert_eq!((all.len(), LIST.lines().filter(|l| !l.starts_with('/')).count()), (count().0 + count().1, count().1));
        all.sort();
        all.dedup();
        assert_eq!(all.len(), count().0 + count().1);
        assert!(jobs().iter().flat_map(|j| &j.rows).all(|r| r.part.is_none_or(|p| p[2..].iter().all(|n| *n > 0))));
        assert!(CLEAR.iter().chain(GLASS).all(|n| all.iter().any(|a| a.ends_with(&format!("/{n}")))));
    }

    fn amb(wide: bool, list: &[(&str, &[u8])]) -> Vec<u8> {
        let row = if wide { 20 } else { 16 };
        let head = if wide { 0x28 } else { 0x20 };
        let names = head + row * list.len();
        let mut b = vec![0; names + 32 * list.len()];
        let put = |b: &mut Vec<u8>, o: usize, v: usize| b[o..o + 4].copy_from_slice(&(v as u32).to_le_bytes());
        b[..4].copy_from_slice(b"#AMB");
        put(&mut b, 4, head);
        put(&mut b, 0x10, list.len());
        put(&mut b, 0x14, head);
        put(&mut b, if wide { 0x20 } else { 0x1c }, names);
        for (i, (name, data)) in list.iter().enumerate() {
            let at = b.len();
            put(&mut b, head + row * i, at);
            put(&mut b, head + row * i + if wide { 8 } else { 4 }, data.len());
            b[names + 32 * i..][..name.len()].copy_from_slice(name.as_bytes());
            b.extend_from_slice(data);
        }
        b
    }

    #[test]
    fn both_forms_of_archives() {
        for wide in [false, true] {
            let inner = amb(wide, &[(".\\A.PVR", b"one"), ("B.PVR", b"three")]);
            let b = amb(wide, &[("X_TEX.AMB", &inner), ("C.PVR", b"two")]);
            let mut l = Vec::new();
            files(&b, 0, b.len(), "", 0, &mut l).unwrap();
            let got: Vec<_> = l.iter().map(|e| (key(&e.name), &b[e.start..e.start + e.len])).collect();
            assert_eq!(got, [("X_TEX.AMB/A.PVR".into(), &b"one"[..]), ("X_TEX.AMB/B.PVR".into(), b"three"), ("C.PVR".into(), b"two")]);
            for n in 0..b.len() {
                let _ = files(&b[..n], 0, n, "", 0, &mut Vec::new());
                let mut b = b.clone();
                b[n] ^= 0xff;
                let _ = files(&b, 0, b.len(), "", 0, &mut Vec::new());
            }
        }
    }

    /// Two files of which one is in two pieces.
    fn package() -> (Vec<u8>, Vec<u8>) {
        let piece = include_bytes!("../tests/data/counter.lzma");
        let plain: Vec<u8> = (0..3000u32).flat_map(|i| format!("sonic {} ", i * i % 977).into_bytes()).collect();
        let mut b = b"DTRZ\x02\0\x02\0\0A.AMB\0B.AMB\0G_COM\\PLY\0".to_vec();
        for v in [1u16, 0, 1, 0xffff, 0, 1, 0xffff, 1, 2] {
            b.extend(v.to_le_bytes());
        }
        let first = b.len() + 32;
        for i in 0..2 {
            for v in [first + i * piece.len(), plain.len(), plain.len(), LZMA] {
                b.extend((v as u32).to_le_bytes());
            }
        }
        b.extend_from_slice(piece);
        b.extend_from_slice(piece);
        (b, plain)
    }

    #[test]
    fn reads_a_package() {
        let (b, plain) = package();
        let mut p = Package::open(Cursor::new(&b)).unwrap();
        let mut read = |n: &str| p.packed(n).map(|l| unpacked(l).unwrap());
        assert_eq!(read("G_COM/PLY/A.AMB").unwrap(), [&plain[..], &plain[..]].concat());
        assert_eq!(read("B.AMB").unwrap(), plain);
        assert!(read("C.AMB").is_none());

        // As in the .obb: this one as it is, inside another.
        let mut o = b"DTRZ\x02\0\x01\0\0mid.dz\0high.dz\0".to_vec();
        for v in [0u16, 0, 0xffff, 0, 1, 0xffff, 1, 2] {
            o.extend(v.to_le_bytes());
        }
        let first = o.len() + 32;
        for (at, n) in [(first, 5), (first + 5, b.len())] {
            for v in [at, n, n, PLAIN] {
                o.extend((v as u32).to_le_bytes());
            }
        }
        o.extend_from_slice(b"other");
        o.extend_from_slice(&b);
        let mut p = Package::open(Cursor::new(&o)).unwrap();
        assert_eq!(unpacked(p.packed("B.AMB").unwrap()).unwrap(), plain);
        assert!(Package::open(Cursor::new(&o[..o.len() - 1])).is_none());
        for n in 0..b.len().min(200) {
            let _ = Package::open(Cursor::new(&b[..n]));
        }
        let out = std::env::temp_dir().join("s4-mobile-never-made");
        assert!(matches!(convert(Cursor::new(b), &out), Err(Error::Wrong(_))));
        assert!(matches!(convert(Cursor::new(b"PK"), &out), Err(Error::Wrong(_))));
        assert!(!out.exists());
    }

    fn pvr(w: usize, h: usize, kind: usize, data: &[u8]) -> Vec<u8> {
        let mut b = vec![0; 52];
        for (o, v) in [(0, 52), (4, h), (8, w), (16, kind)] {
            b[o..o + 4].copy_from_slice(&(v as u32).to_le_bytes());
        }
        b[44..48].copy_from_slice(b"PVR!");
        b.extend_from_slice(data);
        b
    }

    /// The first line of the phone's picture is the last one here.
    #[test]
    fn pictures_are_turned_and_solid() {
        let px: Vec<u8> = (0..64).flat_map(|i| if i < 32 { [255, 0, 0, 0] } else { [0, 0, 255, 255] }).collect();
        let p = pvr(8, 8, 0x12, &px);
        let p = pvr::decode(&p).unwrap();
        let row = |how: &str| Row { name: "X", from: "X", part: None, turned: how.contains('v'), mirrored: how.contains('m'), solid: how.contains('o'), keep: how.contains('a') };
        let picture = |how: &str| super::picture(&p, &row(how)).unwrap();
        let read = |d: &[u8]| dds::pixels(d, 8, 8).unwrap();
        let solid = picture("vo");
        assert!(dds::playable(&solid) && &solid[84..88] == b"DXT1");
        assert_eq!((read(&solid).get(0, 0), read(&solid).get(0, 7)), ([0, 0, 255, 255], [255, 0, 0, 255]));
        let clear = picture("v");
        assert_eq!((&clear[84..88], read(&clear).get(3, 7)[3]), (&b"DXT5"[..], 0));

        // The console's own transparency on top of the phone's colours.
        let glass = picture("va");
        assert_eq!(dds::take_alpha(solid.clone(), &clear), solid, "only where it was asked for");
        let both = dds::take_alpha(glass.clone(), &clear);
        assert!(dds::playable(&both));
        assert_eq!((read(&both).get(0, 0), read(&both).get(3, 7)), ([0, 0, 255, 255], [255, 0, 0, 0]));
        assert_eq!(dds::take_alpha(glass.clone(), &solid), glass, "nothing to take");
    }

    #[test]
    fn parts_of_a_sheet() {
        let mut sheet = Image::new(16, 8);
        for (i, p) in sheet.px.iter_mut().enumerate() {
            *p = if i % 16 < 8 { [0, 255, 0, 255] } else if i % 16 < 12 { [255, 0, 0, 255] } else { [0, 0, 255, 255] };
        }
        let mut row = Row { name: "X", from: "S", part: Some([8, 0, 8, 8, 16, 16]), turned: false, mirrored: false, solid: true, keep: false };
        let look = |r: &Row| dds::pixels(&picture(&sheet, r).unwrap(), 16, 16).map(|i| (i.get(0, 0), i.get(15, 15))).unwrap();
        assert_eq!(look(&row), ([255, 0, 0, 255], [0, 0, 255, 255]));
        row.mirrored = true;
        assert_eq!(look(&row), ([0, 0, 255, 255], [255, 0, 0, 255]));
        for bad in [[9, 0, 8, 8, 16, 16], [0, 0, 0, 8, 16, 16], [0, 1, 8, 8, 16, 16], [0, 0, 8, 8, 0, 16]] {
            for keep in [false, true] {
                row.part = Some(bad);
                row.keep = keep;
                assert!(picture(&sheet, &row).is_none());
            }
        }
    }

    /// With the player's own copy: S4_PHONE=<resources.dz or .obb>
    #[test]
    fn converts_the_real_one() {
        let Some(p) = std::env::var_os("S4_PHONE") else { return };
        let out = std::env::temp_dir().join(format!("s4-phone-{}", std::process::id()));
        convert(std::fs::File::open(p).unwrap(), &out).unwrap();
        let Some(cpk) = std::env::var_os("S4_CPK") else { return };
        for (folders, n) in [(&[BEST][..], count().0), (&[BEST, REST], count().0 + count().1)] {
            let folders: Vec<_> = folders.iter().map(|f| out.join(f)).collect();
            let (_, report) = crate::mods::build(Path::new(&cpk), &folders).unwrap();
            assert!(report.skipped.is_empty() && report.reduced.is_empty() && report.larger, "{}", report.text());
            assert_eq!(report.used.values().sum::<usize>(), n);
        }
        std::fs::remove_dir_all(&out).unwrap();
    }
}
