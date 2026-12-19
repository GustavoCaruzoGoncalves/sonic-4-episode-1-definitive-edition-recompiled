use crate::app::{LauncherApp, NavTab};
use crate::catalog::default_title;
use crate::game_format::zip_import::{self, ZipInspectionResult};
use crate::game_format::{inspect_game_source, rap, DetectedGameSource};
use crate::logging::LogCategory;
use crate::pipeline::{
    start_preparation_async, PipelineHandle, PipelineInput, PipelineRequest, PipelineStage,
};
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};
use sonic4_prep::keys::KeyStore;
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

    // ZIP mode state
    pub selected_zip_path: Option<PathBuf>,
    pub zip_inspection: Option<ZipInspectionResult>,
    pub zip_error: Option<String>,

    // Manual mode state
    pub selected_source_path: Option<PathBuf>,
    pub detected_game: Option<DetectedGameSource>,
    pub source_error: Option<String>,

    pub selected_rap_path: Option<PathBuf>,
    pub rap_validation: Option<rap::RapValidation>,
    pub rap_error: Option<String>,

    pub keys_path: Option<PathBuf>,
    pub keys: Option<KeyStore>,
    pub keys_error: Option<String>,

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
            keys_path: None,
            keys: None,
            keys_error: None,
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

    /// Loads and checks the user's keys file. Key values are never displayed or logged.
    pub fn set_keys(&mut self, path: PathBuf) {
        self.keys_path = Some(path.clone());
        self.keys = None;
        self.keys_error = None;
        match KeyStore::load(&path) {
            Ok(ks) => {
                let missing = ks.missing_entries(None);
                if missing.is_empty() {
                    self.keys = Some(ks);
                } else {
                    self.keys_error = Some(format!("Entradas ausentes: {}", missing.join(", ")));
                }
            }
            Err(e) => self.keys_error = Some(e.message),
        }
        if self.mode == ImportMode::Manual && self.current_step() == WizardStep::SelectGame {
            if let Some(src) = self.selected_source_path.clone() {
                let keys = self.keys.clone();
                self.set_source(src, keys.as_ref());
            }
        }
    }

    pub fn set_source(&mut self, path: PathBuf, keys: Option<&KeyStore>) {
        self.mode = ImportMode::Manual;
        self.selected_source_path = Some(path.clone());
        self.source_error = None;
        self.detected_game = None;
        self.step = Some(WizardStep::SelectGame);
        match inspect_game_source(&path, keys) {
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
        let expected_cid = self
            .detected_game
            .as_ref()
            .and_then(|d| d.supported_spec.map(|s| s.content_id))
            .unwrap_or_else(|| default_title().content_id);
        match rap::validate_rap(&path, expected_cid) {
            Ok(val) => {
                self.rap_validation = Some(val);
            }
            Err(err) => {
                self.rap_error = Some(err);
            }
        }
    }

    pub fn reset_for_retry(&mut self) {
        self.handle = None;
        self.applied_result = false;
        self.step = Some(WizardStep::ReviewAndRun);
    }
}

pub fn render_import_wizard(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::section_heading(
        ui,
        "Assistente de Importação & Preparação",
        "Selecione diretamente um arquivo .ZIP contendo o .PKG e o .RAP de Sonic 4 (EU Retail — NPEB00153), ou importe-os manualmente.",
    );

    let step = app.wizard.current_step();

    if step != WizardStep::RunningOrDone {
        render_keys_card(app, ui);
        ui.add_space(10.0);
    }

    // Mode switcher (only when not currently running)
    if step != WizardStep::RunningOrDone {
        theme::card_frame().show(ui, |ui| {
            ui.horizontal_wrapped(|ui| {
                ui.label(RichText::new("Modo de Importação:").strong());
                if ui
                    .selectable_label(
                        app.wizard.mode == ImportMode::ZipBundle,
                        "📦  Arquivo .ZIP Completo (Recomendado — PKG + RAP)",
                    )
                    .clicked()
                {
                    app.wizard.mode = ImportMode::ZipBundle;
                    app.wizard.step = Some(WizardStep::SelectGame);
                }
                if ui
                    .selectable_label(
                        app.wizard.mode == ImportMode::Manual,
                        "🛠  Manual (.PKG + .RAP separados)",
                    )
                    .clicked()
                {
                    app.wizard.mode = ImportMode::Manual;
                    app.wizard.step = Some(WizardStep::SelectGame);
                }
            });
        });
        ui.add_space(10.0);
    }

    // Step indicator bar
    theme::card_frame().show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            if app.wizard.mode == ImportMode::ZipBundle {
                step_pill(
                    ui,
                    "1. Selecionar & Validar .ZIP",
                    step == WizardStep::SelectGame,
                    step != WizardStep::SelectGame,
                );
                ui.label(RichText::new("→").color(theme::TEXT_MUTED));
                step_pill(
                    ui,
                    "2. Confirmar Resumo",
                    step == WizardStep::ReviewAndRun,
                    step == WizardStep::RunningOrDone,
                );
                ui.label(RichText::new("→").color(theme::TEXT_MUTED));
                step_pill(
                    ui,
                    "3. Extração & Preparação",
                    step == WizardStep::RunningOrDone,
                    false,
                );
            } else {
                step_pill(
                    ui,
                    "1. Arquivo do Jogo",
                    step == WizardStep::SelectGame,
                    step as u8 > 0,
                );
                ui.label(RichText::new("→").color(theme::TEXT_MUTED));
                step_pill(
                    ui,
                    "2. Licença .RAP",
                    step == WizardStep::SelectRap,
                    step as u8 > 1,
                );
                ui.label(RichText::new("→").color(theme::TEXT_MUTED));
                step_pill(
                    ui,
                    "3. Revisão",
                    step == WizardStep::ReviewAndRun,
                    step as u8 > 2,
                );
                ui.label(RichText::new("→").color(theme::TEXT_MUTED));
                step_pill(
                    ui,
                    "4. Preparação",
                    step == WizardStep::RunningOrDone,
                    false,
                );
            }
        });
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

fn render_keys_card(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let ok = app.wizard.keys.is_some();
    let accent = if ok {
        theme::EMERALD_OK
    } else {
        theme::WARN_AMBER
    };
    theme::accent_card_frame(accent).show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            theme::status_badge(
                ui,
                if ok { "ARQUIVO DE CHAVES CARREGADO" } else { "ARQUIVO DE CHAVES NECESSÁRIO" },
                accent,
            );
            if ui
                .add(theme::primary_button(
                    if ok { "🔄  Trocar arquivo de chaves" } else { "🗝  Selecionar arquivo de chaves" },
                    Vec2::new(240.0, 32.0),
                ))
                .clicked()
            {
                if let Some(path) = rfd::FileDialog::new()
                    .set_title("Selecionar arquivo de chaves (formato scetool 'keys' + seções PKG/RAP)")
                    .pick_file()
                {
                    app.wizard.set_keys(path.clone());
                    if app.wizard.keys.is_some() {
                        app.config.keys_file = Some(path.to_string_lossy().to_string());
                        app.save_config();
                        app.logger.info(LogCategory::Import, "Arquivo de chaves carregado (valores não registrados).");
                    }
                }
            }
        });
        ui.label(
            RichText::new(
                "Este projeto não distribui chaves do PS3. Forneça o seu próprio arquivo de chaves; ele é usado só durante a importação e nunca é copiado nem registrado em log. Formato: docs/KEYS.md.",
            )
            .size(12.0)
            .color(theme::TEXT_SECONDARY),
        );
        if let Some(p) = &app.wizard.keys_path {
            ui.label(RichText::new(format!("Arquivo: {}", p.display())).size(12.0).color(theme::TEXT_MUTED));
        }
        if let Some(err) = &app.wizard.keys_error {
            ui.label(RichText::new(err).size(12.5).color(theme::ERR_CRIMSON));
        }
    });
}

fn step_pill(ui: &mut egui::Ui, label: &str, active: bool, completed: bool) {
    let color = if active {
        theme::ELECTRIC_BLUE
    } else if completed {
        theme::EMERALD_OK
    } else {
        theme::TEXT_MUTED
    };
    theme::status_badge(ui, label, color);
}

fn render_step_select_zip(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::card_frame().show(ui, |ui| {
        ui.label(
            RichText::new("Selecione o arquivo .ZIP do jogo (contendo .PKG + .RAP)")
                .size(16.0)
                .strong(),
        );
        ui.label(
            RichText::new(
                "Não é necessário extrair manualmente. O launcher detecta automaticamente o .PKG e o .RAP (na raiz ou em subpastas), valida a região EU Retail (NPEB00153) e prepara tudo com segurança.",
            )
            .size(13.0)
            .color(theme::TEXT_SECONDARY),
        );

        ui.add_space(12.0);
        ui.horizontal(|ui| {
            if ui
                .add(theme::gold_button(
                    "📦  Selecionar Arquivo .ZIP do Jogo",
                    Vec2::new(280.0, 42.0),
                ))
                .clicked()
            {
                if let Some(path) = rfd::FileDialog::new()
                    .add_filter("Game Archive (*.zip)", &["zip"])
                    .set_title("Selecionar arquivo .ZIP de Sonic 4 EU (PKG + RAP)")
                    .pick_file()
                {
                    app.wizard.set_zip(path);
                }
            }
        });

        if let Some(ref p) = app.wizard.selected_zip_path {
            ui.add_space(10.0);
            ui.label(
                RichText::new(format!("Arquivo selecionado: {}", p.display()))
                    .size(12.5)
                    .color(theme::TEXT_SECONDARY),
            );
        }

        if let Some(ref err) = app.wizard.zip_error {
            ui.add_space(10.0);
            theme::accent_card_frame(theme::ERR_CRIMSON).show(ui, |ui| {
                theme::status_badge(ui, "ZIP REJEITADO / INVÁLIDO", theme::ERR_CRIMSON);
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
            theme::accent_card_frame(accent).show(ui, |ui| {
                ui.horizontal_wrapped(|ui| {
                    theme::status_badge(
                        ui,
                        if ready {
                            "ZIP VALIDADO — PRONTO PARA IMPORTAR"
                        } else {
                            "VALIDAÇÃO FALHOU"
                        },
                        accent,
                    );
                    theme::status_badge(
                        ui,
                        &format!(
                            "{:.1} MiB ({} entrada(s))",
                            info.zip_size_bytes as f64 / (1024.0 * 1024.0),
                            info.entry_count
                        ),
                        theme::ELECTRIC_BLUE,
                    );
                });
                ui.add_space(8.0);
                if let Some(spec) = info.pkg.supported_spec {
                    ui.label(RichText::new(format!("Título: {}", spec.display_title)).strong());
                    ui.label(format!("Região: {}", spec.region.display_name()));
                }
                ui.label(format!("Title ID: {}", info.pkg.title_id));
                ui.label(format!("Content ID: {}", info.pkg.content_id));
                ui.label(format!(
                    "Pacote .PKG detectado: {} ({:.1} MiB)",
                    info.pkg.candidate.archive_path,
                    info.pkg.candidate.size as f64 / (1024.0 * 1024.0)
                ));
                ui.label(format!(
                    "Licença .RAP detectada: {} ({} bytes)",
                    info.rap.candidate.archive_path, info.rap.candidate.size
                ));
                ui.label(
                    RichText::new(format!("Status da licença: {}", info.rap.status_note))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                );
                if info.extra_files_count > 0 {
                    ui.label(
                        RichText::new(format!(
                            "Nota: {} arquivo(s) adicional(is) no ZIP serão ignorados por segurança.",
                            info.extra_files_count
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
        ui.add_enabled_ui(can_next, |ui| {
            if ui
                .add(theme::gold_button(
                    "Próximo: Confirmar & Preparar →",
                    Vec2::new(260.0, 42.0),
                ))
                .clicked()
            {
                app.wizard.step = Some(WizardStep::ReviewAndRun);
            }
        });
    });
}

fn render_step_select_game_manual(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::card_frame().show(ui, |ui| {
        ui.label(
            RichText::new("Passo 1 — Selecione o pacote .PKG do jogo")
                .size(16.0)
                .strong(),
        );
        ui.label(
            RichText::new(
                "Versão suportada: Sonic the Hedgehog 4: Episode I — Europe (Title ID: NPEB00153). Você também pode arrastar e soltar .zip, .pkg ou .rap nesta janela.",
            )
            .size(13.0)
            .color(theme::TEXT_SECONDARY),
        );

        ui.add_space(12.0);
        ui.horizontal(|ui| {
            if ui
                .add(theme::primary_button(
                    "📄  Selecionar Arquivo .PKG",
                    Vec2::new(220.0, 38.0),
                ))
                .clicked()
            {
                if let Some(path) = rfd::FileDialog::new()
                    .add_filter("PS3 Package (*.pkg)", &["pkg"])
                    .set_title("Selecionar pacote PS3 (.pkg) do Sonic 4 EU")
                    .pick_file()
                {
                    let keys = app.wizard.keys.clone();
                    app.wizard.set_source(path, keys.as_ref());
                }
            }
        });

        if let Some(ref p) = app.wizard.selected_source_path {
            ui.add_space(10.0);
            ui.label(
                RichText::new(format!("Selecionado: {}", p.display()))
                    .size(12.5)
                    .color(theme::TEXT_SECONDARY),
            );
        }

        if let Some(ref err) = app.wizard.source_error {
            ui.add_space(10.0);
            theme::accent_card_frame(theme::ERR_CRIMSON).show(ui, |ui| {
                theme::status_badge(ui, "ENTRADA INVÁLIDA", theme::ERR_CRIMSON);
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
            theme::accent_card_frame(accent).show(ui, |ui| {
                ui.horizontal(|ui| {
                    if is_ok {
                        theme::status_badge(ui, "VERSÃO SUPORTADA VALIDADA", theme::EMERALD_OK);
                    } else if det.supported_spec.is_none() {
                        theme::status_badge(ui, "VERSÃO NÃO SUPORTADA", theme::ERR_CRIMSON);
                    } else {
                        theme::status_badge(ui, "ARQUIVOS AUSENTES", theme::ERR_CRIMSON);
                    }
                    theme::status_badge(ui, "Pacote PS3 (.PKG)", theme::ELECTRIC_BLUE);
                });

                ui.add_space(8.0);
                ui.label(RichText::new(format!("Título detectado: {}", det.title)).strong());
                ui.label(format!("Title ID: {}", det.title_id));
                ui.label(format!("Content ID: {}", det.content_id));
                ui.label(format!("Versão: {}", det.app_version));
                ui.label(format!("Arquivos encontrados: {}", det.file_count));

                if let Some(spec) = det.supported_spec {
                    ui.label(
                        RichText::new(format!("Região verificada: {}", spec.region.display_name()))
                            .color(theme::EMERALD_OK),
                    );
                } else {
                    ui.add_space(6.0);
                    ui.label(
                        RichText::new(
                            "Esta edição não é suportada atualmente. Apenas Sonic the Hedgehog 4: Episode I — EU Retail (NPEB00153) é aceito.",
                        )
                        .color(theme::ERR_CRIMSON),
                    );
                }

                if !det.missing_files.is_empty() {
                    ui.add_space(6.0);
                    ui.label(
                        RichText::new(format!(
                            "Arquivos obrigatórios ausentes: {}",
                            det.missing_files.join(", ")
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
            if ui
                .add(theme::gold_button(
                    "Próximo: Licença .RAP →",
                    Vec2::new(220.0, 40.0),
                ))
                .clicked()
            {
                app.wizard.step = Some(WizardStep::SelectRap);
            }
        });
    });
}

fn render_step_select_rap(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let expected_rap = default_title().expected_rap_filename;
    theme::card_frame().show(ui, |ui| {
        ui.label(
            RichText::new("Passo 2 — Selecione o arquivo de licença .RAP")
                .size(16.0)
                .strong(),
        );
        ui.label(
            RichText::new(format!(
                "Forneça o arquivo .RAP da sua licença legal (esperado: {}). A validação estrutural é feita agora e a validação criptográfica definitiva ocorre na decriptação do EBOOT.BIN.",
                expected_rap
            ))
            .size(13.0)
            .color(theme::TEXT_SECONDARY),
        );

        ui.add_space(12.0);
        ui.horizontal(|ui| {
            let btn_label = if app.wizard.selected_rap_path.is_some() {
                "🔄  Substituir Arquivo .RAP"
            } else {
                "🔑  Selecionar Arquivo .RAP"
            };
            if ui
                .add(theme::primary_button(btn_label, Vec2::new(230.0, 38.0)))
                .clicked()
            {
                if let Some(path) = rfd::FileDialog::new()
                    .add_filter("PS3 License (*.rap)", &["rap"])
                    .set_title("Selecionar arquivo de licença .RAP")
                    .pick_file()
                {
                    app.wizard.set_rap(path);
                }
            }
        });

        if let Some(ref err) = app.wizard.rap_error {
            ui.add_space(10.0);
            theme::accent_card_frame(theme::ERR_CRIMSON).show(ui, |ui| {
                theme::status_badge(ui, "RAP INVÁLIDO", theme::ERR_CRIMSON);
                ui.add_space(4.0);
                ui.label(RichText::new(err).color(theme::TEXT_PRIMARY));
            });
        }

        if let Some(ref val) = app.wizard.rap_validation {
            ui.add_space(12.0);
            let ok = val.is_valid_structure && val.matches_content_id;
            let accent = if ok { theme::EMERALD_OK } else { theme::WARN_AMBER };
            theme::accent_card_frame(accent).show(ui, |ui| {
                theme::status_badge(
                    ui,
                    if ok {
                        "ESTRUTURA & ASSOCIAÇÃO VALIDADAS"
                    } else {
                        "CORRESPONDÊNCIA NÃO CONFIRMADA"
                    },
                    accent,
                );
                ui.add_space(6.0);
                ui.label(format!("Arquivo: {}", val.filename));
                ui.label(format!("Tamanho: {} bytes (estrutura válida)", val.size_bytes));
                ui.label(RichText::new(&val.summary).color(theme::TEXT_SECONDARY));
                if let Some(ref w) = val.warning {
                    ui.add_space(4.0);
                    ui.label(RichText::new(w).color(theme::WARN_AMBER));
                }
            });
        }

        ui.add_space(16.0);
        ui.horizontal(|ui| {
            if ui.button("← Voltar").clicked() {
                app.wizard.step = Some(WizardStep::SelectGame);
            }
            ui.add_space(8.0);
            let can_next = app
                .wizard
                .rap_validation
                .as_ref()
                .map(|r| r.is_valid_structure && r.matches_content_id)
                .unwrap_or(false);
            ui.add_enabled_ui(can_next, |ui| {
                if ui
                    .add(theme::gold_button("Próximo: Revisão →", Vec2::new(200.0, 40.0)))
                    .clicked()
                {
                    app.wizard.step = Some(WizardStep::ReviewAndRun);
                }
            });
        });
    });
}

fn render_step_review(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::card_frame().show(ui, |ui| {
        ui.label(
            RichText::new("Confirmar Resumo & Iniciar Preparação")
                .size(16.5)
                .strong(),
        );
        ui.add_space(8.0);

        if app.wizard.mode == ImportMode::ZipBundle {
            if let Some(ref info) = app.wizard.zip_inspection {
                if let Some(spec) = info.pkg.supported_spec {
                    ui.label(RichText::new(format!("Jogo: {}", spec.display_title)).strong());
                    ui.label(format!("Região: {}", spec.region.display_name()));
                }
                ui.label(format!("Title ID: {} ({})", info.pkg.title_id, info.pkg.content_id));
                ui.label(format!("Arquivo ZIP: {}", info.zip_path.display()));
                ui.label(format!("PKG interno: {}", info.pkg.candidate.archive_path));
                ui.label(format!("RAP interno: {}", info.rap.candidate.archive_path));
                ui.label(
                    RichText::new("Status: Validação prévia OK (criptografia será confirmada na decriptação do EBOOT.BIN)")
                        .color(theme::EMERALD_OK),
                );
            }
        } else {
            if let Some(ref det) = app.wizard.detected_game {
                ui.label(format!("Jogo: {} ({})", det.title, det.title_id));
                ui.label(format!("Origem: {}", det.path.display()));
            }
            if let Some(ref rap) = app.wizard.rap_validation {
                ui.label(format!("Licença .RAP: {} (16 bytes — estrutura validada)", rap.filename));
            }
        }

        ui.label(format!(
            "Destino da preparação: {}",
            app.paths.game_prepared_dir("NPEB00153").display()
        ));

        ui.add_space(10.0);
        if app.wizard.keys.is_none() {
            ui.label(
                RichText::new("Selecione um arquivo de chaves válido (cartão acima) para continuar.")
                    .color(theme::WARN_AMBER),
            );
        }
        if app.toolchain.promoted_runtime_exe.is_none() {
            ui.label(
                RichText::new("Runtime não encontrado: a pasta Runtime\\ deve estar ao lado do launcher.")
                    .color(theme::ERR_CRIMSON),
            );
        }

        ui.add_space(14.0);
        ui.horizontal(|ui| {
            if ui.button("← Voltar").clicked() {
                app.wizard.step = Some(if app.wizard.mode == ImportMode::ZipBundle {
                    WizardStep::SelectGame
                } else {
                    WizardStep::SelectRap
                });
            }
            ui.add_space(8.0);
            let can_run = app.wizard.keys.is_some() && app.toolchain.promoted_runtime_exe.is_some();
            if ui
                .add_enabled(can_run, theme::gold_button(
                    "⚡  Confirmar e Preparar Jogo",
                    Vec2::new(260.0, 44.0),
                ))
                .clicked()
            {
                let input_opt = if app.wizard.mode == ImportMode::ZipBundle {
                    app.wizard
                        .zip_inspection
                        .clone()
                        .map(PipelineInput::ZipArchive)
                } else if let (Some(src), Some(rap)) = (
                    app.wizard.selected_source_path.clone(),
                    app.wizard.selected_rap_path.clone(),
                ) {
                    Some(PipelineInput::Manual {
                        source_path: src,
                        rap_path: rap,
                    })
                } else {
                    None
                };

                if let (Some(input), Some(keys_file)) = (input_opt, app.wizard.keys_path.clone()) {
                    let req = PipelineRequest {
                        input,
                        keys_file,
                        paths: app.paths.clone(),
                        toolchain: app.toolchain.clone(),
                    };
                    app.logger.info(
                        LogCategory::Import,
                        "Usuário confirmou e iniciou pipeline de importação e preparação.",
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
        ui.label("Nenhuma preparação em andamento.");
        return;
    };

    if snap.running {
        ui.ctx()
            .request_repaint_after(std::time::Duration::from_millis(120));
    }

    if !snap.running && !app.wizard.applied_result {
        if let Some(ref rec) = snap.result {
            app.config
                .installed_games
                .insert(rec.title_id.clone(), rec.clone());
            app.config.selected_title_id = rec.title_id.clone();
            app.save_config();
            app.reload_game_artwork(ui.ctx());
            app.wizard.applied_result = true;
            app.show_toast("Sonic 4 EU preparado e pronto para jogar!", false);
        }
    }

    theme::card_frame().show(ui, |ui| {
        let color = match snap.stage {
            PipelineStage::Completed => theme::EMERALD_OK,
            PipelineStage::Cancelled => theme::WARN_AMBER,
            PipelineStage::Failed => theme::ERR_CRIMSON,
            _ => theme::ELECTRIC_BLUE,
        };
        ui.horizontal(|ui| {
            theme::status_badge(ui, snap.stage.label_pt(), color);
            ui.label(
                RichText::new(format!("{:.0}%", snap.progress * 100.0))
                    .strong()
                    .color(color),
            );
            if snap.running {
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui
                        .add(theme::danger_button("Cancelar", Vec2::new(110.0, 30.0)))
                        .clicked()
                    {
                        if let Some(ref h) = app.wizard.handle {
                            h.request_cancel();
                        }
                    }
                });
            }
        });
        ui.add_space(10.0);

        ui.add(
            egui::ProgressBar::new(snap.progress)
                .text(&snap.detail)
                .animate(snap.running),
        );

        if let Some(ref err) = snap.error {
            ui.add_space(10.0);
            let box_col = if snap.stage == PipelineStage::Cancelled {
                theme::WARN_AMBER
            } else {
                theme::ERR_CRIMSON
            };
            theme::accent_card_frame(box_col).show(ui, |ui| {
                ui.label(
                    RichText::new(if snap.stage == PipelineStage::Cancelled {
                        "Preparação cancelada:"
                    } else {
                        "Falha na preparação:"
                    })
                    .strong()
                    .color(box_col),
                );
                ui.label(err);
                ui.label(
                    RichText::new(
                        "Arquivos temporários foram limpos automaticamente e qualquer instalação anterior foi preservada.",
                    )
                    .size(12.0)
                    .color(theme::TEXT_MUTED),
                );
            });
        }

        ui.add_space(12.0);
        ui.label(
            RichText::new("Log da Preparação:")
                .strong()
                .color(theme::TEXT_SECONDARY),
        );
        egui::ScrollArea::vertical()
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
            ui.horizontal(|ui| {
                if snap.stage == PipelineStage::Completed {
                    if ui
                        .add(theme::gold_button(
                            "▶  Ir para Tela Principal e Jogar",
                            Vec2::new(260.0, 42.0),
                        ))
                        .clicked()
                    {
                        app.active_tab = NavTab::Home;
                    }
                    if ui.button("Configurar Gráficos").clicked() {
                        app.active_tab = NavTab::Graphics;
                    }
                } else {
                    if ui
                        .add(theme::primary_button(
                            "🔄  Tentar Novamente",
                            Vec2::new(190.0, 40.0),
                        ))
                        .clicked()
                    {
                        app.wizard.reset_for_retry();
                    }
                    if ui.button("Escolher Outros Arquivos").clicked() {
                        app.wizard.handle = None;
                        app.wizard.step = Some(WizardStep::SelectGame);
                    }
                }
            });
        }
    });
}
