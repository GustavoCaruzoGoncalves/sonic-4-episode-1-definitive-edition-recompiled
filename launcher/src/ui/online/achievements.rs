use super::widgets::*;
use super::{require_account, Section};
use crate::i18n::{self, t, tf};
use crate::online::{GameFiles, Online};
use crate::trophies;
use crate::ui::{icons, theme};
use eframe::egui::{RichText, Ui};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::api::UnlockEvidence;
use std::collections::BTreeMap;

/// Names and texts, read from the player's own copy of the game: the server only has IDs.
#[derive(Default)]
pub struct Names {
    language: String,
    texts: BTreeMap<u32, (String, String)>,
}

impl Names {
    fn load(&mut self, game: Option<&GameFiles>) {
        let language = i18n::current_language();
        if self.language == language {
            return;
        }
        let pack = game.and_then(|g| trophies::load_pack(&trophies::trophy_trp_path(&g.prepared), &language).ok());
        if game.is_some() {
            self.language = language;
        }
        self.texts = pack.map(|p| p.trophies.into_iter().map(|t| (t.id, (t.name, t.detail))).collect()).unwrap_or_default();
    }
    pub fn name(&mut self, game: Option<&GameFiles>, id: u32) -> String {
        self.load(game);
        self.texts.get(&id).map(|(n, _)| n.clone()).unwrap_or_else(|| tf("online.achievement_n", &[("n", &(id + 1).to_string())]))
    }
    fn detail(&self, id: u32) -> Option<&str> {
        self.texts.get(&id).map(|(_, d)| d.as_str())
    }
}

pub fn evidence(e: UnlockEvidence, server_verified: bool) -> String {
    if server_verified {
        return t("online.evidence.server");
    }
    t(match e {
        UnlockEvidence::ClientReported => "online.evidence.client",
        UnlockEvidence::SaveCorroborated => "online.evidence.save",
    })
}

pub fn render(ui: &mut Ui, o: &mut Online) {
    if !require_account(ui, o) {
        return;
    }
    let client = o.client.clone();
    let list = o.screens.achievements.show_cached(ui, &client, Scope::Private, "achievements", |c, cancel| c.achievements(cancel));
    let Some(list) = list else { return };
    card(ui, |ui| {
        heading(ui, &tf("online.unlocked_of", &[("n", &list.unlocked.to_string()), ("total", &list.total.to_string())]));
        let width = ui.available_width().min(520.0);
        bar(ui, list.unlocked as f32 / list.total.max(1) as f32, width, theme::RING_GOLD);
        muted(ui, &t("online.evidence_note"));
        if crate::ui::layout::button(ui, t("online.open_progress")).clicked() {
            o.screens.open(Section::Progress);
        }
    });
    let mut sorted: Vec<_> = list.achievements.iter().collect();
    sorted.sort_by_key(|a| (!a.unlocked, a.id));
    for a in sorted {
        card(ui, |ui| {
            let name = o.screens.names.name(o.game.as_ref(), a.id);
            let color = if a.unlocked { theme::RING_GOLD } else { theme::TEXT_MUTED };
            ui.horizontal_wrapped(|ui| {
                icons::show(ui, if a.unlocked { icons::TROPHY } else { icons::LOCK }, 18.0, color);
                ui.label(RichText::new(name).family(theme::bold()));
                theme::status_badge(ui, t(&format!("achievements.grade.{}", a.grade)), color);
            });
            if let Some(detail) = o.screens.names.detail(a.id) {
                muted(ui, detail);
            }
            if let (Some(at), Some(e)) = (a.unlocked_at, a.evidence) {
                muted(ui, &format!("{} · {}", date(at), evidence(e, a.server_verified)));
            } else if let (Some(n), Some(target)) = (a.progress, a.target) {
                muted(ui, &format!("{n} / {target}"));
                bar(ui, n as f32 / target.max(1) as f32, 240.0, theme::ELECTRIC_BLUE);
            }
        });
    }
}
