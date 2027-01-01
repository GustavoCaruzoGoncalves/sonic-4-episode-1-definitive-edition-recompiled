//! The first page: play, and what is going on in the player's account and the community.

use crate::app::{LauncherApp, NavTab};
use crate::catalog::GameInstallStatus;
use crate::i18n::{t, tf};
use crate::runtime::AudioKeyVerdict;
use crate::ui::online::{discord, overview, progress};
use crate::ui::{icons, layout, theme};
use eframe::egui::{self, Color32, CornerRadius, FontId, Rect, RichText, Sense, Ui, Vec2};

/// Splash Hill behind the whole page, darker where text goes. It stands still while the
/// game runs, which needs the machine for itself.
pub fn background(ui: &Ui, room: Rect, game_running: bool) {
    let compact = layout::is_compact(ui);
    let picture = if compact { room.with_max_y(room.top() + (room.height() * 0.5).min(420.0)) } else { room };
    let painter = ui.painter().with_clip_rect(room);
    super::stage_video::paint(ui, picture, !game_running, Color32::from_gray(if compact { 190 } else { 205 }));
    let deep = |a: u8| Color32::from_rgba_unmultiplied(theme::BG_DEEP.r(), theme::BG_DEEP.g(), theme::BG_DEEP.b(), a);
    if compact {
        theme::gradient(&painter, picture, deep(40), theme::BG_DEEP, false);
        return;
    }
    theme::gradient(&painter, picture.with_max_x(picture.center().x), deep(215), deep(90), true);
    theme::gradient(&painter, picture.with_min_x(picture.center().x), deep(90), deep(150), true);
    theme::gradient(&painter, picture.with_min_y(picture.center().y), deep(0), deep(235), false);
}

/// The one big button of the launcher.
fn action(ui: &mut Ui, icon: Option<icons::Lines>, text: &str, width: f32) -> bool {
    let (rect, response) = ui.allocate_exact_size(Vec2::new(width, 60.0), Sense::click());
    response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, true, text));
    let lit = ui.ctx().animate_bool_responsive(response.id, response.hovered());
    let fill = theme::RING_GOLD.lerp_to_gamma(Color32::from_rgb(255, 220, 122), lit);
    let rect = if response.is_pointer_button_down_on() { rect.shrink(1.5) } else { rect };
    let painter = ui.painter();
    painter.rect_filled(rect, CornerRadius::same(12), fill);
    if response.has_focus() {
        painter.rect_stroke(rect.expand(3.0), 15, egui::Stroke::new(2.0_f32, Color32::WHITE), egui::StrokeKind::Outside);
    }
    let mut font = FontId::new(20.0, theme::display());
    let measure = |font: &FontId| painter.layout_no_wrap(text.to_owned(), font.clone(), theme::ON_GOLD);
    let room = rect.width() - 76.0;
    font.size *= (room / measure(&font).size().x).min(1.0);
    let galley = measure(&font);
    let total = 20.0 + 14.0 + galley.size().x;
    let left = rect.center().x - total * 0.5;
    let at = egui::pos2(left + 10.0, rect.center().y);
    match icon {
        Some(lines) => icons::paint(painter, Rect::from_center_size(at, Vec2::splat(22.0)), lines, theme::ON_GOLD),
        None => icons::paint_play(painter, at, 17.0, theme::ON_GOLD),
    }
    painter.galley(egui::pos2(left + 34.0, rect.center().y - galley.size().y * 0.5), galley, theme::ON_GOLD);
    response.on_hover_cursor(egui::CursorIcon::PointingHand).clicked()
}

fn play_block(app: &mut LauncherApp, ui: &mut Ui, width: f32) {
    let status = app.selected_game_record().map(|r| r.status.clone());
    let session = app.runtime.current_session();
    if app.runtime.is_running() {
        #[cfg(any(target_os = "android", switch))]
        if action(ui, None, &t("home.return_game"), width) {
            if let Err(e) = crate::platform::start_game() {
                app.show_toast(&e, true);
            }
        }
        #[cfg(not(any(target_os = "android", switch)))]
        ui.label(RichText::new(t("home.running")).size(18.0).family(theme::bold()));
        let size = Vec2::new(width.min(220.0), 44.0);
        if ui.add_sized(size, theme::danger_button(&t("home.stop"), size)).clicked() {
            app.stop_running_game();
        }
        // The one thing about a running session the player can act on.
        if session.is_some_and(|s| matches!(s.audio_key, AudioKeyVerdict::Failed(_))) {
            ui.label(RichText::new(t("home.audio_fail")).color(theme::ERR_CRIMSON));
        }
        return;
    }
    match status {
        Some(GameInstallStatus::PreparedReady) => {
            let starting = app.launch_in > 0;
            let label = if app.preparing.is_some() {
                let part = sonic4_l10n::mods::progress() * 100.0;
                tf("home.preparing", &[("part", &format!("{part:.0}"))])
            } else {
                t(if starting { "toast.started" } else { "home.play" })
            };
            if action(ui, None, &label, width) && !starting {
                app.request_launch();
            }
            #[cfg(not(switch))]
            if !starting {
                automatic_line(app, ui);
            }
        }
        Some(GameInstallStatus::NotImported) | None => {
            if action(ui, Some(icons::DOWNLOAD), &t("home.import"), width) {
                app.go_to(NavTab::ImportWizard);
            }
            ui.label(RichText::new(t("home.not_installed")).color(theme::TEXT_SECONDARY));
        }
        Some(status) => {
            if action(ui, Some(icons::WRENCH), &t("home.manage"), width) {
                app.go_to(NavTab::Games);
            }
            ui.label(RichText::new(status.label_pt()).color(theme::WARN_AMBER));
        }
    }
    // A game that closed with an error deserves a word and the way to the details.
    if let Some(code) = session.and_then(|s| s.exit_code).filter(|c| *c != 0) {
        ui.horizontal_wrapped(|ui| {
            icons::show(ui, icons::CIRCLE_ALERT, 16.0, theme::WARN_AMBER);
            ui.label(RichText::new(tf("home.last_session", &[("code", &code.to_string())])).size(13.0));
            if theme::link(ui, &t("home.view_diag")).clicked() {
                app.go_to(NavTab::Diagnostics);
            }
        });
    }
    save_line(app, ui);
}

/// Until this device was measured, or when that is out of date.
#[cfg(not(switch))]
fn automatic_line(app: &mut LauncherApp, ui: &mut Ui) {
    let g = &app.config.global_graphics;
    let profile = &app.auto.profile;
    if !crate::auto_graphics::active(g) || app.auto.running.is_some() {
        return;
    }
    let text = match (profile.choice(g.auto_mode), profile.stale(&app.auto.device)) {
        (None, _) => "auto.none",
        (_, Some(why)) => why.key(),
        _ => return,
    };
    ui.horizontal_wrapped(|ui| {
        ui.label(RichText::new(t(text)).size(13.0).color(theme::TEXT_SECONDARY));
        if theme::link(ui, &t("auto.run")).clicked() {
            app.optimize_graphics();
            app.go_to(NavTab::Graphics);
        }
    });
}

/// Progress in the save on this device.
fn save_line(app: &mut LauncherApp, ui: &mut Ui) {
    let Some(Ok(Some(save))) = progress::local(&mut app.online) else { return };
    let acts = tf("online.acts", &[("n", &save.acts_recorded().to_string()), ("total", &save.acts.len().to_string())]);
    let emeralds = tf("online.emeralds", &[("n", &save.emerald_count().to_string())]);
    // On a narrow phone the line breaks between the two facts, not inside one.
    let line = format!("{acts}  ·  {emeralds}");
    let font = egui::FontId::proportional(13.5);
    let width = ui.painter().layout_no_wrap(line.clone(), font, theme::TEXT_PRIMARY).size().x;
    let line = if width > ui.available_width() { format!("{acts}\n{emeralds}") } else { line };
    ui.label(RichText::new(line).size(13.5).color(theme::TEXT_PRIMARY));
}

fn update_line(app: &mut LauncherApp, ui: &mut Ui) {
    if !app.updates.notification_visible(&app.config.update) {
        return;
    }
    let version = app.updates.snapshot().latest_version;
    theme::card_frame().inner_margin(egui::Margin::symmetric(14, 8)).show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            icons::show(ui, icons::DOWNLOAD, 18.0, theme::RING_GOLD);
            ui.label(RichText::new(format!("{} · v{version}", t("updates.available"))).size(13.5).family(theme::bold()));
            if theme::link(ui, &t("updates.view")).clicked() {
                app.go_to(NavTab::Updates);
            }
            if crate::ui::shell::icon_button(ui, icons::X, &t("updates.later"), false).clicked() {
                app.config.update.dismissed_tag = app.updates.dismiss_tag();
                app.save_config();
            }
        });
    });
}

/// The logo, and beside it the episode that comes next. Never wider than `width`.
fn logos(ui: &mut Ui, size: f32, width: f32) {
    const NEXT: f32 = 0.62;
    const GAP: f32 = 14.0;
    let size = size.min((width - GAP) / (1.0 + NEXT));
    let next = size * NEXT;
    ui.allocate_ui_with_layout(Vec2::new(size + GAP + next, size), egui::Layout::left_to_right(egui::Align::Center), |ui| {
        ui.spacing_mut().item_spacing.x = GAP;
        theme::logo(ui, size);
        let text = t("home.episode2");
        let mut font = FontId::new((next * 0.125).max(13.0), theme::display());
        let line = |font: &FontId| ui.painter().layout_no_wrap(text.clone(), font.clone(), theme::RING_GOLD);
        font.size *= (next / line(&font).size().x).min(1.0);
        let line = line(&font);
        let height = next + 6.0 + line.size().y;
        let (rect, response) = ui.allocate_exact_size(Vec2::new(next, height), Sense::hover());
        response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Label, true, format!("Sonic 4: Episode II, {text}")));
        theme::episode2(ui, Rect::from_min_size(rect.min, Vec2::splat(next)));
        let at = egui::pos2(rect.center().x - line.size().x * 0.5, rect.bottom() - line.size().y);
        ui.painter().galley_with_override_text_color(at + Vec2::splat(1.5), line.clone(), Color32::from_black_alpha(170));
        ui.painter().galley(at, line, theme::RING_GOLD);
    });
}

pub fn render_home(app: &mut LauncherApp, ui: &mut Ui) {
    if layout::is_compact(ui) {
        ui.spacing_mut().item_spacing.y = 12.0;
        ui.vertical_centered(|ui| {
            let room = ui.available_width();
            logos(ui, (ui.ctx().content_rect().height() * 0.27).clamp(130.0, 230.0), room);
            let width = ui.available_width().min(460.0);
            play_block(app, ui, width);
        });
        ui.add_space(4.0);
        update_line(app, ui);
        overview::home_panel(app, ui);
        discord::row(app, ui);
        ui.add_space(8.0);
        return;
    }
    let height = ui.available_height();
    let side = (ui.available_width() * 0.36).clamp(286.0, 372.0);
    ui.horizontal_top(|ui| {
        let main = ui.available_width() - side - 28.0;
        ui.vertical(|ui| {
            ui.set_width(main);
            ui.spacing_mut().item_spacing.y = 12.0;
            let logo = (height * 0.5).clamp(120.0, 320.0);
            let content = logo + 190.0;
            ui.add_space(((height - content) * 0.45).max(0.0));
            logos(ui, logo, main);
            play_block(app, ui, main.min(320.0));
        });
        ui.add_space(18.0);
        ui.vertical(|ui| {
            ui.set_width(side);
            ui.spacing_mut().item_spacing.y = 12.0;
            update_line(app, ui);
            overview::home_panel(app, ui);
            discord::row(app, ui);
        });
    });
}
