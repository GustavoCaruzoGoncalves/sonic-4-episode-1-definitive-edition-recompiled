//! The Online page and its sections, in a row of tabs.

mod account;
mod achievements;
mod comments;
pub mod discord;
mod friends;
mod inbox;
pub mod overview;
mod profile;
pub mod progress;
mod rankings;
mod reports;
mod reviews;
mod widgets;

use crate::app::LauncherApp;
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{layout, theme};
use eframe::egui::{self, Ui};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::{Connection, Error};
pub use widgets::Slot;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Section {
    #[default]
    Overview,
    Rankings,
    Friends,
    Progress,
    Achievements,
    Reviews,
    Comments,
    Inbox,
    Reports,
    Account,
}

/// (section, name, needs an account)
const SECTIONS: &[(Section, &str, bool)] = &[
    (Section::Overview, "online.tab.overview", false),
    (Section::Rankings, "online.tab.rankings", false),
    (Section::Friends, "friends.title", true),
    (Section::Progress, "online.tab.progress", true),
    (Section::Achievements, "online.tab.achievements", true),
    (Section::Reviews, "online.tab.reviews", false),
    (Section::Comments, "online.tab.comments", false),
    (Section::Inbox, "online.tab.inbox", false),
    (Section::Reports, "online.tab.reports", false),
    (Section::Account, "online.tab.account", true),
];

/// Everything on screen: loaded data and what the player is typing.
#[derive(Default)]
pub struct Screens {
    pub section: Section,
    /// User name of the profile being looked at, over any section.
    pub viewing: Option<String>,
    pub profile: Slot<PublicProfile>,
    pub profile_rankings: Slot<Option<PlayerRankings>>,
    pub rankings: rankings::State,
    pub friends: friends::State,
    pub account: account::Form,
    pub devices: Slot<Vec<Device>>,
    pub logins: Slot<Vec<LoginEvent>>,
    pub local_save: progress::LocalView,
    pub versions: Slot<Page<SaveVersion>>,
    /// The games the account has online. None from a server that keeps only one.
    pub online_slots: Slot<Option<SaveSlots>>,
    pub stats: Slot<GameStats>,
    pub confirm: Option<&'static str>,
    pub achievements: Slot<AchievementList>,
    pub names: achievements::Names,
    pub reviews: reviews::State,
    pub comments: comments::State,
    pub reports: reports::State,
    pub notifications: Slot<Page<Notification>>,
    pub announcements: Slot<Page<Announcement>>,
    pub notifications_page: u64,
    pub announcements_page: u64,
}

impl Screens {
    pub fn open(&mut self, section: Section) {
        // Requests come at any time.
        if section == Section::Friends && self.section != section {
            self.friends.changed();
        }
        self.section = section;
        self.viewing = None;
        self.confirm = None;
    }

    /// The save changed, here or online: reload what shows it.
    pub fn progress_changed(&mut self) {
        self.versions.reload();
        self.online_slots.reload();
        self.stats.reload();
        self.local_save = Default::default();
    }
}

pub fn error_text(e: &Error) -> String {
    match e {
        Error::NotConfigured => t("online.error.not_configured"),
        Error::Offline(_) => t("online.error.offline"),
        Error::SignedOut => t("online.error.signed_out"),
        Error::RateLimited { seconds } => tf("online.error.rate_limited", &[("s", &seconds.to_string())]),
        Error::Conflict(_) => t("online.sync.conflict_toast"),
        Error::Refused { code, message, fields, .. } => {
            let key = format!("online.error.{code}");
            let known = t(&key);
            let mut text = if known == key { message.clone() } else { known };
            for (field, problem) in fields {
                text.push_str(&format!("\n• {field}: {problem}"));
            }
            text
        }
        Error::Local(why) => why.clone(),
        Error::Cancelled => String::new(),
    }
}

pub fn connection_color(o: &Online) -> egui::Color32 {
    match o.client.connection() {
        Connection::Online => theme::EMERALD_OK,
        Connection::Offline => theme::WARN_AMBER,
        Connection::Unknown => theme::TEXT_MUTED,
    }
}

pub fn render_online(app: &mut LauncherApp, ui: &mut Ui) {
    if app.online.client.server().is_none() {
        theme::section_heading(ui, &t("nav.online"), "");
        overview::no_server(app, ui);
        return;
    }
    let signed_in = app.online.signed_in();
    if signed_in {
        overview::who(ui, &app.online, 52.0);
        ui.add_space(8.0);
    } else {
        // On a phone the page starts with what an account is for, just below.
        let subtitle = if layout::is_compact(ui) { String::new() } else { t("online.subtitle") };
        theme::section_heading(ui, &t("nav.online"), &subtitle);
    }
    let o = &mut app.online;
    // The section asked for may belong to an account that has just left.
    if !signed_in && SECTIONS.iter().any(|(s, _, account)| *account && *s == o.screens.section) {
        o.screens.section = Section::Overview;
    }
    let tabs: Vec<_> = SECTIONS
        .iter()
        .filter(|(.., account)| signed_in || !account)
        .map(|&(s, key, _)| (s, t(key), if s == Section::Inbox { o.unread_count } else { 0 }))
        .collect();
    let current = o.screens.viewing.is_none().then_some(o.screens.section);
    if let Some(section) = layout::tabs(ui, current, &tabs) {
        o.screens.open(section);
        o.failure = None;
    }
    if o.screens.viewing.is_some() {
        profile::render(ui, o);
        return;
    }
    match o.screens.section {
        Section::Overview => overview::render(app, ui),
        Section::Account => account::render(ui, o),
        Section::Rankings => rankings::render(ui, o),
        Section::Friends => friends::render(ui, o),
        Section::Progress => progress::render(ui, o),
        Section::Achievements => achievements::render(ui, o),
        Section::Reviews => reviews::render(ui, o),
        Section::Comments => comments::render(ui, o),
        Section::Reports => {
            let technical = reports::input(app);
            reports::render(ui, &mut app.online, technical)
        }
        Section::Inbox => inbox::render(ui, o),
    }
}

/// For what needs an account. Returns false, with a way to sign in, without one.
fn require_account(ui: &mut Ui, o: &mut Online) -> bool {
    if o.signed_in() {
        return true;
    }
    theme::card(ui, |ui| {
        ui.label(t("online.need_account"));
        ui.add_space(4.0);
        let (label, size) = (t("online.sign_in"), layout::action_size(ui, egui::vec2(150.0, 38.0)));
        if layout::main_button(ui, theme::primary_button(&label, size)).clicked() {
            o.screens.open(Section::Overview);
        }
    });
    false
}
