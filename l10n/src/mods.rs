//! Mods in the format of the PC version (docs/MODS.md): folders whose files have the
//! paths of the game's archives, with the archives themselves as folders.
//!
//!   <mod>/mod.ini
//!   <mod>/G_COM/PLY/SON_TEX.AMB/CHR_SONIC.DDS
//!   <mod>/SOUND/SONICDL_SNG01/Synth/materials/<song>.aax/Intro.adx
//!
//! The PlayStation 3 files hold the same textures and sounds. Models, animations and
//! effects are put in the console's format (`nn`); shaders and programs are left out
//! and reported.

use crate::amb;
use crate::classic;
use crate::cpk::Cpk;
use crate::dds;
use crate::nn;
use crate::overlay::{Content, Extras};
use crate::utf::{Table, Value};
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::{Path, PathBuf};

/// In a folder of textures that have light and shadow painted in: the models that get them
/// show them without the light of the game, which would shade them a second time.
pub const PAINTED: &str = "painted.ini";

const SONGS: &str = "SOUND/SONICDL_SNG01";

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Mod {
    /// Name of the folder, which is what identifies the mod.
    pub folder: String,
    pub name: String,
    pub author: String,
    pub version: String,
    pub description: String,
}

/// The mods in `dir`, by folder name.
pub fn list(dir: &Path) -> Vec<Mod> {
    let mut out: Vec<Mod> = fs::read_dir(dir)
        .into_iter()
        .flatten()
        .flatten()
        .filter(|e| e.path().is_dir())
        .filter_map(|e| describe(&e.path()))
        .collect();
    out.sort_by_key(|m| m.folder.to_lowercase());
    out
}

fn ini_of(dir: &Path) -> Option<PathBuf> {
    fs::read_dir(dir).ok()?.flatten().map(|e| e.path()).find(|p| {
        p.is_file() && p.file_name().is_some_and(|n| n.eq_ignore_ascii_case("mod.ini"))
    })
}

fn describe(dir: &Path) -> Option<Mod> {
    let folder = dir.file_name()?.to_str()?.to_string();
    let raw = fs::read(ini_of(dir)?).ok()?;
    let text = String::from_utf8_lossy(&raw);
    let mut m = Mod { name: folder.clone(), folder, ..Mod::default() };
    for line in text.lines() {
        let Some((key, value)) = line.trim().trim_start_matches('\u{feff}').split_once('=') else { continue };
        let value = value.trim().trim_matches('"').trim();
        let to = match key.trim().to_ascii_lowercase().as_str() {
            "name" => &mut m.name,
            "author" | "authors" => &mut m.author,
            "version" => &mut m.version,
            "description" => &mut m.description,
            _ => continue,
        };
        if !value.is_empty() {
            *to = value.chars().filter(|c| !c.is_control()).take(400).collect();
        }
    }
    Some(m)
}

/// Why a file of a mod takes no part.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Why {
    /// Shaders and programs: made for the PC version only.
    PcOnly,
    /// This version of the game has no file of that name.
    Unknown,
    /// Damaged, or in a format the game cannot read.
    Format,
}

#[derive(Default)]
pub struct Report {
    /// Files used, by mod folder.
    pub used: BTreeMap<String, usize>,
    /// Files left out, by mod folder.
    pub skipped: BTreeMap<String, Vec<(String, Why)>>,
    /// Whether textures are larger than the game's own, which takes more memory than
    /// the console has.
    pub larger: bool,
    /// Textures made smaller to fit in that memory too, by mod folder.
    pub reduced: BTreeMap<String, usize>,
}

/// Room for a texture, as a multiple of the one it replaces: twice as wide and high.
/// With all of them that large a zone still fits in `LARGE_MEMORY`.
const ROOM: usize = 4;

impl Report {
    /// One line per mod and per file left out; `parse` reads it back.
    pub fn text(&self) -> String {
        let used = self.used.iter().map(|(m, n)| format!("used\t{m}\t{n}\n"));
        let left = self.skipped.iter().flat_map(|(m, l)| l.iter().map(move |(p, w)| format!("{w:?}\t{m}\t{p}\n")));
        let less = self.reduced.iter().map(|(m, n)| format!("reduced\t{m}\t{n}\n"));
        used.chain(left).chain(less).chain(self.larger.then(|| "larger\t\t\n".into())).collect()
    }

    pub fn parse(text: &str) -> Report {
        let mut r = Report::default();
        for line in text.lines() {
            let mut f = line.splitn(3, '\t');
            let (Some(kind), Some(m), Some(rest)) = (f.next(), f.next(), f.next()) else { continue };
            let why = match kind {
                "used" => {
                    r.used.insert(m.into(), rest.parse().unwrap_or(0));
                    continue;
                }
                "larger" => {
                    r.larger = true;
                    continue;
                }
                "reduced" => {
                    r.reduced.insert(m.into(), rest.parse().unwrap_or(0));
                    continue;
                }
                "PcOnly" => Why::PcOnly,
                "Unknown" => Why::Unknown,
                "Format" => Why::Format,
                _ => continue,
            };
            r.skipped.entry(m.into()).or_default().push((rest.into(), why));
        }
        r
    }
}

enum Source {
    File(PathBuf),
    Bytes(Vec<u8>),
}

struct Change {
    owner: usize,
    /// As in the mod, for messages.
    path: String,
    source: Source,
    /// In a whole archive of the mod: its place there and how many files are beside it.
    place: Option<(usize, usize)>,
}

impl Change {
    fn load(&self) -> Result<Vec<u8>, String> {
        match &self.source {
            Source::File(p) => fs::read(p).map_err(|e| format!("{}: {e}", p.display())),
            Source::Bytes(b) => Ok(b.clone()),
        }
    }
}

/// The same for every way of writing a path: archives are folders, with or without
/// their extension or the "_extracted" of the unpacking tools.
fn key(path: &str) -> String {
    let up = path.replace('\\', "/").to_ascii_uppercase();
    let parts = up.split('/').filter(|p| !p.is_empty() && *p != ".").map(|p| {
        let p = p.strip_suffix("_EXTRACTED").unwrap_or(p);
        [".AMB", ".CSB", ".CPK"].iter().find_map(|x| p.strip_suffix(x)).unwrap_or(p)
    });
    let all = parts.collect::<Vec<_>>().join("/");
    // Models and animations: SON_MODEL.ZNO here, SON_MODEL.CNO on the console.
    for (pc, console) in [(".ZNO", ".CNO"), (".ZNM", ".CNM"), (".ZNV", ".CNV")] {
        if let Some(name) = all.strip_suffix(pc) {
            return format!("{name}{console}");
        }
    }
    all
}

fn walk(dir: &Path, pre: &str, depth: u32, out: &mut Vec<(String, PathBuf)>) -> Result<(), String> {
    let at = |e: std::io::Error| format!("{}: {e}", dir.display());
    for e in fs::read_dir(dir).map_err(at)? {
        let e = e.map_err(at)?;
        let Ok(name) = e.file_name().into_string() else { continue };
        let kind = e.file_type().map_err(at)?;
        if kind.is_dir() && depth < 16 {
            walk(&e.path(), &format!("{pre}{name}/"), depth + 1, out)?;
        } else if kind.is_file() {
            out.push((format!("{pre}{name}"), e.path()));
        }
    }
    Ok(())
}

fn files(dir: &Path) -> Result<Vec<(String, PathBuf)>, String> {
    let mut out = Vec::new();
    walk(dir, "", 0, &mut out)?;
    out.sort();
    Ok(out)
}

/// Changes when any file of the mods does.
pub fn stamp(mods: &[PathBuf]) -> Result<String, String> {
    let mut all = String::new();
    for m in mods {
        all += &format!("{}\n", m.display());
        for (name, path) in files(m)? {
            let meta = fs::metadata(&path).map_err(|e| format!("{}: {e}", path.display()))?;
            let t = meta.modified().ok().and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok());
            all += &format!("{name} {} {}\n", meta.len(), t.map_or(0, |t| t.as_nanos()));
        }
    }
    Ok(if mods.is_empty() { all } else { format!(" mods:{:016x}", crate::overlay::fnv1a(all.as_bytes())) })
}

fn extension(name: &str) -> String {
    let name = name.rsplit(['/', '\\']).next().unwrap_or(name);
    name.rsplit_once('.').map_or(String::new(), |(_, e)| e.to_ascii_uppercase())
}

/// What the archives of the PC version hold, as if they were folders.
fn unpack(path: &Path, ext: &str) -> Option<Vec<(String, Vec<u8>)>> {
    match ext {
        "AMB" => {
            let b = fs::read(path).ok()?;
            let list = amb::walk_any(&b)?;
            // Everything else in there is the PC version of what the game already has.
            let known = |e: &amb::Entry| matches!(extension(&e.name).as_str(), "DDS" | "ZNO" | "ZNM" | "ZNV" | "AME" | "AMA" | "TXB");
            Some(list.into_iter().filter(known).map(|e| (e.name, b[e.start..e.start + e.len].to_vec())).collect())
        }
        "CSB" => {
            let bank = Table::read(&fs::read(path).ok()?)?;
            let sounds = elements(&bank)?.1;
            let (name, data) = (sounds.column("name")?, sounds.column("data")?);
            let mut out = Vec::new();
            for r in &sounds.rows {
                if let (Value::Text(n), Value::Data(d)) = (&r[name], &r[data]) {
                    if !d.is_empty() {
                        out.extend(parts(&String::from_utf8_lossy(n), d)?);
                    }
                }
            }
            Some(out)
        }
        "CPK" => {
            let mut cpk = Cpk::open(path).ok()?;
            let mut out = Vec::new();
            for i in 0..cpk.entries.len() {
                let name = cpk.entries[i].path.clone();
                out.extend(parts(&name, &cpk.read(i).ok()?)?);
            }
            Some(out)
        }
        _ => None,
    }
}

/// The sounds of an `AAX`: what is played once and what repeats.
fn parts(name: &str, aax: &[u8]) -> Option<Vec<(String, Vec<u8>)>> {
    let t = Table::read(aax)?;
    let (data, flag) = (t.column("data")?, t.column("lpflg")?);
    t.rows
        .iter()
        .map(|r| {
            let Value::Data(d) = &r[data] else { return None };
            Some((format!("{name}/{}", if number(&r[flag])? == 0 { "INTRO.ADX" } else { "LOOP.ADX" }), d.clone()))
        })
        .collect()
}

fn number(v: &Value) -> Option<u64> {
    let Value::Num(b) = v else { return None };
    Some(b.iter().fold(0, |a, b| a << 8 | *b as u64))
}

fn set_number(v: &mut Value, n: u64) {
    if let Value::Num(b) = v {
        let w = b.len();
        b.copy_from_slice(&n.to_be_bytes()[8 - w..]);
    }
}

/// The table of sounds in a bank, and the row of the bank that holds it.
fn elements(bank: &Table) -> Option<(usize, Table)> {
    let (name, utf) = (bank.column("name")?, bank.column("utf")?);
    let i = bank.rows.iter().position(|r| r[name] == Value::Text(b"SOUND_ELEMENT".to_vec()))?;
    let Value::Data(d) = &bank.rows[i][utf] else { return None };
    Some((i, Table::read(d)?))
}

struct Adx {
    channels: u64,
    rate: u64,
    samples: u64,
}

fn adx(b: &[u8]) -> Option<Adx> {
    let u = |o: usize| Some(u32::from_be_bytes(b.get(o..o + 4)?.try_into().ok()?) as u64);
    let head = b.get(..20)?;
    let audio = u16::from_be_bytes([head[2], head[3]]) as usize + 4;
    // Standard ADX, 4 bits in blocks of 18 bytes, not encrypted: what the game has.
    let good = head[..2] == [0x80, 0] && head[4..7] == [3, 18, 4] && (1..=2).contains(&head[7]) && head[19] == 0;
    let a = Adx { channels: head[7] as u64, rate: u(8)?, samples: u(12)? };
    let need = a.samples.div_ceil(32) * 18 * a.channels;
    let real = (4000..=48000).contains(&a.rate) && a.samples > 0 && (b.len() as u64) >= audio as u64 + need;
    (good && real && b.get(audio - 6..audio)? == b"(c)CRI").then_some(a)
}

/// `dds::fit` for each, on all processors: a mod with hundreds of large pictures would
/// otherwise take minutes on a phone.
fn fit_all(list: Vec<(usize, Vec<u8>, usize)>) -> Vec<(usize, Vec<u8>)> {
    let threads = std::thread::available_parallelism().map_or(1, |n| n.get()).min(list.len());
    let list = std::sync::Mutex::new(list.into_iter());
    let next = || list.lock().ok()?.next();
    let work = || std::iter::from_fn(next).map(|(at, d, most)| (at, dds::fit(d, most))).collect::<Vec<_>>();
    std::thread::scope(|s| {
        let others: Vec<_> = (1..threads).filter_map(|_| std::thread::Builder::new().spawn_scoped(s, work).ok()).collect();
        let mut out = work();
        out.extend(others.into_iter().filter_map(|t| t.join().ok()).flatten());
        out
    })
}

struct Build<'a> {
    cpk: Cpk,
    names: &'a [String],
    report: Report,
    /// The mods whose textures have light and shadow painted in (`PAINTED`).
    painted: Vec<bool>,
    /// The textures that models and lists of the mods ask for, by name.
    wanted: BTreeSet<String>,
}

/// A file of a mod as the console has it, given the one it replaces.
fn converted(ext: &str, data: Vec<u8>, before: &[u8]) -> Result<Vec<u8>, Why> {
    match ext {
        // Some are pictures of another kind that were only given the name.
        "DDS" | "PNG" | "JPG" | "JPEG" if !data.starts_with(b"DDS ") => dds::from_picture(&data).ok_or(Why::Format),
        "DDS" => dds::playable(&data).then(|| dds::take_alpha(data, before)).ok_or(Why::Format),
        // The same head in both versions, so the number of sprites tells.
        "AMA" if data.get(12..14).is_some_and(|n| n != [0, 0]) => nn::layout(&data, before).ok_or(Why::Format),
        // The console's own files: same kind, same byte order.
        _ if before.len() >= 8 && data.len() >= 16 && data[..8] == before[..8] => Ok(data),
        "CNO" | "CNM" | "CNV" | "AME" => nn::convert(&data).ok_or(Why::Format),
        _ => Err(Why::PcOnly),
    }
}

/// The PC version takes models and animations from an archive by their place, so in some
/// mods they have other names: Super Sonic's model as Sonic's. For an archive with as many
/// files as the game's own, the one in the same place that the mod does not have by name.
fn by_place(leaves: &[amb::Entry], given: &BTreeSet<String>, want: &str, place: Option<(usize, usize)>) -> Option<usize> {
    let (at, n) = place?;
    let ext = extension(want);
    if !matches!(ext.as_str(), "CNO" | "CNM" | "CNV") {
        return None;
    }
    let folder = want.rsplit_once('/').map_or("", |(f, _)| f);
    let beside: Vec<usize> =
        (0..leaves.len()).filter(|&i| key(&leaves[i].name).rsplit_once('/').map_or("", |(f, _)| f) == folder).collect();
    let i = *beside.get(at).filter(|_| beside.len() == n)?;
    let own = key(&leaves[i].name);
    (extension(&own) == ext && !given.contains(&own)).then_some(i)
}

impl Build<'_> {
    fn skip(&mut self, c: &Change, why: Why) {
        self.report.skipped.entry(self.names[c.owner].clone()).or_default().push((c.path.clone(), why));
    }

    fn used(&mut self, c: &Change) {
        *self.report.used.entry(self.names[c.owner].clone()).or_default() += 1;
    }

    /// `painted`: textures for models without the light of the game.
    fn archive(&mut self, i: usize, changes: Vec<(String, Change)>, painted: &BTreeSet<String>, steps: &mut BTreeSet<String>) -> Result<Option<Vec<u8>>, String> {
        let old = self.cpk.read(i)?;
        let leaves = amb::walk(&old)?;
        let mut new = BTreeMap::new();
        let mut more: BTreeMap<String, amb::Files> = BTreeMap::new();
        let mut large = Vec::new();
        let given: BTreeSet<String> = changes.iter().map(|(want, _)| want.clone()).collect();
        for (want, c) in changes {
            let ext = extension(&want);
            let same = leaves.iter().position(|e| key(&e.name) == want);
            let Some(at) = same.or_else(|| by_place(&leaves, &given, &want, c.place)) else {
                // A texture the game does not have, for a model or a list that names it.
                let (folder, name) = want.rsplit_once('/').unwrap_or(("", &want));
                let inside = |e: &amb::Entry| e.name.rsplit_once('/').map_or("", |(f, _)| f).to_string();
                let home = if folder.is_empty() { Some(String::new()) } else { leaves.iter().map(inside).find(|f| key(f) == folder) };
                match home.filter(|_| matches!(ext.as_str(), "DDS" | "PNG" | "JPG" | "JPEG") && name.len() < 32 && self.wanted.contains(name)) {
                    Some(home) => match converted(&ext, c.load()?, &[]) {
                        Ok(data) => {
                            self.used(&c);
                            self.report.larger = true;
                            more.entry(home).or_default().push((name.to_string(), dds::fit(data, 0x10_0000)));
                        }
                        Err(why) => self.skip(&c, why),
                    },
                    None => self.skip(&c, missing(&want)),
                }
                continue;
            };
            let before = &old[leaves[at].start..leaves[at].start + leaves[at].len];
            let data = match converted(&ext, c.load()?, before) {
                Ok(d) => d,
                Err(why) => {
                    self.skip(&c, why);
                    continue;
                }
            };
            self.used(&c);
            self.report.larger |= data.len() > before.len() + before.len() / 8;
            // Small ones may take what they like: no picture is worth less than 64 KB.
            let most = (before.len() * ROOM).max(0x1_0000);
            if ext == "DDS" && data.len() > most {
                *self.report.reduced.entry(self.names[c.owner].clone()).or_default() += 1;
                large.push((at, data, most));
            } else if data != before {
                new.insert(at, data);
            }
        }
        new.extend(fit_all(large));
        if !painted.is_empty() {
            let part = |at: usize| &old[leaves[at].start..leaves[at].start + leaves[at].len];
            let kind = |at: &usize, ext: &str| extension(&leaves[*at].name) == ext;
            for at in (0..leaves.len()).filter(|at| kind(at, "CNO") && !new.contains_key(at)).collect::<Vec<_>>() {
                if let Some((model, black)) = nn::painted(part(at), |n| painted.contains(n)) {
                    new.insert(at, model);
                    steps.extend(black);
                }
            }
            for at in (0..leaves.len()).filter(|at| kind(at, "DDS") && !new.contains_key(at)).collect::<Vec<_>>() {
                let name = key(&leaves[at].name);
                if steps.contains(name.rsplit('/').next().unwrap_or(&name)) {
                    new.extend(dds::black(part(at)).map(|d| (at, d)));
                }
            }
        }
        if new.is_empty() && more.is_empty() {
            return Ok(None);
        }
        amb::extend(&old, &new, &more).map(Some)
    }

    /// Puts sounds in a bank. Gives the bank, and the `AAX` files of the sounds that
    /// are streamed from `songs`.
    fn bank(&mut self, i: usize, mut songs: Option<&mut Cpk>, changes: Vec<(String, Change)>) -> Result<Option<Sounds>, String> {
        let at = self.cpk.entries[i].path.clone();
        let bad = || format!("{at}: unexpected sound bank");
        let mut bank = Table::read(&self.cpk.read(i)?).ok_or_else(bad)?;
        let (row, mut sounds) = elements(&bank).ok_or_else(bad)?;
        let col = |n: &str| sounds.column(n).ok_or_else(bad);
        let (name, data, nch, rate, count) = (col("name")?, col("data")?, col("nch")?, col("sfreq")?, col("nsmpl")?);
        let mut by_sound: BTreeMap<usize, Vec<(u64, Change)>> = BTreeMap::new();
        for (want, c) in changes {
            let (sound, part) = want.rsplit_once('/').unwrap_or(("", &want));
            let flag = match part {
                "INTRO.ADX" => 0,
                "LOOP.ADX" => 1,
                _ => {
                    self.skip(&c, missing(&want));
                    continue;
                }
            };
            let found = sounds.rows.iter().position(|r| matches!(&r[name], Value::Text(t) if key(&String::from_utf8_lossy(t)) == sound));
            match found {
                Some(r) => by_sound.entry(r).or_default().push((flag, c)),
                None => self.skip(&c, Why::Unknown),
            }
        }
        let mut streamed = Vec::new();
        let mut changed = false;
        for (r, list) in by_sound {
            let Value::Text(n) = &sounds.rows[r][name] else { return Err(bad()) };
            let n = String::from_utf8_lossy(n).into_owned();
            let Value::Data(inside) = &sounds.rows[r][data] else { return Err(bad()) };
            let stream = inside.is_empty();
            let old = match songs.as_deref_mut().filter(|_| stream) {
                Some(s) => {
                    let k = s.find(&n).ok_or_else(bad)?;
                    s.read(k)?
                }
                None => inside.clone(),
            };
            let mut aax = Table::read(&old).ok_or_else(bad)?;
            let (d, f) = (aax.column("data").ok_or_else(bad)?, aax.column("lpflg").ok_or_else(bad)?);
            let mut mine = false;
            for (flag, c) in list {
                let new = c.load()?;
                if adx(&new).is_none() {
                    self.skip(&c, Why::Format);
                    continue;
                }
                self.used(&c);
                mine = true;
                match aax.rows.iter_mut().find(|r| number(&r[f]) == Some(flag)) {
                    Some(r) => r[d] = Value::Data(new),
                    None => {
                        let mut r = aax.rows.first().ok_or_else(bad)?.clone();
                        r[d] = Value::Data(new);
                        set_number(&mut r[f], flag);
                        aax.rows.push(r);
                        aax.rows.sort_by_key(|r| number(&r[f]));
                    }
                }
            }
            if !mine {
                continue;
            }
            changed = true;
            let all: Vec<Adx> = aax.rows.iter().filter_map(|r| if let Value::Data(b) = &r[d] { adx(b) } else { None }).collect();
            if let Some(first) = all.first() {
                set_number(&mut sounds.rows[r][nch], first.channels);
                set_number(&mut sounds.rows[r][rate], first.rate);
                set_number(&mut sounds.rows[r][count], all.iter().map(|a| a.samples).sum());
            }
            if stream {
                streamed.push((n, Content::Bytes(aax.write())));
            } else {
                sounds.rows[r][data] = Value::Data(aax.write());
            }
        }
        if !changed {
            return Ok(None);
        }
        let utf = bank.column("utf").ok_or_else(bad)?;
        bank.rows[row][utf] = Value::Data(sounds.write());
        Ok(Some(Sounds { bank: bank.write(), streamed }))
    }
}

struct Sounds {
    bank: Vec<u8>,
    streamed: Vec<(String, Content)>,
}

/// A file that is not in the game: of another kind, or just of another name.
fn missing(path: &str) -> Why {
    match extension(path).as_str() {
        "DDS" | "ADX" | "CNO" | "CNM" | "CNV" | "AME" | "AMA" | "TXB" => Why::Unknown,
        _ => Why::PcOnly,
    }
}

/// What the mods change in the game's archive. The first of `mods` wins where two of
/// them change the same file.
pub fn build(path: &Path, mods: &[PathBuf]) -> Result<(Extras, Report), String> {
    let names: Vec<String> =
        mods.iter().map(|m| m.file_name().map_or(String::new(), |n| n.to_string_lossy().into_owned())).collect();
    let mut changes: BTreeMap<String, Change> = BTreeMap::new();
    let mut b = Build { cpk: Cpk::open(path)?, names: &names, report: Report::default(), painted: mods.iter().map(|m| m.join(PAINTED).is_file()).collect(), wanted: BTreeSet::new() };
    let mut pictures = Vec::new();
    let is_old = |dir: &PathBuf| dir.join(classic::MARK).is_file();
    for (owner, dir) in mods.iter().enumerate().rev().filter(|(_, d)| !is_old(d)) {
        let (whole, loose): (Vec<_>, Vec<_>) =
            files(dir)?.into_iter().partition(|(n, _)| matches!(extension(n).as_str(), "AMB" | "CSB" | "CPK"));
        // A file on its own counts more than the same one inside an archive of the mod.
        for (name, file) in whole {
            let kind = extension(&name);
            match unpack(&file, &kind) {
                Some(inside) => {
                    let folder = |n: &str| n.rsplit_once('/').map_or(String::new(), |(f, _)| f.to_string());
                    let mut beside: BTreeMap<String, usize> = BTreeMap::new();
                    let places: Vec<usize> = inside.iter().map(|(n, _)| {
                        let c = beside.entry(folder(n)).or_default();
                        *c += 1;
                        *c - 1
                    }).collect();
                    changes.extend(inside.into_iter().zip(places).map(|((n, data), at)| {
                        let place = Some((at, beside[&folder(&n)]));
                        let path = format!("{name}/{n}");
                        (key(&path), Change { owner, path, source: Source::Bytes(data), place })
                    }));
                }
                None => b.skip(&Change { owner, path: name, source: Source::Bytes(vec![]), place: None }, Why::Format),
            }
        }
        let mut shaders = false;
        let picture = |n: &str| matches!(extension(n).as_str(), "PNG" | "JPG" | "JPEG");
        for (name, file) in loose {
            // More than a thousand, and all for the same reason.
            if matches!(extension(&name).as_str(), "VSH" | "PSH") {
                if !std::mem::replace(&mut shaders, true) {
                    let folder = name.rsplit_once('/').map_or("", |(f, _)| f);
                    b.skip(&Change { owner, path: format!("{folder}/*.vsh, *.psh"), source: Source::Bytes(vec![]), place: None }, Why::PcOnly);
                }
                continue;
            }
            // Notes and pictures for the reader, and what the unpacking tools leave.
            let leave = matches!(extension(&name).as_str(), "INI" | "TXT" | "MD" | "PNG" | "JPG" | "JPEG" | "GIF" | "URL" | "DB" | "SHA" | "XML" | "HTML");
            if picture(&name) {
                // A texture if a model asks for it by this name.
                pictures.push((key(&name), Change { owner, path: name, source: Source::File(file), place: None }));
            } else if !leave && !name.rsplit('/').next().unwrap_or("").starts_with('.') {
                changes.insert(key(&name), Change { owner, path: name, source: Source::File(file), place: None });
            }
        }
    }

    // The old Sonic is a whole: with a model, an animation or a texture of a mod it would
    // fall apart, so with a mod for Sonic he stays out.
    if let Some((owner, dir)) = mods.iter().enumerate().find(|(_, d)| is_old(d)) {
        let sonic = |k: &String| ["G_COM/PLY/SON_", "G_COM/PLY/SSON_"].iter().any(|p| k.starts_with(p));
        if changes.iter().any(|(k, c)| sonic(k) && !b.painted[c.owner]) {
            b.skip(&Change { owner, path: "G_COM/PLY".into(), source: Source::Bytes(vec![]), place: None }, Why::Unknown);
        } else {
            let files = classic::files(&mut b.cpk, dir)?;
            changes.retain(|k, _| !sonic(k));
            changes.extend(files.into_iter().map(|(path, data)| (key(&path), Change { owner, path, source: Source::Bytes(data), place: None })));
        }
    }

    for (k, c) in &changes {
        if matches!(extension(k).as_str(), "CNO" | "TXB") {
            b.wanted.extend(nn::textures(&c.load()?));
        }
    }

    changes.extend(pictures.into_iter().filter(|(k, _)| b.wanted.contains(k.rsplit('/').next().unwrap_or(k))));

    let entries: BTreeMap<String, usize> = (0..b.cpk.entries.len())
        .filter(|&i| key(&b.cpk.entries[i].path) != SONGS || extension(&b.cpk.entries[i].path) == "CSB")
        .map(|i| (key(&b.cpk.entries[i].path), i))
        .collect();
    let mut by_file: BTreeMap<usize, Vec<(String, Change)>> = BTreeMap::new();
    for (k, c) in changes {
        let home = k.match_indices('/').map(|(i, _)| i).rev().find_map(|i| entries.get(&k[..i]).map(|e| (*e, k[i + 1..].to_string())));
        match home {
            Some((e, inside)) => by_file.entry(e).or_default().push((inside, c)),
            None => b.skip(&c, missing(&k)),
        }
    }
    // Characters: the archive with the textures and the one with the models, which can be
    // the same. With anything of another mod in one of them they keep the game's light.
    let own = |b: &Build, i: &usize, by: &BTreeMap<usize, Vec<(String, Change)>>| by.get(i).is_none_or(|l| l.iter().all(|(_, c)| b.painted[c.owner]));
    let mut painted: BTreeMap<usize, (usize, BTreeSet<String>)> = BTreeMap::new();
    for (&i, list) in by_file.iter().filter(|(_, l)| l.iter().any(|(_, c)| b.painted[c.owner])) {
        let home = key(&b.cpk.entries[i].path);
        let models = home.strip_suffix("_TEX").and_then(|h| entries.get(&format!("{h}_MDL"))).copied().unwrap_or(i);
        if own(&b, &i, &by_file) && own(&b, &models, &by_file) {
            let names = list.iter().filter_map(|(n, _)| n.rsplit('/').next()).map(str::to_string).collect();
            painted.insert(i, (models, names));
        }
    }
    let mut out = Extras::default();
    // The models first: they tell which textures go black.
    let mut black: BTreeMap<usize, BTreeSet<String>> = BTreeMap::new();
    for (&i, (models, names)) in painted.iter().filter(|(i, p)| **i != p.0) {
        let changes = by_file.remove(models).unwrap_or_default();
        if let Some(new) = b.archive(*models, changes, names, black.entry(i).or_default())? {
            out.files.push((b.cpk.entries[*models].path.clone(), Content::Bytes(new)));
        }
    }
    for (i, list) in by_file {
        let name = b.cpk.entries[i].path.clone();
        if extension(&name) == "CSB" {
            let songs = format!("{SONGS}.CPK");
            let mut inner = if key(&name) == SONGS { Some(Cpk::inside(path, &b.cpk, &songs)?) } else { None };
            if let Some(s) = b.bank(i, inner.as_mut(), list)? {
                out.files.push((name, Content::Bytes(s.bank)));
                if !s.streamed.is_empty() {
                    out.inside = Some((songs, s.streamed));
                }
            }
        } else if let Some(new) = b.archive(i, list, painted.get(&i).map_or(&BTreeSet::new(), |p| &p.1), &mut black.remove(&i).unwrap_or_default())? {
            out.files.push((name, Content::Bytes(new)));
        }
    }
    Ok((out, b.report))
}
