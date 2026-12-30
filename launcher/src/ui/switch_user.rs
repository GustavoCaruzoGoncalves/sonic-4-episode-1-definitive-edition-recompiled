//! The console's user: their picture, and whose the progress is that was here before.

use crate::app::LauncherApp;
use crate::i18n::{t, tf};
use crate::online::Claim;
use crate::platform::switch::console_user;
use crate::ui::theme;
use eframe::egui::{self, Rect, Ui, Vec2};

/// Asked once, by the first user of a console that has several.
pub fn dialog(app: &mut LauncherApp, ui: &Ui) {
    let (true, Some(user)) = (app.online.claim == Claim::Ask, console_user()) else { return };
    let mut answer = None;
    crate::ui::pad_nav::window(ui.ctx(), "claim", Vec2::new(540.0, 220.0), |ui| {
            ui.label(theme::title(t("accounts.title")));
            ui.add_space(8.0);
            ui.label(tf("accounts.claim", &[("name", &user.name)]));
            ui.add_space(12.0);
            ui.horizontal_wrapped(|ui| {
                if ui.add(theme::gold_button(&t("accounts.claim_yes"), Vec2::new(150.0, 38.0))).clicked() {
                    answer = Some(true);
                }
                if crate::ui::layout::button(ui, t("accounts.claim_no")).clicked() {
                    answer = Some(false);
                }
            });
    });
    if let Some(mine) = answer {
        app.online.answer_claim(mine);
    }
}

/// The picture the user chose on the console, round. False without one.
pub fn paint_picture(ui: &Ui, at: Rect) -> bool {
    let id = egui::Id::new("console_user_picture");
    let kept: Option<Option<egui::TextureHandle>> = ui.ctx().data(|d| d.get_temp(id));
    let texture = kept.unwrap_or_else(|| {
        let texture = read().map(|image| ui.ctx().load_texture("console_user", image, egui::TextureOptions::LINEAR));
        ui.ctx().data_mut(|d| d.insert_temp(id, texture.clone()));
        texture
    });
    let Some(texture) = texture else { return false };
    let all = Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0));
    egui::Image::new(&texture).uv(all).corner_radius(at.width() * 0.5).paint_at(ui, at);
    true
}

fn read() -> Option<egui::ColorImage> {
    let bytes = std::fs::read(console_user()?.picture.as_ref()?).ok()?;
    let side = |at: usize| Some(u32::from_le_bytes(bytes.get(at..at + 4)?.try_into().ok()?) as usize);
    let (w, h) = (side(0)?, side(4)?);
    let pixels = bytes.get(8..).filter(|p| w <= 512 && h <= 512 && p.len() == w * h * 4)?;
    Some(egui::ColorImage::from_rgba_unmultiplied([w, h], pixels))
}
