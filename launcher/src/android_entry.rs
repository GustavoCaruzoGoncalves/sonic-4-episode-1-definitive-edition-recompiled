//! Android start-up: the same egui application as the desktop, drawn with Vulkan only.

use crate::app::LauncherApp;
use crate::platform::{self, android};
use crate::{config::LauncherConfig, hardware, i18n, paths::AppPaths};
use egui_wgpu::{WgpuConfiguration, WgpuSetup, WgpuSetupCreateNew};
use std::cell::Cell;
use std::rc::Rc;
use std::sync::Arc;
use winit::platform::android::activity::AndroidApp;

/// Called by `android_main` in android/launcher. Android calls it once per process:
/// LauncherActivity ends the process when it is destroyed.
pub fn run_android(app: AndroidApp) {
    android::init(&app);
    std::panic::set_hook(Box::new(|info| {
        let path = android::files_dir().join("Launcher").join("Logs").join("panic.txt");
        let _ = std::fs::write(path, format!("{info}\n"));
    }));
    adopt_previous_version();

    // A rotation or focus change that arrives before the first window makes eframe leave
    // its loop as if the app were closing. The loop can be entered again, so do that until
    // the launcher has really been created.
    let created = Rc::new(Cell::new(false));
    let result = loop {
        let started = created.clone();
        let result = eframe::run_native(
            "Sonic 4 Recomp Launcher",
            native_options(app.clone()),
            Box::new(move |cc| {
                started.set(true);
                android::set_context(&cc.egui_ctx);
                platform::install_fonts(&cc.egui_ctx);
                Ok(Box::new(LauncherApp::new(cc)))
            }),
        );
        if result.is_err() || created.get() {
            break result;
        }
    };
    if let Err(error) = result {
        let (_, status, gpus) = hardware::detect_vulkan_gpus();
        let mut detail = i18n::t("android.vulkan_failed");
        detail.push_str(&format!("\n\n{error}\n{status}"));
        for gpu in gpus {
            detail.push_str(&format!("\n{}", gpu.name));
        }
        android::fatal_dialog(&i18n::t("android.vulkan_failed_title"), &detail);
    }
}

/// Settings and game of the Java launcher that shipped up to 0.9.0-beta.2.
fn adopt_previous_version() {
    let paths = AppPaths::new(AppPaths::default_data_root());
    let _ = paths.ensure_base_dirs();
    let file = paths.config_file();
    let first_run = !file.is_file();
    let (mut config, _) = LauncherConfig::load_or_default(&file);
    let mut changed =
        first_run && platform::legacy_android::migrate(&paths.data_root, &mut config);
    if config.installed_games.is_empty() {
        let runtime = android::runtime_library();
        if let Some(record) =
            platform::legacy_android::adopt_installation(&paths.data_root, runtime.as_deref())
        {
            config.selected_title_id = record.title_id.clone();
            config.installed_games.insert(record.title_id.clone(), record);
            config.first_launch_completed = true;
            changed = true;
        }
    }
    if changed {
        let _ = config.save_atomic(&file);
    }
    i18n::set_language(&config.language.unwrap_or_else(i18n::detect_os_language));
}

fn native_options(app: AndroidApp) -> eframe::NativeOptions {
    let mut setup = WgpuSetupCreateNew::without_display_handle();
    setup.instance_descriptor.backends = wgpu::Backends::VULKAN;
    setup.native_adapter_selector = Some(Arc::new(|adapters, surface| {
        let adapter = adapters
            .iter()
            .find(|a| surface.is_none_or(|s| a.is_surface_supported(s)))
            .ok_or_else(|| i18n::t("hardware.vk_no_gpu"))?;
        let info = adapter.get_info();
        let mut line = format!("{} · {:?}", info.name, info.backend);
        if let Some(surface) = surface {
            let caps = surface.get_capabilities(adapter);
            let modes: Vec<_> = caps.present_modes.iter().map(|m| format!("{m:?}")).collect();
            let formats: Vec<_> = caps.formats.iter().map(|f| format!("{f:?}")).collect();
            line.push_str(&format!(" · {} · {}", modes.join(", "), formats.join(", ")));
        }
        android::record_surface(line);
        Ok(adapter.clone())
    }));
    // The launcher needs nothing beyond the smallest profile, so old GPUs are accepted.
    setup.device_descriptor = Arc::new(|adapter| wgpu::DeviceDescriptor {
        label: Some("sonic4 launcher"),
        required_limits: wgpu::Limits::downlevel_defaults().using_resolution(adapter.limits()),
        memory_hints: wgpu::MemoryHints::MemoryUsage,
        ..Default::default()
    });
    eframe::NativeOptions {
        android_app: Some(app),
        wgpu_options: WgpuConfiguration {
            wgpu_setup: WgpuSetup::CreateNew(setup),
            ..Default::default()
        },
        ..Default::default()
    }
}
