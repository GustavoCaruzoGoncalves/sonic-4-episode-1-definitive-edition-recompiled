use crate::app::{LauncherApp, NavTab};
use crate::catalog::{default_title, GameInstallStatus, SUPPORTED_TITLES};
use crate::game_format::{rap, sha256_file};
use crate::i18n;
use crate::logging::LogCategory;
use crate::paths::AppPaths;
use crate::platform::{self, prepared, PickKind, HANDHELD};
use crate::runtime::open_in_explorer;
use crate::ui::{layout, theme};
use eframe::egui::{self, RichText, Vec2};
use std::fs;
use std::path::{Path, PathBuf};

pub fn render_games(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::section_heading(ui, &i18n::t("settings.game"), "");

    edition_choice(app, ui);
    let rec_opt = app.selected_game_record().cloned();
    if let Some(rec) = rec_opt {
        theme::card(ui, |ui| {
            let ready = rec.status == GameInstallStatus::PreparedReady;
            ui.label(RichText::new(&rec.title).size(17.0).family(theme::bold()));
            ui.horizontal_wrapped(|ui| {
                theme::status_badge(ui, rec.status.label_pt(), if ready { theme::EMERALD_OK } else { theme::WARN_AMBER });
                let (license, color) = if rec.is_locked_trial() {
                    ("games.trial", theme::WARN_AMBER)
                } else if rec.rap_valid {
                    ("games.rap_valid", theme::TEXT_SECONDARY)
                } else {
                    ("games.rap_invalid", theme::ERR_CRIMSON)
                };
                let license = format!("{}: {}", i18n::t("games.rap_license"), i18n::t(license));
                ui.label(RichText::new(license).size(13.0).color(color));
            });
            if let Some(err) = &rec.last_error {
                ui.label(RichText::new(i18n::tf("home.last_error", &[("err", err)])).color(theme::ERR_CRIMSON));
            }
            if rec.is_locked_trial() {
                ui.label(RichText::new(i18n::t("games.trial_help")).size(13.0).color(theme::TEXT_SECONDARY));
            }
            ui.add_space(6.0);
            detail_row(ui, &i18n::t("games.version"), &match rec.app_version.trim() {
                "" => rec.region.display_name().to_string(),
                version => format!("{version} · {}", rec.region.display_name()),
            });
            detail_row(ui, &i18n::t("games.prepared_at"), &i18n::format_datetime_local(&rec.prepared_at));
            ui.collapsing(i18n::t("settings.advanced"), |ui| {
                let absent = i18n::t("games.rap_absent");
                for (key, value) in [
                    ("games.title_content", format!("{} / {}", rec.title_id, rec.content_id)),
                    ("games.origin", format!("{} ({})", rec.source_path, rec.source_kind)),
                    ("games.rap_license", rec.rap_filename.clone().unwrap_or(absent)),
                    ("games.prepared_dir", rec.prepared_dir.clone()),
                    ("games.build_runtime", rec.build_identity.clone()),
                    ("games.elf_sha", rec.elf_sha256.clone()),
                    ("games.runtime_sha", rec.runtime_exe_sha256.clone()),
                ] {
                    detail_row(ui, &i18n::t(key), &value);
                }
            });

            ui.add_space(12.0);
            ui.horizontal_wrapped(|ui| {
                let verify = i18n::t("games.verify");
                if ui
                    .add(theme::primary_button(&verify, Vec2::new(170.0, 36.0)))
                    .clicked()
                {
                    verify_installation(app, &rec.title_id);
                }
                // The licence of a trial edition comes in a package: it is imported.
                let trial = rec.spec().is_some_and(|s| s.is_trial());
                if !trial && layout::button(ui, i18n::t("games.replace_rap")).clicked() {
                    platform::pick(PickKind::ReplaceRap);
                }
                let import = if rec.is_locked_trial() { "games.unlock" } else { "games.reimport" };
                if layout::button(ui, i18n::t(import)).clicked() {
                    app.wizard.handle = None;
                    app.wizard.step = None;
                    app.active_tab = NavTab::ImportWizard;
                }
                if !HANDHELD && layout::button(ui, i18n::t("games.open_folder")).clicked() {
                    open_in_explorer(Path::new(&rec.prepared_dir));
                }
                let remove = i18n::t("games.remove");
                layout::fit(ui, 160.0);
                if ui
                    .add(theme::danger_button(&remove, Vec2::new(160.0, 36.0)))
                    .clicked()
                {
                    app.confirm_remove_title = Some(rec.title_id.clone());
                }
            });
        });
    } else {
        theme::card(ui, |ui| {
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

    theme::card(ui, |ui| {
        ui.label(RichText::new(i18n::t("games.data_dir")).size(16.0).family(theme::bold()));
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
        if HANDHELD {
            ui.label(
                RichText::new(i18n::t("games.android_storage"))
                    .size(12.5)
                    .color(theme::TEXT_MUTED),
            );
            return;
        }
        ui.horizontal_wrapped(|ui| {
            if layout::button(ui, i18n::t("games.change_dir")).clicked() {
                platform::pick(PickKind::DataDir);
            }
            if layout::button(ui, i18n::t("games.open_data")).clicked() {
                open_in_explorer(&app.paths.data_root);
            }
            if app.config.custom_data_dir.is_some() && layout::button(ui, i18n::t("games.reset_dir")).clicked()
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
        let window = egui::Window::new(i18n::t("games.confirm_remove"))
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, Vec2::ZERO)
            .show(ui.ctx(), |ui| {
                ui.set_max_width((ui.ctx().content_rect().width() - 80.0).min(460.0));
                #[cfg(switch)]
                crate::ui::pad_nav::claim_first(ui.ctx());
                ui.label(i18n::tf("games.confirm_remove_q", &[("id", &tid)]));
                ui.label(
                    RichText::new(i18n::t(if HANDHELD {
                        "games.confirm_remove_android"
                    } else {
                        "games.confirm_remove_note"
                    }))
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
                            if let Err(e) =
                                prepared::remove_game_files(Path::new(&rec.prepared_dir))
                            {
                                app.logger.error(LogCategory::Launcher, e.to_string());
                            }
                            if let Some(other) = app.config.installed_games.keys().next().cloned() {
                                app.config.selected_title_id = other;
                            }
                            app.save_config();
                            app.reload_game_artwork(ui.ctx());
                            app.logger.info(
                                LogCategory::Launcher,
                                i18n::tf("games.log_removed", &[("id", &tid)]),
                            );
                            app.show_toast(&i18n::t("games.removed"), false);
                        }
                        app.confirm_remove_title = None;
                    }
                    if layout::button(ui, i18n::t("common.cancel")).clicked() {
                        app.confirm_remove_title = None;
                    }
                });
            });
        #[cfg(switch)]
        if let Some(window) = &window {
            ui.ctx().memory_mut(|m| m.set_modal_layer(window.response.layer_id));
        }
        let _ = window;
    }
}

/// Several editions can be installed; each keeps its own files and saves.
fn edition_choice(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let installed: Vec<(&str, String)> = SUPPORTED_TITLES
        .iter()
        .filter(|s| app.config.installed_games.contains_key(s.title_id))
        .map(|s| (s.title_id, s.region.display_name()))
        .collect();
    if installed.len() < 2 {
        return;
    }
    let selected = app.config.selected_title_id.clone();
    let mut chosen = selected.as_str();
    ui.label(RichText::new(i18n::t("games.edition")).size(13.0).color(theme::TEXT_SECONDARY));
    if layout::segments(ui, &mut chosen, &installed) && !app.runtime.is_running() {
        app.select_game(ui.ctx(), chosen);
    }
    ui.add_space(10.0);
}

/// Android reinstalls move the native library folder, so its path is resolved now.
fn runtime_library_path(title_id: &str, recorded: &str) -> PathBuf {
    if HANDHELD {
        if let Some(lib) = crate::paths::DiscoveredToolchain::discover().runtime_for(title_id) {
            return lib.clone();
        }
    }
    PathBuf::from(recorded)
}

pub fn change_data_dir(app: &mut LauncherApp, dir: PathBuf) {
    app.config.custom_data_dir = Some(dir.to_string_lossy().to_string());
    app.paths = AppPaths::new(dir);
    let _ = app.paths.ensure_base_dirs();
    app.save_config();
    app.show_toast(&i18n::t("games.dir_updated"), false);
}

fn detail_row(ui: &mut egui::Ui, label: &str, value: &str) {
    layout::text_row(ui, label, value, 12.5);
}

fn verify_installation(app: &mut LauncherApp, title_id: &str) {
    let Some(rec) = app.config.installed_games.get(title_id).cloned() else {
        return;
    };
    let mut issues = Vec::new();
    let exe = runtime_library_path(title_id, &rec.runtime_exe_path);
    let exe = exe.as_path();
    let elf = Path::new(&rec.elf_path);
    // The SD card has no links, so there is one copy: the one the game reads.
    let cpk = if platform::IS_SWITCH {
        Path::new(&rec.state_dir).join("dev_hdd0/game").join(&rec.title_id).join("USRDIR/data.cpk")
    } else {
        Path::new(&rec.vfs_root).join("PS3_GAME").join("USRDIR").join("data.cpk")
    };

    if !exe.is_file() {
        issues.push(if cfg!(target_os = "windows") {
            i18n::t("games.runtime_missing_win")
        } else if platform::IS_SWITCH {
            i18n::tf("launch.runtime_missing", &[("path", &exe.display().to_string())])
        } else {
            i18n::t("games.runtime_missing_linux")
        });
    } else if let Ok(h) = sha256_file(exe) {
        // The Android runtime is updated together with the app, not with the installation.
        if !HANDHELD && !h.eq_ignore_ascii_case(&rec.runtime_exe_sha256) {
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

pub fn replace_rap(app: &mut LauncherApp, title_id: &str, new_rap: &Path) {
    let spec = crate::catalog::find_by_title_id(title_id).unwrap_or_else(default_title);
    match rap::validate_rap(new_rap, spec) {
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
