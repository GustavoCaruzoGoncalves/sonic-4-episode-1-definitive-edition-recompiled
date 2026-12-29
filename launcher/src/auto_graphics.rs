//! Automatic graphics: finds, by playing the same act on this machine, the best picture that
//! keeps 60 FPS, and remembers it for this machine only.
//!
//! The runtime half (`runtime/common/auto_graphics`) measures and scales; this one decides what
//! to measure next, picks from the results and keeps the profile. No decision looks at a name.
//! Options that change how correct the picture is (RSX buffers, strict rendering, GPU sync,
//! asynchronous shaders, which leave draws out) are never touched.

use crate::config::{AntiAliasingSetting, AudioConfig, GraphicsConfig, InputConfig};
use crate::device::Device;
use crate::graphics_options::{uses_opengl, Capabilities};
use crate::paths::AppPaths;
use crate::platform::{HANDHELD, IS_ANDROID};
use serde::{Deserialize, Serialize};
use std::fs;
use std::io;
use std::path::{Path, PathBuf};

const FRAME_MS: f32 = 1001.0 / 60.0;
/// One warm-up, which also builds the shaders, and up to four measured runs.
pub const MAX_RUNS: usize = 5;
const BENCH: &str = include_str!("../../runtime/common/auto_graphics/bench/splash_hill_1.txt");
/// `kHeights` of auto_control.c.
pub const HEIGHTS: [u32; 11] = [480, 540, 600, 660, 720, 810, 900, 990, 1080, 1440, 2160];
const HISTORY: usize = 40;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub enum AutoMode {
    /// Every option as the player set it. Also what a settings file without this option means:
    /// an update must not change the picture somebody chose.
    #[default]
    Manual,
    Auto,
    Quality,
    Performance,
}

impl AutoMode {
    pub const ALL: [AutoMode; 4] = [Self::Auto, Self::Quality, Self::Performance, Self::Manual];

    pub fn key(self) -> &'static str {
        match self {
            Self::Manual => "auto.mode_manual",
            Self::Auto => "auto.mode_auto",
            Self::Quality => "auto.mode_quality",
            Self::Performance => "auto.mode_performance",
        }
    }

    /// Share of a frame the GPU may take on average. What is left is for heavier scenes, a hot
    /// device and the system's own drawing. The slowest frames are judged by `late`: a phone
    /// lowers the clock of a GPU with little to do, so their times alone say nothing.
    fn load(self) -> f32 {
        match self {
            Self::Performance => 0.75,
            Self::Quality => 0.95,
            _ => 0.87,
        }
    }

    /// Frames that may miss their time because of the GPU.
    fn late(self) -> f32 {
        match self {
            Self::Performance => 0.005,
            Self::Quality => 0.03,
            _ => 0.01,
        }
    }
}

/// What the automatic modes set. Each can be taken back by the player alone.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Param {
    Resolution,
    AntiAliasing,
    Anisotropy,
}

impl Param {
    pub const ALL: [Param; 3] = [Self::Resolution, Self::AntiAliasing, Self::Anisotropy];

    pub fn label(self) -> String {
        match self {
            Self::Resolution => crate::i18n::t("auto.internal"),
            Self::AntiAliasing => crate::graphics_options::Opt::AntiAliasing.label(),
            Self::Anisotropy => crate::graphics_options::Opt::Anisotropy.label(),
        }
    }
}

/// A picture to try, from the lightest to the heaviest.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct Rung {
    /// Lines the scene is drawn with; 0 = as the player configured.
    pub height: u32,
    pub msaa: u32,
    pub aniso: u32,
}

impl Rung {
    /// How much heavier than another one, roughly; every guess is measured before it is used.
    fn cost(self) -> f32 {
        let lines = self.height.max(1) as f32;
        let samples = match self.msaa {
            0 | 1 => 1.0,
            2 => 1.35,
            4 => 1.8,
            _ => 2.8,
        };
        lines * lines * samples * if self.aniso > 2 { 1.1 } else { 1.0 }
    }

    pub fn text(self) -> String {
        let mut out = match self.height {
            0 => crate::i18n::t("auto.as_configured"),
            // The width follows the screen: 1280 or, on a long phone, 1600 for 720 lines.
            h => format!("{h}p"),
        };
        if self.msaa > 1 {
            out.push_str(&format!(" · MSAA {}×", self.msaa));
        }
        if self.aniso > 1 {
            out.push_str(&format!(" · AF {}×", self.aniso));
        }
        out
    }
}

/// The runtime's report, the fields the launcher uses.
#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct Report {
    pub complete: bool,
    pub dynamic: bool,
    pub height: u32,
    pub seconds: f32,
    pub frames: u32,
    pub late: u32,
    pub changes: u32,
    pub drops: u32,
    pub fps: f32,
    pub low1: f32,
    pub low01: f32,
    pub p95_ms: f32,
    pub p99_ms: f32,
    pub max_ms: f32,
    /// Negative: this GPU gives no times.
    pub gpu_ms: f32,
    pub gpu_p95_ms: f32,
    pub cpu_ms: f32,
    pub video_thread_ms: f32,
    pub compiled_late: u32,
    pub memory_mb: f32,
    pub available_mb: f32,
    pub thermal_worst: i32,
    pub headroom_worst: f32,
    pub power_save: bool,
    pub bottleneck: String,
}

impl Report {
    pub fn read(path: &Path) -> Option<Self> {
        serde_json::from_str(&fs::read_to_string(path).ok()?).ok()
    }

    fn gpu(&self) -> Option<f32> {
        (self.gpu_ms > 0.0).then_some(self.gpu_ms)
    }

    fn others(&self) -> bool {
        matches!(self.bottleneck.as_str(), "cpu" | "memory" | "shaders" | "display")
    }

    /// Late frames without those that waited for a shader, which happens once.
    fn late_share(&self) -> f32 {
        self.late.saturating_sub(self.compiled_late) as f32 / self.frames.max(1) as f32
    }

    pub fn smooth(&self, mode: AutoMode) -> bool {
        self.late_share() <= mode.late()
    }

    /// Fewer pixels help only when the GPU is what is late. When something else is, a picture
    /// that takes the GPU less than half of its share is kept, and so is one that is no later
    /// than the lightest picture was (`floor`).
    fn holds(&self, mode: AutoMode, floor: Option<f32>) -> bool {
        let budget = mode.load() * FRAME_MS;
        let no_worse = floor.is_some_and(|f| self.late_share() <= f * 1.25 + 0.005);
        self.complete
            && match self.gpu() {
                Some(ms) if self.smooth(mode) || no_worse => ms <= budget,
                Some(ms) => self.others() && ms <= budget * 0.5,
                None => self.smooth(mode),
            }
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Run {
    pub rung: Rung,
    /// The warm-up: the runtime moves the height itself.
    pub warm_up: bool,
    #[serde(default)]
    pub report: Option<Report>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Next {
    Run { rung: Rung, warm_up: bool },
    /// `reached` is false when even the lightest picture missed the goal.
    Done { rung: Rung, reached: bool },
    Failed,
}

/// The search for one mode. Saved between runs: Android may drop the launcher while the game
/// is in front.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Evaluation {
    pub mode: AutoMode,
    ladder: Vec<Rung>,
    pub runs: Vec<Run>,
    /// Unix time the last run started.
    pub started: i64,
}

impl Evaluation {
    pub fn new(g: &GraphicsConfig, device: &Device, caps: &Capabilities) -> Self {
        Self { mode: g.auto_mode, ladder: ladder(g, device, caps), runs: Vec::new(), started: 0 }
    }

    /// The last rung that differs from the first in its height alone.
    fn plain_top(&self) -> usize {
        let first = self.ladder[0];
        self.ladder.iter().rposition(|r| (r.msaa, r.aniso) == (first.msaa, first.aniso)).unwrap_or(0)
    }

    pub fn next(&self) -> Next {
        let run = |at: usize| Next::Run { rung: self.ladder[at], warm_up: false };
        let Some(warm) = self.runs.first() else {
            let top = self.plain_top();
            return Next::Run { rung: self.ladder[top], warm_up: true };
        };
        if self.runs.iter().any(|r| !r.report.as_ref().is_some_and(|m| m.complete)) {
            return Next::Failed;
        }
        let place = |rung: Rung| self.ladder.iter().position(|r| *r == rung);
        // Frames that are late even with the lightest picture, and not because of the GPU.
        let lightest = self.runs[1..].iter().find(|r| r.rung == self.ladder[0]).and_then(|r| r.report.as_ref());
        let floor = lightest.filter(|m| m.others()).map(|m| m.late_share());
        let (mut good, mut bad) = (None::<usize>, self.ladder.len());
        for r in &self.runs[1..] {
            let (Some(at), Some(m)) = (place(r.rung), &r.report) else { continue };
            if m.holds(self.mode, floor) {
                good = Some(good.map_or(at, |g| g.max(at)));
            } else {
                bad = bad.min(at);
            }
        }
        // Noise can fail a rung below one that held: the lower of the two is believed.
        let good = good.filter(|g| *g < bad);
        if self.runs.len() >= MAX_RUNS || good.is_some_and(|g| g + 1 >= bad) || bad == 0 {
            return Next::Done { rung: self.ladder[good.unwrap_or(0)], reached: good.is_some() };
        }
        let last = self.runs.last().and_then(|r| r.report.as_ref()).unwrap_or(warm.report.as_ref().unwrap());
        let from = if self.runs.len() == 1 {
            // Where the warm-up came to rest.
            let top = self.plain_top();
            self.ladder[..=top].iter().rposition(|r| r.height == 0 || r.height <= last.height).unwrap_or(0)
        } else {
            self.runs.last().and_then(|r| place(r.rung)).unwrap_or(0)
        };
        let guess = match last.gpu() {
            // Room for the difference between a guess and the real thing.
            Some(ms) => {
                let budget = self.mode.load() * FRAME_MS * 0.95;
                let base = self.ladder[from].cost();
                self.ladder.iter().rposition(|r| ms * r.cost() / base <= budget).unwrap_or(0)
            }
            None => from,
        };
        if self.runs.len() == 1 {
            return run(guess.max(from.saturating_sub(1)));
        }
        // Late although the GPU has room: only the lightest picture can tell whose fault it is.
        if lightest.is_none() && good.is_none() && last.others() {
            return run(0);
        }
        let low = good.map_or(0, |g| g + 1);
        run(guess.clamp(low, bad - 1))
    }
}

/// Every picture this machine can show, given what the player fixed.
fn ladder(g: &GraphicsConfig, device: &Device, caps: &Capabilities) -> Vec<Rung> {
    let fixed = |p| g.auto_released.contains(&p);
    let (min, max) = limits(g, device);
    let mut msaa: Vec<u32> = if fixed(Param::AntiAliasing) { vec![g.anti_aliasing.sample_count()] } else { vec![1] };
    let aniso = if fixed(Param::Anisotropy) { g.anisotropic_filter } else { 0 };
    let mut out: Vec<Rung> = if fixed(Param::Resolution) {
        vec![Rung { height: 0, msaa: msaa[0], aniso }]
    } else {
        let mut heights: Vec<u32> = HEIGHTS.into_iter().filter(|h| (min..=max).contains(h)).collect();
        for edge in [min, max] {
            if !heights.contains(&edge) {
                heights.push(edge);
            }
        }
        heights.sort_unstable();
        heights.into_iter().map(|height| Rung { height, msaa: msaa[0], aniso }).collect()
    };
    // Sharper surfaces and edges come after the full size, larger sizes than that last.
    let full = out.iter().rposition(|r| r.height <= 1080).unwrap_or(0);
    let larger = out.split_off(full + 1);
    let base = out[full];
    let better = if fixed(Param::Anisotropy) || !caps.aniso(16) { base.aniso } else { 16 };
    if better != base.aniso {
        out.push(Rung { aniso: better, ..base });
    }
    if !fixed(Param::AntiAliasing) {
        for setting in [AntiAliasingSetting::Msaa2x, AntiAliasingSetting::Msaa4x] {
            if caps.msaa(setting) {
                msaa.push(setting.sample_count());
                out.push(Rung { aniso: better, msaa: setting.sample_count(), ..base });
            }
        }
    }
    let best = *msaa.last().unwrap_or(&1);
    out.extend(larger.into_iter().map(|r| Rung { msaa: best, aniso: better, ..r }));
    out
}

/// Smallest and largest height, from the player or from the screen. A picture larger than the
/// screen is still sharper, so Quality may use it; the others stop at the screen.
pub fn limits(g: &GraphicsConfig, device: &Device) -> (u32, u32) {
    let screen = device.screen_lines().unwrap_or(1080).max(1080);
    let top = if HANDHELD { 1080 } else if g.auto_mode == AutoMode::Quality { 2160 } else { screen.min(2160) };
    let max = if g.auto_max > 0 { g.auto_max.min(if HANDHELD { 1080 } else { 2160 }) } else { top };
    // The picture of a phone is never drawn with more lines than the player gave it.
    let max = if HANDHELD { max.min(g.height.max(480)) } else { max };
    // 480, the lowest rung, not 540: a GPU that cannot hold 540 (a weak Mali at a 2K
    // screen, say) must still have a lighter picture to fall back to, in the benchmark
    // and in the dynamic resolution of a normal session.
    let min = if g.auto_min > 0 { g.auto_min } else { 480 };
    (min.clamp(480, max), max)
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Choice {
    pub mode: AutoMode,
    pub rung: Rung,
    pub reached: bool,
    pub report: Report,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Event {
    pub date: String,
    /// "evaluation" or "session".
    pub what: String,
    pub rung: Rung,
    pub report: Report,
}

/// Why the profile may no longer be right.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Stale {
    Hardware,
    Driver,
    Game,
    Sessions,
}

impl Stale {
    pub fn key(self) -> &'static str {
        match self {
            Self::Hardware => "auto.why_hardware",
            Self::Driver => "auto.why_driver",
            Self::Game => "auto.why_game",
            Self::Sessions => "auto.why_sessions",
        }
    }
}

#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct Profile {
    pub device: Device,
    /// Version of the launcher, which brings the game's runtime with it.
    pub game: String,
    pub date: String,
    pub choices: Vec<Choice>,
    pub history: Vec<Event>,
    /// Sessions in a row that did not keep up although this profile said they would.
    pub missed: u32,
}

impl Profile {
    pub fn choice(&self, mode: AutoMode) -> Option<&Choice> {
        self.choices.iter().find(|c| c.mode == mode)
    }

    /// The picture for a mode. One that was not measured itself starts from what the runs for
    /// another mode showed about this machine, not from the standard settings.
    pub fn rung(&self, mode: AutoMode) -> Option<Rung> {
        if let Some(choice) = self.choice(mode) {
            return Some(choice.rung);
        }
        self.choices.first()?;
        let runs = self.history.iter().filter(|e| e.what == "evaluation");
        let heaviest = |a: &Rung, b: &Rung| a.cost().total_cmp(&b.cost());
        let kept = runs.filter(|e| e.report.holds(mode, None)).map(|e| e.rung);
        kept.chain(self.choices.iter().filter(|c| c.report.holds(mode, None)).map(|c| c.rung))
            .max_by(heaviest)
            .or_else(|| self.choices.iter().map(|c| c.rung).min_by(heaviest))
    }

    pub fn stale(&self, now: &Device) -> Option<Stale> {
        if self.choices.is_empty() {
            None
        } else if self.device.key() != now.key() {
            Some(Stale::Hardware)
        } else if self.device.driver != now.driver {
            Some(Stale::Driver)
        } else if self.game != env!("CARGO_PKG_VERSION") {
            Some(Stale::Game)
        } else {
            (self.missed >= 2).then_some(Stale::Sessions)
        }
    }

    fn remember(&mut self, what: &str, rung: Rung, report: Report) {
        self.history.push(Event { date: now(), what: what.into(), rung, report });
        let extra = self.history.len().saturating_sub(HISTORY);
        self.history.drain(..extra);
    }

    /// A finished search: what every mode gets from the same measurements, where they suffice.
    pub fn finish(&mut self, e: &Evaluation, rung: Rung, reached: bool, device: &Device) {
        if self.device.key() != device.key() {
            self.history.clear();
        }
        if self.device != *device || self.game != env!("CARGO_PKG_VERSION") {
            self.choices.clear();
        }
        self.device = device.clone();
        self.game = env!("CARGO_PKG_VERSION").into();
        self.date = now();
        self.missed = 0;
        let measured = e.runs[1..].iter().filter_map(|r| r.report.as_ref().map(|m| (r.rung, m)));
        for (tried, report) in measured {
            self.remember("evaluation", tried, report.clone());
            if tried == rung {
                self.choices.retain(|c| c.mode != e.mode);
                self.choices.push(Choice { mode: e.mode, rung, reached, report: report.clone() });
            }
        }
        // Two searches differ by a few late frames. A mode that asks for less room never ends
        // with a lighter picture than a stricter one held on this same machine.
        let stricter = self.choices.iter().filter(|c| c.reached && c.mode.load() < e.mode.load());
        let best = stricter.max_by(|a, b| a.rung.cost().total_cmp(&b.rung.cost())).cloned();
        if let (Some(best), Some(mine)) = (best, self.choices.iter_mut().find(|c| c.mode == e.mode)) {
            if best.rung.cost() > mine.rung.cost() {
                *mine = Choice { mode: e.mode, ..best };
            }
        }
    }

    /// After a session of play. A short one says little.
    pub fn session(&mut self, mode: AutoMode, report: &Report) {
        let Some(choice) = self.choice(mode) else { return };
        if report.seconds < 120.0 {
            return;
        }
        let (rung, reached) = (choice.rung, choice.reached);
        let lost = report.late_share() > 0.03 && report.bottleneck == "gpu"
            || rung.height > 0 && report.height > 0 && report.height * 100 < rung.height * 85;
        self.missed = if lost && reached { self.missed + 1 } else { 0 };
        self.remember("session", Rung { height: report.height, ..rung }, report.clone());
    }
}

fn now() -> String {
    chrono::Local::now().format("%Y-%m-%d %H:%M").to_string()
}

// ---- settings ----

/// The automatic half has something to say about this configuration.
pub fn active(g: &GraphicsConfig) -> bool {
    g.auto_mode != AutoMode::Manual && !uses_opengl(g)
}

pub fn controls(g: &GraphicsConfig, p: Param) -> bool {
    active(g) && !g.auto_released.contains(&p)
}

fn set_rung(g: &mut GraphicsConfig, rung: Rung) {
    if controls(g, Param::AntiAliasing) {
        g.anti_aliasing = match rung.msaa {
            2 => AntiAliasingSetting::Msaa2x,
            4 => AntiAliasingSetting::Msaa4x,
            8 => AntiAliasingSetting::Msaa8x,
            _ => AntiAliasingSetting::Disabled,
        };
    }
    if controls(g, Param::Anisotropy) {
        g.anisotropic_filter = rung.aniso;
    }
    if controls(g, Param::Resolution) {
        g.auto_height = rung.height;
    }
}

/// Puts what was measured for the current mode into the settings.
pub fn apply(g: &mut GraphicsConfig, profile: &Profile) {
    g.auto_height = 0;
    if let Some(rung) = profile.rung(g.auto_mode).filter(|_| active(g)) {
        set_rung(g, rung);
    }
    if controls(g, Param::Resolution) {
        g.manual_height = 0;
    }
}

/// Another mode. Manual starts from the picture on the screen: only what the player then
/// changes is different.
pub fn set_mode(g: &mut GraphicsConfig, mode: AutoMode, profile: &Profile) {
    if mode == AutoMode::Manual && controls(g, Param::Resolution) {
        g.manual_height = g.auto_height;
    }
    g.auto_mode = mode;
    if mode == AutoMode::Manual {
        g.auto_height = 0;
        g.auto_released.clear();
    } else {
        apply(g, profile);
    }
}

/// The lines of the scene, set by hand; 0 = what the other options say.
pub fn set_height(g: &mut GraphicsConfig, height: u32) {
    if controls(g, Param::Resolution) {
        g.auto_released.push(Param::Resolution);
    }
    g.auto_height = 0;
    g.manual_height = height;
}

/// The options the player just changed by hand leave the automatic control.
pub fn release_changed(before: &GraphicsConfig, g: &mut GraphicsConfig) -> Vec<Param> {
    if HANDHELD && before.scene_resolution != g.scene_resolution {
        g.manual_height = 0;
    }
    if !active(before) || before.auto_mode != g.auto_mode {
        return Vec::new();
    }
    let changed = |p: &Param| match p {
        // On the desktop `width` and `height` are the window, which nothing automatic touches.
        // The size of the whole picture is a limit for it, not a replacement.
        Param::Resolution => HANDHELD && before.scene_resolution != g.scene_resolution,
        Param::AntiAliasing => before.anti_aliasing != g.anti_aliasing,
        Param::Anisotropy => before.anisotropic_filter != g.anisotropic_filter,
    };
    let out: Vec<_> = Param::ALL.into_iter().filter(|p| controls(before, *p) && changed(p)).collect();
    g.auto_released.extend(&out);
    if out.contains(&Param::Resolution) {
        g.auto_height = 0;
    }
    out
}

/// One command back: every option under automatic control again.
pub fn take_back(g: &mut GraphicsConfig, profile: &Profile) {
    if g.auto_mode == AutoMode::Manual {
        g.auto_mode = AutoMode::Auto;
    }
    g.auto_released.clear();
    apply(g, profile);
}

// ---- what the game is started with ----

/// `PS3RECOMP_AUTO_*` of a normal session.
pub fn play_variables(g: &GraphicsConfig, device: &Device, paths: &AppPaths) -> Vec<(String, String)> {
    if uses_opengl(g) {
        return Vec::new();
    }
    let by_hand = !controls(g, Param::Resolution) && g.manual_height > 0;
    let kept = by_hand.then(|| ("PS3RECOMP_AUTO_RES_START".to_string(), g.manual_height.to_string()));
    if !active(g) {
        return kept.into_iter().collect();
    }
    let mut out = vec![("PS3RECOMP_AUTO_REPORT".to_string(), text(&session_report(paths)))];
    if controls(g, Param::Resolution) {
        let (min, max) = limits(g, device);
        // Before the first measurement the full size is the most that is tried.
        let top = if g.auto_height > 0 { g.auto_height.clamp(min, max) } else { max.min(1080) };
        let start = if g.auto_height > 0 { top } else { top.min(720) };
        out.push(("PS3RECOMP_AUTO_RES_START".into(), start.to_string()));
        if g.auto_dynamic || g.auto_height == 0 {
            out.extend(moving(min, top, g.auto_mode));
        }
    }
    out.extend(kept);
    out
}

fn moving(min: u32, max: u32, mode: AutoMode) -> [(String, String); 4] {
    [
        ("PS3RECOMP_AUTO_RES".into(), "1".into()),
        ("PS3RECOMP_AUTO_RES_MIN".into(), min.to_string()),
        ("PS3RECOMP_AUTO_RES_MAX".into(), max.to_string()),
        ("PS3RECOMP_AUTO_LOAD".into(), format!("{:.0}", mode.load() * 100.0)),
    ]
}

/// A benchmark: its settings, its variables and its own empty save folder. The player's saves,
/// trophies and settings are not read or written.
pub struct Launch {
    pub graphics: GraphicsConfig,
    pub audio: AudioConfig,
    pub input: InputConfig,
    pub variables: Vec<(String, String)>,
}

pub fn bench_launch(
    g: &GraphicsConfig, audio: &AudioConfig, input: &InputConfig, rung: Rung, warm_up: bool, device: &Device,
    paths: &AppPaths, title_id: &str,
) -> io::Result<Launch> {
    let dir = paths.game_cache_dir(title_id).join("auto_graphics");
    let saves = dir.join("saves");
    if saves.exists() {
        fs::remove_dir_all(&saves)?;
    }
    fs::create_dir_all(&saves)?;
    let act = dir.join("act.txt");
    fs::write(&act, BENCH)?;
    let _ = fs::remove_file(bench_report(paths));
    let mut graphics = g.clone();
    set_rung(&mut graphics, rung);
    graphics.fps_limit = 60;
    graphics.fps_custom = false;
    graphics.frame_wait_ms = 0;
    let mut variables = vec![
        ("PS3RECOMP_AUTO_BENCH".to_string(), text(&act)),
        ("PS3RECOMP_AUTO_REPORT".into(), text(&bench_report(paths))),
        ("PS3_GAMEDATA_ROOT".into(), text(&saves)),
        ("PAD_NO_HOST".into(), "1".into()),
        ("SONIC4_TROPHY_NOTIFY".into(), "0".into()),
    ];
    if rung.height > 0 {
        let start = if warm_up { rung.height.min(720) } else { rung.height };
        variables.push(("PS3RECOMP_AUTO_RES_START".into(), start.to_string()));
        if warm_up {
            variables.extend(moving(limits(g, device).0, rung.height, g.auto_mode));
        }
    }
    Ok(Launch {
        graphics,
        audio: AudioConfig { muted: true, ..audio.clone() },
        input: InputConfig {
            enter_button: crate::config::EnterButton::Cross,
            gameplay: crate::gameplay::GameplayConfig::original(),
            ..input.clone()
        },
        variables,
    })
}

fn text(path: &Path) -> String {
    path.to_string_lossy().into_owned()
}

// ---- files ----

fn dir(paths: &AppPaths) -> PathBuf {
    paths.config_dir().join("auto_graphics")
}
pub fn session_report(paths: &AppPaths) -> PathBuf {
    dir(paths).join("session.json")
}
pub fn bench_report(paths: &AppPaths) -> PathBuf {
    dir(paths).join("benchmark.json")
}
fn evaluation_file(paths: &AppPaths) -> PathBuf {
    dir(paths).join("evaluation.json")
}

fn save<T: Serialize>(path: &Path, value: &T) -> io::Result<()> {
    if let Some(dir) = path.parent() {
        fs::create_dir_all(dir)?;
    }
    let tmp = path.with_extension("tmp");
    fs::write(&tmp, serde_json::to_string_pretty(value)?)?;
    fs::rename(tmp, path)
}

fn load<T: for<'a> Deserialize<'a>>(path: &Path) -> Option<T> {
    serde_json::from_str(&fs::read_to_string(path).ok()?).ok()
}

/// The automatic graphics as the launcher holds them.
pub struct Store {
    pub device: Device,
    pub profile: Profile,
    pub running: Option<Evaluation>,
    /// The game is up for the current run, or for play.
    launched: bool,
    playing: bool,
}

/// What the launcher has to do after [`Store::tick`].
pub enum Action {
    None,
    Launch { rung: Rung, warm_up: bool },
    /// The search ended; the settings are up to date.
    Finished { rung: Rung, reached: bool },
    Failed,
}

impl Store {
    pub fn load(paths: &AppPaths, device: Device) -> Self {
        let _ = fs::create_dir_all(dir(paths));
        let profile = load(&dir(paths).join(format!("{}.json", device.key()))).unwrap_or_default();
        // A search is only carried on by an Android launcher that was dropped during a run.
        let recent = |e: &Evaluation| IS_ANDROID && (0..900).contains(&(chrono::Local::now().timestamp() - e.started));
        let running = load(&evaluation_file(paths)).filter(recent);
        if running.is_none() {
            let _ = fs::remove_file(evaluation_file(paths));
        }
        Self { device, profile, launched: running.is_some(), running, playing: false }
    }

    fn save_profile(&self, paths: &AppPaths) -> io::Result<()> {
        save(&dir(paths).join(format!("{}.json", self.device.key())), &self.profile)
    }

    pub fn start(&mut self, g: &GraphicsConfig, caps: &Capabilities) {
        self.running = Some(Evaluation::new(g, &self.device, caps));
        self.launched = false;
    }

    pub fn cancel(&mut self, paths: &AppPaths) {
        self.running = None;
        self.launched = false;
        let _ = fs::remove_file(evaluation_file(paths));
    }

    /// The game started for this run.
    pub fn run_started(&mut self, paths: &AppPaths, rung: Rung, warm_up: bool) {
        if let Some(e) = &mut self.running {
            e.runs.push(Run { rung, warm_up, report: None });
            e.started = chrono::Local::now().timestamp();
            self.launched = true;
            let _ = save(&evaluation_file(paths), e);
        }
    }

    pub fn play_started(&mut self, paths: &AppPaths) {
        let _ = fs::remove_file(session_report(paths));
        self.playing = true;
    }

    /// `game_runs` is false once the game has closed.
    pub fn tick(&mut self, g: &mut GraphicsConfig, paths: &AppPaths, game_runs: bool) -> Action {
        if game_runs {
            return Action::None;
        }
        if std::mem::take(&mut self.playing) {
            if let Some(report) = Report::read(&session_report(paths)).filter(|_| active(g)) {
                self.profile.session(g.auto_mode, &report);
                let _ = self.save_profile(paths);
            }
        }
        let Some(e) = &mut self.running else { return Action::None };
        if std::mem::take(&mut self.launched) {
            if let Some(run) = e.runs.last_mut() {
                run.report = Report::read(&bench_report(paths));
            }
        }
        let next = e.next();
        match next {
            Next::Run { rung, warm_up } => return Action::Launch { rung, warm_up },
            Next::Done { rung, reached } => {
                let e = e.clone();
                self.cancel(paths);
                self.profile.finish(&e, rung, reached, &self.device);
                let (rung, reached) = self.profile.choice(e.mode).map_or((rung, reached), |c| (c.rung, c.reached));
                apply(g, &self.profile);
                let _ = self.save_profile(paths);
                Action::Finished { rung, reached }
            }
            Next::Failed => {
                self.cancel(paths);
                Action::Failed
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn device(screen: &str) -> Device {
        Device { screen: screen.into(), gpu: "g".into(), ..Device::default() }
    }
    fn config(mode: AutoMode) -> GraphicsConfig {
        GraphicsConfig { auto_mode: mode, ..GraphicsConfig::default() }
    }

    /// A made-up machine: GPU time grows with the pixels, plus what does not depend on them.
    fn play(e: &mut Evaluation, ms_1080: f32, fixed: f32, cpu_late: bool) -> (Rung, bool) {
        loop {
            match e.next() {
                Next::Run { rung, warm_up } => {
                    let full = Rung { height: 1080, msaa: 1, aniso: 0 }.cost();
                    let ms = |r: Rung| fixed + ms_1080 * r.cost() / full;
                    let mut at = rung;
                    if warm_up {
                        while at.height > 480 && ms(at) > 0.87 * FRAME_MS {
                            at.height -= 90;
                        }
                    }
                    let gpu = ms(at);
                    let slow = gpu > FRAME_MS;
                    e.runs.push(Run {
                        rung,
                        warm_up,
                        report: Some(Report {
                            complete: true,
                            height: at.height,
                            frames: 3600,
                            late: if slow || cpu_late { 900 } else { 3 },
                            gpu_ms: gpu,
                            gpu_p95_ms: gpu * 1.2,
                            bottleneck: if slow { "gpu" } else if cpu_late { "cpu" } else { "none" }.into(),
                            ..Report::default()
                        }),
                    });
                }
                Next::Done { rung, reached } => return (rung, reached),
                Next::Failed => panic!("failed"),
            }
            assert!(e.runs.len() <= MAX_RUNS);
        }
    }

    fn search(mode: AutoMode, screen: &str, ms_1080: f32, fixed: f32) -> (Rung, bool, usize) {
        let mut e = Evaluation::new(&config(mode), &device(screen), &Capabilities::default());
        let (rung, reached) = play(&mut e, ms_1080, fixed, false);
        (rung, reached, e.runs.len())
    }

    #[test]
    fn a_fast_machine_gets_the_best_picture_at_once() {
        let (rung, reached, runs) = search(AutoMode::Auto, "1920x1080", 0.5, 0.0);
        assert_eq!((rung, reached), (Rung { height: 1080, msaa: 4, aniso: 16 }, true));
        assert_eq!(runs, 2, "the warm-up and one proof");
        assert_eq!(search(AutoMode::Quality, "1920x1080", 0.5, 0.0).0.height, 2160);
        assert_eq!(search(AutoMode::Auto, "2560x1440", 0.5, 0.0).0.height, 1440);
    }

    #[test]
    fn a_slow_machine_gets_the_size_it_holds() {
        for (ms, fixed) in [(24.0, 1.0), (20.0, 4.0), (30.0, 2.0), (17.0, 0.0), (15.5, 0.0)] {
            let (auto, reached, _) = search(AutoMode::Auto, "1080x2400", ms, fixed);
            assert!(reached && auto.height < 1080 && auto.height >= 480, "{ms}+{fixed}: {auto:?}");
            let used = fixed + ms * (auto.height as f32 / 1080.0).powi(2);
            assert!(used <= 0.87 * FRAME_MS, "{ms}+{fixed}: {auto:?} takes {used}");
            let performance = search(AutoMode::Performance, "1080x2400", ms, fixed).0;
            let quality = search(AutoMode::Quality, "1080x2400", ms, fixed).0;
            assert!(performance.height <= auto.height && auto.height <= quality.height);
        }
    }

    #[test]
    fn a_machine_below_the_goal_is_told_so() {
        let (rung, reached, _) = search(AutoMode::Auto, "720x1600", 90.0, 5.0);
        assert_eq!((rung.height, reached), (480, false));
    }

    /// A GPU that cannot hold 540 still gets the lightest rung, in the search and while playing.
    #[test]
    fn the_default_floor_is_the_lowest_rung() {
        let tablet = device("2560x1600");
        assert_eq!(limits(&config(AutoMode::Performance), &tablet).0, 480);
        let vars = play_variables(&config(AutoMode::Performance), &tablet, &AppPaths::new("/x".into()));
        assert!(vars.contains(&("PS3RECOMP_AUTO_RES_MIN".into(), "480".into())), "{vars:?}");
        let steps = ladder(&config(AutoMode::Performance), &tablet, &Capabilities::default());
        assert_eq!(steps.first().unwrap().height, 480);
    }

    #[test]
    fn a_slow_processor_does_not_cost_resolution() {
        let mut e = Evaluation::new(&config(AutoMode::Auto), &device("1920x1080"), &Capabilities::default());
        assert_eq!(play(&mut e, 2.0, 0.0, true).0.height, 1080);
    }

    /// The Moto G9 Play, as measured: some 4 % of the frames are late at any size, more of them
    /// once the GPU is late as well.
    #[test]
    fn a_phone_that_is_never_quite_smooth_keeps_what_costs_nothing() {
        for (mode, least, most) in [(AutoMode::Performance, 480, 540), (AutoMode::Auto, 600, 660), (AutoMode::Quality, 600, 660)] {
            let mut e = Evaluation::new(&config(mode), &device("720x1600"), &Capabilities::default());
            let height = loop {
                let (rung, warm_up) = match e.next() {
                    Next::Run { rung, warm_up } => (rung, warm_up),
                    Next::Done { rung, .. } => break rung.height,
                    Next::Failed => panic!(),
                };
                let height = if warm_up { 540 } else { rung.height };
                let (late, gpu_ms, why) = match height {
                    h if h <= 540 => (152, 12.78, "cpu"),
                    600 => (132, 13.41, "cpu"),
                    660 => (230, 14.5, "gpu"),
                    720 => (335, 15.55, "gpu"),
                    _ => (1619, 20.6, "gpu"),
                };
                let report = Report { complete: true, height, frames: 3580, late, gpu_ms, bottleneck: why.into(), ..Report::default() };
                e.runs.push(Run { rung, warm_up, report: Some(report) });
            };
            assert!((least..=most).contains(&height), "{mode:?}: {height}");
        }
    }

    /// The Moto G52: 660 lines missed the limit of Quality by one frame, 540 lines were as late.
    #[test]
    fn one_late_frame_does_not_decide_and_quality_is_never_below_automatic() {
        let phone = device("1080x2400");
        let run = |height, late, gpu_ms, why: &str| Run {
            rung: Rung { height, msaa: 1, aniso: 0 },
            warm_up: false,
            report: Some(Report { complete: true, height, frames: 3595, late, gpu_ms, bottleneck: why.into(), ..Report::default() }),
        };
        let mut e = Evaluation::new(&config(AutoMode::Quality), &phone, &Capabilities::default());
        e.runs = vec![run(660, 90, 13.6, "cpu"), run(660, 78, 13.58, "cpu"), run(540, 61, 11.99, "cpu")];
        e.runs[0].warm_up = true;
        assert_eq!(e.next(), Next::Run { rung: Rung { height: 720, msaa: 1, aniso: 0 }, warm_up: false });
        e.runs.push(run(720, 85, 14.7, "gpu"));
        let mut p = Profile { choices: vec![Choice { mode: AutoMode::Auto, rung: Rung { height: 810, msaa: 1, aniso: 0 }, reached: true, report: Report::default() }], ..Profile::default() };
        p.device = phone.clone();
        p.game = env!("CARGO_PKG_VERSION").into();
        p.finish(&e, e.runs[3].rung, true, &phone);
        assert_eq!(p.choice(AutoMode::Quality).unwrap().rung.height, 810);
    }

    #[test]
    fn a_run_that_was_closed_ends_the_search_without_a_result() {
        let mut e = Evaluation::new(&config(AutoMode::Auto), &device("1920x1080"), &Capabilities::default());
        let Next::Run { rung, warm_up } = e.next() else { panic!() };
        e.runs.push(Run { rung, warm_up, report: Some(Report::default()) });
        assert_eq!(e.next(), Next::Failed);
        e.runs[0].report = None;
        assert_eq!(e.next(), Next::Failed);
    }

    #[test]
    fn what_the_player_fixed_is_not_searched_or_changed() {
        let mut g = config(AutoMode::Auto);
        let before = g.clone();
        g.anti_aliasing = AntiAliasingSetting::Msaa8x;
        assert_eq!(release_changed(&before, &mut g), [Param::AntiAliasing]);
        let steps = ladder(&g, &device("1920x1080"), &Capabilities::default());
        assert!(steps.iter().all(|r| r.msaa == 8) && steps.len() > 3);
        set_rung(&mut g, Rung { height: 720, msaa: 1, aniso: 4 });
        assert_eq!((g.anti_aliasing, g.anisotropic_filter, g.auto_height), (AntiAliasingSetting::Msaa8x, 4, 720));
        take_back(&mut g, &Profile::default());
        assert!(g.auto_released.is_empty());
        // By hand, nothing automatic reaches the game.
        g.auto_mode = AutoMode::Manual;
        assert!(play_variables(&g, &device("1920x1080"), &AppPaths::new("/x".into())).is_empty());
    }

    #[test]
    fn the_ladder_climbs_inside_the_limits() {
        for mode in [AutoMode::Auto, AutoMode::Quality, AutoMode::Performance] {
            for (min, max) in [(0, 0), (720, 720), (600, 900), (500, 1000), (0, 2160)] {
                let g = GraphicsConfig { auto_min: min, auto_max: max, ..config(mode) };
                let steps = ladder(&g, &device("1920x1080"), &Capabilities::default());
                assert!(steps.windows(2).all(|w| w[0].cost() < w[1].cost()), "{mode:?} {min} {max}: {steps:?}");
                let (low, high) = limits(&g, &device("1920x1080"));
                assert!(steps.iter().all(|r| (low..=high).contains(&r.height)));
            }
        }
    }

    #[test]
    fn a_profile_belongs_to_one_machine_driver_and_version() {
        let mine = device("1920x1080");
        let mut e = Evaluation::new(&config(AutoMode::Auto), &mine, &Capabilities::default());
        let (rung, reached) = play(&mut e, 0.5, 0.0, false);
        let mut p = Profile::default();
        assert_eq!(p.stale(&mine), None);
        p.finish(&e, rung, reached, &mine);
        assert_eq!(p.choice(AutoMode::Auto).unwrap().rung, rung);
        assert_eq!(p.stale(&mine), None);
        assert_eq!(p.stale(&Device { driver: "2".into(), ..mine.clone() }), Some(Stale::Driver));
        assert_eq!(p.stale(&Device { gpu: "h".into(), ..mine.clone() }), Some(Stale::Hardware));
        // Two sessions in a row far from what was measured.
        let bad = Report { seconds: 600.0, frames: 36000, late: 4000, bottleneck: "gpu".into(), ..Report::default() };
        p.session(AutoMode::Auto, &bad);
        assert_eq!(p.stale(&mine), None);
        p.session(AutoMode::Auto, &bad);
        assert_eq!(p.stale(&mine), Some(Stale::Sessions));
        p.session(AutoMode::Auto, &Report { late: 10, bottleneck: "none".into(), ..bad });
        assert_eq!(p.stale(&mine), None);
    }

    /// The runtime writes every field read here, under the same name.
    #[test]
    fn the_report_has_the_names_the_runtime_writes() {
        let c = include_str!("../../runtime/common/auto_graphics/auto_graphics.c");
        let serde_json::Value::Object(fields) = serde_json::to_value(Report::default()).unwrap() else { panic!() };
        for name in fields.keys() {
            assert!(c.contains(&format!("\\\"{name}\\\":")), "{name}");
        }
        let module = c.to_string() + include_str!("../../runtime/common/auto_graphics/auto_bench.c");
        let g = GraphicsConfig { auto_height: 720, ..config(AutoMode::Auto) };
        for (key, _) in play_variables(&g, &device("1920x1080"), &AppPaths::new("/x".into())) {
            assert!(module.contains(&format!("\"{key}\"")), "{key}");
        }
        assert!(BENCH.contains("\nclock ") && BENCH.lines().count() > 100);
    }

    /// A machine measured in one mode.
    fn measured(mode: AutoMode, height: u32) -> Profile {
        let rung = Rung { height, msaa: 1, aniso: 16 };
        let report = Report { complete: true, frames: 3600, late: 3, gpu_ms: 11.0, height, ..Report::default() };
        Profile {
            choices: vec![Choice { mode, rung, reached: true, report: report.clone() }],
            history: vec![Event { date: String::new(), what: "evaluation".into(), rung, report }],
            ..Profile::default()
        }
    }

    #[test]
    fn manual_keeps_the_measured_picture_and_only_what_the_player_changes_is_different() {
        let profile = measured(AutoMode::Auto, 660);
        let mut g = config(AutoMode::Auto);
        apply(&mut g, &profile);
        assert_eq!((g.auto_height, g.anisotropic_filter), (660, 16));
        let paths = AppPaths::new(std::env::temp_dir());
        set_mode(&mut g, AutoMode::Manual, &profile);
        assert_eq!((g.manual_height, g.anisotropic_filter), (660, 16));
        g.fps_limit = 30;
        assert_eq!(play_variables(&g, &device("1920x1080"), &paths), [("PS3RECOMP_AUTO_RES_START".to_string(), "660".to_string())]);
        set_mode(&mut g, AutoMode::Auto, &profile);
        assert_eq!((g.auto_height, g.manual_height, g.fps_limit), (660, 0, 30));
    }

    #[test]
    fn another_option_does_not_touch_what_was_measured() {
        let profile = measured(AutoMode::Auto, 660);
        let mut g = config(AutoMode::Auto);
        apply(&mut g, &profile);
        let before = g.clone();
        g.anti_aliasing = AntiAliasingSetting::Msaa4x;
        g.fps_limit = 0;
        g.height = 1080;
        assert_eq!(release_changed(&before, &mut g), [Param::AntiAliasing]);
        assert_eq!((g.auto_height, g.anisotropic_filter), (660, 16));
        assert!(controls(&g, Param::Resolution));
    }

    #[test]
    fn a_mode_not_measured_yet_starts_from_the_runs_there_are() {
        let profile = measured(AutoMode::Auto, 660);
        let mut g = config(AutoMode::Auto);
        for mode in [AutoMode::Quality, AutoMode::Performance] {
            set_mode(&mut g, mode, &profile);
            assert_eq!((g.auto_height, g.anisotropic_filter), (660, 16), "{mode:?}");
        }
        set_mode(&mut g, AutoMode::Quality, &Profile::default());
        assert_eq!(g.auto_height, 0);
    }

    #[test]
    fn the_scene_by_hand_leaves_the_rest_automatic() {
        let profile = measured(AutoMode::Auto, 660);
        let mut g = config(AutoMode::Auto);
        apply(&mut g, &profile);
        set_height(&mut g, 900);
        assert_eq!((g.auto_released.as_slice(), g.auto_height, g.manual_height), ([Param::Resolution].as_slice(), 0, 900));
        assert!(controls(&g, Param::Anisotropy));
        take_back(&mut g, &profile);
        assert_eq!((g.auto_height, g.manual_height), (660, 0));
    }
}
