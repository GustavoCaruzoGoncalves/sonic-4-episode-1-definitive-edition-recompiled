use crate::app::{LauncherApp, NavTab};
use crate::catalog::{default_title, GameInstallStatus, SUPPORTED_TITLES};
use crate::game_format::{rap, sha256_file};
use crate::i18n;
use crate::logging::LogCategory;
use crate::paths::AppPaths;
use crate::runtime::open_in_explorer;
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};
use std::fs;
use std::path::{Path, PathBuf};

pub fn render_games(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let title = i18n::t("games.title");
    let subtitle = i18n::t("games.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new(i18n::t("games.supported")).size(16.0).strong());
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
                    theme::status_badge(ui, i18n::t("status.not_imported"), theme::TEXT_MUTED);
                }
            });
        }
        ui.add_space(4.0);
        ui.label(
            RichText::new(i18n::t("games.supported_note"))
                .size(12.0)
                .color(theme::TEXT_MUTED),
        );
    });

    ui.add_space(12.0);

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
                &i18n::t("games.title_content"),
                &format!("{} / {}", rec.title_id, rec.content_id),
            );
            detail_row(ui, &i18n::t("games.version"), &rec.app_version);
            detail_row(
                ui,
                &i18n::t("games.origin"),
                &format!("{} ({})", rec.source_path, rec.source_kind),
            );
            detail_row(
                ui,
                &i18n::t("games.rap_license"),
                &format!(
                    "{} ({})",
                    rec.rap_filename
                        .as_deref()
                        .unwrap_or(&i18n::t("games.rap_absent")),
                    if rec.rap_valid {
                        i18n::t("games.rap_valid")
                    } else {
                        i18n::t("games.rap_invalid")
                    }
                ),
            );
            detail_row(ui, &i18n::t("games.prepared_dir"), &rec.prepared_dir);
            detail_row(ui, &i18n::t("games.build_runtime"), &rec.build_identity);
            detail_row(ui, &i18n::t("games.elf_sha"), &rec.elf_sha256);
            detail_row(ui, &i18n::t("games.runtime_sha"), &rec.runtime_exe_sha256);
            detail_row(
                ui,
                &i18n::t("games.prepared_at"),
                &i18n::format_datetime_local(&rec.prepared_at),
            );

            ui.add_space(12.0);
            ui.horizontal_wrapped(|ui| {
                let verify = i18n::t("games.verify");
                if ui
                    .add(theme::primary_button(&verify, Vec2::new(170.0, 36.0)))
                    .clicked()
                {
                    verify_installation(app, &rec.title_id);
                }
                if ui.button(i18n::t("games.replace_rap")).clicked() {
                    if let Some(path) = rfd::FileDialog::new()
                        .add_filter("PS3 License (*.rap)", &["rap"])
                        .pick_file()
                    {
                        replace_rap(app, &rec.title_id, &path);
                    }
                }
                if ui.button(i18n::t("games.reimport")).clicked() {
                    app.wizard.handle = None;
                    app.wizard.step = None;
                    app.active_tab = NavTab::ImportWizard;
                }
                if ui.button(i18n::t("games.open_folder")).clicked() {
                    open_in_explorer(Path::new(&rec.prepared_dir));
                }
                let remove = i18n::t("games.remove");
                if ui
                    .add(theme::danger_button(&remove, Vec2::new(160.0, 36.0)))
                    .clicked()
                {
                    app.confirm_remove_title = Some(rec.title_id.clone());
                }
            });
        });
    } else {
        theme::card_frame().show(ui, |ui| {
            ui.label(
                RichText::new(i18n::t("games.none"))
                    .size(15.0)
                    .color(theme::TEXT_SECONDARY),
            );
            ui.add_space(8.0);
            let import = i18n::t("games.import_eu");
            if ui
                .add(theme::gold_button(&import, Vec2::new(260.0, 40.0)))
                .clicked()
            {
                app.active_tab = NavTab::ImportWizard;
            }
        });
    }

    ui.add_space(12.0);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new(i18n::t("games.data_dir")).size(16.0).strong());
        ui.label(
            RichText::new(i18n::t("games.data_help"))
                .size(12.5)
                .color(theme::TEXT_SECONDARY),
        );
        ui.add_space(6.0);
        ui.label(
            RichText::new(i18n::tf(
                "games.current_folder",
                &[("path", &app.paths.data_root.display().to_string())],
            ))
            .monospace()
            .size(12.5),
        );
        ui.add_space(8.0);
        ui.horizontal(|ui| {
            if ui.button(i18n::t("games.change_dir")).clicked() {
                if let Some(dir) = rfd::FileDialog::new()
                    .set_title(i18n::t("games.pick_dir"))
                    .pick_folder()
                {
                    app.config.custom_data_dir = Some(dir.to_string_lossy().to_string());
                    app.paths = AppPaths::new(dir);
                    let _ = app.paths.ensure_base_dirs();
                    app.save_config();
                    app.show_toast(&i18n::t("games.dir_updated"), false);
                }
            }
            if ui.button(i18n::t("games.open_data")).clicked() {
                open_in_explorer(&app.paths.data_root);
            }
            if app.config.custom_data_dir.is_some() && ui.button(i18n::t("games.reset_dir")).clicked()
            {
                app.config.custom_data_dir = None;
                app.paths = AppPaths::new(AppPaths::default_data_root());
                let _ = app.paths.ensure_base_dirs();
                app.save_config();
                app.show_toast(&i18n::t("games.dir_reset"), false);
            }
        });
    });

    if let Some(tid) = app.confirm_remove_title.clone() {
        egui::Window::new(i18n::t("games.confirm_remove"))
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
            .show(ui.ctx(), |ui| {
                ui.label(i18n::tf("games.confirm_remove_q", &[("id", &tid)]));
                ui.label(
                    RichText::new(i18n::t("games.confirm_remove_note"))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                );
                ui.add_space(10.0);
                ui.horizontal(|ui| {
                    let yes = i18n::t("games.yes_remove");
                    if ui
                        .add(theme::danger_button(&yes, Vec2::new(130.0, 34.0)))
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
                                i18n::tf("games.log_removed", &[("id", &tid)]),
                            );
                            app.show_toast(&i18n::t("games.removed"), false);
                        }
                        app.confirm_remove_title = None;
                    }
                    if ui.button(i18n::t("common.cancel")).clicked() {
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
        issues.push(if cfg!(target_os = "windows") {
            i18n::t("games.runtime_missing_win")
        } else {
            i18n::t("games.runtime_missing_linux")
        });
    } else if let Ok(h) = sha256_file(exe) {
        if !h.eq_ignore_ascii_case(&rec.runtime_exe_sha256) {
            issues.push(i18n::t("games.runtime_hash"));
        }
    }

    if !elf.is_file() {
        issues.push(i18n::t("games.elf_missing"));
    } else if let Ok(h) = sha256_file(elf) {
        if !h.eq_ignore_ascii_case(&rec.elf_sha256) {
            issues.push(i18n::t("games.elf_hash"));
        }
    }

    if !cpk.is_file() {
        issues.push(i18n::t("games.cpk_missing"));
    }

    if issues.is_empty() {
        app.logger.info(
            LogCategory::Launcher,
            i18n::tf("games.log_verify_ok", &[("id", title_id)]),
        );
        app.show_toast(&i18n::t("games.verify_ok"), false);
    } else {
        let msg = i18n::tf("games.verify_fail", &[("issues", &issues.join("; "))]);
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
                app.show_toast(
                    &i18n::tf("games.rap_save_fail", &[("err", &e.to_string())]),
                    true,
                );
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
                i18n::t("games.log_rap_replaced"),
            );
            app.show_toast(&i18n::t("games.rap_replaced"), false);
        }
        Ok(val) => {
            app.show_toast(
                val.warning
                    .as_deref()
                    .unwrap_or(&i18n::t("games.rap_mismatch")),
                true,
            );
        }
        Err(err) => {
            app.show_toast(&err, true);
        }
    }
}
