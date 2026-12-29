//! The automatic part of the graphics screen: what this machine is, what was measured on it
//! and what that led to. Every value comes from the system or from a run of the game.

use crate::app::LauncherApp;
use crate::auto_graphics::{self as auto, AutoMode, Param, MAX_RUNS};
use crate::graphics_options::uses_opengl;
use crate::i18n::{t, tf};
use crate::ui::{layout, theme};
use eframe::egui::{RichText, Ui};

fn note(ui: &mut Ui, text: String) {
    ui.label(RichText::new(text).size(12.0).color(theme::TEXT_SECONDARY));
}

fn number(v: f32) -> String {
    if v < 0.0 { t("hardware.unknown") } else { format!("{v:.1}") }
}

/// Returns true when a setting changed.
pub fn card(app: &mut LauncherApp, ui: &mut Ui) -> bool {
    let mut changed = false;
    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.label(theme::title(t("auto.title")));
        ui.add_space(4.0);
        if let Some(e) = &app.auto.running {
            let n = e.runs.len().max(1).to_string();
            ui.label(tf("auto.running", &[("n", &n), ("max", &MAX_RUNS.to_string())]));
            note(ui, t("auto.running_hint"));
            ui.add_space(6.0);
            if layout::button(ui, t("auto.cancel")).clicked() {
                if app.runtime.is_running() {
                    app.stop_running_game();
                }
                app.auto.cancel(&app.paths);
            }
            return;
        }
        let g = &mut app.config.global_graphics;
        let mut mode = g.auto_mode;
        if layout::segments(ui, &mut mode, &AutoMode::ALL.map(|m| (m, t(m.key())))) {
            auto::set_mode(g, mode, &app.auto.profile);
            changed = true;
        }
        note(ui, t(match g.auto_mode {
            AutoMode::Manual => "auto.manual_hint",
            AutoMode::Auto => "auto.intro",
            AutoMode::Quality => "auto.intro_quality",
            AutoMode::Performance => "auto.intro_performance",
        }));
        ui.add_space(6.0);
        facts(app, ui);
        if uses_opengl(&app.config.global_graphics) {
            if app.config.global_graphics.auto_mode != AutoMode::Manual {
                note(ui, t("auto.opengl"));
            }
            return;
        }
        results(app, ui);
        changed |= options(app, ui);
        ui.add_space(6.0);
        let playing = app.game_has_the_machine();
        let mut start = false;
        layout::actions(ui, |ui| {
            let measured = app.auto.profile.choice(app.config.global_graphics.auto_mode).is_some();
            ui.add_enabled_ui(!playing, |ui| {
                start = layout::button(ui, t(if measured { "auto.rerun" } else { "auto.run" })).clicked();
            });
            let g = &mut app.config.global_graphics;
            if (g.auto_mode == AutoMode::Manual || !g.auto_released.is_empty()) && layout::button(ui, t("auto.back")).clicked() {
                auto::take_back(g, &app.auto.profile);
                changed = true;
            }
        });
        note(ui, tf("auto.run_hint", &[("max", &MAX_RUNS.to_string())]));
        if start {
            app.optimize_graphics();
            changed = true;
        }
    });
    ui.add_space(8.0);
    changed
}

fn facts(app: &LauncherApp, ui: &mut Ui) {
    let d = &app.auto.device;
    layout::info_row(ui, &t("auto.device"), &d.title());
    layout::info_row(ui, "CPU", &d.details());
    let memory = if d.gpu_memory_mb > 0 { format!(" · {:.1} GB", d.gpu_memory_mb as f32 / 1024.0) } else { String::new() };
    let gpu = if d.gpu.is_empty() { t("hardware.vk_no_gpu") } else { format!("{}{memory} · Vulkan {}", d.gpu, d.vulkan) };
    layout::info_row(ui, "GPU", &gpu);
    if !d.driver.is_empty() {
        layout::info_row(ui, "Driver", d.driver.split(" · Driver").next().unwrap_or_default());
    }
    layout::info_row(ui, &t("auto.output"), &format!("{} · {} Hz", d.screen, d.refresh_hz));
}

fn results(app: &LauncherApp, ui: &mut Ui) {
    let g = &app.config.global_graphics;
    let profile = &app.auto.profile;
    if g.auto_mode == AutoMode::Manual {
        return;
    }
    layout::info_row(ui, &t("auto.target"), "60 FPS");
    let Some(choice) = profile.choice(g.auto_mode) else {
        layout::info_row(ui, &t("auto.state"), &t("auto.none"));
        return;
    };
    let r = &choice.report;
    layout::info_row(ui, &t("auto.selected"), &choice.rung.text());
    let line = tf(
        "auto.result_line",
        &[("fps", &format!("{:.1}", r.fps)), ("low", &format!("{:.1}", r.low1)), ("p95", &number(r.p95_ms)), ("gpu", &number(r.gpu_ms))],
    );
    layout::info_row(ui, &t("auto.result"), &line);
    let cause = match r.bottleneck.as_str() {
        "none" => "auto.bn_none",
        "gpu" => "auto.bn_gpu",
        "cpu" => "auto.bn_cpu",
        "memory" => "auto.bn_memory",
        "shaders" => "auto.bn_shaders",
        "display" => "auto.bn_display",
        _ => "hardware.unknown",
    };
    layout::info_row(ui, &t("auto.bottleneck"), &t(cause));
    layout::info_row(ui, &t("auto.date"), &profile.date);
    let (key, colour) = match profile.stale(&app.auto.device) {
        Some(why) => (why.key(), theme::WARN_AMBER),
        None if choice.reached && !r.smooth(g.auto_mode) => ("auto.state_other", theme::WARN_AMBER),
        None if choice.reached => ("auto.state_good", theme::TEXT_PRIMARY),
        None => ("auto.state_below", theme::WARN_AMBER),
    };
    ui.label(RichText::new(format!("{}: {}", t("auto.state"), t(key))).color(colour));
}

/// The lines of the scene when they are the player's to choose. What was measured is the start.
fn by_hand(g: &mut crate::config::GraphicsConfig, ui: &mut Ui) -> bool {
    let top = if crate::platform::HANDHELD { 1080 } else { 2160 };
    let text = |h: u32| if h == 0 { t("auto.as_configured") } else { format!("{h}p") };
    let mut list: Vec<u32> = auto::HEIGHTS.into_iter().filter(|h| *h <= top).chain([0, g.manual_height]).collect();
    list.sort_unstable();
    list.dedup();
    let mut height = g.manual_height;
    let current = text(height);
    let changed = layout::field(ui, &t("auto.internal"), None, 220.0, |ui, w| {
        layout::choice(ui, "manual_height", w, &mut height, current, list.into_iter().map(|h| (h, text(h), true)))
    });
    if changed {
        auto::set_height(g, height);
    }
    changed
}

fn options(app: &mut LauncherApp, ui: &mut Ui) -> bool {
    let limits = auto::limits(&app.config.global_graphics, &app.auto.device);
    let g = &mut app.config.global_graphics;
    let mut changed = false;
    if g.auto_mode != AutoMode::Manual && !g.auto_released.is_empty() {
        let names: Vec<_> = g.auto_released.iter().map(|p| p.label()).collect();
        ui.label(RichText::new(tf("auto.released", &[("names", &names.join(", "))])).color(theme::WARN_AMBER));
    }
    if !auto::controls(g, Param::Resolution) {
        return by_hand(g, ui);
    }
    changed |= layout::toggle(ui, &mut g.auto_dynamic, &t("auto.dynamic"), Some(&t("auto.dynamic_hint")));
    let top = if crate::platform::HANDHELD { 1080 } else { 2160 };
    let sizes = [480u32, 540, 600, 720, 900, 1080, 1440, 2160];
    let mut limit = |ui: &mut Ui, label: &str, id: &str, value: &mut u32, now: u32, fits: &dyn Fn(u32) -> bool| {
        layout::field(ui, &t(label), None, 220.0, |ui, w| {
            let text = |v: u32| if v == 0 { tf("auto.limit_auto", &[("h", &now.to_string())]) } else { format!("{v}p") };
            let list: Vec<_> = std::iter::once(0).chain(sizes.into_iter().filter(|h| fits(*h))).map(|v| (v, text(v), true)).collect();
            changed |= layout::choice(ui, id, w, value, text(*value), list.into_iter());
        })
    };
    let (max, min) = (g.auto_max, g.auto_min);
    limit(ui, "auto.min", "auto_min", &mut g.auto_min, limits.0, &|h| h <= if max > 0 { max } else { limits.1 });
    limit(ui, "auto.max", "auto_max", &mut g.auto_max, limits.1, &|h| h >= min && h <= top);
    changed
}
