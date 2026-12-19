use crate::app::LauncherApp;
use crate::config::EnterButton;
use crate::ui::theme;
use eframe::egui::{self, Pos2, RichText, Stroke, Vec2};

pub fn render_audio_input(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::section_heading(
        ui,
        "Áudio & Controles",
        "Configurações conectadas diretamente a cellAudio e cellPad, com detecção e teste em tempo real de controles SDL / XInput.",
    );

    let mut changed = false;

    ui.columns(2, |cols| {
        // Left: Audio Settings
        theme::card_frame().show(&mut cols[0], |ui| {
            ui.label(RichText::new("Áudio (cellAudio)").size(16.0).strong());
            ui.add_space(8.0);

            if ui
                .checkbox(
                    &mut app.config.global_audio.enabled,
                    "Habilitar Saída de Áudio",
                )
                .on_hover_text("Quando desativado, define PS3_NO_AUDIO=1 no runtime.")
                .changed()
            {
                changed = true;
            }

            ui.add_enabled_ui(app.config.global_audio.enabled, |ui| {
                if ui
                    .checkbox(&mut app.config.global_audio.muted, "Silenciar (Mute — PS3_MUTE=1)")
                    .changed()
                {
                    changed = true;
                }

                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    ui.label("Buffer / Latência (ms):");
                    if ui
                        .add(
                            egui::Slider::new(&mut app.config.global_audio.buffer_ms, 0..=120)
                                .suffix(" ms"),
                        )
                        .on_hover_text("0 = Automático (padrão do runtime). Define PS3_AUDIO_BUF_MS.")
                        .changed()
                    {
                        changed = true;
                    }
                });

                if ui
                    .checkbox(
                        &mut app.config.global_audio.downmixer_enabled,
                        "Downmixer Experimental (Recomendado para Sonic 4 EU)",
                    )
                    .on_hover_text("Define PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1=1.")
                    .changed()
                {
                    changed = true;
                }
            });

            ui.add_space(8.0);
            ui.label(
                RichText::new(
                    "Nota: seleção manual de dispositivo de saída e volume fino dentro do processo ainda não são expostos pelo cellAudio; use o mixer de volume do Windows.",
                )
                .size(11.5)
                .color(theme::TEXT_MUTED),
            );
        });

        // Right: Input Settings
        theme::card_frame().show(&mut cols[1], |ui| {
            ui.label(RichText::new("Controles & Teclado (cellPad)").size(16.0).strong());
            ui.add_space(8.0);

            if ui
                .checkbox(
                    &mut app.config.global_input.keyboard_enabled,
                    "Habilitar Controle via Teclado",
                )
                .on_hover_text("Quando desativado, define PAD_NO_KEYBOARD=1.")
                .changed()
            {
                changed = true;
            }

            ui.add_space(6.0);
            ui.horizontal(|ui| {
                ui.label("Botão de Confirmação:");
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
            .on_hover_text("Define PS3_ENTER_BUTTON (cross ou circle).");

            ui.add_space(8.0);
            ui.label(
                RichText::new(
                    "Mapeamento customizado de botões e zona morta (deadzone) por software serão adicionados quando cellPad expor configuração por arquivo.",
                )
                .size(11.5)
                .color(theme::TEXT_MUTED),
            );
        });
    });

    ui.add_space(14.0);

    // Live XInput Controller Detection & Tester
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
            ui.label(
                RichText::new("Detecção & Teste de Controle ao Vivo")
                    .size(16.0)
                    .strong(),
            );
            let connected_count = snapshots.iter().filter(|s| s.connected).count();
            if connected_count > 0 {
                theme::status_badge(
                    ui,
                    &format!("{} controle(s) conectado(s)", connected_count),
                    theme::EMERALD_OK,
                );
            } else {
                theme::status_badge(
                    ui,
                    if cfg!(target_os = "linux") {
                        "Nenhum controle em /dev/input/js*"
                    } else {
                        "Nenhum controle XInput detectado"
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
                    format!(
                        "Controle {} ({})",
                        slot + 1,
                        if s.name.is_empty() {
                            "Conectado"
                        } else {
                            s.name.as_str()
                        }
                    )
                } else {
                    format!("Slot {} (Vazio)", slot + 1)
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
                draw_stick_pad(ui, "Analógico Esquerdo", active.thumb_lx, active.thumb_ly);
                ui.add_space(16.0);
                draw_stick_pad(ui, "Analógico Direito", active.thumb_rx, active.thumb_ry);
                ui.add_space(16.0);

                ui.vertical(|ui| {
                    ui.label(RichText::new("Gatilhos (Triggers)").strong());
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
                        RichText::new(format!(
                            "SDL bruto LX {:+6} LY {:+6} RX {:+6} RY {:+6}",
                            active.raw_lx, active.raw_ly, active.raw_rx, active.raw_ry
                        ))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                    );
                    ui.label(
                        RichText::new(format!(
                            "Eventos: {:.0} Hz • idade da leitura: {:.1} ms",
                            active.event_hz, active.poll_age_ms
                        ))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                    );
                    ui.add_space(8.0);
                    let pressed = active.pressed_labels();
                    ui.label(RichText::new("Botões Pressionados:").strong());
                    if pressed.is_empty() {
                        ui.label(
                            RichText::new("Nenhum botão pressionado — teste apertando no controle.")
                                .color(theme::TEXT_MUTED),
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
                RichText::new(
                    "Conecte um controle reconhecido pelo SDL (USB, Bluetooth ou dongle) para testar analógicos, gatilhos e botões em tempo real.",
                )
                .color(theme::TEXT_SECONDARY),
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
        p.circle_stroke(center, radius, Stroke::new(1.2, theme::BORDER_SUBTLE));
        p.line_segment(
            [
                Pos2::new(center.x - radius, center.y),
                Pos2::new(center.x + radius, center.y),
            ],
            Stroke::new(1.0, theme::BORDER_SUBTLE),
        );
        p.line_segment(
            [
                Pos2::new(center.x, center.y - radius),
                Pos2::new(center.x, center.y + radius),
            ],
            Stroke::new(1.0, theme::BORDER_SUBTLE),
        );

        let nx = (raw_x as f32 / 32767.0).clamp(-1.0, 1.0);
        let ny = -(raw_y as f32 / 32767.0).clamp(-1.0, 1.0);
        let dot = Pos2::new(
            center.x + nx * (radius - 6.0),
            center.y + ny * (radius - 6.0),
        );
        p.circle_filled(dot, 6.0, theme::ELECTRIC_BLUE);
        p.circle_stroke(dot, 6.0, Stroke::new(1.5, theme::RING_GOLD));
    });
}
