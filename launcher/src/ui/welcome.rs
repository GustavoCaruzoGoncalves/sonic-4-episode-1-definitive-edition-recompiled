//! First launch: what is needed to play, and the way there.

use crate::app::{LauncherApp, NavTab};
use crate::i18n::{t, tf};
use crate::ui::{layout, settings, theme};
use eframe::egui::{self, RichText, Vec2};

pub fn render_welcome(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let compact = layout::is_compact(ui);
    let width = ui.available_width().min(560.0);
    ui.vertical_centered(|ui| {
        ui.add_space(if compact { 6.0 } else { (ui.available_height() - 640.0).max(0.0) * 0.4 });
        theme::logo(ui, if compact { 150.0 } else { 190.0 });
        ui.add(egui::Label::new(RichText::new(t("welcome.title")).size(if compact { 23.0 } else { 28.0 }).family(theme::display())).wrap());
        ui.add_space(8.0);
        ui.allocate_ui_with_layout(Vec2::new(width, 0.0), egui::Layout::top_down(egui::Align::Min), |ui| {
            ui.set_width(width);
            steps(ui);
            ui.add_space(6.0);
            layout::field(ui, &t("lang.label"), None, 0.0, |ui, w| settings::language_choice(app, ui, w));
            if !app.hardware.vulkan_available {
                ui.label(RichText::new(format!("{} {}", t("welcome.vulkan"), t("welcome.unavailable"))).color(theme::ERR_CRIMSON));
            }
            ui.add_space(8.0);
            layout::actions(ui, |ui| {
                let label = t("home.import");
                if ui.add(theme::gold_button(&label, layout::action_size(ui, Vec2::new(250.0, 48.0))).wrap()).clicked() {
                    leave(app, NavTab::ImportWizard);
                }
                if theme::link(ui, &t("welcome.goto_home")).clicked() {
                    leave(app, NavTab::Home);
                }
            });
        });
    });
}

fn leave(app: &mut LauncherApp, tab: NavTab) {
    app.config.first_launch_completed = true;
    app.save_config();
    app.go_to(tab);
}

fn steps(ui: &mut egui::Ui) {
    for n in ["1", "2", "3"] {
        ui.horizontal_top(|ui| {
            let (rect, response) = ui.allocate_exact_size(Vec2::splat(32.0), egui::Sense::hover());
            response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Label, true, tf("welcome.step_n", &[("n", n)])));
            ui.painter().circle_filled(rect.center(), 15.0, theme::BG_CARD_ALT);
            let font = egui::FontId::new(14.0, theme::bold());
            ui.painter().text(rect.center(), egui::Align2::CENTER_CENTER, n, font, theme::RING_GOLD);
            ui.vertical(|ui| {
                ui.spacing_mut().item_spacing.y = 2.0;
                ui.label(theme::title(t(&format!("welcome.step{n}"))));
                ui.label(RichText::new(t(&format!("welcome.step{n}d"))).size(13.0).color(theme::TEXT_SECONDARY));
            });
        });
        ui.add_space(6.0);
    }
}
