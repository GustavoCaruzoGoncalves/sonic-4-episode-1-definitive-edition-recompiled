use super::widgets::*;
use super::{error_text, require_account};
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{layout, theme};
use eframe::egui::{RichText, Ui};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::contracts::save::SaveSummary;
use sonic4_online_client::sync::{Mode, Outcome};
use std::time::{Duration, Instant};

/// The local save, read again every few seconds while the page is open.
#[derive(Default)]
pub struct LocalView {
    read_at: Option<Instant>,
    save: Option<Result<Option<SaveSummary>, String>>,
    slots: Vec<(u8, Option<SaveSummary>)>,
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
    if let Some(Outcome::Conflict { local, online } | Outcome::StartedAnew { local, online }) = o.outcome.clone() {
        conflict_card(ui, o, &local, &online);
    }
    slots_card(ui, o);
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
        view.slots = o.game.iter().flat_map(|g| (0..SAVE_SLOTS).map(|s| (s, g.slots.save(s).summary().ok().flatten()))).collect();
        view.read_at = Some(Instant::now());
    }
    view.save.clone()
}

/// What each of the player's games holds on this device.
fn local_slots(o: &mut Online) -> Vec<(u8, Option<SaveSummary>)> {
    local(o);
    o.screens.local_save.slots.clone()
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
            (Some(Outcome::Conflict { .. } | Outcome::StartedAnew { .. }), _) => Some((t("online.sync.conflict"), theme::WARN_AMBER)),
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
            let ready = o.game.as_ref().is_some_and(|g| g.has_account()) && !o.syncing() && !o.is_playing();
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
        if free_slot(o).is_some() {
            ui.separator();
            muted(ui, &t("saves.both_hint"));
            if main_button(ui, o, free, &t("saves.both")) {
                choice = Some(Mode::KeepBoth);
            }
        }
        if let Some(mode) = choice {
            o.synchronize(ui.ctx(), mode);
        }
    });
    ui.add_space(8.0);
}

fn online_slots(ui: &Ui, o: &mut Online) {
    let client = o.client.clone();
    o.screens.online_slots.quiet_cached(ui.ctx(), &client, Scope::Private, "save_slots", |c, cancel| c.save_slots(cancel));
}

/// Where another game can go. None until it is known which places the account uses, or a new
/// game could land on one that is only online.
fn free_slot(o: &Online) -> Option<u8> {
    let online = o.screens.online_slots.value()?;
    let online = online.as_ref().as_ref()?;
    let used: Vec<u8> = online.slots.iter().map(|s| s.slot).collect();
    o.game.as_ref()?.slots.free(&used)
}

/// The player's games: each with its own progress, all of the same account.
fn slots_card(ui: &mut Ui, o: &mut Online) {
    online_slots(ui, o);
    let Some(slots) = o.game.as_ref().map(|g| g.slots.clone()) else { return };
    let online = o.screens.online_slots.value();
    let online = online.as_ref().and_then(|s| s.as_ref().as_ref()).map(|s| s.slots.as_slice()).unwrap_or_default();
    let active = slots.active();
    let ready = !o.syncing() && !o.is_playing();
    let mut play = None;
    card(ui, |ui| {
        heading(ui, &t("saves.title"));
        muted(ui, &t("saves.hint"));
        for (slot, here) in local_slots(o) {
            let there = online.iter().find(|s| s.slot == slot).map(|s| &s.head.summary);
            if here.is_none() && there.is_none() && slot != active {
                continue;
            }
            ui.separator();
            ui.horizontal_wrapped(|ui| {
                ui.label(RichText::new(tf("saves.game", &[("n", &(slot + 1).to_string())])).family(theme::bold()));
                if slot == active {
                    theme::status_badge(ui, t("online.current"), theme::EMERALD_OK);
                }
            });
            muted(ui, &here.as_ref().or(there).map_or_else(|| t("saves.empty"), short));
            if slot != active {
                ui.add_enabled_ui(ready, |ui| {
                    if button(ui, o, &t("saves.play")) {
                        play = Some(slot);
                    }
                });
            }
        }
        // A new one that is still empty is new enough.
        if let Some(free) = free_slot(o).filter(|f| *f != active) {
            ui.separator();
            ui.add_enabled_ui(ready, |ui| {
                if button(ui, o, &t("saves.new")) {
                    play = Some(free);
                }
            });
        }
    });
    if let Some(slot) = play {
        o.play_slot(slot);
    }
}

fn short(s: &SaveSummary) -> String {
    format!(
        "{} · {} · {}",
        tf("online.acts", &[("n", &s.acts_recorded().to_string()), ("total", &s.acts.len().to_string())]),
        tf("online.emeralds", &[("n", &s.emerald_count().to_string())]),
        tf("online.total_score", &[("n", &s.total_score().to_string())]),
    )
}

fn history_card(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    let slot = o.game.as_ref().map_or(0, |g| g.slots.active());
    card(ui, |ui| {
        heading(ui, &t("online.history"));
        muted(ui, &t("online.history_hint"));
        let versions = o.screens.versions.show(ui, &client, move |c, cancel| c.save_versions(cancel, slot, 1));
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
                    move |c, cancel| c.restore_save(cancel, slot, revision, head),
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
