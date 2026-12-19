use crate::app::{LauncherApp, NavTab};
use crate::catalog::{default_title, GameInstallStatus};
use crate::runtime::{open_in_explorer, AudioKeyVerdict};
use crate::ui::theme;
use eframe::egui::{self, Color32, RichText, Rounding, Vec2};
use std::path::Path;

pub fn render_home(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let time = ui.input(|i| i.time);
    let spec = default_title();
    let record = app.selected_game_record().cloned();
    let session = app.runtime.current_session();
    let is_running = session.as_ref().map(|s| s.running).unwrap_or(false);

    // 1. Hero Banner (Sonic-styled + optional legal PIC1.PNG backdrop from imported game)
    let hero_h = 220.0;
    let (hero_rect, _) = ui.allocate_exact_size(
        Vec2::new(ui.available_width(), hero_h),
        egui::Sense::hover(),
    );
    theme::paint_sonic_hero_backdrop(ui.painter(), hero_rect, time);

    // If user imported legal PIC1.PNG, overlay it softly inside the hero card
    if let Some(ref tex) = app.pic1_texture {
        ui.painter().image(
            tex.id(),
            hero_rect.shrink(1.5),
            egui::Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)),
            Color32::from_rgba_unmultiplied(255, 255, 255, 58),
        );
        // Dark gradient scrim for crisp text legibility
        ui.painter().rect_filled(
            hero_rect.shrink(1.5),
            Rounding::same(13.0),
            Color32::from_rgba_unmultiplied(7, 15, 38, 138),
        );
    }

    let inner = hero_rect.shrink2(Vec2::new(26.0, 22.0));
    ui.allocate_new_ui(egui::UiBuilder::new().max_rect(inner), |ui| {
        ui.horizontal(|ui| {
            // Optional legal ICON0.PNG thumbnail
            if let Some(ref icon_tex) = app.icon_texture {
                ui.add(
                    egui::Image::new(icon_tex)
                        .max_size(Vec2::new(140.0, 82.0))
                        .rounding(Rounding::same(8.0)),
                );
                ui.add_space(12.0);
            }

            ui.vertical(|ui| {
                ui.horizontal(|ui| {
                    theme::status_badge(ui, spec.release_label, theme::ELECTRIC_BLUE);
                    if let Some(ref rec) = record {
                        let (badge_txt, badge_col) = status_presentation(&rec.status);
                        theme::status_badge(ui, badge_txt, badge_col);
                    } else {
                        theme::status_badge(ui, "Jogo não importado", theme::WARN_AMBER);
                    }
                });
                ui.add_space(8.0);
                ui.label(
                    RichText::new(spec.display_title)
                        .size(28.0)
                        .strong()
                        .color(theme::TEXT_PRIMARY),
                );
                ui.label(
                    RichText::new(spec.subtitle)
                        .size(13.5)
                        .color(theme::TEXT_SECONDARY),
                );
                ui.add_space(14.0);

                // Primary Action Row
                ui.horizontal(|ui| {
                    let ready = record
                        .as_ref()
                        .map(|r| r.status == GameInstallStatus::PreparedReady)
                        .unwrap_or(false);

                    if is_running {
                        if ui
                            .add(theme::danger_button(
                                "⏹  Parar Jogo",
                                Vec2::new(190.0, 44.0),
                            ))
                            .clicked()
                        {
                            app.stop_running_game();
                        }
                        ui.add_space(8.0);
                        if let Some(ref sess) = session {
                            match &sess.audio_key {
                                AudioKeyVerdict::Pending => {
                                    theme::status_badge(
                                        ui,
                                        "Verificando áudio/dados...",
                                        theme::ELECTRIC_BLUE,
                                    );
                                }
                                AudioKeyVerdict::Ok(_) => {
                                    theme::status_badge(
                                        ui,
                                        "AUDIO_KEY=OK — Sessão Válida",
                                        theme::EMERALD_OK,
                                    );
                                }
                                AudioKeyVerdict::Failed(_) => {
                                    theme::status_badge(
                                        ui,
                                        "AUDIO_KEY=FAIL — Feche e reabra",
                                        theme::ERR_CRIMSON,
                                    );
                                }
                            }
                        }
                    } else if ready {
                        if ui
                            .add(theme::gold_button(
                                "▶  JOGAR SONIC 4",
                                Vec2::new(220.0, 46.0),
                            ))
                            .clicked()
                        {
                            app.launch_selected_game();
                        }
                        ui.add_space(8.0);
                        if ui
                            .add(theme::primary_button(
                                "⚙  Configurações Gráficas",
                                Vec2::new(200.0, 46.0),
                            ))
                            .clicked()
                        {
                            app.active_tab = NavTab::Graphics;
                        }
                    } else {
                        if ui
                            .add(theme::gold_button(
                                "📦  Importar & Preparar Jogo",
                                Vec2::new(250.0, 46.0),
                            ))
                            .clicked()
                        {
                            app.active_tab = NavTab::ImportWizard;
                        }
                        ui.add_space(8.0);
                        if ui
                            .add(theme::primary_button(
                                "⚙  Configurações",
                                Vec2::new(150.0, 46.0),
                            ))
                            .clicked()
                        {
                            app.active_tab = NavTab::Graphics;
                        }
                    }
                });
            });
        });
    });

    ui.add_space(16.0);
    crate::ui::updates::render_update_notice(app, ui);

    // 2. Active Session Banner (when running or just closed)
    if let Some(ref sess) = session {
        let accent = if sess.running {
            theme::EMERALD_OK
        } else {
            theme::BORDER_SUBTLE
        };
        theme::accent_card_frame(accent).show(ui, |ui| {
            ui.horizontal_wrapped(|ui| {
                if sess.running {
                    theme::status_badge(
                        ui,
                        &format!("EM EXECUÇÃO (PID {})", sess.pid),
                        theme::EMERALD_OK,
                    );
                } else {
                    theme::status_badge(
                        ui,
                        &format!("ÚLTIMA SESSÃO (saída {:?})", sess.exit_code),
                        theme::TEXT_SECONDARY,
                    );
                }
                ui.label(
                    RichText::new(format!("Iniciado em {}", sess.started_at))
                        .color(theme::TEXT_SECONDARY),
                );
                if sess.window_resized {
                    theme::status_badge(
                        ui,
                        &format!(
                            "Janela {}×{}",
                            app.config.global_graphics.width, app.config.global_graphics.height
                        ),
                        theme::ELECTRIC_BLUE,
                    );
                }
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.button("Abrir Pasta de Logs").clicked() {
                        open_in_explorer(&sess.run_dir);
                    }
                    if ui.button("Ver Diagnósticos").clicked() {
                        app.active_tab = NavTab::Diagnostics;
                    }
                });
            });
        });
        ui.add_space(14.0);
    }

    // 3. Information Grid (Installation Status + Graphics Summary + Quick Actions)
    ui.columns(2, |cols| {
        // Left Card: Installation & Preparation Status
        theme::card_frame().show(&mut cols[0], |ui| {
            ui.label(
                RichText::new("Status da Instalação")
                    .size(16.0)
                    .strong()
                    .color(theme::TEXT_PRIMARY),
            );
            ui.add_space(8.0);

            if let Some(ref rec) = record {
                info_row(ui, "Versão Selecionada", &format!("{} ({})", rec.title_id, rec.region.display_name()));
                info_row(ui, "Versão do App", &rec.app_version);
                info_row(ui, "Preparação", rec.status.label_pt());
                info_row(
                    ui,
                    "Licença .RAP",
                    if rec.rap_valid {
                        rec.rap_filename.as_deref().unwrap_or("Validada")
                    } else {
                        "Ausente ou inválida"
                    },
                );
                info_row(ui, "Build do Runtime", &rec.build_identity);
                info_row(ui, "Preparado em", &rec.prepared_at);

                if let Some(ref err) = rec.last_error {
                    ui.add_space(6.0);
                    ui.label(RichText::new(format!("Último erro: {}", err)).color(theme::ERR_CRIMSON));
                }

                ui.add_space(10.0);
                ui.horizontal(|ui| {
                    if ui.button("Gerenciar Instalação").clicked() {
                        app.active_tab = NavTab::Games;
                    }
                    if ui.button("Abrir Pasta Preparada").clicked() {
                        open_in_explorer(Path::new(&rec.prepared_dir));
                    }
                });
            } else {
                ui.label(
                    RichText::new(
                        "Nenhuma instalação de Sonic the Hedgehog 4: Episode I (EU Retail — NPEB00153) encontrada.",
                    )
                    .color(theme::TEXT_SECONDARY),
                );
                ui.add_space(8.0);
                ui.label(
                    RichText::new(
                        "O que fazer agora: clique em \"Importar & Preparar Jogo\" e forneça o .ZIP (ou o .PKG e o .RAP) e o seu arquivo de chaves.",
                    )
                    .size(12.5)
                    .color(theme::TEXT_MUTED),
                );
                ui.add_space(10.0);
                if ui.button("Abrir Assistente de Importação").clicked() {
                    app.active_tab = NavTab::ImportWizard;
                }
            }
        });

        // Right Card: Graphics & System Summary
        theme::card_frame().show(&mut cols[1], |ui| {
            ui.label(
                RichText::new("Resumo de Gráficos & Sistema")
                    .size(16.0)
                    .strong()
                    .color(theme::TEXT_PRIMARY),
            );
            ui.add_space(8.0);

            let g = &app.config.global_graphics;
            info_row(ui, "Preset Ativo", g.preset.label_pt());
            info_row(ui, "Backend Gráfico", g.backend.label());
            info_row(
                ui,
                "Exibição",
                &format!("{} — {}×{}", g.display_mode.label_pt(), g.width, g.height),
            );
            info_row(ui, "VSync / Present", g.present_mode.label_pt());
            info_row(ui, "GPU Detectada", &app.hardware.primary_gpu_name());
            info_row(
                ui,
                "Pipeline Cache",
                if g.pipeline_cache_enabled {
                    "Ativado"
                } else {
                    "Desativado"
                },
            );

            ui.add_space(10.0);
            ui.horizontal(|ui| {
                if ui.button("Configurar Gráficos").clicked() {
                    app.active_tab = NavTab::Graphics;
                }
                if ui.button("Áudio & Controle").clicked() {
                    app.active_tab = NavTab::AudioInput;
                }
                if ui.button("Logs & Diagnóstico").clicked() {
                    app.active_tab = NavTab::Diagnostics;
                }
            });
        });
    });
}

fn info_row(ui: &mut egui::Ui, label: &str, value: &str) {
    ui.horizontal(|ui| {
        ui.label(
            RichText::new(format!("{}:", label))
                .size(13.0)
                .color(theme::TEXT_MUTED),
        );
        ui.label(RichText::new(value).size(13.0).color(theme::TEXT_PRIMARY));
    });
}

fn status_presentation(status: &GameInstallStatus) -> (&'static str, Color32) {
    match status {
        GameInstallStatus::NotImported => ("Não importado", theme::WARN_AMBER),
        GameInstallStatus::ImportedNotPrepared => ("Aguardando preparação", theme::WARN_AMBER),
        GameInstallStatus::Preparing => ("Preparando...", theme::ELECTRIC_BLUE),
        GameInstallStatus::PreparedReady => ("Pronto para jogar", theme::EMERALD_OK),
        GameInstallStatus::PreparationFailed => ("Falha na preparação", theme::ERR_CRIMSON),
        GameInstallStatus::MissingOrInvalidRap => ("RAP ausente/inválido", theme::ERR_CRIMSON),
        GameInstallStatus::UnsupportedVersion => ("Versão não suportada", theme::ERR_CRIMSON),
    }
}
