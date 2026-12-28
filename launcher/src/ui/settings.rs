//! Settings: one list of sections. Beside the page on wide windows, a page of its own on phones.

use crate::app::{LauncherApp, NavTab};
use crate::hardware::HardwareReport;
use crate::i18n::{self, t};
use crate::ui::{icons, layout, theme};
use eframe::egui::{self, Align2, FontId, Rect, Sense, Ui, Vec2};

/// (page, icon, name, what is in it).
const PAGES: [(NavTab, icons::Lines, &str, &str); if cfg!(any(switch, target_os = "android")) { 8 } else { 9 }] = [
    (NavTab::Games, icons::PACKAGE, "settings.game", "settings.game_d"),
    #[cfg(not(any(switch, target_os = "android")))]
    (NavTab::Gameplay, icons::PLAY, "gameplay.title", "gameplay.about"),
    (NavTab::Graphics, icons::MONITOR, "nav.graphics", "settings.graphics_d"),
    (NavTab::AudioInput, icons::GAMEPAD_2, "nav.audio", "settings.audio_d"),
    (NavTab::PerfOverlay, icons::ACTIVITY, "nav.perf_overlay", "settings.overlay_d"),
    (NavTab::General, icons::LANGUAGES, "settings.general", "settings.general_d"),
    (NavTab::Updates, icons::DOWNLOAD, "nav.updates", "settings.updates_d"),
    (NavTab::Diagnostics, icons::WRENCH, "settings.advanced", "settings.advanced_d"),
    (NavTab::About, icons::INFO, "nav.about", "settings.about_d"),
];

/// The pages in the order of the list.
#[cfg(switch)]
pub fn pages() -> [NavTab; 8] {
    PAGES.map(|(page, ..)| page)
}

pub fn page_name(tab: NavTab) -> Option<&'static str> {
    PAGES.iter().find(|(page, ..)| *page == tab).map(|(_, _, name, _)| *name)
}

/// The column of a wide window.
pub fn side_list(app: &mut LauncherApp, ui: &mut Ui) {
    ui.spacing_mut().item_spacing.y = 2.0;
    for (page, icon, name, _) in PAGES {
        let active = app.active_tab == page;
        let label = t(name);
        let (rect, response) = ui.allocate_exact_size(Vec2::new(ui.available_width(), 42.0), Sense::click());
        response.widget_info(|| egui::WidgetInfo::selected(egui::Role::Button, true, active, &label));
        let painter = ui.painter();
        if active || response.hovered() {
            painter.rect_filled(rect, 9, if active { theme::BG_CARD_ALT } else { theme::BG_CARD });
        }
        if response.has_focus() {
            painter.rect_stroke(rect, 9, egui::Stroke::new(2.0_f32, theme::ELECTRIC_BLUE), egui::StrokeKind::Inside);
        }
        let color = if active { theme::TEXT_PRIMARY } else { theme::TEXT_SECONDARY };
        let at = egui::pos2(rect.left() + 22.0, rect.center().y);
        icons::paint(painter, Rect::from_center_size(at, Vec2::splat(18.0)), icon, if active { theme::RING_GOLD } else { color });
        let mut font = FontId::new(14.0, theme::bold());
        let room = rect.width() - 54.0;
        let wide = painter.layout_no_wrap(label.clone(), font.clone(), color).size().x;
        font.size *= (room / wide).clamp(0.8, 1.0);
        painter.with_clip_rect(rect).text(egui::pos2(rect.left() + 44.0, rect.center().y), Align2::LEFT_CENTER, &label, font, color);
        if response.on_hover_cursor(egui::CursorIcon::PointingHand).clicked() {
            app.go_to(page);
        }
    }
}

/// The phone's settings page.
pub fn render_list(app: &mut LauncherApp, ui: &mut Ui) {
    ui.spacing_mut().item_spacing.y = 0.0;
    for (i, (page, icon, name, about)) in PAGES.into_iter().enumerate() {
        let (rect, response) = ui.allocate_exact_size(Vec2::new(ui.available_width(), 68.0), Sense::click());
        response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, true, t(name)));
        let painter = ui.painter().with_clip_rect(rect);
        if response.is_pointer_button_down_on() {
            painter.rect_filled(rect, 10, theme::BG_CARD);
        }
        let left = rect.left() + 4.0;
        icons::paint(&painter, Rect::from_center_size(egui::pos2(left + 14.0, rect.center().y), Vec2::splat(22.0)), icon, theme::TEXT_SECONDARY);
        let text = left + 44.0;
        painter.text(egui::pos2(text, rect.center().y - 10.0), Align2::LEFT_CENTER, t(name), FontId::new(15.5, theme::bold()), theme::TEXT_PRIMARY);
        let room = rect.right() - text - 30.0;
        let font = FontId::proportional(12.5);
        let mut job = egui::text::LayoutJob::simple_singleline(t(about), font, theme::TEXT_MUTED);
        job.wrap = egui::text::TextWrapping::truncate_at_width(room);
        let galley = painter.layout_job(job);
        painter.galley(egui::pos2(text, rect.center().y + 3.0), galley, theme::TEXT_MUTED);
        icons::paint(&painter, Rect::from_center_size(egui::pos2(rect.right() - 12.0, rect.center().y), Vec2::splat(18.0)), icons::CHEVRON_RIGHT, theme::TEXT_MUTED);
        if i + 1 < PAGES.len() {
            painter.hline(text..=rect.right(), rect.bottom() - 0.5, egui::Stroke::new(1.0_f32, theme::BORDER_SUBTLE));
        }
        if response.clicked() {
            app.go_to(page);
        }
    }
}

/// The launcher's language. Also on the welcome screen.
pub fn language_choice(app: &mut LauncherApp, ui: &mut Ui, width: f32) {
    let mut lang = i18n::current_language();
    let languages = i18n::supported_languages();
    let shown = languages.iter().find(|(c, _)| *c == lang).map_or("English", |(_, name)| *name);
    let options = languages.iter().map(|(code, name)| ((*code).to_string(), (*name).to_string(), true));
    if layout::choice(ui, "launcher_language", width, &mut lang, shown.to_string(), options) {
        i18n::set_language(&lang);
        app.config.language = Some(lang);
        app.hardware = HardwareReport::detect();
        app.save_config();
    }
}

pub fn render_general(app: &mut LauncherApp, ui: &mut Ui) {
    theme::section_heading(ui, &t("settings.general"), "");
    theme::card(ui, |ui| {
        layout::field(ui, &t("lang.label"), None, 0.0, |ui, w| language_choice(app, ui, w));
        let mut tips = app.suggestions.enabled();
        if layout::toggle(ui, &mut tips, &t("settings.tips"), Some(&t("settings.tips_hint"))) {
            app.suggestions.set_enabled(tips);
        }
        if app.suggestions.any_dismissed() && theme::link(ui, &t("settings.tips_reset")).clicked() {
            app.suggestions.forget_dismissed();
            app.show_toast(&t("online.saved"), false);
        }
    });
}
