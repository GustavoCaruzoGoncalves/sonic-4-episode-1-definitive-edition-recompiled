use crate::catalog::InstalledGameRecord;
use crate::config::LauncherConfig;
use crate::hardware::HardwareReport;
use crate::i18n;
use crate::input::XInputPoller;
use crate::logging::{AppLogger, LogCategory};
use crate::online::Online;
use crate::platform::{self, PickEvent, PickKind};
use crate::paths::{AppPaths, DiscoveredToolchain};
use crate::runtime::RuntimeController;
use crate::ui::diagnostics_view::DiagLogTab;
use crate::ui::import_wizard::{ImportWizardState, WizardStep};
use crate::ui::{
    about, achievements, audio_input, diagnostics_view, games, graphics, home, import_wizard, online,
    layout, perf_overlay, settings, suggestions, theme, updates, welcome,
};
use crate::updater::UpdateController;
use eframe::egui::{
    self, Color32, ColorImage, CornerRadius, Stroke, TextureHandle,
};
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum NavTab {
    Home,
    ImportWizard,
    Graphics,
    PerfOverlay,
    AudioInput,
    Gameplay,
    Mods,
    Games,
    Achievements,
    Online,
    Diagnostics,
    About,
    Updates,
    /// The phone's list of the pages above.
    Settings,
    General,
}

pub struct ToastMessage {
    pub text: String,
    pub is_error: bool,
    pub expires_at: Instant,
}

pub struct LauncherApp {
    pub config: LauncherConfig,
    pub paths: AppPaths,
    pub toolchain: DiscoveredToolchain,
    pub hardware: HardwareReport,
    pub logger: AppLogger,
    pub runtime: RuntimeController,
    pub xinput: XInputPoller,
    pub icons: crate::ui::button_look::Icons,
    pub mods_page: crate::ui::mods::Page,

    pub active_tab: NavTab,
    pub wizard: ImportWizardState,
    pub diag_log_tab: DiagLogTab,
    pub confirm_remove_title: Option<String>,
    /// Graphics options that wait for the answer in `ui::switch_defaults`.
    #[cfg(switch)]
    pub pending_graphics: Option<crate::config::GraphicsConfig>,
    pub toast: Option<ToastMessage>,

    pub icon_texture: Option<TextureHandle>,
    pub pic1_texture: Option<TextureHandle>,
    artwork_loaded: bool,
    pub updates: UpdateController,
    pub achievements: achievements::AchievementsState,
    pub online: Online,
    pub suggestions: suggestions::Suggestions,
    /// Frames left before the game asked for starts, so that the screen says so first.
    pub launch_in: u8,
    /// Set by the thread that prepares the mods for the game asked for.
    pub preparing: Option<std::sync::Arc<std::sync::atomic::AtomicBool>>,
    #[cfg(not(switch))]
    pub auto: crate::auto_graphics::Store,
    pub overlay: crate::perf_overlay::Store,
    pub overlay_preview: Option<perf_overlay::Preview>,
    /// When the settings file was last written here or read, and when it was looked at.
    config_seen: std::cell::Cell<(Option<std::time::SystemTime>, Option<Instant>)>,
}

impl LauncherApp {
    pub fn new(cc: &eframe::CreationContext<'_>) -> Self {
        theme::apply_sonic_theme(&cc.egui_ctx);

        let default_paths = AppPaths::new(AppPaths::default_data_root());
        let _ = default_paths.ensure_base_dirs();

        let (config, load_warn) = LauncherConfig::load_or_default(&default_paths.config_file());
        let mut config = config;
        if let Some(lang) = config.language.as_deref() {
            i18n::set_language(lang);
        } else {
            let detected = i18n::detect_os_language();
            i18n::set_language(&detected);
            config.language = Some(detected);
        }
        #[cfg(switch)]
        if config.installed_games.is_empty() {
            if let Some(record) = platform::switch::adopt_installation(&default_paths.data_root) {
                config.selected_title_id = record.title_id.clone();
                config.installed_games.insert(record.title_id.clone(), record);
            }
        }
        let paths = config.effective_paths();
        let _ = paths.ensure_base_dirs();
        crate::recomp_channel::start();
        if platform::hosted_by_recomplauncher() {
            crate::mods::accept_new(&paths.data_root);
        }
        // The game writes what its options screen changes into the folder it runs from.
        let changed = |p: &AppPaths| std::fs::metadata(p.config_file()).and_then(|m| m.modified()).ok();
        if changed(&paths) > changed(&default_paths) {
            let (saved, damaged) = LauncherConfig::load_or_default(&paths.config_file());
            if damaged.is_none() {
                crate::game_menu::take_over(&mut config, saved);
            }
        }

        let logger = AppLogger::new(paths.launcher_logs_dir());
        logger.info(
            LogCategory::Launcher,
            crate::i18n::tf("app.started", &[("ver", env!("CARGO_PKG_VERSION"))]),
        );
        if let Some(warn) = load_warn {
            logger.warn(LogCategory::Launcher, warn);
        }

        let toolchain = DiscoveredToolchain::discover();
        logger.info(
            LogCategory::Launcher,
            crate::i18n::tf(
                "app.log_runtime",
                &[
                    (
                        "found",
                        if toolchain.promoted_runtime_exe.is_some() {
                            "true"
                        } else {
                            "false"
                        },
                    ),
                    (
                        "mode",
                        &if toolchain.bundled_mode {
                            crate::i18n::t("app.mode_bundled")
                        } else {
                            crate::i18n::t("app.mode_dev")
                        },
                    ),
                    ("ver", sonic4_prep::VERSION),
                ],
            ),
        );

        let hardware = HardwareReport::detect();
        logger.info(
            LogCategory::Launcher,
            crate::i18n::tf(
                "app.log_hardware",
                &[
                    ("gpu", &hardware.primary_gpu_name()),
                    ("vk", &hardware.vulkan_status),
                    ("res", &hardware.display_resolution),
                ],
            ),
        );

        let install_dir = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(|d| d.to_path_buf()))
            .unwrap_or_else(|| std::path::PathBuf::from("."));
        let updates =
            UpdateController::new(paths.launcher_updates_dir(), install_dir, &config.update);

        let online = Online::new(&paths);
        let suggestions = suggestions::Suggestions::load(paths.config_dir().join("suggestions.json"));
        let overlay = crate::perf_overlay::Store::load(&paths.perf_overlay_file());

        #[cfg(not(switch))]
        let auto = crate::auto_graphics::Store::load(
            &paths,
            crate::device::Device::detect(&hardware, &config.global_graphics.vulkan_device_override),
        );

        let mut app = Self {
            config,
            paths,
            toolchain,
            hardware,
            logger,
            runtime: RuntimeController::new(),
            xinput: XInputPoller::new(),
            icons: Default::default(),
            mods_page: Default::default(),
            active_tab: NavTab::Home,
            wizard: ImportWizardState::default(),
            diag_log_tab: DiagLogTab::All,
            confirm_remove_title: None,
            #[cfg(switch)]
            pending_graphics: None,
            toast: None,
            icon_texture: None,
            pic1_texture: None,
            artwork_loaded: false,
            updates,
            achievements: achievements::AchievementsState::default(),
            online,
            suggestions,
            launch_in: 0,
            preparing: None,
            #[cfg(not(switch))]
            auto,
            overlay,
            overlay_preview: None,
            config_seen: Default::default(),
        };
        app.reload_game_artwork(&cc.egui_ctx);
        app.save_config();
        app
    }

    pub fn selected_game_record(&self) -> Option<&InstalledGameRecord> {
        self.config
            .installed_games
            .get(&self.config.selected_title_id)
    }

    /// Everything that belongs to a game (saves, art, accounts) follows the selected one.
    pub fn select_game(&mut self, ctx: &egui::Context, title_id: &str) {
        if self.config.selected_title_id == title_id || !self.config.installed_games.contains_key(title_id) {
            return;
        }
        self.config.selected_title_id = title_id.to_string();
        self.save_config();
        self.reload_game_artwork(ctx);
    }

    /// The archive of the selected game.
    pub fn selected_cpk(&self) -> Option<PathBuf> {
        let r = self.selected_game_record()?;
        Some(Path::new(&r.state_dir).join("dev_hdd0/game").join(&r.title_id).join("USRDIR/data.cpk"))
    }

    pub fn save_config(&self) {
        let default_cfg = AppPaths::new(AppPaths::default_data_root()).config_file();
        if let Err(e) = self.config.save_atomic(&default_cfg) {
            self.logger.error(LogCategory::Launcher, e);
        }
        let eff_cfg = self.paths.config_file();
        if eff_cfg != default_cfg {
            let _ = self.config.save_atomic(&eff_cfg);
        }
        self.config_seen.set((self.config_time(), Some(Instant::now())));
    }

    fn config_time(&self) -> Option<std::time::SystemTime> {
        std::fs::metadata(self.paths.config_file()).and_then(|m| m.modified()).ok()
    }

    /// Takes over what the options screen inside the game changed.
    fn follow_the_game(&mut self) {
        let (seen, looked) = self.config_seen.get();
        if looked.is_some_and(|t| t.elapsed() < Duration::from_millis(400)) {
            return;
        }
        let now = self.config_time();
        self.config_seen.set((now, Some(Instant::now())));
        if now.is_none() || now == seen {
            return;
        }
        let (saved, damaged) = LauncherConfig::load_or_default(&self.paths.config_file());
        if damaged.is_some() {
            return;
        }
        crate::game_menu::take_over(&mut self.config, saved);
        #[cfg(switch)]
        {
            self.pending_graphics = None;
        }
        self.save_config();
    }

    /// The options screen inside the game. Without it the game still runs, only without that entry.
    fn write_game_menu(&self) {
        crate::game_menu::prepare(
            &self.paths,
            &self.config,
            &self.hardware,
            &self.runtime,
            #[cfg(not(switch))]
            &self.auto,
            &self.logger,
        );
    }

    pub fn show_toast(&mut self, text: &str, is_error: bool) {
        self.toast = Some(ToastMessage {
            text: text.to_string(),
            is_error,
            expires_at: Instant::now() + Duration::from_secs(5),
        });
    }

    pub fn reload_game_artwork(&mut self, ctx: &egui::Context) {
        self.artwork_loaded = true;
        self.icon_texture = None;
        self.pic1_texture = None;

        let Some(rec) = self.selected_game_record().cloned() else {
            return;
        };
        if let Some(ref icon_p) = rec.icon_path {
            self.icon_texture = load_png_texture(ctx, "sonic4_icon0", Path::new(icon_p));
        }
        if let Some(ref pic1_p) = rec.pic1_path {
            self.pic1_texture = load_png_texture(ctx, "sonic4_pic1", Path::new(pic1_p));
        }
    }

    /// The game runs or is about to: nothing here should take processor time from it.
    pub fn game_has_the_machine(&self) -> bool {
        self.launch_in > 0 || self.runtime.is_running()
    }

    /// Asks for the game: preparing its texts can take seconds the first time.
    pub fn request_launch(&mut self) {
        self.launch_in = 3;
        let done = std::sync::Arc::default();
        let beta = self.config.global_input.gameplay.beta_levels;
        let ahead = self.selected_game_record().is_some_and(|r| {
            crate::runtime::prepare_ahead(r, beta, &self.paths, &self.logger, std::sync::Arc::clone(&done))
        });
        if ahead {
            // Where the button says how far it is.
            self.go_to(NavTab::Home);
            self.preparing = Some(done);
        }
    }

    fn launch_selected_game(&mut self) {
        let Some(rec) = self.selected_game_record().cloned() else {
            self.show_toast(&i18n::t("toast.need_import"), true);
            return;
        };
        self.online.game_starting();
        self.follow_the_game();
        self.write_game_menu();
        if let Err(e) = self.online.describe_to_game(&self.config, &self.paths) {
            self.logger.warn(LogCategory::Launcher, format!("online: no accounts in the game: {e}"));
        }
        #[cfg(switch)]
        self.runtime.set_extra(self.online.game_variables(None));
        #[cfg(not(switch))]
        {
            let mut variables = crate::auto_graphics::play_variables(
                &self.config.global_graphics,
                &self.auto.device,
                &self.paths,
            );
            variables.extend(self.online.game_variables(self.toolchain.promoted_runtime_exe.as_deref()));
            self.runtime.set_extra(variables);
        }
        let mut achievements = self.config.achievements.clone();
        let user_data = self.online.game.as_ref().map(|g| g.user_data.clone());
        achievements.notifications &= !crate::recomp_channel::game_starts(&rec, &self.config, user_data);
        match self.runtime.launch_game(
            &rec,
            &self.config.global_graphics,
            &self.config.global_audio,
            &self.config.global_input,
            &self.config.linux_overlay,
            &achievements,
            &self.paths,
            &self.toolchain,
            &self.logger,
        ) {
            Ok(_) => {
                #[cfg(not(switch))]
                self.auto.play_started(&self.paths);
                if let Some(warning) = self.runtime.take_notice() {
                    self.show_toast(&warning, true);
                }
            }
            Err(err) => {
                self.logger.error(LogCategory::Runtime, err.clone());
                self.show_toast(&err, true);
            }
        }
    }

    #[cfg(not(switch))]
    pub fn graphics_capabilities(&self) -> crate::graphics_options::Capabilities {
        let gpu = self.hardware.active_vulkan_gpu(&self.config.global_graphics.vulkan_device_override).cloned();
        let facts = self.runtime.renderer_facts(&self.paths);
        crate::graphics_options::Capabilities::new(
            gpu,
            crate::graphics_options::Session::parse(facts.iter().map(String::as_str)),
        )
    }

    /// Starts measuring this machine. The game opens by itself, a few times.
    #[cfg(not(switch))]
    pub fn optimize_graphics(&mut self) {
        if self.selected_game_record().is_none() {
            self.show_toast(&i18n::t("toast.need_import"), true);
            return;
        }
        if self.game_has_the_machine() {
            return;
        }
        let g = &mut self.config.global_graphics;
        if g.auto_mode == crate::auto_graphics::AutoMode::Manual {
            g.auto_mode = crate::auto_graphics::AutoMode::Auto;
        }
        // The driver or the screen may have changed since the launcher opened.
        self.auto.device = crate::device::Device::detect(&self.hardware, &g.vulkan_device_override);
        let caps = self.graphics_capabilities();
        self.auto.start(&self.config.global_graphics, &caps);
    }

    #[cfg(not(switch))]
    fn tick_auto_graphics(&mut self) {
        use crate::auto_graphics::{self as auto, Action};
        let running = self.runtime.is_running();
        match self.auto.tick(&mut self.config.global_graphics, &self.paths, running) {
            Action::None => {}
            Action::Launch { rung, warm_up } => {
                if let Err(e) = self.launch_benchmark(rung, warm_up) {
                    self.auto.cancel(&self.paths);
                    self.logger.error(LogCategory::Runtime, e.clone());
                    self.show_toast(&e, true);
                }
            }
            Action::Finished { rung, .. } => {
                self.save_config();
                let g = &self.config.global_graphics;
                let _ = crate::graphics_options::write_live(&self.paths.live_graphics_file(), g);
                self.logger.info(LogCategory::Runtime, format!("automatic graphics: {}", rung.text()));
                self.show_toast(&i18n::tf("auto.done", &[("res", &rung.text())]), false);
            }
            Action::Failed => {
                self.logger.warn(LogCategory::Runtime, auto::bench_report(&self.paths).display().to_string());
                self.show_toast(&i18n::t("auto.failed"), true);
            }
        }
    }

    #[cfg(not(switch))]
    fn launch_benchmark(&mut self, rung: crate::auto_graphics::Rung, warm_up: bool) -> Result<(), String> {
        let rec = self.selected_game_record().cloned().ok_or_else(|| i18n::t("toast.need_import"))?;
        let c = &self.config;
        let run = crate::auto_graphics::bench_launch(
            &c.global_graphics, &c.global_audio, &c.global_input, rung, warm_up, &self.auto.device, &self.paths,
            &rec.title_id,
        )
        .map_err(|e| i18n::tf("pipeline.error", &[("err", &e.to_string())]))?;
        self.online.game_starting();
        self.runtime.set_extra(run.variables);
        self.runtime.launch_game(
            &rec, &run.graphics, &run.audio, &run.input, &c.linux_overlay, &c.achievements, &self.paths,
            &self.toolchain, &self.logger,
        )?;
        self.auto.run_started(&self.paths, rung, warm_up);
        Ok(())
    }

    /// The console could not be handed over: the launcher goes on as before.
    #[cfg(switch)]
    pub fn launch_failed(&mut self) {
        let _ = std::fs::remove_file(self.paths.data_root.join("launcher_session.txt"));
    }

    pub fn stop_running_game(&mut self) {
        #[cfg(not(switch))]
        self.auto.cancel(&self.paths);
        match self.runtime.stop_game(&self.logger) {
            Ok(_) => self.show_toast(&i18n::t("toast.stopped"), false),
            Err(e) => self.show_toast(&e, true),
        }
    }

    fn handle_dropped_files(&mut self, ctx: &egui::Context) {
        let dropped: Vec<_> = ctx.input(|i| i.raw.dropped_files.clone());
        for file in dropped {
            {
                let path = file.path().to_path_buf();
                let ext = path
                    .extension()
                    .and_then(|e| e.to_str())
                    .unwrap_or("")
                    .to_ascii_lowercase();
                if ext == "zip" {
                    self.wizard.set_zip(path);
                    self.active_tab = NavTab::ImportWizard;
                    self.show_toast(&i18n::t("import.drop_zip"), false);
                } else if ext == "rap" {
                    self.wizard.set_rap(path);
                    self.wizard.step = Some(WizardStep::SelectRap);
                    self.active_tab = NavTab::ImportWizard;
                    self.show_toast(&i18n::t("import.drop_rap"), false);
                } else if ext == "pkg" {
                    self.wizard.set_source(path);
                    self.wizard.step = Some(WizardStep::SelectGame);
                    self.active_tab = NavTab::ImportWizard;
                    self.show_toast(&i18n::t("import.drop_pkg"), false);
                }
            }
        }
    }

    fn handle_keyboard_shortcuts(&mut self, ctx: &egui::Context) {
        if self.overlay.capturing && self.active_tab == NavTab::PerfOverlay {
            return; // the next key becomes the overlay's shortcut
        }
        self.overlay.capturing = false;
        ctx.input(|i| {
            if i.modifiers.alt {
                if i.key_pressed(egui::Key::Num1) {
                    self.active_tab = NavTab::Home;
                } else if i.key_pressed(egui::Key::Num2) {
                    self.active_tab = NavTab::ImportWizard;
                } else if i.key_pressed(egui::Key::Num3) {
                    self.active_tab = NavTab::Graphics;
                } else if i.key_pressed(egui::Key::Num4) {
                    self.active_tab = NavTab::AudioInput;
                } else if i.key_pressed(egui::Key::Num5) {
                    self.active_tab = NavTab::Games;
                } else if i.key_pressed(egui::Key::Num6) {
                    self.active_tab = NavTab::Achievements;
                } else if i.key_pressed(egui::Key::Num7) {
                    self.active_tab = NavTab::Diagnostics;
                } else if i.key_pressed(egui::Key::Num8) {
                    self.active_tab = NavTab::About;
                } else if i.key_pressed(egui::Key::Num9) {
                    self.active_tab = NavTab::Updates;
                }
            }
        });
    }
}

impl LauncherApp {
    /// Android back, or B on the Switch: close what is open, then return to Home, then leave the app.
    #[cfg(any(target_os = "android", switch))]
    fn handle_back(&mut self, ctx: &egui::Context) {
        let key = ctx.input(|i| i.key_pressed(egui::Key::BrowserBack));
        if !key && !platform::host::take_back() {
            return;
        }
        #[cfg(switch)]
        if self.pending_graphics.take().is_some() {
            return;
        }
        #[cfg(switch)]
        if crate::ui::pad_nav::back() {
            return;
        }
        // The list of settings is always beside its pages here: back leaves them all.
        #[cfg(switch)]
        if self.active_tab.area() == NavTab::Settings && self.confirm_remove_title.is_none() {
            self.go_to(NavTab::Home);
            return;
        }
        if self.confirm_remove_title.is_some() {
            self.confirm_remove_title = None;
        } else if crate::ui::graphics::close_question(ctx) {
        } else if self.active_tab == NavTab::Online && self.online.screens.viewing.is_some() {
            self.online.screens.viewing = None;
        } else if let Some(parent) = self.active_tab.parent().filter(|_| self.config.first_launch_completed) {
            self.go_to(parent);
        } else {
            platform::host::move_to_background();
        }
    }

    fn handle_pick_events(&mut self, ctx: &egui::Context) {
        for event in platform::take_pick_events() {
            match event {
                PickEvent::Failed(_, err) => self.show_toast(&err, true),
                PickEvent::Picked(PickKind::GameZip, path) => self.wizard.set_zip(path),
                PickEvent::Picked(PickKind::GamePkg, path) => self.wizard.set_source(path),
                PickEvent::Picked(PickKind::RapLicense, path) => self.wizard.set_rap(path),
                PickEvent::Picked(PickKind::ReplaceRap, path) => {
                    let title_id = self.config.selected_title_id.clone();
                    games::replace_rap(self, &title_id, &path);
                }
                PickEvent::Picked(PickKind::Prototype, path) => {
                    crate::beta_levels::start_import(path, self.paths.data_root.clone(), self.logger.clone())
                }
                PickEvent::Picked(PickKind::Mod, path) => {
                    crate::mods::start_install(path, self.paths.data_root.clone(), self.logger.clone())
                }
                PickEvent::Picked(PickKind::PhoneApp, path) => {
                    crate::phone_textures::start_import(path, self.paths.data_root.clone(), self.logger.clone())
                }
                PickEvent::Picked(PickKind::ClassicApp, path) => {
                    crate::classic_sonic::start_import(path, self.paths.data_root.clone(), self.logger.clone())
                }
                PickEvent::Picked(PickKind::DataDir, dir) => games::change_data_dir(self, dir),
                PickEvent::Picked(PickKind::DiagnosticsZip, dest) => {
                    diagnostics_view::export_to(self, &dest)
                }
            }
            ctx.request_repaint();
        }
    }

    fn page(&mut self, ui: &mut egui::Ui) {
        match self.active_tab {
            NavTab::Home => home::render_home(self, ui),
            NavTab::ImportWizard => import_wizard::render_import_wizard(self, ui),
            NavTab::Graphics => graphics::render_graphics(self, ui),
            NavTab::PerfOverlay => perf_overlay::render_perf_overlay(self, ui),
            NavTab::AudioInput => audio_input::render_audio_input(self, ui),
            NavTab::Gameplay => crate::ui::gameplay::render(self, ui),
            NavTab::Mods => crate::ui::mods::render(self, ui),
            NavTab::Games => games::render_games(self, ui),
            NavTab::Achievements => achievements::render_achievements(self, ui),
            NavTab::Online => online::render_online(self, ui),
            NavTab::Diagnostics => diagnostics_view::render_diagnostics(self, ui),
            NavTab::Updates => updates::render_updates(self, ui),
            NavTab::About => about::render_about(ui),
            NavTab::Settings => settings::render_list(self, ui),
            NavTab::General => settings::render_general(self, ui),
        }
    }

    /// The page in a scroll area, at a width that is comfortable to read.
    fn render_active_tab(&mut self, ui: &mut egui::Ui, mobile: bool) {
        let tab = self.active_tab;
        let in_settings = tab.area() == NavTab::Settings;
        if !mobile && in_settings {
            egui::Panel::left("sonic4_settings")
                .resizable(false)
                .show_separator_line(false)
                .exact_size(232.0)
                .frame(egui::Frame::NONE.inner_margin(egui::Margin { left: 20, right: 8, top: 22, bottom: 12 }))
                .show(ui, |ui| layout::scroll_area().id_salt("settings_list").show(ui, |ui| settings::side_list(self, ui)));
        }
        if tab == NavTab::Home {
            home::background(ui, ui.max_rect(), self.game_has_the_machine());
        }
        let limit = match tab {
            NavTab::Home => 1720.0,
            _ if in_settings => 860.0,
            _ => 1040.0,
        };
        let side = if mobile { 16.0 } else { 28.0 };
        // Each online section starts at its own top.
        let section = (tab == NavTab::Online).then(|| (self.online.screens.section as u8, self.online.signed_in()));
        layout::scroll_area().id_salt(("page", tab as u8, section)).auto_shrink([false, false]).show(ui, |ui| {
            let room = ui.available_width() - 2.0 * side;
            let width = room.min(limit);
            // Settings stay next to their list; other pages are centred.
            let left = if in_settings { side } else { side + (room - width) * 0.5 };
            let top = if mobile { 14.0 } else { 22.0 };
            let origin = ui.cursor().min + egui::vec2(left, top);
            let height = (ui.available_height() - 2.0 * top).max(0.0);
            let rect = egui::Rect::from_min_size(origin, egui::vec2(width, height));
            let mut child = ui.new_child(egui::UiBuilder::new().max_rect(rect).layout(egui::Layout::top_down(egui::Align::Min)));
            #[cfg(switch)]
            if self.config.first_launch_completed {
                crate::ui::pad_nav::claim_first(ui.ctx());
            }
            self.page(&mut child);
            let used = child.min_rect().height().max(1.0);
            ui.allocate_space(egui::vec2(ui.available_width(), used + 2.0 * top));
            #[cfg(switch)]
            crate::ui::pad_nav::follow(ui);
        });
    }

    fn render_drop_overlay(ctx: &egui::Context) {
        if ctx.input(|i| i.raw.hovered_files.is_empty()) {
            return;
        }
        let screen = ctx.content_rect();
        let painter = ctx.layer_painter(egui::LayerId::new(
            egui::Order::Foreground,
            egui::Id::unique("dnd_overlay"),
        ));
        painter.rect_filled(
            screen,
            CornerRadius::ZERO,
            Color32::from_rgba_unmultiplied(7, 16, 40, 210),
        );
        painter.rect_stroke(
            screen.shrink(24.0),
            CornerRadius::same(16),
            Stroke::new(2.5_f32, theme::RING_GOLD),
            egui::StrokeKind::Middle,
        );
        painter.text(
            screen.center(),
            egui::Align2::CENTER_CENTER,
            i18n::t("app.drop"),
            egui::FontId::proportional(24.0),
            Color32::WHITE,
        );
    }

}

impl eframe::App for LauncherApp {
    fn clear_color(&self, _visuals: &egui::Visuals) -> [f32; 4] {
        theme::BG_DEEP.to_normalized_gamma_f32()
    }

    #[cfg(target_os = "android")]
    fn raw_input_hook(&mut self, ctx: &egui::Context, raw: &mut egui::RawInput) {
        raw.safe_area_insets = Some(platform::android::safe_area(ctx.pixels_per_point()));
    }

    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let ctx = &ui.ctx().clone();
        if !self.artwork_loaded {
            self.reload_game_artwork(ctx);
        }

        if self.preparing.as_ref().is_some_and(|done| done.load(std::sync::atomic::Ordering::Acquire)) {
            self.preparing = None;
        }
        if self.preparing.is_some() {
            ctx.request_repaint_after(Duration::from_millis(200));
        } else if self.launch_in > 0 {
            self.launch_in -= 1;
            if self.launch_in == 0 {
                self.launch_selected_game();
            }
            ctx.request_repaint();
        }

        self.handle_dropped_files(ctx);
        self.handle_pick_events(ctx);
        self.handle_keyboard_shortcuts(ctx);
        #[cfg(any(target_os = "android", switch))]
        {
            self.handle_back(ctx);
            self.runtime.refresh(&self.paths, &self.logger);
            platform::host::set_controller_probe(
                self.active_tab == NavTab::AudioInput && self.config.first_launch_completed,
            );
        }

        #[cfg(switch)]
        {
            crate::ui::pad_nav::before(self, ctx);
            if let Some(why) = platform::switch::take_failure() {
                self.logger.error(LogCategory::Runtime, why.clone());
                self.show_toast(&why, true);
            }
        }

        #[cfg(not(switch))]
        self.tick_auto_graphics();

        // Keep UI fresh while game is running
        if self.runtime.is_running() {
            ctx.request_repaint_after(Duration::from_millis(350));
        }

        // The player can switch the overlay in the game.
        self.overlay.poll(&self.paths.perf_overlay_file());
        if self.active_tab == NavTab::PerfOverlay {
            ctx.request_repaint_after(Duration::from_millis(500));
        }

        let running = self.runtime.is_running();
        self.follow_the_game();
        self.online.tick(ctx, &self.config, &self.paths, running, &self.logger);
        if let Some((text, is_error)) = self.online.take_toast() {
            self.show_toast(&text, is_error);
        }
        if let Some((text, is_error)) = self.updates.take_toast() {
            self.show_toast(&text, is_error);
        }
        if self.updates.exit_requested() {
            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
        }

        let safe = ctx.content_rect();
        let mobile = safe.width() < layout::COMPACT_WIDTH;

        // Colour behind the status and gesture bars. egui's root ui covers them too, so the
        // launcher is laid out in a child limited to the safe area.
        let full = ctx.viewport_rect();
        if full != safe {
            let painter = ctx.layer_painter(egui::LayerId::background()).with_clip_rect(full);
            painter.rect_filled(full, CornerRadius::ZERO, theme::BG_DEEP);
            if self.config.first_launch_completed {
                painter.rect_filled(full.with_max_y(safe.top()), CornerRadius::ZERO, theme::BG_BAR);
                if mobile {
                    painter.rect_filled(full.with_min_y(safe.bottom()), CornerRadius::ZERO, theme::BG_BAR);
                }
            }
        }
        let ui = &mut ui.new_child(egui::UiBuilder::new().max_rect(safe));

        #[cfg(switch)]
        crate::ui::pad_nav::hint_bar(self, ui);

        // First-launch welcome experience
        if !self.config.first_launch_completed {
            egui::CentralPanel::default()
                .frame(
                    egui::Frame::NONE
                        .fill(theme::BG_DEEP)
                        .inner_margin(if mobile { 14 } else { 24 }),
                )
                .show(ui, |ui| {
                    layout::scroll_area().show(ui, |ui| {
                        #[cfg(switch)]
                        crate::ui::pad_nav::claim_first(ui.ctx());
                        welcome::render_welcome(self, ui);
                        #[cfg(switch)]
                        crate::ui::pad_nav::follow(ui);
                    });
                });
            #[cfg(switch)]
            {
                crate::ui::switch_user::dialog(self, ui);
                crate::ui::pad_nav::mark(ctx);
            }
            return;
        }

        if !mobile && self.active_tab == NavTab::Settings {
            self.active_tab = NavTab::Games; // the list is beside the page here
        }
        if mobile {
            self.render_phone_bar(ui);
            self.render_bottom_bar(ui);
        } else {
            self.render_top_bar(ui);
        }

        self.updates.tick(&self.config.update, &self.logger);
        let update_snap = self.updates.snapshot();
        if matches!(
            update_snap.status,
            crate::updater::UpdateStatus::Checking
                | crate::updater::UpdateStatus::Downloading
                | crate::updater::UpdateStatus::Verifying
                | crate::updater::UpdateStatus::Installing
        ) {
            ctx.request_repaint_after(Duration::from_millis(200));
        }

        // Main Content Area
        egui::CentralPanel::default()
            .frame(egui::Frame::NONE.fill(theme::BG_DEEP))
            .show(ui, |ui| self.render_active_tab(ui, mobile));

        self.render_suggestion(ctx, mobile);
        Self::render_drop_overlay(ctx);
        self.render_toast(ctx, mobile);
        #[cfg(switch)]
        {
            crate::ui::file_browser::show(ctx);
            crate::ui::switch_user::dialog(self, ui);
            crate::ui::pad_nav::link_window(ctx);
            crate::ui::pad_nav::mark(ctx);
        }
    }
}

fn load_png_texture(ctx: &egui::Context, name: &str, path: &Path) -> Option<TextureHandle> {
    let bytes = std::fs::read(path).ok()?;
    let img = image::load_from_memory(&bytes).ok()?.to_rgba8();
    let size = [img.width() as usize, img.height() as usize];
    let color_image = ColorImage::from_rgba_unmultiplied(size, img.as_raw());
    Some(ctx.load_texture(name, color_image, egui::TextureOptions::LINEAR))
}
