use crate::app::{LauncherApp, NavTab};
use crate::i18n;
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};

pub fn render_welcome(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let time = ui.input(|i| i.time);

    // Hero banner
    let (rect, _) =
        ui.allocate_exact_size(Vec2::new(ui.available_width(), 190.0), egui::Sense::hover());
    theme::paint_sonic_hero_backdrop(ui.painter(), rect, time);

    let text_rect = rect.shrink2(Vec2::new(28.0, 24.0));
    ui.allocate_new_ui(egui::UiBuilder::new().max_rect(text_rect), |ui| {
        theme::status_badge(ui, platform_badge(), theme::ELECTRIC_BLUE);
        ui.add_space(10.0);
        ui.label(
            RichText::new(i18n::t("welcome.title"))
                .size(28.0)
                .strong()
                .color(theme::TEXT_PRIMARY),
        );
        ui.add_space(4.0);
        ui.label(
            RichText::new(if cfg!(target_os = "linux") {
                i18n::t("welcome.linux")
            } else {
                i18n::t("welcome.windows")
            })
            .size(14.0)
            .color(theme::TEXT_SECONDARY),
        );
    });

    ui.add_space(18.0);

    ui.columns(3, |cols| {
        theme::card_frame().show(&mut cols[0], |ui| {
            theme::status_badge(
                ui,
                i18n::tf("welcome.step_n", &[("n", "1")]),
                theme::ELECTRIC_BLUE,
            );
            ui.add_space(8.0);
            ui.label(RichText::new(i18n::t("welcome.step1")).size(16.0).strong());
            ui.add_space(4.0);
            ui.label(
                RichText::new(i18n::t("welcome.step1d"))
                    .size(13.0)
                    .color(theme::TEXT_SECONDARY),
            );
        });

        theme::card_frame().show(&mut cols[1], |ui| {
            theme::status_badge(
                ui,
                i18n::tf("welcome.step_n", &[("n", "2")]),
                theme::RING_GOLD,
            );
            ui.add_space(8.0);
            ui.label(RichText::new(i18n::t("welcome.step2")).size(16.0).strong());
            ui.add_space(4.0);
            ui.label(
                RichText::new(i18n::t("welcome.step2d"))
                    .size(13.0)
                    .color(theme::TEXT_SECONDARY),
            );
        });

        theme::card_frame().show(&mut cols[2], |ui| {
            theme::status_badge(
                ui,
                i18n::tf("welcome.step_n", &[("n", "3")]),
                theme::EMERALD_OK,
            );
            ui.add_space(8.0);
            ui.label(RichText::new(i18n::t("welcome.step3")).size(16.0).strong());
            ui.add_space(4.0);
            ui.label(
                RichText::new(i18n::t("welcome.step3d"))
                    .size(13.0)
                    .color(theme::TEXT_SECONDARY),
            );
        });
    });

    ui.add_space(18.0);

    theme::card_frame().show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.label(
                RichText::new(i18n::t("welcome.gpu"))
                    .strong()
                    .color(theme::TEXT_SECONDARY),
            );
            ui.label(RichText::new(app.hardware.primary_gpu_name()).strong());
            ui.separator();
            ui.label(
                RichText::new(i18n::t("welcome.vulkan"))
                    .strong()
                    .color(theme::TEXT_SECONDARY),
            );
            if app.hardware.vulkan_available {
                theme::status_badge(ui, i18n::t("welcome.ok"), theme::EMERALD_OK);
            } else {
                theme::status_badge(ui, i18n::t("welcome.unavailable"), theme::ERR_CRIMSON);
            }
            ui.separator();
            ui.label(
                RichText::new(i18n::t("welcome.monitor"))
                    .strong()
                    .color(theme::TEXT_SECONDARY),
            );
            ui.label(format!(
                "{} @ {} Hz",
                app.hardware.display_resolution, app.hardware.display_refresh_hz
            ));
        });
    });

    ui.add_space(18.0);

    ui.horizontal(|ui| {
        if ui
            .add(theme::gold_button(
                &i18n::t("home.import"),
                Vec2::new(280.0, 44.0),
            ))
            .clicked()
        {
            app.config.first_launch_completed = true;
            app.save_config();
            app.active_tab = NavTab::ImportWizard;
        }
        ui.add_space(8.0);
        if ui
            .add(theme::primary_button(
                &i18n::t("welcome.goto_home"),
                Vec2::new(200.0, 44.0),
            ))
            .clicked()
        {
            app.config.first_launch_completed = true;
            app.save_config();
            app.active_tab = NavTab::Home;
        }
    });
}

fn platform_badge() -> String {
    if cfg!(target_os = "windows") {
        i18n::t("welcome.badge_windows")
    } else if cfg!(target_os = "linux") {
        i18n::t("welcome.badge_linux")
    } else {
        "NATIVE RECOMPILATION".to_string()
    }
}
