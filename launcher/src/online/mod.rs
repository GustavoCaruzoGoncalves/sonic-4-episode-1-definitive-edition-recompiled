//! The online platform inside the launcher: one client, its settings and background syncs.
//! Everything here is optional; without a server or a connection the launcher works as before.

pub mod in_game;
pub mod technical;

use crate::config::LauncherConfig;
use crate::logging::{AppLogger, LogCategory};
use crate::paths::AppPaths;
use crate::platform::prepared;
use crate::ui::online::Screens;
use eframe::egui;
use serde::{Deserialize, Serialize};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::presence::Reporter;
use sonic4_online_client::profiles::{Profile, Profiles, MAIN};
use sonic4_online_client::slots::{self, Slots};
use sonic4_online_client::sync::{LocalSave, Mode, Outcome};
use sonic4_online_client::task::{Cancel, Task};
use sonic4_online_client::{cache, files, results, trophies, Client, Error};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

const SYNC_EVERY: Duration = Duration::from_secs(15 * 60);
const RETRY_OFFLINE: Duration = Duration::from_secs(90);
/// The game may change the account or the saved game while it runs.
const LOOK_EVERY: Duration = Duration::from_secs(3);

#[derive(Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct Settings {
    /// Empty: the address built into this launcher.
    pub server: String,
    pub auto_sync: bool,
    /// Results go to the rankings as each act ends.
    pub send_results: bool,
}

impl Default for Settings {
    fn default() -> Self {
        Self { server: String::new(), auto_sync: true, send_results: true }
    }
}

impl Settings {
    /// The environment wins (tests), then the player's setting, then the address chosen when
    /// the launcher was built (`SONIC4_ONLINE_API`). Development builds use this machine.
    fn address(&self) -> Option<String> {
        let built_in = option_env!("SONIC4_ONLINE_API").map(str::to_string);
        std::env::var("SONIC4_ONLINE_API")
            .ok()
            .filter(|v| !v.trim().is_empty())
            .or_else(|| Some(self.server.clone()).filter(|s| !s.trim().is_empty()))
            .or(built_in)
            .or_else(|| cfg!(debug_assertions).then(|| "http://127.0.0.1:8080".to_string()))
    }
}

/// Where the selected installation keeps the save and the trophies of whoever plays. None when no
/// game is installed.
#[derive(Clone)]
pub struct GameFiles {
    pub prepared: PathBuf,
    /// The player's part of the game data: all of it for the first profile.
    pub user_data: PathBuf,
    pub slots: Slots,
}

fn gamedata(config: &LauncherConfig) -> Option<(PathBuf, PathBuf)> {
    let record = config.installed_games.get(&config.selected_title_id)?;
    let prepared = PathBuf::from(&record.prepared_dir);
    // `PS3_GAMEDATA_ROOT` of every runtime (android_sdl_main.cpp, runtime.rs).
    let root = prepared::state_dir(&prepared).join("gamedata");
    Some((prepared, root))
}

impl GameFiles {
    fn find(config: &LauncherConfig, paths: &AppPaths, profiles: &Profiles, profile: &str) -> Option<Self> {
        let (prepared, root) = gamedata(config)?;
        Some(Self {
            prepared,
            user_data: Profiles::game_data(profile, &root),
            slots: slots::of(profile, profiles, &root, &paths.backups_dir().join("Online"), &config.selected_title_id),
        })
    }
    /// The account has one progress and the rankings are of the European edition. What another
    /// edition does stays on this device: a trial must not write over a whole game.
    pub fn has_account(&self) -> bool {
        self.slots.title_id == crate::catalog::default_title().title_id
    }
    /// The game that is being played, of the player's several.
    pub fn save(&self) -> LocalSave {
        self.slots.save(self.slots.active())
    }
}

#[cfg(switch)]
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Claim {
    Settled,
    /// Ask, if there is anything to ask about.
    Look,
    Ask,
}

#[cfg(switch)]
impl Claim {
    fn start(profiles: &Profiles) -> Claim {
        let Some(user) = crate::platform::switch::console_user() else { return Claim::Settled };
        if profiles.activate_console_user(&user.id).unwrap_or(false) {
            return Claim::Settled;
        }
        let from_before = profiles.unclaimed().is_some();
        if from_before && user.several {
            return Claim::Look;
        }
        if let Err(e) = profiles.assign_console_user(&user.id, from_before) {
            eprintln!("[launcher] profile of the console's user: {e}");
        }
        Claim::Settled
    }
}

/// Runs on the interface thread when a background call succeeds.
type Done = Box<dyn FnOnce(&mut Online) + Send>;

pub struct SyncResult {
    outcome: Outcome,
    /// A new game now has a place of its own beside the old one.
    moved: bool,
    /// Achievements from other devices that this one did not have.
    brought: usize,
    achievements: Option<AchievementList>,
}

pub struct Online {
    pub client: Arc<Client>,
    pub settings: Settings,
    settings_file: PathBuf,
    data_dir: PathBuf,
    pub profiles: Profiles,
    /// Who plays now.
    pub profile: Profile,
    /// Everyone who plays on this device.
    pub accounts: Vec<Profile>,
    next_look: Instant,
    pub game: Option<GameFiles>,
    /// The console's user has not said yet whether the progress from before belongs to them.
    #[cfg(switch)]
    pub claim: Claim,
    /// Shared with the sync thread, which must not write while the game runs.
    playing: Arc<AtomicBool>,

    action: Option<(&'static str, Task<Done>)>,
    /// The last failed action and the place of the screen it belongs to.
    pub failure: Option<(&'static str, Error)>,

    sync: Option<Task<SyncResult>>,
    pub sync_error: Option<Error>,
    pub outcome: Option<Outcome>,
    pub last_sync: Option<chrono::DateTime<chrono::Local>>,
    next_sync: Instant,

    unread: Option<Task<UnreadCount>>,
    pub unread_count: u64,
    next_unread: Instant,

    results: Option<Task<SubmitResultsResponse>>,
    pub results_error: Option<Error>,
    /// Results on this device that the server has not confirmed.
    pub waiting: Vec<StageResult>,
    next_results: Instant,

    /// Tells friends that the player is around; in the game, the game does.
    reporter: Reporter,
    presence: Option<Task<PresenceAnswer>>,

    toast: Option<(String, bool)>,
    /// Signed in when last looked at, to notice a session that the server ended.
    was_signed_in: bool,
    pub screens: Screens,
}

impl Online {
    pub fn new(paths: &AppPaths) -> Self {
        let settings_file = paths.config_dir().join("online.json");
        let settings: Settings = files::read_json(&settings_file).unwrap_or_default();
        let data_dir = paths.config_dir().join("Online");
        let profiles = Profiles::new(data_dir.clone());
        #[cfg(switch)]
        let claim = Claim::start(&profiles);
        let profile = profiles.active();
        Self {
            client: Arc::new(connect(&settings, &profiles.dir(&profile.id))),
            accounts: profiles.list(),
            profiles,
            profile,
            next_look: Instant::now(),
            reporter: Reporter::launcher(Instant::now()),
            presence: None,
            settings,
            settings_file,
            data_dir,
            game: None,
            #[cfg(switch)]
            claim,
            playing: Arc::default(),
            action: None,
            failure: None,
            sync: None,
            sync_error: None,
            outcome: None,
            last_sync: None,
            next_sync: Instant::now() + Duration::from_secs(2),
            unread: None,
            unread_count: 0,
            next_unread: Instant::now() + Duration::from_secs(2),
            results: None,
            results_error: None,
            waiting: Vec::new(),
            next_results: Instant::now() + Duration::from_secs(3),
            toast: None,
            was_signed_in: false,
            screens: Screens::default(),
        }
    }

    pub fn signed_in(&self) -> bool {
        self.client.session().is_some()
    }

    pub fn save_settings(&mut self) {
        if let Err(e) = files::write_json(&self.settings_file, &self.settings) {
            self.toast = Some((e.to_string(), true));
        }
    }

    /// Changes the server; the session of the previous one stays with it.
    pub fn use_server(&mut self, address: &str) {
        self.settings.server = address.trim().to_string();
        self.save_settings();
        self.client = Arc::new(connect(&self.settings, &self.profiles.dir(&self.profile.id)));
        self.reset();
    }

    // ---- who plays ----

    /// Whose save is on this device, whatever the client is signed in as. True when another
    /// profile is the active one now.
    pub fn follow_profile(&mut self) -> bool {
        self.accounts = self.profiles.list();
        let now = self.profiles.active();
        let other = now.id != self.profile.id;
        let changed = if other {
            self.client = Arc::new(connect(&self.settings, &self.profiles.dir(&now.id)));
            true
        } else {
            self.client.reload()
        };
        self.profile = now;
        if changed {
            self.reset();
            self.was_signed_in = self.signed_in();
        }
        other
    }

    /// Whether that profile can play online without a password.
    pub fn is_signed_in(&self, profile: &str) -> bool {
        self.client.server().is_some_and(|s| self.profiles.signed_in(profile, s))
    }

    /// `mine`: the progress from before the console's users were told apart.
    #[cfg(switch)]
    pub fn answer_claim(&mut self, mine: bool) {
        self.claim = Claim::Settled;
        if let Some(user) = crate::platform::switch::console_user() {
            if let Err(e) = self.profiles.assign_console_user(&user.id, mine) {
                self.toast = Some((e.to_string(), true));
            }
        }
        self.follow_profile();
    }

    pub fn play_as(&mut self, profile: &str) {
        if let Err(e) = self.profiles.activate(profile) {
            self.toast = Some((e.to_string(), true));
        }
        self.follow_profile();
        if !self.signed_in() {
            let name = self.profile.username.clone();
            self.screens.account.ask_password_of(name);
        }
    }

    pub fn forget_profile(&mut self, profile: &str) {
        if let Err(e) = self.profiles.remove(profile) {
            self.toast = Some((e.to_string(), true));
        }
        self.follow_profile();
    }

    /// Another of the player's games, or a new one.
    pub fn play_slot(&mut self, slot: u8) {
        let Some(game) = &self.game else { return };
        if let Err(e) = game.slots.activate(slot) {
            self.toast = Some((e.to_string(), true));
        }
        (self.outcome, self.sync_error) = (None, None);
        self.next_sync = Instant::now();
        self.screens.versions = Default::default();
        self.screens.progress_changed();
    }

    /// For what a profile other than the active one has to tell the server.
    pub fn client_of(&self, profile: &str) -> Client {
        connect(&self.settings, &self.profiles.dir(profile))
    }

    /// The player changed what friends see, or has a friend now: the server hears of it soon.
    pub fn friends_may_see_something_else(&mut self) {
        self.reporter.again(Instant::now());
    }

    /// The same device for the account, whichever profile it is in.
    pub fn device(&self) -> Result<DeviceInfo, Error> {
        let base = Client::new(None, self.profiles.dir(MAIN), "");
        Ok(DeviceInfo {
            install_id: base.installation()?.device_id,
            name: device_name(),
            platform: platform(),
            launcher_version: env!("CARGO_PKG_VERSION").into(),
        })
    }

    /// Forgets what is on screen, after the account or the server changed.
    pub fn reset(&mut self) {
        self.screens = Screens { section: self.screens.section, ..Default::default() };
        (self.action, self.sync, self.unread) = (None, None, None);
        (self.failure, self.sync_error, self.outcome, self.last_sync) = (None, None, None, None);
        (self.results, self.results_error) = (None, None);
        self.waiting.clear();
        self.next_results = Instant::now();
        self.unread_count = 0;
        self.was_signed_in = false;
        self.reporter.again(Instant::now());
        self.next_sync = Instant::now();
        self.next_unread = Instant::now();
    }

    pub fn say(&mut self, text: String, is_error: bool) {
        self.toast = Some((text, is_error));
    }
    pub fn take_toast(&mut self) -> Option<(String, bool)> {
        self.toast.take()
    }

    /// Where the game of whoever plays is, for a start without the interface.
    pub fn find_game(&mut self, config: &LauncherConfig, paths: &AppPaths) {
        self.game = GameFiles::find(config, paths, &self.profiles, &self.profile.id);
    }

    /// Call right before starting the game, so a sync in progress stops short of writing.
    pub fn game_starting(&self) {
        self.playing.store(true, Ordering::SeqCst);
    }
    pub fn is_playing(&self) -> bool {
        self.playing.load(Ordering::SeqCst)
    }

    /// What the game needs to register results, fill its own Rankings screen and show the account
    /// on the title screen. Without the library for it, the game is the offline one.
    /// The folders of whoever plays are given in any case.
    pub fn game_variables(&self, runtime: Option<&Path>) -> Vec<(String, String)> {
        let mut out = Vec::new();
        if let Some(game) = &self.game {
            let save = game.save().dir;
            let folders = [("PS3_SAVEDATA_ROOT", save.parent().map(Path::to_path_buf)), ("PS3_TROPHY_ROOT", Some(game.user_data.join("trophies")))];
            out.extend(folders.into_iter().filter_map(|(k, v)| Some((k.to_string(), v?.to_string_lossy().into_owned()))));
        }
        let library = if cfg!(target_os = "android") {
            Some(PathBuf::from("libsonic4launcher.so"))
        } else if cfg!(switch) {
            Some(PathBuf::from("built-in"))
        } else {
            let name = if cfg!(windows) { "sonic4_online.dll" } else { "libsonic4_online.so" };
            std::env::var_os("SONIC4_ONLINE_LIB")
                .map(PathBuf::from)
                .or_else(|| Some(runtime?.parent()?.join(name)))
                .filter(|p| p.is_file())
        };
        let Some(library) = library else { return out };
        let account = self.game.as_ref().is_none_or(GameFiles::has_account);
        out.extend([
            ("SONIC4_ONLINE_LIB", library.to_string_lossy().into_owned()),
            ("SONIC4_ONLINE_DIR", self.data_dir.to_string_lossy().into_owned()),
            ("SONIC4_ONLINE_AUTO", if self.settings.send_results && account { "1" } else { "0" }.to_string()),
            ("SONIC4_GAME_VERSION", env!("CARGO_PKG_VERSION").to_string()),
            ("SONIC4_ACCOUNTS_FILE", in_game::file(&self.data_dir).to_string_lossy().into_owned()),
        ]
        .map(|(k, v)| (k.to_string(), v)));
        // Without a server the title screen still says who plays and has the saved games.
        out.extend(self.client.server().filter(|_| account).map(|s| ("SONIC4_ONLINE_API".to_string(), s.to_string())));
        out
    }

    // ---- results ----

    pub fn sending(&self) -> bool {
        self.results.is_some()
    }

    pub fn send_results(&mut self, ctx: &egui::Context) {
        if self.results.is_none() && self.signed_in() {
            self.results_error = None;
            let (client, ctx) = (self.client.clone(), ctx.clone());
            self.results = Some(Task::spawn(move || ctx.request_repaint(), move |c| results::send_pending(&client, c)));
        }
    }

    /// The game sends its own results; this sends what it could not, once it has closed.
    fn tick_results(&mut self, ctx: &egui::Context, running: bool, log: &AppLogger) {
        use crate::i18n::tf;
        if let Some(answer) = self.results.as_ref().and_then(|t| t.poll()) {
            self.results = None;
            self.next_results = Instant::now() + RETRY_OFFLINE;
            match answer {
                Ok(answer) => {
                    log.info(LogCategory::Launcher, format!("online: {} result(s) registered", answer.results.len()));
                    self.say(tf("rank.sent", &[("n", &answer.results.len().to_string())]), false);
                    self.screens.rankings.changed();
                    self.screens.achievements.reload();
                    self.refresh_unread();
                }
                Err(e) => self.results_error = Some(e),
            }
            self.waiting = results::pending(&self.client);
        }
        let now = Instant::now();
        if self.results.is_none() && !running && now >= self.next_results {
            self.next_results = now + RETRY_OFFLINE;
            self.waiting = results::pending(&self.client);
            if !self.waiting.is_empty() {
                self.send_results(ctx);
            }
        }
        if !self.waiting.is_empty() {
            ctx.request_repaint_after(self.next_results.saturating_duration_since(now));
        }
    }

    // ---- actions ----

    /// Runs one change in the background. While it runs, `busy` is true and buttons are off.
    pub fn act<T: Send + 'static>(
        &mut self,
        ctx: &egui::Context,
        place: &'static str,
        work: impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static,
        done: impl FnOnce(&mut Online, T) + Send + 'static,
    ) {
        if self.busy() {
            return;
        }
        self.failure = None;
        let (client, ctx) = (self.client.clone(), ctx.clone());
        let task = Task::spawn(
            move || ctx.request_repaint(),
            move |cancel| {
                let value = work(&client, cancel)?;
                Ok(Box::new(move |online: &mut Online| done(online, value)) as Done)
            },
        );
        self.action = Some((place, task));
    }
    pub fn busy(&self) -> bool {
        self.action.is_some()
    }
    pub fn busy_at(&self, place: &str) -> bool {
        self.action.as_ref().is_some_and(|(p, _)| *p == place)
    }

    // ---- synchronisation ----

    pub fn syncing(&self) -> bool {
        self.sync.is_some()
    }

    pub fn synchronize(&mut self, ctx: &egui::Context, mode: Mode) {
        if self.sync.is_some() || !self.signed_in() {
            return;
        }
        let Some(game) = self.game.clone().filter(GameFiles::has_account) else { return };
        self.next_sync = Instant::now() + SYNC_EVERY;
        self.sync_error = None;
        let (client, playing, ctx) = (self.client.clone(), self.playing.clone(), ctx.clone());
        self.sync = Some(Task::spawn(
            move || ctx.request_repaint(),
            move |cancel| {
                let playing = || playing.load(Ordering::SeqCst);
                let (outcome, moved) = game.slots.synchronize(&client, cancel, mode, &playing)?;
                // The save is what matters; achievements go again next time if this fails.
                let achievements = client.sync_achievements(cancel, trophies::claims(&game.user_data)).ok();
                let mut brought = 0;
                if let Some(list) = &achievements {
                    cache::put(&client, cache::Scope::Private, "achievements", list);
                    // While it runs the game writes that file, and takes them over itself.
                    if !playing() {
                        brought = trophies::bring(&game.user_data, list).unwrap_or(0);
                    }
                }
                Ok(SyncResult { outcome, moved, brought, achievements })
            },
        ));
    }

    fn finish_sync(&mut self, result: Result<SyncResult, Error>, log: &AppLogger) {
        use crate::i18n::{t, tf};
        match result {
            Ok(result) => {
                if !matches!(result.outcome, Outcome::Conflict { .. }) {
                    self.last_sync = Some(chrono::Local::now());
                }
                if result.brought > 0 {
                    log.info(LogCategory::Launcher, format!("online: {} achievement(s) from other devices", result.brought));
                }
                if result.moved {
                    self.say(t("saves.moved"), false);
                }
                match &result.outcome {
                    Outcome::Uploaded(v) => log.info(LogCategory::Launcher, format!("online: save uploaded as revision {}", v.revision)),
                    Outcome::Downloaded(v) => {
                        log.info(LogCategory::Launcher, format!("online: save revision {} installed", v.revision));
                        let from = v.device_name.clone().unwrap_or_default();
                        self.say(tf("online.sync.downloaded", &[("device", &from)]), false);
                    }
                    Outcome::Conflict { .. } => self.say(t("online.sync.conflict_toast"), true),
                    _ => {}
                }
                if let Some(list) = result.achievements {
                    self.screens.achievements.set(list);
                }
                self.screens.progress_changed();
                self.outcome = Some(result.outcome);
            }
            Err(e) => {
                if matches!(e, Error::Offline(_)) {
                    self.next_sync = Instant::now() + RETRY_OFFLINE;
                }
                if let Error::Local(why) = &e {
                    log.warn(LogCategory::Launcher, format!("online: save not synchronised: {why}"));
                }
                self.sync_error = Some(e);
            }
        }
    }

    // ---- every frame ----

    pub fn tick(&mut self, ctx: &egui::Context, config: &LauncherConfig, paths: &AppPaths, running: bool, log: &AppLogger) {
        let was_running = self.playing.swap(running, Ordering::SeqCst);
        let now = Instant::now();
        if (running && now >= self.next_look) || was_running != running {
            self.next_look = now + LOOK_EVERY;
            if !self.busy() {
                self.follow_profile();
            }
        }
        self.find_game(config, paths);
        #[cfg(switch)]
        match self.claim {
            Claim::Settled => {}
            Claim::Ask => return,
            // Nothing to ask about without any progress.
            Claim::Look if self.profile.user_id.is_some() || self.game.as_ref().is_some_and(|g| g.save().exists()) => {
                self.claim = Claim::Ask;
                return;
            }
            Claim::Look => self.answer_claim(true),
        }

        if let Some(result) = self.action.as_ref().and_then(|(_, task)| task.poll()) {
            let place = self.action.take().map(|(p, _)| p).unwrap_or_default();
            match result {
                Ok(done) => done(self),
                Err(e) => self.fail(place, e),
            }
        }
        if let Some(result) = self.sync.as_ref().and_then(|t| t.poll()) {
            self.sync = None;
            self.finish_sync(result, log);
        }
        if let Some(result) = self.unread.as_ref().and_then(|t| t.poll()) {
            self.unread = None;
            if let Ok(count) = result {
                self.unread_count = count.unread;
            }
        }
        if !self.busy() {
            let ended = self.was_signed_in && !self.signed_in();
            if ended {
                self.session_ended();
            }
            self.was_signed_in = self.signed_in();
        }
        if !self.signed_in() {
            self.unread_count = 0;
            return;
        }

        if self.presence.as_ref().is_some_and(|t| match t.poll() {
            Some(answer) => {
                self.reporter.sent(answer.ok().map(|a| a.shared), now);
                true
            }
            None => false,
        }) {
            self.presence = None;
        }
        if !running && self.presence.is_none() {
            if let Some(update) = self.reporter.due(now) {
                let client = self.client.clone();
                self.presence = Some(Task::spawn(|| {}, move |c| client.send_presence(c, &update)));
            }
        }
        if was_running && !running {
            self.reporter.again(now);
            self.next_sync = now + Duration::from_secs(1); // the game may still be writing
            self.next_results = now + Duration::from_secs(1);
            // It may have registered results itself.
            self.screens.rankings.changed();
            self.screens.achievements.reload();
            ctx.request_repaint_after(Duration::from_secs(1));
        }
        self.tick_results(ctx, running, log);
        if self.settings.auto_sync && self.game.as_ref().is_some_and(GameFiles::has_account) && !running && !self.syncing() {
            if now >= self.next_sync {
                self.synchronize(ctx, Mode::Automatic);
            } else {
                ctx.request_repaint_after(self.next_sync - now);
            }
        }
        if self.unread.is_none() && now >= self.next_unread {
            self.next_unread = now + Duration::from_secs(5 * 60);
            let (client, ctx) = (self.client.clone(), ctx.clone());
            self.unread = Some(Task::spawn(move || ctx.request_repaint(), move |c| client.unread_count(c)));
        }
    }

    pub fn refresh_unread(&mut self) {
        self.next_unread = Instant::now();
    }

    /// Not by the player's choice: say why the account is gone from the screen.
    fn session_ended(&mut self) {
        self.reset();
        self.say(crate::i18n::t("online.error.signed_out"), true);
    }

    fn fail(&mut self, place: &'static str, error: Error) {
        if matches!(error, Error::SignedOut) {
            self.session_ended();
        }
        self.failure = Some((place, error));
    }
}

fn connect(settings: &Settings, dir: &Path) -> Client {
    let agent = format!("Sonic4RecompLauncher/{} ({})", env!("CARGO_PKG_VERSION"), std::env::consts::OS);
    Client::new(settings.address().as_deref(), dir.to_path_buf(), &agent)
}

pub fn platform() -> Platform {
    if cfg!(target_os = "android") {
        Platform::Android
    } else if cfg!(target_os = "windows") {
        Platform::Windows
    } else {
        Platform::Linux
    }
}

/// Names this device in the account. The player can change it; it never holds the user name.
pub fn device_name() -> String {
    let model = technical::device_model();
    let name = if model.is_empty() { std::env::consts::OS.to_string() } else { model };
    name.chars().take(40).collect()
}

#[cfg(test)]
mod tests {
    use sonic4_online_client::contracts::{achievements, save};

    /// The server's list is only IDs and grades; the game's own trophy file is the source.
    #[test]
    fn contract_matches_the_games_trophies() {
        assert_eq!(achievements::COMM_ID, crate::trophies::COMM_ID);
        let Some(trp) = std::env::var_os("SONIC4_TROPHY_TRP") else { return };
        let pack = crate::trophies::load_pack(std::path::Path::new(&trp), "en").unwrap();
        let game: Vec<_> = pack.trophies.iter().map(|t| (t.id, t.grade.key())).collect();
        let ours: Vec<_> = achievements::GRADES.iter().enumerate().map(|(i, g)| (i as u32, g.key())).collect();
        assert_eq!(game, ours);
    }

    #[test]
    fn save_format_is_the_one_the_game_writes() {
        let Some(path) = std::env::var_os("SONIC4_SDATA") else { return };
        save::parse(&std::fs::read(path).unwrap()).unwrap();
    }
}
