use crate::app::LauncherApp;
use crate::diagnostics::export_diagnostic_bundle;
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
    theme::section_heading(
        ui,
        "Logs & Diagnósticos",
        "Relatório de hardware, compatibilidade Vulkan/OpenGL, logs em tempo real e exportação segura de pacote de diagnóstico.",
    );

    // Top action row
    ui.horizontal_wrapped(|ui| {
        if ui
            .add(theme::gold_button(
                "📦  Exportar Pacote de Diagnóstico (.zip)",
                Vec2::new(290.0, 38.0),
            ))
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
                    Ok(_) => app.show_toast(
                        "Pacote de diagnóstico exportado (sem nenhum arquivo .RAP).",
                        false,
                    ),
                    Err(e) => app.show_toast(&e, true),
                }
            }
        }
        if ui.button("Abrir Pasta de Logs do Launcher").clicked() {
            open_in_explorer(&app.paths.launcher_logs_dir());
        }
        if ui.button("Abrir Pasta de Logs do Jogo").clicked() {
            open_in_explorer(&app.paths.game_logs_dir(&app.config.selected_title_id));
        }
    });

    ui.add_space(12.0);

    // Hardware & Compatibility Report
    ui.columns(2, |cols| {
        theme::card_frame().show(&mut cols[0], |ui| {
            ui.label(
                RichText::new("Ambiente & Compatibilidade")
                    .size(15.5)
                    .strong(),
            );
            ui.add_space(6.0);
            kv(ui, "Versão do Launcher", env!("CARGO_PKG_VERSION"));
            kv(
                ui,
                "Runtime",
                app.selected_game_record()
                    .map(|r| r.build_identity.as_str())
                    .unwrap_or("Não preparado"),
            );
            kv(ui, "Sistema", &app.hardware.os_name);
            kv(
                ui,
                "Monitor",
                &format!(
                    "{} @ {} Hz",
                    app.hardware.display_resolution, app.hardware.display_refresh_hz
                ),
            );
            kv(
                ui,
                "Backend Selecionado",
                app.config.global_graphics.backend.label(),
            );
            kv(ui, "Vulkan", &app.hardware.vulkan_status);
            kv(ui, "Desktop OpenGL", &app.hardware.opengl_backend_status);
        });

        theme::card_frame().show(&mut cols[1], |ui| {
            ui.label(RichText::new("GPUs Vulkan Detectadas").size(15.5).strong());
            ui.add_space(6.0);
            if app.hardware.vulkan_gpus.is_empty() {
                ui.label(RichText::new("Nenhuma GPU Vulkan detectada.").color(theme::ERR_CRIMSON));
            } else {
                for gpu in &app.hardware.vulkan_gpus {
                    ui.label(RichText::new(format!("[{}] {}", gpu.index, gpu.name)).strong());
                    ui.label(
                        RichText::new(format!(
                            "    Tipo: {} | Vulkan API {} | Driver {}",
                            gpu.device_type, gpu.api_version, gpu.driver_version
                        ))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                    );
                }
            }
            ui.add_space(6.0);
            kv(
                ui,
                "Configuração Gráfica",
                &app.config.global_graphics.summary_line(),
            );
            if let Some(sess) = app.runtime.current_session() {
                kv(
                    ui,
                    "Última Sessão",
                    &format!("PID {} | áudio: {:?}", sess.pid, sess.audio_key),
                );
            }
        });
    });

    ui.add_space(12.0);

    // Log viewer
    theme::card_frame().show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.label(RichText::new("Visualizador de Logs:").strong());
            for (tab, lbl) in [
                (DiagLogTab::All, "Todos"),
                (DiagLogTab::Launcher, "Launcher"),
                (DiagLogTab::Import, "Importação"),
                (DiagLogTab::Recomp, "Recompilação"),
                (DiagLogTab::Runtime, "Runtime"),
                (DiagLogTab::LastGameStdout, "Stdout do Jogo"),
            ] {
                ui.selectable_value(&mut app.diag_log_tab, tab, lbl);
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
                                ui.label("Aguardando saída de stdout.log...");
                            }
                        }
                    } else {
                        ui.label("Nenhuma sessão de jogo executada ainda.");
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
                        ui.label(
                            RichText::new("Nenhum registro nesta categoria.")
                                .color(theme::TEXT_MUTED),
                        );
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
