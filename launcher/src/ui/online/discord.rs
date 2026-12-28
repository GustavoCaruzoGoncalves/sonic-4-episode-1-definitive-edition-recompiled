//! The official community. The invite lives in the shared contracts crate; the symbol is
//! Discord's own file (assets/discord_symbol_white.svg), unedited and next to the brand
//! name, as https://discord.com/branding asks.

use crate::app::{LauncherApp, NavTab};
use crate::i18n::t;
use crate::platform;
use crate::ui::{icons, theme};
use eframe::egui::{self, Align2, Color32, FontId, Rect, Sense, Ui, Vec2};
use sonic4_online_client::contracts::DISCORD_INVITE_URL;

const SYMBOL: &[u8] = include_bytes!("../../../assets/discord_symbol_white.png");
const SYMBOL_SIZE: Vec2 = Vec2::new(24.0, 18.0);

/// Opens the invite in the browser or the Discord app.
pub fn open() -> Result<(), String> {
    if platform::open_url(DISCORD_INVITE_URL) {
        Ok(())
    } else {
        Err(format!("{}\n{DISCORD_INVITE_URL}", t("discord.open_failed")))
    }
}

/// One line that leads to the community.
pub fn row(app: &mut LauncherApp, ui: &mut Ui) {
    if app.active_tab == NavTab::Home && app.suggestions.inviting_to_discord() {
        return; // the suggestion on screen says the same
    }
    let (rect, response) = ui.allocate_exact_size(Vec2::new(ui.available_width(), 58.0), Sense::click());
    response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Link, true, "Discord"));
    let painter = ui.painter().with_clip_rect(rect.intersect(ui.clip_rect()));
    let lit = response.hovered() || response.has_focus();
    painter.rect_filled(rect, theme::RADIUS, if lit { theme::BG_CARD_ALT } else { theme::BG_CARD.gamma_multiply(0.92) });
    if let Some(texture) = theme::picture(ui, "discord_symbol", SYMBOL) {
        let at = Rect::from_center_size(egui::pos2(rect.left() + 30.0, rect.center().y), SYMBOL_SIZE);
        painter.image(texture.id(), at, Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), Color32::WHITE);
    }
    let x = rect.left() + 56.0;
    painter.text(egui::pos2(x, rect.center().y - 9.0), Align2::LEFT_CENTER, "Discord", FontId::new(14.5, theme::bold()), theme::TEXT_PRIMARY);
    let mut job = egui::text::LayoutJob::simple_singleline(t("discord.join"), FontId::proportional(12.5), theme::TEXT_SECONDARY);
    job.wrap = egui::text::TextWrapping::truncate_at_width(rect.right() - x - 38.0);
    let galley = painter.layout_job(job);
    painter.galley(egui::pos2(x, rect.center().y + 2.0), galley, theme::TEXT_SECONDARY);
    let end = Rect::from_center_size(egui::pos2(rect.right() - 22.0, rect.center().y), Vec2::splat(16.0));
    icons::paint(&painter, end, icons::EXTERNAL_LINK, theme::TEXT_MUTED);
    if response.on_hover_cursor(egui::CursorIcon::PointingHand).on_hover_text(DISCORD_INVITE_URL).clicked() {
        app.open_discord();
    }
}
