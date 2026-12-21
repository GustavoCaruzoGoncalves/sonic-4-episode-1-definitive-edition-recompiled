use crate::app::LauncherApp;
use crate::config::EnterButton;
use crate::i18n;
use crate::ui::theme;
use eframe::egui::{self, Pos2, RichText, Stroke, Vec2};

pub fn render_audio_input(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let title = i18n::t("audio.title");
    let subtitle = i18n::t("audio.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    let mut changed = false;

    ui.columns(2, |cols| {
        theme::card_frame().show(&mut cols[0], |ui| {
            ui.label(RichText::new(i18n::t("audio.section")).size(16.0).strong());
            ui.add_space(8.0);

            if ui
                .checkbox(
                    &mut app.config.global_audio.enabled,
                    i18n::t("audio.enable"),
                )
                .on_hover_text(i18n::t("audio.enable_hint"))
                .changed()
            {
                changed = true;
            }

            ui.add_enabled_ui(app.config.global_audio.enabled, |ui| {
                if ui
                    .checkbox(&mut app.config.global_audio.muted, i18n::t("audio.mute"))
                    .changed()
                {
                    changed = true;
                }

                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    ui.label(i18n::t("audio.buffer"));
                    if ui
                        .add(
                            egui::Slider::new(&mut app.config.global_audio.buffer_ms, 0..=120)
                                .suffix(" ms"),
                        )
                        .on_hover_text(i18n::t("audio.buffer_hint"))
                        .changed()
                    {
                        changed = true;
                    }
                });

                if ui
                    .checkbox(
                        &mut app.config.global_audio.downmixer_enabled,
                        i18n::t("audio.downmix"),
                    )
                    .on_hover_text(i18n::t("audio.downmix_hint"))
                    .changed()
                {
                    changed = true;
                }
            });

            ui.add_space(8.0);
            ui.label(
                RichText::new(i18n::t("audio.note"))
                    .size(11.5)
                    .color(theme::TEXT_MUTED),
            );
        });

        theme::card_frame().show(&mut cols[1], |ui| {
            ui.label(
                RichText::new(i18n::t("audio.input_section"))
                    .size(16.0)
                    .strong(),
            );
            ui.add_space(8.0);

            if ui
                .checkbox(
                    &mut app.config.global_input.keyboard_enabled,
                    i18n::t("audio.keyboard"),
                )
                .on_hover_text(i18n::t("audio.keyboard_hint"))
                .changed()
            {
                changed = true;
            }

            ui.add_space(6.0);
            ui.horizontal(|ui| {
                ui.label(i18n::t("audio.enter"));
                egui::ComboBox::from_id_salt("enter_btn")
                    .selected_text(app.config.global_input.enter_button.label_pt())
                    .show_ui(ui, |ui| {
                        if ui
                            .selectable_value(
                                &mut app.config.global_input.enter_button,
                                EnterButton::Cross,
                                EnterButton::Cross.label_pt(),
                            )
                            .clicked()
                        {
                            changed = true;
                        }
                        if ui
                            .selectable_value(
                                &mut app.config.global_input.enter_button,
                                EnterButton::Circle,
                                EnterButton::Circle.label_pt(),
                            )
                            .clicked()
                        {
                            changed = true;
                        }
                    });
            })
            .response
            .on_hover_text(i18n::t("audio.enter_hint"));

            ui.add_space(8.0);
            ui.label(
                RichText::new(i18n::t("audio.mapping_note"))
                    .size(11.5)
                    .color(theme::TEXT_MUTED),
            );
        });
    });

    ui.add_space(14.0);

    let snapshots = app.xinput.poll_all();
    let any_connected = snapshots.iter().any(|s| s.connected);
    if any_connected {
        ui.ctx()
            .request_repaint_after(std::time::Duration::from_millis(33));
    } else {
        ui.ctx()
            .request_repaint_after(std::time::Duration::from_millis(500));
    }

    theme::card_frame().show(ui, |ui| {
        ui.horizontal(|ui| {
            ui.label(RichText::new(i18n::t("audio.live")).size(16.0).strong());
            let connected_count = snapshots.iter().filter(|s| s.connected).count();
            if connected_count > 0 {
                theme::status_badge(
                    ui,
                    i18n::tf("audio.connected_n", &[("n", &connected_count.to_string())]),
                    theme::EMERALD_OK,
                );
            } else {
                theme::status_badge(
                    ui,
                    if cfg!(target_os = "linux") {
                        i18n::t("audio.none_linux")
                    } else {
                        i18n::t("audio.none_win")
                    },
                    theme::TEXT_MUTED,
                );
            }
        });

        ui.add_space(8.0);
        ui.horizontal(|ui| {
            for slot in 0..4u32 {
                let s = &snapshots[slot as usize];
                let lbl = if s.connected {
                    let name = if s.name.is_empty() {
                        i18n::t("audio.connected")
                    } else {
                        s.name.clone()
                    };
                    i18n::tf(
                        "audio.slot_named",
                        &[("n", &(slot + 1).to_string()), ("name", &name)],
                    )
                } else {
                    i18n::tf("audio.slot_empty", &[("n", &(slot + 1).to_string())])
                };
                if ui
                    .selectable_label(app.config.global_input.selected_controller_slot == slot, lbl)
                    .clicked()
                {
                    app.config.global_input.selected_controller_slot = slot;
                    changed = true;
                }
            }
        });

        ui.add_space(10.0);
        let active = &snapshots[app.config.global_input.selected_controller_slot.min(3) as usize];
        if active.connected {
            ui.horizontal(|ui| {
                draw_stick_pad(
                    ui,
                    &i18n::t("audio.left_stick"),
                    active.thumb_lx,
                    active.thumb_ly,
                );
                ui.add_space(16.0);
                draw_stick_pad(
                    ui,
                    &i18n::t("audio.right_stick"),
                    active.thumb_rx,
                    active.thumb_ry,
                );
                ui.add_space(16.0);

                ui.vertical(|ui| {
                    ui.label(RichText::new(i18n::t("audio.triggers")).strong());
                    ui.add(
                        egui::ProgressBar::new(active.left_trigger as f32 / 255.0)
                            .text(format!("LT / L2: {}", active.left_trigger))
                            .desired_width(220.0),
                    );
                    ui.add(
                        egui::ProgressBar::new(active.right_trigger as f32 / 255.0)
                            .text(format!("RT / R2: {}", active.right_trigger))
                            .desired_width(220.0),
                    );
                    ui.add_space(8.0);
                    if !active.guid.is_empty() {
                        ui.label(
                            RichText::new(format!("GUID: {}", active.guid))
                                .size(12.0)
                                .color(theme::TEXT_MUTED),
                        );
                    }
                    ui.label(
                        RichText::new(i18n::tf(
                            "audio.raw_sdl",
                            &[
                                ("lx", &format!("{:+6}", active.raw_lx)),
                                ("ly", &format!("{:+6}", active.raw_ly)),
                                ("rx", &format!("{:+6}", active.raw_rx)),
                                ("ry", &format!("{:+6}", active.raw_ry)),
                            ],
                        ))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                    );
                    ui.label(
                        RichText::new(i18n::tf(
                            "audio.events",
                            &[
                                ("hz", &format!("{:.0}", active.event_hz)),
                                ("ms", &format!("{:.1}", active.poll_age_ms)),
                            ],
                        ))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                    );
                    ui.add_space(8.0);
                    let pressed = active.pressed_labels();
                    ui.label(RichText::new(i18n::t("audio.pressed")).strong());
                    if pressed.is_empty() {
                        ui.label(
                            RichText::new(i18n::t("audio.none_pressed")).color(theme::TEXT_MUTED),
                        );
                    } else {
                        ui.horizontal_wrapped(|ui| {
                            for b in pressed {
                                theme::status_badge(ui, b, theme::RING_GOLD);
                            }
                        });
                    }
                });
            });
        } else {
            ui.label(
                RichText::new(i18n::t("audio.connect_hint")).color(theme::TEXT_SECONDARY),
            );
        }
    });

    if changed {
        app.save_config();
    }
}

fn draw_stick_pad(ui: &mut egui::Ui, label: &str, raw_x: i16, raw_y: i16) {
    ui.vertical(|ui| {
        ui.label(RichText::new(label).size(12.5).color(theme::TEXT_SECONDARY));
        let size = Vec2::splat(96.0);
        let (rect, _) = ui.allocate_exact_size(size, egui::Sense::hover());
        let p = ui.painter();
        let center = rect.center();
        let radius = 42.0;

        p.circle_filled(center, radius, theme::BG_DEEP);
        p.circle_stroke(center, radius, Stroke::new(1.2_f32, theme::BORDER_SUBTLE));
        p.line_segment(
            [
                Pos2::new(center.x - radius, center.y),
                Pos2::new(center.x + radius, center.y),
            ],
            Stroke::new(1.0_f32, theme::BORDER_SUBTLE),
        );
        p.line_segment(
            [
                Pos2::new(center.x, center.y - radius),
                Pos2::new(center.x, center.y + radius),
            ],
            Stroke::new(1.0_f32, theme::BORDER_SUBTLE),
        );

        let nx = (raw_x as f32 / 32767.0).clamp(-1.0, 1.0);
        let ny = -(raw_y as f32 / 32767.0).clamp(-1.0, 1.0);
        let dot = Pos2::new(
            center.x + nx * (radius - 6.0),
            center.y + ny * (radius - 6.0),
        );
        p.circle_filled(dot, 6.0, theme::ELECTRIC_BLUE);
        p.circle_stroke(dot, 6.0, Stroke::new(1.5_f32, theme::RING_GOLD));
    });
}
