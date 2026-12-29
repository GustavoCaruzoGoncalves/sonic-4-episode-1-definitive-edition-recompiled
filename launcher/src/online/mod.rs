//! The online platform inside the launcher: one client, its settings and background syncs.
//! Everything here is optional; without a server or a connection the launcher works as before.

pub mod technical;

use crate::config::LauncherConfig;
use crate::logging::{AppLogger, LogCategory};
use crate::paths::AppPaths;
use crate::platform::prepared;
use crate::ui::online::Screens;
use eframe::egui;
use serde::{Deserialize, Serialize};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::sync::{self, LocalSave, Mode, Outcome};
use sonic4_online_client::task::{Cancel, Task};
use sonic4_online_client::{cache, files, results, Client, Error};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

const SAVE_FOLDER: &str = "dev_hdd0/home/00000001/savedata/NPEB00153_0";
const SYNC_EVERY: Duration = Duration::from_secs(15 * 60);
const RETRY_OFFLINE: Duration = Duration::from_secs(90);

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

/// Where the selected installation keeps its save and trophies. None when no game is installed.
#[derive(Clone)]
pub struct GameFiles {
    pub prepared: PathBuf,
    pub save_dir: PathBuf,
    pub backups: PathBuf,
}

impl GameFiles {
    fn find(config: &LauncherConfig, paths: &AppPaths) -> Option<Self> {
        let record = config.installed_games.get(&config.selected_title_id)?;
        let prepared = PathBuf::from(&record.prepared_dir);
        // `PS3_GAMEDATA_ROOT` of every runtime (android_sdl_main.cpp, runtime.rs).
        let root = prepared::state_dir(&prepared).join("gamedata");
        Some(Self { save_dir: root.join(SAVE_FOLDER), backups: paths.backups_dir().join("Online"), prepared })
    }
    pub fn save(&self) -> LocalSave {
        LocalSave { dir: self.save_dir.clone(), backups: self.backups.clone() }
    }
}

/// Runs on the interface thread when a background call succeeds.
type Done = Box<dyn FnOnce(&mut Online) + Send>;

pub struct SyncResult {
    outcome: Outcome,
    achievements: Option<AchievementList>,
}

pub struct Online {
    pub client: Arc<Client>,
    pub settings: Settings,
    settings_file: PathBuf,
    data_dir: PathBuf,
    pub game: Option<GameFiles>,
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
        Self {
            client: Arc::new(connect(&settings, &data_dir)),
            settings,
            settings_file,
            data_dir,
            game: None,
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
        self.client = Arc::new(connect(&self.settings, &self.data_dir));
        self.reset();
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
        self.next_sync = Instant::now();
        self.next_unread = Instant::now();
    }

    pub fn say(&mut self, text: String, is_error: bool) {
        self.toast = Some((text, is_error));
    }
    pub fn take_toast(&mut self) -> Option<(String, bool)> {
        self.toast.take()
    }

    /// Call right before starting the game, so a sync in progress stops short of writing.
    pub fn game_starting(&self) {
        self.playing.store(true, Ordering::SeqCst);
    }
    pub fn is_playing(&self) -> bool {
        self.playing.load(Ordering::SeqCst)
    }

    /// What the game needs to register results and fill its own Rankings screen. Empty when
    /// this build has no server or no library for it: the game is then the offline one.
    pub fn game_variables(&self, runtime: Option<&Path>) -> Vec<(String, String)> {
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
        let (Some(library), Some(server)) = (library, self.client.server()) else { return Vec::new() };
        [
            ("SONIC4_ONLINE_LIB", library.to_string_lossy().into_owned()),
            ("SONIC4_ONLINE_DIR", self.data_dir.to_string_lossy().into_owned()),
            ("SONIC4_ONLINE_API", server.to_string()),
            ("SONIC4_ONLINE_AUTO", if self.settings.send_results { "1" } else { "0" }.to_string()),
            ("SONIC4_GAME_VERSION", env!("CARGO_PKG_VERSION").to_string()),
        ]
        .map(|(k, v)| (k.to_string(), v))
        .to_vec()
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
        let Some(game) = self.game.clone() else { return };
        self.next_sync = Instant::now() + SYNC_EVERY;
        self.sync_error = None;
        let (client, playing, ctx) = (self.client.clone(), self.playing.clone(), ctx.clone());
        self.sync = Some(Task::spawn(
            move || ctx.request_repaint(),
            move |cancel| {
                let playing = || playing.load(Ordering::SeqCst);
                let outcome = sync::synchronize(&client, cancel, &game.save(), mode, &playing)?;
                let data = prepared::state_dir(&game.prepared).join("gamedata");
                let unlocks = sonic4_online_client::trophies::claims(&data);
                // The save is what matters; achievements go again next time if this fails.
                let achievements = client.sync_achievements(cancel, unlocks).ok();
                if let Some(list) = &achievements {
                    cache::put(&client, cache::Scope::Private, "achievements", list);
                    // Earned on another device: the game must not give them again. It writes the same file while it runs.
                    if !playing() {
                        let _ = sonic4_online_client::trophies::bring(&data, list);
                    }
                }
                Ok(SyncResult { outcome, achievements })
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
        self.game = GameFiles::find(config, paths);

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

        let now = Instant::now();
        if was_running && !running {
            self.next_sync = now + Duration::from_secs(1); // the game may still be writing
            self.next_results = now + Duration::from_secs(1);
            // It may have registered results itself.
            self.screens.rankings.changed();
            self.screens.achievements.reload();
            ctx.request_repaint_after(Duration::from_secs(1));
        }
        self.tick_results(ctx, running, log);
        if self.settings.auto_sync && self.game.is_some() && !running && !self.syncing() {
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
