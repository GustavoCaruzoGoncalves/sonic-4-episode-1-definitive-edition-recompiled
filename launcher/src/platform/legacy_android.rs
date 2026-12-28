//! One-time adoption of what the Java launcher (up to 0.9.0-beta.2) left in `files/`:
//! `launcher-core.json`, `bench.env` and `install.json`. OpenGL ES choices become Vulkan.

use crate::catalog::{default_title, GameInstallStatus, InstalledGameRecord};
use crate::config::{
    AspectRatioSetting, GraphicsConfig, LauncherConfig, OutputScalingFilter, PresentModeSetting,
};
use crate::platform::prepared;
use serde_json::Value;
use std::collections::BTreeMap;
use std::fs;
use std::path::Path;

/// Builds the first `launcher_config.toml` from the old files. The old files stay where
/// they are; only `launcher-core.json` and `installations.json`, whose content is now in
/// the TOML, are renamed so nothing can read two different truths.
pub fn migrate(files: &Path, config: &mut LauncherConfig) -> bool {
    let env = read_env(&files.join("bench.env"));
    let core_path = files.join("launcher-core.json");
    let core: Option<Value> = fs::read_to_string(&core_path)
        .ok()
        .and_then(|t| serde_json::from_str(&t).ok());
    if env.is_empty() && core.is_none() {
        return false;
    }
    if let Some(graphics) = core.as_ref().and_then(|c| c.get("graphics")) {
        apply_core_graphics(graphics, &mut config.global_graphics);
    }
    let a = &mut config.achievements;
    let flag = |key: &str, current: bool| {
        env.get(key).map(|v| !v.starts_with('0')).unwrap_or(current)
    };
    a.notifications = flag("SONIC4_TROPHY_NOTIFY", a.notifications);
    a.sound = flag("SONIC4_TROPHY_SOUND", a.sound);
    a.animations = flag("SONIC4_TROPHY_ANIM", a.animations);
    a.show_during_gameplay = flag("SONIC4_TROPHY_INGAME", a.show_during_gameplay);
    if let Some(ms) = env.get("SONIC4_TROPHY_NOTIFY_MS").and_then(|v| v.parse().ok()) {
        a.duration_ms = ms;
    }
    a.clamp();
    if let Some(lang) = env.get("SONIC4_TROPHY_LANG").filter(|v| !v.is_empty()) {
        config.language = Some(crate::i18n::normalize_lang(lang));
    }
    for name in ["launcher-core.json", "installations.json"] {
        let from = files.join(name);
        if from.is_file() {
            let _ = fs::rename(&from, files.join(format!("{name}.migrated")));
        }
    }
    true
}

fn read_env(path: &Path) -> BTreeMap<String, String> {
    fs::read_to_string(path)
        .unwrap_or_default()
        .lines()
        .filter_map(|l| l.split_once('='))
        .map(|(k, v)| (k.trim().to_string(), v.trim().to_string()))
        .collect()
}

/// The old file also stored a backend ("vulkan" or "gles"); it is ignored on purpose.
fn apply_core_graphics(v: &Value, g: &mut GraphicsConfig) {
    let text = |key: &str| v.get(key).and_then(Value::as_str);
    let flag = |key: &str, current: bool| v.get(key).and_then(Value::as_bool).unwrap_or(current);
    let preset = match text("preset") {
        Some("performance") => Some(crate::config::GraphicsPreset::Performance),
        Some("quality") => Some(crate::config::GraphicsPreset::Quality),
        Some("ultra") => Some(crate::config::GraphicsPreset::Ultra),
        Some("balanced") => Some(crate::config::GraphicsPreset::Balanced),
        _ => None,
    };
    if let Some(preset) = preset {
        g.apply_preset(preset);
        return;
    }
    if let Some(h) = v.get("height").and_then(Value::as_u64) {
        g.height = h as u32;
    }
    g.aspect_ratio = match text("aspect_ratio") {
        Some("ratio16x9") | Some("ratio_16x9") => AspectRatioSetting::Ratio16x9,
        Some("ratio4x3") | Some("ratio_4x3") => AspectRatioSetting::Ratio4x3,
        Some("stretch") => AspectRatioSetting::Stretch,
        _ => AspectRatioSetting::Auto,
    };
    if text("output_filter") == Some("nearest") {
        g.output_filter = OutputScalingFilter::Nearest;
    }
    g.present_mode = match text("present_mode") {
        Some("fifo") => PresentModeSetting::Fifo,
        Some("immediate") => PresentModeSetting::Immediate,
        _ => PresentModeSetting::Mailbox,
    };
    if let Some(n) = v.get("anisotropic_filter").and_then(Value::as_u64) {
        g.anisotropic_filter = n as u32;
    }
    g.gpu_sync_strict = flag("gpu_sync_strict", g.gpu_sync_strict);
    g.direct_present = flag("direct_present", g.direct_present);
    g.guest_shader_programs = flag("guest_shader_programs", g.guest_shader_programs);
    g.pipeline_cache_enabled = flag("pipeline_cache_enabled", g.pipeline_cache_enabled);
    g.fps_logging = flag("fps_logging", g.fps_logging);
    g.preset = crate::config::GraphicsPreset::Custom;
    g.clamp();
}

/// Registers a game prepared by the previous launcher, so an app update keeps it playable.
pub fn adopt_installation(files: &Path, runtime: Option<&Path>) -> Option<InstalledGameRecord> {
    let marker: Value =
        serde_json::from_str(&fs::read_to_string(files.join("install.json")).ok()?).ok()?;
    let elf = prepared::elf_path(files);
    let game = prepared::vfs_root(files).join("PS3_GAME");
    if !elf.is_file() || !game.join("PARAM.SFO").is_file() {
        return None;
    }
    let spec = default_title();
    let text = |key: &str| marker.get(key).and_then(Value::as_str).unwrap_or("").to_string();
    let art = |name: &str| {
        let p = game.join(name);
        p.is_file().then(|| p.to_string_lossy().into_owned())
    };
    Some(InstalledGameRecord {
        title_id: spec.title_id.to_string(),
        content_id: spec.content_id.to_string(),
        title: spec.display_title.to_string(),
        region: spec.region,
        app_version: text("app_version"),
        source_path: String::new(),
        source_kind: "PKG".to_string(),
        source_sha256: String::new(),
        rap_filename: None,
        rap_valid: true,
        prepared_dir: files.to_string_lossy().into_owned(),
        elf_path: elf.to_string_lossy().into_owned(),
        elf_sha256: text("elf_sha256"),
        runtime_exe_path: runtime.map(|p| p.to_string_lossy().into_owned()).unwrap_or_default(),
        runtime_exe_sha256: String::new(),
        vfs_root: prepared::vfs_root(files).to_string_lossy().into_owned(),
        state_dir: prepared::state_dir(files).to_string_lossy().into_owned(),
        build_identity: String::new(),
        prepared_at: fs::metadata(files.join("install.json"))
            .and_then(|m| m.modified())
            .map(|t| {
                chrono::DateTime::<chrono::Local>::from(t)
                    .format("%Y-%m-%d %H:%M:%S")
                    .to_string()
            })
            .unwrap_or_default(),
        status: GameInstallStatus::PreparedReady,
        last_error: None,
        icon_path: art("ICON0.PNG"),
        pic1_path: art("PIC1.PNG"),
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn gles_users_arrive_on_vulkan_with_their_other_choices() {
        let dir = std::env::temp_dir().join(format!("s4-legacy-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        fs::write(
            dir.join("launcher-core.json"),
            r#"{"schema_version":1,"graphics_backend":"gles","graphics":{"preset":"custom","backend":"gles","height":720,"present_mode":"fifo","output_filter":"nearest"}}"#,
        )
        .unwrap();
        fs::write(
            dir.join("bench.env"),
            "PS3RECOMP_GRAPHICS_BACKEND=gles\nSONIC4_TROPHY_SOUND=0\nSONIC4_TROPHY_LANG=pt_BR\n",
        )
        .unwrap();
        let mut config = LauncherConfig::default();
        assert!(migrate(&dir, &mut config));
        assert_eq!(config.global_graphics.backend, crate::config::GraphicsBackendChoice::Vulkan);
        assert_eq!(config.global_graphics.present_mode, PresentModeSetting::Fifo);
        assert_eq!(config.global_graphics.output_filter, OutputScalingFilter::Nearest);
        assert_eq!(config.global_graphics.height, 720);
        assert!(!config.achievements.sound);
        assert_eq!(config.language.as_deref(), Some("pt-BR"));
        assert!(!dir.join("launcher-core.json").exists());
        assert!(dir.join("launcher-core.json.migrated").exists());
        // Nothing left to migrate except bench.env, which never carries a backend back.
        fs::remove_dir_all(&dir).unwrap();
    }
}
