//! What a mod made for this version of the game can say on top of the PC format: who it
//! needs, options for the player, patches and a script. See docs/MOD_SDK.md.
//!
//! `mod.ini` stays that of the PC mod loader. All of this is in `sdk.ini` beside it, which
//! that loader does not read, so one folder is a mod for both.

use crate::amb;
use crate::cpk::Cpk;
use crate::mods::{self, Why};
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::{Path, PathBuf};

/// Of the interface for scripts and of `sdk.ini`. A mod can ask for a newer one.
pub const VERSION: u32 = 1;
pub const FILE: &str = "sdk.ini";
/// The player's choices, in the folder of the mods.
pub const CHOICES: &str = "mods.options";
/// What scripts save, in the folder of the mods.
pub const SAVES: &str = ".saves";

#[derive(Clone, Debug, PartialEq)]
pub enum Kind {
    Toggle,
    /// What each is called in the script, and its name for the player.
    Choice(Vec<(String, Text)>),
    Number { min: f64, max: f64, step: f64 },
}

/// A text with its translations: `name` and `name[pt-BR]`.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Text(BTreeMap<String, String>);

impl Text {
    pub fn get(&self, lang: &str) -> &str {
        let base = lang.split('-').next().unwrap_or(lang);
        let near = || self.0.iter().find(|(l, _)| l.split('-').next() == Some(base) && !l.is_empty()).map(|(_, t)| t);
        self.0.get(lang).or_else(|| self.0.get(base)).or_else(near).or_else(|| self.0.get("")).map_or("", String::as_str)
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct Choice {
    pub key: String,
    pub name: Text,
    pub help: Text,
    pub kind: Kind,
    pub default: String,
}

impl Choice {
    /// The value to use for what was saved, which may be from another version of the mod.
    pub fn valid(&self, value: &str) -> String {
        match &self.kind {
            Kind::Toggle if matches!(value, "true" | "false") => value.into(),
            Kind::Choice(all) if all.iter().any(|(v, _)| v == value) => value.into(),
            Kind::Number { min, max, .. } => match value.parse::<f64>() {
                Ok(n) if n.is_finite() => n.clamp(*min, *max).to_string(),
                _ => self.default.clone(),
            },
            _ => self.default.clone(),
        }
    }
}

#[derive(Clone, Debug, PartialEq)]
struct Patch {
    at: u32,
    old: Option<String>,
    new: String,
    when: Option<(String, String)>,
}

/// `sdk.ini`. Empty for a mod of the PC version.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Sdk {
    /// What other mods call this one. The folder's name when it says nothing.
    pub id: String,
    pub needs_sdk: u32,
    /// Mods that have to be on too, with the least version.
    pub requires: Vec<(String, String)>,
    pub conflicts: Vec<String>,
    pub options: Vec<Choice>,
    pub script: Option<String>,
    /// Folders that take part only with a value of an option.
    folders: Vec<(String, (String, String))>,
    patches: Vec<Patch>,
    /// Lines that could not be read, for whoever makes the mod.
    pub mistakes: Vec<String>,
}

fn file_in(dir: &Path, name: &str) -> Option<PathBuf> {
    fs::read_dir(dir).ok()?.flatten().map(|e| e.path()).find(|p| p.is_file() && p.file_name().is_some_and(|n| n.eq_ignore_ascii_case(name)))
}

fn hexadecimal(s: &str) -> Option<String> {
    let s: String = s.split_whitespace().collect();
    (!s.is_empty() && s.len() % 2 == 0 && s.bytes().all(|b| b.is_ascii_hexdigit())).then(|| s.to_ascii_uppercase())
}

fn list(s: &str) -> impl Iterator<Item = &str> {
    s.split(',').map(str::trim).filter(|s| !s.is_empty())
}

/// "colour = red" or "colour".
fn condition(s: &str) -> (String, String) {
    let (k, v) = s.split_once('=').unwrap_or((s, "true"));
    (k.trim().into(), v.trim().into())
}

impl Sdk {
    pub fn read(dir: &Path) -> Sdk {
        let folder = dir.file_name().map_or(String::new(), |n| n.to_string_lossy().into_owned());
        let text = file_in(dir, FILE).and_then(|p| fs::read(p).ok()).map(|b| String::from_utf8_lossy(&b).into_owned());
        let mut s = Sdk::parse(text.as_deref().unwrap_or(""));
        if s.id.is_empty() {
            s.id = folder;
        }
        if s.script.is_none() && file_in(dir, "script.lua").is_some() {
            s.script = Some("script.lua".into());
        }
        s
    }

    pub fn parse(text: &str) -> Sdk {
        enum At {
            Mod,
            Option(usize),
            Folder(String),
            Patches(Option<(String, String)>),
            Other,
        }
        let mut s = Sdk::default();
        let mut at = At::Mod;
        for (n, line) in text.lines().enumerate() {
            let line = line.trim().trim_start_matches('\u{feff}');
            if line.is_empty() || line.starts_with([';', '#']) {
                continue;
            }
            let wrong = |s: &mut Sdk, why: &str| s.mistakes.push(format!("{FILE}:{}: {why}", n + 1));
            if let Some(head) = line.strip_prefix('[').and_then(|l| l.strip_suffix(']')) {
                let (kind, name) = head.split_once(' ').unwrap_or((head, ""));
                let name = name.trim();
                at = match kind.to_ascii_lowercase().as_str() {
                    "mod" => At::Mod,
                    "option" if !name.is_empty() && name.chars().all(|c| c.is_ascii_alphanumeric() || c == '_') => {
                        s.options.push(Choice {
                            key: name.into(),
                            name: Text::default(),
                            help: Text::default(),
                            kind: Kind::Toggle,
                            default: String::new(),
                        });
                        At::Option(s.options.len() - 1)
                    }
                    "folder" if !name.is_empty() => At::Folder(name.replace('\\', "/").trim_matches('/').into()),
                    "patches" => At::Patches((!name.is_empty()).then(|| condition(name.strip_prefix("when ").unwrap_or(name)))),
                    _ => {
                        wrong(&mut s, "unknown section");
                        At::Other
                    }
                };
                continue;
            }
            if let At::Patches(when) = &at {
                // 0x00123456: 3F800000 > 40000000
                let read = || {
                    let (a, rest) = line.split_once(':')?;
                    let a = a.trim();
                    let a = u32::from_str_radix(a.strip_prefix("0x").or(a.strip_prefix("0X")).unwrap_or(a), 16).ok()?;
                    let rest = rest.split(['#', ';']).next()?;
                    let (old, new) = match rest.split_once('>') {
                        Some((o, n)) => (Some(hexadecimal(o)?), n),
                        None => (None, rest),
                    };
                    Some(Patch { at: a, old, new: hexadecimal(new)?, when: when.clone() })
                };
                match read() {
                    Some(p) => s.patches.push(p),
                    None => wrong(&mut s, "a patch is \"address: old > new\", in hexadecimal"),
                }
                continue;
            }
            let Some((key, value)) = line.split_once('=') else {
                wrong(&mut s, "expected name = value");
                continue;
            };
            let value = value.trim().trim_matches('"').trim().to_string();
            let key = key.trim();
            let (key, lang) = match key.split_once('[') {
                Some((k, l)) => (k.trim().to_ascii_lowercase(), l.trim_end_matches(']').trim().to_string()),
                None => (key.to_ascii_lowercase(), String::new()),
            };
            let known = match &at {
                At::Mod => match key.as_str() {
                    "id" => {
                        s.id = value.chars().filter(|c| !c.is_control()).take(80).collect();
                        true
                    }
                    "sdk" => value.parse().map(|v| s.needs_sdk = v).is_ok(),
                    "requires" => {
                        s.requires = list(&value)
                            .map(|r| r.split_once(">=").map_or((r.to_string(), String::new()), |(i, v)| (i.trim().into(), v.trim().into())))
                            .collect();
                        true
                    }
                    "conflicts" => {
                        s.conflicts = list(&value).map(String::from).collect();
                        true
                    }
                    "script" => {
                        s.script = Some(value.replace('\\', "/"));
                        true
                    }
                    _ => false,
                },
                At::Option(i) => {
                    let o = &mut s.options[*i];
                    match key.as_str() {
                        "name" => o.name.0.insert(lang, value).is_none(),
                        "help" => o.help.0.insert(lang, value).is_none(),
                        "default" => {
                            o.default = value;
                            true
                        }
                        // red: Bright red, blue: Dark blue
                        "values" => {
                            if lang.is_empty() || !matches!(o.kind, Kind::Choice(_)) {
                                o.kind = Kind::Choice(
                                    list(&value).map(|v| (v.split(':').next().unwrap_or(v).trim().to_string(), Text::default())).collect(),
                                );
                            }
                            if let Kind::Choice(all) = &mut o.kind {
                                for v in list(&value) {
                                    let (v, name) = v.split_once(':').unwrap_or((v, v));
                                    if let Some((_, t)) = all.iter_mut().find(|(k, _)| k == v.trim()) {
                                        t.0.insert(lang.clone(), name.trim().into());
                                    }
                                }
                            }
                            true
                        }
                        // 0 to 10 step 0.5
                        "range" => {
                            let n: Vec<f64> = value.split_whitespace().filter_map(|w| w.parse().ok()).collect();
                            match n[..] {
                                [min, max] if min < max => o.kind = Kind::Number { min, max, step: 1.0 },
                                [min, max, step] if min < max && step > 0.0 => o.kind = Kind::Number { min, max, step },
                                _ => wrong(&mut s, "a range is \"0 to 10\" or \"0 to 10 step 0.5\""),
                            }
                            true
                        }
                        _ => false,
                    }
                }
                At::Folder(f) if key == "when" => {
                    s.folders.push((f.clone(), condition(&value)));
                    true
                }
                At::Other => true,
                _ => false,
            };
            if !known {
                wrong(&mut s, "unknown or repeated name");
            }
        }
        for o in &mut s.options {
            let first = match &o.kind {
                Kind::Toggle => "false".to_string(),
                Kind::Choice(all) => all.first().map_or(String::new(), |(v, _)| v.clone()),
                Kind::Number { min, .. } => min.to_string(),
            };
            let given = std::mem::replace(&mut o.default, first);
            if !given.is_empty() {
                let v = o.valid(&given);
                if v != given && !matches!(o.kind, Kind::Number { .. }) {
                    s.mistakes.push(format!("{FILE}: the default of {} is not one of its values", o.key));
                }
                o.default = v;
            }
            if o.name.0.is_empty() {
                o.name.0.insert(String::new(), o.key.clone());
            }
        }
        for (k, v) in s.folders.iter().map(|(_, c)| c).chain(s.patches.iter().filter_map(|p| p.when.as_ref())) {
            let fits = s.options.iter().any(|o| o.key == *k && o.valid(v) == *v);
            if !fits {
                s.mistakes.push(format!("{FILE}: no option {k} with the value {v}"));
            }
        }
        s
    }

    /// Whether anything of it runs inside the game.
    fn runs(&self) -> bool {
        self.script.is_some() || !self.patches.is_empty()
    }
}

/// What the player chose for each mod, by folder: only what is not the default.
pub type Choices = BTreeMap<String, BTreeMap<String, String>>;

pub fn choices(mods_folder: &Path) -> Choices {
    let mut out = Choices::new();
    for line in fs::read_to_string(mods_folder.join(CHOICES)).unwrap_or_default().lines() {
        let mut f = line.splitn(3, '\t');
        if let (Some(m), Some(k), Some(v)) = (f.next(), f.next(), f.next()) {
            out.entry(m.into()).or_default().insert(k.into(), v.into());
        }
    }
    out
}

pub fn save_choices(mods_folder: &Path, all: &Choices) -> std::io::Result<()> {
    let text: String = all.iter().flat_map(|(m, c)| c.iter().map(move |(k, v)| format!("{m}\t{k}\t{v}\n"))).collect();
    let tmp = mods_folder.join(format!("{CHOICES}.tmp"));
    fs::create_dir_all(mods_folder)?;
    fs::write(&tmp, text)?;
    fs::rename(&tmp, mods_folder.join(CHOICES))
}

fn name_of(dir: &Path) -> String {
    dir.file_name().map_or(String::new(), |n| n.to_string_lossy().into_owned())
}

/// The options of a mod with the values to use.
fn values(dir: &Path, sdk: &Sdk) -> BTreeMap<String, String> {
    let mut chosen = dir.parent().map(choices).unwrap_or_default();
    let mine = chosen.remove(&name_of(dir)).unwrap_or_default();
    sdk.options.iter().map(|o| (o.key.clone(), mine.get(&o.key).map_or(o.default.clone(), |v| o.valid(v)))).collect()
}

/// The files of a mod that take part with the options as they are, by the path that counts.
pub(crate) fn files(dir: &Path) -> Result<Vec<(String, PathBuf)>, String> {
    let sdk = Sdk::read(dir);
    let mut all = mods::files(dir)?;
    let own: BTreeSet<String> = sdk.script.iter().map(|s| s.to_ascii_uppercase()).collect();
    all.retain(|(n, _)| {
        let up = n.to_ascii_uppercase();
        !own.contains(&up) && !up.ends_with(".LUA") && up != FILE.to_ascii_uppercase()
    });
    if sdk.folders.is_empty() {
        return Ok(all);
    }
    let set = values(dir, &sdk);
    let mut out = BTreeMap::new();
    let mut chosen = Vec::new();
    'file: for (n, p) in all {
        for (f, (k, v)) in &sdk.folders {
            let inside = n.get(..f.len()).is_some_and(|s| s.eq_ignore_ascii_case(f)) && n.as_bytes().get(f.len()) == Some(&b'/');
            if inside {
                if set.get(k) == Some(v) {
                    chosen.push((n[f.len() + 1..].to_string(), p));
                }
                continue 'file;
            }
        }
        out.insert(n, p);
    }
    // What was chosen counts more than what is always there.
    for (n, p) in chosen {
        let same = out.keys().find(|o| mods::key(o) == mods::key(&n)).cloned();
        if let Some(same) = same {
            out.remove(&same);
        }
        out.insert(n, p);
    }
    Ok(out.into_iter().collect())
}

pub(crate) fn stamp(dir: &Path) -> String {
    let sdk = Sdk::read(dir);
    if sdk.options.is_empty() { String::new() } else { format!("{:?}\n", values(dir, &sdk)) }
}

// ---------------------------------------------------------------- mods that do not go together

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Problem {
    /// Needs a mod that is not on, or a newer version of it.
    Missing(String),
    Conflict(String),
    /// Needs a newer version of this program.
    Newer,
}

fn newer_or_same(have: &str, want: &str) -> bool {
    let parts = |s: &str| s.split(|c: char| !c.is_ascii_digit()).filter_map(|p| p.parse::<u64>().ok()).collect::<Vec<_>>();
    let (mut h, mut w) = (parts(have), parts(want));
    let n = h.len().max(w.len());
    h.resize(n, 0);
    w.resize(n, 0);
    h >= w
}

/// What is wrong with each of the mods that are on, by folder.
pub fn problems(on: &[PathBuf]) -> BTreeMap<String, Vec<Problem>> {
    let all: Vec<(String, Sdk, mods::Mod)> =
        on.iter().filter_map(|d| Some((name_of(d), Sdk::read(d), mods::describe(d)?))).collect();
    let find = |id: &str| all.iter().find(|(f, s, _)| s.id.eq_ignore_ascii_case(id) || f.eq_ignore_ascii_case(id));
    let mut out: BTreeMap<String, Vec<Problem>> = BTreeMap::new();
    for (folder, sdk, info) in &all {
        let mut mine = Vec::new();
        if sdk.needs_sdk > VERSION {
            mine.push(Problem::Newer);
        }
        for (id, version) in &sdk.requires {
            if !find(id).is_some_and(|(_, _, m)| newer_or_same(&m.version, version)) {
                mine.push(Problem::Missing(format!("{id} {version}").trim().into()));
            }
        }
        for id in &sdk.conflicts {
            if let Some((f, _, m)) = find(id).filter(|(f, ..)| f != folder) {
                mine.push(Problem::Conflict(m.name.clone()));
                out.entry(f.clone()).or_default().push(Problem::Conflict(info.name.clone()));
            }
        }
        out.entry(folder.clone()).or_default().extend(mine);
    }
    out.retain(|_, l| {
        let mut seen = Vec::new();
        l.retain(|p| !seen.contains(p) && { seen.push(p.clone()); true });
        !l.is_empty()
    });
    out
}

// ---------------------------------------------------------------- what runs in the game

/// A text of Lua.
fn quoted(s: &str) -> String {
    let mut out = String::from("\"");
    for b in s.bytes() {
        match b {
            b'"' | b'\\' => out.extend(['\\', b as char]),
            0x20..=0x7E => out.push(b as char),
            _ => out += &format!("\\{b:03}"),
        }
    }
    out + "\""
}

/// Programs and patches of the PC version that are known, by what is in them, and what does
/// the same here.
enum Known {
    /// A script.
    Script(String),
    /// This version of the game does not have the fault it corrects.
    NotNeeded,
}

/// The records of an IPS patch: where, and what goes there.
fn ips(b: &[u8]) -> Option<Vec<(usize, Vec<u8>)>> {
    let mut b = b.strip_prefix(b"PATCH")?;
    let mut out = Vec::new();
    while !b.starts_with(b"EOF") {
        let head: [u8; 5] = b.get(..5)?.try_into().ok()?;
        let at = u32::from_be_bytes([0, head[0], head[1], head[2]]) as usize;
        let n = u16::from_be_bytes([head[3], head[4]]) as usize;
        b = &b[5..];
        if n == 0 {
            out.push((at, vec![*b.get(2)?; u16::from_be_bytes([b[0], b[1]]) as usize]));
            b = &b[3..];
        } else {
            out.push((at, b.get(..n)?.to_vec()));
            b = &b[n..];
        }
    }
    Some(out)
}

const NO_HOMING: &str = "\
-- Homing Attack, begone!: no target and no mark. In the air he still has the dash.
game.before('player_step', function(c) mem.u32[c[1] + 0x17C0] = 0 end)
game.hook('player_reticle', function() end)
";

/// Sonic's and Super Sonic's physics: 28 numbers each, the same in both versions. Where they
/// are in the PC program, and here.
const PC_PHYSICS: usize = 0x17_FBB0;
const PHYSICS: usize = 0x25_06EC;
const PHYSICS_SIZE: usize = 0x68;

/// A byte of the PC program's physics here: numbers have their bytes the other way round.
fn physics(at: usize) -> Option<usize> {
    let o = at.checked_sub(PC_PHYSICS).filter(|o| *o < 2 * PHYSICS_SIZE)?;
    // Four of them have two bytes.
    let size = if (0x20..0x28).contains(&(o % PHYSICS_SIZE)) { 2 } else { 4 };
    Some(PHYSICS + (o ^ (size - 1)))
}

/// Changes of the PC program's bytes, when all of them are physics.
fn physics_script(changes: &[(usize, Vec<u8>)]) -> Option<String> {
    let mut out = String::from("-- Physics of the PC version.\n");
    for (i, b) in changes.iter().flat_map(|(at, all)| all.iter().enumerate().map(move |(i, b)| (at + i, b))) {
        out += &format!("mem.u8[{:#x}] = {b}\n", physics(i)?);
    }
    (!changes.is_empty()).then_some(out)
}

/// A file of the physics editor for the PC version: names with an address, a type and a value.
fn jvd(b: &[u8]) -> Option<Vec<(usize, Vec<u8>)>> {
    let all: serde_json::Value = serde_json::from_slice(b.strip_prefix(b"\xEF\xBB\xBF").unwrap_or(b)).ok()?;
    let one = |v: &serde_json::Value| {
        let a = v.get("ADRS")?.as_str()?;
        let at = usize::from_str_radix(a.trim_start_matches("0x").trim_start_matches("0X"), 16).ok()?;
        let n = v.get("VAL")?.as_i64()?;
        match v.get("TYPE")?.as_str()? {
            "INT" => Some((at, i32::try_from(n).ok()?.to_le_bytes().to_vec())),
            "SHORT" => Some((at, i16::try_from(n).ok()?.to_le_bytes().to_vec())),
            _ => None,
        }
    };
    all.as_object()?.values().map(one).collect()
}

fn known(name: &str, b: &[u8]) -> Option<Known> {
    if mods::extension(name) == "JVD" {
        return physics_script(&jvd(b)?).map(Known::Script);
    }
    if let Some(r) = ips(b) {
        if let Some(s) = physics_script(&r) {
            return Some(Known::Script(s));
        }
        let homing = [(0x0E_6684, vec![0xEB]), (0x0E_B46B, vec![0x90; 5]), (0x0F_8EA8, vec![0x11])];
        return (r == homing).then(|| Known::Script(NO_HOMING.into()));
    }
    // Enemy Hunter: the count of the save was lost between sessions. Here it is not.
    let file = name.rsplit('/').next().unwrap_or(name);
    (file.eq_ignore_ascii_case("ep1_kill_count_fix.dll") && b.starts_with(b"MZ")).then_some(Known::NotNeeded)
}

/// Programs of the PC version in a mod.
fn programs(dir: &Path) -> Result<Vec<(String, PathBuf)>, String> {
    let mut all = files(dir)?;
    all.retain(|(n, _)| is_program(n));
    Ok(all)
}

pub(crate) fn is_program(name: &str) -> bool {
    matches!(mods::extension(name).as_str(), "IPS" | "JVD" | "DLL" | "EXE" | "ASI" | "BPS" | "XDELTA")
}

/// What becomes of a program of the PC version: `Ok(true)` it works, `Ok(false)` it is not needed.
pub(crate) fn translated(name: &str, path: &Path) -> Result<bool, Why> {
    match fs::read(path).ok().and_then(|b| known(name, &b)) {
        Some(Known::Script(_)) => Ok(true),
        Some(Known::NotNeeded) => Ok(false),
        None => Err(Why::PcOnly),
    }
}

/// The file for the runtime (`SONIC4_MODS_RUN`), or nothing when no mod has a script. `on`:
/// the one that counts most first.
pub fn run_file(on: &[PathBuf]) -> Result<Option<String>, String> {
    let mut all = Vec::new();
    for dir in on.iter().rev() {
        let sdk = Sdk::read(dir);
        let code: String = programs(dir)?
            .iter()
            .filter_map(|(n, p)| match known(n, &fs::read(p).ok()?)? {
                Known::Script(s) => Some(s),
                Known::NotNeeded => None,
            })
            .collect();
        if (sdk.runs() || !code.is_empty()) && sdk.needs_sdk <= VERSION {
            all.push((dir, sdk, code));
        }
    }
    if all.is_empty() {
        return Ok(None);
    }
    // One that another needs starts before it.
    let mut order: Vec<usize> = Vec::new();
    fn add(i: usize, all: &[(&PathBuf, Sdk, String)], order: &mut Vec<usize>, open: &mut Vec<usize>) {
        if order.contains(&i) || open.contains(&i) {
            return;
        }
        open.push(i);
        for (id, _) in &all[i].1.requires {
            if let Some(n) = all.iter().position(|(d, s, _)| s.id.eq_ignore_ascii_case(id) || name_of(d).eq_ignore_ascii_case(id)) {
                add(n, all, order, open);
            }
        }
        open.pop();
        order.push(i);
    }
    (0..all.len()).for_each(|i| add(i, &all, &mut order, &mut Vec::new()));
    let mut out = String::from("return { mods = {\n");
    for (dir, sdk, code) in order.into_iter().map(|i| &all[i]) {
        let info = mods::describe(dir).unwrap_or_default();
        let set = values(dir, sdk);
        let path = |p: &Path| quoted(&p.to_string_lossy().replace('\\', "/"));
        let saves = dir.parent().unwrap_or(dir).join(SAVES);
        fs::create_dir_all(&saves).map_err(|e| format!("{}: {e}", saves.display()))?;
        out += &format!(" {{ id = {}, name = {}, version = {},\n", quoted(&sdk.id), quoted(&info.name), quoted(&info.version));
        out += &format!("  dir = {}, data = {},\n", path(dir), path(&saves.join(format!("{}.lua", name_of(dir)))));
        if let Some(s) = &sdk.script {
            out += &format!("  script = {},\n", quoted(s));
        }
        if !code.is_empty() {
            out += &format!("  code = {},\n", quoted(code));
        }
        out += "  options = {";
        for o in &sdk.options {
            let v = &set[&o.key];
            let v = if matches!(o.kind, Kind::Choice(_)) { quoted(v) } else { v.clone() };
            out += &format!(" [{}] = {v},", quoted(&o.key));
        }
        out += " },\n  patches = {";
        for p in sdk.patches.iter().filter(|p| p.when.as_ref().is_none_or(|(k, v)| set.get(k) == Some(v))) {
            let old = p.old.as_ref().map_or(String::new(), |o| format!("\"{o}\", "));
            out += &format!(" {{ {:#x}, {old}\"{}\" }},", p.at, p.new);
        }
        out += " } },\n";
    }
    Ok(Some(out + "} }\n"))
}

/// What the scripts said the last time: mod and line.
pub fn messages(l10n_cache: &Path) -> Vec<(String, String)> {
    let raw = fs::read(l10n_cache.join(format!("{}.log", crate::MODS_RUN))).unwrap_or_default();
    String::from_utf8_lossy(&raw).lines().filter_map(|l| l.split_once('\t')).map(|(m, t)| (m.into(), t.into())).collect()
}

// ---------------------------------------------------------------- making mods

const EXAMPLE: &str = include_str!("../sdk/script.lua");
const EXAMPLE_INI: &str = include_str!("../sdk/sdk.ini");

/// A new mod with an example of everything, in a folder that is not there yet.
pub fn create(dir: &Path, name: &str, author: &str) -> Result<(), String> {
    let line = |s: &str| s.chars().filter(|c| !c.is_control()).collect::<String>();
    let at = |e: std::io::Error| format!("{}: {e}", dir.display());
    if dir.exists() {
        return Err(format!("{} already exists", dir.display()));
    }
    fs::create_dir_all(dir).map_err(at)?;
    let id: String = name.chars().filter(|c| c.is_ascii_alphanumeric()).collect::<String>().to_ascii_lowercase();
    let ini = format!("Name={}\nAuthors={}\nVersion=1.0\nDescription=\n", line(name), line(author));
    fs::write(dir.join("mod.ini"), ini).map_err(at)?;
    fs::write(dir.join(FILE), EXAMPLE_INI.replace("{id}", &id)).map_err(at)?;
    fs::write(dir.join("script.lua"), EXAMPLE).map_err(at)
}

/// Packs a mod as a ZIP, with its folder at the top.
pub fn pack(dir: &Path, to: &Path) -> Result<(), String> {
    let at = |e: std::io::Error| format!("{}: {e}", to.display());
    let zipped = |e: zip::result::ZipError| format!("{}: {e}", to.display());
    let tmp = to.with_extension("tmp");
    let mut z = zip::ZipWriter::new(fs::File::create(&tmp).map_err(at)?);
    for (name, path) in mods::files(dir)? {
        if name.split('/').any(|p| p.starts_with('.')) {
            continue;
        }
        z.start_file(format!("{}/{name}", name_of(dir)), zip::write::SimpleFileOptions::default().large_file(false)).map_err(zipped)?;
        let mut f = fs::File::open(&path).map_err(|e| format!("{}: {e}", path.display()))?;
        std::io::copy(&mut f, &mut z).map_err(at)?;
    }
    z.finish().map_err(zipped)?;
    fs::rename(&tmp, to).map_err(at)
}

/// Takes the files of the game out, in folders as a mod has them. `only`: a part of the path.
/// Gives how many.
pub fn extract(cpk: &Path, to: &Path, only: &str) -> Result<usize, String> {
    let mut c = Cpk::open(cpk)?;
    let only = only.replace('\\', "/").to_ascii_uppercase();
    let mut count = 0;
    let mut put = |name: &str, b: &[u8]| -> Result<(), String> {
        let name = name.replace('\\', "/");
        if name.split('/').any(|p| p.is_empty() || p == ".." || p.contains(':')) {
            return Ok(());
        }
        let path = to.join(&name);
        let at = |e: std::io::Error| format!("{}: {e}", path.display());
        fs::create_dir_all(path.parent().unwrap_or(to)).map_err(at)?;
        fs::write(&path, b).map_err(at)?;
        count += 1;
        Ok(())
    };
    for i in 0..c.entries.len() {
        let name = c.entries[i].path.clone();
        let ext = mods::extension(&name);
        let up = name.to_ascii_uppercase();
        // A longer text can still name a file inside an archive.
        if !up.contains(&only) && !only.starts_with(&up) {
            continue;
        }
        let wanted = |inside: &str| format!("{up}/{}", inside.to_ascii_uppercase()).contains(&only);
        let b = c.read(i)?;
        if let Some(list) = (ext == "AMB").then(|| amb::walk(&b).ok()).flatten() {
            for e in list.iter().filter(|e| wanted(&e.name)) {
                put(&format!("{name}/{}", e.name), &b[e.start..e.start + e.len])?;
            }
            continue;
        }
        if matches!(ext.as_str(), "CSB" | "CPK") {
            let part = to.join("extract.part");
            fs::create_dir_all(to).and_then(|_| fs::write(&part, &b)).map_err(|e| format!("{}: {e}", part.display()))?;
            let sounds = mods::unpack(&part, &ext);
            let _ = fs::remove_file(&part);
            if let Some(sounds) = sounds {
                for (n, d) in sounds.iter().filter(|(n, _)| wanted(n)) {
                    // The songs belong to the bank with the same name.
                    let bank = name.rsplit_once('.').map_or(name.as_str(), |(n, _)| n);
                    put(&format!("{bank}/{n}"), d)?;
                }
                continue;
            }
        }
        put(&name, &b)?;
    }
    Ok(count)
}

/// What is wrong with a mod, for whoever makes it. With the game also what its files do.
pub fn check(dir: &Path, cpk: Option<&Path>) -> Result<Vec<String>, String> {
    let sdk = Sdk::read(dir);
    let mut out = sdk.mistakes.clone();
    if mods::describe(dir).is_none() {
        out.push("there is no mod.ini".into());
    }
    if sdk.needs_sdk > VERSION {
        out.push(format!("asks for version {} of the SDK; this is {VERSION}", sdk.needs_sdk));
    }
    if let Some(s) = &sdk.script {
        if !dir.join(s).is_file() {
            out.push(format!("{s}: there is no such file"));
        }
    }
    for (f, _) in &sdk.folders {
        if !dir.join(f).is_dir() {
            out.push(format!("{f}: there is no such folder"));
        }
    }
    for p in &sdk.patches {
        if (0x1_0000..0x24_B0D8).contains(&p.at) {
            out.push(format!("{:#x} is code of the game: it was translated, so a patch there does nothing. Hook the function", p.at));
        }
    }
    if let Some(cpk) = cpk {
        let (_, report) = mods::build(cpk, &[dir.to_path_buf()])?;
        if report.used.is_empty() && report.skipped.is_empty() && sdk.script.is_none() && sdk.patches.is_empty() {
            out.push("nothing in it is used: the folders and files need the same names as in the game".into());
        }
        for (file, why) in report.skipped.values().flatten() {
            out.push(match why {
                Why::PcOnly => format!("{file}: only works in the PC version"),
                Why::Unknown => format!("{file}: the game has no such file"),
                Why::NotNeeded => format!("{file}: not needed in this version of the game"),
                Why::Format => format!("{file}: damaged, or in a format that the game cannot read"),
            });
        }
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    const INI: &str = "\
id = my.mod
sdk = 1
requires = base >= 1.2, other
conflicts = foe

[option colour]
name = Colour
name[pt-BR] = Cor
values = red: Red, blue: Blue
values[pt] = red: Vermelho, blue: Azul
default = blue

[option speed]
range = 0 to 10 step 0.5
default = 20

[option hard]
help = Fewer rings

[folder Variants/Red]
when = colour = red

[patches]
0x003A7330: 3F800000 > 3F000000   # half
[patches when hard]
3C0000: 00 01
";

    #[test]
    fn physics_of_the_pc_version() {
        // Fields of four bytes and of two, of Sonic and of Super Sonic.
        assert_eq!(physics(0x17_FBB0), Some(0x25_06EF));
        assert_eq!(physics(0x17_FBD0), Some(0x25_070D));
        assert_eq!(physics(0x17_FC18 + 0x22), Some(0x25_06EC + 0x68 + 0x23));
        assert_eq!((physics(0x17_FBAF), physics(0x17_FC80)), (None, None));
        let patch = b"PATCH\x17\xFB\xE0\x00\x02\x00\x05EOF";
        let Some(Known::Script(s)) = known("a/b.ips", patch) else { panic!() };
        assert_eq!(s.lines().skip(1).collect::<Vec<_>>(), ["mem.u8[0x25071f] = 0", "mem.u8[0x25071e] = 5"]);
        // One byte anywhere else, and nothing of it is used.
        assert!(known("b.ips", b"PATCH\x17\xFB\xE0\x00\x01\x00\x00\x00\x01\x00\x01\x00EOF").is_none());
        let editor = br#"{ "SPD_DEC": { "ADRS": "0x17FBB8", "TYPE": "INT", "VAL": 512, "DEF_VAL": 1024 } }"#;
        let Some(Known::Script(s)) = known("SON_PARAM.JVD", editor) else { panic!() };
        assert!(s.contains("mem.u8[0x2506f6] = 2\n") && s.contains("mem.u8[0x2506f7] = 0\n"), "{s}");
    }

    #[test]
    fn what_a_mod_says() {
        let s = Sdk::parse(INI);
        assert_eq!(s.mistakes, Vec::<String>::new());
        assert_eq!((s.id.as_str(), s.needs_sdk, s.conflicts.len()), ("my.mod", 1, 1));
        assert_eq!(s.requires, [("base".into(), "1.2".into()), ("other".into(), String::new())]);
        let Kind::Choice(c) = &s.options[0].kind else { panic!() };
        assert_eq!((c[0].1.get("en"), c[0].1.get("pt-BR"), s.options[0].name.get("pt-PT")), ("Red", "Vermelho", "Cor"));
        assert_eq!((s.options[0].default.as_str(), s.options[1].default.as_str(), s.options[2].default.as_str()), ("blue", "10", "false"));
        assert_eq!((s.options[0].valid("green"), s.options[1].valid("2.5"), s.options[1].valid("x")), ("blue".into(), "2.5".into(), "10".into()));
        assert_eq!((s.patches.len(), s.patches[0].old.as_deref(), s.patches[1].new.as_str()), (2, Some("3F800000"), "0001"));
        assert_eq!(s.patches[1].when, Some(("hard".into(), "true".into())));
        let bad = Sdk::parse("what\nid=a\n[patches]\nzz: 1\n[folder A]\nwhen = b\n[odd]\n");
        assert_eq!(bad.mistakes.len(), 4, "{:?}", bad.mistakes);
        let example = Sdk::parse(EXAMPLE_INI);
        assert_eq!(example.mistakes, Vec::<String>::new());
        assert!(!example.options.is_empty());
    }

    #[test]
    fn mods_together() {
        let d = std::env::temp_dir().join(format!("s4-sdk-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        let put = |p: &str, t: &[u8]| {
            fs::create_dir_all(d.join(p).parent().unwrap()).unwrap();
            fs::write(d.join(p), t).unwrap();
        };
        put("Top/mod.ini", b"Name=Top\nVersion=1");
        put("Top/sdk.ini", INI.as_bytes());
        put("Top/script.lua", b"");
        put("Top/G_COM/A.DDS", b"always");
        put("Top/Variants/Red/g_com/a.dds", b"red");
        put("Base/mod.ini", b"Name=Base\nVersion=1.10");
        put("Base/sdk.ini", b"id=base");
        put("Base/script.lua", b"");
        put("Foe/mod.ini", b"Name=The foe");
        put("Foe/sdk.ini", b"id=FOE");
        let on: Vec<PathBuf> = ["Foe", "Base", "Top"].map(|n| d.join(n)).into();
        let p = problems(&on);
        assert_eq!(p["Top"], [Problem::Missing("other".into()), Problem::Conflict("The foe".into())]);
        assert_eq!((p["Foe"].clone(), p.get("Base")), (vec![Problem::Conflict("Top".into())], None));
        assert!(newer_or_same("1.10", "1.2") && newer_or_same("2", "2.0") && !newer_or_same("1.1", "1.2"));

        let names = |d: &Path| files(d).unwrap().into_iter().map(|(n, p)| (n, fs::read(p).unwrap())).collect::<Vec<_>>();
        assert_eq!(names(&on[2]), [("G_COM/A.DDS".to_string(), b"always".to_vec()), ("mod.ini".into(), b"Name=Top\nVersion=1".to_vec())]);
        let before = stamp(&on[2]);
        let mut c = Choices::new();
        c.entry("Top".into()).or_default().extend([("colour".to_string(), "red".to_string()), ("hard".into(), "true".into())]);
        save_choices(&d, &c).unwrap();
        assert_eq!(choices(&d), c);
        assert_ne!(stamp(&on[2]), before);
        assert_eq!(names(&on[2])[0], ("g_com/a.dds".to_string(), b"red".to_vec()));

        let run = run_file(&on).unwrap().unwrap();
        assert!(run.find("id = \"base\"").unwrap() < run.find("id = \"my.mod\"").unwrap(), "{run}");
        assert!(run.contains("[\"colour\"] = \"red\", [\"speed\"] = 10, [\"hard\"] = true,"), "{run}");
        assert!(run.contains("{ 0x3a7330, \"3F800000\", \"3F000000\" }, { 0x3c0000, \"0001\" },"), "{run}");
        assert!(!run.contains("FOE") && run_file(&on[..1]).unwrap().is_none());

        create(&d.join("New"), "New mod", "Me").unwrap();
        assert!(create(&d.join("New"), "New mod", "Me").is_err());
        assert_eq!(check(&d.join("New"), None).unwrap(), Vec::<String>::new());
        assert_eq!(Sdk::read(&d.join("New")).id, "newmod");
        fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn patches_of_the_pc_version() {
        let homing = b"PATCH\x0E\x66\x84\0\x01\xEB\x0E\xB4\x6B\0\x05\x90\x90\x90\x90\x90\x0F\x8E\xA8\0\x01\x11EOF";
        assert!(matches!(known("a.ips", homing), Some(Known::Script(_))));
        // The same with a run of one byte.
        let runs = b"PATCH\x0E\x66\x84\0\x01\xEB\x0E\xB4\x6B\0\0\0\x05\x90\x0F\x8E\xA8\0\x01\x11EOF";
        assert!(matches!(known("a.ips", runs), Some(Known::Script(_))));
        assert!(known("a.ips", b"PATCH\0\0\0\0\x01\x01EOF").is_none() && known("a.ips", b"PATCH\0\0").is_none());
        assert!(known("x/other.dll", b"MZ").is_none());
    }
}
