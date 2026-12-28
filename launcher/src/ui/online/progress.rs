use super::widgets::*;
use super::{error_text, require_account};
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{layout, theme};
use eframe::egui::{RichText, Ui};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::contracts::save::SaveSummary;
use sonic4_online_client::sync::{Mode, Outcome};
use std::time::{Duration, Instant};

/// The local save, read again every few seconds while the page is open.
#[derive(Default)]
pub struct LocalView {
    read_at: Option<Instant>,
    save: Option<Result<Option<SaveSummary>, String>>,
}

pub fn summary(ui: &mut Ui, s: &SaveSummary) {
    ui.label(tf("online.lives", &[("n", &s.lives.to_string())]));
    ui.label(tf("online.acts", &[("n", &s.acts_recorded().to_string()), ("total", &s.acts.len().to_string())]));
    ui.label(tf("online.emeralds", &[("n", &s.emerald_count().to_string())]));
    ui.label(tf("online.total_score", &[("n", &s.total_score().to_string())]));
}

fn origin(ui: &mut Ui, v: &SaveVersion) {
    let device = v.device_name.clone().unwrap_or_else(|| t("online.unlinked_device"));
    muted(ui, &format!("#{} · {} · {device}", v.revision, date(v.created_at)));
}

pub fn render(ui: &mut Ui, o: &mut Online) {
    if !require_account(ui, o) {
        return;
    }
    status_card(ui, o);
    if let Some(Outcome::Conflict { local, online }) = o.outcome.clone() {
        conflict_card(ui, o, &local, &online);
    }
    let client = o.client.clone();
    card(ui, |ui| {
        heading(ui, &t("online.stats"));
        if let Some(s) = o.screens.stats.show(ui, &client, |c, cancel| c.stats(cancel)) {
            ui.label(tf("online.lives", &[("n", &s.lives.to_string())]));
            ui.label(tf("online.enemies", &[("n", &s.enemies_defeated.to_string())]));
            ui.label(tf("online.acts", &[("n", &s.acts_recorded.to_string()), ("total", &s.act_count.to_string())]));
            ui.label(tf("online.emeralds", &[("n", &s.emeralds.to_string())]));
            ui.label(tf("online.total_score", &[("n", &s.total_score.to_string())]));
        }
    });
    history_card(ui, o);
}

/// What the save on this device holds. None without a game.
pub fn local(o: &mut Online) -> Option<Result<Option<SaveSummary>, String>> {
    let view = &mut o.screens.local_save;
    if view.read_at.is_none_or(|at| at.elapsed() > Duration::from_secs(4)) {
        view.save = o.game.as_ref().map(|g| g.save().summary().map_err(|e| error_text(&e)));
        view.read_at = Some(Instant::now());
    }
    view.save.clone()
}

fn status_card(ui: &mut Ui, o: &mut Online) {
    let local = local(o);
    card(ui, |ui| {
        heading(ui, &t("online.this_device"));
        match &local {
            None => ui.label(t("online.sync.no_game")),
            Some(Ok(None)) => ui.label(t("online.sync.no_save")),
            Some(Ok(Some(s))) => {
                summary(ui, s);
                ui.label("")
            }
            Some(Err(e)) => ui.label(RichText::new(e).color(theme::ERR_CRIMSON)),
        };
        let state = match (&o.outcome, &o.sync_error) {
            (_, Some(e)) => Some((error_text(e), theme::WARN_AMBER)),
            (Some(Outcome::InSync(_) | Outcome::Uploaded(_) | Outcome::Downloaded(_)), _) => Some((t("online.sync.done"), theme::EMERALD_OK)),
            (Some(Outcome::ClearedOnline), _) => Some((t("online.sync.cleared"), theme::WARN_AMBER)),
            (Some(Outcome::Conflict { .. }), _) => Some((t("online.sync.conflict"), theme::WARN_AMBER)),
            _ => None,
        };
        if let Some((text, color)) = state {
            ui.label(RichText::new(text).color(color));
        }
        if let Some(at) = o.last_sync {
            muted(ui, &tf("online.sync.last", &[("date", &date(at.to_utc()))]));
        }
        if o.is_playing() {
            muted(ui, &t("online.sync.playing"));
        }
        layout::actions(ui, |ui| {
            let ready = o.game.is_some() && !o.syncing() && !o.is_playing();
            if main_button(ui, o, ready, &t("online.sync.now")) {
                o.synchronize(ui.ctx(), Mode::Manual);
            }
            if o.syncing() {
                ui.spinner();
            }
        });
        if layout::toggle(ui, &mut o.settings.auto_sync, &t("online.sync.auto"), Some(&t("online.sync.auto_hint"))) {
            o.save_settings();
        }
    });
}

fn conflict_card(ui: &mut Ui, o: &mut Online, local: &SaveSummary, online: &SaveVersion) {
    theme::accent_card(ui, theme::RING_GOLD, |ui| {
        ui.set_width(ui.available_width());
        heading(ui, &t("online.sync.conflict"));
        ui.label(t("online.sync.conflict_hint"));
        let mut choice = None;
        let free = !o.syncing() && !o.is_playing();
        layout::columns(ui, 2, |i, ui| {
            let (title, action) = if i == 0 {
                (t("online.this_device"), t("online.sync.keep_local"))
            } else {
                (t("online.sync.account"), t("online.sync.keep_online"))
            };
            ui.label(RichText::new(title).family(theme::bold()));
            if i == 0 {
                summary(ui, local);
            } else {
                summary(ui, &online.summary);
                origin(ui, online);
            }
            if main_button(ui, o, free, &action) {
                let seen = online.revision;
                choice = Some(if i == 0 { Mode::KeepLocal { seen } } else { Mode::KeepOnline { seen } });
            }
        });
        if let Some(mode) = choice {
            o.synchronize(ui.ctx(), mode);
        }
    });
    ui.add_space(8.0);
}

fn history_card(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    card(ui, |ui| {
        heading(ui, &t("online.history"));
        muted(ui, &t("online.history_hint"));
        let versions = o.screens.versions.show(ui, &client, |c, cancel| c.save_versions(cancel, 1));
        let Some(versions) = versions else { return };
        if versions.items.is_empty() {
            muted(ui, &t("online.empty"));
            return;
        }
        let head = versions.items[0].revision;
        for v in &versions.items {
            ui.separator();
            origin(ui, v);
            muted(ui, &format!(
                "{} · {} · {}",
                tf("online.lives", &[("n", &v.summary.lives.to_string())]),
                tf("online.emeralds", &[("n", &v.summary.emerald_count().to_string())]),
                tf("online.total_score", &[("n", &v.summary.total_score().to_string())]),
            ));
            let revision = v.revision;
            if revision == head {
                theme::status_badge(ui, t("online.current"), theme::EMERALD_OK);
            } else if button(ui, o, &t("online.restore")) {
                let ctx = ui.ctx().clone();
                o.act(
                    ui.ctx(),
                    "history",
                    move |c, cancel| c.restore_save(cancel, revision, head),
                    // The restored revision is the newest now; bring it to this device.
                    move |o, _| {
                        o.screens.progress_changed();
                        o.synchronize(&ctx, Mode::Manual);
                    },
                );
            }
        }
        feedback(ui, o, "history");
        ui.separator();
        if confirmed(ui, o, "delete_saves", &t("online.delete_saves"), &t("online.delete_saves_hint")) {
            o.act(ui.ctx(), "history", |c, cancel| c.delete_saves(cancel), |o, ()| {
                o.outcome = None;
                o.screens.progress_changed();
            });
        }
    });
}
