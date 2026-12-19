use crate::app::LauncherApp;
use crate::config::{
    AntiAliasingSetting, AspectRatioSetting, DisplayMode, GraphicsBackendChoice, GraphicsPreset,
    OutputScalingFilter, PresentModeSetting, Ps3VideoResolution, Rpcs3ShaderMode,
    Rpcs3ShaderQuality,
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
        "Configurações Gráficas (Estilo RPCS3)",
        "Resolução, tela cheia, VSync, filtragem anisotrópica e a qualidade dos shaders entram no runtime Vulkan. O MSAA por hardware desta versão Linux ainda desenha em um alvo de 1 amostra; a opção é gravada, mas não muda a imagem.",
    );

    let mut changed = false;
    let before = app.config.global_graphics.clone();
    let overlay_before = app.config.linux_overlay.clone();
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
                "Resumo: {} | Aniso: {} | Aspecto: {}",
                app.config.global_graphics.summary_line(),
                if app.config.global_graphics.anisotropic_filter == 0 {
                    "Auto".to_string()
                } else {
                    format!("{}×", app.config.global_graphics.anisotropic_filter)
                },
                app.config.global_graphics.aspect_ratio.env_value(),
            ))
            .size(12.5)
            .color(theme::TEXT_SECONDARY),
        );
    });

    ui.add_space(12.0);

    #[cfg(target_os = "linux")]
    theme::card_frame().show(ui, |ui| {
        ui.horizontal(|ui| {
            ui.label(RichText::new("MangoHud").size(16.0).strong());
            theme::status_badge(ui, "Só no Linux", theme::RING_GOLD);
        });
        ui.add_space(4.0);
        if ui
            .checkbox(
                &mut app.config.linux_overlay.mangohud,
                "Mostrar MangoHud por cima do jogo (FPS, GPU e frametime)",
            )
            .on_hover_text(
                "O overlay aparece na janela do jogo. Esta tela do launcher não mostra o MangoHud.",
            )
            .changed()
        {
            changed = true;
        }
        if app.config.linux_overlay.mangohud
            && ui
                .add_sized(
                    [ui.available_width(), 22.0],
                    egui::TextEdit::singleline(&mut app.config.linux_overlay.mangohud_config)
                        .hint_text("Arquivo opcional do MangoHud (vazio usa o padrão)"),
                )
                .changed()
        {
            changed = true;
        }
    });
    #[cfg(target_os = "linux")]
    ui.add_space(12.0);

    let opengl = app.config.global_graphics.backend == GraphicsBackendChoice::OpenGL;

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
                        if ui
                            .selectable_value(
                                &mut app.config.global_graphics.backend,
                                GraphicsBackendChoice::Vulkan,
                                "Vulkan (Validado — Padrão)",
                            )
                            .changed()
                        {
                            changed = true;
                        }
                        if ui
                            .selectable_value(
                                &mut app.config.global_graphics.backend,
                                GraphicsBackendChoice::OpenGL,
                                "OpenGL 3.3 Core",
                            )
                            .changed()
                        {
                            changed = true;
                        }
                        ui.add_enabled_ui(false, |ui| {
                            let _ = ui.selectable_label(
                                false,
                                "Null / Headless (Apenas diagnóstico)",
                            );
                        });
                    });
            });
            ui.label(
                RichText::new(
                    "A escolha é salva no perfil e enviada como PS3RECOMP_GRAPHICS_BACKEND. \
                     Falha de init do backend selecionado é reportada sem fallback silencioso.",
                )
                .size(12.0)
                .color(theme::TEXT_SECONDARY),
            );
            if opengl {
                ui.label(
                    RichText::new(
                        "Com OpenGL, o que não entra no backend fica cinza. O valor salvo continua valendo ao voltar para o Vulkan.",
                    )
                    .size(12.0)
                    .color(theme::TEXT_SECONDARY),
                );
            }

            // Vulkan GPU selection
            ui.add_enabled_ui(!opengl, |ui| {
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
            })
            .response
            .on_disabled_hover_text(
                "A GPU escolhida só vale para o Vulkan. O OpenGL usa o contexto da janela.",
            );

            ui.add_space(6.0);
            ui.separator();
            ui.add_space(6.0);

            // Default PS3 Video Out Resolution
            ui.add_enabled_ui(!opengl, |ui| {
            ui.horizontal(|ui| {
                ui.label("Resolução PS3 (Video Out):");
                egui::ComboBox::from_id_salt("ps3_video_res")
                    .selected_text(app.config.global_graphics.ps3_video_res.label_pt())
                    .width(220.0)
                    .show_ui(ui, |ui| {
                        for res in [
                            Ps3VideoResolution::Auto,
                            Ps3VideoResolution::P1080,
                            Ps3VideoResolution::P720,
                        ] {
                            if ui
                                .selectable_value(
                                    &mut app.config.global_graphics.ps3_video_res,
                                    res,
                                    res.label_pt(),
                                )
                                .clicked()
                            {
                                changed = true;
                            }
                        }
                    });
            })
            .response
            .on_hover_text("Controla PS3_VIDEO_RES (cellVideoOut). Em 1080p o jogo cria buffers nativos de 1920×1080.")
            .on_disabled_hover_text(
                "O runtime atual não lê PS3_VIDEO_RES. A resolução da janela OpenGL é a de baixo.",
            );
            });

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

            // Aspect Ratio (stored in profile; backend Vulkan currently preserves native aspect ratio)
            ui.horizontal(|ui| {
                ui.label("Proporção (Aspect Ratio):");
                egui::ComboBox::from_id_salt("aspect_ratio")
                    .selected_text(app.config.global_graphics.aspect_ratio.label_pt())
                    .width(230.0)
                    .show_ui(ui, |ui| {
                        for ar in [
                            AspectRatioSetting::Auto,
                            AspectRatioSetting::Ratio16x9,
                            AspectRatioSetting::Ratio4x3,
                            AspectRatioSetting::Stretch,
                        ] {
                            if ui
                                .selectable_value(
                                    &mut app.config.global_graphics.aspect_ratio,
                                    ar,
                                    ar.label_pt(),
                                )
                                .clicked()
                            {
                                changed = true;
                            }
                        }
                    });
            })
            .response
            .on_hover_text("PS3RECOMP_ASPECT_RATIO. OpenGL letterboxa 16:9, 4:3 ou estica. Auto usa a proporção do framebuffer. Vulkan continua encaixando a proporção nativa do framebuffer.");

            // Output Scaling Filter
            ui.horizontal(|ui| {
                ui.label("Filtro de Escala de Saída:");
                egui::ComboBox::from_id_salt("output_filter")
                    .selected_text(app.config.global_graphics.output_filter.label_pt())
                    .width(220.0)
                    .show_ui(ui, |ui| {
                        for f in [OutputScalingFilter::Bilinear, OutputScalingFilter::Nearest] {
                            if ui
                                .selectable_value(
                                    &mut app.config.global_graphics.output_filter,
                                    f,
                                    f.label_pt(),
                                )
                                .clicked()
                            {
                                changed = true;
                            }
                        }
                        ui.add_enabled_ui(false, |ui| {
                            let _ = ui.selectable_label(
                                false,
                                "FidelityFX Super Resolution (AMD FSR — Ainda sem suporte)",
                            );
                        });
                    });
            })
            .response
            .on_hover_text("PS3RECOMP_VK_OUTPUT_FILTER. OpenGL usa esse filtro no blit da janela. Vulkan ainda não lê esta variável.");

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
                "PS3RECOMP_VK_ANISO e PS3RECOMP_GL_ANISO (auto|2|4|8|16). Força a anisotropia nos samplers lineares, limitada ao máximo da GPU. Auto segue o registro do jogo.",
            );

            ui.add_space(4.0);
            if !opengl {
                ui.label(
                    RichText::new("Dica: pressione F11 ou Alt+Enter dentro do jogo para alternar Tela Cheia.")
                        .size(11.5)
                        .color(theme::TEXT_MUTED),
                );
            }
        });

        // Right Column: VSync, Frame Pacing & Vulkan Pipeline
        theme::card_frame().show(&mut cols[1], |ui| {
            ui.horizontal(|ui| {
                ui.label(RichText::new("VSync, Pacing & Pipeline Vulkan").size(16.0).strong());
                if opengl {
                    theme::status_badge(ui, "Parte só no Vulkan", theme::TEXT_MUTED);
                } else {
                    theme::status_badge(ui, "Ativo no Runtime", theme::EMERALD_OK);
                }
            });
            ui.add_space(8.0);

            ui.horizontal(|ui| {
                ui.label("Modo de Apresentação (VSync):");
                let present_label = if opengl
                    && app.config.global_graphics.present_mode == PresentModeSetting::Mailbox
                {
                    "Mailbox (sem efeito no OpenGL)".to_string()
                } else {
                    app.config.global_graphics.present_mode.label_pt().to_string()
                };
                egui::ComboBox::from_id_salt("present_mode")
                    .selected_text(present_label)
                    .width(220.0)
                    .show_ui(ui, |ui| {
                        for mode in [
                            PresentModeSetting::Mailbox,
                            PresentModeSetting::Fifo,
                            PresentModeSetting::Immediate,
                        ] {
                            let mailbox_on_gl = opengl && mode == PresentModeSetting::Mailbox;
                            ui.add_enabled_ui(!mailbox_on_gl, |ui| {
                                let label = if mailbox_on_gl {
                                    "Mailbox (WGL não tem essa fila)".to_string()
                                } else {
                                    mode.label_pt().to_string()
                                };
                                if ui
                                    .selectable_value(
                                        &mut app.config.global_graphics.present_mode,
                                        mode,
                                        label,
                                    )
                                    .on_disabled_hover_text(
                                        "O OpenGL não tem fila mailbox. FIFO liga o VSync; Immediate deixa o intervalo em 0.",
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
            .on_hover_text("RSX_VK_PRESENT_MODE. Vulkan: mailbox, fifo ou immediate. OpenGL: FIFO liga wglSwapInterval(1); immediate fica em 0. WGL não tem fila mailbox.");

            ui.add_enabled_ui(!opengl, |ui| {
                if ui
                    .checkbox(
                        &mut app.config.global_graphics.gpu_sync_strict,
                        "Sincronização Estrita de GPU (RSX_VK_SYNC=1)",
                    )
                    .on_hover_text(
                        "Desativado (padrão): envio assíncrono em 2 slots para máximo FPS. Ativado: aguarda cada batch na GPU (mais lento, útil para diagnóstico).",
                    )
                    .on_disabled_hover_text(
                        "RSX_VK_SYNC só espera os batches do Vulkan. O OpenGL não lê essa opção.",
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
                    .on_disabled_hover_text("O agrupamento de draws existe só no command buffer do Vulkan.")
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
                    .on_disabled_hover_text("Essa barreira é inserida entre batches do Vulkan.")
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
                    .on_disabled_hover_text(
                        "O present direto é do swapchain Vulkan. O OpenGL continua com o blit da janela.",
                    )
                    .changed()
                {
                    changed = true;
                }
            });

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

            if ui
                .checkbox(
                    &mut app.config.global_graphics.fps_logging,
                    "Registrar Telemetria de FPS no Log (PS3RECOMP_VK_FPS=1)",
                )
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
            ui.add_enabled_ui(!opengl, |ui| {
                ui.horizontal(|ui| {
                    if ui
                        .checkbox(
                            &mut app.config.global_graphics.pipeline_cache_enabled,
                            "Cache de Pipeline Vulkan em Disco",
                        )
                        .on_disabled_hover_text(
                            "O cache em disco é de pipelines Vulkan. O OpenGL não grava esse arquivo.",
                        )
                        .changed()
                    {
                        changed = true;
                    }
                    if ui
                        .button("Limpar Cache")
                        .on_disabled_hover_text("O arquivo de cache é do Vulkan.")
                        .clicked()
                    {
                        let cache_file = app.paths.pipeline_cache_file();
                        if cache_file.is_file() {
                            match fs::remove_file(&cache_file) {
                                Ok(_) => {
                                    app.show_toast("Cache de pipeline Vulkan limpo com sucesso.", false)
                                }
                                Err(e) => app.show_toast(&format!("Erro ao limpar cache: {e}"), true),
                            }
                        } else {
                            app.show_toast("Nenhum arquivo de cache de pipeline encontrado.", false);
                        }
                    }
                });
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
            if opengl {
                theme::status_badge(ui, "Shader Mode e RSX MT só no Vulkan", theme::TEXT_MUTED);
            } else {
                theme::status_badge(ui, "Validado no Runtime Vulkan", theme::EMERALD_OK);
            }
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
                "PS3RECOMP_VK_MSAA e PS3RECOMP_GL_MSAA (0|auto|2|4|8). Vulkan resolve no render pass. OpenGL desenha em renderbuffer multisample e resolve para a textura 1×. Auto e Desativado ficam em 1×. FXAA não está implementado.",
            );

            cols[0].add_enabled_ui(!opengl, |ui| {
                ui.horizontal(|ui| {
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
                )
                .on_disabled_hover_text(
                    "A compilação assíncrona de SPIR-V é do Vulkan. O OpenGL compila o GLSL no momento do desenho.",
                );
            });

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
                "PS3RECOMP_VK_SHADER_QUALITY. Low/High/Ultra mudam mip e LOD bias no Vulkan e no OpenGL. A compactação SPIR-V e o sample shading ficam só no Vulkan.",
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
            cols[1].add_enabled_ui(!opengl, |ui| {
                if ui
                    .checkbox(
                        &mut app.config.global_graphics.multithreaded_rsx,
                        "Multithreaded RSX",
                    )
                    .on_hover_text("PS3RECOMP_RSX_MT=1: descarrega o present/swapchain Vulkan para thread dedicada Win32 com ring buffer de 3 imagens de staging.")
                    .on_disabled_hover_text(
                        "A thread de present é do swapchain Vulkan. O OpenGL apresenta na thread de vídeo.",
                    )
                    .changed()
                {
                    changed = true;
                }
            });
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
            app.config
                .global_graphics
                .apply_preset(GraphicsPreset::Balanced);
            app.save_config();
            app.show_toast(
                "Padrão Equilibrado (1080p Nativo + 4× Aniso + Mailbox) restaurado.",
                false,
            );
        }
    });

    if changed && (app.config.global_graphics != before || app.config.linux_overlay != overlay_before)
    {
        app.config.global_graphics.clamp();
        if before.preset == app.config.global_graphics.preset
            && app.config.global_graphics.preset != GraphicsPreset::Custom
        {
            app.config.global_graphics.preset = GraphicsPreset::Custom;
        }
        app.save_config();
    }
}
