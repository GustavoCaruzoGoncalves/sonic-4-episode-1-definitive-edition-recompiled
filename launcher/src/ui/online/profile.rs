use super::widgets::*;
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{icons, theme};
use eframe::egui::{RichText, Ui};
use sonic4_online_client::Error;

pub fn render(ui: &mut Ui, o: &mut Online) {
    let Some(name) = o.screens.viewing.clone() else { return };
    if crate::ui::layout::button(ui, t("online.back")).clicked() {
        o.screens.viewing = None;
        return;
    }
    let client = o.client.clone();
    let player = name.clone();
    let profile = o.screens.profile.show(ui, &client, move |c, cancel| match c.profile(cancel, &name) {
        Err(Error::Refused { status: 404, .. }) => Err(Error::Local(t("online.no_profile"))),
        other => other,
    });
    let Some(p) = profile else { return };
    card(ui, |ui| {
        ui.label(RichText::new(&p.display_name).size(22.0).family(theme::bold()));
        muted(ui, &format!("@{}", p.username));
        if p.is_private {
            ui.label(t("online.profile_is_private"));
            return;
        }
        if let Some(at) = p.member_since {
            muted(ui, &tf("online.member_since", &[("date", &date(at))]));
        }
        if let Some(bio) = p.bio.as_ref().filter(|b| !b.is_empty()) {
            ui.label(bio);
        }
    });
    super::friends::relation(ui, o, &p.username);
    if let Some(g) = &p.progress {
        card(ui, |ui| {
            heading(ui, &t("online.tab.progress"));
            ui.label(tf("online.acts", &[("n", &g.acts_recorded.to_string()), ("total", &g.act_count.to_string())]));
            ui.label(tf("online.emeralds", &[("n", &g.emeralds.to_string())]));
            ui.label(tf("online.total_score", &[("n", &g.total_score.to_string())]));
        });
    }
    if !p.is_private {
        let ranks = o.screens.profile_rankings.show(ui, &client, move |c, cancel| c.player_rankings(cancel, &player));
        if let Some(Some(ranks)) = ranks.as_deref() {
            if !ranks.records.is_empty() {
                card(ui, |ui| {
                    heading(ui, &t("online.tab.rankings"));
                    super::rankings::list(ui, ranks);
                });
            }
        }
    }
    if let Some(list) = &p.achievements {
        card(ui, |ui| {
            heading(ui, &t("online.tab.achievements"));
            if list.is_empty() {
                muted(ui, &t("online.empty"));
            }
            for a in list {
                let name = o.screens.names.name(o.game.as_ref(), a.id);
                ui.horizontal(|ui| {
                    icons::show(ui, icons::TROPHY, 18.0, theme::RING_GOLD);
                    ui.add(eframe::egui::Label::new(name).wrap());
                });
                muted(ui, &format!("{} · {}", date(a.unlocked_at), super::achievements::evidence(a.evidence, a.server_verified)));
            }
        });
    }
}
