//! Touch controls of the game on the Switch. The game draws and edits them; this page writes
//! what it reads (`touch_conf.rs`).
use super::{layout, theme};
use crate::i18n::{t, tf};
use crate::touch_conf::{TouchConf, CONTROLS};
use eframe::egui::{self, RichText, Ui};
use std::path::PathBuf;

fn path() -> PathBuf {
    crate::platform::switch::files_dir().join("touch.conf")
}

fn pick(ui: &mut Ui, conf: &mut TouchConf, key: &str, label: &str, options: &[(&str, String)]) {
    layout::field(ui, &t(label), None, 220.0, |ui, w| {
        let mut now = conf.get(key).to_string();
        let shown = options.iter().find(|o| o.0 == now).or(options.first()).map(|o| o.1.clone()).unwrap_or_default();
        let list: Vec<_> = options.iter().map(|(v, text)| (v.to_string(), text.clone(), true)).collect();
        if layout::choice(ui, key, w, &mut now, shown, list) {
            conf.set(key, &now);
        }
    });
}

fn slide(ui: &mut Ui, conf: &mut TouchConf, key: &str, label: String, range: std::ops::RangeInclusive<i32>, unit: &str) {
    let mut now = conf.number(key, *range.start(), *range.end());
    let changed = layout::field(ui, &label, None, 220.0, |ui, w| layout::slider(ui, w, &mut now, range, 0.0, 0, unit).changed());
    if changed {
        conf.set(key, &now.to_string());
    }
}

fn percent(text: &str, value: i32) -> String {
    tf(text, &[("n", &(value as f32 * 100.0 / 255.0).round().to_string())])
}

/// Draws the section. True when the player wants to arrange the controls inside the game.
pub fn section(ui: &mut Ui) -> bool {
    let id = egui::Id::unique("touch_conf");
    let read = || TouchConf::parse(&std::fs::read_to_string(path()).unwrap_or_default());
    let before: TouchConf = ui.data(|d| d.get_temp(id)).unwrap_or_else(read);
    let mut conf = before.clone();
    let mut edit = false;
    theme::card(ui, |ui| {
        ui.label(RichText::new(t("touch.title")).size(16.0).family(theme::bold()));
        ui.add_space(6.0);
        pick(ui, &mut conf, "mode", "touch.show", &[("auto", t("touch.auto")), ("always", t("touch.always")), ("off", t("touch.off"))]);
        if conf.get("mode") == "off" {
            return;
        }
        let mut hide = conf.get("hide_on_pad") == "1";
        if layout::toggle(ui, &mut hide, &t("touch.hide_on_pad"), None) {
            conf.set("hide_on_pad", if hide { "1" } else { "0" });
        }
        if hide {
            pick(ui, &mut conf, "reappear", "touch.reappear", &[("touch", t("touch.on_touch")), ("time", t("touch.after_time")), ("manual", t("touch.by_shortcut"))]);
            if conf.get("reappear") == "time" {
                slide(ui, &mut conf, "reappear_seconds", t("touch.after_time"), 1..=60, " s");
            }
        }
        pick(ui, &mut conf, "shortcut", "touch.shortcut", &[("minus", "−".into()), ("l3r3", "L3 + R3".into()), ("minus_r3", "− + R3".into()), ("none", t("touch.none"))]);
        pick(ui, &mut conf, "layout", "touch.layout", &[("dpad", t("touch.dpad")), ("analog", t("touch.analog"))]);
        if conf.get("layout") == "analog" {
            pick(ui, &mut conf, "stick", "touch.stick", &[("fixed", t("touch.fixed")), ("floating", t("touch.floating"))]);
            slide(ui, &mut conf, "dead_zone", t("touch.dead_zone"), 0..=60, "%");
        }
        let all = percent("touch.opacity", conf.number("opacity", 0, 255));
        slide(ui, &mut conf, "opacity", all, 0..=255, "");
        let mut haptic = conf.get("haptic") == "1";
        if layout::toggle(ui, &mut haptic, &t("touch.haptic"), None) {
            conf.set("haptic", if haptic { "1" } else { "0" });
        }
        if haptic {
            slide(ui, &mut conf, "haptic_strength", t("touch.strength"), 0..=100, "%");
        }
        egui::CollapsingHeader::new(RichText::new(t("touch.each")).family(theme::bold())).id_salt("touch_each").show(ui, |ui| {
            let hidden = if conf.get("layout") == "analog" { "dpad" } else { "analog" };
            for (name, label, _) in CONTROLS.iter().filter(|c| c.0 != hidden) {
                let mut shown = conf.part(name, 4) != 0;
                if layout::toggle(ui, &mut shown, &t(label), None) {
                    conf.set_part(name, 4, shown as i32);
                }
                let mut opacity = conf.part(name, 3).clamp(0, 255);
                let text = percent("touch.one", opacity);
                if shown && layout::field(ui, &text, None, 220.0, |ui, w| layout::slider(ui, w, &mut opacity, 0..=255, 0.0, 0, "").changed()) {
                    conf.set_part(name, 3, opacity);
                }
            }
        });
        ui.add_space(6.0);
        ui.horizontal_wrapped(|ui| {
            edit = layout::button(ui, t("touch.edit")).clicked();
            if layout::button(ui, t("touch.reset")).clicked() {
                conf = TouchConf::default();
            }
        });
        // The HUD button of the game is the one of Android, and so is the text about it.
        for text in ["touch.edit_hint", "audio.mapping_android"] {
            ui.label(RichText::new(t(text)).size(12.5).color(theme::TEXT_SECONDARY));
        }
    });
    if edit {
        conf.set("edit", "1");
    }
    if conf != before {
        if let Err(e) = conf.save(&path()) {
            crate::platform::switch::report_failure(format!("touch.conf: {e}"));
        }
    }
    ui.data_mut(|d| d.insert_temp(id, conf));
    edit
}

/// The arrangement ends with the game that was opened for it.
pub fn end_edit() {
    let path = path();
    let Ok(text) = std::fs::read_to_string(&path) else { return };
    let mut conf = TouchConf::parse(&text);
    if conf.get("edit") != "0" {
        conf.set("edit", "0");
        let _ = conf.save(&path);
    }
}
