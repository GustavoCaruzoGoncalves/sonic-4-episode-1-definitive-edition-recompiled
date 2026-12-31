//! The card for the textures of the iPhone version, on the graphics page.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::i18n::t;
use crate::phone_textures as phone;
use crate::platform::{self, PickKind};
use eframe::egui::{RichText, Ui};

pub fn card(app: &mut LauncherApp, ui: &mut Ui) {
    match phone::finished() {
        Some(Ok(())) => app.show_toast(&t("phone.ready"), false),
        Some(Err(e)) => app.show_toast(&e, true),
        None => {}
    }
    let root = app.paths.data_root.clone();
    let mut done = Ok(());
    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.label(theme::title(t("phone.title")));
        ui.add_space(4.0);
        let installed = phone::installed(&root);
        let mut on = phone::enabled(&root);
        if ui.add_enabled_ui(installed, |ui| layout::toggle(ui, &mut on, &t("phone.toggle"), None)).inner {
            done = phone::enable(&root, on);
        }
        for key in ["phone.what", if installed { "phone.ready" } else { "phone.need" }, "graphics.next_launch"] {
            ui.add_space(4.0);
            ui.label(RichText::new(t(key)).size(13.0).color(theme::TEXT_SECONDARY));
        }
        ui.add_space(8.0);
        if phone::importing() {
            ui.horizontal(|ui| {
                ui.spinner();
                ui.label(t("phone.importing"));
            });
            ui.ctx().request_repaint_after(std::time::Duration::from_millis(200));
        } else if installed {
            if layout::button(ui, t("phone.remove")).clicked() {
                done = phone::remove(&root);
            }
        } else if layout::button(ui, t("phone.choose")).clicked() {
            platform::pick(PickKind::PhoneApp);
        }
    });
    ui.add_space(8.0);
    if let Err(e) = done {
        app.show_toast(&e, true);
    }
}
