use super::widgets::*;
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::theme;
use eframe::egui::{RichText, Ui};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::api::{Notification, NotificationKind as Kind};

pub fn render(ui: &mut Ui, o: &mut Online) {
    if o.signed_in() {
        notifications(ui, o);
    }
    heading(ui, &t("online.announcements"));
    let client = o.client.clone();
    let page = o.screens.announcements_page.max(1);
    let list = o.screens.announcements.show_cached(ui, &client, Scope::Public, "announcements", move |c, cancel| c.announcements(cancel, page));
    let Some(list) = list else { return };
    if list.items.is_empty() {
        muted(ui, &t("online.empty"));
    }
    for a in &list.items {
        card(ui, |ui| {
            ui.label(RichText::new(&a.title).size(15.0).family(theme::bold()));
            muted(ui, &date(a.published_at));
            ui.label(&a.body);
        });
    }
    if pager(ui, &mut o.screens.announcements_page, &list.page) {
        o.screens.announcements.reload();
    }
}

fn read(o: &mut Online) {
    o.screens.notifications.reload();
    o.refresh_unread();
}

/// In the player's language when the kind is known; the server's English text otherwise.
fn wording(n: &Notification, names: &mut super::achievements::Names, game: Option<&crate::online::GameFiles>) -> (String, String) {
    let detail = n.detail.as_deref().unwrap_or_default();
    match (n.kind, n.subject.as_deref()) {
        (Kind::CommentReply, Some(name)) => (tf("online.note.reply", &[("name", name)]), detail.into()),
        (Kind::Moderation, Some("review")) => (t("online.note.hidden_review"), detail.into()),
        (Kind::Moderation, Some("comment")) => (t("online.note.hidden_comment"), detail.into()),
        (Kind::SyncConflict, Some(_)) => (t("online.sync.conflict"), t("online.sync.conflict_toast")),
        (Kind::Account, _) if detail.starts_with("friend_request:") => {
            (tf("friends.request_note", &[("name", &detail["friend_request:".len()..])]), t("friends.incoming"))
        }
        (Kind::Account, _) if detail.starts_with("friend_accepted:") => {
            (tf("friends.accepted_note", &[("name", &detail["friend_accepted:".len()..])]), t("friends.accepted"))
        }
        (Kind::Account, Some(name)) => (t("online.note.device"), tf("online.note.device_hint", &[("name", name)])),
        (Kind::Report, Some(title)) => {
            (t("online.note.report"), format!("{title}: {}", t(&format!("online.report_status.{detail}"))))
        }
        (Kind::Account, None) if detail == "contender" => {
            let name = names.name(game, crate::trophies::CONTENDER_ID);
            (tf("online.note.contender", &[("name", &name)]), t("online.note.contender_body"))
        }
        (Kind::Account, None) if detail.starts_with("world_record:") => {
            let stage = detail.split(':').nth(1).and_then(|s| s.parse().ok());
            (t("online.note.record"), super::rankings::stage_name(stage))
        }
        _ => (n.title.clone(), n.body.clone()),
    }
}

fn notifications(ui: &mut Ui, o: &mut Online) {
    heading(ui, &t("online.notifications"));
    let client = o.client.clone();
    let page = o.screens.notifications_page.max(1);
    let list = o.screens.notifications.show_cached(ui, &client, Scope::Private, "notifications", move |c, cancel| c.notifications(cancel, page));
    let Some(list) = list else { return };
    if list.items.is_empty() {
        muted(ui, &t("online.empty"));
    } else if list.items.iter().any(|n| !n.read) && button(ui, o, &t("online.read_all")) {
        o.act(ui.ctx(), "inbox", |c, cancel| c.read_all_notifications(cancel), |o, ()| read(o));
    }
    feedback(ui, o, "inbox");
    for n in &list.items {
        card(ui, |ui| {
            let color = if n.read { theme::TEXT_SECONDARY } else { theme::RING_GOLD };
            let (title, body) = wording(n, &mut o.screens.names, o.game.as_ref());
            ui.label(RichText::new(title).family(theme::bold()).color(color));
            muted(ui, &date(n.created_at));
            ui.label(body);
            if n.detail.as_deref().is_some_and(|d| d.starts_with("friend_")) && theme::link(ui, &t("friends.title")).clicked() {
                o.screens.friends.changed();
                o.screens.open(super::Section::Friends);
            }
            let id = n.id;
            if !n.read && button(ui, o, &t("online.mark_read")) {
                o.act(ui.ctx(), "inbox", move |c, cancel| c.read_notification(cancel, id), |o, ()| read(o));
            }
        });
    }
    if pager(ui, &mut o.screens.notifications_page, &list.page) {
        o.screens.notifications.reload();
    }
}
