//! Nintendo Switch: the standard graphics options were chosen by measuring the game on the
//! console. The first change away from them waits for an answer here; it is not asked again
//! until they are standard again. The game's own options screen does the same.

use crate::app::LauncherApp;
use crate::config::GraphicsConfig;
use crate::i18n;
use crate::ui::{layout, theme};
use eframe::egui::{self, RichText, Ui, Vec2};

/// Stays on the page while an option is not standard.
pub fn note(app: &LauncherApp, ui: &mut Ui) {
    if !app.config.global_graphics.is_standard() {
        ui.label(RichText::new(i18n::t("switch.defaults_note")).size(12.5).color(theme::WARN_AMBER));
        ui.add_space(6.0);
    } else {
        // What follows keeps its id, and with it the controller's focus.
        ui.skip_ahead_auto_ids(1);
    }
}

/// The question, while a change waits. Returns the options to use once the player accepts them.
pub fn dialog(app: &mut LauncherApp, ui: &Ui) -> Option<GraphicsConfig> {
    app.pending_graphics.as_ref()?;
    let (mut keep, mut change) = (false, false);
    let window = egui::Window::new(i18n::t("switch.defaults_title"))
        .collapsible(false)
        .resizable(false)
        .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
        .show(ui.ctx(), |ui| {
            ui.set_max_width((ui.ctx().content_rect().width() - 80.0).min(520.0));
            crate::ui::pad_nav::claim_first(ui.ctx());
            ui.label(i18n::t("switch.defaults_body"));
            ui.add_space(12.0);
            ui.horizontal_wrapped(|ui| {
                // First, so that the controller starts on it.
                let text = i18n::t("switch.defaults_keep");
                keep = ui.add(theme::gold_button(&text, Vec2::new(150.0, 38.0))).clicked();
                change = layout::button(ui, i18n::t("switch.defaults_change")).clicked();
            });
        });
    if let Some(window) = &window {
        ui.ctx().memory_mut(|m| m.set_modal_layer(window.response.layer_id));
    }
    if keep || change {
        return app.pending_graphics.take().filter(|_| change);
    }
    None
}
