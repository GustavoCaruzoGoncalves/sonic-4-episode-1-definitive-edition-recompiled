use crate::app::LauncherApp;
use crate::i18n;
use crate::retroachievements::{self, RaGameStatus, RaSession, RaSnapshot};
use crate::trophies::{self, TrophyDef, TrophyGrade, TrophyPack, TrophyProgress};
use crate::ui::{icons, layout, theme};
use eframe::egui::{self, Color32, ColorImage, Rect, RichText, TextureHandle, Vec2};
use std::collections::BTreeMap;
use std::path::PathBuf;
use std::sync::mpsc::{self, Receiver};
use std::sync::Arc;
use std::thread;
use std::time::{Duration, Instant};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AchievementFilter {
    All,
    Unlocked,
    Locked,
    Bronze,
    Silver,
    Gold,
    Platinum,
}

enum RaJobResult {
    Login(Result<RaSession, String>),
    Sync(Result<RaGameStatus, String>),
}

pub struct AchievementsState {
    pub filter: AchievementFilter,
    pub search: String,
    pub pack: Option<Arc<TrophyPack>>,
    pub pack_error: Option<String>,
    pub progress: TrophyProgress,
    pub textures: BTreeMap<u32, TextureHandle>,
    pub loaded_lang: String,
    pub loaded_prepared: PathBuf,
    pub last_progress_poll: Instant,
    pub ra: RaSnapshot,
    pub ra_user: String,
    pub ra_password: String,
    pub ra_busy: bool,
    /// The details open above the grid: bring them into view after a tap.
    ra_rx: Option<Receiver<RaJobResult>>,
}

impl Default for AchievementsState {
    fn default() -> Self {
        Self {
            filter: AchievementFilter::All,
            search: String::new(),
            pack: None,
            pack_error: None,
            progress: TrophyProgress::default(),
            textures: BTreeMap::new(),
            loaded_lang: String::new(),
            loaded_prepared: PathBuf::new(),
            last_progress_poll: Instant::now() - Duration::from_secs(10),
            ra: RaSnapshot::default(),
            ra_user: String::new(),
            ra_password: String::new(),
            ra_busy: false,
            ra_rx: None,
        }
    }
}

fn grade_color(grade: TrophyGrade) -> Color32 {
    match grade {
        TrophyGrade::Bronze => Color32::from_rgb(214, 134, 58),
        TrophyGrade::Silver => Color32::from_rgb(202, 216, 236),
        TrophyGrade::Gold => theme::RING_GOLD,
        TrophyGrade::Platinum => Color32::from_rgb(172, 228, 255),
    }
}

fn grade_label(grade: TrophyGrade) -> String {
    match grade {
        TrophyGrade::Bronze => i18n::t("achievements.grade.bronze"),
        TrophyGrade::Silver => i18n::t("achievements.grade.silver"),
        TrophyGrade::Gold => i18n::t("achievements.grade.gold"),
        TrophyGrade::Platinum => i18n::t("achievements.grade.platinum"),
    }
}

fn texture_from_png(ctx: &egui::Context, id: u32, png: &[u8]) -> Option<TextureHandle> {
    let img = image::load_from_memory(png).ok()?.to_rgba8();
    let size = [img.width() as usize, img.height() as usize];
    let color = ColorImage::from_rgba_unmultiplied(size, img.as_raw());
    Some(ctx.load_texture(
        format!("trophy_icon_{id}"),
        color,
        egui::TextureOptions::LINEAR,
    ))
}

fn format_unlock_time(ts: u64) -> String {
    if ts == 0 {
        return "—".into();
    }
    let raw = chrono::DateTime::from_timestamp(ts as i64, 0)
        .map(|dt| dt.with_timezone(&chrono::Local).format("%Y-%m-%d %H:%M:%S").to_string())
        .unwrap_or_else(|| ts.to_string());
    i18n::format_datetime_local(&raw)
}

impl AchievementsState {
    fn ensure_loaded(
        &mut self,
        prepared: PathBuf, user_data: &std::path::Path,
        config_dir: PathBuf,
        ctx: &egui::Context,
    ) {
        let lang = i18n::current_language();
        if self.pack.is_none()
            || self.loaded_lang != lang
            || self.loaded_prepared != prepared
        {
            self.textures.clear();
            self.loaded_lang = lang.clone();
            self.loaded_prepared = prepared.clone();
            match trophies::load_pack(&trophies::trophy_trp_path(&prepared), &lang) {
                Ok(pack) => {
                    for trophy in &pack.trophies {
                        if let Some(tex) = texture_from_png(ctx, trophy.id, &trophy.icon_png) {
                            self.textures.insert(trophy.id, tex);
                        }
                    }
                    self.pack = Some(Arc::new(pack));
                    self.pack_error = None;
                }
                Err(err) => {
                    self.pack = None;
                    self.pack_error = Some(err);
                }
            }
        }
        if self.last_progress_poll.elapsed() > Duration::from_millis(800) {
            self.progress = trophies::load_progress(user_data);
            self.last_progress_poll = Instant::now();
        }
        if self.ra.session.is_none() && !self.ra_busy {
            self.ra.session = retroachievements::load_session(&config_dir);
            if let Some(session) = &self.ra.session {
                self.ra_user = session.username.clone();
            }
        }
    }

    fn poll_ra_job(&mut self, config: &mut crate::config::LauncherConfig, config_dir: &PathBuf) -> bool {
        let mut changed = false;
        let done = self.ra_rx.as_ref().and_then(|rx| rx.try_recv().ok());
        if let Some(result) = done {
            self.ra_rx = None;
            self.ra_busy = false;
            match result {
                RaJobResult::Login(Ok(session)) => {
                    let _ = retroachievements::save_session(config_dir, &session);
                    config.achievements.ra_username = session.username.clone();
                    self.ra.session = Some(session);
                    self.ra.last_error = None;
                    self.ra_password.clear();
                    changed = true;
                }
                RaJobResult::Login(Err(err)) => {
                    self.ra.last_error = Some(err);
                }
                RaJobResult::Sync(Ok(game)) => {
                    self.ra.game = game;
                    self.ra.last_error = None;
                }
                RaJobResult::Sync(Err(err)) => {
                    self.ra.last_error = Some(err);
                }
            }
        }
        changed
    }

    fn start_ra_login(&mut self, user: String, pass: String) {
        if self.ra_busy {
            return;
        }
        let (tx, rx) = mpsc::channel();
        self.ra_rx = Some(rx);
        self.ra_busy = true;
        self.ra.last_error = None;
        thread::spawn(move || {
            let _ = tx.send(RaJobResult::Login(retroachievements::login(&user, &pass)));
        });
    }

    fn start_ra_sync(&mut self, session: Option<RaSession>) {
        if self.ra_busy {
            return;
        }
        let (tx, rx) = mpsc::channel();
        self.ra_rx = Some(rx);
        self.ra_busy = true;
        self.ra.last_error = None;
        thread::spawn(move || {
            let _ = tx.send(RaJobResult::Sync(retroachievements::fetch_ps3_set(session.as_ref())));
        });
    }
}

fn matches_filter(filter: AchievementFilter, unlocked: bool, grade: TrophyGrade) -> bool {
    match filter {
        AchievementFilter::All => true,
        AchievementFilter::Unlocked => unlocked,
        AchievementFilter::Locked => !unlocked,
        AchievementFilter::Bronze => grade == TrophyGrade::Bronze,
        AchievementFilter::Silver => grade == TrophyGrade::Silver,
        AchievementFilter::Gold => grade == TrophyGrade::Gold,
        AchievementFilter::Platinum => grade == TrophyGrade::Platinum,
    }
}

/// How far the player is: one number, one bar, and the grades.
fn render_summary(ui: &mut egui::Ui, pack: &TrophyPack, progress: &TrophyProgress) {
    let got = |t: &TrophyDef| progress.unlocked.contains_key(&t.id);
    let (total, done) = (pack.trophies.len(), pack.trophies.iter().filter(|t| got(t)).count());
    theme::card(ui, |ui| {
        ui.horizontal(|ui| {
            icons::show(ui, icons::TROPHY, 30.0, theme::RING_GOLD);
            let text = i18n::tf("online.unlocked_of", &[("n", &done.to_string()), ("total", &total.to_string())]);
            ui.add(egui::Label::new(RichText::new(text).size(18.0).family(theme::bold())).wrap());
        });
        let (rect, _) = ui.allocate_exact_size(Vec2::new(ui.available_width(), 10.0), egui::Sense::hover());
        ui.painter().rect_filled(rect, 5, theme::BG_DEEP);
        if done > 0 {
            let filled = rect.with_max_x(rect.left() + (rect.width() * done as f32 / total.max(1) as f32).max(10.0));
            ui.painter().rect_filled(filled, 5, theme::RING_GOLD);
        }
        ui.horizontal_wrapped(|ui| {
            for grade in [TrophyGrade::Bronze, TrophyGrade::Silver, TrophyGrade::Gold, TrophyGrade::Platinum] {
                let all = pack.trophies.iter().filter(|t| t.grade == grade).count();
                if all > 0 {
                    let done = pack.trophies.iter().filter(|t| t.grade == grade && got(t)).count();
                    ui.label(RichText::new(format!("{} {done}/{all}", grade_label(grade))).size(13.0).color(grade_color(grade)));
                }
            }
        });
        if progress.recovered_from_backup {
            ui.label(RichText::new(i18n::t("achievements.recovered")).color(theme::WARN_AMBER).size(12.0));
        }
    });
}

/// Icon, name, what to do, and when it was done.
fn render_trophy(ui: &mut egui::Ui, trophy: &TrophyDef, rec: Option<&trophies::UnlockRecord>, tex: Option<&TextureHandle>) {
    theme::card_frame().inner_margin(12).show(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.set_min_height(76.0);
        ui.horizontal_top(|ui| {
            let (rect, _) = ui.allocate_exact_size(Vec2::splat(64.0), egui::Sense::hover());
            if let Some(tex) = tex {
                let tint = if rec.is_some() { Color32::WHITE } else { Color32::from_rgba_unmultiplied(120, 130, 155, 130) };
                egui::Image::new(tex).tint(tint).corner_radius(8).paint_at(ui, rect);
            }
            if rec.is_none() {
                let at = Rect::from_center_size(rect.center(), Vec2::splat(22.0));
                icons::paint(ui.painter(), at, icons::LOCK, theme::TEXT_PRIMARY);
            }
            ui.add_space(4.0);
            ui.vertical(|ui| {
                ui.spacing_mut().item_spacing.y = 3.0;
                let color = if rec.is_some() { theme::TEXT_PRIMARY } else { theme::TEXT_SECONDARY };
                ui.label(RichText::new(&trophy.name).size(14.5).family(theme::bold()).color(color));
                ui.label(RichText::new(&trophy.detail).size(12.5).color(theme::TEXT_SECONDARY));
                if trophy.id == trophies::CONTENDER_ID && rec.is_none() {
                    ui.label(RichText::new(i18n::t("achievements.contender_how")).size(12.0).color(theme::TEXT_MUTED));
                }
                ui.horizontal_wrapped(|ui| {
                    ui.spacing_mut().interact_size.y = 0.0;
                    ui.label(RichText::new(grade_label(trophy.grade)).size(12.0).family(theme::bold()).color(grade_color(trophy.grade)));
                    let when = match rec {
                        Some(rec) => format_unlock_time(rec.timestamp),
                        None => i18n::t("achievements.locked_state"),
                    };
                    ui.label(RichText::new(when).size(12.0).color(theme::TEXT_MUTED));
                });
            });
        });
    });
}

pub fn render_achievements(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let ctx = ui.ctx().clone();
    let prepared = app
        .selected_game_record()
        .map(|r| PathBuf::from(&r.prepared_dir))
        .unwrap_or_else(|| app.paths.game_prepared_dir(&app.config.selected_title_id));
    let config_dir = app.paths.config_dir();

    if app.achievements.poll_ra_job(&mut app.config, &config_dir) {
        app.save_config();
    }
    let user_data = app.online.game.as_ref().map(|g| g.user_data.clone());
    let user_data = user_data.unwrap_or_else(|| crate::platform::prepared::state_dir(&prepared).join("gamedata"));
    app.achievements.ensure_loaded(prepared.clone(), &user_data, config_dir, &ctx);
    if app.runtime.is_running() || app.achievements.ra_busy {
        ctx.request_repaint_after(Duration::from_millis(250));
    }

    theme::section_heading(
        ui,
        &i18n::t("achievements.title"),
        &i18n::t("achievements.subtitle"),
    );

    if app.selected_game_record().is_none() && !trophies::trophy_trp_path(&prepared).is_file() {
        theme::card(ui, |ui| {
            ui.label(i18n::t("achievements.need_import"));
        });
        render_settings(app, ui);
        return;
    }

    if let Some(err) = app.achievements.pack_error.clone() {
        theme::accent_card(ui, theme::ERR_CRIMSON, |ui| {
            ui.label(i18n::tf("achievements.missing_pack", &[("err", &err)]));
        });
        render_settings(app, ui);
        return;
    }

    let Some(pack) = app.achievements.pack.clone() else {
        return;
    };
    let progress = app.achievements.progress.clone();
    render_summary(ui, &pack, &progress);
    ui.add_space(8.0);

    let unlocked = |t: &TrophyDef| progress.unlocked.contains_key(&t.id);
    let filters: Vec<_> = [
        (AchievementFilter::All, "achievements.filter.all"),
        (AchievementFilter::Unlocked, "achievements.filter.unlocked"),
        (AchievementFilter::Locked, "achievements.filter.locked"),
        (AchievementFilter::Bronze, "achievements.filter.bronze"),
        (AchievementFilter::Silver, "achievements.filter.silver"),
        (AchievementFilter::Gold, "achievements.filter.gold"),
        (AchievementFilter::Platinum, "achievements.filter.platinum"),
    ]
    .into_iter()
    .map(|(f, key)| (f, i18n::t(key), pack.trophies.iter().filter(|t| matches_filter(f, unlocked(t), t.grade)).count() as u64))
    .filter(|(f, _, n)| *n > 0 || matches!(f, AchievementFilter::Unlocked | AchievementFilter::Locked))
    .collect();
    if let Some(filter) = layout::tabs(ui, Some(app.achievements.filter), &filters) {
        app.achievements.filter = filter;
    }
    ui.horizontal(|ui| {
        let width = (ui.available_width() - 60.0).clamp(120.0, 420.0);
        let hint = i18n::t("achievements.search");
        layout::text_input(ui, "trophy_search", &mut app.achievements.search, &hint, width, false);
        if !app.achievements.search.is_empty() && crate::ui::shell::icon_button(ui, icons::X, &i18n::t("common.close"), false).clicked() {
            app.achievements.search.clear();
        }
    });
    ui.add_space(4.0);

    let query = app.achievements.search.trim().to_lowercase();
    let filter = app.achievements.filter;
    let shown: Vec<&TrophyDef> = pack
        .trophies
        .iter()
        .filter(|t| {
            matches_filter(filter, unlocked(t), t.grade)
                && (query.is_empty() || t.name.to_lowercase().contains(&query) || t.detail.to_lowercase().contains(&query))
        })
        .collect();
    if shown.is_empty() {
        ui.label(RichText::new(i18n::t("online.empty")).color(theme::TEXT_SECONDARY));
    }
    let textures = &app.achievements.textures;
    for pair in shown.chunks(2) {
        layout::columns(ui, 2, |i, ui| {
            if let Some(t) = pair.get(i) {
                render_trophy(ui, t, progress.unlocked.get(&t.id), textures.get(&t.id));
            }
        });
    }

    ui.add_space(12.0);
    render_settings(app, ui);
}

fn render_settings(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let mut changed = false;
    let section = |ui: &mut egui::Ui, key: &str, add: &mut dyn FnMut(&mut egui::Ui)| {
        egui::CollapsingHeader::new(theme::title(i18n::t(key))).id_salt(key).show_unindented(ui, |ui| theme::card(ui, |ui| add(ui)));
    };
    section(ui, "achievements.settings", &mut |ui| {
        ui.label(RichText::new(i18n::t("achievements.notify_note")).size(12.5).color(theme::TEXT_SECONDARY));
        changed |= layout::toggle(ui, &mut app.config.achievements.notifications, &i18n::t("achievements.notify"), None);
        changed |= layout::field(ui, &i18n::t("achievements.duration"), None, 100.0, |ui, w| {
            let mut secs = app.config.achievements.duration_ms as f32 / 1000.0;
            let hit = layout::slider(ui, w, &mut secs, 1.5..=12.0, 0.0, 1, " s").changed();
            if hit {
                app.config.achievements.duration_ms = (secs * 1000.0) as u32;
                app.config.achievements.clamp();
            }
            hit
        });
        changed |= layout::toggle(ui, &mut app.config.achievements.sound, &i18n::t("achievements.sound"), None);
        changed |= layout::toggle(ui, &mut app.config.achievements.animations, &i18n::t("achievements.anim"), None);
        changed |= layout::toggle(ui, &mut app.config.achievements.show_during_gameplay, &i18n::t("achievements.ingame"), None);
        ui.label(
            RichText::new(i18n::t("achievements.sound_note"))
                .size(12.0)
                .color(theme::TEXT_MUTED),
        );
    });

    ui.add_space(4.0);
    section(ui, "achievements.ra.title", &mut |ui| {
        ui.label(
            RichText::new(i18n::t("achievements.ra.unsupported"))
                .color(theme::TEXT_SECONDARY),
        );
        if let Some(session) = app.achievements.ra.session.clone() {
            ui.label(i18n::tf(
                "achievements.ra.connected",
                &[
                    ("user", &session.username),
                    ("score", &session.score.to_string()),
                ],
            ));
            if layout::button(ui, i18n::t("achievements.ra.disconnect")).clicked() {
                retroachievements::clear_session(&app.paths.config_dir());
                app.achievements.ra.session = None;
                app.config.achievements.ra_username.clear();
                changed = true;
            }
        } else {
            let user = i18n::t("achievements.ra.username");
            layout::field(ui, &user, None, 280.0, |ui, w| {
                layout::text_input(ui, "ra_user", &mut app.achievements.ra_user, &user, w, false)
            });
            let password = i18n::t("achievements.ra.password");
            layout::field(ui, &password, None, 280.0, |ui, w| {
                layout::text_input(ui, "ra_password", &mut app.achievements.ra_password, &password, w, true)
            });
            if ui
                .add_enabled(!app.achievements.ra_busy, egui::Button::new(i18n::t("achievements.ra.connect")))
                .clicked()
            {
                let u = app.achievements.ra_user.clone();
                let p = app.achievements.ra_password.clone();
                app.achievements.start_ra_login(u, p);
            }
        }
        ui.horizontal(|ui| {
            if ui
                .add_enabled(!app.achievements.ra_busy, egui::Button::new(i18n::t("achievements.ra.sync")))
                .clicked()
            {
                let sess = app.achievements.ra.session.clone();
                app.achievements.start_ra_sync(sess);
            }
            if app.achievements.ra_busy {
                ui.spinner();
            }
        });
        changed |= layout::toggle(ui, &mut app.config.achievements.ra_auto_sync, &i18n::t("achievements.ra.auto"), None);
        if app.achievements.ra.game.game_id != 0 {
            ui.label(format!(
                "{} — {} ({})",
                app.achievements.ra.game.title,
                app.achievements.ra.game.achievement_count,
                app.achievements.ra.game.message
            ));
        }
        if let Some(err) = &app.achievements.ra.last_error {
            ui.label(RichText::new(err).color(theme::ERR_CRIMSON));
        }
        ui.label(
            RichText::new(i18n::t("achievements.ra.no_map"))
                .size(12.0)
                .color(theme::TEXT_MUTED),
        );
    });

    if changed {
        app.save_config();
    }
}
