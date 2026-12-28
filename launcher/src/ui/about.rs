use crate::i18n::{t, tf};
use crate::ui::{layout, theme};
use eframe::egui::{self, RichText, Ui};

pub fn render_about(ui: &mut Ui) {
    ui.horizontal(|ui| {
        theme::logo(ui, if layout::is_compact(ui) { 92.0 } else { 128.0 });
        ui.vertical(|ui| {
            ui.add_space(12.0);
            ui.add(egui::Label::new(RichText::new(t("about.title")).size(22.0).family(theme::display())).wrap());
            ui.label(tf("about.version", &[("ver", env!("CARGO_PKG_VERSION"))]));
            ui.label(RichText::new(description()).size(13.0).color(theme::TEXT_SECONDARY));
        });
    });
    ui.add_space(12.0);
    let version = [("ver", env!("CARGO_PKG_VERSION"))];
    block(ui, "about.legal", &[t("about.legal_sega"), t("about.legal_body"), t("about.keys")]);
    block(
        ui,
        "about.credits",
        &["about.credit_recomp", "about.credit_native", "about.credit_rpcs3", "about.credit_vekta", "about.credit_notices"].map(t),
    );
    block(ui, "about.arch", &[t("about.item_launcher"), t("about.item_runtime"), t("about.item_audio"), tf("about.item_version", &version)]);
}

fn block(ui: &mut Ui, title: &str, lines: &[String]) {
    theme::card(ui, |ui| {
        ui.label(theme::title(t(title)));
        ui.add_space(2.0);
        for line in lines {
            ui.label(RichText::new(line).size(13.0).color(theme::TEXT_SECONDARY));
        }
    });
    ui.add_space(8.0);
}

fn description() -> String {
    if cfg!(target_os = "windows") {
        t("about.desc_windows")
    } else if cfg!(target_os = "android") {
        t("about.desc_android")
    } else if crate::platform::IS_SWITCH {
        t("about.desc_switch")
    } else if cfg!(target_os = "linux") {
        t("about.desc_linux")
    } else {
        tf("about.desc_other", &[("os", std::env::consts::OS)])
    }
}
