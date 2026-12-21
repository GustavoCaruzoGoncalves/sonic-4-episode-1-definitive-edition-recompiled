use crate::app::LauncherApp;
use crate::config::{
    AntiAliasingSetting, AspectRatioSetting, DisplayMode, GraphicsBackendChoice, GraphicsPreset,
    OutputScalingFilter, PresentModeSetting, Ps3VideoResolution, Rpcs3ShaderMode,
    Rpcs3ShaderQuality,
};
use crate::i18n;
use crate::ui::theme;
use eframe::egui::{self, RichText, Vec2};
use std::fs;

const RESOLUTION_PRESETS: &[(&str, u32, u32)] = &[
    ("1280 × 720 (720p — 100%)", 1280, 720),
    ("1600 × 900 (900p — 125%)", 1600, 900),
    ("1920 × 1080 (1080p — 150%)", 1920, 1080),
    ("2560 × 1440 (1440p — 200%)", 2560, 1440),
    ("3840 × 2160 (4K — 300%)", 3840, 2160),
];

pub fn render_graphics(app: &mut LauncherApp, ui: &mut egui::Ui) {
    let title = i18n::t("graphics.title");
    let subtitle = i18n::t("graphics.subtitle");
    theme::section_heading(ui, &title, &subtitle);

    let mut changed = false;
    let before = app.config.global_graphics.clone();
    let overlay_before = app.config.linux_overlay.clone();
    let active_gpu = app
        .hardware
        .active_vulkan_gpu(&app.config.global_graphics.vulkan_device_override)
        .cloned();

    theme::card_frame().show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.label(RichText::new(i18n::t("graphics.preset")).strong().size(15.0));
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
                theme::status_badge(ui, i18n::t("preset.custom"), theme::RING_GOLD);
            }
        });
        ui.add_space(4.0);
        let aniso = if app.config.global_graphics.anisotropic_filter == 0 {
            i18n::t("common.auto")
        } else {
            format!("{}×", app.config.global_graphics.anisotropic_filter)
        };
        ui.label(
            RichText::new(i18n::tf(
                "graphics.summary",
                &[
                    ("summary", &app.config.global_graphics.summary_line()),
                    ("aniso", &aniso),
                    (
                        "aspect",
                        app.config.global_graphics.aspect_ratio.env_value(),
                    ),
                ],
            ))
            .size(12.5)
            .color(theme::TEXT_SECONDARY),
        );
    });

    ui.add_space(12.0);

    #[cfg(target_os = "linux")]
    theme::card_frame().show(ui, |ui| {
        ui.horizontal(|ui| {
            ui.label(RichText::new(i18n::t("graphics.mangohud")).size(16.0).strong());
            theme::status_badge(ui, i18n::t("graphics.linux_only"), theme::RING_GOLD);
        });
        ui.add_space(4.0);
        if ui
            .checkbox(
                &mut app.config.linux_overlay.mangohud,
                i18n::t("graphics.mangohud_toggle"),
            )
            .on_hover_text(i18n::t("graphics.mangohud_hint"))
            .changed()
        {
            changed = true;
        }
        if app.config.linux_overlay.mangohud
            && ui
                .add_sized(
                    [ui.available_width(), 22.0],
                    egui::TextEdit::singleline(&mut app.config.linux_overlay.mangohud_config)
                        .hint_text(i18n::t("graphics.mangohud_file")),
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
        theme::card_frame().show(&mut cols[0], |ui| {
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new(i18n::t("graphics.renderer_out"))
                        .size(16.0)
                        .strong(),
                );
                theme::status_badge(ui, i18n::t("graphics.active_runtime"), theme::EMERALD_OK);
            });
            ui.add_space(8.0);

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.renderer"));
                egui::ComboBox::from_id_salt("gfx_backend")
                    .selected_text(app.config.global_graphics.backend.label())
                    .width(240.0)
                    .show_ui(ui, |ui| {
                        if ui
                            .selectable_value(
                                &mut app.config.global_graphics.backend,
                                GraphicsBackendChoice::Vulkan,
                                i18n::t("backend.vulkan_default"),
                            )
                            .changed()
                        {
                            changed = true;
                        }
                        if ui
                            .selectable_value(
                                &mut app.config.global_graphics.backend,
                                GraphicsBackendChoice::OpenGL,
                                i18n::t("backend.opengl"),
                            )
                            .changed()
                        {
                            changed = true;
                        }
                        ui.add_enabled_ui(false, |ui| {
                            let _ = ui.selectable_label(false, i18n::t("backend.null"));
                        });
                    });
            });
            ui.label(
                RichText::new(i18n::t("graphics.backend_help"))
                    .size(12.0)
                    .color(theme::TEXT_SECONDARY),
            );
            if opengl {
                ui.label(
                    RichText::new(i18n::t("graphics.opengl_note"))
                        .size(12.0)
                        .color(theme::TEXT_SECONDARY),
                );
            }

            ui.add_enabled_ui(!opengl, |ui| {
                ui.horizontal(|ui| {
                    ui.label(i18n::t("graphics.vk_gpu"));
                    let current_gpu = if app.config.global_graphics.vulkan_device_override.is_empty()
                    {
                        i18n::t("graphics.vk_gpu_auto")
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
                                    i18n::t("graphics.vk_gpu_auto"),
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
            .on_disabled_hover_text(i18n::t("graphics.vk_gpu_hint"));

            ui.add_space(6.0);
            ui.separator();
            ui.add_space(6.0);

            ui.add_enabled_ui(!opengl, |ui| {
                ui.horizontal(|ui| {
                    ui.label(i18n::t("graphics.ps3_res"));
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
                .on_hover_text(i18n::t("graphics.ps3_res_hint"))
                .on_disabled_hover_text(i18n::t("graphics.ps3_res_gl"));
            });

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.target_res"));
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
            .on_hover_text(i18n::t("graphics.target_res_hint"));

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.custom_res"));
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
                ui.label(i18n::t("graphics.display_mode"));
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

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.aspect"));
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
            .on_hover_text(i18n::t("graphics.aspect_hint"));

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.filter"));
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
                            let _ = ui.selectable_label(false, i18n::t("filter.fsr"));
                        });
                    });
            })
            .response
            .on_hover_text(i18n::t("graphics.filter_hint"));

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.aniso"));
                let aniso_label = match app.config.global_graphics.anisotropic_filter {
                    0 => i18n::t("aniso.auto"),
                    v => i18n::tf("aniso.n", &[("n", &v.to_string())]),
                };
                egui::ComboBox::from_id_salt("aniso_filter")
                    .selected_text(aniso_label)
                    .width(220.0)
                    .show_ui(ui, |ui| {
                        for val in [0u32, 2, 4, 8, 16] {
                            let lbl = if val == 0 {
                                i18n::t("aniso.auto")
                            } else {
                                i18n::tf("aniso.n", &[("n", &val.to_string())])
                            };
                            let supported = active_gpu
                                .as_ref()
                                .map(|g| g.supports_aniso(val))
                                .unwrap_or(true);
                            ui.add_enabled_ui(supported, |ui| {
                                let text = if supported {
                                    lbl
                                } else {
                                    i18n::tf("aniso.over_limit", &[("label", &lbl)])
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
            .on_hover_text(i18n::t("graphics.aniso_hint"));

            ui.add_space(4.0);
            if !opengl {
                ui.label(
                    RichText::new(i18n::t("graphics.f11_hint"))
                        .size(11.5)
                        .color(theme::TEXT_MUTED),
                );
            }
        });

        theme::card_frame().show(&mut cols[1], |ui| {
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new(i18n::t("graphics.vsync_pipe"))
                        .size(16.0)
                        .strong(),
                );
                if opengl {
                    theme::status_badge(ui, i18n::t("graphics.vk_only_part"), theme::TEXT_MUTED);
                } else {
                    theme::status_badge(ui, i18n::t("graphics.active_runtime"), theme::EMERALD_OK);
                }
            });
            ui.add_space(8.0);

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.present_mode"));
                let present_label = if opengl
                    && app.config.global_graphics.present_mode == PresentModeSetting::Mailbox
                {
                    i18n::t("present.mailbox_gl")
                } else {
                    app.config.global_graphics.present_mode.label_pt()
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
                                    i18n::t("present.mailbox_gl_disabled")
                                } else {
                                    mode.label_pt()
                                };
                                if ui
                                    .selectable_value(
                                        &mut app.config.global_graphics.present_mode,
                                        mode,
                                        label,
                                    )
                                    .on_disabled_hover_text(i18n::t("graphics.mailbox_gl_hint"))
                                    .clicked()
                                {
                                    changed = true;
                                }
                            });
                        }
                    });
            })
            .response
            .on_hover_text(i18n::t("graphics.present_hint"));

            ui.add_enabled_ui(!opengl, |ui| {
                if ui
                    .checkbox(
                        &mut app.config.global_graphics.gpu_sync_strict,
                        i18n::t("graphics.gpu_sync"),
                    )
                    .on_hover_text(i18n::t("graphics.gpu_sync_hint"))
                    .on_disabled_hover_text(i18n::t("graphics.gpu_sync_gl"))
                    .changed()
                {
                    changed = true;
                }

                if ui
                    .checkbox(
                        &mut app.config.global_graphics.draw_batching,
                        i18n::t("graphics.draw_batch"),
                    )
                    .on_hover_text(i18n::t("graphics.draw_batch_hint"))
                    .on_disabled_hover_text(i18n::t("graphics.draw_batch_gl"))
                    .changed()
                {
                    changed = true;
                }

                if ui
                    .checkbox(
                        &mut app.config.global_graphics.draw_batch_full_barrier,
                        i18n::t("graphics.full_barrier"),
                    )
                    .on_hover_text(i18n::t("graphics.full_barrier_hint"))
                    .on_disabled_hover_text(i18n::t("graphics.full_barrier_gl"))
                    .changed()
                {
                    changed = true;
                }

                if ui
                    .checkbox(
                        &mut app.config.global_graphics.direct_present,
                        i18n::t("graphics.direct_present"),
                    )
                    .on_hover_text(i18n::t("graphics.direct_present_hint"))
                    .on_disabled_hover_text(i18n::t("graphics.direct_present_gl"))
                    .changed()
                {
                    changed = true;
                }
            });

            if ui
                .checkbox(
                    &mut app.config.global_graphics.guest_shader_programs,
                    i18n::t("graphics.guest_shaders"),
                )
                .on_hover_text(i18n::t("graphics.guest_shaders_hint"))
                .changed()
            {
                changed = true;
            }

            if ui
                .checkbox(
                    &mut app.config.global_graphics.fps_logging,
                    i18n::t("graphics.fps_log"),
                )
                .changed()
            {
                changed = true;
            }

            ui.horizontal(|ui| {
                ui.label(i18n::t("graphics.frame_wait"));
                if ui
                    .add(
                        egui::Slider::new(&mut app.config.global_graphics.frame_wait_ms, 0..=33)
                            .suffix(" ms"),
                    )
                    .on_hover_text(i18n::t("graphics.frame_wait_hint"))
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
                            i18n::t("graphics.pipeline_cache"),
                        )
                        .on_disabled_hover_text(i18n::t("graphics.pipeline_cache_gl"))
                        .changed()
                    {
                        changed = true;
                    }
                    let clear = i18n::t("graphics.clear_cache");
                    if ui
                        .button(&clear)
                        .on_disabled_hover_text(i18n::t("graphics.clear_cache_gl"))
                        .clicked()
                    {
                        let cache_file = app.paths.pipeline_cache_file();
                        if cache_file.is_file() {
                            match fs::remove_file(&cache_file) {
                                Ok(_) => app.show_toast(&i18n::t("graphics.cache_cleared"), false),
                                Err(e) => app.show_toast(
                                    &i18n::tf(
                                        "graphics.cache_clear_err",
                                        &[("err", &e.to_string())],
                                    ),
                                    true,
                                ),
                            }
                        } else {
                            app.show_toast(&i18n::t("graphics.cache_missing"), false);
                        }
                    }
                });
            });
        });
    });

    ui.add_space(12.0);

    theme::card_frame().show(ui, |ui| {
        ui.horizontal(|ui| {
            ui.label(RichText::new(i18n::t("graphics.advanced")).size(15.5).strong());
            if opengl {
                theme::status_badge(ui, i18n::t("graphics.shader_mt_vk"), theme::TEXT_MUTED);
            } else {
                theme::status_badge(ui, i18n::t("graphics.validated_vk"), theme::EMERALD_OK);
            }
        });
        ui.add_space(4.0);
        let cap_text = active_gpu
            .as_ref()
            .map(|g| g.capabilities_summary())
            .unwrap_or_else(|| i18n::t("graphics.caps_pending"));
        ui.label(
            RichText::new(format!("{cap_text} • {}", i18n::t("graphics.next_launch")))
                .size(12.0)
                .color(theme::TEXT_SECONDARY),
        );
        ui.add_space(8.0);

        ui.columns(2, |cols| {
            cols[0].horizontal(|ui| {
                ui.label(i18n::t("graphics.aa"));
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
                                    i18n::tf("aa.unsupported_gpu", &[("label", &aa.label_pt())])
                                } else {
                                    aa.label_pt()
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
            .on_hover_text(i18n::t("graphics.aa_hint"));

            cols[0].horizontal(|ui| {
                ui.label(i18n::t("graphics.shader_mode"));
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
            .on_hover_text(i18n::t("graphics.shader_mode_hint"));

            cols[0].horizontal(|ui| {
                ui.label(i18n::t("graphics.shader_quality"));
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
            .on_hover_text(i18n::t("graphics.shader_quality_hint"));

            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.write_color_buffers,
                    i18n::t("graphics.wcb"),
                )
                .on_hover_text(i18n::t("graphics.wcb_hint"))
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.write_depth_buffer,
                    i18n::t("graphics.wdb"),
                )
                .on_hover_text(i18n::t("graphics.wdb_hint"))
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.read_color_buffers,
                    i18n::t("graphics.rcb"),
                )
                .on_hover_text(i18n::t("graphics.rcb_hint"))
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.read_depth_buffer,
                    i18n::t("graphics.rdb"),
                )
                .on_hover_text(i18n::t("graphics.rdb_hint"))
                .changed()
            {
                changed = true;
            }
            if cols[1]
                .checkbox(
                    &mut app.config.global_graphics.strict_rendering_mode,
                    i18n::t("graphics.strict"),
                )
                .on_hover_text(i18n::t("graphics.strict_hint"))
                .changed()
            {
                changed = true;
            }
            cols[1].add_enabled_ui(!opengl, |ui| {
                if ui
                    .checkbox(
                        &mut app.config.global_graphics.multithreaded_rsx,
                        i18n::t("graphics.rsx_mt"),
                    )
                    .on_hover_text(i18n::t("graphics.rsx_mt_hint"))
                    .on_disabled_hover_text(i18n::t("graphics.rsx_mt_gl"))
                    .changed()
                {
                    changed = true;
                }
            });
            cols[1].add_enabled_ui(false, |ui| {
                let mut zcull_off = false;
                let _ = ui
                    .checkbox(&mut zcull_off, i18n::t("graphics.zcull"))
                    .on_disabled_hover_text(i18n::t("graphics.zcull_hint"));
            });
        });
    });

    ui.add_space(10.0);
    ui.horizontal(|ui| {
        let save = i18n::t("graphics.save");
        if ui
            .add(theme::primary_button(&save, Vec2::new(190.0, 34.0)))
            .clicked()
        {
            app.config.global_graphics.clamp();
            app.save_config();
            app.show_toast(&i18n::t("graphics.saved"), false);
        }
        if ui.button(i18n::t("graphics.restore")).clicked() {
            app.config
                .global_graphics
                .apply_preset(GraphicsPreset::Balanced);
            app.save_config();
            app.show_toast(&i18n::t("graphics.restored"), false);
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
