use crate::app::LauncherApp;
use crate::i18n;
use crate::ui::{icons, layout, theme};
use crate::updater::{open_release, UpdateStatus};
use eframe::egui::{self, RichText, Vec2};

pub fn render_updates(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let snap = app.updates.snapshot();
    let title = i18n::t("updates.title");
    let subtitle = i18n::t("updates.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    if crate::platform::hosted_by_recomplauncher() {
        theme::card(ui, |ui| {
            ui.label(
                RichText::new(i18n::t("updates.hosted"))
                    .size(16.0)
                    .color(theme::TEXT_PRIMARY),
            );
        });
        return;
    }

    if crate::platform::IS_SWITCH {
        // There is no Switch package among the releases, and a program cannot replace itself
        // while it runs from the card. The check still tells what the newest version is.
        theme::card(ui, |ui| {
            ui.label(i18n::t("updates.switch"));
        });
        ui.add_space(12.0);
    }

    let color = status_color(&snap.status);
    theme::card(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            let icon = if color == theme::EMERALD_OK { icons::CHECK } else { icons::DOWNLOAD };
            icons::show(ui, icon, 22.0, color);
            ui.label(RichText::new(&snap.status_line).size(18.0).family(theme::bold()));
            if snap.experimental {
                theme::status_badge(ui, i18n::t("updates.experimental"), theme::WARN_AMBER);
            }
        });
        if !snap.detail.is_empty() {
            ui.add_space(4.0);
            ui.label(RichText::new(&snap.detail).color(theme::TEXT_SECONDARY));
        }
        ui.add_space(10.0);
        layout::info_row(ui, &i18n::t("updates.installed"), &format!("v{}", snap.installed));
        ui.label(
            RichText::new(&snap.installed_note)
                .size(12.0)
                .color(theme::TEXT_MUTED),
        );
        if !snap.latest_version.is_empty() {
            layout::info_row(
                ui,
                &i18n::t("updates.available_ver"),
                &format!("v{}", snap.latest_version),
            );
            if !snap.latest_title.is_empty() {
                layout::info_row(ui, &i18n::t("updates.release_title"), &snap.latest_title);
            }
            if !snap.published_label.is_empty() {
                layout::info_row(ui, &i18n::t("updates.published"), &snap.published_label);
            }
        }
        if !snap.last_checked.is_empty() {
            layout::info_row(ui, &i18n::t("updates.last_check"), &snap.last_checked);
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

    layout::actions(ui, |ui| {
        if ui
            .add(theme::primary_button(
                &i18n::t("updates.check_now"),
                layout::action_size(ui, Vec2::new(170.0, 36.0)),
            ))
            .clicked()
        {
            app.updates.check_now(&app.config.update, &app.logger);
        }
        let can_install = !crate::platform::IS_SWITCH && snap.status == UpdateStatus::UpdateAvailable && snap.asset_ready;
        if can_install {
            let width = layout::action_size(ui, Vec2::new(180.0, 36.0)).x;
            layout::fit(ui, width);
        }
        if can_install
            && ui
                .add(theme::gold_button(
                    &i18n::t("updates.install"),
                    layout::action_size(ui, Vec2::new(180.0, 36.0)),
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
        let busy = matches!(snap.status, UpdateStatus::Downloading | UpdateStatus::Verifying);
        if busy {
            let width = layout::action_size(ui, Vec2::new(120.0, 36.0)).x;
            layout::fit(ui, width);
        }
        if busy && ui
            .add(theme::danger_button(
                &i18n::t("common.cancel"),
                layout::action_size(ui, Vec2::new(120.0, 36.0)),
            ))
            .clicked()
        {
            app.updates.cancel_download();
        }
        if !snap.html_url.is_empty()
            && layout::button(ui, i18n::t("updates.view_github")).clicked()
            && !open_release(&snap.html_url)
        {
            app.show_toast(&i18n::t("updates.link_rejected"), true);
        }
    });

    ui.add_space(12.0);
    theme::card(ui, |ui| {
        ui.label(RichText::new(i18n::t("updates.prefs")).size(16.0).family(theme::bold()));
        ui.add_space(6.0);
        let mut automatic = app.config.update.automatic_checks;
        if layout::toggle(ui, &mut automatic, &i18n::t("updates.auto"), None)
        {
            app.config.update.automatic_checks = automatic;
            app.save_config();
        }
        let mut prerelease = app.config.update.include_prereleases;
        if layout::toggle(ui, &mut prerelease, &i18n::t("updates.prerelease"), None)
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
            layout::toggle(ui, &mut app.updates.confirm_experimental, &i18n::t("updates.confirm_exp"), None);
        }
        if snap.checksum_unverified {
            ui.add_space(6.0);
            layout::toggle(ui, &mut app.updates.confirm_unverified, &i18n::t("updates.confirm_unverified"), None);
        }
    });

    if !snap.latest_notes.is_empty() {
        ui.add_space(12.0);
        theme::card(ui, |ui| {
            ui.label(RichText::new(i18n::t("updates.notes")).size(16.0).family(theme::bold()));
            ui.add_space(6.0);
            let notes = |ui: &mut egui::Ui| {
                ui.label(
                    RichText::new(&snap.latest_notes)
                        .size(13.0)
                        .color(theme::TEXT_SECONDARY),
                );
            };
            // A scroll area inside the page's own is hard to use with a finger.
            if layout::is_compact(ui) {
                notes(ui);
            } else {
                crate::ui::layout::scroll_area().max_height(220.0).show(ui, notes);
            }
        });
    }
}

fn status_color(status: &UpdateStatus) -> egui::Color32 {
    match status {
        UpdateStatus::UpToDate | UpdateStatus::Completed => theme::EMERALD_OK,
        UpdateStatus::UpdateAvailable => theme::RING_GOLD,
        UpdateStatus::Failed => theme::ERR_CRIMSON,
        UpdateStatus::Unavailable => theme::WARN_AMBER,
        _ => theme::ELECTRIC_BLUE,
    }
}
