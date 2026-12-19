use crate::app::{LauncherApp, NavTab};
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
            theme::status_badge(ui, "Atualização disponível", theme::RING_GOLD);
            if snap.experimental {
                theme::status_badge(ui, "Experimental", theme::WARN_AMBER);
            }
            ui.label(
                RichText::new(format!("v{}  →  v{}", snap.installed, snap.latest_version))
                    .color(theme::TEXT_PRIMARY)
                    .strong(),
            );
        });
        ui.add_space(6.0);
        ui.label(
            RichText::new("Há uma versão nova no GitHub. O jogo não é interrompido.")
                .color(theme::TEXT_SECONDARY),
        );
        ui.add_space(8.0);
        ui.horizontal(|ui| {
            if ui.button("Ver atualização").clicked() {
                app.active_tab = NavTab::Updates;
            }
            if ui.button("Agora não").clicked() {
                app.config.update.dismissed_tag = app.updates.dismiss_tag();
                app.save_config();
            }
        });
    });
    ui.add_space(12.0);
}

pub fn render_updates(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let snap = app.updates.snapshot();
    theme::section_heading(
        ui,
        "Atualizações",
        "As releases oficiais vêm do GitHub. Nada é instalado sem a sua confirmação.",
    );

    let (badge, color) = status_badge(&snap.status);
    theme::card_frame().show(ui, |ui| {
        ui.horizontal(|ui| {
            theme::status_badge(ui, badge, color);
            if snap.experimental {
                theme::status_badge(ui, "Experimental", theme::WARN_AMBER);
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
        row(ui, "Versão instalada", &format!("v{}", snap.installed));
        ui.label(
            RichText::new(&snap.installed_note)
                .size(12.0)
                .color(theme::TEXT_MUTED),
        );
        if !snap.latest_version.is_empty() {
            row(
                ui,
                "Versão disponível",
                &format!("v{}", snap.latest_version),
            );
            if !snap.latest_title.is_empty() {
                row(ui, "Título", &snap.latest_title);
            }
            if !snap.published_label.is_empty() {
                row(ui, "Publicada em", &snap.published_label);
            }
        }
        if !snap.last_checked.is_empty() {
            row(ui, "Última verificação", &snap.last_checked);
        }
        if !snap.skipped_prerelease.is_empty() {
            ui.add_space(4.0);
            ui.label(
                RichText::new(format!(
                    "Prerelease {} ignorada (canal experimental desligado).",
                    snap.skipped_prerelease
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
                "Verificar agora",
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
                    "Baixar e instalar",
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
            .add(theme::danger_button("Cancelar", Vec2::new(120.0, 36.0)))
            .clicked()
        {
            app.updates.cancel_download();
        }
        if !snap.html_url.is_empty()
            && ui.button("Ver release no GitHub").clicked()
            && !open_release(&snap.html_url)
        {
            app.show_toast("O link da release foi recusado.", true);
        }
    });

    ui.add_space(12.0);
    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new("Preferências").size(16.0).strong());
        ui.add_space(6.0);
        let mut automatic = app.config.update.automatic_checks;
        if ui.checkbox(&mut automatic, "Verificar atualizações automaticamente").changed() {
            app.config.update.automatic_checks = automatic;
            app.save_config();
        }
        let mut prerelease = app.config.update.include_prereleases;
        if ui
            .checkbox(&mut prerelease, "Incluir versões experimentais (prerelease)")
            .changed()
        {
            app.config.update.include_prereleases = prerelease;
            app.save_config();
            app.updates.check_now(&app.config.update, &app.logger);
        }
        ui.label(
            RichText::new("O padrão é só releases estáveis. Uma build experimental nunca substitui uma instalação estável sem esta opção e uma confirmação.")
                .size(12.5)
                .color(theme::TEXT_MUTED),
        );
        if snap.replaces_stable {
            ui.add_space(6.0);
            ui.checkbox(
                &mut app.updates.confirm_experimental,
                "Entendo que esta build é experimental e vai substituir a instalação estável.",
            );
        }
        if snap.checksum_note.contains("não publica SHA-256") {
            ui.add_space(6.0);
            ui.checkbox(
                &mut app.updates.confirm_unverified,
                "Instalar mesmo sem checksum publicado. A integridade criptográfica não foi verificada.",
            );
        }
    });

    if !snap.latest_notes.is_empty() {
        ui.add_space(12.0);
        theme::card_frame().show(ui, |ui| {
            ui.label(RichText::new("Notas da release").size(16.0).strong());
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

fn status_badge(status: &UpdateStatus) -> (&'static str, egui::Color32) {
    match status {
        UpdateStatus::Idle | UpdateStatus::Checking => {
            ("Verificando atualizações...", theme::ELECTRIC_BLUE)
        }
        UpdateStatus::UpToDate => ("Você está atualizado.", theme::EMERALD_OK),
        UpdateStatus::UpdateAvailable => ("Atualização disponível.", theme::RING_GOLD),
        UpdateStatus::Downloading => ("Baixando...", theme::ELECTRIC_BLUE),
        UpdateStatus::Verifying => ("Verificando download...", theme::ELECTRIC_BLUE),
        UpdateStatus::Installing => ("Instalando...", theme::ELECTRIC_BLUE),
        UpdateStatus::Completed => ("Atualização concluída.", theme::EMERALD_OK),
        UpdateStatus::Failed => ("Falha na atualização.", theme::ERR_CRIMSON),
        UpdateStatus::Unavailable => ("GitHub temporariamente indisponível.", theme::WARN_AMBER),
    }
}
