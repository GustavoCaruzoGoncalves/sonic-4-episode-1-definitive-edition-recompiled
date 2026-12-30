//! Using the launcher with a controller only (Nintendo Switch).
//!
//! egui moves the keyboard focus with the arrow keys and presses with Enter, which the host
//! loop sends for the directional pad and A. This adds what a controller needs on top: there
//! is always something focused, the page follows it, it is easy to see, and the shoulder
//! buttons change pages.

use crate::app::{LauncherApp, NavTab};
use crate::i18n::t;
use crate::platform::switch;
use crate::ui::{next_row, settings, theme};
use eframe::egui::{self, Align, FocusDirection, FontFamily, FontId, Id, LayerId, Layout, Rect, RichText, Stroke, Ui, Vec2};
use std::collections::HashMap;

/// Buttons that act on the launcher instead of on a widget, set by the host loop.
#[derive(Clone, Copy, Default)]
pub struct Pressed {
    /// L is -1, R is 1.
    pub area: i32,
    /// ZL is -1, ZR is 1.
    pub page: i32,
    pub plus: bool,
    /// The right stick, in points for this frame.
    pub scroll: f32,
    /// The last input came from a controller, not from the touch screen.
    pub active: bool,
}

#[derive(Clone, Default)]
struct Memory {
    pressed: Pressed,
    last: HashMap<(NavTab, Option<LayerId>), Id>,
    shown: Option<Id>,
    /// Up or down was pressed: the direction, what had the focus, and frames since.
    step: Option<(f32, Option<Id>, u8)>,
    /// Rows of options drawn in this frame and in the one before.
    rows: Vec<Rect>,
    rows_before: Vec<Rect>,
    /// What the page shows of itself; the bars around it are outside.
    view: Option<(LayerId, Rect)>,
    /// `up_down` moved the focus in this frame.
    stepped: bool,
}

fn id() -> Id {
    Id::unique("pad_nav")
}

pub fn set(ctx: &egui::Context, pressed: Pressed) {
    ctx.data_mut(|d| d.get_temp_mut_or_default::<Memory>(id()).pressed = pressed);
}

fn pressed(ctx: &egui::Context) -> Pressed {
    ctx.data(|d| d.get_temp::<Memory>(id())).unwrap_or_default().pressed
}

const AREAS: [NavTab; 4] = [NavTab::Home, NavTab::Online, NavTab::Achievements, NavTab::Settings];

fn step(list: &[NavTab], now: NavTab, by: i32) -> NavTab {
    let at = list.iter().position(|t| *t == now).unwrap_or(0) as i32;
    list[(at + by).rem_euclid(list.len() as i32) as usize]
}

/// An option's label and control, from `layout`.
pub fn row(ui: &Ui, rect: Rect) {
    ui.data_mut(|d| d.get_temp_mut_or_default::<Memory>(id()).rows.push(rect));
}

/// Up and down go to the next row (`next_row`). Where there is none, egui looks further.
fn up_down(ctx: &egui::Context) {
    let by = ctx.input(|i| i.key_pressed(egui::Key::ArrowDown) as i32 - i.key_pressed(egui::Key::ArrowUp) as i32);
    let (rows, view) = ctx.data_mut(|d| {
        let memory = d.get_temp_mut_or_default::<Memory>(id());
        memory.stepped = false;
        memory.rows_before = std::mem::take(&mut memory.rows);
        (if by == 0 { Vec::new() } else { memory.rows_before.clone() }, memory.view)
    });
    let Some(from) = ctx.memory(|m| m.focused()).filter(|_| by != 0).and_then(|f| ctx.read_response(f)) else { return };
    let view = view.filter(|(layer, v)| *layer == from.layer_id && v.contains(from.rect.center())).map(|(_, v)| v);
    let spots: Vec<_> = ctx.viewport(|v| {
        let all = v.prev_pass.widgets.get_layer(from.layer_id);
        all.filter(|w| w.id != from.id && w.enabled && w.sense.is_focusable())
            // From inside the page, only the page: what is scrolled away has nothing on screen.
            .filter(|w| view.is_none_or(|v| !w.interact_rect.is_positive() || v.contains(w.interact_rect.center())))
            .map(|w| next_row::Spot { id: w.id, rect: w.rect })
            .collect()
    });
    if let Some(next) = next_row::next(from.rect, &spots, &rows, by > 0) {
        ctx.memory_mut(|m| {
            m.move_focus(FocusDirection::None);
            m.request_focus(next);
        });
        ctx.data_mut(|d| d.get_temp_mut_or_default::<Memory>(id()).stepped = true);
    }
}

/// Before the page is drawn: page changes, and focus for a page that has none.
pub fn before(app: &mut LauncherApp, ctx: &egui::Context) {
    up_down(ctx);
    let p = pressed(ctx);
    let modal = ctx.memory(|m| m.top_modal_layer());
    if modal.is_none() && app.config.first_launch_completed {
        if p.area != 0 {
            app.go_to(step(&AREAS, app.active_tab.area(), p.area));
        }
        if p.page != 0 && app.active_tab.area() == NavTab::Settings {
            app.go_to(step(&settings::pages(), app.active_tab, p.page));
        }
        if p.plus && app.active_tab == NavTab::Home && !app.game_has_the_machine() {
            switch::quit();
        }
    }
    // The buttons for pages and sections lead into the page, wherever the focus was.
    if modal.is_none() && (p.area != 0 || p.page != 0) {
        ctx.memory_mut(|m| if let Some(f) = m.focused() { m.surrender_focus(f) });
    }
    // The entry chosen in a list that has just closed still has the focus, and is not a place.
    let focused = ctx.memory(|m| m.focused()).filter(|f| ctx.read_response(*f).is_some());
    let key = (app.active_tab, modal);
    let known = ctx.data_mut(|d| {
        let memory = d.get_temp_mut_or_default::<Memory>(id());
        match focused {
            Some(f) => {
                memory.last.insert(key, f);
                None
            }
            None => memory.last.get(&key).copied(),
        }
    });
    if focused.is_some() || !p.active {
        return;
    }
    // Back to where the player was on this page, if it is still there.
    if let Some(old) = known.filter(|k| ctx.read_response(*k).is_some_and(|r| r.enabled())) {
        ctx.memory_mut(|m| m.request_focus(old));
    }
}

/// Right before the contents of a page or window: the first thing in it takes the focus.
pub fn claim_first(ctx: &egui::Context) {
    if pressed(ctx).active && ctx.memory(|m| m.focused().is_none()) {
        ctx.memory_mut(|m| m.move_focus(FocusDirection::Next));
    }
}

/// Inside a page's scroll area, after its contents.
pub fn follow(ui: &mut Ui) {
    let ctx = ui.ctx().clone();
    let p = pressed(&ctx);
    if p.scroll != 0.0 {
        ui.scroll_with_delta_animation(Vec2::new(0.0, p.scroll), egui::style::ScrollAnimation::none());
    }
    if !p.active {
        return;
    }
    let focused = ctx.memory(|m| m.focused());
    let moved = ctx.data_mut(|d| {
        let memory = d.get_temp_mut_or_default::<Memory>(id());
        let moved = memory.shown != focused;
        memory.shown = focused;
        memory.view = Some((ui.layer_id(), ui.clip_rect()));
        moved
    });
    read_on(ui, focused);
    let Some(response) = focused.filter(|_| moved).and_then(|f| ctx.read_response(f)) else { return };
    if response.layer_id == ui.layer_id() {
        // Room around it, so that a line of text above or below is seen as well.
        ui.scroll_to_rect(response.rect.expand2(Vec2::new(0.0, 56.0)), None);
    }
}

/// Up and down where there is nothing more to focus: the page moves, so that text without
/// buttons (About, or below the last button) can be read without knowing the right stick.
fn read_on(ui: &mut Ui, focused: Option<Id>) {
    let ctx = ui.ctx().clone();
    let elsewhere = ctx.memory(|m| m.top_modal_layer().is_some())
        || focused.and_then(|f| ctx.read_response(f)).is_some_and(|r| r.layer_id != ui.layer_id());
    let pressed = ctx.input(|i| {
        i.key_pressed(egui::Key::ArrowDown) as i32 - i.key_pressed(egui::Key::ArrowUp) as i32
    });
    let by = ctx.data_mut(|d| {
        let memory = d.get_temp_mut_or_default::<Memory>(id());
        let step = &mut memory.step;
        if elsewhere || memory.stepped {
            *step = None;
            return None;
        }
        if pressed != 0 {
            *step = Some((-110.0 * pressed as f32, focused, 0));
            return None;
        }
        // egui moves the focus one frame after the key.
        match step.take() {
            Some((by, from, frames)) if from == focused => {
                if frames >= 1 {
                    return Some(by);
                }
                *step = Some((by, from, frames + 1));
                None
            }
            _ => None,
        }
    });
    if let Some(by) = by {
        ui.scroll_with_delta(Vec2::new(0.0, by));
    }
}

/// The same mark on whatever has the focus, above everything.
pub fn mark(ctx: &egui::Context) {
    if !pressed(ctx).active {
        return;
    }
    let Some(response) = ctx.memory(|m| m.focused()).and_then(|f| ctx.read_response(f)) else { return };
    let rect = response.interact_rect;
    if !rect.is_positive() {
        return;
    }
    let layer = LayerId::new(egui::Order::Tooltip, Id::unique("pad_mark"));
    let painter = ctx.layer_painter(layer);
    let ring = rect.expand(3.0).intersect(ctx.content_rect().shrink(1.5));
    painter.rect_stroke(ring, 10, Stroke::new(2.5_f32, theme::RING_GOLD), egui::StrokeKind::Middle);
    painter.rect_stroke(ring.expand(2.0), 12, Stroke::new(1.5_f32, egui::Color32::from_black_alpha(140)), egui::StrokeKind::Middle);
}

// ---- button names ----

pub const A: &str = "\u{e0e0}";
pub const B: &str = "\u{e0e1}";
const L: &str = "\u{e0e4}";
const R: &str = "\u{e0e5}";
const ZL: &str = "\u{e0e6}";
const ZR: &str = "\u{e0e7}";
const PLUS: &str = "\u{e0ef}";

/// The console's own font with its button symbols (installed by the host).
pub fn symbols() -> FontFamily {
    FontFamily::Name("nintendo".into())
}

fn hint(ui: &mut Ui, buttons: &[&str], text: &str) {
    ui.label(RichText::new(text).size(12.5).color(theme::TEXT_SECONDARY));
    let glyphs: String = buttons.concat();
    ui.label(RichText::new(glyphs).font(FontId::new(17.0, symbols())).color(theme::TEXT_PRIMARY));
    ui.add_space(10.0);
}

pub const BAR: f32 = 30.0;

/// What the buttons do here, at the bottom of the screen as in the console's own menus.
pub fn hint_bar(app: &LauncherApp, ui: &mut Ui) {
    egui::Panel::bottom("sonic4_pad_hints")
        .show_separator_line(false)
        .exact_size(BAR)
        .frame(egui::Frame::NONE.fill(theme::BG_BAR).inner_margin(egui::Margin::symmetric(20, 0)))
        .show(ui, |ui| {
            // Right to left: the text comes first and its button on its left.
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 6.0;
                hint(ui, &[A], &t("pad.select"));
                if app.active_tab != NavTab::Home || !app.config.first_launch_completed {
                    hint(ui, &[B], &t("common.back"));
                } else {
                    hint(ui, &[PLUS], &t("pad.exit"));
                }
                if app.config.first_launch_completed {
                    if app.active_tab.area() == NavTab::Settings {
                        hint(ui, &[ZL, ZR], &t("pad.pages"));
                    }
                    hint(ui, &[L, R], &t("pad.sections"));
                }
            });
        });
}

/// A window in the middle that keeps the focus to itself. `add` returns false to close it.
pub fn window(ctx: &egui::Context, name: &str, size: Vec2, add: impl FnOnce(&mut Ui)) {
    let screen = ctx.content_rect();
    let shade = ctx.layer_painter(LayerId::new(egui::Order::Middle, Id::unique(("shade", name))));
    shade.rect_filled(screen, 0, egui::Color32::from_black_alpha(170));
    let size = size.min(screen.size() - Vec2::splat(24.0));
    // The page below may have taken the focus first: it does not reach what is under a window.
    if let Some(below) = ctx.memory(|m| m.focused()) {
        if ctx.read_response(below).is_none_or(|r| r.layer_id.order < egui::Order::Foreground) {
            ctx.memory_mut(|m| m.surrender_focus(below));
        }
    }
    let at = Rect::from_center_size(screen.center(), size);
    let area = egui::Area::new(Id::unique(("pad_window", name))).order(egui::Order::Foreground).fixed_pos(at.min).show(ctx, |ui| {
        super::shell::floating_frame().inner_margin(18).show(ui, |ui| {
            ui.set_width(size.x - 36.0);
            ui.set_max_height(size.y - 36.0);
            claim_first(ui.ctx());
            add(ui);
        });
    });
    ctx.memory_mut(|m| m.set_modal_layer(area.response.layer_id));
}

/// Addresses open on a phone: the console has no browser for programs like this one.
pub fn link_window(ctx: &egui::Context) {
    let Some(url) = switch::link() else { return };
    window(ctx, "link", Vec2::new(470.0, 380.0), |ui| {
        ui.vertical_centered(|ui| {
            ui.label(theme::title(t("link.title")));
            ui.label(RichText::new(t("link.body")).size(13.0).color(theme::TEXT_SECONDARY));
            ui.add_space(6.0);
            code(ui, &url, 190.0);
            ui.add_space(6.0);
            ui.add(egui::Label::new(RichText::new(&url).size(12.5).color(theme::ELECTRIC_BLUE)).wrap());
            ui.add_space(6.0);
            if ui.add(theme::primary_button(&t("common.close"), Vec2::new(160.0, 40.0))).clicked() {
                switch::close_link();
            }
        });
    });
}

fn code(ui: &mut Ui, text: &str, side: f32) {
    let Ok(qr) = qrcodegen::QrCode::encode_text(text, qrcodegen::QrCodeEcc::Medium) else { return };
    let (rect, _) = ui.allocate_exact_size(Vec2::splat(side), egui::Sense::hover());
    let painter = ui.painter();
    painter.rect_filled(rect, 6, egui::Color32::WHITE);
    let cells = qr.size() + 8; // four light cells on each side
    let ppp = ui.ctx().pixels_per_point();
    let cell = (side * ppp / cells as f32).floor().max(1.0) / ppp;
    let from = rect.center() - Vec2::splat(cell * qr.size() as f32 * 0.5);
    for y in 0..qr.size() {
        for x in 0..qr.size() {
            if qr.get_module(x, y) {
                let min = from + Vec2::new(x as f32, y as f32) * cell;
                painter.rect_filled(Rect::from_min_size(min, Vec2::splat(cell)), 0, egui::Color32::BLACK);
            }
        }
    }
}

/// B, for the windows above. True when it closed one.
pub fn back() -> bool {
    if switch::link().is_some() {
        switch::close_link();
        return true;
    }
    super::file_browser::back()
}
