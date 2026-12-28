//! Small invitations to things the player has not tried. One at a time, never in the way:
//! no window to close first, nothing opens by itself, and a refused one does not come back.

use crate::app::{LauncherApp, NavTab};
use crate::i18n::t;
use crate::ui::online::{discord, Section};
use crate::ui::{icons, shell, theme};
use chrono::{DateTime, Duration, Utc};
use eframe::egui::{self, Align2, RichText, Vec2};
use serde::{Deserialize, Serialize};
use sonic4_online_client::files;
use std::collections::{BTreeMap, BTreeSet};
use std::path::PathBuf;
use std::time::Instant;

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Topic {
    SignUp,
    Discord,
    Sync,
    Achievements,
    Reviews,
    Comments,
}

/// In order of preference.
const TOPICS: [Topic; 6] =
    [Topic::SignUp, Topic::Discord, Topic::Sync, Topic::Achievements, Topic::Reviews, Topic::Comments];
/// Between two different suggestions, and between the two times one may appear.
const REST: Duration = Duration::hours(24);
const MOST_SHOWN: u32 = 2;
/// The launcher was just opened: let the player start the game in peace.
const QUIET_START: std::time::Duration = std::time::Duration::from_secs(20);

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
#[serde(default)]
struct Record {
    off: bool,
    launches: u32,
    last: Option<DateTime<Utc>>,
    shown: BTreeMap<Topic, u32>,
    dismissed: BTreeSet<Topic>,
    /// Already used, so there is nothing to suggest.
    known: BTreeSet<Topic>,
}

/// What the player has, as far as suggestions care.
#[derive(Debug, Clone, Copy, Default)]
struct Player {
    installed: bool,
    server: bool,
    signed_in: bool,
    auto_sync: bool,
}

fn fits(topic: Topic, p: Player) -> bool {
    match topic {
        Topic::SignUp => p.server && !p.signed_in,
        Topic::Discord => true,
        Topic::Sync => p.signed_in && p.installed && !p.auto_sync,
        Topic::Achievements => p.installed,
        Topic::Reviews | Topic::Comments => p.server,
    }
}

/// Where an invitation belongs. Home already offers an account, so that one waits for
/// the page where an account would keep what is on the screen.
fn page(topic: Topic) -> NavTab {
    match topic {
        Topic::SignUp => NavTab::Achievements,
        _ => NavTab::Home,
    }
}

fn next(r: &Record, p: Player, tab: NavTab, now: DateTime<Utc>) -> Option<Topic> {
    // A clock set back must not silence suggestions for good, nor bring them early.
    let rested = r.last.is_none_or(|at| now - at >= REST || at - now > REST);
    if r.off || r.launches < 2 || !rested {
        return None;
    }
    TOPICS.into_iter().find(|topic| {
        !r.dismissed.contains(topic)
            && !r.known.contains(topic)
            && r.shown.get(topic).copied().unwrap_or(0) < MOST_SHOWN
            && page(*topic) == tab
            && fits(*topic, p)
    })
}

pub struct Suggestions {
    file: PathBuf,
    record: Record,
    opened: Instant,
    showing: Option<Topic>,
}

impl Suggestions {
    pub fn load(file: PathBuf) -> Self {
        let mut record: Record = files::read_json(&file).unwrap_or_default();
        record.launches = record.launches.saturating_add(1);
        let this = Self { file, record, opened: Instant::now(), showing: None };
        this.save();
        this
    }
    /// Losing this file only means that a suggestion may appear again.
    fn save(&self) {
        let _ = files::write_json(&self.file, &self.record);
    }
    pub fn enabled(&self) -> bool {
        !self.record.off
    }
    pub fn set_enabled(&mut self, on: bool) {
        self.record.off = !on;
        self.showing = None;
        self.save();
    }
    pub fn inviting_to_discord(&self) -> bool {
        self.showing == Some(Topic::Discord)
    }
    pub fn any_dismissed(&self) -> bool {
        !self.record.dismissed.is_empty()
    }
    pub fn forget_dismissed(&mut self) {
        self.record.dismissed.clear();
        self.record.shown.clear();
        self.save();
    }
    /// The player found it without help.
    pub fn used(&mut self, topic: Topic) {
        if self.record.known.insert(topic) {
            self.save();
        }
        if self.showing == Some(topic) {
            self.showing = None;
        }
    }
    fn dismiss(&mut self, topic: Topic) {
        self.record.dismissed.insert(topic);
        self.showing = None;
        self.save();
    }
}

impl LauncherApp {
    fn note_visits(&mut self) {
        match self.active_tab {
            NavTab::Achievements => self.suggestions.used(Topic::Achievements),
            NavTab::Online if self.online.client.server().is_some() => match self.online.screens.section {
                Section::Reviews => self.suggestions.used(Topic::Reviews),
                Section::Comments => self.suggestions.used(Topic::Comments),
                _ => {}
            },
            _ => {}
        }
    }

    /// Only with nothing else going on.
    pub fn render_suggestion(&mut self, ctx: &egui::Context, mobile: bool) {
        self.note_visits();
        if self.runtime.is_running() || self.online.is_playing() {
            self.suggestions.showing = None;
            return;
        }
        if !matches!(self.active_tab, NavTab::Home | NavTab::Achievements) || self.toast.is_some() || self.launch_in > 0 {
            return;
        }
        let waited = self.suggestions.opened.elapsed();
        if waited < QUIET_START {
            ctx.request_repaint_after(QUIET_START - waited);
            return;
        }
        let player = Player {
            installed: self.selected_game_record().is_some(),
            server: self.online.client.server().is_some(),
            signed_in: self.online.signed_in(),
            auto_sync: self.online.settings.auto_sync,
        };
        if self.suggestions.showing.is_none() {
            let now = Utc::now();
            let Some(topic) = next(&self.suggestions.record, player, self.active_tab, now) else { return };
            let s = &mut self.suggestions;
            s.showing = Some(topic);
            s.record.last = Some(now);
            *s.record.shown.entry(topic).or_default() += 1;
            s.save();
        }
        let Some(topic) = self.suggestions.showing.filter(|topic| page(*topic) == self.active_tab) else { return };
        if !fits(topic, player) {
            self.suggestions.showing = None;
            return;
        }
        match card(ctx, topic, mobile) {
            Answer::None => {}
            Answer::Close => self.suggestions.dismiss(topic),
            Answer::Go => {
                self.suggestions.dismiss(topic);
                self.follow(topic);
            }
        }
    }

    fn follow(&mut self, topic: Topic) {
        match topic {
            Topic::SignUp => {
                self.online.screens.account.start_sign_up();
                self.open_online(Section::Overview);
            }
            Topic::Discord => self.open_discord(),
            Topic::Sync => self.open_online(Section::Progress),
            Topic::Achievements => self.go_to(NavTab::Achievements),
            Topic::Reviews => self.open_online(Section::Reviews),
            Topic::Comments => self.open_online(Section::Comments),
        }
    }

    pub fn open_discord(&mut self) {
        self.suggestions.used(Topic::Discord);
        if let Err(error) = discord::open() {
            self.show_toast(&error, true);
        }
    }
}

enum Answer {
    None,
    Close,
    Go,
}

fn card(ctx: &egui::Context, topic: Topic, mobile: bool) -> Answer {
    let (icon, name) = match topic {
        Topic::SignUp => (icons::USER, "signup"),
        Topic::Discord => (icons::USERS, "discord"),
        Topic::Sync => (icons::CLOUD, "sync"),
        Topic::Achievements => (icons::TROPHY, "achievements"),
        Topic::Reviews => (icons::STAR, "reviews"),
        Topic::Comments => (icons::MESSAGE_CIRCLE, "comments"),
    };
    let text = |part: &str| match topic {
        Topic::Discord => t(&format!("discord.{part}")),
        _ => t(&format!("tips.{name}.{part}")),
    };
    let screen = ctx.content_rect();
    let (align, offset, width) = if mobile {
        (Align2::CENTER_BOTTOM, Vec2::new(0.0, -76.0), (screen.width() - 24.0).min(460.0))
    } else {
        (Align2::RIGHT_BOTTOM, Vec2::new(-24.0, -24.0), 372.0)
    };
    let mut answer = Answer::None;
    egui::Area::new(egui::Id::unique("sonic4_suggestion"))
        .order(egui::Order::Foreground)
        .anchor(align, offset)
        .show(ctx, |ui| {
            shell::floating_frame().inner_margin(egui::Margin::same(16)).show(ui, |ui| {
                ui.set_width(width - 32.0);
                ui.horizontal_top(|ui| {
                    if topic == Topic::Discord {
                        theme::logo(ui, 48.0);
                    } else {
                        icons::show(ui, icon, 26.0, theme::RING_GOLD);
                    }
                    ui.add_space(4.0);
                    let close = if crate::platform::HANDHELD { 44.0 } else { 38.0 };
                    let room = ui.available_width() - close - 10.0;
                    ui.vertical(|ui| {
                        ui.set_width(room);
                        ui.spacing_mut().item_spacing.y = 4.0;
                        ui.label(theme::title(text("title")));
                        ui.label(RichText::new(text("body")).size(13.0).color(theme::TEXT_SECONDARY));
                    });
                    if shell::icon_button(ui, icons::X, &t("common.close"), false).clicked() {
                        answer = Answer::Close;
                    }
                });
                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    let height = if mobile { 44.0 } else { 36.0 };
                    let action = t(match topic {
                        Topic::Discord => "discord.action",
                        Topic::SignUp => "online.sign_up",
                        _ => "tips.open",
                    });
                    if ui.add(theme::primary_button(&action, Vec2::new(130.0, height))).clicked() {
                        answer = Answer::Go;
                    }
                    if theme::link(ui, &t("updates.later")).clicked() {
                        answer = Answer::Close;
                    }
                });
            });
        });
    answer
}

#[cfg(test)]
mod tests {
    use super::*;

    const ALL: Player = Player { installed: true, server: true, signed_in: false, auto_sync: true };

    fn record() -> Record {
        Record { launches: 2, ..Default::default() }
    }

    #[test]
    fn nothing_on_the_first_launch_or_when_turned_off() {
        let now = Utc::now();
        assert_eq!(next(&Record { launches: 1, ..record() }, ALL, NavTab::Home, now), None);
        assert_eq!(next(&Record { off: true, ..record() }, ALL, NavTab::Home, now), None);
        assert_eq!(next(&record(), ALL, NavTab::Home, now), Some(Topic::Discord));
    }

    #[test]
    fn one_a_day_at_most() {
        let now = Utc::now();
        let r = Record { last: Some(now), ..record() };
        assert_eq!(next(&r, ALL, NavTab::Home, now + Duration::hours(23)), None);
        assert!(next(&r, ALL, NavTab::Home, now + Duration::hours(24)).is_some());
    }

    #[test]
    fn dismissed_used_and_ignored_ones_do_not_return() {
        let now = Utc::now();
        let mut r = record();
        r.dismissed.insert(Topic::Comments);
        assert_eq!(next(&r, ALL, NavTab::Home, now), Some(Topic::Discord));
        r.shown.insert(Topic::Discord, MOST_SHOWN);
        r.known.insert(Topic::Achievements);
        assert_eq!(next(&r, ALL, NavTab::Home, now), Some(Topic::Reviews));
    }

    #[test]
    fn only_what_this_player_can_use() {
        let now = Utc::now();
        let mut r = record();
        let offline = Player { installed: false, server: false, ..ALL };
        assert_eq!(next(&r, offline, NavTab::Home, now), Some(Topic::Discord));
        r.dismissed.insert(Topic::Discord);
        assert_eq!(next(&r, offline, NavTab::Home, now), None);
        let signed_in = Player { signed_in: true, auto_sync: false, ..ALL };
        assert_eq!(next(&r, signed_in, NavTab::Home, now), Some(Topic::Sync));
        assert_eq!(next(&r, Player { auto_sync: true, ..signed_in }, NavTab::Home, now), Some(Topic::Achievements));
    }

    #[test]
    fn an_account_is_offered_where_home_does_not_already() {
        let now = Utc::now();
        assert_eq!(next(&record(), ALL, NavTab::Achievements, now), Some(Topic::SignUp));
        assert_eq!(next(&record(), Player { signed_in: true, ..ALL }, NavTab::Achievements, now), None);
    }

    #[test]
    fn record_survives_a_restart() {
        let dir = std::env::temp_dir().join(format!("sonic4-tips-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let file = dir.join("suggestions.json");
        let mut s = Suggestions::load(file.clone());
        s.dismiss(Topic::Reviews);
        s.used(Topic::Comments);
        let again = Suggestions::load(file);
        assert_eq!(again.record.launches, 2);
        assert!(again.record.dismissed.contains(&Topic::Reviews) && again.record.known.contains(&Topic::Comments));
        std::fs::remove_dir_all(dir).unwrap();
    }
}
