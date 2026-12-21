use crate::app::LauncherApp;
use crate::diagnostics::export_diagnostic_bundle;
use crate::i18n;
use crate::logging::{LogCategory, LogLevel};
use crate::runtime::open_in_explorer;
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};
use std::fs;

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
    let title = i18n::t("diag.title");
    let subtitle = i18n::t("diag.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    ui.horizontal_wrapped(|ui| {
        let export = i18n::t("diag.export");
        if ui
            .add(theme::gold_button(&export, Vec2::new(290.0, 38.0)))
            .clicked()
        {
            if let Some(dest) = rfd::FileDialog::new()
                .add_filter("Diagnostic Bundle (*.zip)", &["zip"])
                .set_file_name("sonic4_diagnostics.zip")
                .save_file()
            {
                let sess = app.runtime.current_session();
                match export_diagnostic_bundle(
                    &dest,
                    &app.config,
                    &app.hardware,
                    &app.paths,
                    sess.as_ref(),
                ) {
                    Ok(_) => app.show_toast(&i18n::t("diag.exported"), false),
                    Err(e) => app.show_toast(&e, true),
                }
            }
        }
        if ui.button(i18n::t("diag.open_launcher_logs")).clicked() {
            open_in_explorer(&app.paths.launcher_logs_dir());
        }
        if ui.button(i18n::t("diag.open_game_logs")).clicked() {
            open_in_explorer(&app.paths.game_logs_dir(&app.config.selected_title_id));
        }
    });

    ui.add_space(12.0);

    ui.columns(2, |cols| {
        theme::card_frame().show(&mut cols[0], |ui| {
            ui.label(RichText::new(i18n::t("diag.env")).size(15.5).strong());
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
            kv(ui, "Desktop OpenGL", &app.hardware.opengl_backend_status);
        });

        theme::card_frame().show(&mut cols[1], |ui| {
            ui.label(RichText::new(i18n::t("diag.gpus")).size(15.5).strong());
            ui.add_space(6.0);
            if app.hardware.vulkan_gpus.is_empty() {
                ui.label(RichText::new(i18n::t("diag.no_gpu")).color(theme::ERR_CRIMSON));
            } else {
                for gpu in &app.hardware.vulkan_gpus {
                    ui.label(RichText::new(format!("[{}] {}", gpu.index, gpu.name)).strong());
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
    });

    ui.add_space(12.0);

    theme::card_frame().show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.label(RichText::new(i18n::t("diag.viewer")).strong());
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

        egui::ScrollArea::vertical()
            .max_height(260.0)
            .stick_to_bottom(true)
            .show(ui, |ui| {
                if app.diag_log_tab == DiagLogTab::LastGameStdout {
                    if let Some(sess) = app.runtime.current_session() {
                        match fs::read_to_string(&sess.stdout_log) {
                            Ok(txt) => {
                                let tail = if txt.len() > 24_000 {
                                    &txt[txt.len() - 24_000..]
                                } else {
                                    &txt
                                };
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
    });
}

fn kv(ui: &mut egui::Ui, k: &str, v: &str) {
    ui.horizontal_wrapped(|ui| {
        ui.label(
            RichText::new(format!("{}:", k))
                .size(12.5)
                .color(theme::TEXT_MUTED),
        );
        ui.label(RichText::new(v).size(12.5).color(theme::TEXT_PRIMARY));
    });
}
