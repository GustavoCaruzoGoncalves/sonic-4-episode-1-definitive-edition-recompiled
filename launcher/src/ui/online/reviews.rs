use super::widgets::*;
use crate::i18n::{self, t, tf};
use crate::online::Online;
use crate::ui::{layout, theme};
use eframe::egui::{self, RichText, Ui};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::api::*;

#[derive(Default)]
pub struct State {
    stats: Slot<ReviewStats>,
    list: Slot<Page<Review>>,
    mine: Slot<Option<Review>>,
    /// Stars and text being edited; None until the current review is known.
    draft: Option<(i16, String)>,
    page: u64,
    sort: Option<ReviewSort>,
    stars: Option<u8>,
    with_comment: bool,
}

impl State {
    fn changed(&mut self, mine: Option<Review>) {
        self.stats.reload();
        self.list.reload();
        self.mine.set(mine);
        self.draft = None;
    }
}

fn star_text(n: usize) -> String {
    format!("{}{}", "★".repeat(n), "☆".repeat(5 - n.min(5)))
}

pub fn render(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    let stats = o.screens.reviews.stats.show_cached(ui, &client, Scope::Public, "review_stats", |c, cancel| c.review_stats(cancel));
    if let Some(s) = stats {
        card(ui, |ui| {
            match s.average {
                Some(average) => {
                    ui.horizontal_wrapped(|ui| {
                        ui.label(RichText::new(i18n::format_decimal(average, 1)).size(34.0).family(theme::bold()).color(theme::RING_GOLD));
                        ui.label(RichText::new(star_text(average.round() as usize)).size(22.0).color(theme::RING_GOLD));
                    });
                    muted(ui, &tf("online.review_count", &[("n", &s.total.to_string())]));
                }
                None => _ = ui.label(t("online.no_reviews")),
            }
            ui.spacing_mut().interact_size.y = 0.0;
            for n in (1..=5usize).rev() {
                ui.horizontal(|ui| {
                    ui.add_sized([26.0, 18.0], eframe::egui::Label::new(format!("{n} ★")));
                    let share = s.distribution[n - 1] as f32 / s.total.max(1) as f32;
                    let width = (ui.available_width() - 60.0).clamp(80.0, 360.0);
                    bar(ui, share, width, theme::RING_GOLD);
                    muted(ui, &s.distribution[n - 1].to_string());
                });
            }
        });
    }
    if o.signed_in() {
        my_review(ui, o);
    } else {
        super::require_account(ui, o);
        ui.add_space(8.0);
    }
    list(ui, o);
}

fn my_review(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    card(ui, |ui| {
        heading(ui, &t("online.my_review"));
        let Some(mine) = o.screens.reviews.mine.show(ui, &client, |c, cancel| c.my_review(cancel)) else { return };
        let (mut stars, mut comment) = o.screens.reviews.draft.take().unwrap_or_else(|| {
            mine.as_ref().as_ref().map_or((0, String::new()), |r| (r.stars, r.comment.clone().unwrap_or_default()))
        });
        ui.horizontal(|ui| {
            for n in 1..=5 {
                let icon = RichText::new(if n <= stars { "★" } else { "☆" }).size(26.0).color(theme::RING_GOLD);
                if ui.add(egui::Button::new(icon).frame(false)).clicked() {
                    stars = n;
                }
            }
        });
        text_area(ui, "online_review", &mut comment, &t("online.review_text"), 2000);
        if let Some(r) = mine.as_ref().as_ref().filter(|r| r.status != ContentStatus::Published) {
            muted(ui, &status_text(r.status));
        }
        o.screens.reviews.draft = Some((stars, comment.clone()));
        layout::actions(ui, |ui| {
            if main_button(ui, o, stars > 0, &t("online.publish")) {
                let request = PutReviewRequest { stars, comment: Some(comment.trim().to_string()).filter(|c| !c.is_empty()) };
                o.act(ui.ctx(), "review", move |c, cancel| c.put_review(cancel, &request), |o, review| {
                    o.screens.reviews.changed(Some(review));
                    o.say(t("online.saved"), false);
                });
            }
            if mine.is_some() && button(ui, o, &t("online.delete")) {
                o.act(ui.ctx(), "review", |c, cancel| c.delete_review(cancel), |o, ()| o.screens.reviews.changed(None));
            }
        });
        feedback(ui, o, "review");
    });
}

pub fn status_text(s: ContentStatus) -> String {
    t(&format!("online.status.{}", s.as_str()))
}

fn list(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    let s = &mut o.screens.reviews;
    let mut sort = s.sort.unwrap_or(ReviewSort::Relevant);
    let mut changed = false;
    ui.horizontal_wrapped(|ui| {
        changed |= pick(ui, "online_review_sort", 160.0, &mut sort, ReviewSort::ALL, |v| t(&format!("online.sort.{}", v.as_str())));
        let label = |v: Option<u8>| v.map_or_else(|| t("online.all_stars"), |n| format!("{n} ★"));
        let stars = [None, Some(5), Some(4), Some(3), Some(2), Some(1)];
        changed |= pick(ui, "online_review_stars", 130.0, &mut s.stars, &stars, label);
        changed |= ui.checkbox(&mut s.with_comment, t("online.with_text")).changed();
    });
    s.sort = Some(sort);
    if changed {
        s.page = 1;
        s.list.reload();
    }
    let (page, stars, with_comment) = (s.page.max(1), s.stars, s.with_comment);
    let Some(reviews) = s.list.show(ui, &client, move |c, cancel| c.reviews(cancel, page, sort, stars, with_comment)) else { return };
    if reviews.items.is_empty() {
        muted(ui, &t("online.empty"));
    }
    for r in &reviews.items {
        card(ui, |ui| {
            ui.horizontal_wrapped(|ui| {
                ui.label(RichText::new(star_text(r.stars as usize)).color(theme::RING_GOLD));
                author(ui, o, Some(&r.author));
                muted(ui, &date(r.updated_at));
            });
            if let Some(text) = &r.comment {
                ui.label(text);
            }
        });
    }
    if pager(ui, &mut o.screens.reviews.page, &reviews.page) {
        o.screens.reviews.list.reload();
    }
}
