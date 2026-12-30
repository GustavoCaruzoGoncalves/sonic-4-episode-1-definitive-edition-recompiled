//! Boards of every stage, the player's own results and what still waits to be sent.

use super::widgets::*;
use super::Section;
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{icons, layout, theme};
use chrono::{DateTime, Local};
use eframe::egui::{self, Align, Layout, RichText, Ui};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::contracts::rankings::{self as rules, Board};

const ROWS: u64 = 10;
const ZONES: [&str; 5] = ["Splash Hill", "Casino Street", "Lost Labyrinth", "Mad Gear", "E.G.G. Station"];

#[derive(Clone, Copy, PartialEq, Eq)]
enum View {
    Everyone,
    Friends,
    Mine,
}

pub struct State {
    view: View,
    /// None: the total.
    stage: Option<u8>,
    metric: Metric,
    form: RecordForm,
    page: u64,
    history_page: u64,
    board: Slot<(Ranking, DateTime<Local>)>,
    pub records: Slot<PlayerRankings>,
    history: Slot<Page<ResultRecord>>,
}

impl Default for State {
    fn default() -> Self {
        Self {
            view: View::Everyone,
            stage: None,
            metric: Metric::Score,
            form: RecordForm::Any,
            page: 1,
            history_page: 1,
            board: Slot::default(),
            records: Slot::default(),
            history: Slot::default(),
        }
    }
}

impl State {
    /// New results were registered: whatever is on screen is old.
    pub fn changed(&mut self) {
        self.board.reload();
        self.records.reload();
        self.history.reload();
    }
}

/// The game writes zone names the same way in every language.
pub fn stage_name(stage: Option<u8>) -> String {
    match stage {
        None => t("rank.total"),
        Some(16) => ZONES[4].to_string(),
        Some(s) if s < 16 => {
            let act = s % 4 + 1;
            let act = if act == 4 { t("rank.boss") } else { tf("rank.act", &[("n", &act.to_string())]) };
            format!("{} · {act}", ZONES[usize::from(s / 4)])
        }
        Some(s) => tf("rank.special", &[("n", &(s - rules::ACTS + 1).to_string())]),
    }
}

fn metric_name(metric: Metric, stage: Option<u8>) -> String {
    t(match metric {
        Metric::Score => "rank.score",
        Metric::Time if stage.is_some_and(|s| s >= rules::ACTS) => "rank.time_left",
        Metric::Time => "rank.time",
    })
}

fn form_name(form: RecordForm) -> String {
    match form {
        RecordForm::Any => t("rank.any"),
        RecordForm::Sonic => "Sonic".into(),
        RecordForm::Super => "Super Sonic".into(),
    }
}

pub fn value(metric: Metric, value: u64) -> String {
    match metric {
        Metric::Time => rules::format_time(value),
        Metric::Score => value.to_string(),
    }
}

fn place(rank: u64, players: u64) -> String {
    tf("rank.place", &[("n", &rank.to_string()), ("total", &players.to_string())])
}

pub fn render(ui: &mut Ui, o: &mut Online) {
    if o.signed_in() {
        let current = Some(o.screens.rankings.view);
        let views = [(View::Everyone, t("online.tab.rankings"), 0), (View::Friends, t("friends.title"), 0), (View::Mine, t("rank.mine"), o.waiting.len() as u64)];
        ui.push_id("rank_views", |ui| {
            if let Some(view) = layout::tabs(ui, current, &views) {
                let state = &mut o.screens.rankings;
                (state.view, state.page, state.board) = (view, 1, Slot::default());
            }
        });
    }
    if o.signed_in() && o.screens.rankings.view == View::Mine {
        pending(ui, o);
        records(ui, o);
        history(ui, o);
    } else {
        board(ui, o);
    }
}

fn board(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    let friends = o.signed_in() && o.screens.rankings.view == View::Friends;
    let state = &mut o.screens.rankings;
    let mut changed = false;
    let stages: Vec<Option<u8>> = std::iter::once(None).chain((0..rules::STAGES).map(Some)).collect();
    ui.horizontal_wrapped(|ui| {
        changed |= pick(ui, "rank_stage", 230.0, &mut state.stage, &stages, stage_name);
        if let Some(stage) = state.stage {
            changed |= pick(ui, "rank_metric", 130.0, &mut state.metric, &[Metric::Score, Metric::Time], |m| metric_name(m, Some(stage)));
            if stage < rules::ACTS {
                changed |= pick(ui, "rank_form", 140.0, &mut state.form, RecordForm::ALL, form_name);
            }
        }
        if layout::button(ui, t("rank.refresh")).clicked() {
            state.board.reload();
        }
    });
    if changed {
        (state.page, state.board) = (1, Slot::default());
        match state.stage {
            None => (state.metric, state.form) = (Metric::Score, RecordForm::Any),
            Some(s) if s >= rules::ACTS => state.form = RecordForm::Any,
            _ => {}
        }
    }
    ui.add_space(6.0);
    let Some(id) = (Board { stage: state.stage, metric: state.metric, form: state.form }).id() else { return };
    let start = (state.page.max(1) - 1) * ROWS + 1;
    let shown = state.board.show(ui, &client, move |c, cancel| {
        let ranking = if friends { c.friends_ranking(cancel, id)? } else { c.ranking(cancel, id, start, ROWS)? };
        Ok((ranking, Local::now()))
    });
    let Some(shown) = shown else { return };
    let (ranking, at) = (&shown.0, shown.1);
    card(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            icons::show(ui, icons::TROPHY, 20.0, theme::RING_GOLD);
            heading(ui, &format!("{} · {}", stage_name(ranking.board.stage), metric_name(ranking.board.metric, ranking.board.stage)));
        });
        muted(ui, &format!(
            "{} · {}",
            tf("rank.players", &[("n", &ranking.board.players.to_string())]),
            tf("rank.updated", &[("time", &at.format("%H:%M:%S").to_string())]),
        ));
        ui.add_space(4.0);
        if ranking.entries.is_empty() {
            muted(ui, &t("rank.empty"));
        }
        for entry in &ranking.entries {
            row(ui, o, ranking.board.metric, entry);
        }
        match &ranking.mine {
            Some(mine) if !ranking.entries.iter().any(|e| e.mine) => {
                ui.separator();
                row(ui, o, ranking.board.metric, mine);
            }
            None if o.signed_in() => {
                ui.separator();
                muted(ui, &t("rank.not_here"));
            }
            _ => {}
        }
        let info = PageInfo { page: start.div_ceil(ROWS), per_page: ROWS, total: ranking.board.players };
        // Friends come all at once.
        if !friends && pager(ui, &mut o.screens.rankings.page, &info) {
            o.screens.rankings.board.reload();
        }
    });
    if !o.signed_in() {
        card(ui, |ui| {
            ui.label(t("rank.join"));
            if main_button(ui, o, true, &t("online.sign_in")) {
                o.screens.open(Section::Overview);
            }
        });
    }
    muted(ui, &t("rank.note"));
}

fn row(ui: &mut Ui, o: &mut Online, metric: Metric, e: &RankingEntry) {
    let fill = if e.mine { theme::RING_GOLD.gamma_multiply(0.16) } else { egui::Color32::TRANSPARENT };
    egui::Frame::NONE.fill(fill).corner_radius(6).inner_margin(egui::Margin::symmetric(8, 4)).show(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.horizontal(|ui| {
            let color = if e.rank <= 3 { theme::RING_GOLD } else { theme::TEXT_SECONDARY };
            let (rect, _) = ui.allocate_exact_size(egui::vec2(44.0, 24.0), egui::Sense::hover());
            let font = egui::FontId::new(16.0, theme::bold());
            ui.painter().text(rect.left_center(), egui::Align2::LEFT_CENTER, e.rank, font, color);
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.label(RichText::new(value(metric, e.value)).size(16.0).family(theme::bold()));
                if e.super_sonic {
                    theme::status_badge(ui, "Super".to_string(), theme::RING_GOLD);
                }
                if !layout::is_compact(ui) {
                    muted(ui, &date(e.achieved_at));
                }
                ui.with_layout(Layout::left_to_right(Align::Center), |ui| {
                    let who = Author { username: e.username.clone(), display_name: e.display_name.clone() };
                    author(ui, o, Some(&who));
                    if e.mine {
                        theme::status_badge(ui, t("rank.you"), theme::EMERALD_OK);
                    }
                });
            });
        });
    });
}

fn pending(ui: &mut Ui, o: &mut Online) {
    card(ui, |ui| {
        if !o.waiting.is_empty() {
            ui.horizontal_wrapped(|ui| {
                icons::show(ui, icons::CLOUD_OFF, 18.0, theme::WARN_AMBER);
                ui.label(RichText::new(tf("rank.pending", &[("n", &o.waiting.len().to_string())])).color(theme::WARN_AMBER));
            });
            for r in o.waiting.iter().take(5) {
                muted(ui, &format!("{} · {}", stage_name(Some(r.stage)), value(r.metric, r.value.into())));
            }
            if let Some(e) = &o.results_error {
                ui.label(RichText::new(super::error_text(e)).color(theme::ERR_CRIMSON).size(13.0));
            }
            if o.sending() {
                ui.spinner();
            } else if button(ui, o, &t("rank.send_now")) {
                o.send_results(ui.ctx());
            }
            ui.separator();
        }
        if layout::toggle(ui, &mut o.settings.send_results, &t("rank.auto"), Some(&t("rank.auto_hint"))) {
            o.save_settings();
        }
    });
}

/// One line per stage: best score and best time with their places.
pub fn list(ui: &mut Ui, r: &PlayerRankings) {
    if let Some(total) = &r.total {
        ui.horizontal_wrapped(|ui| {
            icons::show(ui, icons::TROPHY, 20.0, theme::RING_GOLD);
            ui.label(RichText::new(format!("{} · {}", t("rank.total"), total.value)).size(16.0).family(theme::bold()));
            muted(ui, &place(total.rank, total.board.players));
        });
    }
    for stage in 0..rules::STAGES {
        let of = |metric: Metric| {
            r.records.iter().find(move |p| p.board.stage == Some(stage) && p.board.metric == metric && p.board.form == RecordForm::Any)
        };
        let found: Vec<_> = [Metric::Score, Metric::Time].into_iter().filter_map(of).collect();
        if found.is_empty() {
            continue;
        }
        ui.separator();
        ui.label(RichText::new(stage_name(Some(stage))).family(theme::bold()));
        for p in found {
            muted(ui, &format!("{}: {} · {}", metric_name(p.board.metric, Some(stage)), value(p.board.metric, p.value), place(p.rank, p.board.players)));
        }
    }
}

fn records(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    let shown = o.screens.rankings.records.show_cached(ui, &client, sonic4_online_client::cache::Scope::Private, "rankings", |c, cancel| c.my_rankings(cancel));
    let Some(shown) = shown else { return };
    card(ui, |ui| {
        if shown.records.is_empty() {
            muted(ui, &t("rank.mine_empty"));
        }
        list(ui, &shown);
    });
}

fn history(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    let page = o.screens.rankings.history_page.max(1);
    let shown = o.screens.rankings.history.show(ui, &client, move |c, cancel| c.result_history(cancel, page));
    let Some(shown) = shown else { return };
    if shown.page.total == 0 {
        return;
    }
    card(ui, |ui| {
        heading(ui, &t("rank.history"));
        for r in &shown.items {
            ui.separator();
            ui.horizontal_wrapped(|ui| {
                ui.label(RichText::new(stage_name(Some(r.stage))).family(theme::bold()));
                ui.label(value(r.metric, r.value.into()));
                if r.world_record {
                    theme::status_badge(ui, t("rank.record"), theme::RING_GOLD);
                } else if r.personal_best {
                    theme::status_badge(ui, t("rank.best"), theme::EMERALD_OK);
                }
            });
            muted(ui, &format!("{} · {}", date(r.achieved_at), t(&format!("rank.status.{}", r.status.as_str()))));
        }
        if pager(ui, &mut o.screens.rankings.history_page, &shown.page) {
            o.screens.rankings.history.reload();
        }
        ui.separator();
        feedback(ui, o, "rankings");
        if confirmed(ui, o, "delete_results", &t("rank.delete"), &t("rank.delete_hint")) {
            o.act(ui.ctx(), "rankings", |c, cancel| c.delete_results(cancel), |o, ()| o.screens.rankings.changed());
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_stage_has_its_own_name() {
        let names: std::collections::HashSet<_> = std::iter::once(None).chain((0..rules::STAGES).map(Some)).map(stage_name).collect();
        assert_eq!(names.len(), 25);
    }
}
