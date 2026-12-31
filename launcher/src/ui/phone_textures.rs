//! The card for the textures of the phone version, on the graphics page.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::i18n::t;
use crate::phone_textures as phone;
use crate::platform::{self, PickKind};
use eframe::egui::{RichText, Ui};

pub fn card(app: &mut LauncherApp, ui: &mut Ui) {
    match phone::IMPORT.finished() {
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
        let mut mode = phone::mode(&root);
        let label = |m: phone::Mode| t(&format!("phone.mode.{}", m.name()));
        let current = label(mode);
        let picked = ui.add_enabled_ui(installed && !phone::IMPORT.running(), |ui| {
            layout::field(ui, &t("phone.mode"), None, 300.0, |ui, w| {
                layout::choice(ui, "phone_textures", w, &mut mode, current, phone::Mode::ALL.map(|m| (m, label(m), true)))
            })
        });
        if picked.inner {
            done = phone::set_mode(&root, mode);
        }
        let about = format!("phone.what.{}", mode.name());
        for key in [about.as_str(), if installed { "phone.ready" } else { "phone.need" }, "graphics.next_launch"] {
            ui.add_space(4.0);
            ui.label(RichText::new(t(key)).size(13.0).color(theme::TEXT_SECONDARY));
        }
        ui.add_space(8.0);
        if phone::IMPORT.running() {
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
