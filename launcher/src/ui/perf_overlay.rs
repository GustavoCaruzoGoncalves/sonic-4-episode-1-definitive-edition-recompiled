//! The "Performance overlay" page. Every change is saved at once and reaches a running game.

use crate::app::LauncherApp;
use crate::i18n;
use crate::perf_overlay::{self as overlay, HotkeyError, Settings};
use crate::platform::HANDHELD;
use crate::ui::{layout, theme};
use eframe::egui::{self, Color32, CornerRadius, Rect, RichText, Stroke, TextureHandle, Ui, Vec2};
use std::os::raw::c_int;

/// The rendered panel and what it was rendered from.
pub struct Preview {
    of: (Settings, (i32, i32), u32),
    texture: Option<TextureHandle>,
}

pub fn render_perf_overlay(app: &mut LauncherApp, ui: &mut Ui) {
    theme::section_heading(ui, &i18n::t("perf_overlay.title"), &i18n::t("perf_overlay.subtitle"));

    capture_hotkey(app, ui);

    theme::card(ui, |ui| {
        let s = &mut app.overlay.settings;
        ui.horizontal_wrapped(|ui| {
            flag(ui, &mut s.enabled, "perf_overlay.enable", Some("perf_overlay.enable_hint"));
            if s.enabled != 0 {
                theme::status_badge(ui, i18n::t("perf_overlay.on"), theme::EMERALD_OK);
            } else {
                theme::status_badge(ui, i18n::t("perf_overlay.off"), theme::TEXT_MUTED);
            }
        });
        ui.add_space(8.0);
        preview(app, ui);
    });
    ui.add_space(12.0);

    layout::columns(ui, 2, |i, ui| {
        if i == 1 {
            theme::card(ui, |ui| {
                ui.set_width(ui.available_width());
                metrics(&mut app.overlay.settings, ui);
            });
            return;
        }
        theme::card(ui, |ui| {
            ui.set_width(ui.available_width());
            appearance(&mut app.overlay.settings, ui);
        });
        ui.add_space(4.0);
        theme::card(ui, |ui| {
            ui.set_width(ui.available_width());
            controls(app, ui);
        });
    });

    ui.add_space(10.0);
    if layout::main_button(ui, egui::Button::new(i18n::t("perf_overlay.restore"))).clicked() {
        app.overlay.settings.restore_defaults();
        app.overlay.capturing = false;
        app.overlay.capture_error = None;
        app.show_toast(&i18n::t("perf_overlay.restored"), false);
    }

    let file = app.paths.perf_overlay_file();
    if let Err(e) = app.overlay.save(&file) {
        app.show_toast(&i18n::tf("pipeline.error", &[("err", &e.to_string())]), true);
    }
}

fn card_title(ui: &mut Ui, key: &str) {
    ui.label(RichText::new(i18n::t(key)).size(16.0).family(theme::bold()));
    ui.add_space(6.0);
}

fn group(ui: &mut Ui, key: &str) {
    ui.add_space(4.0);
    ui.label(RichText::new(i18n::t(key)).size(12.5).color(theme::TEXT_SECONDARY));
}

fn flag(ui: &mut Ui, value: &mut c_int, key: &str, hint: Option<&str>) {
    let mut on = *value != 0;
    if layout::toggle(ui, &mut on, &i18n::t(key), hint.map(i18n::t).as_deref()) {
        *value = c_int::from(on);
    }
}

fn percent(ui: &mut Ui, w: f32, value: &mut f32, range: std::ops::RangeInclusive<f32>) {
    let mut p = (*value * 100.0).round();
    if layout::slider(ui, w, &mut p, *range.start() * 100.0..=*range.end() * 100.0, 5.0, 0, " %").changed() {
        *value = p / 100.0;
    }
}

/// `layout::field` with the controls of the card lined up one below the other.
fn field<R>(ui: &mut Ui, label: &str, hint: Option<&str>, add: impl FnOnce(&mut Ui, f32) -> R) -> R {
    if HANDHELD || layout::is_compact(ui) {
        return layout::field(ui, label, hint, 0.0, add);
    }
    let label_width = (ui.available_width() * 0.42).min(186.0);
    let width = (ui.available_width() - label_width - 12.0).min(210.0);
    let row = ui.horizontal(|ui| {
        ui.allocate_ui_with_layout(Vec2::new(label_width, 30.0), egui::Layout::left_to_right(egui::Align::Center), |ui| {
            ui.set_width(label_width);
            ui.add(egui::Label::new(label).wrap());
        });
        ui.spacing_mut().slider_width = (width - 72.0).clamp(60.0, 140.0);
        add(ui, width)
    });
    if let Some(hint) = hint {
        row.response.on_hover_text(hint);
    }
    row.inner
}

fn appearance(s: &mut Settings, ui: &mut Ui) {
    card_title(ui, "perf_overlay.appearance");

    let name = |v: c_int| i18n::t(if v == overlay::COMPACT { "perf_overlay.compact" } else { "perf_overlay.expanded" });
    field(ui, &i18n::t("perf_overlay.layout"), None, |ui, w| {
        let current = name(s.layout);
        let options = [overlay::EXPANDED, overlay::COMPACT].map(|v| (v, name(v), true));
        layout::choice(ui, "overlay_layout", w, &mut s.layout, current, options)
    });

    let corner = |v: c_int| {
        i18n::t(match v {
            overlay::TOP_LEFT => "perf_overlay.top_left",
            overlay::BOTTOM_LEFT => "perf_overlay.bottom_left",
            overlay::BOTTOM_RIGHT => "perf_overlay.bottom_right",
            _ => "perf_overlay.top_right",
        })
    };
    field(ui, &i18n::t("perf_overlay.position"), None, |ui, w| {
        let current = corner(s.corner);
        let all = [overlay::TOP_LEFT, overlay::TOP_RIGHT, overlay::BOTTOM_LEFT, overlay::BOTTOM_RIGHT];
        layout::choice(ui, "overlay_corner", w, &mut s.corner, current, all.map(|v| (v, corner(v), true)))
    });

    let hint = i18n::t("perf_overlay.scale_hint");
    field(ui, &i18n::t("perf_overlay.scale"), Some(&hint), |ui, w| {
        percent(ui, w, &mut s.scale, overlay::SCALE_RANGE);
    });
    field(ui, &i18n::t("perf_overlay.opacity"), None, |ui, w| {
        percent(ui, w, &mut s.opacity, 0.0..=1.0);
    });

    ui.add_space(6.0);
    let custom = i18n::t("perf_overlay.theme_custom");
    let theme_name = |t: Option<usize>| t.map_or(custom.clone(), |i| i18n::t(overlay::THEMES[i].0));
    let mut chosen = s.theme();
    let changed = field(ui, &i18n::t("perf_overlay.colors"), None, |ui, w| {
        let options: Vec<_> = (0..overlay::THEMES.len()).map(|i| (Some(i), theme_name(Some(i)), true)).collect();
        layout::choice(ui, "overlay_theme", w, &mut chosen, theme_name(s.theme()), options)
    });
    if let (true, Some(i)) = (changed, chosen) {
        s.set_colors(overlay::THEMES[i].1);
    }
    ui.add_space(4.0);
    let mut colors = s.colors();
    let names = [
        i18n::t("perf_overlay.color_text"),
        i18n::t("perf_overlay.color_background"),
        "FPS".into(),
        "CPU".into(),
        "GPU".into(),
        i18n::t("perf_overlay.color_memory"),
    ];
    let mut edited = false;
    ui.columns(3, |cols| {
        for (i, (value, name)) in colors.iter_mut().zip(names).enumerate() {
            cols[i % 3].horizontal(|ui| {
                let [_, r, g, b] = value.to_be_bytes();
                let mut rgb = [r, g, b];
                if ui.color_edit_button_srgb(&mut rgb).changed() {
                    *value = u32::from_be_bytes([0, rgb[0], rgb[1], rgb[2]]);
                    edited = true;
                }
                ui.add(egui::Label::new(RichText::new(name).size(12.5)).truncate());
            });
        }
    });
    if edited {
        s.set_colors(colors);
    }
}

fn metrics(s: &mut Settings, ui: &mut Ui) {
    card_title(ui, "perf_overlay.metrics");
    let mut row = |ui: &mut Ui, bit: u32, label: String| {
        let mut on = s.metrics & bit != 0;
        if layout::toggle(ui, &mut on, &label, None) {
            s.metrics ^= bit;
        }
    };
    group(ui, "perf_overlay.group_performance");
    row(ui, overlay::M_FPS, i18n::t("perf_overlay.m_fps"));
    row(ui, overlay::M_FRAMETIME, i18n::t("perf_overlay.m_frametime"));
    row(ui, overlay::M_STATS, i18n::t("perf_overlay.m_stats"));
    row(ui, overlay::M_GRAPH, i18n::t("perf_overlay.m_graph"));
    group(ui, "perf_overlay.group_hardware");
    let mut pair = |ui: &mut Ui, a: (u32, String), b: (u32, String)| {
        ui.columns(2, |c| {
            row(&mut c[0], a.0, a.1);
            row(&mut c[1], b.0, b.1);
        });
    };
    pair(ui, (overlay::M_CPU, "CPU".into()), (overlay::M_GPU, "GPU".into()));
    pair(ui, (overlay::M_RAM, "RAM".into()), (overlay::M_VRAM, "VRAM".into()));
    group(ui, "perf_overlay.group_extra");
    row(ui, overlay::M_TEMPS, i18n::t("perf_overlay.m_temps"));
    row(ui, overlay::M_RESOLUTION, i18n::t("perf_overlay.m_resolution"));
    row(ui, overlay::M_LIMIT, i18n::t("perf_overlay.m_limit"));
    row(ui, overlay::M_REFRESH, i18n::t("perf_overlay.m_refresh"));
    ui.add_space(6.0);
    flag(ui, &mut s.show_unavailable, "perf_overlay.show_unavailable", Some("perf_overlay.show_unavailable_hint"));
}

fn controls(app: &mut LauncherApp, ui: &mut Ui) {
    card_title(ui, "perf_overlay.controls");
    if HANDHELD {
        flag(ui, &mut app.overlay.settings.gesture, "perf_overlay.gesture", None);
        ui.label(RichText::new(i18n::t("perf_overlay.gesture_hint")).size(12.0).color(theme::TEXT_SECONDARY));
        return;
    }
    let store = &mut app.overlay;
    let width = (ui.available_width() * 0.42).min(190.0);
    ui.horizontal_wrapped(|ui| {
        ui.label(i18n::t("perf_overlay.hotkey"));
        let text = if store.capturing {
            i18n::t("perf_overlay.hotkey_press")
        } else {
            store.settings.hotkey_text().unwrap_or_else(|| i18n::t("perf_overlay.hotkey_none"))
        };
        let mut button = egui::Button::new(RichText::new(text).family(theme::bold())).min_size(Vec2::new(width, 30.0));
        if store.capturing {
            button = button.stroke(Stroke::new(1.5_f32, theme::RING_GOLD));
        }
        if ui.add(button).clicked() {
            store.capturing = !store.capturing;
            store.capture_error = None;
        }
        if store.settings.key != 0 && !store.capturing && layout::button(ui, i18n::t("perf_overlay.hotkey_clear")).clicked() {
            store.settings.key = 0;
        }
    });
    let (text, color) = match store.capture_error {
        Some(HotkeyError::Taken) => ("perf_overlay.hotkey_taken", theme::WARN_AMBER),
        Some(HotkeyError::Unusable) => ("perf_overlay.hotkey_unusable", theme::WARN_AMBER),
        None => ("perf_overlay.hotkey_hint", theme::TEXT_SECONDARY),
    };
    ui.label(RichText::new(i18n::t(text)).size(12.0).color(color));
}

/// Takes the next key press for the shortcut; Escape leaves it as it was.
fn capture_hotkey(app: &mut LauncherApp, ui: &Ui) {
    let store = &mut app.overlay;
    if !store.capturing {
        return;
    }
    let pressed = ui.input_mut(|i| {
        let found = i.events.iter().find_map(|e| match e {
            egui::Event::Key { key, pressed: true, repeat: false, modifiers, .. } => Some((*key, *modifiers)),
            _ => None,
        });
        // The key is not meant for the page as well.
        i.events.retain(|e| !matches!(e, egui::Event::Key { .. } | egui::Event::Text(_)));
        found
    });
    let Some((key, modifiers)) = pressed else { return };
    if key == egui::Key::Escape {
        store.capturing = false;
        store.capture_error = None;
        return;
    }
    match overlay::hotkey_from_egui(key, modifiers) {
        Ok((key, mods)) => {
            store.settings.key = key;
            store.settings.mods = mods;
            store.capturing = false;
            store.capture_error = None;
        }
        Err(e) => store.capture_error = Some(e),
    }
}

/// The overlay as the game draws it, in its corner of a picture of the game.
fn preview(app: &mut LauncherApp, ui: &mut Ui) {
    let ppp = ui.ctx().pixels_per_point();
    let compact = layout::is_compact(ui);
    let width = ui.available_width();
    let height = if compact { 230.0 } else { 300.0 };
    let (rect, _) = ui.allocate_exact_size(Vec2::new(width, height), egui::Sense::hover());
    let painter = ui.painter().with_clip_rect(rect);
    backdrop(ui, rect, !app.game_has_the_machine());

    let margin = 12.0;
    let room = (((width - 2.0 * margin) * ppp) as i32, ((height - 2.0 * margin) * ppp) as i32);
    let s = app.overlay.settings;
    let of = (s, room, ppp.to_bits());
    if app.overlay_preview.as_ref().is_none_or(|p| p.of != of) {
        // At the size it has in a 720p window (on phones: on the phone itself).
        let window = if HANDHELD { (room.0.max(960), room.0.max(960) * 9 / 16) } else { (1280, 720) };
        let density = if HANDHELD { ppp } else { 0.0 };
        let mut sized = s;
        if !HANDHELD {
            sized.scale *= ppp;
        }
        let panel = overlay::preview(&sized, window, density, room, HANDHELD);
        let texture = (!panel.rgba.is_empty()).then(|| {
            let image = egui::ColorImage::from_rgba_premultiplied([panel.width, panel.height], &panel.rgba);
            ui.ctx().load_texture("perf_overlay_preview", image, egui::TextureOptions::NEAREST)
        });
        app.overlay_preview = Some(Preview { of, texture });
    }
    let Some(texture) = app.overlay_preview.as_ref().and_then(|p| p.texture.as_ref()) else {
        return;
    };
    let size = texture.resolution_vec2() / ppp;
    let inner = rect.shrink(margin);
    let left = matches!(s.corner, overlay::TOP_LEFT | overlay::BOTTOM_LEFT);
    let top = matches!(s.corner, overlay::TOP_LEFT | overlay::TOP_RIGHT);
    let min = egui::pos2(
        if left { inner.left() } else { inner.right() - size.x },
        if top { inner.top() } else { inner.bottom() - size.y },
    );
    // Whole pixels, or the text would be blurred.
    let min = egui::pos2((min.x * ppp).round() / ppp, (min.y * ppp).round() / ppp);
    let tint = if s.enabled != 0 { Color32::WHITE } else { Color32::from_white_alpha(110) };
    painter.image(
        texture.id(),
        Rect::from_min_size(min, size),
        Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)),
        tint,
    );
}

fn backdrop(ui: &Ui, r: Rect, playing: bool) {
    super::stage_video::paint(ui, r, playing, Color32::WHITE);
    ui.painter().rect_stroke(r, CornerRadius::ZERO, Stroke::new(1.0_f32, theme::BORDER_SUBTLE), egui::StrokeKind::Inside);
}
