use crate::catalog::InstalledGameRecord;
use crate::config::LauncherConfig;
use crate::hardware::HardwareReport;
use crate::input::XInputPoller;
use crate::logging::{AppLogger, LogCategory};
use crate::paths::{AppPaths, DiscoveredToolchain};
use crate::runtime::RuntimeController;
use crate::ui::diagnostics_view::DiagLogTab;
use crate::ui::import_wizard::{ImportWizardState, WizardStep};
use crate::ui::{
    about, audio_input, diagnostics_view, games, graphics, home, import_wizard, theme, updates,
    welcome,
};
use crate::updater::UpdateController;
use eframe::egui::{
    self, Color32, ColorImage, Pos2, RichText, Rounding, Stroke, TextureHandle, Vec2,
};
use std::path::Path;
use std::time::{Duration, Instant};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum NavTab {
    Home,
    ImportWizard,
    Graphics,
    AudioInput,
    Games,
    Diagnostics,
    About,
    Updates,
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

    pub active_tab: NavTab,
    pub wizard: ImportWizardState,
    pub diag_log_tab: DiagLogTab,
    pub confirm_remove_title: Option<String>,
    pub toast: Option<ToastMessage>,

    pub icon_texture: Option<TextureHandle>,
    pub pic1_texture: Option<TextureHandle>,
    artwork_loaded: bool,
    pub updates: UpdateController,
}

impl LauncherApp {
    pub fn new(cc: &eframe::CreationContext<'_>) -> Self {
        theme::apply_sonic_theme(&cc.egui_ctx);

        let default_paths = AppPaths::new(AppPaths::default_data_root());
        let _ = default_paths.ensure_base_dirs();

        let (config, load_warn) = LauncherConfig::load_or_default(&default_paths.config_file());
        let paths = config.effective_paths();
        let _ = paths.ensure_base_dirs();

        let logger = AppLogger::new(paths.launcher_logs_dir());
        logger.info(
            LogCategory::Launcher,
            format!(
                "Sonic 4 Recomp Launcher v{} iniciado.",
                env!("CARGO_PKG_VERSION")
            ),
        );
        if let Some(warn) = load_warn {
            logger.warn(LogCategory::Launcher, warn);
        }

        let toolchain = DiscoveredToolchain::discover();
        logger.info(
            LogCategory::Launcher,
            format!(
                "Runtime: encontrado={} | modo={} | prep v{}",
                toolchain.promoted_runtime_exe.is_some(),
                if toolchain.bundled_mode {
                    "Pacote"
                } else {
                    "Desenvolvimento"
                },
                sonic4_prep::VERSION
            ),
        );

        let hardware = HardwareReport::detect();
        logger.info(
            LogCategory::Launcher,
            format!(
                "Hardware: {} | {} | {}",
                hardware.primary_gpu_name(),
                hardware.vulkan_status,
                hardware.display_resolution
            ),
        );

        let install_dir = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(|d| d.to_path_buf()))
            .unwrap_or_else(|| std::path::PathBuf::from("."));
        let updates =
            UpdateController::new(paths.launcher_updates_dir(), install_dir, &config.update);

        let mut app = Self {
            config,
            paths,
            toolchain,
            hardware,
            logger,
            runtime: RuntimeController::new(),
            xinput: XInputPoller::new(),
            active_tab: NavTab::Home,
            wizard: ImportWizardState::default(),
            diag_log_tab: DiagLogTab::All,
            confirm_remove_title: None,
            toast: None,
            icon_texture: None,
            pic1_texture: None,
            artwork_loaded: false,
            updates,
        };
        if let Some(k) = app.config.keys_file.clone() {
            app.wizard.set_keys(std::path::PathBuf::from(k));
        }
        app.reload_game_artwork(&cc.egui_ctx);
        app
    }

    pub fn selected_game_record(&self) -> Option<&InstalledGameRecord> {
        self.config
            .installed_games
            .get(&self.config.selected_title_id)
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

    pub fn launch_selected_game(&mut self) {
        let Some(rec) = self.selected_game_record().cloned() else {
            self.show_toast("Importe e prepare o jogo antes de iniciar.", true);
            return;
        };
        match self.runtime.launch_game(
            &rec,
            &self.config.global_graphics,
            &self.config.global_audio,
            &self.config.global_input,
            self.config.keys_file.as_deref().map(Path::new),
            &self.config.linux_overlay,
            &self.paths,
            &self.toolchain,
            &self.logger,
        ) {
            Ok(pid) => {
                self.show_toast(
                    &format!("Sonic 4 iniciado (PID {}). Verificando AUDIO_KEY...", pid),
                    false,
                );
            }
            Err(err) => {
                self.logger.error(LogCategory::Runtime, err.clone());
                self.show_toast(&err, true);
            }
        }
    }

    pub fn stop_running_game(&mut self) {
        match self.runtime.stop_game(&self.logger) {
            Ok(_) => self.show_toast("Jogo encerrado com segurança.", false),
            Err(e) => self.show_toast(&e, true),
        }
    }

    fn handle_dropped_files(&mut self, ctx: &egui::Context) {
        let dropped: Vec<_> = ctx.input(|i| i.raw.dropped_files.clone());
        for file in dropped {
            if let Some(path) = file.path {
                let ext = path
                    .extension()
                    .and_then(|e| e.to_str())
                    .unwrap_or("")
                    .to_ascii_lowercase();
                if ext == "zip" {
                    self.wizard.set_zip(path);
                    self.active_tab = NavTab::ImportWizard;
                    self.show_toast("Arquivo .ZIP analisado via arrastar e soltar.", false);
                } else if ext == "rap" {
                    self.wizard.set_rap(path);
                    self.wizard.step = Some(WizardStep::SelectRap);
                    self.active_tab = NavTab::ImportWizard;
                    self.show_toast("Arquivo .RAP carregado via arrastar e soltar.", false);
                } else if ext == "pkg" {
                    let keys = self.wizard.keys.clone();
                    self.wizard.set_source(path, keys.as_ref());
                    self.wizard.step = Some(WizardStep::SelectGame);
                    self.active_tab = NavTab::ImportWizard;
                    self.show_toast("Pacote .PKG analisado via arrastar e soltar.", false);
                } else {
                    self.wizard.set_keys(path);
                    if let Some(p) = self.wizard.keys_path.clone() {
                        if self.wizard.keys.is_some() {
                            self.config.keys_file = Some(p.to_string_lossy().to_string());
                            self.save_config();
                        }
                    }
                    self.active_tab = NavTab::ImportWizard;
                }
            }
        }
    }

    fn handle_keyboard_shortcuts(&mut self, ctx: &egui::Context) {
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
                    self.active_tab = NavTab::Diagnostics;
                } else if i.key_pressed(egui::Key::Num7) {
                    self.active_tab = NavTab::About;
                } else if i.key_pressed(egui::Key::Num8) {
                    self.active_tab = NavTab::Updates;
                }
            }
        });
    }
}

impl eframe::App for LauncherApp {
    fn update(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        if !self.artwork_loaded {
            self.reload_game_artwork(ctx);
        }

        self.handle_dropped_files(ctx);
        self.handle_keyboard_shortcuts(ctx);

        // Keep UI fresh while game is running
        if self.runtime.is_running() {
            ctx.request_repaint_after(Duration::from_millis(350));
        }

        if let Some((text, is_error)) = self.updates.take_toast() {
            self.show_toast(&text, is_error);
        }
        if self.updates.exit_requested() {
            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
        }

        // First-launch welcome experience
        if !self.config.first_launch_completed {
            egui::CentralPanel::default()
                .frame(egui::Frame::none().fill(theme::BG_DEEP).inner_margin(24.0))
                .show(ctx, |ui| {
                    egui::ScrollArea::vertical().show(ui, |ui| {
                        welcome::render_welcome(self, ui);
                    });
                });
            return;
        }

        // Left Sidebar Navigation
        egui::SidePanel::left("sonic4_sidebar")
            .resizable(false)
            .exact_width(232.0)
            .frame(
                egui::Frame::none()
                    .fill(theme::BG_SIDEBAR)
                    .stroke(Stroke::new(1.0, theme::BORDER_SUBTLE))
                    .inner_margin(egui::Margin::symmetric(14.0, 16.0)),
            )
            .show(ctx, |ui| {
                // Brand mark with animated Golden Ring
                let time = ui.input(|i| i.time);
                ui.horizontal(|ui| {
                    let (r, _) = ui.allocate_exact_size(Vec2::splat(34.0), egui::Sense::hover());
                    let pulse = ((time * 2.4).sin() as f32) * 0.5 + 0.5;
                    theme::paint_golden_ring(ui.painter(), r.center(), 12.5, 4.0, pulse);
                    ui.vertical(|ui| {
                        ui.label(
                            RichText::new("SONIC 4")
                                .size(17.0)
                                .strong()
                                .color(theme::TEXT_PRIMARY),
                        );
                        ui.label(
                            RichText::new("RECOMP LAUNCHER")
                                .size(10.5)
                                .strong()
                                .color(theme::ELECTRIC_BLUE),
                        );
                    });
                });

                ui.add_space(16.0);
                ui.separator();
                ui.add_space(8.0);

                let nav_items: &[(NavTab, &str)] = &[
                    (NavTab::Home, "🏠   Início"),
                    (NavTab::ImportWizard, "📦   Importar Jogo"),
                    (NavTab::Graphics, "🖥   Gráficos"),
                    (NavTab::AudioInput, "🎮   Áudio & Controle"),
                    (NavTab::Games, "🗂   Gerenciar Jogos"),
                    (NavTab::Diagnostics, "📋   Logs & Diagnóstico"),
                    (NavTab::Updates, "⬆   Atualizações"),
                    (NavTab::About, "ℹ   Sobre"),
                ];

                for &(tab, label) in nav_items {
                    let active = self.active_tab == tab;
                    let fill = if active {
                        theme::SONIC_BLUE
                    } else {
                        Color32::TRANSPARENT
                    };
                    let stroke = if active {
                        Stroke::new(1.0, theme::ELECTRIC_BLUE)
                    } else {
                        Stroke::NONE
                    };
                    let text_col = if active {
                        Color32::WHITE
                    } else {
                        theme::TEXT_SECONDARY
                    };

                    let label = if tab == NavTab::Updates
                        && self.updates.notification_visible(&self.config.update)
                    {
                        "⬆   Atualizações  •"
                    } else {
                        label
                    };
                    let btn = egui::Button::new(RichText::new(label).size(14.0).color(text_col))
                        .fill(fill)
                        .stroke(stroke)
                        .rounding(Rounding::same(9.0))
                        .min_size(Vec2::new(ui.available_width(), 38.0));

                    if ui.add(btn).clicked() {
                        self.active_tab = tab;
                    }
                    ui.add_space(2.0);
                }

                // Bottom sidebar status footer
                ui.with_layout(egui::Layout::bottom_up(egui::Align::LEFT), |ui| {
                    ui.label(
                        RichText::new(platform_version_string())
                            .size(11.0)
                            .color(theme::TEXT_MUTED),
                    );
                    ui.label(
                        RichText::new(if self.hardware.vulkan_available {
                            "● Vulkan Pronto"
                        } else {
                            "● Vulkan Indisponível"
                        })
                        .size(11.5)
                        .color(if self.hardware.vulkan_available {
                            theme::EMERALD_OK
                        } else {
                            theme::ERR_CRIMSON
                        }),
                    );
                    ui.separator();
                });
            });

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
            .frame(egui::Frame::none().fill(theme::BG_DEEP).inner_margin(20.0))
            .show(ctx, |ui| {
                egui::ScrollArea::vertical()
                    .auto_shrink([false, false])
                    .show(ui, |ui| match self.active_tab {
                        NavTab::Home => home::render_home(self, ui),
                        NavTab::ImportWizard => import_wizard::render_import_wizard(self, ui),
                        NavTab::Graphics => graphics::render_graphics(self, ui),
                        NavTab::AudioInput => audio_input::render_audio_input(self, ui),
                        NavTab::Games => games::render_games(self, ui),
                        NavTab::Diagnostics => diagnostics_view::render_diagnostics(self, ui),
                        NavTab::Updates => updates::render_updates(self, ui),
                        NavTab::About => about::render_about(ui),
                    });
            });

        // Drag-and-drop visual overlay
        let hovering_files = ctx.input(|i| !i.raw.hovered_files.is_empty());
        if hovering_files {
            let screen = ctx.screen_rect();
            let painter = ctx.layer_painter(egui::LayerId::new(
                egui::Order::Foreground,
                egui::Id::new("dnd_overlay"),
            ));
            painter.rect_filled(
                screen,
                Rounding::ZERO,
                Color32::from_rgba_unmultiplied(7, 16, 40, 210),
            );
            painter.rect_stroke(
                screen.shrink(24.0),
                Rounding::same(16.0),
                Stroke::new(2.5, theme::RING_GOLD),
            );
            painter.text(
                screen.center(),
                egui::Align2::CENTER_CENTER,
                "Solte o arquivo .ZIP (PKG+RAP), .PKG, .RAP ou o arquivo de chaves aqui",
                egui::FontId::proportional(24.0),
                Color32::WHITE,
            );
        }

        // Toast notification overlay
        if let Some(ref toast) = self.toast {
            if Instant::now() < toast.expires_at {
                let border = if toast.is_error {
                    theme::ERR_CRIMSON
                } else {
                    theme::EMERALD_OK
                };
                egui::Area::new(egui::Id::new("sonic4_toast"))
                    .anchor(egui::Align2::RIGHT_BOTTOM, Vec2::new(-20.0, -20.0))
                    .show(ctx, |ui| {
                        theme::accent_card_frame(border).show(ui, |ui| {
                            ui.label(
                                RichText::new(&toast.text)
                                    .size(13.5)
                                    .color(theme::TEXT_PRIMARY),
                            );
                        });
                    });
                ctx.request_repaint_after(Duration::from_millis(250));
            } else {
                self.toast = None;
            }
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

#[allow(dead_code)]
fn _keep_pos(_: Pos2) {}

#[cfg(target_os = "windows")]
fn platform_version_string() -> String {
    format!("v{} • Windows x64", env!("CARGO_PKG_VERSION"))
}

#[cfg(target_os = "linux")]
fn platform_version_string() -> String {
    format!("v{} • Linux", env!("CARGO_PKG_VERSION"))
}

#[cfg(not(any(target_os = "windows", target_os = "linux")))]
fn platform_version_string() -> String {
    format!("v{} • {}", env!("CARGO_PKG_VERSION"), std::env::consts::OS)
}
