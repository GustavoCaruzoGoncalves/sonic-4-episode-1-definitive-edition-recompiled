use crate::app::LauncherApp;
use crate::config::{
    AntiAliasingSetting, DisplayMode, GraphicsBackendChoice, GraphicsPreset, PresentModeSetting,
    Rpcs3ShaderMode, Rpcs3ShaderQuality,
};
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};
use std::fs;

const RESOLUTION_PRESETS: &[(&str, u32, u32)] = &[
    ("1280 × 720 (720p — 100%)", 1280, 720),
    ("1600 × 900 (900p — 125%)", 1600, 900),
    ("1920 × 1080 (1080p Full HD — 150%)", 1920, 1080),
    ("2560 × 1440 (1440p QHD — 200%)", 2560, 1440),
    ("3840 × 2160 (4K UHD — 300%)", 3840, 2160),
];

pub fn render_graphics(app: &mut LauncherApp, ui: &mut egui::Ui) {
    theme::section_heading(
        ui,
        "Configurações Gráficas",
        "Somente opções lidas pelo runtime Vulkan desta versão aparecem aqui. As opções avançadas são experimentais nesta Alpha; o preset Equilibrado é o testado.",
    );

    let mut changed = false;
    let before = app.config.global_graphics.clone();
    let active_gpu = app
        .hardware
        .active_vulkan_gpu(&app.config.global_graphics.vulkan_device_override)
        .cloned();

    // 1. Presets Bar
    theme::card_frame().show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.label(RichText::new("Preset Gráfico:").strong().size(15.0));
            for preset in [
                GraphicsPreset::Performance,
                GraphicsPreset::Balanced,
                GraphicsPreset::Quality,
                GraphicsPreset::Ultra,
            ] {
                let selected = app.config.global_graphics.preset == preset;
                if ui.selectable_label(selected, preset.label_pt()).clicked() {
                    app.config.global_graphics.apply_preset(preset);
                    changed = true;
                }
            }
            if app.config.global_graphics.preset == GraphicsPreset::Custom {
                theme::status_badge(ui, "Personalizado", theme::RING_GOLD);
            }
        });
        ui.add_space(4.0);
        ui.label(
            RichText::new(format!(
                "Resumo: {} | Aniso: {}",
                app.config.global_graphics.summary_line(),
                if app.config.global_graphics.anisotropic_filter == 0 {
                    "Auto".to_string()
                } else {
                    format!("{}×", app.config.global_graphics.anisotropic_filter)
                },
            ))
            .size(12.5)
            .color(theme::TEXT_SECONDARY),
        );
    });

    ui.add_space(12.0);

    ui.columns(2, |cols| {
        // Left Column: Renderer, Resolution, Aspect Ratio, Scaling & Anisotropic Filtering
        theme::card_frame().show(&mut cols[0], |ui| {
            ui.horizontal(|ui| {
                ui.label(RichText::new("Renderer, Resolução & Saída").size(16.0).strong());
                theme::status_badge(ui, "Ativo no Runtime", theme::EMERALD_OK);
            });
            ui.add_space(8.0);

            // Backend selection
            ui.horizontal(|ui| {
                ui.label("Renderer:");
                egui::ComboBox::from_id_salt("gfx_backend")
                    .selected_text(app.config.global_graphics.backend.label())
                    .width(240.0)
                    .show_ui(ui, |ui| {
                        ui.selectable_value(
                            &mut app.config.global_graphics.backend,
                            GraphicsBackendChoice::Vulkan,
                            "Vulkan (Validado — Padrão)",
                        );
                        ui.add_enabled_ui(false, |ui| {
                            let _ = ui.selectable_label(
                                false,
                                "OpenGL (Ainda sem suporte no runtime)",
                            );
                            let _ = ui.selectable_label(
                                false,
                                "Null / Headless (Apenas diagnóstico)",
                            );
                        });
                    });
            });

            // Vulkan GPU selection
            ui.horizontal(|ui| {
                ui.label("GPU Vulkan:");
                let current_gpu = if app.config.global_graphics.vulkan_device_override.is_empty() {
                    "Automático (GPU Discreta Preferida)".to_string()
                } else {
                    app.config.global_graphics.vulkan_device_override.clone()
                };
                egui::ComboBox::from_id_salt("vk_gpu_select")
                    .selected_text(current_gpu)
                    .width(240.0)
                    .show_ui(ui, |ui| {
                        if ui
                            .selectable_value(
                                &mut app.config.global_graphics.vulkan_device_override,
                                String::new(),
                                "Automático (GPU Discreta Preferida)",
                            )
                            .clicked()
                        {
                            changed = true;
                        }
                        for gpu in &app.hardware.vulkan_gpus {
                            let label = format!("{} ({})", gpu.name, gpu.device_type);
                            if ui
                                .selectable_value(
                                    &mut app.config.global_graphics.vulkan_device_override,
                                    gpu.name.clone(),
                                    label,
                                )
                                .clicked()
                            {
                                changed = true;
                            }
                        }
                    });
            });

            ui.add_space(6.0);
            ui.separator();
            ui.add_space(6.0);

            // Offscreen / Window Resolution
            ui.horizontal(|ui| {
                ui.label("Resolução Alvo (Offscreen/Janela):");
                let cur_res = format!(
                    "{} × {}",
                    app.config.global_graphics.width, app.config.global_graphics.height
                );
                egui::ComboBox::from_id_salt("res_preset")
                    .selected_text(cur_res)
                    .width(210.0)
                    .show_ui(ui, |ui| {
                        for (label, w, h) in RESOLUTION_PRESETS {
                            let sel = app.config.global_graphics.width == *w
                                && app.config.global_graphics.height == *h;
                            if ui.selectable_label(sel, *label).clicked() {
                                app.config.global_graphics.width = *w;
                                app.config.global_graphics.height = *h;
                                changed = true;
                            }
                        }
                    });
            })
            .response
            .on_hover_text("Define PS3RECOMP_VK_WIDTH e PS3RECOMP_VK_HEIGHT — controla o offscreen target real do Vulkan sem downscale para 720p.");

            ui.horizontal(|ui| {
                ui.label("Personalizada:");
                if ui
                    .add(
                        egui::DragValue::new(&mut app.config.global_graphics.width)
                            .range(320..=7680)
                            .speed(16)
                            .suffix(" px"),
                    )
                    .changed()
                {
                    changed = true;
                }
                ui.label("×");
                if ui
                    .add(
                        egui::DragValue::new(&mut app.config.global_graphics.height)
                            .range(180..=4320)
                            .speed(16)
                            .suffix(" px"),
                    )
                    .changed()
                {
                    changed = true;
                }
            });

            // Display Mode
            ui.horizontal(|ui| {
                ui.label("Modo de Exibição:");
                egui::ComboBox::from_id_salt("display_mode")
                    .selected_text(app.config.global_graphics.display_mode.label_pt())
                    .width(240.0)
                    .show_ui(ui, |ui| {
                        for mode in [DisplayMode::Windowed, DisplayMode::BorderlessFullscreen] {
                            if ui
                                .selectable_value(
                                    &mut app.config.global_graphics.display_mode,
                                    mode,
                                    mode.label_pt(),
                                )
                                .clicked()
                            {
                                changed = true;
                            }
                        }
                    });
            });

            // Anisotropic Filtering (validated in runtime: PS3RECOMP_VK_ANISO)
            ui.horizontal(|ui| {
                ui.label("Filtragem Anisotrópica:");
                let aniso_label = match app.config.global_graphics.anisotropic_filter {
                    0 => "Automático (Padrão do Jogo)".to_string(),
                    v => format!("{}× Anisotrópico", v),
                };
                egui::ComboBox::from_id_salt("aniso_filter")
                    .selected_text(aniso_label)
                    .width(220.0)
                    .show_ui(ui, |ui| {
                        for (val, lbl) in [
                            (0u32, "Automático (Padrão do Jogo)"),
                            (2, "2× Anisotrópico"),
                            (4, "4× Anisotrópico"),
                            (8, "8× Anisotrópico"),
                            (16, "16× Anisotrópico"),
                        ] {
                            let supported = active_gpu
                                .as_ref()
                                .map(|g| g.supports_aniso(val))
                                .unwrap_or(true);
                            ui.add_enabled_ui(supported, |ui| {
                                let text = if supported {
                                    lbl.to_string()
                                } else {
                                    format!("{lbl} (Acima do limite da GPU)")
                                };
                                if ui
                                    .selectable_value(
                                        &mut app.config.global_graphics.anisotropic_filter,
                                        val,
                                        text,
                                    )
                                    .clicked()
                                {
                                    changed = true;
                                }
                            });
                        }
                    });
            })
            .response
            .on_hover_text(
                "Define PS3RECOMP_VK_ANISO (auto|2|4|8|16). Ativa samplerAnisotropy no dispositivo Vulkan, limitado ao máximo da GPU. Aplicado no próximo lançamento.",
            );

            ui.add_space(4.0);
            ui.label(
                RichText::new("Dica: pressione F11 ou Alt+Enter dentro do jogo para alternar Tela Cheia.")
                    .size(11.5)
                    .color(theme::TEXT_MUTED),
            );
        });

        // Right Column: VSync, Frame Pacing & Vulkan Pipeline
        theme::card_frame().show(&mut cols[1], |ui| {
            ui.horizontal(|ui| {
                ui.label(RichText::new("VSync, Pacing & Pipeline Vulkan").size(16.0).strong());
                theme::status_badge(ui, "Ativo no Runtime", theme::EMERALD_OK);
            });
            ui.add_space(8.0);

            ui.horizontal(|ui| {
                ui.label("Modo de Apresentação (VSync):");
                egui::ComboBox::from_id_salt("present_mode")
                    .selected_text(app.config.global_graphics.present_mode.label_pt())
                    .width(220.0)
                    .show_ui(ui, |ui| {
                        for mode in [
                            PresentModeSetting::Mailbox,
                            PresentModeSetting::Fifo,
                            PresentModeSetting::Immediate,
                        ] {
                            if ui
                                .selectable_value(
                                    &mut app.config.global_graphics.present_mode,
                                    mode,
                                    mode.label_pt(),
                                )
                                .clicked()
                            {
                                changed = true;
                            }
                        }
                    });
            })
            .response
            .on_hover_text("Define RSX_VK_PRESENT_MODE (mailbox, fifo ou immediate).");

            if ui
                .checkbox(
                    &mut app.config.global_graphics.gpu_sync_strict,
                    "Sincronização Estrita de GPU (RSX_VK_SYNC=1)",
                )
                .on_hover_text(
                    "Desativado (padrão): envio assíncrono em 2 slots para máximo FPS. Ativado: aguarda cada batch na GPU (mais lento, útil para diagnóstico).",
                )
                .changed()
            {
                changed = true;
            }

            if ui
                .checkbox(
                    &mut app.config.global_graphics.draw_batching,
                    "Draw Batching Vulkan (VK_DRAW_BATCH=1)",
                )
                .on_hover_text("Agrupa chamadas de desenho no mesmo command buffer para reduzir overhead de CPU.")
                .changed()
            {
                changed = true;
            }

            if ui
                .checkbox(
                    &mut app.config.global_graphics.draw_batch_full_barrier,
                    "Barreira Completa entre Batches (VK_DRAW_BATCH_FULL_BARRIER=1)",
                )
                .on_hover_text("Insere barreiras completas de memória entre draws. Desativado por padrão para desempenho.")
                .changed()
            {
                changed = true;
            }

            if ui
                .checkbox(
                    &mut app.config.global_graphics.direct_present,
                    "Direct Present no Swapchain (PS3RECOMP_VK_DIRECT_PRESENT=1)",
                )
                .on_hover_text("Evita cópia de readback na CPU durante a apresentação de quadros.")
                .changed()
            {
                changed = true;
            }

            if ui
                .checkbox(
                    &mut app.config.global_graphics.guest_shader_programs,
                    "Shaders Guest SPIR-V (PS3RECOMP_VK_GUEST_PROGRAMS=1)",
                )
                .on_hover_text("Compila e executa os vertex/fragment shaders originais do RSX em SPIR-V.")
                .changed()
            {
                changed = true;
            }

            ui.horizontal(|ui| {
                ui.label("Frame Wait extra (ms):");
                if ui
                    .add(
                        egui::Slider::new(&mut app.config.global_graphics.frame_wait_ms, 0..=33)
                            .suffix(" ms"),
                    )
                    .on_hover_text("0 = pacing nativo de 59,94 Hz do Sonic 4. Valores > 0 definem PS3_FRAME_WAIT.")
                    .changed()
                {
                    changed = true;
                }
            });

            ui.separator();
            ui.horizontal(|ui| {
                if ui
                    .checkbox(
                        &mut app.config.global_graphics.pipeline_cache_enabled,
                        "Cache de Pipeline Vulkan em Disco",
                    )
                    .changed()
                {
                    changed = true;
                }
                if ui.button("Limpar Cache").clicked() {
                    let cache_file = app.paths.pipeline_cache_file();
                    if cache_file.is_file() {
                        match fs::remove_file(&cache_file) {
                            Ok(_) => app.show_toast("Cache de pipeline Vulkan limpo com sucesso.", false),
                            Err(e) => app.show_toast(&format!("Erro ao limpar cache: {e}"), true),
                        }
                    } else {
                        app.show_toast("Nenhum arquivo de cache de pipeline encontrado.", false);
                    }
                }
            });
        });
    });

    ui.add_space(12.0);

    // 3. Validated RPCS3-style Graphics Options (backed by rsx_vulkan_backend.c & rsx_draw_engine.c)
    theme::card_frame().show(ui, |ui| {
        ui.horizontal(|ui| {
            ui.label(
                RichText::new("Opções Avançadas estilo RPCS3 (Anti-Aliasing, Shaders & Buffers RSX)")
                    .size(15.5)
                    .strong(),
            );
            theme::status_badge(ui, "Experimental", theme::WARN_AMBER);
        });
        ui.add_space(4.0);
        let cap_text = active_gpu
            .as_ref()
            .map(|g| g.capabilities_summary_pt())
            .unwrap_or_else(|| "Capacidades Vulkan serão consultadas ao iniciar o jogo.".to_string());
        ui.label(
            RichText::new(format!(
                "{cap_text} • Alterações aplicadas no próximo lançamento."
            ))
            .size(12.0)
            .color(theme::TEXT_SECONDARY),
        );
        ui.add_space(8.0);

        ui.columns(2, |cols| {
            cols[0].horizontal(|ui| {
                ui.label("Anti-Aliasing:");
                egui::ComboBox::from_id_salt("rpcs3_aa")
                    .selected_text(app.config.global_graphics.anti_aliasing.label_pt())
                    .width(250.0)
                    .show_ui(ui, |ui| {
                        for aa in [
                            AntiAliasingSetting::Disabled,
                            AntiAliasingSetting::Auto,
                            AntiAliasingSetting::Msaa2x,
                            AntiAliasingSetting::Msaa4x,
                            AntiAliasingSetting::Msaa8x,
                            AntiAliasingSetting::Fxaa,
                        ] {
                            let hw_ok = active_gpu
                                .as_ref()
                                .map(|g| g.supports_msaa(aa.sample_count()))
                                .unwrap_or(true);
                            let enabled = aa.is_supported() && hw_ok;
                            ui.add_enabled_ui(enabled, |ui| {
                                let label = if aa.is_supported() && !hw_ok {
                                    format!("{} (Sem suporte nesta GPU)", aa.label_pt())
                                } else {
                                    aa.label_pt().to_string()
                                };
                                if ui
                                    .selectable_value(
                                        &mut app.config.global_graphics.anti_aliasing,
                                        aa,
                                        label,
                                    )
                                    .clicked()
                                {
                                    changed = true;
                                }
                            });
                        }
                    });
            })
            .response
            .on_hover_text(
                "Define PS3RECOMP_VK_MSAA (0|auto|2|4|8). MSAA real via attachments multisampled + hardware resolve no render pass Vulkan. Automático preserva o comportamento nativo (1×).",
            );

            cols[0].horizontal(|ui| {
                ui.label("Shader Mode:");
                egui::ComboBox::from_id_salt("rpcs3_shader_mode")
                    .selected_text(app.config.global_graphics.shader_mode.label_pt())
                    .width(270.0)
                    .show_ui(ui, |ui| {
                        for sm in [
                            Rpcs3ShaderMode::AsyncMultiThreaded,
                            Rpcs3ShaderMode::Sync,
                            Rpcs3ShaderMode::AsyncLegacy,
                            Rpcs3ShaderMode::InterpreterOnly,
                        ] {
                            ui.add_enabled_ui(sm.is_supported(), |ui| {
                                if ui
                                    .selectable_value(
                                        &mut app.config.global_graphics.shader_mode,
                                        sm,
                                        sm.label_pt(),
                                    )
                                    .clicked()
                                {
                                    changed = true;
                                }
                            });
                        }
                    });
            })
            .response
            .on_hover_text(
                "Define PS3RECOMP_VK_SHADER_MODE (async|sync). Async compila SPIR-V e pipelines Vulkan em 4 worker threads com VkPipelineCache isolado, reduzindo stalls de compilação. Modos Interpreter requerem interpretador de microcódigo RSX (não existe nesta arquitetura).",
            );

            cols[0].horizontal(|ui| {
                ui.label("Shader Quality:");
                egui::ComboBox::from_id_salt("rpcs3_shader_quality")
                    .selected_text(app.config.global_graphics.shader_quality.label_pt())
                    .width(270.0)
                    .show_ui(ui, |ui| {
                        for sq in [
                            Rpcs3ShaderQuality::Auto,
                            Rpcs3ShaderQuality::Low,
                            Rpcs3ShaderQuality::High,
                            Rpcs3ShaderQuality::Ultra,
                        ] {
                            if ui
                                .selectable_value(
                                    &mut app.config.global_graphics.shader_quality,
                                    sq,
                                    sq.label_pt(),
                                )
                                .clicked()
                            {
                                changed = true;
                            }
                        }
                    });
            })
            .response
            .on_hover_text(
                "Define PS3RECOMP_VK_SHADER_QUALITY (auto|low|high|ultra). Low: SPIR-V otimizado p/ tamanho + mip nearest (+0.5 LOD bias). High: trilinear + LOD bias -0.25. Ultra: trilinear + LOD -0.5 + Sample Rate Shading 1.0 quando MSAA > 1×.",
            );

            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.write_color_buffers,
                    "Write Color Buffers (WCB)",
                )
                .on_hover_text("PS3RECOMP_RSX_WCB=1: detecta escritas CPU/SPU na RAM de color buffers (dirty-hash) e sincroniza Guest RAM -> GPU.")
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.write_depth_buffer,
                    "Write Depth Buffer (WDB)",
                )
                .on_hover_text("PS3RECOMP_RSX_WDB=1: detecta escritas CPU/SPU na RAM de profundidade (Z24S8/Z16) e sincroniza Guest RAM -> GPU D32.")
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.read_color_buffers,
                    "Read Color Buffers (RCB)",
                )
                .on_hover_text("PS3RECOMP_RSX_RCB=1: executa readback coerente GPU -> Guest RAM dos color targets a cada frame (impacta latência de present).")
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.read_depth_buffer,
                    "Read Depth Buffer (RDB)",
                )
                .on_hover_text("PS3RECOMP_RSX_RDB=1: executa readback coerente GPU D32 -> Guest RAM Z24S8/Z16 a cada frame (impacta latência de present).")
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.strict_rendering_mode,
                    "Strict Rendering Mode",
                )
                .on_hover_text("PS3RECOMP_RSX_STRICT=1: prioriza ordenação e visibilidade de memória (full barriers, submits síncronos, dreno estrito no present, sem feedback/vcache compartilhado).")
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.multithreaded_rsx,
                    "Multithreaded RSX",
                )
                .on_hover_text("PS3RECOMP_RSX_MT=1: descarrega o present/swapchain Vulkan para thread dedicada Win32 com ring buffer de 3 imagens de staging.")
                .changed()
            {
                changed = true;
            }
            cols[1].add_enabled_ui(false, |ui| {
                let mut zcull_off = false;
                let _ = ui
                    .checkbox(
                        &mut zcull_off,
                        "Disable ZCull Occlusion Queries (Não aplicável — sem queries ZCull na GPU)",
                    )
                    .on_disabled_hover_text(
                        "O renderer Vulkan atual não submete VkQueryPool / ZCull occlusion queries na GPU (e Sonic 4 não emite GET_REPORT 0x1800). Não há custo de ZCull a desativar.",
                    );
            });
        });
    });

    ui.add_space(10.0);
    ui.horizontal(|ui| {
        if ui
            .add(theme::primary_button(
                "Salvar Configurações",
                Vec2::new(190.0, 34.0),
            ))
            .clicked()
        {
            app.config.global_graphics.clamp();
            app.save_config();
            app.show_toast("Configurações gráficas salvas com sucesso.", false);
        }
        if ui.button("Restaurar Padrão Recomendado").clicked() {
            app.config.global_graphics.apply_preset(GraphicsPreset::Balanced);
            app.save_config();
            app.show_toast(
                "Padrão Equilibrado (1080p Nativo + 4× Aniso + Mailbox) restaurado.",
                false,
            );
        }
    });

    if changed && app.config.global_graphics != before {
        app.config.global_graphics.clamp();
        if before.preset == app.config.global_graphics.preset
            && app.config.global_graphics.preset != GraphicsPreset::Custom
        {
            app.config.global_graphics.preset = GraphicsPreset::Custom;
        }
        app.save_config();
    }
}
