use crate::app::{LauncherApp, NavTab};
use crate::catalog::{default_title, GameInstallStatus, SUPPORTED_TITLES};
use crate::game_format::{rap, sha256_file};
use crate::logging::LogCategory;
use crate::paths::AppPaths;
use crate::runtime::open_in_explorer;
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};
use std::fs;
use std::path::{Path, PathBuf};

pub fn render_games(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::section_heading(
        ui,
        "Gerenciamento de Jogos & Diretório de Dados",
        "Gerencie sua instalação preparada, substitua a licença .RAP, valide integridade ou personalize o diretório de dados.",
    );

    // Supported titles catalog overview
    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new("Títulos Suportados").size(16.0).strong());
        ui.add_space(6.0);
        for spec in SUPPORTED_TITLES {
            let rec = app.config.installed_games.get(spec.title_id).cloned();
            ui.horizontal_wrapped(|ui| {
                theme::status_badge(ui, spec.title_id, theme::ELECTRIC_BLUE);
                ui.label(RichText::new(spec.display_title).strong());
                ui.label(
                    RichText::new(format!("— {}", spec.region.display_name()))
                        .color(theme::TEXT_SECONDARY),
                );
                if let Some(ref r) = rec {
                    let col = if r.status == GameInstallStatus::PreparedReady {
                        theme::EMERALD_OK
                    } else {
                        theme::WARN_AMBER
                    };
                    theme::status_badge(ui, r.status.label_pt(), col);
                } else {
                    theme::status_badge(ui, "Não importado", theme::TEXT_MUTED);
                }
            });
        }
        ui.add_space(4.0);
        ui.label(
            RichText::new(
                "Arquitetura preparada para futuras regiões/edições. No momento, apenas a edição EU Retail verificada (NPEB00153) é suportada.",
            )
            .size(12.0)
            .color(theme::TEXT_MUTED),
        );
    });

    ui.add_space(12.0);

    // Installed Game Details
    let rec_opt = app.selected_game_record().cloned();
    if let Some(rec) = rec_opt {
        theme::card_frame().show(ui, |ui| {
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new(format!("{} ({})", rec.title, rec.title_id))
                        .size(17.0)
                        .strong(),
                );
                theme::status_badge(ui, rec.region.display_name(), theme::ELECTRIC_BLUE);
            });
            ui.add_space(8.0);

            detail_row(
                ui,
                "Title ID / Content ID",
                &format!("{} / {}", rec.title_id, rec.content_id),
            );
            detail_row(ui, "Versão do Jogo", &rec.app_version);
            detail_row(
                ui,
                "Origem",
                &format!("{} ({})", rec.source_path, rec.source_kind),
            );
            detail_row(
                ui,
                "Licença .RAP",
                &format!(
                    "{} ({})",
                    rec.rap_filename.as_deref().unwrap_or("Ausente"),
                    if rec.rap_valid {
                        "Válida"
                    } else {
                        "Inválida"
                    }
                ),
            );
            detail_row(ui, "Pasta Preparada", &rec.prepared_dir);
            detail_row(ui, "Build do Runtime", &rec.build_identity);
            detail_row(ui, "ELF SHA-256", &rec.elf_sha256);
            detail_row(ui, "Runtime SHA-256", &rec.runtime_exe_sha256);
            detail_row(ui, "Data da Preparação", &rec.prepared_at);

            ui.add_space(12.0);
            ui.horizontal_wrapped(|ui| {
                if ui
                    .add(theme::primary_button(
                        "Verificar Integridade",
                        Vec2::new(170.0, 36.0),
                    ))
                    .clicked()
                {
                    verify_installation(app, &rec.title_id);
                }
                if ui.button("Substituir Licença .RAP").clicked() {
                    if let Some(path) = rfd::FileDialog::new()
                        .add_filter("PS3 License (*.rap)", &["rap"])
                        .pick_file()
                    {
                        replace_rap(app, &rec.title_id, &path);
                    }
                }
                if ui.button("Reimportar / Re-preparar").clicked() {
                    app.wizard.handle = None;
                    app.wizard.step = None;
                    app.active_tab = NavTab::ImportWizard;
                }
                if ui.button("Abrir Pasta do Jogo").clicked() {
                    open_in_explorer(Path::new(&rec.prepared_dir));
                }
                if ui
                    .add(theme::danger_button(
                        "Remover Instalação",
                        Vec2::new(160.0, 36.0),
                    ))
                    .clicked()
                {
                    app.confirm_remove_title = Some(rec.title_id.clone());
                }
            });
        });
    } else {
        theme::card_frame().show(ui, |ui| {
            ui.label(
                RichText::new("Nenhuma instalação registrada ainda.")
                    .size(15.0)
                    .color(theme::TEXT_SECONDARY),
            );
            ui.add_space(8.0);
            if ui
                .add(theme::gold_button(
                    "Importar Sonic 4 EU (NPEB00153)",
                    Vec2::new(260.0, 40.0),
                ))
                .clicked()
            {
                app.active_tab = NavTab::ImportWizard;
            }
        });
    }

    ui.add_space(12.0);

    // Custom Data Directory Card
    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new("Diretório de Dados do Launcher").size(16.0).strong());
        ui.label(
            RichText::new(
                "Todos os jogos preparados, licenças locais, saves, caches de shader e logs ficam separados dos binários do launcher.",
            )
            .size(12.5)
            .color(theme::TEXT_SECONDARY),
        );
        ui.add_space(6.0);
        ui.label(
            RichText::new(format!("Pasta atual: {}", app.paths.data_root.display()))
                .monospace()
                .size(12.5),
        );
        ui.add_space(8.0);
        ui.horizontal(|ui| {
            if ui.button("Alterar Diretório de Dados...").clicked() {
                if let Some(dir) = rfd::FileDialog::new()
                    .set_title("Escolher diretório de dados Sonic4Recomp")
                    .pick_folder()
                {
                    app.config.custom_data_dir = Some(dir.to_string_lossy().to_string());
                    app.paths = AppPaths::new(dir);
                    let _ = app.paths.ensure_base_dirs();
                    app.save_config();
                    app.show_toast("Diretório de dados atualizado com sucesso.", false);
                }
            }
            if ui.button("Abrir Pasta de Dados").clicked() {
                open_in_explorer(&app.paths.data_root);
            }
            if app.config.custom_data_dir.is_some() && ui.button("Voltar ao Padrão").clicked() {
                app.config.custom_data_dir = None;
                app.paths = AppPaths::new(AppPaths::default_data_root());
                let _ = app.paths.ensure_base_dirs();
                app.save_config();
                app.show_toast("Diretório de dados restaurado para o padrão.", false);
            }
        });
    });

    // Confirmation modal for destructive removal
    if let Some(tid) = app.confirm_remove_title.clone() {
        egui::Window::new("Confirmar Remoção da Instalação")
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
            .show(ui.ctx(), |ui| {
                ui.label(format!(
                    "Deseja remover a instalação preparada de {}?",
                    tid
                ));
                ui.label(
                    RichText::new(
                        "Os arquivos originais (.pkg ou pasta de origem) fora do launcher NÃO serão apagados.",
                    )
                    .size(12.0)
                    .color(theme::TEXT_SECONDARY),
                );
                ui.add_space(10.0);
                ui.horizontal(|ui| {
                    if ui
                        .add(theme::danger_button("Sim, Remover", Vec2::new(130.0, 34.0)))
                        .clicked()
                    {
                        if let Some(rec) = app.config.installed_games.remove(&tid) {
                            let prep = PathBuf::from(&rec.prepared_dir);
                            if prep.is_dir() {
                                let _ = fs::remove_dir_all(&prep);
                            }
                            app.save_config();
                            app.icon_texture = None;
                            app.pic1_texture = None;
                            app.logger.info(
                                LogCategory::Launcher,
                                format!("Instalação preparada {} removida pelo usuário.", tid),
                            );
                            app.show_toast("Instalação removida.", false);
                        }
                        app.confirm_remove_title = None;
                    }
                    if ui.button("Cancelar").clicked() {
                        app.confirm_remove_title = None;
                    }
                });
            });
    }
}

fn detail_row(ui: &mut egui::Ui, label: &str, value: &str) {
    ui.horizontal_wrapped(|ui| {
        ui.label(
            RichText::new(format!("{}:", label))
                .size(12.5)
                .color(theme::TEXT_MUTED),
        );
        ui.label(RichText::new(value).size(12.5).color(theme::TEXT_PRIMARY));
    });
}

fn verify_installation(app: &mut LauncherApp, title_id: &str) {
    let Some(rec) = app.config.installed_games.get(title_id).cloned() else {
        return;
    };
    let mut issues = Vec::new();
    let exe = Path::new(&rec.runtime_exe_path);
    let elf = Path::new(&rec.elf_path);
    let cpk = Path::new(&rec.vfs_root)
        .join("PS3_GAME")
        .join("USRDIR")
        .join("data.cpk");

    if !exe.is_file() {
        issues.push("ps3-native-module.exe ausente".to_string());
    } else if let Ok(h) = sha256_file(exe) {
        if !h.eq_ignore_ascii_case(&rec.runtime_exe_sha256) {
            issues.push("SHA-256 do runtime divergiu do manifesto".to_string());
        }
    }

    if !elf.is_file() {
        issues.push("EU_Retail.ELF ausente".to_string());
    } else if let Ok(h) = sha256_file(elf) {
        if !h.eq_ignore_ascii_case(&rec.elf_sha256) {
            issues.push("SHA-256 do ELF divergiu do manifesto".to_string());
        }
    }

    if !cpk.is_file() {
        issues.push("PS3_GAME/USRDIR/data.cpk ausente".to_string());
    }

    if issues.is_empty() {
        app.logger.info(
            LogCategory::Launcher,
            format!(
                "Verificação de integridade de {} concluída sem erros.",
                title_id
            ),
        );
        app.show_toast(
            "Integridade validada: todos os arquivos e hashes conferem!",
            false,
        );
    } else {
        let msg = format!("Problemas detectados: {}", issues.join("; "));
        app.logger.error(LogCategory::Launcher, msg.clone());
        if let Some(r) = app.config.installed_games.get_mut(title_id) {
            r.status = GameInstallStatus::PreparationFailed;
            r.last_error = Some(msg.clone());
        }
        app.save_config();
        app.show_toast(&msg, true);
    }
}

fn replace_rap(app: &mut LauncherApp, title_id: &str, new_rap: &Path) {
    let spec = default_title();
    match rap::validate_rap(new_rap, spec.content_id) {
        Ok(val) if val.is_valid_structure && val.matches_content_id => {
            let _ = app.paths.ensure_game_dirs(title_id);
            let lic_dest = app
                .paths
                .game_license_dir(title_id)
                .join(spec.expected_rap_filename);
            if let Err(e) = fs::copy(new_rap, &lic_dest) {
                app.show_toast(&format!("Falha ao salvar RAP: {e}"), true);
                return;
            }
            if let Some(rec) = app.config.installed_games.get_mut(title_id) {
                let raps_dir = Path::new(&rec.vfs_root)
                    .join("PS3_GAME")
                    .join("USRDIR")
                    .join("raps");
                let _ = fs::create_dir_all(&raps_dir);
                let _ = fs::copy(new_rap, raps_dir.join(spec.expected_rap_filename));

                let exdata_dir = Path::new(&rec.state_dir)
                    .join("dev_hdd0")
                    .join("home")
                    .join("00000001")
                    .join("exdata");
                let _ = fs::create_dir_all(&exdata_dir);
                let _ = fs::copy(new_rap, exdata_dir.join(spec.expected_rap_filename));

                rec.rap_filename = Some(val.filename);
                rec.rap_valid = true;
            }
            app.save_config();
            app.logger.info(
                LogCategory::Launcher,
                "Licença .RAP substituída e validada com sucesso.",
            );
            app.show_toast("Licença .RAP substituída e validada!", false);
        }
        Ok(val) => {
            app.show_toast(
                val.warning
                    .as_deref()
                    .unwrap_or("RAP não corresponde ao Content ID esperado."),
                true,
            );
        }
        Err(err) => {
            app.show_toast(&err, true);
        }
    }
}
