use crate::app::{LauncherApp, NavTab};
use crate::i18n;
use crate::ui::theme;
use crate::updater::{open_release, UpdateStatus};
use eframe::egui::{self, RichText, Vec2};

pub fn render_update_notice(app: &mut LauncherApp, ui: &mut egui::Ui) {
    if !app.updates.notification_visible(&app.config.update) {
        return;
    }
    let snap = app.updates.snapshot();
    theme::accent_card_frame(theme::RING_GOLD).show(ui, |ui| {
        ui.horizontal(|ui| {
            theme::status_badge(ui, i18n::t("updates.available"), theme::RING_GOLD);
            if snap.experimental {
                theme::status_badge(ui, i18n::t("updates.experimental"), theme::WARN_AMBER);
            }
            ui.label(
                RichText::new(format!("v{}  →  v{}", snap.installed, snap.latest_version))
                    .color(theme::TEXT_PRIMARY)
                    .strong(),
            );
        });
        ui.add_space(6.0);
        ui.label(
            RichText::new(i18n::t("updates.notice")).color(theme::TEXT_SECONDARY),
        );
        ui.add_space(8.0);
        ui.horizontal(|ui| {
            if ui.button(i18n::t("updates.view")).clicked() {
                app.active_tab = NavTab::Updates;
            }
            if ui.button(i18n::t("updates.later")).clicked() {
                app.config.update.dismissed_tag = app.updates.dismiss_tag();
                app.save_config();
            }
        });
    });
    ui.add_space(12.0);
}

pub fn render_updates(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let snap = app.updates.snapshot();
    let title = i18n::t("updates.title");
    let subtitle = i18n::t("updates.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    if crate::recomp_cli::hosted_by_recomplauncher() {
        theme::card_frame().show(ui, |ui| {
            ui.label(
                RichText::new(i18n::t("updates.hosted"))
                    .size(16.0)
                    .color(theme::TEXT_PRIMARY),
            );
        });
        return;
    }

    let (badge, color) = status_badge(&snap.status);
    theme::card_frame().show(ui, |ui| {
        ui.horizontal(|ui| {
            theme::status_badge(ui, badge, color);
            if snap.experimental {
                theme::status_badge(ui, i18n::t("updates.experimental"), theme::WARN_AMBER);
            }
        });
        ui.add_space(8.0);
        ui.label(
            RichText::new(&snap.status_line)
                .size(18.0)
                .strong()
                .color(theme::TEXT_PRIMARY),
        );
        if !snap.detail.is_empty() {
            ui.add_space(4.0);
            ui.label(RichText::new(&snap.detail).color(theme::TEXT_SECONDARY));
        }
        ui.add_space(10.0);
        row(ui, &i18n::t("updates.installed"), &format!("v{}", snap.installed));
        ui.label(
            RichText::new(&snap.installed_note)
                .size(12.0)
                .color(theme::TEXT_MUTED),
        );
        if !snap.latest_version.is_empty() {
            row(
                ui,
                &i18n::t("updates.available_ver"),
                &format!("v{}", snap.latest_version),
            );
            if !snap.latest_title.is_empty() {
                row(ui, &i18n::t("updates.release_title"), &snap.latest_title);
            }
            if !snap.published_label.is_empty() {
                row(ui, &i18n::t("updates.published"), &snap.published_label);
            }
        }
        if !snap.last_checked.is_empty() {
            row(ui, &i18n::t("updates.last_check"), &snap.last_checked);
        }
        if !snap.skipped_prerelease.is_empty() {
            ui.add_space(4.0);
            ui.label(
                RichText::new(i18n::tf(
                    "updates.skipped",
                    &[("tag", &snap.skipped_prerelease)],
                ))
                .color(theme::WARN_AMBER),
            );
        }
        if !snap.checksum_note.is_empty() && snap.status == UpdateStatus::UpdateAvailable {
            ui.add_space(4.0);
            ui.label(
                RichText::new(&snap.checksum_note)
                    .size(12.5)
                    .color(theme::TEXT_SECONDARY),
            );
        }
    });

    ui.add_space(12.0);

    if let Some(progress) = &snap.progress {
        let frac = match progress.total {
            Some(total) if total > 0 => (progress.received as f32 / total as f32).clamp(0.0, 1.0),
            _ => 0.0,
        };
        ui.add(egui::ProgressBar::new(frac).show_percentage().animate(true));
        ui.add_space(8.0);
    }

    ui.horizontal(|ui| {
        if ui
            .add(theme::primary_button(
                &i18n::t("updates.check_now"),
                Vec2::new(170.0, 36.0),
            ))
            .clicked()
        {
            app.updates.check_now(&app.config.update, &app.logger);
        }
        let can_install = snap.status == UpdateStatus::UpdateAvailable && snap.asset_ready;
        if can_install
            && ui
                .add(theme::gold_button(
                    &i18n::t("updates.install"),
                    Vec2::new(180.0, 36.0),
                ))
                .clicked()
        {
            match app.updates.start_install(
                &app.config.update,
                &app.logger,
                app.runtime.is_running(),
            ) {
                Ok(()) => {}
                Err(err) => app.show_toast(&err, true),
            }
        }
        if matches!(
            snap.status,
            UpdateStatus::Downloading | UpdateStatus::Verifying
        ) && ui
            .add(theme::danger_button(
                &i18n::t("common.cancel"),
                Vec2::new(120.0, 36.0),
            ))
            .clicked()
        {
            app.updates.cancel_download();
        }
        if !snap.html_url.is_empty()
            && ui.button(i18n::t("updates.view_github")).clicked()
            && !open_release(&snap.html_url)
        {
            app.show_toast(&i18n::t("updates.link_rejected"), true);
        }
    });

    ui.add_space(12.0);
    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new(i18n::t("updates.prefs")).size(16.0).strong());
        ui.add_space(6.0);
        let mut automatic = app.config.update.automatic_checks;
        if ui
            .checkbox(&mut automatic, i18n::t("updates.auto"))
            .changed()
        {
            app.config.update.automatic_checks = automatic;
            app.save_config();
        }
        let mut prerelease = app.config.update.include_prereleases;
        if ui
            .checkbox(&mut prerelease, i18n::t("updates.prerelease"))
            .changed()
        {
            app.config.update.include_prereleases = prerelease;
            app.save_config();
            app.updates.check_now(&app.config.update, &app.logger);
        }
        ui.label(
            RichText::new(i18n::t("updates.stable_note"))
                .size(12.5)
                .color(theme::TEXT_MUTED),
        );
        if snap.replaces_stable {
            ui.add_space(6.0);
            ui.checkbox(
                &mut app.updates.confirm_experimental,
                i18n::t("updates.confirm_exp"),
            );
        }
        if snap.checksum_unverified {
            ui.add_space(6.0);
            ui.checkbox(
                &mut app.updates.confirm_unverified,
                i18n::t("updates.confirm_unverified"),
            );
        }
    });

    if !snap.latest_notes.is_empty() {
        ui.add_space(12.0);
        theme::card_frame().show(ui, |ui| {
            ui.label(RichText::new(i18n::t("updates.notes")).size(16.0).strong());
            ui.add_space(6.0);
            egui::ScrollArea::vertical()
                .max_height(220.0)
                .show(ui, |ui| {
                    ui.label(
                        RichText::new(&snap.latest_notes)
                            .size(13.0)
                            .color(theme::TEXT_SECONDARY),
                    );
                });
        });
    }
}

fn row(ui: &mut egui::Ui, label: &str, value: &str) {
    ui.horizontal(|ui| {
        ui.label(RichText::new(format!("{label}:")).color(theme::TEXT_MUTED));
        ui.label(RichText::new(value).color(theme::TEXT_PRIMARY));
    });
}

fn status_badge(status: &UpdateStatus) -> (String, egui::Color32) {
    match status {
        UpdateStatus::Idle | UpdateStatus::Checking => {
            (i18n::t("updates.st_checking"), theme::ELECTRIC_BLUE)
        }
        UpdateStatus::UpToDate => (i18n::t("updates.st_uptodate"), theme::EMERALD_OK),
        UpdateStatus::UpdateAvailable => (i18n::t("updates.st_available"), theme::RING_GOLD),
        UpdateStatus::Downloading => (i18n::t("updates.st_downloading"), theme::ELECTRIC_BLUE),
        UpdateStatus::Verifying => (i18n::t("updates.st_verifying"), theme::ELECTRIC_BLUE),
        UpdateStatus::Installing => (i18n::t("updates.st_installing"), theme::ELECTRIC_BLUE),
        UpdateStatus::Completed => (i18n::t("updates.st_done"), theme::EMERALD_OK),
        UpdateStatus::Failed => (i18n::t("updates.st_failed"), theme::ERR_CRIMSON),
        UpdateStatus::Unavailable => (i18n::t("updates.st_unavailable"), theme::WARN_AMBER),
    }
}
