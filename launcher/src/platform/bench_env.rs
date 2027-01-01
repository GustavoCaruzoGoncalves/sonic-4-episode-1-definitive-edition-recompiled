//! `bench.env`: how launcher settings reach the Android runtime.
//!
//! On the desktop the launcher starts the runtime as a child process and passes
//! environment variables. An Android activity cannot receive an environment, so
//! `android_sdl_main.cpp` loads `KEY=VALUE` lines from `files/bench.env` instead.
//! The file is an output only: `launcher_config.toml` is the source of truth.

use crate::config::{
    AchievementConfig, AudioConfig, GraphicsConfig, InputConfig,
    SceneResolution,
};
use crate::platform::IS_SWITCH;
use std::fs;
use std::io;
use std::path::{Path, PathBuf};

/// Where a cache that must not last goes. The Switch has no null device: that name would be
/// a real file in the root of the card, so a folder that does not exist is named instead.
const NO_CACHE_SWITCH: &str = match option_env!("NX_NO_CACHE") {
    Some(path) => path,
    None => "/switch/sonic4-probe/game/no-cache/off",
};
const NO_CACHE: &str = if IS_SWITCH { NO_CACHE_SWITCH } else { "/dev/null" };

/// Keys this launcher writes. Existing lines with these keys are replaced.
const MANAGED: &[&str] = &[
    "PS3RECOMP_ASPECT_RATIO",
    "PS3RECOMP_FPS_LIMIT",
    "PS3RECOMP_VK_OUTPUT_FILTER",
    "PS3RECOMP_VK_ANISO",
    "PS3RECOMP_VK_DEVICE",
    "PS3RECOMP_VK_DIRECT_PRESENT",
    "PS3RECOMP_VK_FPS",
    "PS3RECOMP_VK_GUEST_PROGRAMS",
    "PS3RECOMP_VK_PIPELINE_CACHE",
    "RSX_VK_PRESENT_MODE",
    "RSX_VK_SYNC",
    "RSX_VK_TARGET_RES",
    "RSX_VK_OFFSCREEN_RES",
    "VK_DRAW_BATCH",
    "VK_DRAW_BATCH_FULL_BARRIER",
    "SONIC4_NATIVE_DRAW",
    "PS3_FRAME_WAIT",
    "PS3_VIDEO_RES",
    "PS3RECOMP_VK_MSAA",
    "PS3RECOMP_VK_SHADER_MODE",
    "PS3RECOMP_VK_SHADER_WORKERS",
    "PS3RECOMP_VK_SHADER_QUALITY",
    "PS3RECOMP_RSX_WCB",
    "PS3RECOMP_RSX_WDB",
    "PS3RECOMP_RSX_RCB",
    "PS3RECOMP_RSX_RDB",
    "PS3RECOMP_RSX_STRICT",
    "PS3RECOMP_RSX_MT",
    crate::graphics_options::LIVE_FILE_KEY,
    "PS3_NO_AUDIO", // written up to 0.9.0-beta.3
    "SONIC4_AUDIO_OFF",
    "PS3_MUTE",
    "PS3_AUDIO_BUF_MS",
    "PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1",
    "PS3_ENTER_BUTTON",
    "PAD_NO_KEYBOARD",
    "SONIC4_MOTION_SOURCE",
    "SONIC4_DROP_DASH",
    "SONIC4_PEEL_OUT",
    "SONIC4_RUN_STYLE",
    "SONIC4_SUPER_MUSIC",
    "SONIC4_PHYSICS",
    "SONIC4_TROPHY_NOTIFY",
    "SONIC4_TROPHY_NOTIFY_MS",
    "SONIC4_TROPHY_SOUND",
    "SONIC4_TROPHY_ANIM",
    "SONIC4_TROPHY_INGAME",
    "SONIC4_TROPHY_LANG",
    "SONIC4_TROPHY_SUPPLEMENTARY",
    "SONIC4_LANG",
    "PS3_LANG",
    "SONIC4_L10N_PATCH",
    "SONIC4_L10N_TEXT",
    "SONIC4_FONT",
    "SONIC4_HEAP_MB",
    "SONIC4_VIDEO_MB",
    "SONIC4_MODS_RUN",
    "SONIC4_MODS_PLAY",
    "SONIC4_CONFIG_FILE",
    crate::game_menu::KEY,
];

/// Automatic graphics and the rankings: written for one launch by [`add`] and gone at the next.
const AUTO: &[&str] = &[
    "PS3RECOMP_AUTO_RES",
    "PS3RECOMP_AUTO_RES_START",
    "PS3RECOMP_AUTO_RES_MIN",
    "PS3RECOMP_AUTO_RES_MAX",
    "PS3RECOMP_AUTO_LOAD",
    "PS3RECOMP_AUTO_REPORT",
    AUTO_BENCH,
    "SONIC4_ONLINE_LIB",
    "SONIC4_ONLINE_DIR",
    "SONIC4_ONLINE_API",
    "SONIC4_ONLINE_AUTO",
    "SONIC4_GAME_VERSION",
];
const AUTO_BENCH: &str = "PS3RECOMP_AUTO_BENCH";
/// What a benchmark adds and nothing else would undo.
const BENCH_ONLY: &[&str] = &["PS3_GAMEDATA_ROOT", "PAD_NO_HOST"];

/// Written by launchers up to 0.9.0-beta.2 and no longer read by the runtime: the
/// backend selector, OpenGL settings and sizes the Android renderer never used.
fn is_obsolete(key: &str) -> bool {
    key.starts_with("PS3RECOMP_GL_")
        || key.starts_with("PS3RECOMP_GLES_")
        || matches!(
            key,
            "PS3RECOMP_GRAPHICS_BACKEND" | "PS3RECOMP_VK_WIDTH" | "PS3RECOMP_VK_HEIGHT"
        )
        // A recorded pad left over from a test would play the game by itself.
        || (cfg!(switch) && matches!(key, "PAD_RECORD" | "PAD_REPLAY"))
}

/// Written on the Switch even at their usual value.
const ALWAYS: &[&str] = &[
    "PS3RECOMP_ASPECT_RATIO",
    "PS3RECOMP_FPS_LIMIT",
    "PS3RECOMP_VK_OUTPUT_FILTER",
    "PS3RECOMP_VK_ANISO",
    "PS3RECOMP_VK_DIRECT_PRESENT",
    "PS3RECOMP_VK_FPS",
    "PS3RECOMP_VK_GUEST_PROGRAMS",
    "RSX_VK_PRESENT_MODE",
    "RSX_VK_SYNC",
    "VK_DRAW_BATCH",
];

pub struct Settings<'a> {
    /// Looked at again by the running game for the options that can change (Android).
    pub live_file: Option<&'a Path>,
    /// Description of the options screen inside the game.
    pub menu_file: Option<PathBuf>,
    pub graphics: &'a GraphicsConfig,
    pub audio: &'a AudioConfig,
    pub input: &'a InputConfig,
    pub achievements: &'a AchievementConfig,
    pub language: &'a str,
    /// Translation file for languages the trophy pack does not contain.
    pub trophy_supplement: Option<&'a Path>,
    /// Game language: the variables of `sonic4_l10n::ENVIRONMENT` that apply.
    pub localization: &'a [(&'static str, String)],
}

fn flag(on: bool) -> String {
    if on { "1" } else { "0" }.to_string()
}

fn entries(s: &Settings) -> Vec<(&'static str, String)> {
    let g = s.graphics;
    // What the file says wins over the game's own defaults, so on the Switch an option left
    // alone is left out, except those that were always written.
    let usual = crate::graphics_options::variables(&GraphicsConfig::default());
    let mut out: Vec<_> = crate::graphics_options::variables(g)
        .into_iter()
        .filter(|v| !IS_SWITCH || ALWAYS.contains(&v.0) || !usual.contains(v))
        .collect();
    if let Some(file) = s.live_file {
        out.push((crate::graphics_options::LIVE_FILE_KEY, file.to_string_lossy().into_owned()));
    }
    if let Some(file) = &s.menu_file {
        out.push((crate::game_menu::KEY, file.to_string_lossy().into_owned()));
    }
    out.extend([
        (
            "PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1",
            flag(s.audio.downmixer_enabled || IS_SWITCH),
        ),
        ("PS3_ENTER_BUTTON", s.input.enter_button.env_value().to_string()),
        ("SONIC4_TROPHY_NOTIFY", flag(s.achievements.notifications)),
        ("SONIC4_TROPHY_NOTIFY_MS", s.achievements.duration_ms.to_string()),
        ("SONIC4_TROPHY_SOUND", flag(s.achievements.sound)),
        ("SONIC4_TROPHY_ANIM", flag(s.achievements.animations)),
        ("SONIC4_TROPHY_INGAME", flag(s.achievements.show_during_gameplay)),
        ("SONIC4_TROPHY_LANG", s.language.to_string()),
    ]);
    // Absent on the Switch: 720p in the hands and 1080p in the dock, changing with it.
    if !g.follows_dock() {
        let height = if g.height >= 1080 { "native".to_string() } else { g.height.to_string() };
        out.push(("RSX_VK_TARGET_RES", height));
    }
    // Absent means "let the renderer decide from the GPU" (720p without BC textures).
    match g.scene_resolution {
        SceneResolution::Auto => {}
        SceneResolution::Native => out.push(("RSX_VK_OFFSCREEN_RES", "native".into())),
        SceneResolution::P720 => out.push(("RSX_VK_OFFSCREEN_RES", "720".into())),
    }
    // The runtime always keeps a pipeline cache; an empty device makes it volatile.
    if !g.pipeline_cache_enabled {
        out.push(("PS3RECOMP_VK_PIPELINE_CACHE", NO_CACHE.into()));
    }
    let device = g.vulkan_device_override.trim();
    if !device.is_empty() {
        out.push(("PS3RECOMP_VK_DEVICE", device.to_string()));
    }
    // The runtime tests these for presence, so "0" would still switch them on.
    // PS3_NO_AUDIO would stop this runtime, so "off" is silence at the device.
    if !s.audio.enabled {
        out.push(("SONIC4_AUDIO_OFF", "1".into()));
    }
    if s.audio.muted || !s.audio.enabled {
        out.push(("PS3_MUTE", "1".into()));
    }
    if s.audio.buffer_ms > 0 {
        out.push(("PS3_AUDIO_BUF_MS", s.audio.buffer_ms.to_string()));
    }
    if !s.input.keyboard_enabled {
        out.push(("PAD_NO_KEYBOARD", "1".into()));
    }
    out.push(("SONIC4_MOTION_SOURCE", s.input.motion_source.env_value().into()));
    out.extend(s.input.gameplay.variables().into_iter().map(|(k, v)| (k, v.to_string())));
    if let Some(path) = s.trophy_supplement {
        out.push(("SONIC4_TROPHY_SUPPLEMENTARY", path.to_string_lossy().into_owned()));
    }
    out.extend(s.localization.iter().cloned());
    out
}

/// New contents of the file. Unknown lines (benchmark overrides) are preserved.
pub fn render(existing: &str, settings: &Settings) -> String {
    let mut out = String::new();
    let after_benchmark = existing.lines().any(|l| l.split('=').next() == Some(AUTO_BENCH));
    for line in existing.lines() {
        let key = line.split('=').next().unwrap_or("").trim();
        if line.trim().is_empty() || MANAGED.contains(&key) || is_obsolete(key) || AUTO.contains(&key)
            || (after_benchmark && BENCH_ONLY.contains(&key))
        {
            continue;
        }
        out.push_str(line);
        out.push('\n');
    }
    for (key, value) in entries(settings) {
        out.push_str(&format!("{key}={}\n", value.replace(['\n', '\r'], " ")));
    }
    out
}

pub fn write(path: &Path, settings: &Settings) -> io::Result<()> {
    let existing = fs::read_to_string(path).unwrap_or_default();
    let tmp = path.with_extension("env.tmp");
    fs::write(&tmp, render(&existing, settings))?;
    fs::rename(tmp, path)
}

/// Puts `extra` over what the file has.
#[cfg(any(target_os = "android", switch, test))]
pub fn add(path: &Path, extra: &[(String, String)]) -> io::Result<()> {
    let mut text: String = fs::read_to_string(path)?
        .lines()
        .filter(|l| !extra.iter().any(|(key, _)| l.split('=').next() == Some(key)))
        .map(|l| format!("{l}\n"))
        .collect();
    for (key, value) in extra {
        text.push_str(&format!("{key}={value}\n"));
    }
    let tmp = path.with_extension("env.tmp");
    fs::write(&tmp, text)?;
    fs::rename(tmp, path)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn lines(existing: &str, change: impl FnOnce(&mut GraphicsConfig, &mut AudioConfig)) -> Vec<String> {
        lines_with(existing, &InputConfig::default(), change)
    }

    fn lines_with(existing: &str, input: &InputConfig, change: impl FnOnce(&mut GraphicsConfig, &mut AudioConfig)) -> Vec<String> {
        let mut graphics = GraphicsConfig::default();
        let mut audio = AudioConfig::default();
        change(&mut graphics, &mut audio);
        render(
            existing,
            &Settings {
                live_file: None,
                menu_file: None,
                graphics: &graphics,
                audio: &audio,
                input,
                achievements: &AchievementConfig::default(),
                language: "pt-BR",
                trophy_supplement: None,
                localization: &[("PS3_LANG", "es".into()), ("SONIC4_LANG", "pt-BR".into())],
            },
        )
        .lines()
        .map(str::to_string)
        .collect()
    }

    #[test]
    fn a_benchmark_leaves_nothing_behind() {
        let file = std::env::temp_dir().join(format!("s4-bench-{}.env", std::process::id()));
        fs::write(&file, lines("PAD_CLOCK=flips\n", |_, _| {}).join("\n")).unwrap();
        let extra = [("PS3RECOMP_AUTO_BENCH", "/b"), ("PS3_GAMEDATA_ROOT", "/t"), ("SONIC4_TROPHY_NOTIFY", "0")];
        add(&file, &extra.map(|(k, v)| (k.to_string(), v.to_string()))).unwrap();
        let text = fs::read_to_string(&file).unwrap();
        fs::remove_file(&file).unwrap();
        assert_eq!(text.matches("SONIC4_TROPHY_NOTIFY=").count(), 1);
        assert!(text.contains("PS3_GAMEDATA_ROOT=/t\n") && text.contains("SONIC4_TROPHY_NOTIFY=0\n"));
        let next = lines(&text, |_, _| {});
        assert!(!next.iter().any(|l| l.contains("AUTO_BENCH") || l.contains("GAMEDATA")), "{next:?}");
        assert!(next.contains(&"PAD_CLOCK=flips".to_string()));
    }

    /// Every option, one at a time: changed, saved, loaded again, and what the game then gets.
    #[test]
    fn every_graphics_option_survives_a_restart_and_reaches_the_game() {
        use crate::config::*;
        use crate::graphics_options::Opt::{self, *};
        type Case = (Opt, fn(&mut GraphicsConfig), &'static str, &'static str);
        let cases: [Case; 29] = [
            (Gpu, |g| g.vulkan_device_override = "Other GPU".into(), "PS3RECOMP_VK_DEVICE", "Other GPU"),
            (Ps3Resolution, |g| g.ps3_video_res = Ps3VideoResolution::P720, "PS3_VIDEO_RES", "720p"),
            (TargetResolution, |g| (g.width, g.height) = (1280, 720), "RSX_VK_TARGET_RES", "720"),
            (CustomResolution, |g| (g.width, g.height) = (960, 540), "RSX_VK_TARGET_RES", "540"),
            (SceneResolution, |g| g.scene_resolution = crate::config::SceneResolution::P720, "RSX_VK_OFFSCREEN_RES", "720"),
            (AspectRatio, |g| g.aspect_ratio = AspectRatioSetting::Ratio4x3, "PS3RECOMP_ASPECT_RATIO", "4:3"),
            (OutputFilter, |g| g.output_filter = OutputScalingFilter::Nearest, "PS3RECOMP_VK_OUTPUT_FILTER", "nearest"),
            (Anisotropy, |g| g.anisotropic_filter = 8, "PS3RECOMP_VK_ANISO", "8"),
            (PresentMode, |g| g.present_mode = PresentModeSetting::Immediate, "RSX_VK_PRESENT_MODE", "immediate"),
            (FpsLimit, |g| g.fps_limit = 30, "PS3RECOMP_FPS_LIMIT", "30"),
            (FrameWait, |g| g.frame_wait_ms = 7, "PS3_FRAME_WAIT", "7"),
            (GpuSync, |g| g.gpu_sync_strict = true, "RSX_VK_SYNC", "1"),
            (DrawBatching, |g| g.draw_batching = false, "VK_DRAW_BATCH", "0"),
            (FullBarrier, |g| g.draw_batch_full_barrier = !g.draw_batch_full_barrier, "VK_DRAW_BATCH_FULL_BARRIER", "*"),
            (NativeMeshes, |g| g.native_meshes = false, "SONIC4_NATIVE_DRAW", "0"),
            (DirectPresent, |g| g.direct_present = false, "PS3RECOMP_VK_DIRECT_PRESENT", "0"),
            (GuestShaders, |g| g.guest_shader_programs = false, "PS3RECOMP_VK_GUEST_PROGRAMS", "0"),
            (FpsLog, |g| g.fps_logging = !g.fps_logging, "PS3RECOMP_VK_FPS", "*"),
            (PipelineCache, |g| g.pipeline_cache_enabled = false, "PS3RECOMP_VK_PIPELINE_CACHE", NO_CACHE),
            (AntiAliasing, |g| g.anti_aliasing = AntiAliasingSetting::Msaa8x, "PS3RECOMP_VK_MSAA", "8"),
            (ShaderMode, |g| g.shader_mode = Rpcs3ShaderMode::Sync, "PS3RECOMP_VK_SHADER_MODE", "sync"),
            (ShaderWorkers, |g| g.shader_workers = 3, "PS3RECOMP_VK_SHADER_WORKERS", "3"),
            (ShaderQuality, |g| g.shader_quality = Rpcs3ShaderQuality::Low, "PS3RECOMP_VK_SHADER_QUALITY", "low"),
            (Wcb, |g| g.write_color_buffers = true, "PS3RECOMP_RSX_WCB", "1"),
            (Wdb, |g| g.write_depth_buffer = true, "PS3RECOMP_RSX_WDB", "1"),
            (Rcb, |g| g.read_color_buffers = true, "PS3RECOMP_RSX_RCB", "1"),
            (Rdb, |g| g.read_depth_buffer = true, "PS3RECOMP_RSX_RDB", "1"),
            (Strict, |g| g.strict_rendering_mode = true, "PS3RECOMP_RSX_STRICT", "1"),
            (RsxMt, |g| g.multithreaded_rsx = true, "PS3RECOMP_RSX_MT", "1"),
        ];
        // Vulkan is the renderer of the file; ZCull and the window have nothing to send to it.
        for opt in crate::graphics_options::ALL {
            let elsewhere = matches!(opt, Renderer | DisplayMode | Ultrawide | ZCull);
            assert_ne!(cases.iter().any(|c| c.0 == opt), elsewhere, "{opt:?}");
        }
        let dir = std::env::temp_dir().join(format!("sonic4-options-{}", std::process::id()));
        let file = dir.join("launcher_config.toml");
        let sent = |config: &LauncherConfig, key: &str| {
            let settings = Settings {
                live_file: None,
                menu_file: None,
                graphics: &config.global_graphics,
                audio: &config.global_audio,
                input: &config.global_input,
                achievements: &config.achievements,
                language: "en",
                trophy_supplement: None,
                localization: &[],
            };
            entries(&settings).into_iter().find(|(k, _)| *k == key).map(|(_, v)| v)
        };
        for (opt, change, key, expected) in cases {
            let mut config = LauncherConfig::default();
            config.global_graphics.backend = GraphicsBackendChoice::Vulkan;
            let before = sent(&config, key);
            change(&mut config.global_graphics);
            config.save_atomic(&file).unwrap();
            let (again, warning) = LauncherConfig::load_or_default(&file);
            assert!(warning.is_none(), "{opt:?}: {warning:?}");
            let after = sent(&again, key);
            assert_ne!(before, after, "{opt:?} changes nothing");
            if expected != "*" {
                assert_eq!(after.as_deref(), Some(expected), "{opt:?}");
            }
        }
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn old_gles_file_loses_every_opengl_line_and_keeps_overrides() {
        let old = "PS3RECOMP_GRAPHICS_BACKEND=gles\nPS3RECOMP_GL_WIDTH=1280\nPS3RECOMP_GLES_CACHE=/x\nPS3RECOMP_VK_PIPELINE_CACHE=1\nPAD_REPLAY=/sdcard/a\n";
        let new = lines(old, |_, _| {});
        assert!(new.iter().all(|l| !l.contains("GLES") && !l.contains("gles")));
        assert!(new.iter().all(|l| !l.starts_with("PS3RECOMP_GL_")));
        assert!(new.iter().all(|l| !l.starts_with("PS3RECOMP_VK_PIPELINE_CACHE")));
        assert!(new.contains(&"PAD_REPLAY=/sdcard/a".to_string()));
    }

    #[test]
    fn language_variables_are_managed_and_replaced() {
        for key in sonic4_l10n::ENVIRONMENT {
            assert!(MANAGED.contains(&key), "{key} would survive a language change");
        }
        let new = lines("PS3_LANG=de\nSONIC4_LANG=ko\nSONIC4_L10N_PATCH=/old/ko.s4lp\n", |_, _| {});
        assert!(new.contains(&"PS3_LANG=es".to_string()));
        assert!(new.contains(&"SONIC4_LANG=pt-BR".to_string()));
        assert!(!new.iter().any(|l| l.contains("ko") || l == "PS3_LANG=de"));
    }

    /// Off is a missing variable: the line of an earlier start may not stay.
    #[test]
    fn a_move_turned_off_leaves_the_file() {
        let old = "SONIC4_DROP_DASH=jump\nSONIC4_PEEL_OUT=1\nSONIC4_RUN_STYLE=always\nSONIC4_SUPER_MUSIC=stage\nSONIC4_PHYSICS=mania\n";
        let on = lines(old, |_, _| {});
        assert!(on.contains(&"SONIC4_DROP_DASH=square".to_string()) && on.contains(&"SONIC4_PEEL_OUT=1".to_string()) && on.contains(&"SONIC4_RUN_STYLE=top".to_string()), "{on:?}");
        assert!(!on.iter().any(|l| l.contains("SUPER_MUSIC") || l.contains("jump") || l.contains("always") || l.contains("PHYSICS")), "{on:?}");
        let mut input = InputConfig::default();
        input.gameplay = crate::gameplay::GameplayConfig::original();
        let off = lines_with(old, &input, |_, _| {});
        assert!(!off.iter().any(|l| l.contains("DROP_DASH") || l.contains("PEEL_OUT") || l.contains("RUN_STYLE") || l.contains("SUPER_MUSIC")), "{off:?}");
    }

    #[test]
    fn every_graphics_variable_is_managed() {
        for (key, _) in crate::graphics_options::variables(&GraphicsConfig::default()) {
            assert!(MANAGED.contains(&key), "{key} would be written twice");
        }
    }

    #[test]
    fn fps_limit_reaches_the_runtime() {
        assert!(lines("", |_, _| {}).iter().any(|l| l == "PS3RECOMP_FPS_LIMIT=60"));
        for fps in [0, 75, 90, 120, 144, 165, 240] {
            let line = format!("PS3RECOMP_FPS_LIMIT={fps}");
            assert!(lines("", |g, _| g.fps_limit = fps).contains(&line), "{line}");
        }
    }

    #[test]
    fn ultrawide_choice_reaches_the_runtime() {
        let has = |on: bool, line: &str| {
            lines("", |g, _| g.ultrawide = on).iter().any(|l| l == line)
        };
        assert!(has(true, "PS3RECOMP_ASPECT_RATIO=auto"));
        assert!(has(false, "PS3RECOMP_ASPECT_RATIO=16:9"));
    }

    #[test]
    fn settings_reach_the_renderer_and_rewriting_does_not_duplicate() {
        let first = lines("", |g, a| {
            g.height = 720;
            g.scene_resolution = SceneResolution::Native;
            g.anisotropic_filter = 8;
            g.pipeline_cache_enabled = false;
            a.muted = true;
        });
        for expected in [
            "RSX_VK_TARGET_RES=720",
            "RSX_VK_OFFSCREEN_RES=native",
            "PS3RECOMP_VK_ANISO=8",
            "PS3RECOMP_VK_PIPELINE_CACHE=/dev/null",
            "PS3_MUTE=1",
        ] {
            assert!(first.iter().any(|l| l == expected), "{expected} missing");
        }
        let second = lines(&first.join("\n"), |_, _| {});
        let mut keys: Vec<_> = second.iter().map(|l| l.split('=').next().unwrap()).collect();
        let total = keys.len();
        keys.sort();
        keys.dedup();
        assert_eq!(keys.len(), total);
        assert!(!second.iter().any(|l| l.starts_with("PS3_MUTE")), "presence flags must go away");
        assert!(second.iter().any(|l| l == "RSX_VK_TARGET_RES=native"));
    }
}
