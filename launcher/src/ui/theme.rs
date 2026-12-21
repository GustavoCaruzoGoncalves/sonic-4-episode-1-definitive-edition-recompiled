use eframe::egui::{self, Color32, Margin, Pos2, Rect, Rounding, Stroke, Vec2};

// Sonic the Hedgehog 4 Inspired Design System
pub const BG_DEEP: Color32 = Color32::from_rgb(7, 13, 31);
pub const BG_SIDEBAR: Color32 = Color32::from_rgb(10, 18, 42);
pub const BG_CARD: Color32 = Color32::from_rgb(16, 28, 60);
pub const BG_CARD_ALT: Color32 = Color32::from_rgb(20, 35, 74);
pub const BORDER_SUBTLE: Color32 = Color32::from_rgb(38, 66, 128);
#[allow(dead_code)]
pub const BORDER_ELECTRIC: Color32 = Color32::from_rgb(30, 200, 255);

pub const SONIC_BLUE: Color32 = Color32::from_rgb(0, 92, 230);
#[allow(dead_code)]
pub const SONIC_BLUE_HOVER: Color32 = Color32::from_rgb(18, 120, 255);
pub const ELECTRIC_BLUE: Color32 = Color32::from_rgb(30, 200, 255);
pub const RING_GOLD: Color32 = Color32::from_rgb(255, 199, 44);
pub const RING_GOLD_DARK: Color32 = Color32::from_rgb(184, 124, 12);

pub const EMERALD_OK: Color32 = Color32::from_rgb(34, 211, 124);
pub const WARN_AMBER: Color32 = Color32::from_rgb(245, 166, 35);
pub const ERR_CRIMSON: Color32 = Color32::from_rgb(235, 77, 87);

pub const TEXT_PRIMARY: Color32 = Color32::from_rgb(244, 248, 255);
pub const TEXT_SECONDARY: Color32 = Color32::from_rgb(159, 181, 218);
pub const TEXT_MUTED: Color32 = Color32::from_rgb(106, 131, 174);

pub fn apply_sonic_theme(ctx: &egui::Context) {
    let mut style = (*ctx.style()).clone();
    style.spacing.item_spacing = Vec2::new(10.0, 10.0);
    style.spacing.button_padding = Vec2::new(14.0, 8.0);
    style.spacing.window_margin = Margin::same(16.0);

    let mut visuals = egui::Visuals::dark();
    visuals.window_fill = BG_DEEP;
    visuals.panel_fill = BG_DEEP;
    visuals.faint_bg_color = BG_CARD;
    visuals.extreme_bg_color = Color32::from_rgb(5, 10, 24);
    visuals.override_text_color = Some(TEXT_PRIMARY);
    visuals.selection.bg_fill = SONIC_BLUE;
    visuals.selection.stroke = Stroke::new(1.0_f32, ELECTRIC_BLUE);

    visuals.widgets.noninteractive.bg_fill = BG_CARD;
    visuals.widgets.noninteractive.bg_stroke = Stroke::new(1.0_f32, BORDER_SUBTLE);
    visuals.widgets.noninteractive.fg_stroke = Stroke::new(1.0_f32, TEXT_PRIMARY);
    visuals.widgets.noninteractive.rounding = Rounding::same(8.0);

    visuals.widgets.inactive.bg_fill = BG_CARD_ALT;
    visuals.widgets.inactive.bg_stroke = Stroke::new(1.0_f32, BORDER_SUBTLE);
    visuals.widgets.inactive.fg_stroke = Stroke::new(1.0_f32, TEXT_PRIMARY);
    visuals.widgets.inactive.rounding = Rounding::same(8.0);

    visuals.widgets.hovered.bg_fill = Color32::from_rgb(26, 48, 102);
    visuals.widgets.hovered.bg_stroke = Stroke::new(1.2_f32, ELECTRIC_BLUE);
    visuals.widgets.hovered.fg_stroke = Stroke::new(1.5_f32, Color32::WHITE);
    visuals.widgets.hovered.rounding = Rounding::same(8.0);

    visuals.widgets.active.bg_fill = SONIC_BLUE;
    visuals.widgets.active.bg_stroke = Stroke::new(1.5_f32, RING_GOLD);
    visuals.widgets.active.fg_stroke = Stroke::new(1.5_f32, Color32::WHITE);
    visuals.widgets.active.rounding = Rounding::same(8.0);

    style.visuals = visuals;
    ctx.set_style(style);
}

pub fn card_frame() -> egui::Frame {
    egui::Frame::none()
        .fill(BG_CARD)
        .stroke(Stroke::new(1.0_f32, BORDER_SUBTLE))
        .rounding(Rounding::same(12.0))
        .inner_margin(Margin::same(16.0))
}

pub fn accent_card_frame(accent: Color32) -> egui::Frame {
    egui::Frame::none()
        .fill(BG_CARD_ALT)
        .stroke(Stroke::new(1.2_f32, accent))
        .rounding(Rounding::same(12.0))
        .inner_margin(Margin::same(16.0))
}

/// Paints a Sonic 4-inspired hero backdrop with deep cobalt gradient, subtle Green Hill
/// checkerboard accents, electric speed lines, and a glowing golden ring.
pub fn paint_sonic_hero_backdrop(painter: &egui::Painter, rect: Rect, time: f64) {
    // Base deep Sonic blue card
    painter.rect_filled(rect, Rounding::same(14.0), Color32::from_rgb(11, 29, 78));

    // Layered gradient bands
    let bands = 12;
    let bh = rect.height() / bands as f32;
    for i in 0..bands {
        let t = i as f32 / (bands - 1) as f32;
        let r = (8.0 + (1.0 - t) * 14.0) as u8;
        let g = (24.0 + (1.0 - t) * 58.0) as u8;
        let b = (68.0 + (1.0 - t) * 128.0) as u8;
        let band_rect = Rect::from_min_max(
            Pos2::new(rect.left(), rect.top() + i as f32 * bh),
            Pos2::new(rect.right(), rect.top() + (i + 1) as f32 * bh + 1.0),
        );
        painter.rect_filled(band_rect, Rounding::ZERO, Color32::from_rgb(r, g, b));
    }

    // Subtle Green Hill-inspired checkerboard strip along bottom-right
    let tile = 14.0;
    let rows = 3;
    let cols = ((rect.width() * 0.45) / tile) as i32;
    let start_x = rect.right() - cols as f32 * tile;
    let start_y = rect.bottom() - rows as f32 * tile;
    for r in 0..rows {
        for c in 0..cols {
            if (r + c) % 2 == 0 {
                let fade = ((c as f32) / cols.max(1) as f32).powf(1.4);
                let alpha = (fade * 28.0) as u8;
                let cell = Rect::from_min_size(
                    Pos2::new(start_x + c as f32 * tile, start_y + r as f32 * tile),
                    Vec2::splat(tile),
                );
                painter.rect_filled(
                    cell,
                    Rounding::ZERO,
                    Color32::from_rgba_unmultiplied(255, 199, 44, alpha),
                );
            }
        }
    }

    // Subtle dynamic electric speed lines
    let phase = (time * 32.0) as f32;
    for i in 0..6 {
        let y = rect.top() + 22.0 + i as f32 * (rect.height() / 6.5);
        let offset = (phase + i as f32 * 90.0) % (rect.width() + 260.0);
        let x1 = rect.left() + offset - 180.0;
        let x2 = x1 + 140.0 + (i % 3) as f32 * 45.0;
        let a = Pos2::new(x1.clamp(rect.left(), rect.right()), y);
        let b = Pos2::new(x2.clamp(rect.left(), rect.right()), y - 8.0);
        painter.line_segment(
            [a, b],
            Stroke::new(1.5_f32, Color32::from_rgba_unmultiplied(30, 200, 255, 42)),
        );
    }

    // Decorative Golden Ring on the right side
    let ring_center = Pos2::new(rect.right() - 78.0, rect.center().y - 4.0);
    let pulse = ((time * 2.2).sin() as f32) * 0.5 + 0.5;
    paint_golden_ring(painter, ring_center, 44.0, 9.5, pulse);

    // Outer electric border
    painter.rect_stroke(
        rect,
        Rounding::same(14.0),
        Stroke::new(1.2_f32, Color32::from_rgba_unmultiplied(30, 200, 255, 130)),
    );
}

pub fn paint_golden_ring(
    painter: &egui::Painter,
    center: Pos2,
    radius: f32,
    thickness: f32,
    shimmer: f32,
) {
    // Soft outer halo
    painter.circle_stroke(
        center,
        radius + 3.0,
        Stroke::new(
            thickness + 6.0,
            Color32::from_rgba_unmultiplied(255, 199, 44, (22.0 + shimmer * 18.0) as u8),
        ),
    );
    // Outer rim dark gold
    painter.circle_stroke(center, radius, Stroke::new(thickness, RING_GOLD_DARK));
    // Main ring body
    painter.circle_stroke(center, radius, Stroke::new(thickness * 0.72, RING_GOLD));
    // Specular highlight arc approximation
    let hl_pos = Pos2::new(center.x - radius * 0.65, center.y - radius * 0.65);
    painter.circle_filled(
        hl_pos,
        (thickness * 0.38).max(2.0),
        Color32::from_rgba_unmultiplied(255, 250, 210, (160.0 + shimmer * 90.0) as u8),
    );
}

pub fn status_badge(ui: &mut egui::Ui, label: impl AsRef<str>, color: Color32) {
    let fill = Color32::from_rgba_unmultiplied(color.r(), color.g(), color.b(), 34);
    egui::Frame::none()
        .fill(fill)
        .stroke(Stroke::new(1.0_f32, color))
        .rounding(Rounding::same(99.0))
        .inner_margin(Margin::symmetric(10.0, 4.0))
        .show(ui, |ui| {
            ui.label(
                egui::RichText::new(label.as_ref())
                    .color(color)
                    .size(12.5)
                    .strong(),
            );
        });
}

pub fn section_heading(ui: &mut egui::Ui, title: &str, subtitle: &str) {
    ui.label(
        egui::RichText::new(title)
            .size(22.0)
            .strong()
            .color(TEXT_PRIMARY),
    );
    if !subtitle.is_empty() {
        ui.label(
            egui::RichText::new(subtitle)
                .size(13.0)
                .color(TEXT_SECONDARY),
        );
    }
    ui.add_space(6.0);
}

pub fn primary_button(text: &str, min_size: Vec2) -> egui::Button<'_> {
    egui::Button::new(
        egui::RichText::new(text)
            .size(15.0)
            .strong()
            .color(Color32::WHITE),
    )
    .fill(SONIC_BLUE)
    .stroke(Stroke::new(1.2_f32, ELECTRIC_BLUE))
    .rounding(Rounding::same(10.0))
    .min_size(min_size)
}

pub fn gold_button(text: &str, min_size: Vec2) -> egui::Button<'_> {
    egui::Button::new(
        egui::RichText::new(text)
            .size(15.5)
            .strong()
            .color(Color32::from_rgb(16, 20, 34)),
    )
    .fill(RING_GOLD)
    .stroke(Stroke::new(1.2_f32, Color32::from_rgb(255, 238, 155)))
    .rounding(Rounding::same(10.0))
    .min_size(min_size)
}

pub fn danger_button(text: &str, min_size: Vec2) -> egui::Button<'_> {
    egui::Button::new(
        egui::RichText::new(text)
            .size(14.0)
            .strong()
            .color(Color32::WHITE),
    )
    .fill(ERR_CRIMSON)
    .stroke(Stroke::new(1.0_f32, Color32::from_rgb(255, 138, 145)))
    .rounding(Rounding::same(10.0))
    .min_size(min_size)
}
