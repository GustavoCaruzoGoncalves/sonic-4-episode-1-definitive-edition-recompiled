use super::widgets::*;
use super::{require_account, reviews::status_text};
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{icons, layout, theme};
use eframe::egui::{self, RichText, Ui};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::api::*;
use std::collections::HashMap;

type Id = sonic4_online_client::uuid::Uuid;

enum Compose {
    Reply(Id),
    Edit(Id),
    Flag(Id),
}

#[derive(Default)]
pub struct State {
    list: Slot<Page<Comment>>,
    page: u64,
    sort: Option<CommentSort>,
    new_text: String,
    compose: Option<Compose>,
    compose_text: String,
    reason: Option<FlagReason>,
    threads: HashMap<Id, (Slot<Page<Comment>>, u64)>,
}

impl State {
    fn changed(&mut self) {
        self.list.reload();
        self.threads.values_mut().for_each(|(slot, _)| slot.reload());
        self.compose = None;
        self.compose_text.clear();
    }
}

fn posted(o: &mut Online, c: Comment) {
    o.screens.comments.changed();
    if c.status == ContentStatus::InReview {
        o.say(t("online.sent_to_review"), false);
    }
}

pub fn render(ui: &mut Ui, o: &mut Online) {
    if require_account(ui, o) {
        card(ui, |ui| {
            text_area(ui, "online_comment", &mut o.screens.comments.new_text, &t("online.comment_hint"), 2000);
            let ready = !o.screens.comments.new_text.trim().is_empty();
            if main_button(ui, o, ready, &t("online.publish")) {
                let body = o.screens.comments.new_text.trim().to_string();
                o.act(ui.ctx(), "comment", move |c, cancel| c.post_comment(cancel, &body, None), |o, c| {
                    o.screens.comments.new_text.clear();
                    posted(o, c);
                });
            }
            feedback(ui, o, "comment");
        });
    }
    let client = o.client.clone();
    let s = &mut o.screens.comments;
    let mut sort = s.sort.unwrap_or(CommentSort::Newest);
    if pick(ui, "online_comment_sort", 160.0, &mut sort, CommentSort::ALL, |v| t(&format!("online.sort.{}", v.as_str()))) {
        s.page = 1;
        s.list.reload();
    }
    s.sort = Some(sort);
    let page = s.page.max(1);
    let list = if page == 1 && sort == CommentSort::Newest {
        s.list.show_cached(ui, &client, Scope::Public, "comments", move |c, cancel| c.comments(cancel, page, sort))
    } else {
        s.list.show(ui, &client, move |c, cancel| c.comments(cancel, page, sort))
    };
    let Some(list) = list else { return };
    if list.items.is_empty() {
        muted(ui, &t("online.no_comments"));
    }
    for c in &list.items {
        card(ui, |ui| {
            comment(ui, o, c);
            thread(ui, o, c);
        });
    }
    if pager(ui, &mut o.screens.comments.page, &list.page) {
        o.screens.comments.list.reload();
    }
}

fn thread(ui: &mut Ui, o: &mut Online, c: &Comment) {
    if c.replies == 0 {
        o.screens.comments.threads.remove(&c.id);
        return;
    }
    let open = o.screens.comments.threads.contains_key(&c.id);
    let label = tf(if open { "online.hide_replies" } else { "online.show_replies" }, &[("n", &c.replies.to_string())]);
    if ui.add(egui::Button::new(RichText::new(label).size(12.5)).frame(false)).clicked() {
        if open {
            o.screens.comments.threads.remove(&c.id);
        } else {
            o.screens.comments.threads.insert(c.id, Default::default());
        }
    }
    let client = o.client.clone();
    let id = c.id;
    if !o.screens.comments.threads.contains_key(&id) {
        return;
    }
    ui.indent(id, |ui| {
        let Some((slot, page)) = o.screens.comments.threads.get_mut(&id) else { return };
        let number = (*page).max(1);
        let Some(replies) = slot.show(ui, &client, move |c, cancel| c.replies(cancel, id, number)) else { return };
        for reply in &replies.items {
            ui.separator();
            comment(ui, o, reply);
        }
        if let Some((slot, page)) = o.screens.comments.threads.get_mut(&id) {
            if pager(ui, page, &replies.page) {
                slot.reload();
            }
        }
    });
}

fn comment(ui: &mut Ui, o: &mut Online, c: &Comment) {
    let id = c.id;
    ui.horizontal_wrapped(|ui| {
        author(ui, o, c.author.as_ref());
        muted(ui, &date(c.created_at));
        if c.edited_at.is_some() {
            muted(ui, &t("online.edited"));
        }
        if c.status != ContentStatus::Published {
            theme::status_badge(ui, status_text(c.status), theme::WARN_AMBER);
        }
    });
    match &c.body {
        Some(body) => _ = ui.label(body),
        None => muted(ui, &t("online.comment_gone")),
    }
    let published = c.status == ContentStatus::Published;
    if !published && !c.mine {
        return;
    }
    let account = o.signed_in();
    layout::actions(ui, |ui| {
        for (kind, icon, count) in [(ReactionKind::Like, icons::THUMBS_UP, c.likes), (ReactionKind::Dislike, icons::THUMBS_DOWN, c.dislikes)] {
            let mine = c.my_reaction == Some(kind);
            let fill = if mine { theme::SONIC_BLUE } else { theme::BG_CARD_ALT };
            let on = account && !c.mine && published && !o.busy();
            // The gap in front of the number is where the icon goes.
            let button = ui.add_enabled(on, egui::Button::new(format!("       {count}")).fill(fill));
            let at = egui::pos2(button.rect.left() + 22.0, button.rect.center().y);
            let color = if on || mine { theme::TEXT_PRIMARY } else { theme::TEXT_MUTED };
            icons::paint(ui.painter(), egui::Rect::from_center_size(at, egui::Vec2::splat(16.0)), icon, color);
            if button.clicked() {
                let ctx = ui.ctx();
                o.act(
                    ctx,
                    "comments",
                    move |c, cancel| if mine { c.unreact(cancel, id) } else { c.react(cancel, id, kind) },
                    |o, _| o.screens.comments.changed(),
                );
            }
        }
        if !account {
            return;
        }
        let s = &mut o.screens.comments;
        if published && c.parent_id.is_none() && layout::button(ui, t("online.reply")).clicked() {
            (s.compose, s.compose_text) = (Some(Compose::Reply(id)), String::new());
        }
        if c.mine {
            if c.body.is_some() && layout::button(ui, t("online.edit")).clicked() {
                (s.compose, s.compose_text) = (Some(Compose::Edit(id)), c.body.clone().unwrap_or_default());
            }
            if c.body.is_some() && button(ui, o, &t("online.delete")) {
                o.act(ui.ctx(), "comments", move |c, cancel| c.delete_comment(cancel, id), |o, ()| o.screens.comments.changed());
            }
        } else if layout::button(ui, t("online.flag")).clicked() {
            (s.compose, s.compose_text) = (Some(Compose::Flag(id)), String::new());
        }
    });
    composer(ui, o, id);
}

fn composer(ui: &mut Ui, o: &mut Online, id: Id) {
    let s = &mut o.screens.comments;
    let (hint, limit, flag) = match &s.compose {
        Some(Compose::Reply(i)) if *i == id => ("online.reply", 2000, false),
        Some(Compose::Edit(i)) if *i == id => ("online.edit", 2000, false),
        Some(Compose::Flag(i)) if *i == id => ("online.flag_details", 500, true),
        _ => return,
    };
    let edit = matches!(s.compose, Some(Compose::Edit(_)));
    let mut reason = s.reason.unwrap_or(FlagReason::Spam);
    if flag {
        pick(ui, "online_flag_reason", 200.0, &mut reason, FlagReason::ALL, |v| t(&format!("online.reason.{}", v.as_str())));
        s.reason = Some(reason);
    }
    text_area(ui, "online_compose", &mut s.compose_text, &t(hint), limit);
    let body = s.compose_text.trim().to_string();
    layout::actions(ui, |ui| {
        if main_button(ui, o, flag || !body.is_empty(), &t(if flag { "online.flag" } else { "online.publish" })) {
            if flag {
                let details = Some(body).filter(|b| !b.is_empty());
                o.act(ui.ctx(), "comments", move |c, cancel| c.flag_comment(cancel, id, reason, details), |o, ()| {
                    o.screens.comments.changed();
                    o.say(t("online.flagged"), false);
                });
            } else {
                o.act(
                    ui.ctx(),
                    "comments",
                    move |c, cancel| if edit { c.edit_comment(cancel, id, &body) } else { c.post_comment(cancel, &body, Some(id)) },
                    posted,
                );
            }
        }
        if layout::button(ui, t("online.cancel")).clicked() {
            o.screens.comments.compose = None;
        }
    });
    feedback(ui, o, "comments");
}
