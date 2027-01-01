//! Colours, type and the basic pieces every screen is made of.
//!
//! Rules: gold marks the one main action of a screen, blue marks selection and links. Surfaces
//! are told apart by tone, not by outlines.

use eframe::egui::{self, Color32, CornerRadius, FontFamily, FontId, Margin, Rect, RichText, Stroke, TextureHandle, Ui, Vec2};

pub const BG_DEEP: Color32 = Color32::from_rgb(9, 13, 26);
pub const BG_BAR: Color32 = Color32::from_rgb(12, 17, 33);
pub const BG_CARD: Color32 = Color32::from_rgb(18, 25, 46);
pub const BG_CARD_ALT: Color32 = Color32::from_rgb(28, 37, 65);
pub const BG_HOVER: Color32 = Color32::from_rgb(37, 48, 82);
pub const BORDER_SUBTLE: Color32 = Color32::from_rgb(34, 44, 74);

pub const SONIC_BLUE: Color32 = Color32::from_rgb(28, 92, 236);
pub const ELECTRIC_BLUE: Color32 = Color32::from_rgb(120, 174, 255);
pub const RING_GOLD: Color32 = Color32::from_rgb(255, 200, 52);

pub const EMERALD_OK: Color32 = Color32::from_rgb(72, 209, 143);
pub const WARN_AMBER: Color32 = Color32::from_rgb(244, 178, 74);
pub const ERR_CRIMSON: Color32 = Color32::from_rgb(255, 112, 118);

pub const TEXT_PRIMARY: Color32 = Color32::from_rgb(241, 244, 252);
pub const TEXT_SECONDARY: Color32 = Color32::from_rgb(171, 183, 212);
pub const TEXT_MUTED: Color32 = Color32::from_rgb(131, 145, 180);
pub const ON_GOLD: Color32 = Color32::from_rgb(31, 21, 0);

pub const RADIUS: u8 = 10;

/// Heavier cut of the interface font, for headings and buttons.
pub fn bold() -> FontFamily {
    FontFamily::Name("semibold".into())
}
/// The cut used only for screen titles.
pub fn display() -> FontFamily {
    FontFamily::Name("display".into())
}

/// The interface font, followed by egui's own fonts and the system's for other scripts.
pub fn fonts() -> egui::FontDefinitions {
    let mut fonts = egui::FontDefinitions::default();
    let base = fonts.families.get(&FontFamily::Proportional).cloned().unwrap_or_default();
    let cuts: [(&str, FontFamily, &'static [u8]); 3] = [
        ("inter", FontFamily::Proportional, include_bytes!("../../assets/fonts/Inter-Regular.ttf")),
        ("inter_semibold", bold(), include_bytes!("../../assets/fonts/Inter-SemiBold.ttf")),
        ("inter_display", display(), include_bytes!("../../assets/fonts/InterDisplay-ExtraBold.ttf")),
    ];
    for (name, family, bytes) in cuts {
        fonts.font_data.insert(name.to_owned(), egui::FontData::from_static(bytes).into());
        let mut list = vec![name.to_owned()];
        list.extend(base.iter().cloned());
        fonts.families.insert(family, list);
    }
    fonts
}

pub fn apply_sonic_theme(ctx: &egui::Context) {
    ctx.set_theme(egui::Theme::Dark);
    let mut style = (*ctx.style_of(egui::Theme::Dark)).clone();
    style.spacing.item_spacing = Vec2::new(10.0, 8.0);
    style.spacing.button_padding = Vec2::new(14.0, 8.0);
    style.spacing.window_margin = Margin::same(20);
    style.spacing.interact_size = Vec2::new(40.0, 34.0);
    style.spacing.combo_width = 120.0;
    style.spacing.scroll = egui::style::ScrollStyle::floating();
    style.animation_time = 0.14;
    use egui::TextStyle::{Body, Button, Heading, Small};
    style.text_styles.insert(Body, FontId::proportional(14.0));
    style.text_styles.insert(Small, FontId::proportional(12.0));
    style.text_styles.insert(Button, FontId::new(13.5, bold()));
    style.text_styles.insert(Heading, FontId::new(18.0, bold()));

    let mut visuals = egui::Visuals::dark();
    visuals.window_fill = BG_CARD;
    visuals.window_stroke = Stroke::new(1.0_f32, BORDER_SUBTLE);
    visuals.window_corner_radius = CornerRadius::same(14);
    visuals.menu_corner_radius = CornerRadius::same(RADIUS);
    visuals.panel_fill = BG_DEEP;
    visuals.faint_bg_color = BG_CARD;
    visuals.extreme_bg_color = Color32::from_rgb(11, 16, 31);
    visuals.override_text_color = Some(TEXT_PRIMARY);
    visuals.hyperlink_color = ELECTRIC_BLUE;
    visuals.selection.bg_fill = SONIC_BLUE;
    visuals.selection.stroke = Stroke::new(1.5_f32, ELECTRIC_BLUE);
    visuals.widgets.noninteractive.bg_stroke = Stroke::new(1.0_f32, BORDER_SUBTLE);
    visuals.widgets.noninteractive.fg_stroke = Stroke::new(1.0_f32, TEXT_PRIMARY);
    for (widget, fill, stroke) in [
        (&mut visuals.widgets.inactive, BG_CARD_ALT, Stroke::NONE),
        (&mut visuals.widgets.hovered, BG_HOVER, Stroke::NONE),
        // Also the keyboard focus, which must be easy to see.
        (&mut visuals.widgets.active, BG_HOVER, Stroke::new(2.0_f32, ELECTRIC_BLUE)),
        (&mut visuals.widgets.open, BG_HOVER, Stroke::NONE),
    ] {
        widget.bg_fill = fill;
        widget.weak_bg_fill = fill;
        widget.bg_stroke = stroke;
        widget.fg_stroke = Stroke::new(1.5_f32, TEXT_PRIMARY);
        widget.corner_radius = CornerRadius::same(8);
        widget.expansion = 0.0;
    }
    style.visuals = visuals;
    if crate::platform::HANDHELD {
        // Finger-sized targets; colours, radii and type scale stay the desktop's.
        style.spacing.interact_size = Vec2::new(44.0, 44.0);
        style.spacing.button_padding = Vec2::new(16.0, 12.0);
        style.spacing.icon_width = 22.0;
        style.spacing.icon_width_inner = 13.0;
        style.spacing.combo_height = 340.0;
        style.interaction.selectable_labels = false;
    }
    ctx.set_style_of(egui::Theme::Dark, style.clone());
    ctx.set_style_of(egui::Theme::Light, style);
}

// ---- pictures ----

/// A picture compiled into the launcher, decoded once.
pub fn picture(ui: &Ui, name: &'static str, bytes: &'static [u8]) -> Option<TextureHandle> {
    let id = egui::Id::unique(("picture", name));
    if let Some(texture) = ui.data(|d| d.get_temp::<TextureHandle>(id)) {
        return Some(texture);
    }
    let image = image::load_from_memory(bytes).ok()?.to_rgba8();
    let size = [image.width() as usize, image.height() as usize];
    let image = egui::ColorImage::from_rgba_unmultiplied(size, image.as_raw());
    let options = egui::TextureOptions { mipmap_mode: Some(egui::TextureFilter::Linear), ..egui::TextureOptions::LINEAR };
    let texture = ui.ctx().load_texture(name, image, options);
    ui.data_mut(|d| d.insert_temp(id, texture.clone()));
    Some(texture)
}

/// The project's official logo (assets/branding, made by scripts/gen_branding.py).
pub fn logo(ui: &mut Ui, size: f32) -> egui::Response {
    let texture = if size * ui.ctx().pixels_per_point() <= 128.0 {
        picture(ui, "emblem_small", include_bytes!("../../assets/branding/emblem-small.png"))
    } else {
        picture(ui, "emblem", include_bytes!("../../assets/branding/emblem.png"))
    };
    // A picture for the controller: L and R already lead where a click on it does.
    let sense = if crate::platform::IS_SWITCH { egui::Sense::CLICK } else { egui::Sense::click() };
    let (rect, response) = ui.allocate_exact_size(Vec2::splat(size), sense);
    if let Some(texture) = texture {
        let uv = Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0));
        ui.painter().image(texture.id(), rect, uv, Color32::WHITE);
    }
    response
}

/// The emblem of the next episode: the official logo and artwork of Episode II in the ring of ours.
pub fn episode2(ui: &Ui, rect: Rect) {
    if let Some(texture) = picture(ui, "episode2", include_bytes!("../../assets/branding/episode2.png")) {
        ui.painter().image(texture.id(), rect, Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), Color32::WHITE);
    }
}

/// Fills `rect` with a two-colour gradient, downwards or to the right.
pub fn gradient(painter: &egui::Painter, rect: Rect, from: Color32, to: Color32, rightwards: bool) {
    let mut mesh = egui::Mesh::default();
    let (top_right, bottom_left) = if rightwards { (to, from) } else { (from, to) };
    mesh.colored_vertex(rect.left_top(), from);
    mesh.colored_vertex(rect.right_top(), top_right);
    mesh.colored_vertex(rect.right_bottom(), to);
    mesh.colored_vertex(rect.left_bottom(), bottom_left);
    mesh.add_triangle(0, 1, 2);
    mesh.add_triangle(0, 2, 3);
    painter.add(mesh);
}

// ---- surfaces ----

pub fn card_frame() -> egui::Frame {
    egui::Frame::NONE.fill(BG_CARD).corner_radius(CornerRadius::same(RADIUS)).inner_margin(Margin::same(18))
}

/// Standard surface. It always fills its column, so edges line up.
pub fn card<R>(ui: &mut Ui, add: impl FnOnce(&mut Ui) -> R) -> egui::InnerResponse<R> {
    card_frame().show(ui, |ui| {
        ui.set_width(ui.available_width());
        add(ui)
    })
}

/// A surface that asks for attention: same tone, with a coloured edge on the left.
pub fn accent_card<R>(ui: &mut Ui, accent: Color32, add: impl FnOnce(&mut Ui) -> R) -> egui::InnerResponse<R> {
    let out = card(ui, add);
    let rect = out.response.rect;
    let edge = CornerRadius { nw: RADIUS, sw: RADIUS, ne: 0, se: 0 };
    ui.painter().with_clip_rect(rect.with_max_x(rect.left() + 4.0)).rect_filled(rect.with_max_x(rect.left() + 20.0), edge, accent);
    out
}

// ---- text ----

pub fn title(text: impl Into<String>) -> RichText {
    RichText::new(text).size(15.5).family(bold()).color(TEXT_PRIMARY)
}

/// Name of a page and what it is for. On a phone the bar above already has the name.
pub fn section_heading(ui: &mut Ui, title: &str, subtitle: &str) {
    let compact = crate::ui::layout::is_compact(ui);
    if compact && subtitle.is_empty() {
        return;
    }
    ui.scope(|ui| {
        ui.spacing_mut().item_spacing.y = 4.0;
        if !compact {
            ui.label(RichText::new(title).size(24.0).family(display()).color(TEXT_PRIMARY));
        }
        if !subtitle.is_empty() {
            ui.label(RichText::new(subtitle).size(13.5).color(TEXT_SECONDARY));
        }
    });
    ui.add_space(10.0);
}

/// A short state in its colour. It is one widget, so a wrapping row moves it as a whole.
pub fn status_badge(ui: &mut Ui, label: impl AsRef<str>, color: Color32) {
    let pad = Vec2::new(8.0, 3.0);
    let room = (ui.max_rect().width() - 2.0 * pad.x).max(40.0);
    let text = RichText::new(label.as_ref()).color(color).size(12.0).family(bold());
    let galley = egui::WidgetText::from(text).into_galley(ui, Some(egui::TextWrapMode::Wrap), room, egui::TextStyle::Body);
    let (rect, response) = ui.allocate_exact_size(galley.size() + 2.0 * pad, egui::Sense::hover());
    response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Label, true, label.as_ref()));
    let fill = Color32::from_rgba_unmultiplied(color.r(), color.g(), color.b(), 28);
    ui.painter().rect_filled(rect, CornerRadius::same(6), fill);
    ui.painter().galley(rect.min + pad, galley, color);
}

// ---- buttons ----

fn solid(text: &str, size: f32, color: Color32, fill: Color32, min_size: Vec2) -> egui::Button<'_> {
    egui::Button::new(RichText::new(text).size(size).family(bold()).color(color))
        .fill(fill)
        .corner_radius(CornerRadius::same(9))
        .min_size(min_size)
}

pub fn primary_button(text: &str, min_size: Vec2) -> egui::Button<'_> {
    solid(text, 14.0, Color32::WHITE, SONIC_BLUE, min_size)
}
/// The main action of a screen.
pub fn gold_button(text: &str, min_size: Vec2) -> egui::Button<'_> {
    solid(text, 14.5, ON_GOLD, RING_GOLD, min_size)
}
/// Cannot be undone, or stops something. Quiet until it is needed.
pub fn danger_button(text: &str, min_size: Vec2) -> egui::Button<'_> {
    solid(text, 13.5, ERR_CRIMSON, Color32::from_rgb(58, 29, 44), min_size)
}

/// Text that acts: no surface until the pointer is over it.
pub fn link(ui: &mut Ui, text: &str) -> egui::Response {
    // In a wrapping row, a link that does not fit in what is left goes whole to the next row:
    // egui would otherwise break it letter by letter at the edge of the screen.
    crate::ui::layout::fit_text(ui, text, egui::FontId::new(13.5, bold()), 3.0);
    let text = RichText::new(text).size(13.5).family(bold()).color(ELECTRIC_BLUE);
    ui.scope(|ui| {
        // Aligned with the text around it.
        ui.spacing_mut().button_padding.x = 2.0;
        ui.add(egui::Button::new(text).frame_when_inactive(false)).on_hover_cursor(egui::CursorIcon::PointingHand)
    })
    .inner
}
