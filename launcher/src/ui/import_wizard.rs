use crate::app::{LauncherApp, NavTab};
use crate::catalog::{default_title, supported_editions, SupportedTitleSpec};
use crate::game_format::zip_import::{self, ZipInspectionResult};
use crate::game_format::{inspect_game_source, rap, DetectedGameSource};
use crate::i18n;
use crate::logging::LogCategory;
use crate::pipeline::{
    start_preparation_async, PipelineHandle, PipelineInput, PipelineRequest, PipelineStage,
};
use crate::platform::{self, PickKind};
use crate::ui::{icons, layout, theme};
use eframe::egui::{self, RichText, Ui, Vec2};
use std::path::PathBuf;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ImportMode {
    ZipBundle,
    Manual,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum WizardStep {
    SelectGame,
    SelectRap,
    ReviewAndRun,
    RunningOrDone,
}

pub struct ImportWizardState {
    pub mode: ImportMode,
    pub step: Option<WizardStep>,

    pub selected_zip_path: Option<PathBuf>,
    pub zip_inspection: Option<ZipInspectionResult>,
    pub zip_error: Option<String>,

    pub selected_source_path: Option<PathBuf>,
    pub detected_game: Option<DetectedGameSource>,
    pub source_error: Option<String>,

    pub selected_rap_path: Option<PathBuf>,
    pub rap_validation: Option<rap::RapValidation>,
    pub rap_error: Option<String>,

    pub handle: Option<PipelineHandle>,
    pub applied_result: bool,
}

impl Default for ImportWizardState {
    fn default() -> Self {
        Self {
            mode: ImportMode::ZipBundle,
            step: None,
            selected_zip_path: None,
            zip_inspection: None,
            zip_error: None,
            selected_source_path: None,
            detected_game: None,
            source_error: None,
            selected_rap_path: None,
            rap_validation: None,
            rap_error: None,
            handle: None,
            applied_result: false,
        }
    }
}

impl ImportWizardState {
    pub fn current_step(&self) -> WizardStep {
        self.step.unwrap_or(WizardStep::SelectGame)
    }

    pub fn set_zip(&mut self, path: PathBuf) {
        self.mode = ImportMode::ZipBundle;
        self.selected_zip_path = Some(path.clone());
        self.zip_error = None;
        self.zip_inspection = None;
        self.step = Some(WizardStep::SelectGame);
        match zip_import::inspect_game_zip(&path) {
            Ok(info) => {
                self.zip_inspection = Some(info);
            }
            Err(err) => {
                self.zip_error = Some(err);
            }
        }
    }

    pub fn set_source(&mut self, path: PathBuf) {
        self.mode = ImportMode::Manual;
        self.selected_source_path = Some(path.clone());
        self.source_error = None;
        self.detected_game = None;
        self.step = Some(WizardStep::SelectGame);
        match inspect_game_source(&path, None) {
            Ok(det) => {
                self.detected_game = Some(det);
            }
            Err(err) => {
                self.source_error = Some(err);
            }
        }
    }

    pub fn set_rap(&mut self, path: PathBuf) {
        self.mode = ImportMode::Manual;
        self.selected_rap_path = Some(path.clone());
        self.rap_error = None;
        self.rap_validation = None;
        match rap::validate_rap(&path, self.edition()) {
            Ok(val) => {
                self.rap_validation = Some(val);
            }
            Err(err) => {
                self.rap_error = Some(err);
            }
        }
    }

    /// The edition of the chosen package.
    fn edition(&self) -> &'static SupportedTitleSpec {
        self.detected_game.as_ref().and_then(|d| d.supported_spec).unwrap_or_else(default_title)
    }

    /// A trial edition by itself has no licence to ask for.
    fn needs_rap(&self) -> bool {
        self.detected_game.as_ref().is_none_or(DetectedGameSource::needs_rap)
    }

    /// The edition the chosen files are for, in either mode.
    fn chosen(&self) -> &'static SupportedTitleSpec {
        match (self.mode, &self.zip_inspection) {
            (ImportMode::ZipBundle, Some(zip)) => zip.pkg.supported_spec.unwrap_or_else(default_title),
            _ => self.edition(),
        }
    }

    pub fn reset_for_retry(&mut self) {
        self.handle = None;
        self.applied_result = false;
        self.step = Some(WizardStep::ReviewAndRun);
    }
}

pub fn render_import_wizard(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let title = i18n::t("import.title");
    let subtitle = i18n::t("import.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    let step = app.wizard.current_step();

    if step != WizardStep::RunningOrDone {
        let modes = [
            (ImportMode::ZipBundle, i18n::t("import.mode_zip")),
            (ImportMode::Manual, i18n::t("import.mode_manual")),
        ];
        let mut mode = app.wizard.mode;
        if layout::segments(ui, &mut mode, &modes) {
            app.wizard.mode = mode;
            app.wizard.step = Some(WizardStep::SelectGame);
        }
        ui.add_space(10.0);
    }

    let steps: &[(WizardStep, &str)] = if app.wizard.mode == ImportMode::ZipBundle {
        &[
            (WizardStep::SelectGame, "import.step_zip"),
            (WizardStep::ReviewAndRun, "import.step_review_zip"),
            (WizardStep::RunningOrDone, "import.step_prep_zip"),
        ]
    } else if !app.wizard.needs_rap() {
        &[
            (WizardStep::SelectGame, "import.step_game"),
            (WizardStep::ReviewAndRun, "import.step_review_zip"),
            (WizardStep::RunningOrDone, "import.step_prep_zip"),
        ]
    } else {
        &[
            (WizardStep::SelectGame, "import.step_game"),
            (WizardStep::SelectRap, "import.step_rap"),
            (WizardStep::ReviewAndRun, "import.step_review"),
            (WizardStep::RunningOrDone, "import.step_prep"),
        ]
    };
    ui.horizontal_wrapped(|ui| {
        for (i, (s, key)) in steps.iter().enumerate() {
            if i > 0 {
                icons::show(ui, icons::CHEVRON_RIGHT, 16.0, theme::TEXT_MUTED);
            }
            let (font, color) = match (*s as u8).cmp(&(step as u8)) {
                std::cmp::Ordering::Less => (egui::FontFamily::Proportional, theme::EMERALD_OK),
                std::cmp::Ordering::Equal => (theme::bold(), theme::TEXT_PRIMARY),
                std::cmp::Ordering::Greater => (egui::FontFamily::Proportional, theme::TEXT_MUTED),
            };
            ui.label(RichText::new(i18n::t(key)).family(font).color(color));
        }
    });

    ui.add_space(12.0);

    match step {
        WizardStep::SelectGame => {
            if app.wizard.mode == ImportMode::ZipBundle {
                render_step_select_zip(app, ui);
            } else {
                render_step_select_game_manual(app, ui);
            }
        }
        WizardStep::SelectRap => render_step_select_rap(app, ui),
        WizardStep::ReviewAndRun => render_step_review(app, ui),
        WizardStep::RunningOrDone => render_step_running(app, ui),
    }
}

fn render_step_select_zip(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::card(ui, |ui| {
        ui.label(
            RichText::new(i18n::t("import.zip_title"))
                .size(16.0)
                .family(theme::bold()),
        );
        ui.label(
            RichText::new(i18n::tf("import.zip_help", &[("editions", &supported_editions())]))
                .size(13.0)
                .color(theme::TEXT_SECONDARY),
        );

        ui.add_space(12.0);
        layout::actions(ui, |ui| {
            let btn = i18n::t("import.select_zip");
            let size = layout::action_size(ui, Vec2::new(280.0, 42.0));
            if ui
                .add(if app.wizard.zip_inspection.is_some() {
                    egui::Button::new(btn.as_str()).min_size(size)
                } else {
                    theme::gold_button(&btn, size)
                })
                .clicked()
            {
                platform::pick(PickKind::GameZip);
            }
        });

        if let Some(ref p) = app.wizard.selected_zip_path {
            ui.add_space(10.0);
            ui.label(
                RichText::new(i18n::tf(
                    "common.selected",
                    &[("path", &platform::display_path(p))],
                ))
                .size(12.5)
                .color(theme::TEXT_SECONDARY),
            );
        }

        if let Some(ref err) = app.wizard.zip_error {
            ui.add_space(10.0);
            theme::accent_card(ui, theme::ERR_CRIMSON, |ui| {
                theme::status_badge(ui, i18n::t("import.zip_rejected"), theme::ERR_CRIMSON);
                ui.add_space(4.0);
                ui.label(RichText::new(err).color(theme::TEXT_PRIMARY));
            });
        }

        if let Some(ref info) = app.wizard.zip_inspection {
            ui.add_space(12.0);
            let ready = info.is_ready_to_import();
            let accent = if ready {
                theme::EMERALD_OK
            } else {
                theme::ERR_CRIMSON
            };
            theme::accent_card(ui, accent, |ui| {
                ui.horizontal_wrapped(|ui| {
                    theme::status_badge(
                        ui,
                        if ready {
                            i18n::t("import.zip_ready")
                        } else {
                            i18n::t("import.zip_failed")
                        },
                        accent,
                    );
                    theme::status_badge(
                        ui,
                        i18n::tf(
                            "import.zip_size",
                            &[
                                (
                                    "mib",
                                    &format!("{:.1}", info.zip_size_bytes as f64 / (1024.0 * 1024.0)),
                                ),
                                ("n", &info.entry_count.to_string()),
                            ],
                        ),
                        theme::ELECTRIC_BLUE,
                    );
                });
                ui.add_space(8.0);
                if let Some(spec) = info.pkg.supported_spec {
                    ui.label(
                        RichText::new(i18n::tf(
                            "import.title_label",
                            &[("title", spec.display_title)],
                        ))
                        .family(theme::bold()),
                    );
                    let region = spec.region.display_name();
                    ui.label(i18n::tf(
                        "import.region_label",
                        &[("region", region.as_str())],
                    ));
                }
                ui.label(i18n::tf("import.title_id", &[("id", &info.pkg.title_id)]));
                ui.label(i18n::tf(
                    "import.content_id",
                    &[("id", &info.pkg.content_id)],
                ));
                ui.label(i18n::tf(
                    "import.pkg_found",
                    &[
                        ("path", &info.pkg.candidate.archive_path),
                        (
                            "mib",
                            &format!("{:.1}", info.pkg.candidate.size as f64 / (1024.0 * 1024.0)),
                        ),
                    ],
                ));
                if let Some(rap) = &info.rap {
                    ui.label(i18n::tf(
                        "import.rap_found",
                        &[
                            ("path", &rap.candidate.archive_path),
                            ("bytes", &rap.candidate.size.to_string()),
                        ],
                    ));
                    ui.label(
                        RichText::new(i18n::tf("import.rap_status", &[("note", &rap.status_note)]))
                            .size(12.0)
                            .color(theme::TEXT_SECONDARY),
                    );
                }
                package_note(ui, info.pkg.is_unlock() || info.unlock.is_some(), info.rap.is_none());
                if info.extra_files_count > 0 {
                    ui.label(
                        RichText::new(i18n::tf(
                            "import.extra_files",
                            &[("n", &info.extra_files_count.to_string())],
                        ))
                        .size(12.0)
                        .color(theme::TEXT_MUTED),
                    );
                }
            });
        }

        ui.add_space(16.0);
        let can_next = app
            .wizard
            .zip_inspection
            .as_ref()
            .map(|z| z.is_ready_to_import())
            .unwrap_or(false);
        if can_next {
            let next = i18n::t("import.next_confirm");
            let size = layout::action_size(ui, Vec2::new(260.0, 42.0));
            if layout::main_button(ui, theme::gold_button(&next, size)).clicked() {
                app.wizard.step = Some(WizardStep::ReviewAndRun);
            }
        }
    });
}

fn render_step_select_game_manual(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::card(ui, |ui| {
        ui.label(
            RichText::new(i18n::t("import.pkg_title"))
                .size(16.0)
                .family(theme::bold()),
        );
        ui.label(
            RichText::new(i18n::tf("import.pkg_help", &[("editions", &supported_editions())]))
                .size(13.0)
                .color(theme::TEXT_SECONDARY),
        );

        ui.add_space(12.0);
        layout::actions(ui, |ui| {
            let btn = i18n::t("import.select_pkg");
            if ui
                .add(theme::primary_button(&btn, layout::action_size(ui, Vec2::new(220.0, 38.0))))
                .clicked()
            {
                platform::pick(PickKind::GamePkg);
            }
        });

        if let Some(ref p) = app.wizard.selected_source_path {
            ui.add_space(10.0);
            ui.label(
                RichText::new(i18n::tf(
                    "common.selected",
                    &[("path", &platform::display_path(p))],
                ))
                .size(12.5)
                .color(theme::TEXT_SECONDARY),
            );
        }

        if let Some(ref err) = app.wizard.source_error {
            ui.add_space(10.0);
            theme::accent_card(ui, theme::ERR_CRIMSON, |ui| {
                theme::status_badge(ui, i18n::t("import.invalid_input"), theme::ERR_CRIMSON);
                ui.add_space(4.0);
                ui.label(RichText::new(err).color(theme::TEXT_PRIMARY));
            });
        }

        if let Some(ref det) = app.wizard.detected_game {
            ui.add_space(12.0);
            let is_ok = det.is_supported_and_valid();
            let accent = if is_ok {
                theme::EMERALD_OK
            } else {
                theme::ERR_CRIMSON
            };
            theme::accent_card(ui, accent, |ui| {
                ui.horizontal_wrapped(|ui| {
                    if is_ok {
                        theme::status_badge(ui, i18n::t("import.supported_ok"), theme::EMERALD_OK);
                    } else if det.supported_spec.is_none() {
                        theme::status_badge(ui, i18n::t("import.unsupported"), theme::ERR_CRIMSON);
                    } else {
                        theme::status_badge(ui, i18n::t("import.missing_files"), theme::ERR_CRIMSON);
                    }
                    theme::status_badge(ui, i18n::t("import.pkg_badge"), theme::ELECTRIC_BLUE);
                });

                ui.add_space(8.0);
                ui.label(
                    RichText::new(i18n::tf("import.detected_title", &[("title", &det.title)]))
                        .family(theme::bold()),
                );
                ui.label(i18n::tf("import.title_id", &[("id", &det.title_id)]));
                ui.label(i18n::tf("import.content_id", &[("id", &det.content_id)]));
                ui.label(i18n::tf(
                    "import.app_version",
                    &[("ver", &det.app_version)],
                ));
                ui.label(i18n::tf(
                    "import.file_count",
                    &[("n", &det.file_count.to_string())],
                ));

                if let Some(spec) = det.supported_spec {
                    let region = spec.region.display_name();
                    ui.label(
                        RichText::new(i18n::tf(
                            "import.region_ok",
                            &[("region", region.as_str())],
                        ))
                        .color(theme::EMERALD_OK),
                    );
                } else {
                    ui.add_space(6.0);
                    ui.label(
                        RichText::new(i18n::tf("import.unsupported_help", &[("editions", &supported_editions())])).color(theme::ERR_CRIMSON),
                    );
                }

                if det.supported_spec.is_some() {
                    package_note(ui, det.is_unlock(), !det.needs_rap());
                }
                if !det.missing_files.is_empty() {
                    ui.add_space(6.0);
                    ui.label(
                        RichText::new(i18n::tf(
                            "import.missing_required",
                            &[("files", &det.missing_files.join(", "))],
                        ))
                        .color(theme::ERR_CRIMSON),
                    );
                }
            });
        }

        ui.add_space(16.0);
        let can_next = app
            .wizard
            .detected_game
            .as_ref()
            .map(|d| d.is_supported_and_valid())
            .unwrap_or(false);
        ui.add_enabled_ui(can_next, |ui| {
            let rap = app.wizard.needs_rap();
            let next = i18n::t(if rap { "import.next_rap" } else { "import.next_review" });
            let size = layout::action_size(ui, Vec2::new(220.0, 40.0));
                if layout::main_button(ui, theme::gold_button(&next, size)).clicked()
            {
                app.wizard.step = Some(if rap { WizardStep::SelectRap } else { WizardStep::ReviewAndRun });
            }
        });
    });
}

/// What the package is, when it is not simply the whole game.
fn package_note(ui: &mut Ui, unlocks: bool, trial: bool) {
    let key = if unlocks { "import.unlock_note" } else if trial { "import.trial_note" } else { return };
    ui.add_space(4.0);
    ui.label(RichText::new(i18n::t(key)).size(13.0).color(theme::RING_GOLD));
}

fn render_step_select_rap(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let expected_rap = app.wizard.edition().expected_rap_filename;
    theme::card(ui, |ui| {
        ui.label(
            RichText::new(i18n::t("import.rap_title"))
                .size(16.0)
                .family(theme::bold()),
        );
        ui.label(
            RichText::new(i18n::tf("import.rap_help", &[("name", expected_rap)]))
                .size(13.0)
                .color(theme::TEXT_SECONDARY),
        );

        ui.add_space(12.0);
        layout::actions(ui, |ui| {
            let btn_label = if app.wizard.selected_rap_path.is_some() {
                i18n::t("import.replace_rap")
            } else {
                i18n::t("import.select_rap")
            };
            if ui
                .add(theme::primary_button(&btn_label, layout::action_size(ui, Vec2::new(230.0, 38.0))))
                .clicked()
            {
                platform::pick(PickKind::RapLicense);
            }
        });

        if let Some(ref err) = app.wizard.rap_error {
            ui.add_space(10.0);
            theme::accent_card(ui, theme::ERR_CRIMSON, |ui| {
                theme::status_badge(ui, i18n::t("import.rap_invalid"), theme::ERR_CRIMSON);
                ui.add_space(4.0);
                ui.label(RichText::new(err).color(theme::TEXT_PRIMARY));
            });
        }

        if let Some(ref val) = app.wizard.rap_validation {
            ui.add_space(12.0);
            let ok = val.is_valid_structure && val.matches_content_id;
            let accent = if ok { theme::EMERALD_OK } else { theme::WARN_AMBER };
            theme::accent_card(ui, accent, |ui| {
                theme::status_badge(
                    ui,
                    if ok {
                        i18n::t("import.rap_ok")
                    } else {
                        i18n::t("import.rap_unconfirmed")
                    },
                    accent,
                );
                ui.add_space(6.0);
                ui.label(i18n::tf("import.file_label", &[("name", &val.filename)]));
                ui.label(i18n::tf(
                    "import.rap_size",
                    &[("n", &val.size_bytes.to_string())],
                ));
                ui.label(RichText::new(&val.summary).color(theme::TEXT_SECONDARY));
                if let Some(ref w) = val.warning {
                    ui.add_space(4.0);
                    ui.label(RichText::new(w).color(theme::WARN_AMBER));
                }
            });
        }

        ui.add_space(16.0);
        layout::actions(ui, |ui| {
            if layout::button(ui, i18n::t("import.back")).clicked() {
                app.wizard.step = Some(WizardStep::SelectGame);
            }
            layout::gap(ui);
            let can_next = app
                .wizard
                .rap_validation
                .as_ref()
                .map(|r| r.is_valid_structure && r.matches_content_id)
                .unwrap_or(false);
            ui.add_enabled_ui(can_next, |ui| {
                let next = i18n::t("import.next_review");
                let size = layout::action_size(ui, Vec2::new(200.0, 40.0));
                    if layout::main_button(ui, theme::gold_button(&next, size)).clicked()
                {
                    app.wizard.step = Some(WizardStep::ReviewAndRun);
                }
            });
        });
    });
}

fn render_step_review(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::card(ui, |ui| {
        ui.label(
            RichText::new(i18n::t("import.review_title"))
                .size(16.5)
                .family(theme::bold()),
        );
        ui.add_space(8.0);

        if app.wizard.mode == ImportMode::ZipBundle {
            if let Some(ref info) = app.wizard.zip_inspection {
                if let Some(spec) = info.pkg.supported_spec {
                    ui.label(
                        RichText::new(i18n::tf(
                            "import.game_label",
                            &[("title", spec.display_title)],
                        ))
                        .family(theme::bold()),
                    );
                    let region = spec.region.display_name();
                    ui.label(i18n::tf(
                        "import.region_label",
                        &[("region", region.as_str())],
                    ));
                }
                ui.label(format!(
                    "{} ({})",
                    i18n::tf("import.title_id", &[("id", &info.pkg.title_id)]),
                    i18n::tf("import.content_id", &[("id", &info.pkg.content_id)])
                ));
                ui.label(i18n::tf(
                    "import.zip_file",
                    &[("path", &platform::display_path(&info.zip_path))],
                ));
                ui.label(i18n::tf(
                    "import.inner_pkg",
                    &[("path", &info.pkg.candidate.archive_path)],
                ));
                if let Some(rap) = &info.rap {
                    ui.label(i18n::tf("import.inner_rap", &[("path", &rap.candidate.archive_path)]));
                }
                ui.label(RichText::new(i18n::t("import.precheck_ok")).color(theme::EMERALD_OK));
            }
        } else {
            if let Some(ref det) = app.wizard.detected_game {
                ui.label(i18n::tf(
                    "import.game_label",
                    &[("title", &format!("{} ({})", det.title, det.title_id))],
                ));
                ui.label(i18n::tf(
                    "import.origin",
                    &[("path", &platform::display_path(&det.path))],
                ));
            }
            if let Some(rap) = app.wizard.rap_validation.as_ref().filter(|_| app.wizard.needs_rap()) {
                ui.label(i18n::tf("import.rap_review", &[("name", &rap.filename)]));
            }
        }

        if !platform::HANDHELD {
        ui.label(i18n::tf(
            "import.dest",
            &[(
                "path",
                &app.paths.game_prepared_dir(app.wizard.chosen().title_id).display().to_string(),
            )],
        ));
        }

        ui.add_space(10.0);
        let can_run = app.toolchain.runtime_for(app.wizard.chosen().title_id).is_some();
        if !can_run {
            ui.label(
                RichText::new(i18n::t("import.need_runtime_folder")).color(theme::ERR_CRIMSON),
            );
        }

        ui.add_space(14.0);
        layout::actions(ui, |ui| {
            if layout::button(ui, i18n::t("import.back")).clicked() {
                app.wizard.step = Some(if app.wizard.mode == ImportMode::ZipBundle || !app.wizard.needs_rap() {
                    WizardStep::SelectGame
                } else {
                    WizardStep::SelectRap
                });
            }
            layout::gap(ui);
            let confirm = i18n::t("import.confirm");
            let width = layout::action_size(ui, Vec2::new(260.0, 44.0)).x;
            layout::fit(ui, width);
            if ui
                .add_enabled(can_run, theme::gold_button(&confirm, layout::action_size(ui, Vec2::new(260.0, 44.0))))
                .clicked()
            {
                let input_opt = if app.wizard.mode == ImportMode::ZipBundle {
                    app.wizard
                        .zip_inspection
                        .clone()
                        .map(PipelineInput::ZipArchive)
                } else {
                    let rap_path = app.wizard.selected_rap_path.clone().filter(|_| app.wizard.needs_rap());
                    let complete = rap_path.is_some() || !app.wizard.needs_rap();
                    app.wizard
                        .selected_source_path
                        .clone()
                        .filter(|_| complete)
                        .map(|source_path| PipelineInput::Manual { source_path, rap_path })
                };

                if let Some(input) = input_opt {
                    let req = PipelineRequest {
                        input,
                        paths: app.paths.clone(),
                        toolchain: app.toolchain.clone(),
                        installed: app.config.installed_games.clone(),
                    };
                    app.logger.info(
                        LogCategory::Import,
                        i18n::t("import.log_started"),
                    );
                    app.wizard.applied_result = false;
                    app.wizard.handle = Some(start_preparation_async(req, app.logger.clone()));
                    app.wizard.step = Some(WizardStep::RunningOrDone);
                }
            }
        });
    });
}

fn render_step_running(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let snapshot = app
        .wizard
        .handle
        .as_ref()
        .and_then(|h| h.progress.lock().ok().map(|s| s.clone()));

    let Some(snap) = snapshot else {
        ui.label(i18n::t("import.no_prep"));
        return;
    };

    if snap.running {
        ui.ctx()
            .request_repaint_after(std::time::Duration::from_millis(120));
    }

    if !snap.running && !app.wizard.applied_result {
        if let Some(ref rec) = snap.result {
            if platform::HANDHELD {
                // The folder of the game has room for one edition; the import replaced the other.
                app.config.installed_games.clear();
            }
            app.config
                .installed_games
                .insert(rec.title_id.clone(), rec.clone());
            app.config.selected_title_id = rec.title_id.clone();
            app.save_config();
            app.reload_game_artwork(ui.ctx());
            app.wizard.applied_result = true;
            app.show_toast(&i18n::t("import.ready_toast"), false);
        }
    }

    theme::card(ui, |ui| {
        let color = match snap.stage {
            PipelineStage::Completed => theme::EMERALD_OK,
            PipelineStage::Cancelled => theme::WARN_AMBER,
            PipelineStage::Failed => theme::ERR_CRIMSON,
            _ => theme::ELECTRIC_BLUE,
        };
        let compact = layout::is_compact(ui);
        layout::actions(ui, |ui| {
            theme::status_badge(ui, snap.stage.label_pt(), color);
            ui.label(
                RichText::new(format!("{:.0}%", snap.progress * 100.0))
                    .family(theme::bold())
                    .color(color),
            );
            if snap.running && !compact {
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    cancel_button(app, ui, Vec2::new(110.0, 30.0));
                });
            }
        });
        ui.add_space(10.0);

        let bar = egui::ProgressBar::new(snap.progress).animate(snap.running);
        if compact {
            // The detail line is longer than the bar on a phone.
            ui.add(bar.desired_height(14.0));
            ui.label(RichText::new(&snap.detail).size(13.0).color(theme::TEXT_PRIMARY));
            if snap.running {
                ui.add_space(6.0);
                cancel_button(app, ui, Vec2::new(ui.available_width(), 44.0));
            }
        } else {
            ui.add(bar.text(&snap.detail));
        }

        if let Some(ref err) = snap.error {
            ui.add_space(10.0);
            let box_col = if snap.stage == PipelineStage::Cancelled {
                theme::WARN_AMBER
            } else {
                theme::ERR_CRIMSON
            };
            theme::accent_card(ui, box_col, |ui| {
                ui.label(
                    RichText::new(if snap.stage == PipelineStage::Cancelled {
                        i18n::t("import.cancelled_title")
                    } else {
                        i18n::t("import.failed_title")
                    })
                    .family(theme::bold())
                    .color(box_col),
                );
                ui.label(err);
                ui.label(
                    RichText::new(i18n::t("import.cleanup_note"))
                        .size(12.0)
                        .color(theme::TEXT_MUTED),
                );
            });
        }

        ui.add_space(12.0);
        ui.label(
            RichText::new(i18n::t("import.prep_log"))
                .family(theme::bold())
                .color(theme::TEXT_SECONDARY),
        );
        crate::ui::layout::scroll_area()
            .max_height(210.0)
            .stick_to_bottom(true)
            .show(ui, |ui| {
                for line in &snap.log_lines {
                    ui.label(
                        RichText::new(line)
                            .monospace()
                            .size(12.0)
                            .color(theme::TEXT_SECONDARY),
                    );
                }
            });

        ui.add_space(14.0);
        if !snap.running {
            layout::actions(ui, |ui| {
                if snap.stage == PipelineStage::Completed {
                    let play = i18n::t("import.goto_play");
                    if ui
                        .add(theme::gold_button(&play, layout::action_size(ui, Vec2::new(260.0, 42.0))))
                        .clicked()
                    {
                        app.active_tab = NavTab::Home;
                    }
                    if layout::button(ui, i18n::t("import.cfg_graphics")).clicked() {
                        app.active_tab = NavTab::Graphics;
                    }
                } else {
                    let retry = i18n::t("import.retry");
                    if ui
                        .add(theme::primary_button(&retry, layout::action_size(ui, Vec2::new(190.0, 40.0))))
                        .clicked()
                    {
                        app.wizard.reset_for_retry();
                    }
                    if layout::button(ui, i18n::t("import.other_files")).clicked() {
                        app.wizard.handle = None;
                        app.wizard.step = Some(WizardStep::SelectGame);
                    }
                }
            });
        }
    });
}

fn cancel_button(app: &LauncherApp, ui: &mut Ui, size: Vec2) {
    let cancel = i18n::t("common.cancel");
    if layout::main_button(ui, theme::danger_button(&cancel, size)).clicked() {
        if let Some(ref h) = app.wizard.handle {
            h.request_cancel();
        }
    }
}
