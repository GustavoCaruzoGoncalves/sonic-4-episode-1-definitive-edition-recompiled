//! The graphics options every platform shares: what each is called, which variables carry it
//! to the runtime, when a change applies, and why a device may not offer it.
//!
//! The screen (`ui/graphics.rs`), the desktop start (`runtime.rs`) and the settings file of
//! Android and the Switch (`platform/bench_env.rs`) all read this one description. The runtime
//! side is `runtime/common/graphics_settings`. See `docs/GRAPHICS_SETTINGS_PARITY/`.

use crate::config::{AntiAliasingSetting, GraphicsBackendChoice, GraphicsConfig, PresentModeSetting, Rpcs3ShaderQuality};
use crate::hardware::VulkanGpuInfo;
use crate::i18n;
use crate::platform::{HANDHELD, IS_ANDROID, IS_SWITCH};
use std::{fs, io, path::Path};

/// Names the file the runtime looks at again while the game runs.
pub const LIVE_FILE_KEY: &str = "PS3RECOMP_GRAPHICS_CONFIG";
/// What `graphics_settings.c` takes from that file.
const LIVE_KEYS: &[&str] = &[
    "PS3RECOMP_VK_ANISO",
    "PS3RECOMP_VK_OUTPUT_FILTER",
    "RSX_VK_SYNC",
    "VK_DRAW_BATCH_FULL_BARRIER",
    "PS3RECOMP_VK_SHADER_QUALITY",
    "RSX_VK_PRESENT_MODE",
    "PS3RECOMP_VK_FPS",
    "PS3RECOMP_FPS_LIMIT",
    "PS3_FRAME_WAIT",
];
pub const MAX_WORKERS: u32 = 8;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Opt {
    Renderer,
    Gpu,
    Ps3Resolution,
    TargetResolution,
    CustomResolution,
    SceneResolution,
    DisplayMode,
    AspectRatio,
    Ultrawide,
    OutputFilter,
    Anisotropy,
    PresentMode,
    FpsLimit,
    FrameWait,
    GpuSync,
    DrawBatching,
    FullBarrier,
    NativeMeshes,
    DirectPresent,
    GuestShaders,
    FpsLog,
    PipelineCache,
    AntiAliasing,
    ShaderMode,
    ShaderWorkers,
    ShaderQuality,
    Wcb,
    Wdb,
    Rcb,
    Rdb,
    Strict,
    RsxMt,
    ZCull,
}

pub const ALL: [Opt; 33] = {
    use Opt::*;
    [
        Renderer, Gpu, Ps3Resolution, TargetResolution, CustomResolution, SceneResolution, DisplayMode, AspectRatio,
        Ultrawide, OutputFilter, Anisotropy, PresentMode, FpsLimit, FrameWait, GpuSync, DrawBatching, FullBarrier,
        NativeMeshes, DirectPresent, GuestShaders, FpsLog, PipelineCache, AntiAliasing, ShaderMode, ShaderWorkers, ShaderQuality, Wcb,
        Wdb, Rcb, Rdb, Strict, RsxMt, ZCull,
    ]
};

impl Opt {
    /// Name in the locale files (`graphics.<key>`).
    pub fn key(self) -> &'static str {
        use Opt::*;
        match self {
            Renderer => "renderer",
            Gpu => "vk_gpu",
            Ps3Resolution => "ps3_res",
            TargetResolution => "target_res",
            CustomResolution => "custom_res",
            SceneResolution => "scene_res",
            DisplayMode => "display_mode",
            AspectRatio => "aspect",
            Ultrawide => "ultrawide",
            OutputFilter => "filter",
            Anisotropy => "aniso",
            PresentMode => "present_mode",
            FpsLimit => "fps_limit",
            FrameWait => "frame_wait",
            GpuSync => "gpu_sync",
            DrawBatching => "draw_batch",
            FullBarrier => "full_barrier",
            NativeMeshes => "native_meshes",
            DirectPresent => "direct_present",
            GuestShaders => "guest_shaders",
            FpsLog => "fps_log",
            PipelineCache => "pipeline_cache",
            AntiAliasing => "aa",
            ShaderMode => "shader_mode",
            ShaderWorkers => "shader_workers",
            ShaderQuality => "shader_quality",
            Wcb => "wcb",
            Wdb => "wdb",
            Rcb => "rcb",
            Rdb => "rdb",
            Strict => "strict",
            RsxMt => "rsx_mt",
            ZCull => "zcull",
        }
    }

    pub fn label(self) -> String {
        let label = i18n::t(&format!("graphics.{}", self.key()));
        label.trim_end_matches([':', ' ', '\u{ff1a}']).to_string()
    }

    /// The name the renderer uses in its `[graphics] option=` lines.
    fn from_report(name: &str) -> Option<Opt> {
        Some(match name {
            "anisotropy" => Opt::Anisotropy,
            "gpu_sync" => Opt::GpuSync,
            "full_barrier" => Opt::FullBarrier,
            "shader_quality" => Opt::ShaderQuality,
            "strict" => Opt::Strict,
            "msaa" => Opt::AntiAliasing,
            "present_mode" => Opt::PresentMode,
            "shader_async" => Opt::ShaderMode,
            "shader_workers" => Opt::ShaderWorkers,
            "video_out" => Opt::Ps3Resolution,
            _ => return None,
        })
    }

    /// True when a running game takes the change. The Switch closes the launcher to start the
    /// game, and only Vulkan looks at its own options again.
    pub fn applies_live(self, g: &GraphicsConfig) -> bool {
        use Opt::*;
        if IS_SWITCH {
            return false;
        }
        match self {
            FpsLimit | FrameWait => true,
            OutputFilter | Anisotropy | PresentMode | GpuSync | FullBarrier | FpsLog => !uses_opengl(g),
            _ => false,
        }
    }

    /// Why this device cannot use the option at all; `None` when it can.
    pub fn unavailable(self, g: &GraphicsConfig) -> Option<String> {
        use Opt::*;
        let opengl = uses_opengl(g);
        let key = match self {
            DisplayMode if HANDHELD => "graphics.na_fullscreen",
            ZCull => "graphics.zcull_na",
            ShaderMode | ShaderWorkers | RsxMt if IS_SWITCH => "switch.slower",
            ShaderWorkers if g.shader_mode.env_value() == "sync" => "graphics.shader_workers_sync",
            Ultrawide if g.aspect_ratio != crate::config::AspectRatioSetting::Auto => "graphics.ultrawide_auto",
            Gpu if opengl => "graphics.vk_gpu_hint",
            GpuSync if opengl => "graphics.gpu_sync_gl",
            DrawBatching if opengl => "graphics.draw_batch_gl",
            FullBarrier if opengl => "graphics.full_barrier_gl",
            DirectPresent if opengl => "graphics.direct_present_gl",
            PipelineCache if opengl => "graphics.pipeline_cache_gl",
            RsxMt if opengl => "graphics.rsx_mt_gl",
            ShaderWorkers if opengl => "graphics.shader_workers_gl",
            GuestShaders if IS_SWITCH => "switch.always_on",
            _ => return None,
        };
        Some(i18n::t(key))
    }
}

pub fn uses_opengl(g: &GraphicsConfig) -> bool {
    g.backend != GraphicsBackendChoice::Vulkan
}

/// What the GPU and the display can do, from the driver and from what the renderer reported
/// the last time it ran. Unknown is allowed: the renderer checks again and says what it used.
#[derive(Debug, Clone, Default)]
pub struct Capabilities {
    gpu: Option<VulkanGpuInfo>,
    session: Session,
}

/// The `[graphics]` lines of the last session.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct Session {
    pub used: Vec<Used>,
    /// FIFO, mailbox, immediate.
    present: Option<[bool; 3]>,
    /// 2, 4 and 8 samples.
    msaa: Option<[bool; 3]>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Used {
    pub option: Opt,
    pub requested: i64,
    pub applied: i64,
    pub reason: String,
}

impl Used {
    /// The renderer's reason in the player's language; one this list lacks stays as reported.
    pub fn why(&self) -> String {
        let key = match self.reason.as_str() {
            "strict rendering mode" => "graphics.why_strict",
            "this GPU has fewer samples" => "graphics.why_samples",
            "not offered by this display surface" => "graphics.why_surface",
            "this GPU has no anisotropic filtering" => "graphics.why_aniso",
            "sharper textures only: this GPU has no per-sample shading" => "graphics.why_ultra_gpu",
            "sharper textures only: per-sample shading needs anti-aliasing" => "graphics.why_ultra_aa",
            r if r.contains("thread could") => "graphics.why_threads",
            other => return other.to_string(),
        };
        i18n::t(key)
    }

    /// A reported number in the words of the menu.
    pub fn text(&self, value: i64) -> String {
        match (self.option, value) {
            (Opt::PresentMode, 0) => PresentModeSetting::Fifo.label_pt(),
            (Opt::PresentMode, 1) => PresentModeSetting::Mailbox.label_pt(),
            (Opt::PresentMode, 2) => PresentModeSetting::Immediate.label_pt(),
            (Opt::ShaderQuality, 0) => Rpcs3ShaderQuality::Auto.label_pt(),
            (Opt::ShaderQuality, 1) => Rpcs3ShaderQuality::Low.label_pt(),
            (Opt::ShaderQuality, 2) => Rpcs3ShaderQuality::High.label_pt(),
            (Opt::ShaderQuality, 3) => Rpcs3ShaderQuality::Ultra.label_pt(),
            (Opt::GpuSync | Opt::FullBarrier | Opt::Strict | Opt::ShaderMode, 0) => i18n::t("hardware.no"),
            (Opt::GpuSync | Opt::FullBarrier | Opt::Strict | Opt::ShaderMode, _) => i18n::t("hardware.yes"),
            (Opt::Anisotropy | Opt::AntiAliasing, n) => format!("{n}×"),
            (Opt::Ps3Resolution, n) => format!("{n}p"),
            (_, n) => n.to_string(),
        }
    }
}

impl Session {
    pub fn parse<'a>(lines: impl IntoIterator<Item = &'a str>) -> Self {
        let mut out = Self::default();
        for line in lines {
            let Some((_, body)) = line.split_once("[graphics] ") else { continue };
            let value = |key: &str| {
                body.split_whitespace().find_map(|w| w.strip_prefix(key).and_then(|w| w.strip_prefix('=')))
            };
            let three = |keys: [&str; 3]| keys.map(|k| value(k) == Some("1"));
            if body.starts_with("present_modes ") {
                out.present = Some(three(["fifo", "mailbox", "immediate"]));
            } else if body.starts_with("msaa_modes ") {
                out.msaa = Some(three(["2", "4", "8"]));
            } else if let Some(option) = value("option").and_then(Opt::from_report) {
                let number = |key| value(key).and_then(|v| v.parse().ok());
                let (Some(requested), Some(applied)) = (number("requested"), number("applied")) else { continue };
                let reason = body.split_once("reason=").map_or("", |(_, r)| r).trim();
                let reason = if reason == "ok" { "" } else { reason }.to_string();
                out.used.retain(|u| u.option != option);
                out.used.push(Used { option, requested, applied, reason });
            }
        }
        out
    }
}

impl Capabilities {
    pub fn new(gpu: Option<VulkanGpuInfo>, session: Session) -> Self {
        Self { gpu, session }
    }

    pub fn gpu(&self) -> Option<&VulkanGpuInfo> {
        self.gpu.as_ref()
    }

    pub fn session(&self) -> &Session {
        &self.session
    }

    pub fn msaa(&self, setting: AntiAliasingSetting) -> bool {
        let samples = setting.sample_count();
        if samples <= 1 {
            return true;
        }
        match (&self.session.msaa, &self.gpu) {
            (Some(m), _) => m[(samples.trailing_zeros() - 1) as usize],
            (None, Some(gpu)) => gpu.supports_msaa(samples),
            _ => true,
        }
    }

    pub fn aniso(&self, level: u32) -> bool {
        self.gpu.as_ref().is_none_or(|gpu| gpu.supports_aniso(level))
    }

    /// Ultra shades every sample, which is a feature of its own.
    pub fn quality(&self, quality: Rpcs3ShaderQuality) -> bool {
        quality != Rpcs3ShaderQuality::Ultra || self.gpu.as_ref().is_none_or(|gpu| gpu.sample_rate_shading)
    }

    pub fn present(&self, mode: PresentModeSetting) -> bool {
        self.session.present.is_none_or(|[fifo, mailbox, immediate]| match mode {
            PresentModeSetting::Fifo => fifo,
            PresentModeSetting::Mailbox => mailbox,
            PresentModeSetting::Immediate => immediate,
        })
    }

    pub fn present_known(&self) -> bool {
        self.session.present.is_some()
    }
}

fn flag(on: bool) -> String {
    if on { "1" } else { "0" }.to_string()
}

/// The variables that mean the same on every platform. The desktop adds window sizes and the
/// OpenGL names; Android and the Switch add their target sizes.
pub fn variables(g: &GraphicsConfig) -> Vec<(&'static str, String)> {
    let aniso = if g.anisotropic_filter >= 2 { g.anisotropic_filter.to_string() } else { "auto".into() };
    vec![
        ("PS3RECOMP_ASPECT_RATIO", g.aspect_env_value().into()),
        ("PS3RECOMP_FPS_LIMIT", g.fps_limit.to_string()),
        ("PS3_FRAME_WAIT", g.frame_wait_ms.to_string()),
        ("PS3RECOMP_VK_OUTPUT_FILTER", g.output_filter.env_value().into()),
        ("PS3RECOMP_VK_ANISO", aniso),
        ("PS3RECOMP_VK_DIRECT_PRESENT", flag(g.direct_present)),
        ("PS3RECOMP_VK_FPS", flag(g.fps_logging)),
        ("PS3RECOMP_VK_GUEST_PROGRAMS", flag(g.guest_shader_programs || IS_SWITCH)),
        ("RSX_VK_PRESENT_MODE", g.present_mode.env_value().into()),
        ("RSX_VK_SYNC", flag(g.gpu_sync_strict)),
        ("VK_DRAW_BATCH", flag(g.draw_batching)),
        ("VK_DRAW_BATCH_FULL_BARRIER", flag(g.draw_batch_full_barrier)),
        ("SONIC4_NATIVE_DRAW", flag(g.native_meshes)),
        ("PS3_VIDEO_RES", video_out(g).into()),
        ("PS3RECOMP_VK_MSAA", g.anti_aliasing.env_value().into()),
        ("PS3RECOMP_VK_SHADER_MODE", g.shader_mode.env_value().into()),
        ("PS3RECOMP_VK_SHADER_WORKERS", g.shader_workers.to_string()),
        ("PS3RECOMP_VK_SHADER_QUALITY", g.shader_quality.env_value().into()),
        ("PS3RECOMP_RSX_WCB", flag(g.write_color_buffers)),
        ("PS3RECOMP_RSX_WDB", flag(g.write_depth_buffer)),
        ("PS3RECOMP_RSX_RCB", flag(g.read_color_buffers)),
        ("PS3RECOMP_RSX_RDB", flag(g.read_depth_buffer)),
        ("PS3RECOMP_RSX_STRICT", flag(g.strict_rendering_mode)),
        ("PS3RECOMP_RSX_MT", flag(g.multithreaded_rsx)),
    ]
}

/// "Automatic" follows the size of the picture on the desktop. Phones and the Switch keep the
/// 720p the game was tested with there; their picture has its own size setting.
fn video_out(g: &GraphicsConfig) -> &'static str {
    g.ps3_video_res.env_value().unwrap_or(if !HANDHELD && g.height >= 1080 { "1080p" } else { "720p" })
}

/// `existing` with the options that can change during the game brought up to date and every
/// other line as it was.
pub fn render_live(existing: &str, g: &GraphicsConfig) -> String {
    let mut out = String::new();
    for line in existing.lines() {
        let key = line.split('=').next().unwrap_or("").trim();
        if !line.trim().is_empty() && !LIVE_KEYS.contains(&key) {
            out.push_str(line);
            out.push('\n');
        }
    }
    for (key, value) in live_variables(g) {
        out.push_str(&format!("{key}={value}\n"));
    }
    out
}

/// The options that a running game looks at again, as the live file has them.
pub fn live_variables(g: &GraphicsConfig) -> impl Iterator<Item = (&'static str, String)> {
    variables(g).into_iter().filter(|(k, _)| LIVE_KEYS.contains(k))
}

/// Hands the options that can change to a running game. On Android the file is the one the
/// game starts from, so it is only updated once there is one.
pub fn write_live(path: &Path, g: &GraphicsConfig) -> io::Result<()> {
    if IS_SWITCH {
        return Ok(());
    }
    let existing = match fs::read_to_string(path) {
        Ok(text) => text,
        Err(_) if IS_ANDROID => return Ok(()),
        Err(_) => String::new(),
    };
    if let Some(dir) = path.parent() {
        fs::create_dir_all(dir)?;
    }
    let tmp = path.with_extension("live.tmp");
    fs::write(&tmp, render_live(&existing, g))?;
    fs::rename(tmp, path)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::config::Rpcs3ShaderMode;

    /// Every reason the renderers give has a translation.
    #[test]
    fn the_renderers_reasons_are_translated() {
        let root = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../runtime");
        let mut seen = 0;
        for system in ["android", "linux", "windows"] {
            let file = root.join(system).join("ps3-native/external/ps3recomp/libs/video/rsx_vulkan_backend.c");
            let Ok(text) = std::fs::read_to_string(file) else { continue };
            for call in text.split("gfx_report(\"").skip(1) {
                let call = call.split(");").next().unwrap();
                for reason in call.split('"').skip(2).step_by(2).filter(|r| r.contains(' ')) {
                    let used = Used { option: Opt::Strict, requested: 0, applied: 0, reason: reason.to_string() };
                    assert_ne!(used.why(), reason, "{system}");
                    seen += 1;
                }
            }
        }
        assert!(seen > 10, "{seen}");
    }

    #[test]
    fn every_option_has_a_name_in_every_language() {
        for lang in ["en", "pt-BR", "pt-PT", "es", "fr", "de", "it", "ja", "ko", "zh-CN", "zh-TW", "ru", "nl", "pl", "tr", "uk"] {
            let file = format!("{}/locales/{lang}.json", env!("CARGO_MANIFEST_DIR"));
            let text: serde_json::Value = serde_json::from_str(&fs::read_to_string(file).unwrap()).unwrap();
            for option in ALL {
                assert!(text.get(format!("graphics.{}", option.key())).is_some(), "{lang}: {}", option.key());
            }
        }
    }

    /// The runtime reads exactly these names; a typing mistake would make an option do nothing.
    #[test]
    fn variables_are_read_by_the_shared_runtime_code_or_a_renderer() {
        let root = format!("{}/../runtime", env!("CARGO_MANIFEST_DIR"));
        let read = |p: &str| fs::read_to_string(format!("{root}/{p}")).unwrap_or_default();
        let sources: String = [
            "common/graphics_settings/graphics_settings.c",
            "common/frame_timing/frame_clock.c",
            "common/ultrawide/display_layout.c",
            "common/ultrawide/ultrawide.c",
            "common/native_renderer/nr_list.c",
            "linux/ps3-native/external/ps3recomp/libs/video/rsx_vulkan_backend.c",
            "linux/ps3-native/external/ps3recomp/libs/video/rsx_draw_engine.c",
            "linux/ps3-native/external/ps3recomp/libs/video/rsx_present_thread.h",
        ]
        .map(read)
        .concat();
        for (key, _) in variables(&GraphicsConfig::default()) {
            assert!(sources.contains(&format!("\"{key}\"")), "{key} is not read by the runtime");
        }
        for key in LIVE_KEYS {
            assert!(variables(&GraphicsConfig::default()).iter().any(|(k, _)| k == key), "{key} is never written");
        }
    }

    #[test]
    fn a_change_reaches_its_variable() {
        let value = |change: &dyn Fn(&mut GraphicsConfig), key: &str| {
            let mut g = GraphicsConfig::default();
            change(&mut g);
            variables(&g).into_iter().find(|(k, _)| *k == key).unwrap().1
        };
        assert_eq!(value(&|g| g.anti_aliasing = AntiAliasingSetting::Msaa4x, "PS3RECOMP_VK_MSAA"), "4");
        assert_eq!(value(&|g| g.shader_mode = Rpcs3ShaderMode::Sync, "PS3RECOMP_VK_SHADER_MODE"), "sync");
        assert_eq!(value(&|g| g.shader_workers = 3, "PS3RECOMP_VK_SHADER_WORKERS"), "3");
        assert_eq!(value(&|g| g.frame_wait_ms = 7, "PS3_FRAME_WAIT"), "7");
        assert_eq!(value(&|g| g.read_depth_buffer = true, "PS3RECOMP_RSX_RDB"), "1");
        assert_eq!(value(&|g| g.anisotropic_filter = 0, "PS3RECOMP_VK_ANISO"), "auto");
    }

    #[test]
    fn the_live_file_changes_only_live_options() {
        let mut g = GraphicsConfig::default();
        g.fps_limit = 30;
        g.anti_aliasing = AntiAliasingSetting::Msaa8x;
        let text = render_live("PAD_REPLAY=/x\nPS3RECOMP_FPS_LIMIT=60\nPS3RECOMP_VK_MSAA=0\n", &g);
        assert!(text.contains("PAD_REPLAY=/x\n") && text.contains("PS3RECOMP_VK_MSAA=0\n"));
        assert_eq!(text.matches("PS3RECOMP_FPS_LIMIT=").count(), 1);
        assert!(text.contains("PS3RECOMP_FPS_LIMIT=30\n"));
        assert_eq!(render_live(&text, &g).lines().count(), text.lines().count());
    }

    #[test]
    fn the_last_session_decides_what_is_offered() {
        let log = "x\n[graphics] msaa_modes 2=1 4=1 8=0\n[graphics] present_modes fifo=1 mailbox=0 immediate=1\n\
                   [graphics] option=msaa requested=8 applied=4 reason=not supported by this GPU\n\
                   [graphics] option=present_mode requested=0 applied=0 reason=ok\n\
                   [graphics] option=present_mode requested=1 applied=0 reason=not offered by this display surface\n";
        let caps = Capabilities::new(None, Session::parse(log.lines()));
        assert!(caps.msaa(AntiAliasingSetting::Msaa4x) && !caps.msaa(AntiAliasingSetting::Msaa8x));
        assert!(caps.present(PresentModeSetting::Immediate) && !caps.present(PresentModeSetting::Mailbox));
        let used = &caps.session().used;
        assert_eq!(used.len(), 2);
        assert_eq!((used[0].requested, used[0].applied), (8, 4));
        assert_eq!(used[1].reason, "not offered by this display surface");
        // Nothing known: everything is offered and the renderer decides.
        assert!(Capabilities::default().present(PresentModeSetting::Mailbox));
    }
}
