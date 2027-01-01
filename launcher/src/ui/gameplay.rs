//! The gameplay page: the original game, the new features, or a choice of each.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::gameplay::{BUTTONS_TEXT, DropDash, GameplayConfig, Mode, Physics, RunStyle, SuperMusic};
use crate::beta_levels;
use crate::i18n::t;
use crate::platform::{self, PickKind};
use eframe::egui::{RichText, Ui};

pub fn render(app: &mut LauncherApp, ui: &mut Ui) {
    theme::section_heading(ui, &t("gameplay.title"), &t("gameplay.next_launch"));
    let g = &mut app.config.global_input.gameplay;
    let before = g.clone();
    card(ui, "gameplay.mode", |ui| mode(g, ui));
    card(ui, "Drop Dash", |ui| drop_dash(g, ui));
    card(ui, "Peel Out", |ui| {
        layout::toggle(ui, &mut g.peel_out, &t("gameplay.peel_out"), None);
        note(ui, "gameplay.peel_out_how");
    });
    card(ui, "gameplay.run", |ui| {
        for (value, key) in RunStyle::ALL {
            ui.radio_value(&mut g.run_style, value, RichText::new(t(key)).size(14.0));
        }
        note(ui, "gameplay.run_hint");
    });
    card(ui, "Super Sonic", |ui| {
        layout::field(ui, &t("gameplay.music"), Some(&t("gameplay.music_hint")), 220.0, |ui, w| {
            let options = [SuperMusic::SpecialTheme, SuperMusic::KeepStageMusic].map(|m| (m, music(m), true));
            let current = music(g.super_sonic_music);
            layout::choice(ui, "super_music", w, &mut g.super_sonic_music, current, options)
        });
        if g.drop_dash != DropDash::Off {
            note(ui, "gameplay.super_button");
        }
    });
    card(ui, "gameplay.physics", |ui| {
        for p in Physics::ALL {
            ui.radio_value(&mut g.physics, p, RichText::new(p.name()).size(14.0));
        }
        note(ui, "gameplay.physics_hint");
    });
    let changed = *g != before;
    card(ui, "beta.title", |ui| beta(app, ui));
    if changed {
        app.save_config();
    }
}

/// A card with its title: a text of the launcher, or a name that is the same in every language.
fn card(ui: &mut Ui, title: &str, add: impl FnOnce(&mut Ui)) {
    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        let title = if title.contains('.') { t(title) } else { title.to_string() };
        ui.label(RichText::new(title).size(16.0).family(theme::bold()));
        ui.add_space(6.0);
        add(ui);
    });
    ui.add_space(8.0);
}

fn note(ui: &mut Ui, key: &str) {
    ui.add_space(4.0);
    ui.label(RichText::new(t(key)).size(13.0).color(theme::TEXT_SECONDARY));
}

/// The prototype's acts: the maps first, from the player's own copy, then the switch.
fn beta(app: &mut LauncherApp, ui: &mut Ui) {
    match beta_levels::finished() {
        Some(Ok(())) => {
            // Choosing the file is asking for the acts.
            app.config.global_input.gameplay.beta_levels = true;
            app.save_config();
            app.show_toast(&t("beta.ready"), false);
        }
        Some(Err(e)) => app.show_toast(&e, true),
        None => {}
    }
    let installed = beta_levels::installed(&app.paths.data_root);
    let mut on = installed && app.config.global_input.gameplay.beta_levels;
    if ui.add_enabled_ui(installed, |ui| layout::toggle(ui, &mut on, &t("beta.toggle"), None)).inner {
        app.config.global_input.gameplay.beta_levels = on;
        app.save_config();
    }
    note(ui, "beta.what");
    note(ui, if installed { "beta.ready" } else { "beta.need" });
    ui.add_space(8.0);
    if beta_levels::importing() {
        ui.horizontal(|ui| {
            ui.spinner();
            ui.label(t("beta.importing"));
        });
        ui.ctx().request_repaint_after(std::time::Duration::from_millis(200));
    } else if installed {
        if layout::button(ui, t("beta.remove")).clicked() {
            app.config.global_input.gameplay.beta_levels = false;
            app.save_config();
            if let Err(e) = beta_levels::remove(&app.paths.data_root) {
                app.show_toast(&e, true);
            }
        }
    } else if layout::button(ui, t("beta.choose")).clicked() {
        platform::pick(PickKind::Prototype);
    }
}

fn mode(g: &mut GameplayConfig, ui: &mut Ui) {
    let mut mode = g.mode();
    let mut options = vec![(Mode::Original, t("gameplay.mode_original")), (Mode::NewFeatures, t("gameplay.mode_new"))];
    if mode == Mode::Custom {
        options.push((Mode::Custom, t("preset.custom")));
    }
    // Three names do not fit side by side on a phone held upright.
    let changed = if options.len() > 2 && ui.available_width() < 480.0 {
        options.iter().fold(false, |c, (m, name)| ui.radio_value(&mut mode, *m, RichText::new(name).size(14.0)).changed() | c)
    } else {
        layout::segments(ui, &mut mode, &options)
    };
    if changed {
        g.apply(mode);
    }
    note(ui, match g.mode() {
        Mode::Original => "gameplay.mode_original_d",
        Mode::NewFeatures => "gameplay.mode_new_d",
        Mode::Custom => "gameplay.mode_custom_d",
    });
}

fn drop_dash(g: &mut GameplayConfig, ui: &mut Ui) {
    for (value, key) in [
        (DropDash::Off, "gameplay.drop_off"),
        (DropDash::OnSquare, "gameplay.drop_square"),
        (DropDash::OnCross, "gameplay.drop_cross"),
    ] {
        ui.radio_value(&mut g.drop_dash, value, RichText::new(t(key)).size(14.0));
    }
    match g.drop_dash {
        DropDash::Off => {}
        DropDash::OnSquare => note(ui, "gameplay.drop_square_how"),
        DropDash::OnCross => note(ui, "gameplay.drop_cross_how"),
    }
    if g.drop_dash != DropDash::Off {
        note(ui, BUTTONS_TEXT);
    }
}

fn music(music: SuperMusic) -> String {
    t(match music {
        SuperMusic::SpecialTheme => "gameplay.music_special",
        SuperMusic::KeepStageMusic => "gameplay.music_stage",
    })
}
