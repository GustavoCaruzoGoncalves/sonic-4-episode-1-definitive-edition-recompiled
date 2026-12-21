use crate::app::{LauncherApp, NavTab};
use crate::catalog::{default_title, GameInstallStatus};
use crate::i18n;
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
                    theme::status_badge(ui, i18n::t("catalog.release_label"), theme::ELECTRIC_BLUE);
                    if let Some(ref rec) = record {
                        let (badge_txt, badge_col) = status_presentation(&rec.status);
                        theme::status_badge(ui, badge_txt, badge_col);
                    } else {
                        theme::status_badge(ui, i18n::t("home.not_imported"), theme::WARN_AMBER);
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
                    RichText::new(i18n::t("catalog.subtitle"))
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
                                &i18n::t("home.stop"),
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
                                        i18n::t("home.audio_pending"),
                                        theme::ELECTRIC_BLUE,
                                    );
                                }
                                AudioKeyVerdict::Ok(_) => {
                                    theme::status_badge(
                                        ui,
                                        i18n::t("home.audio_ok"),
                                        theme::EMERALD_OK,
                                    );
                                }
                                AudioKeyVerdict::Failed(_) => {
                                    theme::status_badge(
                                        ui,
                                        i18n::t("home.audio_fail"),
                                        theme::ERR_CRIMSON,
                                    );
                                }
                            }
                        }
                    } else if ready {
                        if ui
                            .add(theme::gold_button(
                                &i18n::t("home.play"),
                                Vec2::new(220.0, 46.0),
                            ))
                            .clicked()
                        {
                            app.launch_selected_game();
                        }
                        ui.add_space(8.0);
                        if ui
                            .add(theme::primary_button(
                                &i18n::t("home.graphics"),
                                Vec2::new(200.0, 46.0),
                            ))
                            .clicked()
                        {
                            app.active_tab = NavTab::Graphics;
                        }
                    } else {
                        if ui
                            .add(theme::gold_button(
                                &i18n::t("home.import"),
                                Vec2::new(250.0, 46.0),
                            ))
                            .clicked()
                        {
                            app.active_tab = NavTab::ImportWizard;
                        }
                        ui.add_space(8.0);
                        if ui
                            .add(theme::primary_button(
                                &i18n::t("home.settings"),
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
                        i18n::tf("home.running_pid", &[("pid", &sess.pid.to_string())]),
                        theme::EMERALD_OK,
                    );
                } else {
                    theme::status_badge(
                        ui,
                        i18n::tf(
                            "home.last_session",
                            &[("code", &format!("{:?}", sess.exit_code))],
                        ),
                        theme::TEXT_SECONDARY,
                    );
                }
                ui.label(
                    RichText::new(i18n::tf(
                        "home.started_at",
                        &[("time", &i18n::format_datetime_local(&sess.started_at))],
                    ))
                    .color(theme::TEXT_SECONDARY),
                );
                if sess.window_resized {
                    theme::status_badge(
                        ui,
                        i18n::tf(
                            "home.window_size",
                            &[
                                ("w", &app.config.global_graphics.width.to_string()),
                                ("h", &app.config.global_graphics.height.to_string()),
                            ],
                        ),
                        theme::ELECTRIC_BLUE,
                    );
                }
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.button(i18n::t("home.open_logs")).clicked() {
                        open_in_explorer(&sess.run_dir);
                    }
                    if ui.button(i18n::t("home.view_diag")).clicked() {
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
                RichText::new(i18n::t("home.install_status"))
                    .size(16.0)
                    .strong()
                    .color(theme::TEXT_PRIMARY),
            );
            ui.add_space(8.0);

            if let Some(ref rec) = record {
                info_row(
                    ui,
                    &i18n::t("home.version"),
                    &format!("{} ({})", rec.title_id, rec.region.display_name()),
                );
                info_row(ui, &i18n::t("home.app_version"), &rec.app_version);
                info_row(ui, &i18n::t("home.prep"), &rec.status.label_pt());
                let rap_ok = i18n::t("home.rap_ok");
                let rap_missing = i18n::t("home.rap_missing");
                info_row(
                    ui,
                    &i18n::t("home.rap"),
                    if rec.rap_valid {
                        rec.rap_filename.as_deref().unwrap_or(&rap_ok)
                    } else {
                        &rap_missing
                    },
                );
                info_row(ui, &i18n::t("home.runtime_build"), &rec.build_identity);
                info_row(
                    ui,
                    &i18n::t("home.prepared_at"),
                    &i18n::format_datetime_local(&rec.prepared_at),
                );

                if let Some(ref err) = rec.last_error {
                    ui.add_space(6.0);
                    ui.label(
                        RichText::new(i18n::tf("home.last_error", &[("err", err)]))
                            .color(theme::ERR_CRIMSON),
                    );
                }

                ui.add_space(10.0);
                ui.horizontal(|ui| {
                    if ui.button(i18n::t("home.manage")).clicked() {
                        app.active_tab = NavTab::Games;
                    }
                    if ui.button(i18n::t("home.open_prepared")).clicked() {
                        open_in_explorer(Path::new(&rec.prepared_dir));
                    }
                });
            } else {
                ui.label(
                    RichText::new(i18n::t("home.no_install")).color(theme::TEXT_SECONDARY),
                );
                ui.add_space(8.0);
                ui.label(
                    RichText::new(i18n::t("home.how_to"))
                        .size(12.5)
                        .color(theme::TEXT_MUTED),
                );
                ui.add_space(10.0);
                if ui.button(i18n::t("home.open_wizard")).clicked() {
                    app.active_tab = NavTab::ImportWizard;
                }
            }
        });

        // Right Card: Graphics & System Summary
        theme::card_frame().show(&mut cols[1], |ui| {
            ui.label(
                RichText::new(i18n::t("home.gfx_summary"))
                    .size(16.0)
                    .strong()
                    .color(theme::TEXT_PRIMARY),
            );
            ui.add_space(8.0);

            let g = &app.config.global_graphics;
            info_row(ui, &i18n::t("home.preset"), &g.preset.label_pt());
            info_row(ui, &i18n::t("home.backend"), &g.backend.label());
            info_row(
                ui,
                &i18n::t("home.display"),
                &format!("{} — {}×{}", g.display_mode.label_pt(), g.width, g.height),
            );
            info_row(ui, &i18n::t("home.vsync"), &g.present_mode.label_pt());
            info_row(ui, &i18n::t("home.gpu"), &app.hardware.primary_gpu_name());
            let cache_on = i18n::t("common.on");
            let cache_off = i18n::t("common.off");
            info_row(
                ui,
                &i18n::t("home.pipeline_cache"),
                if g.pipeline_cache_enabled {
                    &cache_on
                } else {
                    &cache_off
                },
            );

            ui.add_space(10.0);
            ui.horizontal(|ui| {
                if ui.button(i18n::t("home.cfg_graphics")).clicked() {
                    app.active_tab = NavTab::Graphics;
                }
                if ui.button(i18n::t("home.audio_input")).clicked() {
                    app.active_tab = NavTab::AudioInput;
                }
                if ui.button(i18n::t("home.logs")).clicked() {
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

fn status_presentation(status: &GameInstallStatus) -> (String, Color32) {
    match status {
        GameInstallStatus::NotImported => (i18n::t("status.not_imported"), theme::WARN_AMBER),
        GameInstallStatus::ImportedNotPrepared => {
            (i18n::t("status.waiting_prep"), theme::WARN_AMBER)
        }
        GameInstallStatus::Preparing => (i18n::t("status.preparing"), theme::ELECTRIC_BLUE),
        GameInstallStatus::PreparedReady => (i18n::t("status.ready"), theme::EMERALD_OK),
        GameInstallStatus::PreparationFailed => (i18n::t("status.failed"), theme::ERR_CRIMSON),
        GameInstallStatus::MissingOrInvalidRap => (i18n::t("status.rap_short"), theme::ERR_CRIMSON),
        GameInstallStatus::UnsupportedVersion => {
            (i18n::t("status.unsupported"), theme::ERR_CRIMSON)
        }
    }
}
