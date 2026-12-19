use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};

pub fn render_about(ui: &mut egui::Ui) {
    let time = ui.input(|i| i.time);
    let (rect, _) =
        ui.allocate_exact_size(Vec2::new(ui.available_width(), 145.0), egui::Sense::hover());
    theme::paint_sonic_hero_backdrop(ui.painter(), rect, time);

    let inner = rect.shrink2(Vec2::new(26.0, 20.0));
    ui.allocate_new_ui(egui::UiBuilder::new().max_rect(inner), |ui| {
        theme::status_badge(
            ui,
            &format!("VERSÃO {}", env!("CARGO_PKG_VERSION")),
            theme::RING_GOLD,
        );
        ui.add_space(8.0);
        ui.label(
            RichText::new("Sonic 4 Recomp Launcher")
                .size(26.0)
                .strong()
                .color(theme::TEXT_PRIMARY),
        );
        ui.label(
            RichText::new(about_description())
                .size(13.5)
                .color(theme::TEXT_SECONDARY),
        );
    });

    ui.add_space(14.0);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new("Arquitetura & Tecnologia").size(16.0).strong());
        ui.add_space(6.0);
        ui.label("• Launcher nativo em Rust (eframe/egui + glutin + XInput).");
        ui.label("• Preparação própria em Rust (sonic4-prep): extração do .pkg, licença .RAP e decriptação do EBOOT, com as chaves fornecidas pelo usuário.");
        ui.label("• Runtime recompilado estaticamente com ps3-native + ps3recomp (base e85647a3) e renderer Vulkan/OpenGL.");
        ui.label("• Verificação automática de AUDIO_KEY=OK (0x8000CAFE02460300) em cada sessão.");
        ui.label(format!("• Versão Alpha: {} — espere bugs.", env!("CARGO_PKG_VERSION")));
    });

    ui.add_space(12.0);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new("Créditos").size(16.0).strong());
        ui.add_space(6.0);
        ui.label("• ps3recomp — sp00nznet (MIT). Runtime HLE/RSX usado e modificado.");
        ui.label("• ps3-native — fabegalo (BSD-3-Clause). Gerador AOT usado e modificado.");
        ui.label("• RPCS3 (GPL-2.0) — referência de comportamento; nenhum código copiado.");
        ui.label("• Project Vekta — referência de abordagem (recompilação a partir da cópia do usuário).");
        ui.label("• Detalhes completos em THIRD_PARTY_NOTICES.md. Projeto não afiliado à SEGA, Sony ou a esses projetos.");
    });

    ui.add_space(12.0);

    theme::card_frame().show(ui, |ui| {
        ui.label(RichText::new("Aviso Legal & Privacidade").size(16.0).strong());
        ui.add_space(6.0);
        ui.label(
            RichText::new(
                "Este launcher não distribui arquivos de jogo, assets, chaves de criptografia ou arquivos .RAP. O usuário deve fornecer sua própria cópia legal de Sonic the Hedgehog 4: Episode I (EU — NPEB00153), a licença .RAP correspondente e o próprio arquivo de chaves. Nenhum arquivo é enviado para servidores externos.",
            )
            .size(13.0)
            .color(theme::TEXT_SECONDARY),
        );
    });
}

#[cfg(target_os = "windows")]
fn about_description() -> String {
    "Frontend nativo em Rust para Windows x86-64 — Sonic the Hedgehog 4: Episode I (EU Retail / NPEB00153)".to_string()
}

#[cfg(target_os = "linux")]
fn about_description() -> String {
    "Frontend nativo em Rust para Linux x86-64 — Sonic the Hedgehog 4: Episode I (EU Retail / NPEB00153)".to_string()
}

#[cfg(not(any(target_os = "windows", target_os = "linux")))]
fn about_description() -> String {
    format!(
        "Frontend nativo em Rust para {} — Sonic the Hedgehog 4: Episode I (EU Retail / NPEB00153)",
        std::env::consts::OS
    )
}
