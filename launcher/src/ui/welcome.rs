use crate::app::{LauncherApp, NavTab};
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};

pub fn render_welcome(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let time = ui.input(|i| i.time);

    // Hero banner
    let (rect, _) =
        ui.allocate_exact_size(Vec2::new(ui.available_width(), 190.0), egui::Sense::hover());
    theme::paint_sonic_hero_backdrop(ui.painter(), rect, time);

    let text_rect = rect.shrink2(Vec2::new(28.0, 24.0));
    ui.allocate_new_ui(egui::UiBuilder::new().max_rect(text_rect), |ui| {
        theme::status_badge(ui, platform_badge(), theme::ELECTRIC_BLUE);
        ui.add_space(10.0);
        ui.label(
            RichText::new("Bem-vindo ao Sonic 4 Recomp Launcher")
                .size(28.0)
                .strong()
                .color(theme::TEXT_PRIMARY),
        );
        ui.add_space(4.0);
        ui.label(
            RichText::new(platform_welcome_desc())
                .size(14.0)
                .color(theme::TEXT_SECONDARY),
        );
    });

    ui.add_space(18.0);

    ui.columns(3, |cols| {
        theme::card_frame().show(&mut cols[0], |ui| {
            theme::status_badge(ui, "PASSO 1", theme::ELECTRIC_BLUE);
            ui.add_space(8.0);
            ui.label(RichText::new("Importar Jogo Original").size(16.0).strong());
            ui.add_space(4.0);
            ui.label(
                RichText::new(
                    "Selecione um .ZIP com o .PKG e o .RAP, ou o .PKG da edição EU (NPEB00153) obtida legalmente, e o seu arquivo de chaves.",
                )
                .size(13.0)
                .color(theme::TEXT_SECONDARY),
            );
        });

        theme::card_frame().show(&mut cols[1], |ui| {
            theme::status_badge(ui, "PASSO 2", theme::RING_GOLD);
            ui.add_space(8.0);
            ui.label(RichText::new("Licença .RAP Local").size(16.0).strong());
            ui.add_space(4.0);
            ui.label(
                RichText::new(
                    "Forneça seu arquivo .RAP correspondente (EP0177-NPEB00153_00-SONICDL000000000.rap). Ele permanece 100% local.",
                )
                .size(13.0)
                .color(theme::TEXT_SECONDARY),
            );
        });

        theme::card_frame().show(&mut cols[2], |ui| {
            theme::status_badge(ui, "PASSO 3", theme::EMERALD_OK);
            ui.add_space(8.0);
            ui.label(RichText::new("Configurar & Jogar").size(16.0).strong());
            ui.add_space(4.0);
            ui.label(
                RichText::new(
                    "Ajuste resolução, modo de exibição, VSync/Present Mode, áudio e controle — e jogue com desempenho nativo.",
                )
                .size(13.0)
                .color(theme::TEXT_SECONDARY),
            );
        });
    });

    ui.add_space(18.0);

    theme::card_frame().show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.label(
                RichText::new("GPU Detectada:")
                    .strong()
                    .color(theme::TEXT_SECONDARY),
            );
            ui.label(RichText::new(app.hardware.primary_gpu_name()).strong());
            ui.separator();
            ui.label(
                RichText::new("Vulkan:")
                    .strong()
                    .color(theme::TEXT_SECONDARY),
            );
            if app.hardware.vulkan_available {
                theme::status_badge(ui, "Operacional", theme::EMERALD_OK);
            } else {
                theme::status_badge(ui, "Indisponível", theme::ERR_CRIMSON);
            }
            ui.separator();
            ui.label(
                RichText::new("Monitor:")
                    .strong()
                    .color(theme::TEXT_SECONDARY),
            );
            ui.label(format!(
                "{} @ {} Hz",
                app.hardware.display_resolution, app.hardware.display_refresh_hz
            ));
        });
    });

    ui.add_space(18.0);

    ui.horizontal(|ui| {
        if ui
            .add(theme::gold_button(
                "Iniciar Assistente de Importação",
                Vec2::new(280.0, 44.0),
            ))
            .clicked()
        {
            app.config.first_launch_completed = true;
            app.save_config();
            app.active_tab = NavTab::ImportWizard;
        }
        ui.add_space(8.0);
        if ui
            .add(theme::primary_button(
                "Ir para Tela Principal",
                Vec2::new(200.0, 44.0),
            ))
            .clicked()
        {
            app.config.first_launch_completed = true;
            app.save_config();
            app.active_tab = NavTab::Home;
        }
    });
}

#[cfg(target_os = "windows")]
fn platform_badge() -> &'static str {
    "WINDOWS NATIVE RECOMPILATION"
}

#[cfg(target_os = "linux")]
fn platform_badge() -> &'static str {
    "LINUX NATIVE PORT"
}

#[cfg(not(any(target_os = "windows", target_os = "linux")))]
fn platform_badge() -> &'static str {
    "NATIVE RECOMPILATION"
}

#[cfg(target_os = "windows")]
fn platform_welcome_desc() -> &'static str {
    "Sonic the Hedgehog 4: Episode I — EU Retail (NPEB00153) nativo para Windows x86-64 com Vulkan."
}

#[cfg(target_os = "linux")]
fn platform_welcome_desc() -> &'static str {
    "Sonic the Hedgehog 4: Episode I — EU Retail (NPEB00153) nativo para Linux x86-64 com Vulkan/OpenGL."
}

#[cfg(not(any(target_os = "windows", target_os = "linux")))]
fn platform_welcome_desc() -> &'static str {
    "Sonic the Hedgehog 4: Episode I — EU Retail (NPEB00153) nativo para a sua plataforma com Vulkan/OpenGL."
}
