use crate::app::LauncherApp;
use crate::config::{AudioConfig, EnterButton, InputConfig};
use crate::i18n;
use crate::ui::{layout, theme};
use eframe::egui::{self, Pos2, RichText, Stroke, Vec2};

pub fn render_audio_input(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::section_heading(ui, &i18n::t("audio.title"), "");
    let mut changed = false;
    theme::card(ui, |ui| changed |= audio_card(&mut app.config.global_audio, ui));
    ui.add_space(8.0);
    let snapshots = app.xinput.poll_all();
    let chosen = &snapshots[app.config.global_input.selected_controller_slot.min(3) as usize];
    let pad = Some(chosen).filter(|s| s.connected).or_else(|| snapshots.iter().find(|s| s.connected));
    theme::card(ui, |ui| {
        changed |= input_card(&mut app.config.global_input, ui);
        ui.add_space(10.0);
        super::button_look::card(app, ui, pad);
    });
    ui.add_space(8.0);
    #[cfg(switch)]
    {
        if super::touch_switch::section(ui) {
            app.request_launch();
        }
        ui.add_space(8.0);
    }
    super::controls::section(app, ui);
    ui.add_space(8.0);

    let any_connected = snapshots.iter().any(|s| s.connected);
    if any_connected {
        ui.ctx()
            .request_repaint_after(std::time::Duration::from_millis(33));
    } else {
        ui.ctx()
            .request_repaint_after(std::time::Duration::from_millis(500));
    }

    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.horizontal_wrapped(|ui| {
            ui.label(RichText::new(i18n::t("audio.live")).size(16.0).family(theme::bold()));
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
                    i18n::t("audio.none_android"),
                    theme::TEXT_MUTED,
                );
            }
        });

        ui.horizontal_wrapped(|ui| {
            for slot in (0..4u32).filter(|s| any_connected && snapshots[*s as usize].connected) {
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
            ui.horizontal_wrapped(|ui| {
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
                    ui.label(RichText::new(i18n::t("audio.triggers")).family(theme::bold()));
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
                    ui.collapsing(i18n::t("settings.advanced"), |ui| {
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
                    });
                    ui.add_space(8.0);
                    let pressed = crate::glyphs::held(active);
                    let set = app.icons.set(&app.paths.glyphs_file(), Some(active));
                    ui.label(RichText::new(i18n::t("audio.pressed")).family(theme::bold()));
                    if pressed.is_empty() {
                        ui.label(
                            RichText::new(i18n::t("audio.none_pressed")).color(theme::TEXT_MUTED),
                        );
                    } else {
                        ui.horizontal_wrapped(|ui| {
                            for b in pressed {
                                app.icons.show(ui, set, b, 40.0);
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

fn audio_card(a: &mut AudioConfig, ui: &mut egui::Ui) -> bool {
    let mut changed = false;
    ui.label(RichText::new(i18n::t("audio.section")).size(16.0).family(theme::bold()));
    ui.add_space(8.0);
    changed |= layout::toggle(
        ui,
        &mut a.enabled,
        &i18n::t("audio.enable"),
        None,
    );
    ui.add_enabled_ui(a.enabled, |ui| {
        changed |= layout::toggle(ui, &mut a.muted, &i18n::t("audio.mute"), None);
        ui.collapsing(i18n::t("settings.advanced"), |ui| {
            let hint = i18n::t("audio.buffer_hint");
            changed |= layout::field(ui, &i18n::t("audio.buffer"), Some(&hint), 100.0, |ui, w| {
                layout::slider(ui, w, &mut a.buffer_ms, 0..=120, 0.0, 0, " ms").changed()
            });
            changed |= layout::needed_toggle(
                ui,
                &mut a.downmixer_enabled,
                &i18n::t("audio.downmix"),
                None,
            );
        });
    });
    changed
}

fn input_card(input: &mut InputConfig, ui: &mut egui::Ui) -> bool {
    let mut changed = false;
    ui.label(RichText::new(i18n::t("audio.input_section")).size(16.0).family(theme::bold()));
    ui.add_space(8.0);
    changed |= layout::toggle(ui, &mut input.keyboard_enabled, &i18n::t("audio.keyboard"), None);
    ui.add_space(6.0);
    changed |= layout::field(ui, &i18n::t("audio.enter"), None, 120.0, |ui, w| {
        let current = input.enter_button.label_pt();
        let options = [EnterButton::Cross, EnterButton::Circle].map(|b| (b, b.label_pt(), true));
        layout::choice(ui, "enter_btn", w, &mut input.enter_button, current, options)
    });
    #[cfg(target_os = "android")]
    {
        use crate::config::MotionSource;
        ui.add_space(6.0);
        let hint = i18n::t("motion.source_hint");
        changed |= layout::field(ui, &i18n::t("motion.source"), Some(&hint), 120.0, |ui, w| {
            let current = input.motion_source.label();
            let options = MotionSource::ALL.map(|m| (m, m.label(), true));
            layout::choice(ui, "motion_source", w, &mut input.motion_source, current, options)
        });
    }
    #[cfg(target_os = "android")]
    if layout::button(ui, i18n::t("audio.touch_controls")).clicked() {
        crate::platform::android::open_touch_controls();
    }
    #[cfg(switch)]
    ui.label(RichText::new(i18n::t("audio.mapping_switch")).size(12.5).color(theme::TEXT_SECONDARY));
    #[cfg(target_os = "android")]
    ui.label(RichText::new(i18n::t("audio.mapping_android")).size(12.5).color(theme::TEXT_SECONDARY));
    let keys = if cfg!(switch) {
        "+ −"
    } else if cfg!(target_os = "android") {
        "MENU / Start + Select"
    } else {
        "Esc / Start + Select"
    };
    ui.label(RichText::new(i18n::tf("quick.hint", &[("keys", keys)])).size(12.5).color(theme::TEXT_SECONDARY));
    changed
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
