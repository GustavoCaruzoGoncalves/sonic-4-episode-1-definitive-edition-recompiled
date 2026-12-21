use crate::i18n;
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};

pub fn render_about(ui: &mut egui::Ui) {
    let time = ui.input(|i| i.time);
    let (rect, _) =
        ui.allocate_exact_size(Vec2::new(ui.available_width(), 145.0), egui::Sense::hover());
    theme::paint_sonic_hero_backdrop(ui.painter(), rect, time);

    let inner = rect.shrink2(Vec2::new(26.0, 20.0));
    ui.allocate_new_ui(egui::UiBuilder::new().max_rect(inner), |ui| {
        theme::status_badge(
            ui,
            i18n::tf("about.version", &[("ver", env!("CARGO_PKG_VERSION"))]),
            theme::RING_GOLD,
        );
        ui.add_space(8.0);
        ui.label(
            RichText::new(i18n::t("about.title"))
                .size(26.0)
                .strong()
                .color(theme::TEXT_PRIMARY),
        );
        ui.label(
            RichText::new(about_description())
                .size(13.5)
                .color(theme::TEXT_SECONDARY),
        );
    });

    ui.add_space(14.0);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new(i18n::t("about.arch")).size(16.0).strong());
        ui.add_space(6.0);
        ui.label(format!("• {}", i18n::t("about.item_launcher")));
        ui.label(format!("• {}", i18n::t("about.keys")));
        ui.label(format!("• {}", i18n::t("about.item_runtime")));
        ui.label(format!("• {}", i18n::t("about.item_audio")));
        ui.label(format!(
            "• {}",
            i18n::tf("about.item_beta", &[("ver", env!("CARGO_PKG_VERSION"))])
        ));
    });

    ui.add_space(12.0);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new(i18n::t("about.credits")).size(16.0).strong());
        ui.add_space(6.0);
        ui.label(format!("• {}", i18n::t("about.credit_recomp")));
        ui.label(format!("• {}", i18n::t("about.credit_native")));
        ui.label(format!("• {}", i18n::t("about.credit_rpcs3")));
        ui.label(format!("• {}", i18n::t("about.credit_vekta")));
        ui.label(format!("• {}", i18n::t("about.credit_notices")));
    });

    ui.add_space(12.0);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new(i18n::t("about.legal")).size(16.0).strong());
        ui.add_space(6.0);
        ui.label(
            RichText::new(i18n::t("about.legal_body"))
                .size(13.0)
                .color(theme::TEXT_SECONDARY),
        );
    });
}

fn about_description() -> String {
    if cfg!(target_os = "windows") {
        i18n::t("about.desc_windows")
    } else if cfg!(target_os = "linux") {
        i18n::t("about.desc_linux")
    } else {
        i18n::tf("about.desc_other", &[("os", std::env::consts::OS)])
    }
}
