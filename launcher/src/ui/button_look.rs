//! "Controller button style" and, where there is a touch screen, the look of its buttons.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::glyphs::{self, Look};
use crate::i18n;
use crate::input::ControllerSnapshot;
use eframe::egui::{self, RichText, TextureHandle, Ui, Vec2};
use std::collections::HashMap;
use std::ffi::c_int;
use std::time::{Duration, Instant};

#[derive(Default)]
pub struct Icons {
    look: Look,
    read: Option<Instant>,
    textures: HashMap<(c_int, c_int), Option<TextureHandle>>,
}

pub fn style_name(style: c_int) -> String {
    let generic = |maker: &str| format!("{maker} ({})", i18n::t("glyphs.generic"));
    match style {
        1 => "Nintendo Switch".into(),
        2 => "Xbox 360".into(),
        3 => "Xbox One".into(),
        4 => "Xbox Series X|S".into(),
        5 => generic("Xbox"),
        6 => "PlayStation 3".into(),
        7 => "PlayStation 4".into(),
        8 => "PlayStation 5".into(),
        9 => generic("PlayStation"),
        10 => i18n::t("glyphs.generic_pad"),
        11 => i18n::t("glyphs.letters"),
        _ => i18n::t("glyphs.auto"),
    }
}

pub fn touch_name(touch: c_int) -> String {
    match touch {
        1 => "Nintendo".into(),
        2 => "Xbox".into(),
        3 => "PlayStation".into(),
        4 => i18n::t("glyphs.generic_pad"),
        _ => i18n::t("glyphs.classic"),
    }
}

impl Icons {
    /// One button; false when the set does not have it.
    pub fn show(&mut self, ui: &mut Ui, set: c_int, glyph: c_int, size: f32) -> bool {
        let texture = self.textures.entry((set, glyph)).or_insert_with(|| {
            let rgba = glyphs::icon(set, glyph)?;
            let image = egui::ColorImage::from_rgba_unmultiplied([glyphs::CELL; 2], &rgba);
            Some(ui.ctx().load_texture(format!("glyph_{set}_{glyph}"), image, egui::TextureOptions::LINEAR))
        });
        let Some(texture) = texture else { return false };
        ui.add(egui::Image::new((texture.id(), Vec2::splat(size))));
        true
    }

    /// The set shown for this controller. The game may have rewritten the file.
    pub fn set(&mut self, path: &std::path::Path, pad: Option<&ControllerSnapshot>) -> c_int {
        if self.read.is_none_or(|t| t.elapsed() > Duration::from_millis(500)) {
            self.look = Look::load(path);
            self.read = Some(Instant::now());
        }
        self.look.set(pad)
    }

    fn row(&mut self, ui: &mut Ui, set: c_int, which: &[c_int]) {
        // On a dark plate, as behind most of the game's texts: some buttons are nearly black.
        egui::Frame::new().fill(theme::BG_DEEP).corner_radius(8).inner_margin(8).show(ui, |ui| {
            ui.horizontal_wrapped(|ui| {
                for glyph in which {
                    self.show(ui, set, *glyph, 34.0);
                }
            });
        });
    }
}

pub fn card(app: &mut LauncherApp, ui: &mut Ui, pad: Option<&ControllerSnapshot>) {
    use glyphs::*;
    let path = app.paths.glyphs_file();
    let icons = &mut app.icons;
    let set = icons.set(&path, pad);
    let mut look = icons.look;
    let mut changed = layout::field(ui, &i18n::t("glyphs.style"), None, 220.0, |ui, w| {
        let list: Vec<_> = (0..STYLES).map(|s| (s, style_name(s), true)).collect();
        layout::choice(ui, "glyph_style", w, &mut look.style, style_name(icons.look.style), list)
    });
    ui.label(RichText::new(i18n::t("glyphs.style_hint")).size(12.5).color(theme::TEXT_SECONDARY));
    ui.add_space(4.0);
    icons.row(ui, set, &[SOUTH, EAST, WEST, NORTH, L1, R1, L2, R2, START, DPAD, STICK]);
    if crate::platform::HANDHELD {
        ui.add_space(10.0);
        changed |= layout::field(ui, &i18n::t("glyphs.touch"), None, 220.0, |ui, w| {
            let list: Vec<_> = (0..TOUCH_LOOKS).map(|s| (s, touch_name(s), true)).collect();
            layout::choice(ui, "glyph_touch", w, &mut look.touch, touch_name(icons.look.touch), list)
        });
        ui.label(RichText::new(i18n::t("glyphs.touch_hint")).size(12.5).color(theme::TEXT_SECONDARY));
        ui.add_space(4.0);
        icons.row(ui, icons.look.touch_set(), &[SOUTH, WEST, EAST, NORTH, START, DPAD, STICK]);
    }
    if changed {
        icons.look = look;
        if let Err(e) = look.save(&path) {
            app.logger.warn(crate::logging::LogCategory::Launcher, format!("{}: {e}", path.display()));
        }
    }
}
