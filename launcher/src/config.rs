use crate::catalog::InstalledGameRecord;
use crate::paths::AppPaths;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};

pub const CONFIG_SCHEMA_VERSION: u32 = 1;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum DisplayMode {
    Windowed,
    BorderlessFullscreen,
}

impl DisplayMode {
    pub fn label_pt(self) -> String {
        match self {
            Self::Windowed => crate::i18n::t("display.windowed"),
            Self::BorderlessFullscreen => crate::i18n::t("display.borderless"),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum PresentModeSetting {
    Mailbox,
    Fifo,
    Immediate,
}

impl PresentModeSetting {
    pub fn label_pt(self) -> String {
        match self {
            Self::Mailbox => crate::i18n::t("present.mailbox"),
            Self::Fifo => crate::i18n::t("present.fifo"),
            Self::Immediate => crate::i18n::t("present.immediate"),
        }
    }

    pub fn env_value(self) -> &'static str {
        match self {
            Self::Mailbox => "mailbox",
            Self::Fifo => "fifo",
            Self::Immediate => "immediate",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum GraphicsBackendChoice {
    Vulkan,
    OpenGL,
}

impl GraphicsBackendChoice {
    pub fn label(self) -> String {
        match self {
            Self::Vulkan => crate::i18n::t("backend.vulkan"),
            Self::OpenGL => crate::i18n::t("backend.opengl"),
        }
    }

    pub fn env_value(self) -> &'static str {
        match self {
            Self::Vulkan => "vulkan",
            Self::OpenGL => "opengl",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum GraphicsPreset {
    Performance,
    Balanced,
    Quality,
    Ultra,
    Custom,
}

impl GraphicsPreset {
    pub fn label_pt(self) -> String {
        match self {
            Self::Performance => crate::i18n::t("preset.performance"),
            Self::Balanced => crate::i18n::t("preset.balanced"),
            Self::Quality => crate::i18n::t("preset.quality"),
            Self::Ultra => crate::i18n::t("preset.ultra"),
            Self::Custom => crate::i18n::t("preset.custom"),
        }
    }

    #[allow(dead_code)]
    pub fn description(self) -> &'static str {
        match self {
            Self::Performance => {
                "1280×720, Mailbox, async GPU (RSX_VK_SYNC=0), Direct Present ON, Full Barrier OFF"
            }
            Self::Balanced => {
                "1920×1080, Mailbox, async GPU (RSX_VK_SYNC=0), Direct Present ON, Full Barrier OFF"
            }
            Self::Quality => {
                "2560×1440, FIFO (strict VSync), async GPU, Direct Present ON, Pipeline Cache ON"
            }
            Self::Ultra => {
                "3840×2160 Borderless, FIFO (strict VSync), strict sync (RSX_VK_SYNC=1), Full Barrier ON"
            }
            Self::Custom => "Manual settings adjusted individually by the user",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum EnterButton {
    Cross,
    Circle,
}

impl EnterButton {
    pub fn env_value(self) -> &'static str {
        match self {
            Self::Cross => "cross",
            Self::Circle => "circle",
        }
    }

    pub fn label_pt(self) -> String {
        match self {
            Self::Cross => crate::i18n::t("enter.cross"),
            Self::Circle => crate::i18n::t("enter.circle"),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Ps3VideoResolution {
    Auto,
    P720,
    P1080,
}

impl Default for Ps3VideoResolution {
    fn default() -> Self {
        Self::Auto
    }
}

impl Ps3VideoResolution {
    pub fn label_pt(self) -> String {
        match self {
            Self::Auto => crate::i18n::t("video.auto"),
            Self::P720 => crate::i18n::t("video.720"),
            Self::P1080 => crate::i18n::t("video.1080"),
        }
    }

    pub fn env_value(self) -> Option<&'static str> {
        match self {
            Self::Auto => None,
            Self::P720 => Some("720p"),
            Self::P1080 => Some("1080p"),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum AspectRatioSetting {
    Auto,
    Ratio16x9,
    Ratio4x3,
    Stretch,
}

impl Default for AspectRatioSetting {
    fn default() -> Self {
        Self::Auto
    }
}

impl AspectRatioSetting {
    pub fn label_pt(self) -> String {
        match self {
            Self::Auto => crate::i18n::t("aspect.auto"),
            Self::Ratio16x9 => crate::i18n::t("aspect.16x9"),
            Self::Ratio4x3 => crate::i18n::t("aspect.4x3"),
            Self::Stretch => crate::i18n::t("aspect.stretch"),
        }
    }

    pub fn env_value(self) -> &'static str {
        match self {
            Self::Auto => "auto",
            Self::Ratio16x9 => "16:9",
            Self::Ratio4x3 => "4:3",
            Self::Stretch => "stretch",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum OutputScalingFilter {
    Bilinear,
    Nearest,
}

impl Default for OutputScalingFilter {
    fn default() -> Self {
        Self::Bilinear
    }
}

impl OutputScalingFilter {
    pub fn label_pt(self) -> String {
        match self {
            Self::Bilinear => crate::i18n::t("filter.bilinear"),
            Self::Nearest => crate::i18n::t("filter.nearest"),
        }
    }

    pub fn env_value(self) -> &'static str {
        match self {
            Self::Bilinear => "linear",
            Self::Nearest => "nearest",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum AntiAliasingSetting {
    Disabled,
    Auto,
    Msaa2x,
    Msaa4x,
    Msaa8x,
    Fxaa,
}

impl Default for AntiAliasingSetting {
    fn default() -> Self {
        Self::Disabled
    }
}

impl AntiAliasingSetting {
    pub fn label_pt(self) -> String {
        match self {
            Self::Disabled => crate::i18n::t("aa.off"),
            Self::Auto => crate::i18n::t("aa.auto"),
            Self::Msaa2x => crate::i18n::t("aa.msaa2"),
            Self::Msaa4x => crate::i18n::t("aa.msaa4"),
            Self::Msaa8x => crate::i18n::t("aa.msaa8"),
            Self::Fxaa => crate::i18n::t("aa.fxaa"),
        }
    }

    pub fn env_value(self) -> &'static str {
        match self {
            Self::Disabled => "0",
            Self::Auto => "auto",
            Self::Msaa2x => "2",
            Self::Msaa4x => "4",
            Self::Msaa8x => "8",
            Self::Fxaa => "0",
        }
    }

    pub fn sample_count(self) -> u32 {
        match self {
            Self::Msaa2x => 2,
            Self::Msaa4x => 4,
            Self::Msaa8x => 8,
            Self::Disabled | Self::Auto | Self::Fxaa => 1,
        }
    }

    pub fn is_supported(self) -> bool {
        !matches!(self, Self::Fxaa)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Rpcs3ShaderMode {
    Sync,
    AsyncMultiThreaded,
    AsyncLegacy,
    InterpreterOnly,
}

impl Default for Rpcs3ShaderMode {
    fn default() -> Self {
        Self::AsyncMultiThreaded
    }
}

impl Rpcs3ShaderMode {
    pub fn label_pt(self) -> String {
        match self {
            Self::Sync => crate::i18n::t("shader.sync"),
            Self::AsyncMultiThreaded => crate::i18n::t("shader.async"),
            Self::AsyncLegacy => crate::i18n::t("shader.async_legacy"),
            Self::InterpreterOnly => crate::i18n::t("shader.interpreter"),
        }
    }

    pub fn env_value(self) -> &'static str {
        match self {
            Self::Sync => "sync",
            Self::AsyncMultiThreaded => "async",
            Self::AsyncLegacy => "async",
            Self::InterpreterOnly => "sync",
        }
    }

    pub fn is_supported(self) -> bool {
        matches!(self, Self::Sync | Self::AsyncMultiThreaded)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Rpcs3ShaderQuality {
    Auto,
    Low,
    High,
    Ultra,
}

impl Default for Rpcs3ShaderQuality {
    fn default() -> Self {
        Self::Auto
    }
}

impl Rpcs3ShaderQuality {
    pub fn label_pt(self) -> String {
        match self {
            Self::Auto => crate::i18n::t("shaderq.auto"),
            Self::Low => crate::i18n::t("shaderq.low"),
            Self::High => crate::i18n::t("shaderq.high"),
            Self::Ultra => crate::i18n::t("shaderq.ultra"),
        }
    }

    pub fn env_value(self) -> &'static str {
        match self {
            Self::Auto => "auto",
            Self::Low => "low",
            Self::High => "high",
            Self::Ultra => "ultra",
        }
    }
}

/// Real graphics settings connected directly to the Windows Vulkan runtime (`gfxfix` / `rsx_vulkan_backend.c`),
/// plus RPCS3-style advanced toggles (clearly marked when not yet implemented in the renderer).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct GraphicsConfig {
    pub preset: GraphicsPreset,
    pub backend: GraphicsBackendChoice,
    pub display_mode: DisplayMode,
    pub ps3_video_res: Ps3VideoResolution, // PS3_VIDEO_RES=1080p|720p (or Auto)
    pub width: u32,                        // PS3RECOMP_VK_WIDTH (offscreen + window)
    pub height: u32,                       // PS3RECOMP_VK_HEIGHT (offscreen + window)
    pub aspect_ratio: AspectRatioSetting,  // PS3RECOMP_ASPECT_RATIO=auto|16:9|4:3|stretch
    pub output_filter: OutputScalingFilter, // PS3RECOMP_VK_OUTPUT_FILTER=linear|nearest
    pub anisotropic_filter: u32,           // PS3RECOMP_VK_ANISO=0|2|4|8|16
    pub present_mode: PresentModeSetting,
    pub gpu_sync_strict: bool,          // RSX_VK_SYNC=1|0
    pub draw_batching: bool,            // VK_DRAW_BATCH=1|0
    pub draw_batch_full_barrier: bool,  // VK_DRAW_BATCH_FULL_BARRIER=1|0
    pub direct_present: bool,           // PS3RECOMP_VK_DIRECT_PRESENT=1|0
    pub guest_shader_programs: bool,    // PS3RECOMP_VK_GUEST_PROGRAMS=1|0
    pub pipeline_cache_enabled: bool,   // PS3RECOMP_VK_PIPELINE_CACHE
    pub fps_logging: bool,              // PS3RECOMP_VK_FPS=1|0
    pub vulkan_device_override: String, // PS3RECOMP_VK_DEVICE (empty = Auto discrete GPU)
    pub frame_wait_ms: u32,             // PS3_FRAME_WAIT (0 = native 59.94 Hz pacing)
    // RPCS3-style extended options (not yet supported in backend, preserved in config)
    pub anti_aliasing: AntiAliasingSetting,
    pub shader_mode: Rpcs3ShaderMode,
    pub shader_quality: Rpcs3ShaderQuality,
    pub write_color_buffers: bool,
    pub write_depth_buffer: bool,
    pub read_color_buffers: bool,
    pub read_depth_buffer: bool,
    pub strict_rendering_mode: bool,
    pub multithreaded_rsx: bool,
    pub disable_zcull_occlusion: bool,
}

impl Default for GraphicsConfig {
    fn default() -> Self {
        let mut cfg = Self {
            preset: GraphicsPreset::Balanced,
            backend: GraphicsBackendChoice::Vulkan,
            display_mode: DisplayMode::Windowed,
            ps3_video_res: Ps3VideoResolution::Auto,
            width: 1920,
            height: 1080,
            aspect_ratio: AspectRatioSetting::Auto,
            output_filter: OutputScalingFilter::Bilinear,
            anisotropic_filter: 0,
            present_mode: PresentModeSetting::Mailbox,
            gpu_sync_strict: false,
            draw_batching: true,
            draw_batch_full_barrier: false,
            direct_present: true,
            guest_shader_programs: true,
            pipeline_cache_enabled: true,
            fps_logging: true,
            vulkan_device_override: String::new(),
            frame_wait_ms: 0,
            anti_aliasing: AntiAliasingSetting::Disabled,
            shader_mode: Rpcs3ShaderMode::AsyncMultiThreaded,
            shader_quality: Rpcs3ShaderQuality::Auto,
            write_color_buffers: false,
            write_depth_buffer: false,
            read_color_buffers: false,
            read_depth_buffer: false,
            strict_rendering_mode: false,
            multithreaded_rsx: false,
            disable_zcull_occlusion: false,
        };
        cfg.clamp();
        cfg
    }
}

impl GraphicsConfig {
    pub fn apply_preset(&mut self, preset: GraphicsPreset) {
        self.preset = preset;
        match preset {
            GraphicsPreset::Performance => {
                self.display_mode = DisplayMode::Windowed;
                self.ps3_video_res = Ps3VideoResolution::P720;
                self.width = 1280;
                self.height = 720;
                self.aspect_ratio = AspectRatioSetting::Auto;
                self.output_filter = OutputScalingFilter::Bilinear;
                self.anisotropic_filter = 0;
                self.present_mode = PresentModeSetting::Mailbox;
                self.gpu_sync_strict = false;
                self.draw_batching = true;
                self.draw_batch_full_barrier = false;
                self.direct_present = true;
                self.guest_shader_programs = true;
                self.pipeline_cache_enabled = true;
            }
            GraphicsPreset::Balanced => {
                self.display_mode = DisplayMode::Windowed;
                self.ps3_video_res = Ps3VideoResolution::P1080;
                self.width = 1920;
                self.height = 1080;
                self.aspect_ratio = AspectRatioSetting::Auto;
                self.output_filter = OutputScalingFilter::Bilinear;
                self.anisotropic_filter = 4;
                self.present_mode = PresentModeSetting::Mailbox;
                self.gpu_sync_strict = false;
                self.draw_batching = true;
                self.draw_batch_full_barrier = false;
                self.direct_present = true;
                self.guest_shader_programs = true;
                self.pipeline_cache_enabled = true;
            }
            GraphicsPreset::Quality => {
                self.display_mode = DisplayMode::Windowed;
                self.ps3_video_res = Ps3VideoResolution::P1080;
                self.width = 2560;
                self.height = 1440;
                self.aspect_ratio = AspectRatioSetting::Auto;
                self.output_filter = OutputScalingFilter::Bilinear;
                self.anisotropic_filter = 8;
                self.present_mode = PresentModeSetting::Fifo;
                self.gpu_sync_strict = false;
                self.draw_batching = true;
                self.draw_batch_full_barrier = false;
                self.direct_present = true;
                self.guest_shader_programs = true;
                self.pipeline_cache_enabled = true;
            }
            GraphicsPreset::Ultra => {
                self.display_mode = DisplayMode::BorderlessFullscreen;
                self.ps3_video_res = Ps3VideoResolution::P1080;
                self.width = 3840;
                self.height = 2160;
                self.aspect_ratio = AspectRatioSetting::Auto;
                self.output_filter = OutputScalingFilter::Bilinear;
                self.anisotropic_filter = 16;
                self.present_mode = PresentModeSetting::Fifo;
                self.gpu_sync_strict = true;
                self.draw_batching = true;
                self.draw_batch_full_barrier = true;
                self.direct_present = true;
                self.guest_shader_programs = true;
                self.pipeline_cache_enabled = true;
            }
            GraphicsPreset::Custom => {}
        }
        self.clamp();
    }

    pub fn clamp(&mut self) {
        self.width = self.width.clamp(320, 7680);
        self.height = self.height.clamp(180, 4320);
        self.frame_wait_ms = self.frame_wait_ms.min(100);
        self.anisotropic_filter = match self.anisotropic_filter {
            0 => 0,
            1..=2 => 2,
            3..=4 => 4,
            5..=8 => 8,
            _ => 16,
        };
        // Never allow unsupported options from edited configs to silently claim active state
        if !self.anti_aliasing.is_supported() {
            self.anti_aliasing = AntiAliasingSetting::Disabled;
        }
        if !self.shader_mode.is_supported() {
            self.shader_mode = Rpcs3ShaderMode::AsyncMultiThreaded;
        }
        // Renderer has no GPU ZCull occlusion queries — keep toggle off honestly
        self.disable_zcull_occlusion = false;
    }

    pub fn summary_line(&self) -> String {
        let mut flags = Vec::new();
        if self.multithreaded_rsx {
            flags.push("MT-RSX");
        }
        if self.strict_rendering_mode {
            flags.push("Strict");
        }
        if self.write_color_buffers {
            flags.push("WCB");
        }
        if self.read_color_buffers {
            flags.push("RCB");
        }
        if self.write_depth_buffer {
            flags.push("WDB");
        }
        if self.read_depth_buffer {
            flags.push("RDB");
        }
        let extra = if flags.is_empty() {
            String::new()
        } else {
            format!(" • [{}]", flags.join("+"))
        };
        crate::i18n::tf(
            "config.summary",
            &[
                ("backend", &self.backend.label()),
                ("w", &self.width.to_string()),
                ("h", &self.height.to_string()),
                ("display", &self.display_mode.label_pt()),
                ("present", &self.present_mode.label_pt()),
                (
                    "aa",
                    match self.anti_aliasing {
                        AntiAliasingSetting::Disabled => "off",
                        AntiAliasingSetting::Auto => "auto",
                        AntiAliasingSetting::Msaa2x => "2×",
                        AntiAliasingSetting::Msaa4x => "4×",
                        AntiAliasingSetting::Msaa8x => "8×",
                        AntiAliasingSetting::Fxaa => "off",
                    },
                ),
                ("mode", self.shader_mode.env_value()),
                ("quality", self.shader_quality.env_value()),
                ("extra", &extra),
            ],
        )
    }
}

/// Real audio settings connected to `cellAudio.c`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct AudioConfig {
    pub enabled: bool,           // false -> PS3_NO_AUDIO=1
    pub muted: bool,             // true -> PS3_MUTE=1
    pub buffer_ms: u32,          // PS3_AUDIO_BUF_MS (0 = auto)
    pub downmixer_enabled: bool, // PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1=1
}

impl Default for AudioConfig {
    fn default() -> Self {
        Self {
            enabled: true,
            muted: false,
            buffer_ms: 0,
            downmixer_enabled: true,
        }
    }
}

/// Real input settings connected to `cellPad.c`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct InputConfig {
    pub keyboard_enabled: bool, // false -> PAD_NO_KEYBOARD=1
    pub enter_button: EnterButton,
    pub selected_controller_slot: u32, // 0..3 for test display
}

impl Default for InputConfig {
    fn default() -> Self {
        Self {
            keyboard_enabled: true,
            enter_button: EnterButton::Cross,
            selected_controller_slot: 0,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct WindowPrefs {
    pub width: f32,
    pub height: f32,
}

impl Default for WindowPrefs {
    fn default() -> Self {
        Self {
            width: 1240.0,
            height: 780.0,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PerGameConfig {
    pub graphics: GraphicsConfig,
    pub audio: AudioConfig,
    pub input: InputConfig,
}

impl Default for PerGameConfig {
    fn default() -> Self {
        Self {
            graphics: GraphicsConfig::default(),
            audio: AudioConfig::default(),
            input: InputConfig::default(),
        }
    }
}

fn default_true() -> bool {
    true
}

/// Update-check preferences. Missing keys keep the safe defaults:
/// automatic checks on, prereleases on while the public channel is Beta.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct UpdateSettings {
    #[serde(default = "default_true")]
    pub automatic_checks: bool,
    #[serde(default = "default_true")]
    pub include_prereleases: bool,
    #[serde(default)]
    pub dismissed_tag: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LinuxOverlayConfig {
    /// Preload MangoHud only for the game this launcher starts.
    #[serde(default)]
    pub mangohud: bool,
    /// Optional MangoHud config file. Empty keeps the user's default file.
    #[serde(default)]
    pub mangohud_config: String,
}

impl Default for LinuxOverlayConfig {
    fn default() -> Self {
        Self {
            mangohud: false,
            mangohud_config: String::new(),
        }
    }
}

impl Default for UpdateSettings {
    fn default() -> Self {
        Self {
            automatic_checks: true,
            include_prereleases: true,
            dismissed_tag: None,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct LauncherConfig {
    pub schema_version: u32,
    pub first_launch_completed: bool,
    pub custom_data_dir: Option<String>,
    pub selected_title_id: String,
    pub window: WindowPrefs,
    pub global_graphics: GraphicsConfig,
    pub global_audio: AudioConfig,
    pub global_input: InputConfig,
    pub per_game: BTreeMap<String, PerGameConfig>,
    pub installed_games: BTreeMap<String, InstalledGameRecord>,
    /// Legacy field kept so older configs still load. Import and launch ignore it.
    #[serde(default, skip_serializing)]
    #[allow(dead_code)]
    pub keys_file: Option<String>,
    #[serde(default)]
    pub language: Option<String>,
    #[serde(default)]
    pub update: UpdateSettings,
    #[serde(default)]
    pub linux_overlay: LinuxOverlayConfig,
}

impl Default for LauncherConfig {
    fn default() -> Self {
        Self {
            schema_version: CONFIG_SCHEMA_VERSION,
            first_launch_completed: false,
            custom_data_dir: None,
            selected_title_id: "NPEB00153".to_string(),
            window: WindowPrefs::default(),
            global_graphics: GraphicsConfig::default(),
            global_audio: AudioConfig::default(),
            global_input: InputConfig::default(),
            per_game: BTreeMap::new(),
            installed_games: BTreeMap::new(),
            keys_file: None,
            language: None,
            update: UpdateSettings::default(),
            linux_overlay: LinuxOverlayConfig::default(),
        }
    }
}

impl LauncherConfig {
    pub fn load_or_default(path: &Path) -> (Self, Option<String>) {
        if !path.is_file() {
            return (Self::default(), None);
        }
        match fs::read_to_string(path) {
            Ok(text) => match toml::from_str::<LauncherConfig>(&text) {
                Ok(mut cfg) => {
                    cfg.migrate();
                    cfg.global_graphics.clamp();
                    (cfg, None)
                }
                Err(err) => {
                    // Backup corrupted config so user never loses it silently
                    let backup = path.with_extension("toml.corrupt.bak");
                    let _ = fs::copy(path, &backup);
                    (
                        Self::default(),
                        Some(crate::i18n::tf(
                            "config.corrupt",
                            &[
                                ("path", &backup.display().to_string()),
                                ("err", &err.to_string()),
                            ],
                        )),
                    )
                }
            },
            Err(err) => (
                Self::default(),
                Some(crate::i18n::tf("config.read_fail", &[("err", &err.to_string())])),
            ),
        }
    }

    fn migrate(&mut self) {
        if self.schema_version < CONFIG_SCHEMA_VERSION {
            self.schema_version = CONFIG_SCHEMA_VERSION;
        }
    }

    /// Atomic TOML write via temp file + replace.
    pub fn save_atomic(&self, path: &Path) -> Result<(), String> {
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        }
        let encoded =
            toml::to_string_pretty(self)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        let tmp = path.with_extension("toml.tmp");
        {
            let mut f = fs::File::create(&tmp)
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
            f.write_all(encoded.as_bytes())
                .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
            let _ = f.sync_all();
        }
        if path.exists() {
            let _ = fs::remove_file(path);
        }
        fs::rename(&tmp, path)
            .map_err(|e| crate::i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        Ok(())
    }

    pub fn effective_paths(&self) -> AppPaths {
        if let Ok(hosted) = std::env::var("RECOMPLAUNCHER_DATA") {
            let trimmed = hosted.trim();
            if !trimmed.is_empty() {
                return AppPaths::new(PathBuf::from(trimmed));
            }
        }
        if let Some(ref custom) = self.custom_data_dir {
            let p = PathBuf::from(custom);
            if !custom.trim().is_empty() {
                return AppPaths::new(p);
            }
        }
        AppPaths::new(AppPaths::default_data_root())
    }

    #[allow(dead_code)]
    pub fn export_profile(&self, dest: &Path) -> Result<(), String> {
        #[derive(Serialize)]
        struct ProfileExport<'a> {
            schema_version: u32,
            graphics: &'a GraphicsConfig,
            audio: &'a AudioConfig,
            input: &'a InputConfig,
        }
        let payload = ProfileExport {
            schema_version: CONFIG_SCHEMA_VERSION,
            graphics: &self.global_graphics,
            audio: &self.global_audio,
            input: &self.global_input,
        };
        let text = toml::to_string_pretty(&payload)
            .map_err(|e| crate::i18n::tf("profile.serialize_fail", &[("err", &e.to_string())]))?;
        fs::write(dest, text)
            .map_err(|e| crate::i18n::tf("profile.save_fail", &[("err", &e.to_string())]))
    }

    #[allow(dead_code)]
    pub fn import_profile(&mut self, src: &Path) -> Result<(), String> {
        #[derive(Deserialize)]
        struct ProfileImport {
            graphics: GraphicsConfig,
            audio: AudioConfig,
            input: InputConfig,
        }
        let text = fs::read_to_string(src)
            .map_err(|e| crate::i18n::tf("profile.read_fail", &[("err", &e.to_string())]))?;
        let parsed: ProfileImport = toml::from_str(&text)
            .map_err(|e| crate::i18n::tf("profile.invalid", &[("err", &e.to_string())]))?;
        self.global_graphics = parsed.graphics;
        self.global_graphics.clamp();
        self.global_audio = parsed.audio;
        self.global_input = parsed.input;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn legacy_toml_loads_and_sanitizes_unsupported_values() {
        let legacy = r#"
schema_version = 1
first_launch_completed = true
selected_title_id = "NPEB00153"

[window]
width = 1240.0
height = 780.0

[global_graphics]
preset = "Balanced"
backend = "Vulkan"
display_mode = "Windowed"
width = 1920
height = 1080
anisotropic_filter = 16
present_mode = "Mailbox"
gpu_sync_strict = false
draw_batching = true
draw_batch_full_barrier = false
direct_present = true
guest_shader_programs = true
pipeline_cache_enabled = true
fps_logging = true
vulkan_device_override = ""
frame_wait_ms = 0
anti_aliasing = "Fxaa"
shader_mode = "InterpreterOnly"
shader_quality = "Ultra"
write_color_buffers = true
read_color_buffers = true
write_depth_buffer = true
read_depth_buffer = true
strict_rendering_mode = true
multithreaded_rsx = true
disable_zcull_occlusion = true

[global_audio]
enabled = true
muted = false
buffer_ms = 0
downmixer_enabled = true

[global_input]
keyboard_enabled = true
enter_button = "Cross"
selected_controller_slot = 0

[per_game]

[installed_games]
"#;
        let mut parsed: LauncherConfig = toml::from_str(legacy).expect("legacy config must parse");
        parsed.global_graphics.clamp();
        assert_eq!(parsed.global_graphics.anisotropic_filter, 16);
        assert_eq!(
            parsed.global_graphics.anti_aliasing,
            AntiAliasingSetting::Disabled
        );
        assert_eq!(
            parsed.global_graphics.shader_mode,
            Rpcs3ShaderMode::AsyncMultiThreaded
        );
        assert_eq!(
            parsed.global_graphics.shader_quality,
            Rpcs3ShaderQuality::Ultra
        );
        assert!(parsed.global_graphics.write_color_buffers);
        assert!(parsed.global_graphics.read_color_buffers);
        assert!(parsed.global_graphics.write_depth_buffer);
        assert!(parsed.global_graphics.read_depth_buffer);
        assert!(parsed.global_graphics.strict_rendering_mode);
        assert!(parsed.global_graphics.multithreaded_rsx);
        assert!(!parsed.global_graphics.disable_zcull_occlusion);
        assert_eq!(
            parsed.global_graphics.backend,
            GraphicsBackendChoice::Vulkan
        );
        assert!(parsed.update.automatic_checks);
        assert!(parsed.update.include_prereleases);
        assert!(parsed.update.dismissed_tag.is_none());
    }

    #[test]
    fn opengl_backend_roundtrips_with_update_settings() {
        let text = r#"
schema_version = 1
first_launch_completed = true
selected_title_id = "NPEB00153"

[window]
width = 1240.0
height = 780.0

[global_graphics]
preset = "Custom"
backend = "OpenGL"
display_mode = "Windowed"
width = 1280
height = 720
anisotropic_filter = 16
present_mode = "Fifo"
gpu_sync_strict = false
draw_batching = true
draw_batch_full_barrier = false
direct_present = true
guest_shader_programs = true
pipeline_cache_enabled = true
fps_logging = false
vulkan_device_override = ""
frame_wait_ms = 0
anti_aliasing = "Disabled"
shader_mode = "AsyncMultiThreaded"
shader_quality = "High"
write_color_buffers = false
read_color_buffers = false
write_depth_buffer = false
read_depth_buffer = false
strict_rendering_mode = false
multithreaded_rsx = false
disable_zcull_occlusion = false

[global_audio]
enabled = true
muted = false
buffer_ms = 40
downmixer_enabled = true

[global_input]
keyboard_enabled = true
enter_button = "Cross"
selected_controller_slot = 0

[update]
automatic_checks = false
include_prereleases = true
dismissed_tag = "v1.2.0"

[per_game]
[installed_games]
"#;
        let parsed: LauncherConfig = toml::from_str(text).expect("opengl config");
        assert_eq!(
            parsed.global_graphics.backend,
            GraphicsBackendChoice::OpenGL
        );
        assert!(!parsed.update.automatic_checks);
        assert!(parsed.update.include_prereleases);
        assert_eq!(parsed.update.dismissed_tag.as_deref(), Some("v1.2.0"));
        let dir = std::env::temp_dir().join("sonic4_update_cfg_roundtrip");
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let path = dir.join("launcher_config.toml");
        parsed.save_atomic(&path).unwrap();
        let (loaded, warn) = LauncherConfig::load_or_default(&path);
        assert!(warn.is_none());
        assert_eq!(
            loaded.global_graphics.backend,
            GraphicsBackendChoice::OpenGL
        );
        assert_eq!(loaded.global_graphics.width, 1280);
        assert!(!loaded.update.automatic_checks);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn env_mappings_match_runtime_contract() {
        assert_eq!(AntiAliasingSetting::Disabled.env_value(), "0");
        assert_eq!(AntiAliasingSetting::Auto.env_value(), "auto");
        assert_eq!(AntiAliasingSetting::Msaa2x.env_value(), "2");
        assert_eq!(AntiAliasingSetting::Msaa4x.env_value(), "4");
        assert_eq!(AntiAliasingSetting::Msaa8x.env_value(), "8");
        assert_eq!(Rpcs3ShaderMode::Sync.env_value(), "sync");
        assert_eq!(Rpcs3ShaderMode::AsyncMultiThreaded.env_value(), "async");
        assert_eq!(Rpcs3ShaderQuality::Auto.env_value(), "auto");
        assert_eq!(Rpcs3ShaderQuality::Low.env_value(), "low");
        assert_eq!(Rpcs3ShaderQuality::High.env_value(), "high");
        assert_eq!(Rpcs3ShaderQuality::Ultra.env_value(), "ultra");
    }
}
