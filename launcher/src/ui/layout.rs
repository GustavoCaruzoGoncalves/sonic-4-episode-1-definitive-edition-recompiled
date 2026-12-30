//! Responsive building blocks. On a desktop-sized area they reproduce the original
//! two-column rows; on a phone the same content is stacked and stretched to full width.

use crate::platform::HANDHELD;
use crate::ui::{icons, theme};
use eframe::egui::{self, Response, RichText, Ui, Vec2};

/// Below this window width (in points) the sidebar gives way to the bottom bar, cards
/// stack and controls take the whole row.
pub const COMPACT_WIDTH: f32 = 700.0;

pub fn is_compact(ui: &Ui) -> bool {
    ui.ctx().content_rect().width() < COMPACT_WIDTH
}

/// `n` equal columns, or the same cells one below the other when space is short.
pub fn columns(ui: &mut Ui, n: usize, mut cell: impl FnMut(usize, &mut Ui)) {
    if is_compact(ui) {
        for i in 0..n {
            if i > 0 {
                ui.add_space(4.0);
            }
            cell(i, ui);
        }
    } else {
        ui.columns(n, |cols| {
            for (i, col) in cols.iter_mut().enumerate() {
                // Columns justify their content, which spreads the words of wrapped text.
                col.with_layout(egui::Layout::top_down(egui::Align::Min), |ui| cell(i, ui));
            }
        });
    }
}

/// A row of buttons: side by side on wide areas, wrapped on narrow ones.
pub fn actions(ui: &mut Ui, add: impl FnOnce(&mut Ui)) {
    // A phone in landscape is wide enough for columns, not always for every button.
    if HANDHELD || is_compact(ui) {
        ui.horizontal_wrapped(add);
    } else {
        ui.horizontal(add);
    }
}

/// Vertical scrolling. egui turns drag-scrolling on after it has seen a touch, which would
/// lose the first swipe on a phone.
pub fn scroll_area() -> egui::ScrollArea {
    let area = egui::ScrollArea::vertical();
    if crate::platform::HANDHELD {
        area.scroll_source(egui::scroll_area::ScrollSource::ALL)
    } else {
        area
    }
}

/// Moves to the next line of a wrapping row when a widget this wide does not fit in what is
/// left. Without it egui breaks a button's text letter by letter at the edge of the screen.
pub fn fit(ui: &mut Ui, width: f32) {
    let row = ui.layout().is_horizontal() && ui.layout().main_wrap();
    if row && ui.available_size_before_wrap().x + 0.5 < width.min(ui.max_rect().width()) {
        ui.end_row();
    }
}

/// `fit` for a widget that shows this text with this distance on each side.
pub fn fit_text(ui: &mut Ui, text: &str, font: egui::FontId, pad: f32) {
    let width = ui.painter().layout_no_wrap(text.to_owned(), font, egui::Color32::WHITE).size().x;
    fit(ui, width + 2.0 * pad);
}

/// A plain button that stays whole in a wrapping row.
pub fn button(ui: &mut Ui, text: impl AsRef<str>) -> Response {
    fit_button(ui, text.as_ref());
    ui.button(text.as_ref())
}
pub fn fit_button(ui: &mut Ui, text: &str) {
    let font = egui::TextStyle::Button.resolve(ui.style());
    let pad = ui.spacing().button_padding.x + 1.0;
    fit_text(ui, text, font, pad);
}

/// Extra distance between two main actions sharing a row; stacked ones do not need it.
pub fn gap(ui: &mut Ui) {
    if !is_compact(ui) {
        ui.add_space(8.0);
    }
}

/// Size for a main action: the desktop size, or the full row on a phone.
pub fn action_size(ui: &Ui, desktop: Vec2) -> Vec2 {
    if is_compact(ui) {
        Vec2::new(ui.max_rect().width(), desktop.y.max(48.0))
    } else {
        desktop
    }
}

/// The small "i" beside a label: hover text with a mouse, tap to open on a touch screen.
fn hint_icon(ui: &mut Ui, label: &str, hint: &str) -> bool {
    let id = ui.make_persistent_id(("hint", label));
    let mut open = ui.data(|d| d.get_temp::<bool>(id).unwrap_or(false));
    let size = if HANDHELD { 34.0 } else { 18.0 };
    let (rect, response) = ui.allocate_exact_size(Vec2::splat(size), egui::Sense::click());
    let color = if open || response.hovered() { theme::ELECTRIC_BLUE } else { theme::TEXT_MUTED };
    icons::paint(ui.painter(), egui::Rect::from_center_size(rect.center(), Vec2::splat(15.0)), icons::INFO, color);
    response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, true, hint));
    if response.on_hover_text(hint).clicked() {
        open = !open;
        ui.data_mut(|d| d.insert_temp(id, open));
    }
    open
}

fn hint_text(ui: &mut Ui, hint: &str) {
    ui.label(RichText::new(hint).size(12.5).color(theme::TEXT_SECONDARY));
}

/// Width of the controls column of a settings row.
const CONTROL: f32 = 230.0;

/// A controller moves up and down by whole rows, wherever in them the control is.
fn whole_row(_ui: &Ui, _rect: egui::Rect) {
    #[cfg(switch)]
    super::pad_nav::row(_ui, _rect);
}

/// Label on the left, control on the right; one above the other when there is no room.
/// `add` receives the width the control should use.
pub fn field<R>(ui: &mut Ui, label: &str, hint: Option<&str>, _width: f32, add: impl FnOnce(&mut Ui, f32) -> R) -> R {
    let label = label.trim_end_matches([':', ' ', '\u{ff1a}']);
    let room = ui.available_width();
    let mut open = false;
    let row = if room < 420.0 {
        ui.scope(|ui| {
            ui.spacing_mut().item_spacing.y = 4.0;
            ui.horizontal(|ui| {
                ui.label(RichText::new(label).size(14.0));
                if let Some(hint) = hint {
                    open = hint_icon(ui, label, hint);
                }
            });
            add(ui, (room - 2.0).max(120.0))
        })
    } else {
        ui.horizontal(|ui| {
            let height = ui.spacing().interact_size.y;
            let text = room - CONTROL - 20.0;
            ui.allocate_ui_with_layout(Vec2::new(text, height), egui::Layout::left_to_right(egui::Align::Center), |ui| {
                ui.set_width(text);
                ui.add(egui::Label::new(RichText::new(label).size(14.0)).wrap());
                if let Some(hint) = hint {
                    open = hint_icon(ui, label, hint);
                }
            });
            add(ui, CONTROL)
        })
    };
    whole_row(ui, row.response.rect);
    if open {
        hint_text(ui, hint.unwrap_or_default());
    }
    ui.add_space(4.0);
    row.inner
}

/// An on/off row: label on the left, switch on the right. Returns true when toggled.
pub fn toggle(ui: &mut Ui, value: &mut bool, label: &str, hint: Option<&str>) -> bool {
    let (mut changed, mut open) = (false, false);
    let row = ui.horizontal(|ui| {
        let height = ui.spacing().interact_size.y;
        let text = (ui.available_width() - 58.0).max(80.0);
        ui.allocate_ui_with_layout(Vec2::new(text, height), egui::Layout::left_to_right(egui::Align::Center), |ui| {
            ui.set_width(text);
            ui.spacing_mut().item_spacing.x = 6.0;
            let room = ui.available_width() - if hint.is_some() { 40.0 } else { 0.0 };
            let galley = egui::WidgetText::from(RichText::new(label).size(14.0)).into_galley(
                ui,
                Some(egui::TextWrapMode::Wrap),
                room,
                egui::TextStyle::Body,
            );
            // The text is part of the switch, as in every settings screen.
            // With a controller it is one stop, not two: the focus goes to the switch itself.
            let sense = if crate::platform::IS_SWITCH { egui::Sense::CLICK } else { egui::Sense::click() };
            if ui.add(egui::Label::new(galley).sense(sense).selectable(false)).clicked() {
                *value = !*value;
                changed = true;
            }
            if let Some(hint) = hint {
                open = hint_icon(ui, label, hint);
            }
        });
        changed |= switch(ui, value, label);
    });
    whole_row(ui, row.response.rect);
    if open {
        hint_text(ui, hint.unwrap_or_default());
    }
    changed
}

/// A choice the game cannot start without on the Switch: shown there as on, with the reason.
pub fn needed_toggle(ui: &mut Ui, value: &mut bool, label: &str, hint: Option<&str>) -> bool {
    if !crate::platform::IS_SWITCH {
        return toggle(ui, value, label, hint);
    }
    ui.add_enabled_ui(false, |ui| toggle(ui, &mut true, label, None));
    hint_text(ui, &crate::i18n::t("switch.always_on"));
    false
}

fn switch(ui: &mut Ui, on: &mut bool, label: &str) -> bool {
    let size = Vec2::new(42.0, 24.0);
    let (rect, mut response) = ui.allocate_exact_size(size, egui::Sense::click());
    if response.clicked() {
        *on = !*on;
        response.mark_changed();
    }
    let enabled = ui.is_enabled();
    response.widget_info(|| egui::WidgetInfo::selected(egui::Role::CheckBox, enabled, *on, label));
    let how = ui.ctx().animate_bool_responsive(response.id, *on);
    let track = theme::BG_HOVER.lerp_to_gamma(theme::SONIC_BLUE, how);
    let painter = ui.painter();
    painter.rect_filled(rect, 12, track);
    if response.has_focus() {
        painter.rect_stroke(rect.expand(2.0), 14, egui::Stroke::new(2.0_f32, theme::ELECTRIC_BLUE), egui::StrokeKind::Outside);
    }
    let x = egui::lerp(rect.left() + 12.0..=rect.right() - 12.0, how);
    painter.circle_filled(egui::pos2(x, rect.center().y), 9.0, theme::TEXT_PRIMARY);
    response.changed()
}

/// A row of choices of which one is active, sharing one track.
pub fn segments<T: PartialEq + Copy>(ui: &mut Ui, current: &mut T, options: &[(T, String)]) -> bool {
    let mut changed = false;
    let columns = if ui.available_width() < 96.0 * options.len() as f32 { 2 } else { options.len() };
    let height = if HANDHELD { 44.0 } else { 36.0 };
    let segment_back = theme::BG_CARD_ALT.gamma_multiply(0.6);
    egui::Frame::NONE.fill(segment_back).corner_radius(10).inner_margin(4).show(ui, |ui| {
        ui.spacing_mut().item_spacing = Vec2::splat(4.0);
        let width = (ui.available_width().min(640.0) - 4.0 * (columns - 1) as f32) / columns as f32;
        for row in options.chunks(columns) {
            ui.horizontal(|ui| {
                for (value, label) in row {
                    let active = current == value;
                    let (fill, color) = if active { (theme::SONIC_BLUE, egui::Color32::WHITE) } else { (egui::Color32::TRANSPARENT, theme::TEXT_SECONDARY) };
                    let button = egui::Button::new(RichText::new(label).size(13.5).family(theme::bold()).color(color))
                        .fill(fill)
                        .corner_radius(8)
                        .truncate()
                        .min_size(Vec2::new(width, height));
                    if ui.add_sized([width, height], button).clicked() && !active {
                        *current = *value;
                        changed = true;
                    }
                }
            });
        }
    });
    changed
}

/// Sections of a page as underlined words; on a phone the row slides sideways.
pub fn tabs<T: PartialEq + Copy>(ui: &mut Ui, current: Option<T>, options: &[(T, String, u64)]) -> Option<T> {
    let mut picked = None;
    let compact = is_compact(ui);
    let name = |label: &str, count: u64| if count > 0 { format!("{label}  {count}") } else { label.to_string() };
    // Closer together before the last one drops to a line of its own.
    let font = egui::FontId::new(14.0, theme::bold());
    let words: f32 = options.iter().map(|(_, l, n)| ui.painter().layout_no_wrap(name(l, *n), font.clone(), theme::TEXT_PRIMARY).size().x).sum();
    let pad = ui.spacing().button_padding.x;
    let room = (ui.available_width() - words) / options.len().max(1) as f32 / 2.0 - 2.5;
    let pad = if compact || room >= pad { pad } else { room.max(5.0) };
    let mut row = |ui: &mut Ui| {
        ui.spacing_mut().item_spacing = Vec2::new(4.0, 2.0);
        ui.spacing_mut().button_padding.x = pad;
        for (value, label, count) in options {
            let active = current == Some(*value);
            let color = if active { theme::TEXT_PRIMARY } else { theme::TEXT_SECONDARY };
            let text = name(label, *count);
            let button = egui::Button::new(RichText::new(text).size(14.0).family(theme::bold()).color(color))
                .fill(egui::Color32::TRANSPARENT)
                .frame_when_inactive(false)
                .min_size(Vec2::new(0.0, if HANDHELD { 44.0 } else { 38.0 }));
            let response = ui.add(button);
            if active {
                let r = response.rect;
                let line = egui::Rect::from_min_max(egui::pos2(r.left() + pad, r.bottom() - 3.0), egui::pos2(r.right() - pad, r.bottom()));
                ui.painter().rect_filled(line, 2, theme::RING_GOLD);
            }
            if response.clicked() {
                picked = Some(*value);
                response.scroll_to_me(None);
            }
        }
    };
    if compact {
        egui::ScrollArea::horizontal()
            .id_salt(("tabs", options.len()))
            .scroll_bar_visibility(egui::scroll_area::ScrollBarVisibility::AlwaysHidden)
            .show(ui, |ui| ui.horizontal(&mut row));
    } else {
        ui.horizontal_wrapped(row);
    }
    let y = ui.cursor().top() - 4.0;
    ui.painter().hline(ui.max_rect().x_range(), y, egui::Stroke::new(1.0_f32, theme::BORDER_SUBTLE));
    ui.add_space(8.0);
    picked
}

/// Slider with its value, together as wide as the other controls.
/// `step` 0 leaves the steps to egui.
pub fn slider<N: egui::emath::Numeric>(
    ui: &mut Ui,
    width: f32,
    value: &mut N,
    range: std::ops::RangeInclusive<N>,
    step: f64,
    decimals: usize,
    suffix: &str,
) -> Response {
    ui.spacing_mut().slider_width = (width - 82.0).max(80.0);
    if crate::platform::IS_ANDROID {
        return touch_slider(ui, value, |ui, value| {
            let mut slider = egui::Slider::new(value, range).fixed_decimals(decimals).suffix(suffix);
            if step > 0.0 {
                slider = slider.step_by(step);
            }
            ui.add(slider)
        });
    }
    let mut slider = egui::Slider::new(value, range).fixed_decimals(decimals).suffix(suffix);
    if step > 0.0 {
        slider = slider.step_by(step);
    }
    if !crate::platform::IS_SWITCH {
        return ui.add(slider);
    }
    // The box for typing a number would hold a controller's focus: up and down change it.
    let response = ui.add(slider.show_value(false));
    ui.label(RichText::new(format!("{:.decimals$}{suffix}", value.to_f64())).size(14.0));
    response
}

/// What a finger that went down on a slider is doing.
#[derive(Clone, Copy, PartialEq)]
enum Finger {
    Undecided,
    Slides,
    Scrolls,
}

/// A slider in a page that scrolls by dragging: a finger that moves up or down scrolls the page
/// and leaves the value alone. Only a tap or a sideways movement changes it.
fn touch_slider<N: egui::emath::Numeric>(ui: &mut Ui, value: &mut N, add: impl FnOnce(&mut Ui, &mut N) -> Response) -> Response {
    let before = *value;
    let mut response = add(ui, value);
    let id = response.id.with("finger");
    // The value when the finger went down, what it does, the value under it.
    let held = ui.data(|d| d.get_temp::<(f64, Finger, f64)>(id));
    let (origin, now, delta) = ui.input(|i| (i.pointer.press_origin(), i.pointer.latest_pos(), i.pointer.delta()));
    if let (true, Some(origin), Some(now)) = (response.is_pointer_button_down_on(), origin, now) {
        let (start, mut finger, _) = held.unwrap_or((before.to_f64(), Finger::Undecided, 0.0));
        let moved = now - origin;
        if finger == Finger::Undecided && moved.length() > 8.0 {
            finger = if moved.x.abs() > moved.y.abs() { Finger::Slides } else { Finger::Scrolls };
        }
        ui.data_mut(|d| d.insert_temp(id, (start, finger, value.to_f64())));
        if finger != Finger::Slides {
            *value = N::from_f64(start);
        }
        if finger == Finger::Scrolls {
            ui.scroll_with_delta(Vec2::new(0.0, delta.y));
        }
    } else if let Some((start, finger, under)) = held {
        ui.data_mut(|d| d.remove::<(f64, Finger, f64)>(id));
        *value = N::from_f64(if finger == Finger::Scrolls { start } else { under });
    }
    response.flags.set(egui::response::Flags::CHANGED, value.to_f64() != before.to_f64());
    response
}

/// One of several values in a drop-down. Returns true when the selection changed.
pub fn choice<T: PartialEq + Clone>(
    ui: &mut Ui,
    id: &str,
    width: f32,
    current: &mut T,
    selected_text: String,
    options: impl IntoIterator<Item = (T, String, bool)>,
) -> bool {
    let mut changed = false;
    egui::ComboBox::from_id_salt(id)
        .height(360.0)
        .selected_text(selected_text)
        // A shortened text takes this much more than it is given.
        .width(width - 10.0)
        .truncate()
        .show_ui(ui, |ui| {
            #[cfg(switch)]
            let opened = popup_focus(ui);
            for (value, text, enabled) in options {
                ui.add_enabled_ui(enabled, |ui| {
                    let selected = *current == value;
                    let item = ui.selectable_label(selected, text);
                    #[cfg(switch)]
                    focus_item(&item, opened && selected);
                    if item.clicked() && !selected {
                        *current = value;
                        changed = true;
                    }
                });
            }
        });
    changed
}

/// The controller stays inside an open list. True in the frame it opens.
#[cfg(switch)]
fn popup_focus(ui: &Ui) -> bool {
    let (layer, frame) = (ui.layer_id(), ui.ctx().cumulative_frame_nr());
    ui.ctx().memory_mut(|m| m.set_modal_layer(layer));
    let id = layer.id.with("open");
    let last = ui.data_mut(|d| std::mem::replace(d.get_temp_mut_or_default::<u64>(id), frame));
    last + 2 < frame
}
/// The list starts at the value in use, keeps the focused one in sight, and closes when one
/// is chosen, which egui does for a click with a pointer only.
#[cfg(switch)]
fn focus_item(item: &Response, start: bool) {
    if start {
        item.request_focus();
        item.scroll_to_me(Some(egui::Align::Center));
    } else if item.gained_focus() {
        item.scroll_to_me(None);
    }
    if item.clicked() {
        item.surrender_focus();
        egui::Popup::close_all(&item.ctx);
    }
}

/// `Label: value`, wrapping long values instead of clipping them.
pub fn info_row(ui: &mut Ui, label: &str, value: &str) {
    text_row(ui, label, value, 13.0);
}

/// Same row with a chosen text size.
pub fn text_row(ui: &mut Ui, label: &str, value: &str, size: f32) {
    ui.scope(|ui| {
        // Plain text: the row does not need the height of a touch target.
        ui.spacing_mut().interact_size.y = 0.0;
        ui.spacing_mut().item_spacing.y = 3.0;
        ui.horizontal_wrapped(|ui| text_cells(ui, label, value, size));
    });
}

fn text_cells(ui: &mut Ui, label: &str, value: &str, size: f32) {
    ui.label(
        RichText::new(label.trim_end_matches([':', ' ', '\u{ff1a}']))
            .size(size)
            .color(theme::TEXT_MUTED),
    );
    ui.label(RichText::new(value).size(size).color(theme::TEXT_PRIMARY));
}

/// A main action on its own line; the horizontal row centres its text.
pub fn main_button(ui: &mut Ui, button: egui::Button<'_>) -> Response {
    ui.horizontal(|ui| ui.add(button)).inner
}

/// Single-line text input. Android opens the system editor because the native activity
/// has no input connection for composed text (accents, suggestions, CJK).
pub fn text_input(ui: &mut Ui, id: &str, value: &mut String, hint: &str, width: f32, password: bool) {
    #[cfg(switch)]
    return field_button(ui, id, value, hint, width, password, 1);
    #[cfg(not(switch))]
    text_field(ui, id, value, hint, width, password);
}

/// A text field for a controller: it looks like one and opens the console's keyboard when
/// pressed. A real one would hold the focus and keep the arrows for itself.
#[cfg(switch)]
pub fn field_button(ui: &mut Ui, id: &str, value: &mut String, hint: &str, width: f32, password: bool, rows: usize) {
    let (text, color) = match (value.is_empty(), password) {
        (true, _) => (hint.to_owned(), theme::TEXT_MUTED),
        (_, true) => ("•".repeat(value.chars().count()), theme::TEXT_PRIMARY),
        _ => (value.clone(), theme::TEXT_PRIMARY),
    };
    let size = Vec2::new(width.min(ui.available_width()), 44.0 * rows as f32);
    let (rect, response) = ui.allocate_exact_size(size, egui::Sense::click());
    ui.painter().rect_filled(rect, 8, ui.visuals().extreme_bg_color);
    ui.painter().rect_stroke(rect, 8, egui::Stroke::new(1.0_f32, theme::BORDER_SUBTLE), egui::StrokeKind::Inside);
    let inside = rect.shrink2(Vec2::new(12.0, 10.0));
    let mut job = egui::text::LayoutJob::simple(text, egui::FontId::proportional(14.0), color, inside.width());
    job.wrap.max_rows = rows.max(1) * 2 - 1;
    let galley = ui.painter().layout_job(job);
    let top = if rows == 1 { rect.center().y - galley.size().y * 0.5 } else { inside.top() };
    ui.painter().galley(egui::pos2(inside.left(), top), galley, color);
    response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, true, hint));
    if response.clicked() {
        crate::platform::edit_text(id, hint, value, password);
    }
    if let Some(text) = crate::platform::host::take_edited_text(id) {
        *value = text;
    }
}

#[cfg(not(switch))]
fn text_field(ui: &mut Ui, id: &str, value: &mut String, hint: &str, width: f32, password: bool) {
    let _ = id;
    let response = ui.add(
        egui::TextEdit::singleline(value)
            .hint_text(hint)
            .password(password)
            .desired_width(width),
    );
    #[cfg(target_os = "android")]
    {
        if response.gained_focus() {
            crate::platform::edit_text(id, hint, value, password);
            response.surrender_focus();
        }
        if let Some(text) = crate::platform::host::take_edited_text(id) {
            *value = text;
        }
    }
    #[cfg(not(target_os = "android"))]
    let _ = response;
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Scrolling with a finger that started on a slider must not change the setting.
    #[test]
    fn a_finger_that_scrolls_leaves_the_slider_alone() {
        let ctx = egui::Context::default();
        let screen = egui::Rect::from_min_size(egui::Pos2::ZERO, Vec2::new(320.0, 700.0));
        let mut value = 100;
        let mut frame = |events: Vec<egui::Event>| {
            let (mut rect, mut changed) = (egui::Rect::NOTHING, false);
            let input = egui::RawInput { screen_rect: Some(screen), events, ..Default::default() };
            ctx.run_ui(input, |ui| {
                let r = touch_slider(ui, &mut value, |ui, v| ui.add(egui::Slider::new(v, 0..=100).show_value(false)));
                (rect, changed) = (r.rect, r.changed());
            })
            .textures_delta
            .clear();
            (rect, changed, value)
        };
        let button = |pos, pressed| egui::Event::PointerButton {
            pos,
            button: egui::PointerButton::Primary,
            pressed,
            modifiers: egui::Modifiers::NONE,
        };
        frame(vec![]);
        let middle = frame(vec![]).0.center();
        let mut gesture = |by: Vec2| {
            let mut changed = false;
            changed |= frame(vec![egui::Event::PointerMoved(middle), button(middle, true)]).1;
            for step in 1..=4 {
                changed |= frame(vec![egui::Event::PointerMoved(middle + by * step as f32 / 4.0)]).1;
            }
            let last = frame(vec![button(middle + by, false), egui::Event::PointerGone]);
            (changed | last.1, last.2)
        };
        assert_eq!(gesture(Vec2::new(3.0, -60.0)), (false, 100), "up: the page scrolls");
        let (changed, tapped) = gesture(Vec2::ZERO);
        assert!(changed && (40..=60).contains(&tapped), "a tap picks the value under the finger: {tapped}");
        let (changed, slid) = gesture(Vec2::new(-30.0, 2.0));
        assert!(changed && slid < tapped, "sideways: {slid}");
    }

    /// A button or link after a full-width button starts its own line, in every language.
    #[test]
    fn nothing_is_squeezed_at_the_edge_of_a_narrow_screen() {
        let mut texts = Vec::new();
        for (code, _) in crate::i18n::supported_languages() {
            let path = format!("{}/locales/{code}.json", env!("CARGO_MANIFEST_DIR"));
            let all: serde_json::Value = serde_json::from_str(&std::fs::read_to_string(path).unwrap()).unwrap();
            for key in ["welcome.goto_home", "import.other_files", "import.cfg_graphics", "updates.view_github", "online.cancel"] {
                texts.push(all[key].as_str().unwrap_or_else(|| panic!("{code}: {key}")).to_owned());
            }
        }
        let ctx = egui::Context::default();
        crate::ui::theme::apply_sonic_theme(&ctx);
        let screen = egui::Rect::from_min_size(egui::Pos2::ZERO, Vec2::new(320.0, 700.0));
        let input = || egui::RawInput { screen_rect: Some(screen), ..Default::default() };
        // The fonts arrive with the second frame.
        ctx.run_ui(input(), |_| {}).textures_delta.clear();
        for text in &texts {
            let mut out = ctx.run_ui(input(), |ui| {
                actions(ui, |ui| {
                    let size = action_size(ui, Vec2::new(250.0, 48.0));
                    let main = ui.add(crate::ui::theme::gold_button("OK", size)).rect;
                    let link = crate::ui::theme::link(ui, text).rect;
                    let plain = button(ui, text).rect;
                    for r in [link, plain] {
                        assert!(r.top() >= main.bottom(), "{text}: beside the main button");
                        assert!(r.right() <= 320.5 && r.height() < 60.0, "{text}: {r:?}");
                    }
                });
            });
            out.textures_delta.clear();
        }
    }
}
