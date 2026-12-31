//! The card for the first Sonic of the phone version, on the graphics page.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::classic_sonic as classic;
use crate::i18n::t;
use crate::platform::{self, PickKind};
use eframe::egui::{RichText, Ui};

pub fn card(app: &mut LauncherApp, ui: &mut Ui) {
    match classic::IMPORT.finished() {
        Some(Ok(())) => app.show_toast(&t("classic.ready"), false),
        Some(Err(e)) => app.show_toast(&e, true),
        None => {}
    }
    let root = app.paths.data_root.clone();
    let mut done = Ok(());
    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.label(theme::title(t("classic.title")));
        ui.add_space(4.0);
        let (installed, importing) = (classic::installed(&root), classic::IMPORT.running());
        let mut on = classic::is_on(&root);
        let changed = ui.add_enabled_ui(installed && !importing, |ui| layout::toggle(ui, &mut on, &t("classic.toggle"), None));
        if changed.inner {
            done = classic::set_on(&root, on);
        }
        for key in ["classic.what", if installed { "classic.ready" } else { "classic.need" }, "graphics.next_launch"] {
            ui.add_space(4.0);
            ui.label(RichText::new(t(key)).size(13.0).color(theme::TEXT_SECONDARY));
        }
        ui.add_space(8.0);
        if importing {
            ui.horizontal(|ui| {
                ui.spinner();
                ui.label(t("classic.importing"));
            });
            ui.ctx().request_repaint_after(std::time::Duration::from_millis(200));
        } else if installed {
            if layout::button(ui, t("classic.remove")).clicked() {
                done = classic::remove(&root);
            }
        } else if layout::button(ui, t("classic.choose")).clicked() {
            platform::pick(PickKind::ClassicApp);
        }
    });
    ui.add_space(8.0);
    if let Err(e) = done {
        app.show_toast(&e, true);
    }
}
