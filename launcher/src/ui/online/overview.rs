//! What the online platform is for this player: an invitation without an account, and the
//! state of everything with one. The home page shows the short form of both.

use super::widgets::*;
use super::{account, connection_color, discord, friends, progress, Section};
use crate::app::LauncherApp;
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{icons, layout, shell, theme};
use eframe::egui::{self, Color32, RichText, Sense, Ui, Vec2};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::achievements::GRADES;
use sonic4_online_client::contracts::api::Announcement;
use sonic4_online_client::sync::{Mode, Outcome};
use sonic4_online_client::Connection;

const BENEFITS: [(icons::Lines, &str); 4] = [
    (icons::CLOUD, "online.pitch.sync"),
    (icons::TROPHY, "online.pitch.achievements"),
    (icons::MESSAGE_CIRCLE, "online.pitch.community"),
    (icons::USER, "online.pitch.profile"),
];

fn benefits(ui: &mut Ui, count: usize) {
    ui.scope(|ui| {
        ui.spacing_mut().interact_size.y = 24.0;
        ui.spacing_mut().item_spacing.y = 8.0;
        for (icon, key) in BENEFITS.into_iter().take(count) {
            ui.horizontal(|ui| {
                icons::show(ui, icon, 18.0, theme::ELECTRIC_BLUE);
                ui.add(egui::Label::new(RichText::new(t(key)).size(13.5).color(theme::TEXT_SECONDARY)).wrap());
            });
        }
    });
}

fn connection_text(o: &Online) -> String {
    t(match o.client.connection() {
        Connection::Online => "online.state.online",
        Connection::Offline => "online.state.offline",
        Connection::Unknown => "online.state.unknown",
    })
}

fn dot_line(ui: &mut Ui, color: Color32, text: &str) {
    ui.horizontal(|ui| {
        ui.spacing_mut().item_spacing.x = 6.0;
        let (rect, _) = ui.allocate_exact_size(Vec2::new(8.0, 16.0), Sense::hover());
        ui.painter().circle_filled(rect.center(), 4.0, color);
        ui.label(RichText::new(text).size(12.5).color(theme::TEXT_SECONDARY));
    });
}

/// Name, user name and connection.
pub fn who(ui: &mut Ui, o: &Online, size: f32) -> bool {
    let Some(session) = o.client.session() else { return false };
    let me = session.user;
    ui.horizontal(|ui| {
        let open = shell::avatar(ui, &me.profile.display_name, size, None).clicked();
        ui.vertical(|ui| {
            ui.spacing_mut().item_spacing.y = 2.0;
            // On the console the user has a name of their own; the account's follows below.
            #[cfg(switch)]
            let shown = crate::platform::switch::console_user().map_or(&me.profile.display_name, |u| &u.name);
            #[cfg(not(switch))]
            let shown = &me.profile.display_name;
            let name = RichText::new(shown).size(size * 0.38).family(theme::bold());
            ui.add(egui::Label::new(name).truncate());
            dot_line(ui, connection_color(o), &format!("@{} · {}", me.username, connection_text(o)));
        });
        open
    })
    .inner
}

/// The state of the save in one line, with the button that fits it.
pub fn sync_line(ui: &mut Ui, o: &mut Online) {
    let (icon, color, text) = if o.syncing() {
        (icons::REFRESH_CW, theme::ELECTRIC_BLUE, t("online.sync.running"))
    } else if o.game.is_none() {
        (icons::CLOUD_OFF, theme::TEXT_MUTED, t("online.sync.no_game"))
    } else if o.game.as_ref().is_some_and(|g| !g.has_account()) {
        (icons::CLOUD_OFF, theme::TEXT_MUTED, t("online.sync.other_edition"))
    } else if let Some(e) = &o.sync_error {
        (icons::CLOUD_OFF, theme::WARN_AMBER, super::error_text(e))
    } else {
        match &o.outcome {
            Some(Outcome::Conflict { .. } | Outcome::StartedAnew { .. }) => (icons::CIRCLE_ALERT, theme::WARN_AMBER, t("online.sync.conflict")),
            Some(Outcome::ClearedOnline) => (icons::CLOUD_OFF, theme::WARN_AMBER, t("online.sync.cleared")),
            Some(Outcome::InSync(_) | Outcome::Uploaded(_) | Outcome::Downloaded(_)) => (icons::CHECK, theme::EMERALD_OK, t("online.sync.done")),
            Some(Outcome::NothingToSync) if !o.is_playing() => (icons::CLOUD, theme::TEXT_SECONDARY, t("online.sync.no_save")),
            _ if o.is_playing() => (icons::CLOUD, theme::TEXT_SECONDARY, t("online.sync.playing")),
            _ => (icons::CLOUD, theme::TEXT_SECONDARY, t("online.sync.pending")),
        }
    };
    let conflict = matches!(o.outcome, Some(Outcome::Conflict { .. }));
    ui.horizontal(|ui| {
        icons::show(ui, icon, 18.0, color);
        ui.add(egui::Label::new(RichText::new(text).size(13.5)).wrap());
    });
    let ready = o.game.as_ref().is_some_and(|g| g.has_account()) && !o.syncing() && !o.is_playing();
    ui.horizontal_wrapped(|ui| {
        if conflict {
            if layout::button(ui, t("online.open_progress")).clicked() {
                o.screens.open(Section::Progress);
            }
        } else if ui.add_enabled(ready, egui::Button::new(t("online.sync.now"))).clicked() {
            o.synchronize(ui.ctx(), Mode::Manual);
        }
        if let Some(at) = o.last_sync {
            ui.add(egui::Label::new(RichText::new(date(at.to_utc())).size(12.5).color(theme::TEXT_SECONDARY)).extend());
        }
    });
}

/// How many achievements the account has. Asked in silence: the home page has no room for errors.
fn achievements_line(ui: &mut Ui, o: &mut Online) {
    let client = o.client.clone();
    let list = o.screens.achievements.quiet_cached(ui.ctx(), &client, Scope::Private, "achievements", |c, cancel| c.achievements(cancel));
    let (n, total) = list.map_or((0, GRADES.len() as u64), |l| (l.unlocked as u64, l.total as u64));
    ui.horizontal(|ui| {
        icons::show(ui, icons::TROPHY, 18.0, theme::RING_GOLD);
        ui.label(RichText::new(tf("online.unlocked_of", &[("n", &n.to_string()), ("total", &total.to_string())])).size(13.5));
    });
    let width = ui.available_width();
    bar(ui, n as f32 / total.max(1) as f32, width, theme::RING_GOLD);
}

pub fn latest_news(ui: &mut Ui, o: &mut Online) -> Option<Announcement> {
    let client = o.client.clone();
    if o.screens.announcements_page > 1 {
        return None;
    }
    let list = o.screens.announcements.quiet_cached(ui.ctx(), &client, Scope::Public, "announcements", |c, cancel| c.announcements(cancel, 1))?;
    list.items.first().cloned()
}

/// Title and date; the whole line opens the news.
fn news_line(ui: &mut Ui, news: &Announcement) -> bool {
    let inner = ui.horizontal(|ui| {
        icons::show(ui, icons::NEWSPAPER, 18.0, theme::ELECTRIC_BLUE);
        ui.vertical(|ui| {
            ui.spacing_mut().item_spacing.y = 2.0;
            ui.add(egui::Label::new(RichText::new(&news.title).size(13.5).family(theme::bold())).truncate());
            muted(ui, &date(news.published_at));
        });
    });
    let id = ui.scope_id().with("news_line");
    ui.interact(inner.response.rect, id, Sense::click()).on_hover_cursor(egui::CursorIcon::PointingHand).clicked()
}

/// The home page's part.
pub fn home_panel(app: &mut LauncherApp, ui: &mut Ui) {
    let mut open = None;
    let o = &mut app.online;
    let frame = theme::card_frame().fill(theme::BG_CARD.gamma_multiply(0.94));
    frame.show(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.spacing_mut().item_spacing.y = 10.0;
        if o.signed_in() {
            if who(ui, o, 44.0) {
                open = Some(Section::Account);
            }
            sync_line(ui, o);
            if o.screens.section == Section::Progress && matches!(o.outcome, Some(Outcome::Conflict { .. })) {
                open = Some(Section::Progress);
            }
            achievements_line(ui, o);
            // Who is around now; the whole list is on its own page.
            if friends::short(ui, o, 3, true) {
                open = Some(Section::Friends);
            }
            if o.unread_count > 0 {
                ui.horizontal(|ui| {
                    icons::show(ui, icons::BELL, 18.0, theme::RING_GOLD);
                    if theme::link(ui, &tf("online.unread", &[("n", &o.unread_count.to_string())])).clicked() {
                        open = Some(Section::Inbox);
                    }
                });
            }
        } else if o.client.server().is_some() {
            ui.label(RichText::new(t("online.pitch.title")).size(18.0).family(theme::bold()));
            benefits(ui, 3);
            ui.horizontal_wrapped(|ui| {
                let height = if crate::platform::HANDHELD { 46.0 } else { 38.0 };
                if ui.add(theme::primary_button(&t("online.sign_up"), Vec2::new(132.0, height))).clicked() {
                    o.screens.account.start_sign_up();
                    open = Some(Section::Overview);
                }
                if theme::link(ui, &t("online.sign_in")).clicked() {
                    o.screens.account.start_sign_in();
                    open = Some(Section::Overview);
                }
            });
        } else {
            ui.horizontal(|ui| {
                icons::show(ui, icons::CLOUD_OFF, 20.0, theme::TEXT_SECONDARY);
                ui.add(egui::Label::new(theme::title(t("online.no_server.title"))).wrap());
            });
            muted(ui, &t("online.no_server.body"));
        }
        if o.client.server().is_some() {
            if let Some(news) = latest_news(ui, o) {
                ui.separator();
                if news_line(ui, &news) {
                    open = Some(Section::Inbox);
                }
            }
        }
    });
    if let Some(section) = open {
        app.open_online(section);
    }
}

/// Without an account: what it gives, beside the form. On a phone Home has already told
/// that, so the form the player asked for comes first.
fn invitation(app: &mut LauncherApp, ui: &mut Ui) {
    let first = if layout::is_compact(ui) { 1 } else { 0 };
    layout::columns(ui, 2, |i, ui| {
        if i == first {
            ui.spacing_mut().item_spacing.y = 12.0;
            if !layout::is_compact(ui) {
                theme::logo(ui, 116.0);
            }
            ui.add(egui::Label::new(RichText::new(t("online.pitch.title")).size(24.0).family(theme::display())).wrap());
            benefits(ui, BENEFITS.len());
            muted(ui, &t("online.optional"));
            ui.add_space(4.0);
        } else {
            account::entry_card(ui, &mut app.online);
            if app.online.accounts.len() > 1 {
                account::accounts_card(ui, &mut app.online);
            }
        }
    });
}

pub fn render(app: &mut LauncherApp, ui: &mut Ui) {
    if !app.online.signed_in() {
        invitation(app, ui);
        ui.add_space(8.0);
        news_card(ui, &mut app.online);
        discord::row(app, ui);
        return;
    }
    let o = &mut app.online;
    layout::columns(ui, 2, |i, ui| {
        if i == 1 {
            card(ui, |ui| {
                heading(ui, &t("friends.title"));
                if friends::short(ui, o, 4, false) | theme::link(ui, &t("friends.add")).clicked() {
                    o.screens.open(Section::Friends);
                }
            });
            card(ui, |ui| {
                ui.spacing_mut().item_spacing.y = 10.0;
                heading(ui, &t("online.tab.achievements"));
                achievements_line(ui, o);
                if theme::link(ui, &t("online.see_all")).clicked() {
                    o.screens.open(Section::Achievements);
                }
            });
            card(ui, |ui| {
                ui.spacing_mut().item_spacing.y = 10.0;
                heading(ui, &t("online.tab.rankings"));
                let client = o.client.clone();
                let mine = o.screens.rankings.records.quiet_cached(ui.ctx(), &client, Scope::Private, "rankings", |c, cancel| c.my_rankings(cancel));
                match mine.as_ref().and_then(|m| m.total.as_ref()) {
                    Some(total) => {
                        let place = tf("rank.place", &[("n", &total.rank.to_string()), ("total", &total.board.players.to_string())]);
                        ui.label(format!("{} · {place}", total.value));
                    }
                    None => muted(ui, &t("rank.mine_empty")),
                }
                if !o.waiting.is_empty() {
                    ui.label(RichText::new(tf("rank.pending", &[("n", &o.waiting.len().to_string())])).size(13.0).color(theme::WARN_AMBER));
                }
                if theme::link(ui, &t("online.see_all")).clicked() {
                    o.screens.open(Section::Rankings);
                }
            });
            news_card(ui, o);
            return;
        }
        card(ui, |ui| {
            ui.spacing_mut().item_spacing.y = 10.0;
            heading(ui, &t("online.tab.progress"));
            sync_line(ui, o);
            if let Some(Ok(Some(save))) = progress::local(o) {
                progress::summary(ui, &save);
            }
            if theme::link(ui, &t("online.open_progress")).clicked() {
                o.screens.open(Section::Progress);
            }
        });
    });
    discord::row(app, ui);
}

fn news_card(ui: &mut Ui, o: &mut Online) {
    if let Some(news) = latest_news(ui, o) {
        card(ui, |ui| {
            heading(ui, &t("online.announcements"));
            if news_line(ui, &news) {
                o.screens.open(Section::Inbox);
            }
        });
    }
}

/// This build has no address: say so, and keep what does work within reach.
pub fn no_server(app: &mut LauncherApp, ui: &mut Ui) {
    card(ui, |ui| {
        ui.horizontal(|ui| {
            icons::show(ui, icons::CLOUD_OFF, 24.0, theme::TEXT_SECONDARY);
            ui.add(egui::Label::new(theme::title(t("online.no_server.title"))).wrap());
        });
        ui.label(RichText::new(t("online.no_server.body")).color(theme::TEXT_SECONDARY));
    });
    discord::row(app, ui);
    ui.add_space(12.0);
    ui.collapsing(t("online.own_server"), |ui| account::server_card(ui, &mut app.online));
}
