//! The frame around every page: the bar on top, the phone's bottom bar, the account corner
//! and the messages. Four areas hold everything; settings has its own list (settings.rs).

use crate::app::{LauncherApp, NavTab};
use crate::i18n::t;
use crate::ui::online::Section;
use crate::ui::{icons, settings, theme};
use eframe::egui::{self, Align, Align2, Color32, CornerRadius, FontId, Layout, Rect, RichText, Sense, Ui, Vec2};
use std::time::{Duration, Instant};

const AREAS: [(NavTab, icons::Lines, &str); 4] = [
    (NavTab::Home, icons::PLAY, "nav.play"),
    (NavTab::Online, icons::GLOBE, "nav.online"),
    (NavTab::Achievements, icons::TROPHY, "nav.achievements"),
    (NavTab::Settings, icons::SETTINGS, "nav.settings"),
];

impl NavTab {
    /// The area a page belongs to.
    pub fn area(self) -> NavTab {
        match self {
            NavTab::Home | NavTab::ImportWizard => NavTab::Home,
            NavTab::Online => NavTab::Online,
            NavTab::Achievements => NavTab::Achievements,
            _ => NavTab::Settings,
        }
    }

    /// Where "back" leads; None on the first page.
    pub fn parent(self) -> Option<NavTab> {
        match self {
            NavTab::Home => None,
            NavTab::ImportWizard | NavTab::Online | NavTab::Achievements | NavTab::Settings => Some(NavTab::Home),
            _ => Some(NavTab::Settings),
        }
    }
}

fn bar_frame(margin: egui::Margin) -> egui::Frame {
    egui::Frame::NONE.fill(theme::BG_BAR).inner_margin(margin)
}

/// A square button with only an icon. `name` is what screen readers and the tooltip say.
pub fn icon_button(ui: &mut Ui, icon: icons::Lines, name: &str, mark: bool) -> egui::Response {
    let side = if crate::platform::HANDHELD { 44.0 } else { 38.0 };
    let (rect, response) = ui.allocate_exact_size(Vec2::splat(side), Sense::click());
    if response.hovered() || response.has_focus() {
        ui.painter().rect_filled(rect, CornerRadius::same(9), theme::BG_CARD_ALT);
    }
    icons::paint(ui.painter(), Rect::from_center_size(rect.center(), Vec2::splat(20.0)), icon, theme::TEXT_SECONDARY);
    if mark {
        ui.painter().circle_filled(rect.center() + Vec2::new(8.0, -8.0), 4.5, theme::RING_GOLD);
    }
    response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, true, name));
    response.on_hover_text(name)
}

/// The player's initial in a circle, with the connection state on its edge.
pub fn avatar(ui: &mut Ui, name: &str, size: f32, state: Option<Color32>) -> egui::Response {
    let (rect, response) = ui.allocate_exact_size(Vec2::splat(size), Sense::click());
    let initial: String = name.chars().find(|c| c.is_alphanumeric()).map(|c| c.to_uppercase().collect()).unwrap_or_default();
    let painter = ui.painter();
    #[cfg(switch)]
    let pictured = crate::ui::switch_user::paint_picture(ui, rect);
    #[cfg(not(switch))]
    let pictured = false;
    if !pictured {
        painter.circle_filled(rect.center(), size * 0.5, theme::SONIC_BLUE);
        painter.text(rect.center(), Align2::CENTER_CENTER, initial, FontId::new(size * 0.46, theme::bold()), Color32::WHITE);
    }
    if let Some(color) = state {
        let at = rect.center() + Vec2::splat(size * 0.36);
        painter.circle_filled(at, size * 0.17, theme::BG_BAR);
        painter.circle_filled(at, size * 0.12, color);
    }
    response
}

impl LauncherApp {
    pub fn go_to(&mut self, tab: NavTab) {
        self.active_tab = tab;
    }

    pub fn open_online(&mut self, section: Section) {
        self.online.screens.open(section);
        self.active_tab = NavTab::Online;
    }

    fn update_waiting(&self) -> bool {
        self.updates.notification_visible(&self.config.update)
    }

    /// Notifications and the account, always in the same corner.
    fn account_corner(&mut self, ui: &mut Ui, wide: bool) {
        if self.update_waiting() && icon_button(ui, icons::DOWNLOAD, &t("updates.available"), true).clicked() {
            self.go_to(NavTab::Updates);
        }
        let Some(session) = self.online.client.session() else {
            if self.online.client.server().is_some() {
                if ui.add(theme::primary_button(&t("online.sign_in"), Vec2::new(84.0, 36.0))).clicked() {
                    self.open_online(Section::Overview);
                }
            }
            return;
        };
        let unread = self.online.unread_count > 0;
        let name = session.user.profile.display_name.clone();
        let state = crate::ui::online::connection_color(&self.online);
        // Right to left on wide bars, so the avatar ends up in the corner.
        let mut open = avatar(ui, &name, 34.0, Some(state)).on_hover_text(format!("@{}", session.user.username)).clicked();
        if wide {
            let text = RichText::new(&name).size(14.0).family(theme::bold());
            open |= ui.add(egui::Button::new(text).frame_when_inactive(false).truncate()).clicked();
        }
        if open {
            self.open_online(Section::Account);
        }
        if icon_button(ui, icons::BELL, &t("online.notifications"), unread).clicked() {
            self.open_online(Section::Inbox);
        }
    }

    pub fn render_top_bar(&mut self, ui: &mut Ui) {
        egui::Panel::top("sonic4_top_bar")
            .show_separator_line(false)
            .exact_size(68.0)
            .frame(bar_frame(egui::Margin::symmetric(24, 0)))
            .show(ui, |ui| {
                ui.horizontal_centered(|ui| {
                    if theme::logo(ui, 52.0).on_hover_cursor(egui::CursorIcon::PointingHand).clicked() {
                        self.go_to(NavTab::Home);
                    }
                    ui.add_space(14.0);
                    for (area, _, key) in AREAS {
                        self.area_tab(ui, area, &t(key));
                    }
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| self.account_corner(ui, true));
                });
            });
    }

    fn area_tab(&mut self, ui: &mut Ui, area: NavTab, label: &str) {
        let active = self.active_tab.area() == area;
        let galley = ui.painter().layout_no_wrap(label.to_owned(), FontId::new(15.0, theme::bold()), Color32::PLACEHOLDER);
        let (rect, response) = ui.allocate_exact_size(Vec2::new(galley.size().x + 28.0, 68.0), Sense::click());
        response.widget_info(|| egui::WidgetInfo::selected(egui::Role::Button, true, active, label));
        let color = if active || response.hovered() { theme::TEXT_PRIMARY } else { theme::TEXT_SECONDARY };
        let at = rect.center() - galley.size() * 0.5;
        ui.painter().galley(at, galley, color);
        if response.has_focus() {
            let ring = rect.shrink2(Vec2::new(4.0, 14.0));
            ui.painter().rect_stroke(ring, 8, egui::Stroke::new(2.0_f32, theme::ELECTRIC_BLUE), egui::StrokeKind::Inside);
        }
        let how = ui.ctx().animate_bool_responsive(response.id, active);
        if how > 0.0 {
            let half = (rect.width() * 0.5 - 14.0) * how;
            let line = Rect::from_min_max(egui::pos2(rect.center().x - half, rect.bottom() - 3.0), egui::pos2(rect.center().x + half, rect.bottom()));
            ui.painter().rect_filled(line, 2, theme::RING_GOLD);
        }
        if response.on_hover_cursor(egui::CursorIcon::PointingHand).clicked() {
            self.go_to(area);
        }
    }

    /// Phones: the logo on the four main pages, the way back on the others.
    pub fn render_phone_bar(&mut self, ui: &mut Ui) {
        let tab = self.active_tab;
        egui::Panel::top("sonic4_phone_bar")
            .show_separator_line(false)
            .exact_size(58.0)
            .frame(bar_frame(egui::Margin::symmetric(12, 0)))
            .show(ui, |ui| {
                ui.horizontal_centered(|ui| {
                    let parent = tab.parent().filter(|_| tab != tab.area());
                    if let Some(parent) = parent {
                        let name = t(settings::page_name(tab).unwrap_or("nav.import"));
                        let back = icon_button(ui, icons::CHEVRON_LEFT, &t("common.back"), false);
                        let text = ui.add(egui::Label::new(theme::title(name)).sense(Sense::click()));
                        if back.clicked() || text.clicked() {
                            self.go_to(parent);
                        }
                    } else {
                        theme::logo(ui, 44.0);
                        let key = AREAS.iter().find(|(a, ..)| *a == tab.area()).map_or("nav.play", |(.., key)| key);
                        ui.label(RichText::new(t(key)).size(18.0).family(theme::bold()));
                    }
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| self.account_corner(ui, false));
                });
            });
    }

    pub fn render_bottom_bar(&mut self, ui: &mut Ui) {
        egui::Panel::bottom("sonic4_bottom_bar")
            .show_separator_line(false)
            .exact_size(64.0)
            .frame(bar_frame(egui::Margin::symmetric(4, 0)))
            .show(ui, |ui| {
                ui.spacing_mut().item_spacing.x = 0.0;
                let width = ui.available_width() / AREAS.len() as f32;
                ui.horizontal(|ui| {
                    for (area, icon, key) in AREAS {
                        let mark = (area == NavTab::Online && self.online.unread_count > 0)
                            || (area == NavTab::Settings && self.update_waiting());
                        if bottom_tab(ui, width, icon, &t(key), self.active_tab.area() == area, mark) {
                            // Tapping the current area leads back to its first page.
                            self.go_to(area);
                        }
                    }
                });
            });
    }

    pub fn render_toast(&mut self, ctx: &egui::Context, mobile: bool) {
        let Some(toast) = &self.toast else { return };
        if Instant::now() >= toast.expires_at {
            self.toast = None;
            return;
        }
        let (icon, color) = if toast.is_error { (icons::CIRCLE_ALERT, theme::ERR_CRIMSON) } else { (icons::CHECK, theme::EMERALD_OK) };
        let offset = Vec2::new(0.0, if mobile { -78.0 } else { -24.0 });
        let max_width = (ctx.content_rect().width() - 90.0).min(520.0);
        let area = egui::Area::new(egui::Id::unique("sonic4_toast"))
            .order(egui::Order::Foreground)
            .sense(Sense::click())
            .anchor(Align2::CENTER_BOTTOM, offset)
            .show(ctx, |ui| {
                floating_frame().inner_margin(egui::Margin::symmetric(16, 12)).show(ui, |ui| {
                    ui.set_max_width(max_width);
                    ui.horizontal(|ui| {
                        icons::show(ui, icon, 18.0, color);
                        ui.add(egui::Label::new(RichText::new(&toast.text).size(13.5)).wrap());
                    });
                });
            });
        if area.response.clicked() {
            self.toast = None;
        }
        ctx.request_repaint_after(Duration::from_millis(250));
    }
}

/// Something above the page: messages and suggestions.
pub fn floating_frame() -> egui::Frame {
    egui::Frame::NONE
        .fill(theme::BG_CARD_ALT)
        .corner_radius(CornerRadius::same(12))
        .shadow(egui::Shadow { offset: [0, 8], blur: 28, spread: 0, color: Color32::from_black_alpha(150) })
}

fn bottom_tab(ui: &mut Ui, width: f32, icon: icons::Lines, label: &str, active: bool, mark: bool) -> bool {
    let (rect, response) = ui.allocate_exact_size(Vec2::new(width, 64.0), Sense::click());
    response.widget_info(|| egui::WidgetInfo::selected(egui::Role::Button, true, active, label));
    let color = if active { theme::RING_GOLD } else { theme::TEXT_SECONDARY };
    let painter = ui.painter();
    let center = egui::pos2(rect.center().x, rect.top() + 23.0);
    icons::paint(painter, Rect::from_center_size(center, Vec2::splat(24.0)), icon, color);
    let mut font = FontId::new(11.5, theme::bold());
    let wide = painter.layout_no_wrap(label.to_owned(), font.clone(), color).size().x;
    font.size *= ((width - 6.0) / wide).min(1.0);
    painter.text(egui::pos2(rect.center().x, rect.top() + 48.0), Align2::CENTER_CENTER, label, font, color);
    if mark {
        painter.circle_filled(center + Vec2::new(12.0, -10.0), 4.5, theme::RING_GOLD);
    }
    response.clicked()
}
