use crate::app::LauncherApp;
use crate::diagnostics::export_diagnostic_bundle;
use crate::i18n;
use crate::logging::{LogCategory, LogLevel};
use crate::runtime::open_in_explorer;
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};
use crate::platform::{self, PickKind, HANDHELD};
use crate::ui::layout;
use std::fs;
use std::path::Path;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DiagLogTab {
    All,
    Launcher,
    Import,
    Recomp,
    Runtime,
    LastGameStdout,
}

pub fn render_diagnostics(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let page_width = ui.available_width();
    let title = i18n::t("diag.title");
    let subtitle = i18n::t("diag.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    ui.horizontal_wrapped(|ui| {
        let export = i18n::t("diag.export");
        if ui
            .add(theme::gold_button(&export, Vec2::new(290.0, 38.0)))
            .clicked()
        {
            platform::pick(PickKind::DiagnosticsZip);
        }
        #[cfg(target_os = "android")]
        if layout::button(ui, i18n::t("diag.share_log")).clicked() {
            share_logs(app);
        }
        if HANDHELD {
            return;
        }
        if layout::button(ui, i18n::t("diag.open_launcher_logs")).clicked() {
            open_in_explorer(&app.paths.launcher_logs_dir());
        }
        if layout::button(ui, i18n::t("diag.open_game_logs")).clicked() {
            open_in_explorer(&app.paths.game_logs_dir(&app.config.selected_title_id));
        }
    });

    ui.add_space(12.0);

    layout::columns(ui, 2, |col, ui| match col {
        0 => {
            theme::card(ui, |ui| {
            ui.label(RichText::new(i18n::t("diag.env")).size(15.5).family(theme::bold()));
            ui.add_space(6.0);
            kv(ui, &i18n::t("diag.launcher_ver"), env!("CARGO_PKG_VERSION"));
            let runtime_label = app
                .selected_game_record()
                .map(|r| r.build_identity.clone())
                .unwrap_or_else(|| i18n::t("diag.not_prepared"));
            kv(ui, &i18n::t("diag.runtime"), &runtime_label);
            kv(ui, &i18n::t("diag.system"), &app.hardware.os_name);
            kv(
                ui,
                &i18n::t("diag.monitor"),
                &format!(
                    "{} @ {} Hz",
                    app.hardware.display_resolution, app.hardware.display_refresh_hz
                ),
            );
            kv(
                ui,
                &i18n::t("diag.backend"),
                &app.config.global_graphics.backend.label(),
            );
            kv(ui, "Vulkan", &app.hardware.vulkan_status);
            if !HANDHELD {
                kv(ui, "Desktop OpenGL", &app.hardware.opengl_backend_status);
            }
        });
        }
        _ => {
        theme::card(ui, |ui| {
            ui.label(RichText::new(i18n::t("diag.gpus")).size(15.5).family(theme::bold()));
            ui.add_space(6.0);
            if app.hardware.vulkan_gpus.is_empty() {
                ui.label(RichText::new(i18n::t("diag.no_gpu")).color(theme::ERR_CRIMSON));
            } else {
                for gpu in &app.hardware.vulkan_gpus {
                    ui.label(RichText::new(format!("[{}] {}", gpu.index, gpu.name)).family(theme::bold()));
                    ui.label(
                        RichText::new(i18n::tf(
                            "diag.gpu_info",
                            &[
                                ("kind", &gpu.device_type),
                                ("api", &gpu.api_version),
                                ("driver", &gpu.driver_version),
                            ],
                        ))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                    );
                }
            }
            ui.add_space(6.0);
            kv(
                ui,
                &i18n::t("diag.gfx_cfg"),
                &app.config.global_graphics.summary_line(),
            );
            if let Some(sess) = app.runtime.current_session() {
                kv(
                    ui,
                    &i18n::t("diag.last_session"),
                    &i18n::tf(
                        "diag.session_line",
                        &[
                            ("pid", &sess.pid.to_string()),
                            ("audio", &format!("{:?}", sess.audio_key)),
                        ],
                    ),
                );
            }
        });
        }
    });

    ui.add_space(12.0);
    render_vulkan_details(app, ui);

    // The columns above can grow past the page with a long path; this keeps to the page.
    let page = egui::Rect::from_min_size(ui.cursor().min, egui::vec2(page_width, ui.available_height()));
    ui.scope_builder(egui::UiBuilder::new().max_rect(page), |ui| theme::card(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.label(RichText::new(i18n::t("diag.viewer")).family(theme::bold()));
            for (tab, key) in [
                (DiagLogTab::All, "diag.tab_all"),
                (DiagLogTab::Launcher, "diag.tab_launcher"),
                (DiagLogTab::Import, "diag.tab_import"),
                (DiagLogTab::Recomp, "diag.tab_recomp"),
                (DiagLogTab::Runtime, "diag.tab_runtime"),
                (DiagLogTab::LastGameStdout, "diag.tab_stdout"),
            ] {
                ui.selectable_value(&mut app.diag_log_tab, tab, i18n::t(key));
            }
        });
        ui.separator();

        crate::ui::layout::scroll_area()
            .max_height(260.0)
            .stick_to_bottom(true)
            .show(ui, |ui| {
                if app.diag_log_tab == DiagLogTab::LastGameStdout {
                    if let Some(sess) = app.runtime.current_session() {
                        match fs::read(&sess.stdout_log).map(|b| String::from_utf8_lossy(&b).into_owned()) {
                            Ok(txt) => {
                                let tail = tail_of(&txt, 24_000);
                                ui.label(
                                    RichText::new(tail)
                                        .monospace()
                                        .size(11.5)
                                        .color(theme::TEXT_SECONDARY),
                                );
                            }
                            Err(_) => {
                                ui.label(i18n::t("diag.wait_stdout"));
                            }
                        }
                    } else {
                        ui.label(i18n::t("diag.no_session"));
                    }
                } else {
                    let filter = match app.diag_log_tab {
                        DiagLogTab::Launcher => Some(LogCategory::Launcher),
                        DiagLogTab::Import => Some(LogCategory::Import),
                        DiagLogTab::Recomp => Some(LogCategory::Recomp),
                        DiagLogTab::Runtime => Some(LogCategory::Runtime),
                        _ => None,
                    };
                    let entries = app.logger.snapshot(filter);
                    if entries.is_empty() {
                        ui.label(RichText::new(i18n::t("diag.empty")).color(theme::TEXT_MUTED));
                    } else {
                        for e in entries {
                            let col = match e.level {
                                LogLevel::Info => theme::TEXT_SECONDARY,
                                LogLevel::Warn => theme::WARN_AMBER,
                                LogLevel::Error => theme::ERR_CRIMSON,
                            };
                            ui.label(
                                RichText::new(format!(
                                    "[{}] [{}] {}",
                                    e.timestamp,
                                    e.category.label(),
                                    e.message
                                ))
                                .monospace()
                                .size(11.5)
                                .color(col),
                            );
                        }
                    }
                }
            });
    }));
}

/// Writes the diagnostic bundle to the location the user chose.
pub fn export_to(app: &mut LauncherApp, dest: &Path) {
    let session = app.runtime.current_session();
    let write = |path: &Path| {
        export_diagnostic_bundle(path, &app.config, &app.hardware, &app.paths, session.as_ref())
    };
    #[cfg(not(target_os = "android"))]
    let result = write(dest).map(|_| ());
    // A SAF document is only reachable through its descriptor: build the bundle locally, then copy.
    #[cfg(target_os = "android")]
    let result = {
        let local = platform::android::share_dir().join("sonic4_diagnostics.zip");
        write(&local).map(|_| ()).and_then(|_| {
            let mut from = fs::File::open(&local).map_err(|e| e.to_string())?;
            let mut to = platform::open_source(dest).map_err(|e| e.to_string())?;
            std::io::copy(&mut from, &mut to).map(|_| ()).map_err(|e| e.to_string())
        })
    };
    match result {
        Ok(()) if platform::IS_SWITCH => {
            app.show_toast(&format!("{} sdmc:{}", i18n::t("diag.exported"), dest.display()), false)
        }
        Ok(()) => app.show_toast(&i18n::t("diag.exported"), false),
        Err(e) => app.show_toast(&e, true),
    }
}

/// Sends the launcher log plus the end of the last game log through the share sheet.
#[cfg(target_os = "android")]
fn share_logs(app: &mut LauncherApp) {
    let mut text = String::new();
    for e in app.logger.snapshot(None) {
        text.push_str(&format!("[{}] [{}] {}\n", e.timestamp, e.category.label(), e.message));
    }
    if let Ok(game) = fs::read(app.paths.data_root.join("sonic4.log")) {
        text.push_str("\n==== sonic4.log ====\n");
        text.push_str(&String::from_utf8_lossy(&game[game.len().saturating_sub(400_000)..]));
    }
    let file = platform::android::share_dir().join("sonic4_launcher_log.txt");
    match fs::write(&file, text).map_err(|e| e.to_string()).and_then(|_| platform::share_file(&file)) {
        Ok(()) => {}
        Err(e) => app.show_toast(&e, true),
    }
}

fn kv(ui: &mut egui::Ui, k: &str, v: &str) {
    layout::text_row(ui, k, v, 12.5);
}

/// Last `max` bytes of `text`, cut on a character boundary.
fn tail_of(text: &str, max: usize) -> &str {
    let mut start = text.len().saturating_sub(max);
    while !text.is_char_boundary(start) {
        start += 1;
    }
    &text[start..]
}

fn mib(bytes: u64) -> String {
    format!("{} MiB", bytes / (1024 * 1024))
}

/// What the Vulkan driver reports, plus what the game renderer logged when it last ran.
fn render_vulkan_details(app: &LauncherApp, ui: &mut egui::Ui) {
    let gpu = app
        .hardware
        .active_vulkan_gpu(&app.config.global_graphics.vulkan_device_override);
    let Some(gpu) = gpu else { return };
    layout::columns(ui, 2, |col, ui| {
        theme::card(ui, |ui| {
            if col == 0 {
                ui.label(RichText::new(i18n::t("diag.vk_device")).size(15.5).family(theme::bold()));
                ui.add_space(6.0);
                kv(ui, "GPU", &gpu.name);
                kv(ui, &i18n::t("diag.vk_vendor"), &gpu.vendor_name());
                kv(ui, "Vulkan API", &gpu.api_version);
                let driver = [gpu.driver_name.as_str(), gpu.driver_info.as_str(), gpu.driver_version.as_str()]
                    .iter()
                    .filter(|s| !s.is_empty())
                    .copied()
                    .collect::<Vec<_>>()
                    .join(" • ");
                kv(ui, "Driver", &driver);
                kv(ui, &i18n::t("diag.vk_heap"), &mib(gpu.device_local_bytes));
                kv(ui, &i18n::t("diag.vk_image_limit"), &format!("{0}×{0}", gpu.max_image_2d));
                kv(ui, "BC / DXT", &i18n::t(if gpu.texture_bc { "hardware.yes" } else { "hardware.no" }));
                kv(ui, "ASTC", &i18n::t(if gpu.texture_astc { "hardware.yes" } else { "hardware.no" }));
                ui.label(
                    RichText::new(gpu.capabilities_summary())
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                );
                egui::CollapsingHeader::new(i18n::tf(
                    "diag.vk_extensions",
                    &[("n", &gpu.extensions.len().to_string())],
                ))
                .id_salt("vk_ext")
                .show(ui, |ui| {
                    ui.label(
                        RichText::new(gpu.extensions.join("\n"))
                            .monospace()
                            .size(11.0)
                            .color(theme::TEXT_SECONDARY),
                    );
                });
            } else {
                ui.label(RichText::new(i18n::t("diag.vk_renderer")).size(15.5).family(theme::bold()));
                ui.add_space(6.0);
                #[cfg(target_os = "android")]
                {
                    let surface = platform::android::surface_info();
                    kv(ui, &i18n::t("diag.vk_launcher_surface"), &surface);
                }
                let facts = app.runtime.renderer_facts(&app.paths);
                if facts.is_empty() {
                    ui.label(
                        RichText::new(i18n::t("diag.vk_not_run")).color(theme::TEXT_SECONDARY),
                    );
                }
                for line in facts {
                    let color = if crate::runtime::is_renderer_problem(&line) {
                        theme::ERR_CRIMSON
                    } else {
                        theme::TEXT_SECONDARY
                    };
                    ui.label(RichText::new(line).monospace().size(11.5).color(color));
                }
            }
        });
    });
    ui.add_space(12.0);
}
