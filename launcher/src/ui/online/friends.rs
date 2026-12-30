//! Friends: where they are, requests, and what they may see of the player.

use super::rankings::stage_name;
use super::widgets::*;
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{layout, theme};
use eframe::egui::{self, Align, Color32, Layout, RichText, Sense, Ui, Vec2};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::api::*;
use std::sync::Arc;
use std::time::{Duration, Instant};

/// Where friends are changes by itself.
const REFRESH: Duration = Duration::from_secs(60);

#[derive(Default)]
pub struct State {
    pub list: Slot<FriendList>,
    asked_at: Option<Instant>,
    name: String,
    /// The friend whose buttons are open.
    open: Option<String>,
}

impl State {
    pub fn changed(&mut self) {
        self.list.reload();
        self.asked_at = Some(Instant::now());
    }
    fn keep_fresh(&mut self, ctx: &egui::Context) {
        let at = *self.asked_at.get_or_insert_with(Instant::now);
        if at.elapsed() >= REFRESH {
            self.changed();
        }
        ctx.request_repaint_after(REFRESH);
    }
}

fn length(seconds: u64) -> String {
    let (key, n) = match seconds {
        s if s < 3600 => ("friends.minutes", (s / 60).max(1)),
        s if s < 86400 => ("friends.hours", s / 3600),
        s => ("friends.days", s / 86400),
    };
    tf(key, &[("n", &n.to_string())])
}

pub fn status(f: &Friend) -> (Color32, String) {
    match f.state {
        FriendState::Playing => {
            let place = match f.stage {
                Some(s) => stage_name(Some(s)),
                None => t(if f.in_menu { "friends.in_menu" } else { "friends.playing" }),
            };
            let text = match f.stage_seconds {
                Some(s) if f.stage.is_some() => format!("{place} · {}", length(s)),
                _ => place,
            };
            (theme::EMERALD_OK, text)
        }
        FriendState::Online => (theme::ELECTRIC_BLUE, t("online.state.online")),
        FriendState::Offline => {
            let seen = f.last_seen_seconds.map(|s| tf("friends.seen", &[("time", &length(s))]));
            (theme::TEXT_MUTED, seen.unwrap_or_else(|| t("online.state.offline")))
        }
    }
}

/// Dot, name and place. True when the line was pressed.
fn line(ui: &mut Ui, f: &Friend) -> bool {
    let (color, text) = status(f);
    let inner = ui.horizontal(|ui| {
        let (rect, _) = ui.allocate_exact_size(Vec2::new(10.0, 22.0), Sense::hover());
        ui.painter().circle_filled(rect.center(), 5.0, color);
        ui.vertical(|ui| {
            ui.spacing_mut().item_spacing.y = 1.0;
            ui.add(egui::Label::new(RichText::new(&f.player.display_name).size(15.0).family(theme::bold())).truncate());
            muted(ui, &text);
        });
        ui.allocate_space(Vec2::new(ui.available_width(), 0.0));
    });
    let id = ui.scope_id().with(("friend", &f.player.username));
    ui.interact(inner.response.rect, id, Sense::click()).on_hover_cursor(egui::CursorIcon::PointingHand).clicked()
}

fn load(ui: &Ui, o: &mut Online) -> Option<Arc<FriendList>> {
    let client = o.client.clone();
    o.screens.friends.keep_fresh(ui.ctx());
    o.screens.friends.list.quiet_cached(ui.ctx(), &client, Scope::Private, "friends", |c, cancel| c.friends(cancel))
}

/// The first few of the list, for other pages: those who are around come first. `only_present`
/// leaves the rest out. True when one was pressed.
pub fn short(ui: &mut Ui, o: &mut Online, count: usize, only_present: bool) -> bool {
    let Some(list) = load(ui, o) else { return false };
    let shown = list.friends.iter().filter(|f| !only_present || f.state != FriendState::Offline).take(count);
    let mut open = false;
    for f in shown {
        open |= line(ui, f);
    }
    if !list.incoming.is_empty() {
        let text = format!("{} ({})", t("friends.incoming"), list.incoming.len());
        open |= theme::link(ui, &text).clicked();
    }
    if !only_present && list.friends.is_empty() && list.incoming.is_empty() {
        muted(ui, &t("friends.empty"));
    }
    open
}

fn act(ui: &Ui, o: &mut Online, work: impl FnOnce(&sonic4_online_client::Client, &sonic4_online_client::task::Cancel) -> Result<(), sonic4_online_client::Error> + Send + 'static) {
    o.act(ui.ctx(), "friends", work, |o, ()| {
        o.screens.friends.changed();
        o.friends_may_see_something_else();
    });
}

fn ask(ui: &Ui, o: &mut Online, name: String, place: &'static str) {
    o.act(ui.ctx(), place, move |c, cancel| c.ask_friend(cancel, &name), |o, answer| {
        o.screens.friends.name.clear();
        o.screens.friends.changed();
        o.say(t(if answer.accepted { "friends.accepted" } else { "friends.sent" }), false);
    });
}

pub fn render(ui: &mut Ui, o: &mut Online) {
    card(ui, |ui| {
        heading(ui, &t("friends.add"));
        muted(ui, &t("friends.add_hint"));
        text(ui, "friend_name", &t("online.username"), &mut o.screens.friends.name, false);
        let ready = !o.screens.friends.name.trim().is_empty();
        let enter = ready && !o.busy() && ui.input(|i| i.key_pressed(egui::Key::Enter));
        if main_button(ui, o, ready, &t("friends.ask")) || enter {
            let name = o.screens.friends.name.trim().to_string();
            ask(ui, o, name, "friend_add");
        }
        feedback(ui, o, "friend_add");
    });
    let client = o.client.clone();
    o.screens.friends.keep_fresh(ui.ctx());
    let list = o.screens.friends.list.show_cached(ui, &client, Scope::Private, "friends", |c, cancel| c.friends(cancel));
    let Some(list) = list else { return };
    feedback(ui, o, "friends");
    if !list.incoming.is_empty() {
        theme::accent_card(ui, theme::RING_GOLD, |ui| {
            ui.set_width(ui.available_width());
            heading(ui, &t("friends.incoming"));
            for p in &list.incoming {
                let name = p.player.username.clone();
                person(ui, o, &p.player, |ui, o| {
                    if button(ui, o, &t("friends.accept")) {
                        let name = name.clone();
                        act(ui, o, move |c, cancel| c.accept_friend(cancel, &name));
                    }
                    if button(ui, o, &t("friends.decline")) {
                        let name = name.clone();
                        act(ui, o, move |c, cancel| c.dismiss_request(cancel, &name));
                    }
                });
            }
        });
        ui.add_space(8.0);
    }
    card(ui, |ui| {
        heading(ui, &format!("{} · {}/{}", t("friends.title"), list.friends.len(), list.limit));
        if list.friends.is_empty() {
            muted(ui, &t("friends.empty"));
        }
        for f in &list.friends {
            ui.separator();
            let name = &f.player.username;
            let open = o.screens.friends.open.as_ref() == Some(name);
            if line(ui, f) {
                o.screens.friends.open = (!open).then(|| name.clone());
                o.screens.confirm = None;
            }
            if !open {
                continue;
            }
            layout::actions(ui, |ui| {
                author(ui, o, Some(&f.player));
                let name = name.clone();
                if confirmed(ui, o, "friend_remove", &t("friends.remove"), &f.player.display_name) {
                    act(ui, o, move |c, cancel| c.remove_friend(cancel, &name));
                }
            });
        }
    });
    if !list.outgoing.is_empty() {
        card(ui, |ui| {
            heading(ui, &t("friends.outgoing"));
            for p in &list.outgoing {
                let name = p.player.username.clone();
                person(ui, o, &p.player, |ui, o| {
                    if button(ui, o, &t("friends.withdraw")) {
                        act(ui, o, move |c, cancel| c.dismiss_request(cancel, &name));
                    }
                });
            }
        });
    }
    privacy(ui, o, &list.settings);
    if !list.blocked.is_empty() {
        card(ui, |ui| {
            heading(ui, &t("friends.blocked"));
            for p in &list.blocked {
                let name = p.username.clone();
                person(ui, o, p, |ui, o| {
                    if button(ui, o, &t("friends.unblock")) {
                        act(ui, o, move |c, cancel| c.block_player(cancel, &name, false));
                    }
                });
            }
        });
    }
}

fn person(ui: &mut Ui, o: &mut Online, who: &Author, buttons: impl FnOnce(&mut Ui, &mut Online)) {
    ui.horizontal_wrapped(|ui| {
        author(ui, o, Some(who));
        ui.with_layout(Layout::left_to_right(Align::Center), |ui| buttons(ui, o));
    });
}

fn privacy(ui: &mut Ui, o: &mut Online, now: &FriendSettings) {
    card(ui, |ui| {
        heading(ui, &t("friends.privacy"));
        muted(ui, &t("friends.privacy_hint"));
        let mut s = now.clone();
        let mut changed = false;
        ui.add_enabled_ui(!o.busy(), |ui| {
            changed |= layout::toggle(ui, &mut s.show_status, &t("friends.show_status"), None);
            // Hidden altogether, there is nothing left to choose.
            if s.show_status {
                changed |= layout::toggle(ui, &mut s.show_stage, &t("friends.show_stage"), None);
                if s.show_stage {
                    changed |= layout::toggle(ui, &mut s.show_time, &t("friends.show_time"), None);
                }
                changed |= layout::toggle(ui, &mut s.show_last_seen, &t("friends.show_last_seen"), None);
            }
            changed |= layout::toggle(ui, &mut s.allow_requests, &t("friends.allow_requests"), None);
        });
        if changed {
            o.act(ui.ctx(), "friend_privacy", move |c, cancel| c.save_friend_settings(cancel, &s), |o, _| {
                o.screens.friends.changed();
                o.friends_may_see_something_else();
            });
        }
        feedback(ui, o, "friend_privacy");
    });
}

/// On another player's page: ask, answer, or block.
pub fn relation(ui: &mut Ui, o: &mut Online, username: &str) {
    let mine = o.client.session().is_some_and(|s| s.user.username.eq_ignore_ascii_case(username));
    if !o.signed_in() || mine {
        return;
    }
    let Some(list) = load(ui, o) else { return };
    let is = |a: &Author| a.username.eq_ignore_ascii_case(username);
    let name = username.to_string();
    let blocked = list.blocked.iter().any(is);
    layout::actions(ui, |ui| {
        if let Some(f) = list.friends.iter().find(|f| is(&f.player)) {
            let (color, text) = status(f);
            theme::status_badge(ui, text, color);
        } else if list.incoming.iter().any(|p| is(&p.player)) {
            if button(ui, o, &t("friends.accept")) {
                let name = name.clone();
                act(ui, o, move |c, cancel| c.accept_friend(cancel, &name));
            }
        } else if list.outgoing.iter().any(|p| is(&p.player)) {
            muted(ui, &t("friends.sent"));
        } else if !blocked && button(ui, o, &t("friends.add")) {
            ask(ui, o, name.clone(), "friends");
        }
        if blocked {
            if button(ui, o, &t("friends.unblock")) {
                act(ui, o, move |c, cancel| c.block_player(cancel, &name, false));
            }
        } else if confirmed(ui, o, "friend_block", &t("friends.block"), &t("friends.block_hint")) {
            act(ui, o, move |c, cancel| c.block_player(cancel, &name, true));
        }
    });
    feedback(ui, o, "friends");
}
