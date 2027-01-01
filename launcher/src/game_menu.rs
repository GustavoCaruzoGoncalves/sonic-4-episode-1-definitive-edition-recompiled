//! "Recomp Options", the screen inside the game's own menus: what it offers.
//!
//! The game knows no option of the launcher. Each time it starts it gets a description written
//! here: every option with its values, what each value is in the settings files and variables,
//! and a picture of every text in the lettering of the game's textures. So an option means the
//! same on both sides, and what is chosen in the game is what the launcher shows next.
//! The values are not written down again: each is a change to [`LauncherConfig`], and what it
//! touches is found by comparing the saved file before and after.
//! Read by `runtime/common/settings_menu`; the format is in docs/RECOMP_OPTIONS.md.

#[cfg(not(switch))]
use crate::auto_graphics::{self as auto, AutoMode, Param, Profile};
use crate::config::*;
use crate::gameplay::{DropDash, Physics, RunStyle, SuperMusic};
use crate::glyphs::{self, Look};
use crate::graphics_options::{self, Capabilities, Opt, MAX_WORKERS};
use crate::hardware::HardwareReport;
use crate::i18n::{self, t};
#[cfg(not(switch))]
use crate::i18n::tf;
use crate::logging::{AppLogger, LogCategory};
use crate::paths::AppPaths;
use crate::perf_overlay::{self as overlay, Settings as Overlay};
use crate::platform::{HANDHELD, IS_SWITCH};
use crate::runtime::RuntimeController;
use sonic4_l10n::raster::Image;
use sonic4_l10n::{style, text};
use std::collections::BTreeMap;
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::{fs, io};

/// Names the description for the runtime.
pub const KEY: &str = "SONIC4_MENU_FILE";
/// Pixels of a picture per unit of the game's 960×720 canvas, and its height (menu_model.h).
const SCALE: f32 = 1.5;
const HEIGHT: usize = 56;
const MAX_WIDTH: usize = 8192;
/// Letters of a help text; it runs along a band, so what is longer nobody waits for.
const HELP: usize = 230;

/// What the options depend on besides the settings.
pub struct Facts<'a> {
    pub caps: &'a Capabilities,
    /// Cards to choose from.
    pub gpus: Vec<String>,
    /// What was measured on this machine, and the limits that follow from its screen.
    #[cfg(not(switch))]
    pub profile: &'a Profile,
    #[cfg(not(switch))]
    pub limits: (u32, u32),
    /// Settings of the controllers.
    #[cfg(not(switch))]
    pub pads: Vec<crate::ui::controls::InGame>,
}

// Order of the `S` lines.
const CONFIG: usize = 0;
const OVERLAY: usize = 1;
const GLYPHS: usize = 2;
const GAME: usize = 3;
const LIVE: usize = 4;
#[cfg(not(switch))]
const PADS: usize = 5;
const SEP: char = '\u{1f}';

type Sets = BTreeMap<(String, String), String>;

#[derive(Default, Clone)]
struct Value {
    label: String,
    help: String,
    sets: Vec<String>,
    env: Vec<String>,
}

struct Choice {
    id: String,
    live: bool,
    kind: &'static str,
    group: &'static str,
    now: Option<usize>,
    standard: Option<usize>,
    label: String,
    help: String,
    values: Vec<Value>,
}

struct Category {
    id: &'static str,
    title: String,
    help: String,
    options: Vec<Choice>,
}

/// The settings as the file has them: ("table", "key") to a value as TOML writes it.
fn flat(config: &LauncherConfig) -> Sets {
    fn walk(at: &str, table: &toml::Table, out: &mut Sets) {
        for (key, value) in table {
            match value {
                toml::Value::Table(inner) => {
                    walk(&if at.is_empty() { key.clone() } else { format!("{at}.{key}") }, inner, out)
                }
                v => {
                    out.insert((at.to_string(), key.clone()), v.to_string());
                }
            }
        }
    }
    let mut out = Sets::new();
    if let Ok(table) = toml::Table::try_from(config) {
        walk("", &table, &mut out);
    }
    out
}

/// A name without its explanation in brackets, and without the colon of the launcher's forms.
fn short(text: &str) -> String {
    let cut = text.split(" (").next().and_then(|t| t.split('（').next()).filter(|t| !t.trim().is_empty()).unwrap_or(text);
    cut.trim().trim_end_matches([':', '：', ' ']).to_string()
}

/// Whole sentences, as many as fit in the band.
fn brief(text: &str) -> String {
    let text = text.replace(['\n', '\t', SEP], " ");
    if text.chars().count() <= HELP {
        return text.trim().to_string();
    }
    let (mut end, mut wide) = (None, 0);
    let mut chars = text.char_indices().peekable();
    while let Some((at, c)) = chars.next() {
        wide += 1;
        let ends = "。！？".contains(c) || (".!?".contains(c) && chars.peek().is_none_or(|n| n.1 == ' '));
        if ends && (wide <= HELP || end.is_none()) {
            end = Some(at + c.len_utf8());
        }
    }
    text[..end.unwrap_or(text.len())].trim().to_string()
}

struct Builder<'a> {
    config: &'a LauncherConfig,
    usual: Sets,
    now: Sets,
    facts: &'a Facts<'a>,
    /// Graphics options in the live file: the runtime looks at it again.
    live_file: bool,
    out: Vec<Category>,
}

/// A value of an option of `launcher_config.toml`: its name, its own help and what it does.
type Change<'c> = (String, String, Box<dyn Fn(&mut LauncherConfig) + 'c>);

fn change<'c>(label: impl Into<String>, f: impl Fn(&mut LauncherConfig) + 'c) -> Change<'c> {
    (short(&label.into()), String::new(), Box::new(f))
}

fn graphics<'c>(label: impl Into<String>, f: impl Fn(&mut GraphicsConfig) + 'c) -> Change<'c> {
    change(label, move |c| f(&mut c.global_graphics))
}

fn off_on<'c>(f: impl Fn(&mut LauncherConfig, bool) + Copy + 'c) -> Vec<Change<'c>> {
    [("perf_overlay.off", false), ("perf_overlay.on", true)].map(|(k, on)| change(t(k), move |c| f(c, on))).into()
}

impl Builder<'_> {
    fn category(&mut self, id: &'static str, title: String) {
        self.out.push(Category { id, title, help: t(&format!("recomp.about_{id}")), options: Vec::new() });
    }

    fn add(&mut self, choice: Choice) {
        self.out.last_mut().unwrap().options.push(choice);
    }

    /// An option of `launcher_config.toml`. `own` names the keys that say which value is set, when
    /// a value also moves others. `env`: the variables of a value, for what a running game takes.
    fn option(
        &mut self, id: &str, live: bool, kind: &'static str, group: &'static str, label: String, help: String,
        own: &[&str], values: Vec<Change>, env: impl Fn(&LauncherConfig) -> Vec<String>,
    ) {
        let results: Vec<(Sets, LauncherConfig)> = values
            .iter()
            .map(|(_, _, f)| {
                let mut c = self.config.clone();
                f(&mut c);
                c.global_graphics.clamp();
                c.achievements.clamp();
                (flat(&c), c)
            })
            .collect();
        // What any value touches is written with every value.
        let mut keys: Vec<(String, String)> = self
            .now
            .keys()
            .chain(results.iter().flat_map(|(s, _)| s.keys()))
            .filter(|k| results.iter().any(|(s, _)| s.get(*k) != self.now.get(*k)))
            .cloned()
            .collect();
        keys.sort();
        keys.dedup();
        let is_own = |k: &(String, String)| own.is_empty() || own.contains(&k.1.as_str());
        let matches = |s: &Sets, with: &Sets| keys.iter().filter(|k| is_own(k)).all(|k| s.get(k) == with.get(k));
        let place = |with: &Sets| results.iter().position(|(s, _)| matches(s, with));
        let is_graphics = group == "graphics";
        let live_before = if is_graphics { self.live_lines(&self.config.global_graphics) } else { Vec::new() };
        let lives: Vec<Vec<(String, String)>> = results.iter().map(|(_, c)| self.live_lines(&c.global_graphics)).collect();
        let (now, standard) = (place(&self.now), place(&self.usual));
        let mut list = Vec::new();
        for (i, ((sets, config), (label, help, _))) in results.iter().zip(&values).enumerate() {
            let mut lines = Vec::new();
            for key in &keys {
                let kept = id == "auto_mode" && !is_own(key) && !["auto_height", "manual_height", "auto_released"].contains(&key.1.as_str()) && !self.measured(config);
                if let Some(v) = sets.get(key).filter(|_| !kept) {
                    lines.push(format!("{}{CONFIG}:{}:{}={v}", if is_own(key) { "" } else { "!" }, key.0, key.1));
                }
            }
            if is_graphics {
                if id != "preset" {
                    lines.push(format!("!{CONFIG}:global_graphics:preset=\"Custom\""));
                }
                // What the player sets by hand leaves the automatic control; the standard value goes back.
                let op = if standard == Some(i) { '-' } else { '+' };
                for param in self.released_by(id) {
                    lines.push(format!("!{CONFIG}:global_graphics:auto_released{op}={param}"));
                }
                // Also with a preset, which moves options of both kinds.
                if self.live_file {
                    for (at, (key, value)) in lives[i].iter().enumerate() {
                        if lives.iter().any(|l| l[at] != live_before[at]) {
                            lines.push(format!("!{LIVE}::{key}={value}"));
                        }
                    }
                }
            }
            list.push(Value { label: label.clone(), help: brief(help), sets: lines, env: if live { env(config) } else { Vec::new() } });
        }
        self.add(Choice {
            id: id.to_string(), live, kind, group, now, standard, label: short(&label), help: brief(&help), values: list,
        });
    }

    /// The options of automatic graphics that an option of this screen takes from it.
    #[cfg(not(switch))]
    fn released_by(&self, id: &str) -> Vec<String> {
        let all: &[Param] = match id {
            "aa" => &[Param::AntiAliasing],
            "aniso" => &[Param::Anisotropy],
            "scene_res" if HANDHELD => &[Param::Resolution],
            "preset" if HANDHELD => &[Param::Resolution, Param::Anisotropy],
            "preset" => &[Param::Anisotropy],
            _ => &[],
        };
        all.iter().filter(|p| auto::controls(&self.config.global_graphics, **p)).map(|p| format!("{p:?}")).collect()
    }

    #[cfg(switch)]
    fn released_by(&self, _: &str) -> Vec<String> {
        Vec::new()
    }

    /// Whether choosing this automatic mode brings values of its own.
    #[cfg(not(switch))]
    fn measured(&self, c: &LauncherConfig) -> bool {
        self.facts.profile.rung(c.global_graphics.auto_mode).is_some()
    }

    #[cfg(switch)]
    fn measured(&self, _: &LauncherConfig) -> bool {
        false
    }

    fn live_lines(&self, g: &GraphicsConfig) -> Vec<(String, String)> {
        graphics_options::live_variables(g).map(|(k, v)| (k.to_string(), v)).collect()
    }

    /// A graphics option, unless this device or renderer has nothing to change there.
    fn gfx(&mut self, opt: Opt, help: String, values: Vec<Change>) {
        // These two only wait for another option of the same screen.
        let mut g = self.config.global_graphics.clone();
        g.aspect_ratio = AspectRatioSetting::Auto;
        g.shader_mode = Rpcs3ShaderMode::AsyncMultiThreaded;
        if opt.unavailable(&g).is_some() || values.len() < 2 {
            return;
        }
        let toggle = values.len() == 2 && values[0].0 == t("perf_overlay.off");
        self.option(
            opt.key(), opt.applies_live(&g), if toggle { "toggle" } else { "list" }, "graphics", opt.label(), help, &[],
            values, |_| Vec::new(),
        );
    }

    fn gfx_switch(&mut self, opt: Opt, help: &str, f: fn(&mut GraphicsConfig) -> &mut bool) {
        self.gfx(opt, t(help), off_on(move |c, on| *f(&mut c.global_graphics) = on));
    }

    /// An option of one of the two small files the running game looks at again by itself.
    fn conf(
        &mut self, store: usize, id: &str, kind: &'static str, label: String, help: String, usual: usize, now: usize,
        values: Vec<(String, Vec<String>)>,
    ) {
        let values = values
            .into_iter()
            .map(|(label, sets)| Value {
                label: short(&label),
                sets: sets.into_iter().map(|s| format!("{store}::{s}")).collect(),
                ..Value::default()
            })
            .collect::<Vec<_>>();
        let inside = |i: usize| (i < values.len()).then_some(i);
        self.add(Choice {
            id: id.to_string(), live: true, kind, group: "file", now: inside(now), standard: inside(usual),
            label: short(&label), help: brief(&help), values,
        });
    }
}

fn picture(b: &mut Builder) {
    b.category("picture", t("recomp.picture"));
    let g = b.config.global_graphics.clone();
    let caps = b.facts.caps;
    let presets = [GraphicsPreset::Performance, GraphicsPreset::Balanced, GraphicsPreset::Quality, GraphicsPreset::Ultra];
    let presets = presets.map(|p| graphics(p.label_pt(), move |g| g.apply_preset(p)));
    b.option("preset", false, "list", "graphics", t("graphics.preset"), t("recomp.h_preset"), &["preset"], presets.into(), |_| vec![]);

    #[cfg(not(any(target_os = "android", switch)))]
    b.gfx(Opt::Renderer, t("recomp.h_renderer"), [GraphicsBackendChoice::Vulkan, GraphicsBackendChoice::OpenGL]
        .map(|r| graphics(r.label(), move |g| g.backend = r)).into());
    if b.facts.gpus.len() > 1 || !g.vulkan_device_override.is_empty() {
        let mut names = vec![String::new()];
        names.extend(b.facts.gpus.iter().cloned());
        if !names.contains(&g.vulkan_device_override) {
            names.push(g.vulkan_device_override.clone());
        }
        let label = |n: &String| if n.is_empty() { t("graphics.vk_gpu_auto") } else { n.clone() };
        let list = names.iter().map(|n| graphics(label(n), move |g| g.vulkan_device_override = n.clone())).collect();
        b.gfx(Opt::Gpu, t("graphics.vk_gpu_hint"), list);
    }
    b.gfx(Opt::DisplayMode, t("recomp.h_display"), [DisplayMode::Windowed, DisplayMode::BorderlessFullscreen]
        .map(|m| graphics(m.label_pt(), move |g| g.display_mode = m)).into());
    if HANDHELD {
        let mut heights = vec![360u32, 480, 540, 600, 720, 810, 900, 1080];
        if !g.follows_dock() && !heights.contains(&g.height) {
            heights.push(g.height);
            heights.sort_unstable();
        }
        let mut list: Vec<Change> = heights.into_iter().map(|h| graphics(format!("{h}p"), move |g| g.height = h)).collect();
        if IS_SWITCH {
            list.insert(0, graphics(t("glyphs.auto"), |g| g.height = 0));
        }
        b.gfx(Opt::TargetResolution, t("graphics.target_res_android_hint"), list);
        let scenes = [SceneResolution::Auto, SceneResolution::Native, SceneResolution::P720];
        b.gfx(Opt::SceneResolution, t("graphics.scene_res_hint"), scenes.map(|s| graphics(s.label(), move |g| {
            g.scene_resolution = s;
            #[cfg(not(switch))]
            {
                g.manual_height = 0;
            }
        })).into());
    } else {
        let mut sizes = vec![(1280u32, 720u32), (1600, 900), (1920, 1080), (2560, 1440), (3440, 1440), (3840, 2160)];
        if !sizes.contains(&(g.width, g.height)) {
            sizes.push((g.width, g.height));
            sizes.sort_unstable();
        }
        let list = sizes.into_iter().map(|(w, h)| graphics(format!("{w} × {h}"), move |g| (g.width, g.height) = (w, h))).collect();
        b.gfx(Opt::TargetResolution, t("graphics.target_res_hint"), list);
    }
    b.gfx(Opt::Ps3Resolution, t("graphics.ps3_res_hint"), [Ps3VideoResolution::Auto, Ps3VideoResolution::P720, Ps3VideoResolution::P1080]
        .map(|r| graphics(r.label_pt(), move |g| g.ps3_video_res = r)).into());
    let aspects = [AspectRatioSetting::Auto, AspectRatioSetting::Ratio16x9, AspectRatioSetting::Ratio4x3, AspectRatioSetting::Stretch];
    b.gfx(Opt::AspectRatio, t("graphics.aspect_hint"), aspects.map(|a| graphics(a.label_pt(), move |g| g.aspect_ratio = a)).into());
    b.gfx_switch(Opt::Ultrawide, "graphics.ultrawide_hint", |g| &mut g.ultrawide);

    b.category("quality", t("recomp.quality"));
    let mut aa = vec![AntiAliasingSetting::Disabled, AntiAliasingSetting::Auto];
    aa.extend([AntiAliasingSetting::Msaa2x, AntiAliasingSetting::Msaa4x, AntiAliasingSetting::Msaa8x].into_iter()
        .filter(|a| caps.msaa(*a) || *a == g.anti_aliasing));
    b.gfx(Opt::AntiAliasing, t("graphics.aa_hint"), aa.into_iter().map(|a| graphics(a.label_pt(), move |g| g.anti_aliasing = a)).collect());
    let aniso = [0u32, 2, 4, 8, 16].into_iter().filter(|v| caps.aniso(*v) || *v == g.anisotropic_filter);
    let name = |v: u32| if v == 0 { t("aniso.auto") } else { format!("{v}×") };
    b.gfx(Opt::Anisotropy, t("graphics.aniso_hint"), aniso.map(|v| graphics(name(v), move |g| g.anisotropic_filter = v)).collect());
    let quality = [Rpcs3ShaderQuality::Low, Rpcs3ShaderQuality::Auto, Rpcs3ShaderQuality::High, Rpcs3ShaderQuality::Ultra]
        .into_iter().filter(|q| caps.quality(*q) || *q == g.shader_quality);
    b.gfx(Opt::ShaderQuality, t("recomp.h_quality"), quality.map(|q| graphics(q.label_pt(), move |g| g.shader_quality = q)).collect());
    b.gfx(Opt::OutputFilter, t("graphics.filter_hint"), [OutputScalingFilter::Bilinear, OutputScalingFilter::Nearest]
        .map(|f| graphics(f.label_pt(), move |g| g.output_filter = f)).into());
}

#[cfg(not(switch))]
fn automatic(b: &mut Builder, g: &GraphicsConfig) {
    let profile = b.facts.profile;
    let modes = AutoMode::ALL.map(|m| {
        let about = match m {
            AutoMode::Manual => "auto.manual_hint",
            AutoMode::Auto => "auto.intro",
            AutoMode::Quality => "auto.intro_quality",
            AutoMode::Performance => "auto.intro_performance",
        };
        let f = move |c: &mut LauncherConfig| {
            auto::set_mode(&mut c.global_graphics, m, profile);
        };
        let c: Change = (t(m.key()), t(about), Box::new(f));
        c
    });
    b.option("auto_mode", false, "list", "graphics", t("auto.title"), t("auto.intro"), &["auto_mode"], modes.into(), |_| vec![]);
    if g.auto_mode == AutoMode::Manual || !auto::controls(g, Param::Resolution) {
        return;
    }
    b.option("auto_dynamic", false, "toggle", "graphics", t("auto.dynamic"), t("auto.dynamic_hint"), &[],
        off_on(|c, on| c.global_graphics.auto_dynamic = on), |_| vec![]);
    let (low, high) = b.facts.limits;
    let top = if HANDHELD { 1080 } else { 2160 };
    let sizes = [480u32, 540, 600, 720, 900, 1080, 1440, 2160];
    let name = |h: u32, now: u32| if h == 0 { tf("auto.limit_auto", &[("h", &now.to_string())]) } else { format!("{h}p") };
    let most = if g.auto_max > 0 { g.auto_max } else { high };
    let min = std::iter::once(0).chain(sizes.into_iter().filter(|h| *h <= most));
    let max = std::iter::once(0).chain(sizes.into_iter().filter(|h| *h >= g.auto_min && *h <= top));
    // Named with its number, which says what "automatic" is here.
    let min = min.map(|h| (name(h, low), String::new(), Box::new(move |c: &mut LauncherConfig| c.global_graphics.auto_min = h) as _));
    let max = max.map(|h| (name(h, high), String::new(), Box::new(move |c: &mut LauncherConfig| c.global_graphics.auto_max = h) as _));
    b.option("auto_min", false, "list", "graphics", t("auto.min"), t("auto.dynamic_hint"), &[], min.collect(), |_| vec![]);
    b.option("auto_max", false, "list", "graphics", t("auto.max"), t("auto.dynamic_hint"), &[], max.collect(), |_| vec![]);
}

fn performance(b: &mut Builder) {
    b.category("performance", t("perf_overlay.group_performance"));
    let g = b.config.global_graphics.clone();
    let caps = b.facts.caps;
    #[cfg(not(switch))]
    if !graphics_options::uses_opengl(&g) {
        automatic(b, &g);
    }
    let opengl = graphics_options::uses_opengl(&g);
    let modes = [PresentModeSetting::Immediate, PresentModeSetting::Mailbox, PresentModeSetting::Fifo].into_iter()
        .filter(|m| *m == g.present_mode || if opengl { *m != PresentModeSetting::Mailbox } else { caps.present(*m) });
    b.gfx(Opt::PresentMode, t("graphics.present_hint"), modes.map(|m| graphics(m.label_pt(), move |g| g.present_mode = m)).collect());
    let mut rates = vec![30u32];
    rates.extend(FPS_PRESETS);
    if g.fps_limit != 0 && !rates.contains(&g.fps_limit) {
        rates.push(g.fps_limit);
        rates.sort_unstable();
    }
    rates.push(0);
    let name = |f: u32| if f == 0 { t("graphics.fps_unlimited") } else { format!("{f} FPS") };
    let list = rates.into_iter().map(|f| {
        graphics(name(f), move |g| (g.fps_limit, g.fps_custom) = (f, f != 0 && !FPS_PRESETS.contains(&f)))
    });
    b.gfx(Opt::FpsLimit, t("graphics.fps_limit_hint"), list.collect());
    b.gfx_switch(Opt::RsxMt, "recomp.h_rsx_mt", |g| &mut g.multithreaded_rsx);
    b.gfx(Opt::ShaderMode, t("graphics.shader_mode_hint"), [Rpcs3ShaderMode::AsyncMultiThreaded, Rpcs3ShaderMode::Sync]
        .map(|m| graphics(m.label_pt(), move |g| g.shader_mode = m)).into());
    let name = |n: u32| if n == 0 { t("glyphs.auto") } else { n.to_string() };
    b.gfx(Opt::ShaderWorkers, t("graphics.shader_workers_hint"),
        (0..=MAX_WORKERS).map(|n| graphics(name(n), move |g| g.shader_workers = n)).collect());
    b.gfx_switch(Opt::PipelineCache, "recomp.h_faster", |g| &mut g.pipeline_cache_enabled);
}

fn overlay_options(b: &mut Builder, s: &Overlay) {
    b.category("overlay", t("perf_overlay.title"));
    let usual = Overlay::default();
    let flag = |b: &mut Builder, id: &str, key: &str, name: &str, help: &str, usual: i32, now: i32| {
        let values = [("perf_overlay.off", 0), ("perf_overlay.on", 1)].map(|(k, v)| (t(k), vec![format!("{key}={v}")]));
        b.conf(OVERLAY, id, "toggle", t(name), t(help), usual as usize, now as usize, values.into());
    };
    flag(b, "overlay", "enabled", "perf_overlay.enable", "perf_overlay.enable_hint", usual.enabled, s.enabled);
    let one = |key: &str, names: &[(&str, &str)]| names.iter().map(|(v, k)| (t(k), vec![format!("{key}={v}")])).collect::<Vec<_>>();
    b.conf(OVERLAY, "overlay_layout", "list", t("perf_overlay.layout"), t("perf_overlay.subtitle"), usual.layout as usize, s.layout as usize,
        one("layout", &[("compact", "perf_overlay.compact"), ("expanded", "perf_overlay.expanded")]));
    b.conf(OVERLAY, "overlay_position", "list", t("perf_overlay.position"), t("perf_overlay.subtitle"), usual.corner as usize, s.corner as usize,
        one("position", &[("top-left", "perf_overlay.top_left"), ("top-right", "perf_overlay.top_right"),
            ("bottom-left", "perf_overlay.bottom_left"), ("bottom-right", "perf_overlay.bottom_right")]));
    let steps = |key: &str, all: &[u32], now: f32, usual: f32| {
        let now = (now * 100.0).round() as u32;
        let mut all = all.to_vec();
        if !all.contains(&now) {
            all.push(now);
            all.sort_unstable();
        }
        let at = |v: u32| all.iter().position(|x| *x == v).unwrap_or(usize::MAX);
        let list = all.iter().map(|v| (format!("{v}%"), vec![format!("{key}={:.2}", *v as f32 / 100.0)])).collect::<Vec<_>>();
        (at((usual * 100.0).round() as u32), at(now), list)
    };
    let (a, n, list) = steps("scale", &[50, 75, 100, 125, 150, 175, 200], s.scale, usual.scale);
    b.conf(OVERLAY, "overlay_scale", "list", t("perf_overlay.scale"), t("perf_overlay.scale_hint"), a, n, list);
    let (a, n, list) = steps("opacity", &[0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100], s.opacity, usual.opacity);
    b.conf(OVERLAY, "overlay_opacity", "level", t("perf_overlay.opacity"), t("perf_overlay.subtitle"), a, n, list);
    let colors = overlay::THEMES.map(|(key, c)| {
        let names = ["text", "background", "fps", "cpu", "gpu", "memory"];
        (t(key), names.iter().zip(c).map(|(n, c)| format!("color_{n}={c:06X}")).collect())
    });
    b.conf(OVERLAY, "overlay_colors", "list", t("perf_overlay.colors"), t("perf_overlay.subtitle"),
        usual.theme().unwrap_or(usize::MAX), s.theme().unwrap_or(usize::MAX), colors.into());
    for (i, metric) in overlay::METRICS.iter().enumerate() {
        let label = match *metric {
            "cpu" | "gpu" | "ram" | "vram" => metric.to_uppercase(),
            m => t(&format!("perf_overlay.m_{m}")),
        };
        let on = |s: &Overlay| (s.metrics >> i & 1) as usize;
        let values = [("perf_overlay.off", '-'), ("perf_overlay.on", '+')].map(|(k, op)| (t(k), vec![format!("metrics{op}={metric}")]));
        b.conf(OVERLAY, &format!("overlay_{metric}"), "toggle", label, t("recomp.h_metric"), on(&usual), on(s), values.into());
    }
    flag(b, "overlay_na", "show_unavailable", "perf_overlay.show_unavailable", "perf_overlay.show_unavailable_hint",
        usual.show_unavailable, s.show_unavailable);
    if HANDHELD {
        flag(b, "overlay_gesture", "gesture", "perf_overlay.gesture", "perf_overlay.gesture_hint", usual.gesture, s.gesture);
    } else {
        let mut keys: Vec<String> = ["Shift+F3", "F2", "F3", "F6", "F8", "F9", "F10", "F12"].map(String::from).into();
        let text = |s: &Overlay| s.hotkey_text().unwrap_or_else(|| "none".into());
        let now = text(s);
        if now != "none" && !keys.contains(&now) {
            keys.push(now.clone());
        }
        keys.push("none".into());
        let at = |k: &str| keys.iter().position(|x| x == k).unwrap_or(usize::MAX);
        let name = |k: &String| if k == "none" { t("perf_overlay.hotkey_none") } else { k.clone() };
        let list = keys.iter().map(|k| (name(k), vec![format!("hotkey={k}")])).collect();
        b.conf(OVERLAY, "overlay_key", "list", t("perf_overlay.hotkey"), t("recomp.h_hotkey"), at(&text(&usual)), at(&now), list);
    }
    #[cfg(all(target_os = "linux", not(switch)))]
    b.option("mangohud", false, "toggle", "none", t("graphics.mangohud"), t("graphics.mangohud_toggle"), &[],
        off_on(|c, on| c.linux_overlay.mangohud = on), |_| vec![]);
}

fn audio(b: &mut Builder) {
    b.category("audio", t("audio.section"));
    // The game keeps these in its save file; its own Settings screen shows the same two.
    for (id, name) in [("music", "recomp.music"), ("effects", "recomp.effects")] {
        let values = (0..=10).map(|v| Value { label: v.to_string(), sets: vec![format!("{GAME}::{id}={v}")], ..Value::default() });
        b.add(Choice {
            id: id.into(), live: true, kind: "level", group: "game", now: None, standard: Some(10), label: t(name),
            help: t("recomp.h_volume"), values: values.collect(),
        });
    }
    b.option("mute", true, "toggle", "none", t("audio.mute"), t("recomp.h_mute"), &[], off_on(|c, on| c.global_audio.muted = on), |c| {
        // An output that is off stays silent.
        let quiet = c.global_audio.muted || !c.global_audio.enabled;
        vec![if quiet { "PS3_MUTE=1".into() } else { "-PS3_MUTE".into() }]
    });
    b.option("audio", false, "toggle", "none", t("audio.enable"), t("recomp.h_audio"), &[], off_on(|c, on| c.global_audio.enabled = on), |_| vec![]);
    let mut sizes = vec![0u32, 20, 30, 40, 50, 60, 80, 100, 120];
    let now = b.config.global_audio.buffer_ms;
    if !sizes.contains(&now) {
        sizes.push(now);
        sizes.sort_unstable();
    }
    let name = |ms: u32| if ms == 0 { t("glyphs.auto") } else { format!("{ms} ms") };
    b.option("buffer", false, "list", "none", t("audio.buffer"), t("recomp.h_buffer"), &[],
        sizes.into_iter().map(|ms| change(name(ms), move |c| c.global_audio.buffer_ms = ms)).collect(), |_| vec![]);
    if !IS_SWITCH {
        b.option("downmix", false, "toggle", "none", t("audio.downmix"), t("recomp.h_downmix"), &[],
            off_on(|c, on| c.global_audio.downmixer_enabled = on), |_| vec![]);
    }
}

fn controls(b: &mut Builder, look: Look) {
    b.category("controls", t("recomp.controls"));
    let buttons = [EnterButton::Cross, EnterButton::Circle].map(|e| {
        // On the Switch the brackets hold the button of the original, which the texts of the game name.
        let label = if IS_SWITCH { e.label_pt() } else { short(&e.label_pt()) };
        let c: Change = (label, String::new(), Box::new(move |c: &mut LauncherConfig| c.global_input.enter_button = e));
        c
    });
    b.option("confirm", false, "list", "none", t("audio.enter"), t("recomp.h_confirm"), &[], buttons.into(), |_| vec![]);
    let styles = (0..glyphs::STYLES).map(|s| (crate::ui::button_look::style_name(s), vec![format!("style={}", glyphs::style_key(s))]));
    b.conf(GLYPHS, "button_style", "list", t("glyphs.style"), t("glyphs.style_hint"), 0, look.style as usize, styles.collect());
    if HANDHELD {
        let looks = (0..glyphs::TOUCH_LOOKS).map(|s| (crate::ui::button_look::touch_name(s), vec![format!("touch={}", glyphs::touch_key(s))]));
        b.conf(GLYPHS, "touch_style", "list", t("glyphs.touch"), t("glyphs.touch_hint"), 0, look.touch as usize, looks.collect());
    }
    b.option("keyboard", true, "toggle", "none", t("audio.keyboard"), t("recomp.h_keyboard"), &[],
        off_on(|c, on| c.global_input.keyboard_enabled = on),
        |c| vec![if c.global_input.keyboard_enabled { "-PAD_NO_KEYBOARD".into() } else { "PAD_NO_KEYBOARD=1".into() }]);
    // Only here is there a choice: elsewhere the controller is the only one with sensors.
    if cfg!(any(target_os = "android", test)) {
        b.option("motion_source", true, "list", "none", t("motion.source"), t("motion.source_hint"), &[],
            MotionSource::ALL.map(|m| change(m.label(), move |c| c.global_input.motion_source = m)).into(),
            |c| vec![format!("SONIC4_MOTION_SOURCE={}", c.global_input.motion_source.env_value())]);
    }
    #[cfg(not(switch))]
    for p in &b.facts.pads {
        let values = p.values.iter().map(|(name, set)| (name.clone(), vec![set.clone()])).collect();
        b.conf(PADS, p.id, if p.toggle { "toggle" } else { "list" }, p.label.clone(), t("recomp.h_pads"), p.usual, p.now.unwrap_or(usize::MAX), values);
    }
}

fn game(b: &mut Builder) {
    b.category("game", t("recomp.game"));
    let env = |c: &LauncherConfig| {
        let on = c.global_input.gameplay.variables();
        ["SONIC4_DROP_DASH", "SONIC4_PEEL_OUT", "SONIC4_RUN_STYLE", "SONIC4_SUPER_MUSIC", "SONIC4_PHYSICS"]
            .map(|k| on.iter().find(|v| v.0 == k).map_or(format!("-{k}"), |v| format!("{k}={}", v.1)))
    };
    // Only the variable of the option itself: the others may have changed in the game since.
    let only = move |at: usize| move |c: &LauncherConfig| vec![env(c)[at].clone()];
    let drops = [
        (DropDash::Off, "perf_overlay.off", "gameplay.mode_original_d"),
        (DropDash::OnSquare, "recomp.drop_square", "gameplay.drop_square_how"),
        (DropDash::OnCross, "recomp.drop_cross", "gameplay.drop_cross_how"),
    ]
    .map(|(d, name, how)| {
        let c: Change = (t(name), t(how), Box::new(move |c: &mut LauncherConfig| c.global_input.gameplay.drop_dash = d));
        c
    });
    b.option("drop_dash", true, "list", "abilities", "Drop Dash".into(), t(crate::gameplay::BUTTONS_TEXT), &[], drops.into(), only(0));
    b.option("peel_out", true, "toggle", "abilities", "Peel Out".into(), t("gameplay.peel_out_how"), &[],
        off_on(|c, on| c.global_input.gameplay.peel_out = on), only(1));
    let runs = RunStyle::ALL.map(|(r, name)| change(t(name), move |c| c.global_input.gameplay.run_style = r));
    b.option("run_style", true, "list", "abilities", t("gameplay.run"), t("gameplay.run_hint"), &[], runs.into(), only(2));
    let music = [(SuperMusic::SpecialTheme, "gameplay.music_special"), (SuperMusic::KeepStageMusic, "gameplay.music_stage")]
        .map(|(m, name)| change(t(name), move |c| c.global_input.gameplay.super_sonic_music = m));
    b.option("super_music", true, "list", "abilities", t("gameplay.music"), t("gameplay.music_hint"), &[], music.into(), only(3));
    let physics = Physics::ALL.map(|p| change(p.name(), move |c| c.global_input.gameplay.physics = p));
    b.option("physics", true, "list", "physics", t("gameplay.physics"), t("gameplay.physics_hint"), &[], physics.into(), only(4));
    let languages = i18n::supported_languages().iter().map(|(code, name)| {
        let c: Change = ((*name).to_string(), String::new(), Box::new(move |c: &mut LauncherConfig| c.language = Some((*code).to_string())));
        c
    });
    b.option("language", false, "list", "none", t("lang.label"), t("recomp.h_language"), &[], languages.collect(), |_| vec![]);
    let flag = |on: bool| if on { "1" } else { "0" };
    let note = t("achievements.notify_note");
    b.option("notify", true, "toggle", "trophies", t("achievements.notify"), note.clone(), &[],
        off_on(|c, on| c.achievements.notifications = on), move |c| vec![format!("SONIC4_TROPHY_NOTIFY={}", flag(c.achievements.notifications))]);
    b.option("notify_ingame", true, "toggle", "trophies", t("achievements.ingame"), note.clone(), &[],
        off_on(|c, on| c.achievements.show_during_gameplay = on), move |c| vec![format!("SONIC4_TROPHY_INGAME={}", flag(c.achievements.show_during_gameplay))]);
    b.option("notify_anim", true, "toggle", "trophies", t("achievements.anim"), note.clone(), &[],
        off_on(|c, on| c.achievements.animations = on), move |c| vec![format!("SONIC4_TROPHY_ANIM={}", flag(c.achievements.animations))]);
    let mut times: Vec<u32> = (3..=24).step_by(3).map(|h| h * 500).collect();
    let now = b.config.achievements.duration_ms;
    if !times.contains(&now) {
        times.push(now);
        times.sort_unstable();
    }
    b.option("notify_time", true, "list", "trophies", t("achievements.duration"), note, &[],
        times.into_iter().map(|ms| change(format!("{} s", ms as f32 / 1000.0), move |c| c.achievements.duration_ms = ms)).collect(),
        |c| vec![format!("SONIC4_TROPHY_NOTIFY_MS={}", c.achievements.duration_ms)]);
}

fn advanced(b: &mut Builder) {
    b.category("advanced", t("settings.advanced"));
    let now = b.config.global_graphics.frame_wait_ms;
    b.gfx_switch(Opt::DrawBatching, "recomp.h_faster", |g| &mut g.draw_batching);
    if !IS_SWITCH {
        b.gfx_switch(Opt::NativeMeshes, "recomp.h_faster", |g| &mut g.native_meshes);
    }
    b.gfx_switch(Opt::DirectPresent, "recomp.h_faster", |g| &mut g.direct_present);
    b.gfx_switch(Opt::GuestShaders, "recomp.h_faster", |g| &mut g.guest_shader_programs);
    let mut waits: Vec<u32> = vec![0, 1, 2, 4, 8, 12, 16, 20, 25, 33];
    if !waits.contains(&now) {
        waits.push(now);
        waits.sort_unstable();
    }
    b.gfx(Opt::FrameWait, t("recomp.h_frame_wait"), waits.into_iter().map(|w| graphics(format!("{w} ms"), move |g| g.frame_wait_ms = w)).collect());
    b.gfx_switch(Opt::GpuSync, "recomp.h_tests", |g| &mut g.gpu_sync_strict);
    b.gfx_switch(Opt::FullBarrier, "recomp.h_tests", |g| &mut g.draw_batch_full_barrier);
    b.gfx_switch(Opt::Strict, "recomp.h_tests", |g| &mut g.strict_rendering_mode);
    b.gfx_switch(Opt::Wcb, "recomp.h_tests", |g| &mut g.write_color_buffers);
    b.gfx_switch(Opt::Wdb, "recomp.h_tests", |g| &mut g.write_depth_buffer);
    b.gfx_switch(Opt::Rcb, "recomp.h_tests", |g| &mut g.read_color_buffers);
    b.gfx_switch(Opt::Rdb, "recomp.h_tests", |g| &mut g.read_depth_buffer);
    b.gfx_switch(Opt::FpsLog, "recomp.h_fps_log", |g| &mut g.fps_logging);
}

fn build(config: &LauncherConfig, facts: &Facts, overlay: &Overlay, look: Look, live_file: bool) -> Vec<Category> {
    let mut usual = config.clone();
    usual.global_graphics.restore_defaults();
    usual.global_graphics.clamp();
    // The language has no standard: what the system speaks was the first choice.
    usual.global_audio = AudioConfig::default();
    usual.global_input = InputConfig::default();
    usual.linux_overlay = LinuxOverlayConfig::default();
    usual.achievements = AchievementConfig::default();
    let mut b = Builder { config, usual: flat(&usual), now: flat(config), facts, live_file, out: Vec::new() };
    picture(&mut b);
    performance(&mut b);
    overlay_options(&mut b, overlay);
    audio(&mut b);
    controls(&mut b, look);
    game(&mut b);
    advanced(&mut b);
    b.out
}

// ---- pictures ---------------------------------------------------------------------------

/// The texts in the order of their pictures; the same text in the same letters once.
#[derive(Default)]
struct Pictures(Vec<(&'static str, String)>);

impl Pictures {
    fn add(&mut self, style: &'static str, text: &str) -> i64 {
        if text.trim().is_empty() {
            return -1;
        }
        if let Some(at) = self.0.iter().position(|(s, t)| *s == style && t == text) {
            return at as i64;
        }
        self.0.push((style, text.to_string()));
        self.0.len() as i64 - 1
    }

    fn file(&self, lang: &str) -> Vec<u8> {
        let mut fonts: BTreeMap<&str, text::Fonts> = BTreeMap::new();
        let mut out = b"S4MT".to_vec();
        out.extend((self.0.len() as u32).to_le_bytes());
        for (name, words) in &self.0 {
            // The names of the languages are written with the letters of each.
            let own = i18n::supported_languages().iter().find(|(_, n)| n == words).map_or(lang, |(code, _)| code);
            let fonts = fonts.entry(own).or_insert_with(|| text::Fonts::new(own));
            let image = style::style(name).and_then(|s| text::line(fonts, &s, words, SCALE, HEIGHT));
            let image = image.unwrap_or_else(|| Image::new(1, HEIGHT));
            let image = if image.w > MAX_WIDTH { image.crop(0, 0, MAX_WIDTH, HEIGHT) } else { image };
            let colour = image.px.iter().any(|p| p[3] > 0 && p[..3] != [255; 3]);
            let mut packed = Vec::new();
            for plane in if colour { &[3usize, 0, 1, 2][..] } else { &[3][..] } {
                // Nobody sees the colour where nothing is.
                pack(&image.px.iter().map(|p| if p[3] == 0 { 0 } else { p[*plane] }).collect::<Vec<_>>(), &mut packed);
            }
            out.extend((image.w as u16).to_le_bytes());
            out.extend((image.h as u16).to_le_bytes());
            out.extend([colour as u8, 0]);
            out.extend((packed.len() as u32).to_le_bytes());
            out.extend(packed);
        }
        out
    }
}

/// n < 128: the next n+1 bytes as they are; else the next byte n-126 times.
fn pack(bytes: &[u8], out: &mut Vec<u8>) {
    let run = |at: usize| bytes[at..].iter().take(129).take_while(|b| **b == bytes[at]).count();
    let mut at = 0;
    while at < bytes.len() {
        let same = run(at);
        if same >= 2 {
            out.extend([(same + 126) as u8, bytes[at]]);
            at += same;
            continue;
        }
        let from = at;
        while at < bytes.len() && at - from < 128 && run(at) < 3 {
            at += 1;
        }
        out.push((at - from - 1) as u8);
        out.extend(&bytes[from..at]);
    }
}

// ---- files ------------------------------------------------------------------------------

fn describe(categories: &[Category], stores: &[(&str, String)], ask: bool) -> (String, Pictures) {
    let mut pictures = Pictures::default();
    let mut out = String::from("S4MENU\t1\n");
    for (kind, path) in stores {
        let _ = writeln!(out, "S\t{kind}\t{path}");
    }
    let name = t("recomp.title");
    let mut texts = vec![
        ("entry_on", "option_on", name.clone()),
        ("entry_off", "option_off", name.clone()),
        ("entry_help", "obi", t("recomp.help")),
        ("title", "title_dark", name),
        ("restore", "label", t("perf_overlay.restore")),
        ("restore_help", "obi", t("recomp.restore_help")),
        ("custom", "label", t("preset.custom")),
        ("applies_now", "label_small", t("recomp.applies_now")),
        ("applies_restart", "label_small", t("recomp.applies_restart")),
        ("restart_pending", "label_small", t("recomp.pending")),
    ];
    if ask {
        // Asked in the game as in the launcher before the first option leaves the defaults.
        texts.extend([
            ("defaults_title", "label", t("switch.defaults_title")),
            ("defaults_keep_on", "option_on", t("switch.defaults_keep")),
            ("defaults_keep_off", "option_off", t("switch.defaults_keep")),
            ("defaults_change_on", "option_on", t("switch.defaults_change")),
            ("defaults_change_off", "option_off", t("switch.defaults_change")),
            ("defaults_note", "label_small", t("recomp.defaults_note")),
        ]);
        let body = style::style("obi").map(|s| {
            text::lines(&text::Fonts::new(&i18n::current_language()), &s, &t("switch.defaults_body"), 600.0)
        });
        let keys = ["defaults_body_1", "defaults_body_2", "defaults_body_3", "defaults_body_4", "defaults_body_5"];
        texts.extend(keys.into_iter().zip(body.unwrap_or_default()).map(|(k, line)| (k, "obi", line)));
    }
    for (key, style, words) in texts {
        let _ = writeln!(out, "T\t{key}\t{}", pictures.add(style, &words));
    }
    let index = |i: Option<usize>| i.map_or(-1, |i| i as i64);
    for c in categories {
        let _ = writeln!(
            out, "C\t{}\t{}\t{}\t{}\t{}", c.id, pictures.add("option_on", &c.title), pictures.add("option_off", &c.title),
            pictures.add("title_dark", &c.title), pictures.add("obi", &c.help),
        );
        for o in &c.options {
            let _ = writeln!(
                out, "O\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}", o.id, if o.live { "live" } else { "restart" }, o.kind, o.group,
                index(o.now), index(o.standard), pictures.add("label", &o.label), pictures.add("obi", &o.help),
            );
            for v in &o.values {
                let clean = |list: &[String]| list.iter().map(|s| s.replace(['\n', '\t'], " ")).collect::<Vec<_>>().join(&SEP.to_string());
                let _ = writeln!(
                    out, "V\t{}\t{}\t{}\t{}", pictures.add("label", &v.label), pictures.add("obi", &v.help), clean(&v.sets), clean(&v.env),
                );
            }
        }
    }
    (out, pictures)
}

pub fn file(paths: &AppPaths) -> PathBuf {
    paths.config_dir().join("game_menu.tsv")
}

fn replace(path: &Path, bytes: &[u8]) -> io::Result<()> {
    let part = path.with_extension("part");
    fs::write(&part, bytes)?;
    // The Switch does not rename over a file.
    if IS_SWITCH {
        let _ = fs::remove_file(path);
    }
    fs::rename(part, path)
}

/// Writes the description before a start of the game, with a window or without. When that fails
/// the game opens without the screen, not with an old one.
pub fn prepare(
    paths: &AppPaths,
    config: &LauncherConfig,
    hardware: &HardwareReport,
    runtime: &RuntimeController,
    #[cfg(not(switch))] measured: &auto::Store,
    logger: &AppLogger,
) {
    #[cfg(not(switch))]
    let caps = {
        let facts = runtime.renderer_facts(paths);
        Capabilities::new(
            hardware.active_vulkan_gpu(&config.global_graphics.vulkan_device_override).cloned(),
            graphics_options::Session::parse(facts.iter().map(String::as_str)),
        )
    };
    #[cfg(switch)]
    let (caps, _) = (Capabilities::default(), runtime);
    let facts = Facts {
        caps: &caps,
        gpus: hardware.vulkan_gpus.iter().map(|g| g.name.clone()).collect(),
        #[cfg(not(switch))]
        profile: &measured.profile,
        #[cfg(not(switch))]
        limits: auto::limits(&config.global_graphics, &measured.device),
        #[cfg(not(switch))]
        pads: crate::ui::controls::in_game(&crate::ui::controls::path(&paths.glyphs_file())),
    };
    if let Err(e) = write(paths, config, &facts) {
        let _ = fs::remove_file(file(paths));
        logger.warn(LogCategory::Launcher, format!("{}: {e}", file(paths).display()));
    }
    #[cfg(not(any(target_os = "android", switch)))]
    if let Err(e) = crate::quick_menu::write(paths) {
        logger.warn(LogCategory::Launcher, format!("{}: {e}", crate::quick_menu::file(paths).display()));
    }
}

/// Writes the description for the game that starts now. The pictures are drawn again only when
/// a text changed: it takes a second or two.
pub fn write(paths: &AppPaths, config: &LauncherConfig, facts: &Facts) -> io::Result<()> {
    write_as(paths, config, facts, IS_SWITCH)
}

/// `ask`: the game asks before the first graphics option leaves the defaults.
fn write_as(paths: &AppPaths, config: &LauncherConfig, facts: &Facts, ask: bool) -> io::Result<()> {
    use sha2::{Digest, Sha256};
    let read = |p: PathBuf| fs::read_to_string(p).unwrap_or_default();
    let overlay = Overlay::parse(&read(paths.perf_overlay_file()));
    let look = Look::load(&paths.glyphs_file());
    // The game changes single lines, so what it changes has to be there.
    if !paths.perf_overlay_file().is_file() {
        fs::write(paths.perf_overlay_file(), overlay.render())?;
    }
    if !paths.glyphs_file().is_file() {
        look.save(&paths.glyphs_file())?;
    }
    let path = |p: PathBuf| p.to_string_lossy().into_owned();
    let mut stores = vec![
        ("toml", path(paths.config_file())),
        ("conf", path(paths.perf_overlay_file())),
        ("ini", path(paths.glyphs_file())),
        ("game", "-".to_string()),
    ];
    if !IS_SWITCH {
        stores.push(("ini", path(paths.live_graphics_file())));
        stores.push(("ini", path(crate::ui::controls::path(&paths.glyphs_file()))));
    }
    let (mut text, pictures) = describe(&build(config, facts, &overlay, look, !IS_SWITCH), &stores, ask);
    let lang = i18n::current_language();
    let mut hash = Sha256::new();
    hash.update(concat!(env!("CARGO_PKG_VERSION"), "/1"));
    hash.update(&lang);
    pictures.0.iter().for_each(|(s, t)| hash.update(format!("\0{s}\0{t}")));
    let mark = format!("# {}\n", hex::encode(hash.finalize()));
    text.push_str(&mark);
    let (menu, images) = (file(paths), path(file(paths)) + ".tex");
    if !Path::new(&images).is_file() || !read(menu.clone()).ends_with(&mark) {
        // Never an old description with new pictures.
        let _ = fs::remove_file(&menu);
        replace(Path::new(&images), &pictures.file(&lang))?;
    }
    replace(&menu, text.as_bytes())
}

/// What the player can set in the game too, from a file it wrote meanwhile.
pub fn take_over(config: &mut LauncherConfig, saved: LauncherConfig) {
    config.global_graphics = saved.global_graphics;
    config.global_audio = saved.global_audio;
    config.global_input = saved.global_input;
    config.achievements = saved.achievements;
    config.linux_overlay = saved.linux_overlay;
    if saved.language.is_some() && saved.language != config.language {
        config.language = saved.language;
        i18n::set_language(config.language.as_deref().unwrap_or_default());
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[cfg(not(switch))]
    fn tests_pads() -> Vec<crate::ui::controls::InGame> {
        use std::sync::OnceLock;
        // The C side keeps one state for the whole program: ask it once.
        static READ: OnceLock<Vec<(&str, usize, usize)>> = OnceLock::new();
        READ.get_or_init(|| {
            let folder = std::env::temp_dir().join(format!("s4_pads_{}", std::process::id()));
            std::fs::create_dir_all(&folder).unwrap();
            let file = folder.join("controls.conf");
            let first = crate::ui::controls::in_game(&file);
            let text = std::fs::read_to_string(&file).unwrap();
            for p in &first {
                // Every setting has its line in the file, and what is usual is what a new file has.
                let set = &p.values[p.usual].1;
                assert!(text.lines().any(|l| l.replace(" = ", "=").trim() == set), "{set} in {text}");
                assert_eq!(p.now, Some(p.usual), "{}", p.id);
            }
            std::fs::remove_dir_all(folder).unwrap();
            first.iter().map(|p| (p.id, p.values.len(), p.usual)).collect()
        })
        .iter()
        .map(|&(id, count, usual)| crate::ui::controls::InGame {
            id, label: id.into(), toggle: count == 2, usual, now: Some(usual),
            values: (0..count).map(|n| (n.to_string(), format!("{id}={n}"))).collect(),
        })
        .collect()
    }

    fn all(config: &LauncherConfig, caps: &Capabilities) -> Vec<Category> {
        let profile = Default::default();
        let facts = Facts { caps, gpus: vec!["One".into(), "Two".into()], profile: &profile, limits: (540, 1080), #[cfg(not(switch))] pads: tests_pads() };
        build(config, &facts, &Overlay::default(), Look::default(), true)
    }

    /// The change a value describes, made to the file as the game makes it.
    fn follow(config: &LauncherConfig, value: &Value) -> LauncherConfig {
        let mut file = toml::Table::try_from(config).unwrap();
        for set in &value.sets {
            let Some(set) = set.trim_start_matches('!').strip_prefix("0:") else { continue };
            let (place, literal) = set.split_once('=').unwrap();
            let (table, key) = place.split_once(':').unwrap();
            let mut at = &mut file;
            for name in table.split('.').filter(|n| !n.is_empty()) {
                at = at.get_mut(name).unwrap().as_table_mut().unwrap();
            }
            if let Some(key) = key.strip_suffix(['+', '-']) {
                let list = at.get_mut(key).unwrap().as_array_mut().unwrap();
                list.retain(|v| v.as_str() != Some(literal));
                if place.ends_with('+') {
                    list.push(literal.into());
                }
            } else {
                let line: toml::Table = toml::from_str(&format!("v = {literal}")).unwrap();
                at.insert(key.to_string(), line["v"].clone());
            }
        }
        // What the launcher reads next time.
        let mut c: LauncherConfig = toml::from_str(&toml::to_string_pretty(&file).unwrap()).unwrap();
        c.global_graphics.clamp();
        c
    }

    #[test]
    fn every_value_is_what_the_launcher_reads_next() {
        let _one = i18n::test_lock();
        let mut other = LauncherConfig::default();
        other.global_graphics.apply_preset(GraphicsPreset::Quality);
        other.global_graphics.fps_limit = 75;
        other.global_graphics.clamp();
        other.global_audio.buffer_ms = 35;
        other.language = Some("pt-BR".into());
        for config in [LauncherConfig::default(), other] {
            let caps = Capabilities::default();
            let menu = all(&config, &caps);
            let mut seen = std::collections::BTreeSet::new();
            for o in menu.iter().flat_map(|c| &c.options) {
                assert!(seen.insert(o.id.clone()), "{} twice", o.id);
                assert!(o.values.len() > 1 && !o.label.is_empty() && !o.help.is_empty(), "{}", o.id);
                if o.id != "language" {
                    assert!(o.standard.is_some(), "{} has no standard value", o.id);
                }
                for (i, v) in o.values.iter().enumerate() {
                    assert!(!v.label.is_empty() && !v.sets.is_empty(), "{} {i}", o.id);
                    if !v.sets.iter().any(|s| s.starts_with("0:")) {
                        continue;
                    }
                    let after = flat(&follow(&config, v));
                    for set in v.sets.iter().filter_map(|s| s.strip_prefix("0:")) {
                        let (place, literal) = set.split_once('=').unwrap();
                        let (table, key) = place.split_once(':').unwrap();
                        assert_eq!(after[&(table.to_string(), key.to_string())], literal, "{}: {key}", o.id);
                    }
                }
            }
            assert!(seen.len() > 60, "{}", seen.len());
        }
    }

    #[test]
    fn a_choice_by_hand_leaves_the_automatic_control_and_the_standard_goes_back() {
        let _one = i18n::test_lock();
        let config = LauncherConfig::default();
        let caps = Capabilities::default();
        let menu = all(&config, &caps);
        let aa = menu.iter().flat_map(|c| &c.options).find(|o| o.id == "aa").unwrap();
        let four = aa.values.iter().position(|v| v.label.contains('4')).unwrap();
        let after = follow(&config, &aa.values[four]);
        assert_eq!(after.global_graphics.auto_released, [Param::AntiAliasing]);
        assert_eq!(after.global_graphics.preset, GraphicsPreset::Custom);
        assert!(follow(&after, &aa.values[aa.standard.unwrap()]).global_graphics.auto_released.is_empty());
    }

    #[test]
    fn a_live_option_reaches_the_file_the_renderer_looks_at() {
        let _one = i18n::test_lock();
        let menu = all(&LauncherConfig::default(), &Capabilities::default());
        let find = |id: &str| menu.iter().flat_map(|c| &c.options).find(|o| o.id == id).unwrap();
        let fps = find("fps_limit");
        assert!(fps.live && fps.values.iter().all(|v| v.sets.iter().any(|s| s.starts_with("!4::PS3RECOMP_FPS_LIMIT="))));
        assert!(find("wcb").values.iter().all(|v| v.sets.iter().all(|s| !s.contains("4::"))));
        assert_eq!(find("mute").values.iter().map(|v| v.env[0].as_str()).collect::<Vec<_>>(), ["-PS3_MUTE", "PS3_MUTE=1"]);
        assert_eq!(find("drop_dash").values[2].env, ["SONIC4_DROP_DASH=jump"]);
        assert_eq!(find("peel_out").values[0].env, ["-SONIC4_PEEL_OUT"]);
        let runs: Vec<_> = find("run_style").values.iter().map(|v| v.env.clone()).collect();
        assert_eq!(runs, [["-SONIC4_RUN_STYLE"], ["SONIC4_RUN_STYLE=top"], ["SONIC4_RUN_STYLE=always"]]);
        assert_eq!(find("physics").values.iter().map(|v| v.env[0].as_str()).collect::<Vec<_>>(), ["-SONIC4_PHYSICS", "SONIC4_PHYSICS=mania", "SONIC4_PHYSICS=adapted"]);
    }

    /// The runtime puts these names in front of the player's eyes only if the launcher spells them so.
    #[test]
    fn the_runtime_knows_the_texts_and_groups() {
        let _one = i18n::test_lock();
        let runtime = concat!(
            include_str!("../../runtime/common/settings_menu/guest_hooks.cpp"),
            include_str!("../../runtime/common/settings_menu/menu_model.cpp")
        );
        let (text, _) = describe(&all(&LauncherConfig::default(), &Capabilities::default()), &[], true);
        for line in text.lines() {
            let f: Vec<_> = line.split('\t').collect();
            match f[0] {
                "T" => assert!(runtime.contains(&format!("\"{}\"", f[1])), "{}", f[1]),
                "O" if !["none", "file", "game"].contains(&f[4]) => assert!(runtime.contains(&format!("\"{}\"", f[4])), "{}", f[4]),
                _ => {}
            }
        }
    }

    /// What the player presses in the game shows here, whatever the preset was.
    #[test]
    fn a_preset_also_moves_what_applies_at_once() {
        let _one = i18n::test_lock();
        let menu = all(&LauncherConfig::default(), &Capabilities::default());
        let preset = &menu[0].options[0];
        assert!(preset.values.iter().all(|v| v.sets.iter().any(|s| s.starts_with("!4::PS3RECOMP_VK_ANISO="))));
    }

    #[test]
    fn packed_bytes_come_back() {
        let unpack = |p: &[u8]| {
            let (mut out, mut i) = (Vec::new(), 0);
            while i < p.len() {
                let n = p[i] as usize;
                if n < 128 {
                    out.extend(&p[i + 1..i + n + 2]);
                    i += n + 2;
                } else {
                    out.extend(std::iter::repeat_n(p[i + 1], n - 126));
                    i += 2;
                }
            }
            out
        };
        let mut noise = 7u32;
        let mut bytes = vec![0u8; 1000];
        for i in 0..5000u32 {
            noise = noise.wrapping_mul(1103515245).wrapping_add(12345);
            bytes.push(if i % 700 < 300 { 9 } else { (noise >> 16) as u8 });
        }
        for part in [&bytes[..], &bytes[..1], &bytes[..2], &bytes[990..1200], &[]] {
            let mut packed = Vec::new();
            pack(part, &mut packed);
            assert_eq!(unpack(&packed), part);
        }
    }

    #[test]
    fn help_is_cut_after_a_sentence() {
        let long = "One sentence of text. ".repeat(30);
        let cut = brief(&long);
        assert!(cut.ends_with('.') && cut.chars().count() <= HELP && cut.chars().count() > HELP / 2);
        assert_eq!(short("Vulkan (Validated — Default)"), "Vulkan");
        assert_eq!(short("PS3 Resolution (Video Out):"), "PS3 Resolution");
    }

    /// Every language: each letter exists, and every text has a picture the runtime accepts.
    /// `MENU_LAB=<folder>` writes the files there, for a game started without the launcher.
    #[test]
    fn every_language_can_be_drawn() {
        let _one = i18n::test_lock();
        let before = i18n::current_language();
        let caps = Capabilities::default();
        for (lang, _) in i18n::supported_languages() {
            i18n::set_language(lang);
            let (_, pictures) = describe(&all(&LauncherConfig::default(), &caps), &[], true);
            let fonts = text::Fonts::new(lang);
            // A build has one of the two: the letters of the other platforms count as well.
            for (name, _) in &pictures.0 {
                let role = style::style(name).unwrap().role;
                for key in ["gameplay.buttons", "gameplay.buttons_touch"] {
                    let missing = fonts.missing(role, &t(key));
                    assert!(missing.is_empty(), "{lang}: {missing:?} in {key}");
                }
            }
            for (name, words) in &pictures.0 {
                if i18n::supported_languages().iter().any(|(_, n)| n == words) {
                    continue;
                }
                let missing = fonts.missing(style::style(name).unwrap().role, words);
                assert!(missing.is_empty(), "{lang}: {missing:?} in {words:?}");
                assert!(!words.contains(['{', '}']), "{lang}: {words}");
            }
        }
        if let Ok(folder) = std::env::var("MENU_LAB") {
            let lang = std::env::var("MENU_LANG").unwrap_or("pt-BR".into());
            i18n::set_language(&lang);
            let paths = AppPaths::new(PathBuf::from(folder));
            fs::create_dir_all(paths.config_dir()).unwrap();
            let (mut config, _) = LauncherConfig::load_or_default(&paths.config_file());
            config.language = Some(lang);
            config.save_atomic(&paths.config_file()).unwrap();
            graphics_options::write_live(&paths.live_graphics_file(), &config.global_graphics).unwrap();
            let profile = Default::default();
            let facts = Facts { caps: &caps, gpus: vec![], profile: &profile, limits: (540, 1080), #[cfg(not(switch))] pads: crate::ui::controls::in_game(&crate::ui::controls::path(&paths.glyphs_file())) };
            write_as(&paths, &config, &facts, std::env::var("MENU_ASK").is_ok()).unwrap();
        }
        i18n::set_language(&before);
    }
}
