//! Settings of the in-game performance overlay, and the preview of it.
//!
//! They live in `perf_overlay.conf`, which the running game also reads (within half a
//! second of a change) and in which it rewrites `enabled` when the player switches the
//! overlay during play. So the file, not `launcher_config.toml`, is the source of truth.
//! The format and the drawing belong to `runtime/common/perf_overlay/perf_panel.c`,
//! which is compiled into the launcher. See docs/PERFORMANCE_OVERLAY.md.

use std::ffi::CString;
use std::fs;
use std::io;
use std::os::raw::{c_char, c_int};
use std::path::Path;
use std::sync::Mutex;
use std::time::{Duration, Instant, SystemTime};

pub const COMPACT: c_int = 0;
pub const EXPANDED: c_int = 1;
pub const TOP_LEFT: c_int = 0;
pub const TOP_RIGHT: c_int = 1;
pub const BOTTOM_LEFT: c_int = 2;
pub const BOTTOM_RIGHT: c_int = 3;

pub const SCALE_RANGE: std::ops::RangeInclusive<f32> = 0.5..=2.0;

/// Names in the file, in bit order (`PERF_M_*`).
pub const METRICS: [&str; 12] = [
    "fps", "frametime", "stats", "graph", "cpu", "gpu", "ram", "vram", "temps", "resolution", "limit", "refresh",
];
pub const M_CPU: u32 = 1 << 4;
pub const M_GPU: u32 = 1 << 5;
pub const M_RAM: u32 = 1 << 6;
pub const M_VRAM: u32 = 1 << 7;
pub const M_FPS: u32 = 1;
pub const M_FRAMETIME: u32 = 1 << 1;
pub const M_STATS: u32 = 1 << 2;
pub const M_GRAPH: u32 = 1 << 3;
pub const M_TEMPS: u32 = 1 << 8;
pub const M_RESOLUTION: u32 = 1 << 9;
pub const M_LIMIT: u32 = 1 << 10;
pub const M_REFRESH: u32 = 1 << 11;

const MOD_CTRL: c_int = 1;
const MOD_SHIFT: c_int = 2;
const MOD_ALT: c_int = 4;
const KEY_F1: c_int = 0x100;
const NAMED_KEYS: [(c_int, &str); 6] = [
    (0x120, "Insert"),
    (0x121, "Delete"),
    (0x122, "Home"),
    (0x123, "End"),
    (0x124, "PageUp"),
    (0x125, "PageDown"),
];

/// `perf_settings` of perf_panel.h.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Settings {
    pub enabled: c_int,
    pub layout: c_int,
    pub corner: c_int,
    pub show_unavailable: c_int,
    pub gesture: c_int,
    pub scale: f32,
    pub opacity: f32,
    pub metrics: u32,
    pub color_text: u32,
    pub color_background: u32,
    pub color_fps: u32,
    pub color_cpu: u32,
    pub color_gpu: u32,
    pub color_memory: u32,
    pub key: c_int,
    pub mods: c_int,
}

/// `perf_values` of perf_panel.h.
#[repr(C)]
struct Values {
    fps: f32,
    frame_ms: f32,
    fps_min: f32,
    fps_avg: f32,
    fps_max: f32,
    graph: [f32; 240],
    graph_count: c_int,
    target_ms: f32,
    cpu: f32,
    gpu: f32,
    cpu_c: f32,
    gpu_c: f32,
    battery_c: f32,
    ram_mb: f32,
    vram_mb: f32,
    render_w: c_int,
    render_h: c_int,
    output_w: c_int,
    output_h: c_int,
    fps_limit: c_int,
    refresh_hz: f32,
}

extern "C" {
    fn perf_settings_default(s: *mut Settings);
    fn perf_settings_parse(s: *mut Settings, text: *const c_char);
    fn perf_panel_text_px(s: *const Settings, w: c_int, h: c_int, density: f32) -> f32;
    fn perf_panel_measure(s: *const Settings, v: *const Values, px: f32, max_w: c_int, w: *mut c_int, h: *mut c_int);
    fn perf_panel_draw(s: *const Settings, v: *const Values, px: f32, max_w: c_int, rgba: *mut u8, w: c_int, h: c_int);
}

/// The C side keeps a glyph cache and expects one caller at a time.
static PANEL: Mutex<()> = Mutex::new(());

impl Default for Settings {
    fn default() -> Self {
        let mut s = std::mem::MaybeUninit::<Settings>::zeroed();
        // SAFETY: the function fills the whole struct; zeroes are valid for every field.
        unsafe {
            perf_settings_default(s.as_mut_ptr());
            s.assume_init()
        }
    }
}

impl Settings {
    pub fn parse(text: &str) -> Self {
        let mut s = Self::default();
        if let Ok(text) = CString::new(text) {
            // SAFETY: both pointers are valid for the call; the text is NUL-terminated.
            unsafe { perf_settings_parse(&mut s, text.as_ptr()) };
        }
        s
    }

    pub fn render(&self) -> String {
        let metrics: Vec<&str> =
            METRICS.iter().enumerate().filter(|(i, _)| self.metrics & (1 << i) != 0).map(|(_, m)| *m).collect();
        format!(
            "enabled = {}\nlayout = {}\nposition = {}\nscale = {:.2}\nopacity = {:.2}\nmetrics = {}\n\
             show_unavailable = {}\ngesture = {}\nhotkey = {}\ncolor_text = {:06X}\ncolor_background = {:06X}\n\
             color_fps = {:06X}\ncolor_cpu = {:06X}\ncolor_gpu = {:06X}\ncolor_memory = {:06X}\n",
            self.enabled,
            if self.layout == COMPACT { "compact" } else { "expanded" },
            ["top-left", "top-right", "bottom-left", "bottom-right"][self.corner.clamp(0, 3) as usize],
            self.scale,
            self.opacity,
            metrics.join(","),
            self.show_unavailable,
            self.gesture,
            self.hotkey_text().unwrap_or_else(|| "none".into()),
            self.color_text,
            self.color_background,
            self.color_fps,
            self.color_cpu,
            self.color_gpu,
            self.color_memory,
        )
    }

    /// "Shift+F3", or nothing when there is no shortcut.
    pub fn hotkey_text(&self) -> Option<String> {
        let key = match self.key {
            0 => return None,
            k if (KEY_F1..KEY_F1 + 12).contains(&k) => format!("F{}", k - KEY_F1 + 1),
            k => match NAMED_KEYS.iter().find(|(code, _)| *code == k) {
                Some((_, name)) => (*name).to_string(),
                None => char::from(u8::try_from(k).ok()?).to_string(),
            },
        };
        let mut out = String::new();
        for (bit, name) in [(MOD_CTRL, "Ctrl+"), (MOD_SHIFT, "Shift+"), (MOD_ALT, "Alt+")] {
            if self.mods & bit != 0 {
                out.push_str(name);
            }
        }
        Some(out + &key)
    }

    /// Everything but the switches the player also has during the game.
    pub fn restore_defaults(&mut self) {
        *self = Self { enabled: self.enabled, ..Self::default() };
    }

    pub fn theme(&self) -> Option<usize> {
        THEMES.iter().position(|t| t.1 == self.colors())
    }

    pub fn colors(&self) -> [u32; 6] {
        [
            self.color_text,
            self.color_background,
            self.color_fps,
            self.color_cpu,
            self.color_gpu,
            self.color_memory,
        ]
    }

    pub fn set_colors(&mut self, c: [u32; 6]) {
        [
            self.color_text,
            self.color_background,
            self.color_fps,
            self.color_cpu,
            self.color_gpu,
            self.color_memory,
        ] = c;
    }
}

/// Translation key and colours: text, background, FPS, CPU, GPU, memory. The first is the default.
pub const THEMES: [(&str, [u32; 6]); 3] = [
    ("perf_overlay.theme_classic", [0xFFFFFF, 0x0A0C10, 0x5BE37D, 0x4FB4F0, 0x6FD08C, 0xD58BE0]),
    ("perf_overlay.theme_sonic", [0xF4F8FF, 0x07123A, 0xFFC72C, 0x3FC4FF, 0x5C9DFF, 0xFF7A7A]),
    ("perf_overlay.theme_mono", [0xFFFFFF, 0x101010, 0xFFFFFF, 0xC8C8C8, 0xC8C8C8, 0xC8C8C8]),
];

/// Why a combination cannot be the shortcut (translation keys).
#[derive(Debug, PartialEq, Eq)]
pub enum HotkeyError {
    /// The game or its window uses it.
    Taken,
    /// Needs a modifier, or is not a key the runtime can recognise.
    Unusable,
}

/// The game reads its keyboard by key alone, so a modifier does not free these.
const GAME_KEYS: &[u8] = b"ZXASQW12";

pub fn hotkey_from_egui(key: eframe::egui::Key, m: eframe::egui::Modifiers) -> Result<(c_int, c_int), HotkeyError> {
    use eframe::egui::Key;
    let mut mods = 0;
    for (on, bit) in [(m.ctrl || m.command, MOD_CTRL), (m.shift, MOD_SHIFT), (m.alt, MOD_ALT)] {
        if on {
            mods |= bit;
        }
    }
    let name = key.name();
    let code = if let Some(n) = name.strip_prefix('F').and_then(|n| n.parse::<c_int>().ok()) {
        if !(1..=12).contains(&n) {
            return Err(HotkeyError::Unusable);
        }
        // Full screen, and closing the window.
        if n == 11 || (n == 4 && mods == MOD_ALT) {
            return Err(HotkeyError::Taken);
        }
        KEY_F1 + n - 1
    } else if name.len() == 1 && name.as_bytes()[0].is_ascii_alphanumeric() {
        let c = name.as_bytes()[0].to_ascii_uppercase();
        if GAME_KEYS.contains(&c) {
            return Err(HotkeyError::Taken);
        }
        if mods & (MOD_CTRL | MOD_ALT) == 0 {
            return Err(HotkeyError::Unusable);
        }
        c_int::from(c)
    } else {
        match key {
            Key::ArrowUp | Key::ArrowDown | Key::ArrowLeft | Key::ArrowRight | Key::Enter | Key::Tab => {
                return Err(HotkeyError::Taken)
            }
            _ => NAMED_KEYS.iter().find(|(_, n)| *n == name).ok_or(HotkeyError::Unusable)?.0,
        }
    };
    Ok((code, mods))
}

/// The settings as edited in the launcher, kept in step with the file.
pub struct Store {
    pub settings: Settings,
    saved: Settings,
    modified: Option<SystemTime>,
    checked: Option<Instant>,
    /// The next key pressed becomes the shortcut.
    pub capturing: bool,
    pub capture_error: Option<HotkeyError>,
}

fn modified(path: &Path) -> Option<SystemTime> {
    fs::metadata(path).and_then(|m| m.modified()).ok()
}

impl Store {
    pub fn load(path: &Path) -> Self {
        let settings = Settings::parse(&fs::read_to_string(path).unwrap_or_default());
        Self {
            settings,
            saved: settings,
            modified: modified(path),
            checked: None,
            capturing: false,
            capture_error: None,
        }
    }

    /// Takes over what the running game wrote. Cheap enough for every frame.
    pub fn poll(&mut self, path: &Path) {
        if self.checked.is_some_and(|t| t.elapsed() < Duration::from_millis(300)) {
            return;
        }
        self.checked = Some(Instant::now());
        self.reload(path);
    }

    fn reload(&mut self, path: &Path) {
        let now = modified(path);
        if now == self.modified {
            return;
        }
        if let Ok(text) = fs::read_to_string(path) {
            self.modified = now;
            self.settings = Settings::parse(&text);
            self.saved = self.settings;
        }
    }

    /// Writes the edited settings. A switch made in the game meanwhile is kept, unless the
    /// launcher's own switch was the edit.
    pub fn save(&mut self, path: &Path) -> io::Result<()> {
        if self.settings == self.saved {
            return Ok(());
        }
        if self.settings.enabled == self.saved.enabled && modified(path) != self.modified {
            if let Ok(text) = fs::read_to_string(path) {
                self.settings.enabled = Settings::parse(&text).enabled;
            }
        }
        if let Some(dir) = path.parent() {
            fs::create_dir_all(dir)?;
        }
        let temp = path.with_extension("conf.new");
        fs::write(&temp, self.settings.render())?;
        fs::rename(&temp, path)?;
        self.saved = self.settings;
        self.modified = modified(path);
        Ok(())
    }
}

pub struct Panel {
    pub width: usize,
    pub height: usize,
    /// Premultiplied RGBA.
    pub rgba: Vec<u8>,
}

/// The overlay with example readings, as large as in a `window` of that size (in pixels),
/// or smaller when it would not fit in `room`.
pub fn preview(s: &Settings, window: (i32, i32), density: f32, room: (i32, i32), android: bool) -> Panel {
    let mut v = Values {
        fps: 60.0,
        frame_ms: 16.7,
        fps_min: 57.0,
        fps_avg: 60.0,
        fps_max: 60.0,
        graph: [16.7; 240],
        graph_count: 240,
        target_ms: 16.7,
        cpu: 24.0,
        gpu: 41.0,
        cpu_c: if android { -1.0 } else { 58.0 },
        gpu_c: if android { -1.0 } else { 61.0 },
        battery_c: if android { 34.0 } else { -1.0 },
        ram_mb: 742.0,
        vram_mb: 388.0,
        render_w: window.0,
        render_h: window.1,
        output_w: window.0,
        output_h: window.1,
        fps_limit: 60,
        refresh_hz: 60.0,
    };
    for (i, g) in v.graph.iter_mut().enumerate() {
        let t = i as f32;
        *g += (t * 0.9).sin() * 0.35 + (t * 0.23).sin() * 0.3 + if i % 97 == 60 { 6.0 } else { 0.0 };
    }
    let _one = PANEL.lock().unwrap_or_else(|e| e.into_inner());
    let (mut w, mut h) = (0, 0);
    // SAFETY: plain data in, sizes out; the buffer has the size the C side is told.
    unsafe {
        let mut px = perf_panel_text_px(s, window.0, window.1, density);
        for _ in 0..12 {
            perf_panel_measure(s, &v, px, room.0, &mut w, &mut h);
            if h <= room.1 {
                break;
            }
            px *= 0.92;
        }
        let (w, h) = (w.clamp(0, room.0), h.clamp(0, room.1));
        let mut rgba = vec![0u8; w as usize * h as usize * 4];
        if !rgba.is_empty() {
            perf_panel_draw(s, &v, px, room.0, rgba.as_mut_ptr(), w, h);
        }
        Panel { width: w as usize, height: h as usize, rgba }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use eframe::egui::{Key, Modifiers};

    #[test]
    fn file_round_trip() {
        let mut s = Settings::default();
        assert_eq!(Settings::parse(&s.render()), s);
        assert_eq!(s.hotkey_text().as_deref(), Some("Shift+F3"));
        assert_eq!(s.theme(), Some(0));
        s.enabled = 1;
        s.layout = COMPACT;
        s.corner = BOTTOM_LEFT;
        s.scale = 1.25;
        s.opacity = 0.35;
        s.metrics = M_FPS | M_VRAM | M_REFRESH;
        s.show_unavailable = 1;
        s.gesture = 0;
        s.set_colors(THEMES[1].1);
        s.key = 0x124;
        s.mods = MOD_CTRL | MOD_ALT;
        assert_eq!(Settings::parse(&s.render()), s);
        s.key = 0;
        s.mods = 0;
        s.metrics = 0;
        assert_eq!(Settings::parse(&s.render()), Settings { mods: Settings::parse(&s.render()).mods, ..s });
    }

    #[test]
    fn hotkeys() {
        assert_eq!(hotkey_from_egui(Key::F9, Modifiers::CTRL), Ok((KEY_F1 + 8, MOD_CTRL)));
        assert_eq!(hotkey_from_egui(Key::F11, Modifiers::NONE), Err(HotkeyError::Taken));
        assert_eq!(hotkey_from_egui(Key::F4, Modifiers::ALT), Err(HotkeyError::Taken));
        assert_eq!(hotkey_from_egui(Key::Z, Modifiers::CTRL), Err(HotkeyError::Taken));
        assert_eq!(hotkey_from_egui(Key::P, Modifiers::SHIFT), Err(HotkeyError::Unusable));
        assert_eq!(hotkey_from_egui(Key::P, Modifiers::CTRL), Ok((c_int::from(b'P'), MOD_CTRL)));
        for (code, name) in NAMED_KEYS {
            let key = Key::from_name(name).unwrap();
            assert_eq!(hotkey_from_egui(key, Modifiers::NONE), Ok((code, 0)), "{name}");
        }
    }

    #[test]
    fn game_and_launcher_share_the_file() {
        let dir = std::env::temp_dir().join(format!("sonic4_overlay_{}", std::process::id()));
        let path = dir.join("perf_overlay.conf");
        let _ = fs::remove_dir_all(&dir);
        let mut a = Store::load(&path);
        assert_eq!(a.settings, Settings::default());
        a.settings.corner = BOTTOM_RIGHT;
        a.save(&path).unwrap();
        // The game switches it on...
        let text = fs::read_to_string(&path).unwrap().replace("enabled = 0", "enabled = 1");
        std::thread::sleep(Duration::from_millis(20));
        fs::write(&path, text).unwrap();
        // ...just before the launcher saves something else.
        a.settings.scale = 1.5;
        a.save(&path).unwrap();
        let b = Store::load(&path);
        assert_eq!((b.settings.enabled, b.settings.scale, b.settings.corner), (1, 1.5, BOTTOM_RIGHT));
        // And a change made while nothing is being edited shows up.
        std::thread::sleep(Duration::from_millis(20));
        fs::write(&path, b.settings.render().replace("enabled = 1", "enabled = 0")).unwrap();
        a.poll(&path);
        assert_eq!(a.settings.enabled, 0);
        fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn preview_fits() {
        let mut s = Settings::default();
        for (layout, scale) in [(COMPACT, 2.0), (EXPANDED, 2.0), (EXPANDED, 0.5)] {
            s.layout = layout;
            s.scale = scale;
            let p = preview(&s, (1280, 720), 0.0, (600, 300), false);
            assert!(p.width > 40 && p.width <= 600 && p.height > 10 && p.height <= 300);
            assert_eq!(p.rgba.len(), p.width * p.height * 4);
            assert!(p.rgba.iter().any(|b| *b > 200));
        }
    }
}
