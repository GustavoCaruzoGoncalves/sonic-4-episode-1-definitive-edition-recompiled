//! The graphics screen: the same three groups of options on every platform. What an option is,
//! when it applies and why a device may lack it come from `graphics_options`.

use crate::app::LauncherApp;
use crate::config::{
    AntiAliasingSetting, AspectRatioSetting, DisplayMode, GraphicsBackendChoice, GraphicsConfig, GraphicsPreset,
    OutputScalingFilter, PresentModeSetting, Ps3VideoResolution, Rpcs3ShaderMode, Rpcs3ShaderQuality, SceneResolution,
    FPS_CUSTOM_MAX, FPS_CUSTOM_MIN, FPS_PRESETS, MOBILE_HEIGHT_MIN,
};
use crate::graphics_options::{self, uses_opengl, Capabilities, Opt, Session, MAX_WORKERS};
use crate::hardware::VulkanGpuInfo;
use crate::i18n;
use crate::platform::{HANDHELD, IS_ANDROID, IS_SWITCH};
use crate::ui::{layout, theme};
use eframe::egui::{self, RichText, Ui};
use std::fs;
use std::sync::Arc;
use std::time::{Duration, Instant};

const RESOLUTION_PRESETS: &[(&str, u32, u32)] = &[
    ("1280 × 720 (720p — 100%)", 1280, 720),
    ("1600 × 900 (900p — 125%)", 1600, 900),
    ("1920 × 1080 (1080p — 150%)", 1920, 1080),
    ("2560 × 1440 (1440p — 200%)", 2560, 1440),
    ("3840 × 2160 (4K — 300%)", 3840, 2160),
];

pub fn render_graphics(app: &mut LauncherApp, ui: &mut Ui) {
    let live = i18n::tf("graphics.live_note", &[("tag", &i18n::t("graphics.live_tag"))]);
    let subtitle = if IS_SWITCH { i18n::t("graphics.next_launch") } else { live };
    theme::section_heading(ui, &i18n::t("graphics.title"), &subtitle);

    #[cfg(switch)]
    crate::ui::switch_defaults::note(app, ui);

    let mut changed = false;
    let before = app.config.global_graphics.clone();
    let overlay_before = app.config.linux_overlay.clone();
    let gpus = app.hardware.vulkan_gpus.clone();
    let facts = last_session(app, ui);
    let gpu = app.hardware.active_vulkan_gpu(&before.vulkan_device_override).cloned();
    let caps = Capabilities::new(gpu, Session::parse(facts.iter().map(String::as_str)));

    #[cfg(not(switch))]
    {
        changed |= crate::ui::auto_graphics::card(app, ui);
    }
    // Presets are for setting things by hand.
    #[cfg(not(switch))]
    let by_hand = app.config.global_graphics.auto_mode == crate::auto_graphics::AutoMode::Manual;
    #[cfg(switch)]
    let by_hand = true;
    if by_hand {
        changed |= preset_card(app, ui);
        ui.add_space(8.0);
    }
    let mut clear_cache = false;
    let g = &mut app.config.global_graphics;
    group(ui, "graphics.section_output", |ui| changed |= output_rows(g, &gpus, &caps, ui));
    group(ui, "graphics.section_pacing", |ui| changed |= pacing_rows(g, &caps, &mut clear_cache, ui));
    group(ui, "graphics.section_rpcs3", |ui| changed |= renderer_rows(g, &caps, ui));
    crate::ui::phone_textures::card(app, ui);
    crate::ui::classic_sonic::card(app, ui);
    #[cfg(all(target_os = "linux", not(switch)))]
    {
        changed |= mangohud_card(app, ui);
        ui.add_space(8.0);
    }
    effective_card(&caps, &facts, ui);
    if clear_cache {
        clear_pipeline_cache(app);
    }

    ui.add_space(10.0);
    if layout::button(ui, i18n::t("graphics.restore")).clicked() {
        app.config.global_graphics.restore_defaults();
        // Automatic is the standard: with what was measured on this device.
        #[cfg(not(switch))]
        crate::auto_graphics::apply(&mut app.config.global_graphics, &app.auto.profile);
        commit(app);
        app.show_toast(&i18n::t("graphics.restored"), false);
    }

    if changed && (app.config.global_graphics != before || app.config.linux_overlay != overlay_before) {
        let g = &mut app.config.global_graphics;
        g.clamp();
        if *g != before && before.preset == g.preset {
            g.preset = GraphicsPreset::Custom;
        }
        #[cfg(switch)]
        if before.leaves_standard(g) {
            app.pending_graphics = Some(std::mem::replace(g, before));
            return;
        }
        #[cfg(not(switch))]
        {
            let released = crate::auto_graphics::release_changed(&before, g);
            if !released.is_empty() {
                let names: Vec<_> = released.iter().map(|p| p.label()).collect();
                app.show_toast(&i18n::tf("auto.released", &[("names", &names.join(", "))]), false);
            }
        }
        commit(app);
    }
    #[cfg(switch)]
    if let Some(accepted) = crate::ui::switch_defaults::dialog(app, ui) {
        app.config.global_graphics = accepted;
        commit(app);
    }
}

/// Saves, and hands a running game what it can take without starting again.
fn commit(app: &mut LauncherApp) {
    app.save_config();
    let path = app.paths.live_graphics_file();
    if let Err(e) = graphics_options::write_live(&path, &app.config.global_graphics) {
        app.show_toast(&format!("{}: {e}", path.display()), true);
    }
}

/// The renderer's own lines about the last session, read from its log every few seconds.
fn last_session(app: &LauncherApp, ui: &Ui) -> Arc<Vec<String>> {
    type Kept = Option<(Instant, Arc<Vec<String>>)>;
    let id = egui::Id::unique("gfx_last_session");
    if let Some((at, facts)) = ui.data(|d| d.get_temp::<Kept>(id)).flatten() {
        if at.elapsed() < Duration::from_secs(3) {
            return facts;
        }
    }
    let facts = Arc::new(app.runtime.renderer_facts(&app.paths));
    ui.data_mut(|d| d.insert_temp::<Kept>(id, Some((Instant::now(), facts.clone()))));
    facts
}

fn note(ui: &mut Ui, text: String) {
    ui.label(RichText::new(text).size(12.0).color(theme::TEXT_SECONDARY));
}

fn group(ui: &mut Ui, title: &str, add: impl FnOnce(&mut Ui)) {
    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.label(theme::title(i18n::t(title)));
        ui.add_space(4.0);
        add(ui);
    });
    ui.add_space(8.0);
}

/// The option's name, marked when a running game takes the change.
fn name(opt: Opt, g: &GraphicsConfig) -> String {
    if opt.applies_live(g) {
        format!("{} · {}", opt.label(), i18n::t("graphics.live_tag"))
    } else {
        opt.label()
    }
}

/// One option: dimmed, with the reason below, where this device cannot use it.
fn row(ui: &mut Ui, g: &mut GraphicsConfig, opt: Opt, add: impl FnOnce(&mut Ui, &mut GraphicsConfig, &str) -> bool) -> bool {
    let label = name(opt, g);
    let reason = opt.unavailable(g);
    let changed = ui.add_enabled_ui(reason.is_none(), |ui| add(ui, g, &label)).inner;
    if let Some(reason) = reason {
        note(ui, reason);
        ui.add_space(4.0);
        return false;
    }
    changed
}

fn switch(ui: &mut Ui, g: &mut GraphicsConfig, opt: Opt, hint: &str, value: fn(&mut GraphicsConfig) -> &mut bool) -> bool {
    row(ui, g, opt, |ui, g, label| {
        let hint = (!hint.is_empty()).then(|| i18n::t(hint));
        layout::toggle(ui, value(g), label, hint.as_deref())
    })
}

const NATIVE_MESHES_QUESTION: &str = "native_meshes_question";

/// The button that goes back closes the question before it leaves the page.
pub fn close_question(ctx: &egui::Context) -> bool {
    ctx.data_mut(|d| d.remove_temp::<bool>(egui::Id::unique(NATIVE_MESHES_QUESTION))).is_some()
}

/// Turning this one off costs speed, so it asks first.
fn native_meshes_row(ui: &mut Ui, g: &mut GraphicsConfig) -> bool {
    let question = egui::Id::unique(NATIVE_MESHES_QUESTION);
    let mut changed = switch(ui, g, Opt::NativeMeshes, "graphics.native_meshes_hint", |g| &mut g.native_meshes);
    if changed && !g.native_meshes {
        g.native_meshes = true;
        changed = false;
        ui.ctx().data_mut(|d| d.insert_temp(question, true));
    }
    if ui.ctx().data(|d| d.get_temp::<bool>(question)).is_none() {
        return changed;
    }
    let window = egui::Window::new(i18n::t("graphics.native_meshes_off"))
        .collapsible(false)
        .resizable(false)
        .anchor(egui::Align2::CENTER_CENTER, egui::Vec2::ZERO)
        .show(ui.ctx(), |ui| {
            ui.set_max_width((ui.ctx().content_rect().width() - 80.0).min(460.0));
            #[cfg(switch)]
            crate::ui::pad_nav::claim_first(ui.ctx());
            ui.label(RichText::new(i18n::t("graphics.native_meshes_warning")).color(theme::WARN_AMBER));
            ui.add_space(10.0);
            ui.horizontal(|ui| {
                if layout::button(ui, i18n::t("graphics.native_meshes_keep")).clicked() {
                    close_question(ui.ctx());
                }
                let yes = i18n::t("graphics.native_meshes_yes");
                if ui.add(theme::danger_button(&yes, egui::Vec2::new(130.0, 34.0))).clicked() {
                    g.native_meshes = false;
                    changed = true;
                    close_question(ui.ctx());
                }
            });
        });
    #[cfg(switch)]
    if let Some(window) = &window {
        ui.ctx().memory_mut(|m| m.set_modal_layer(window.response.layer_id));
    }
    let _ = window;
    changed
}

/// A choice the device lacks says so in the list.
fn offered(label: String, ok: bool, why: &str) -> String {
    if ok { label } else { i18n::tf(why, &[("label", &label)]) }
}

const PRESETS: [GraphicsPreset; 4] =
    [GraphicsPreset::Performance, GraphicsPreset::Balanced, GraphicsPreset::Quality, GraphicsPreset::Ultra];

fn preset_card(app: &mut LauncherApp, ui: &mut Ui) -> bool {
    let g = &mut app.config.global_graphics;
    let mut preset = g.preset;
    // The part in brackets repeats the name in English.
    let short = |p: GraphicsPreset| p.label_pt().split([' ', '（', '(']).next().unwrap_or_default().to_string();
    let changed = layout::segments(ui, &mut preset, &PRESETS.map(|p| (p, short(p))));
    if changed {
        g.apply_preset(preset);
    }
    if g.preset == GraphicsPreset::Custom {
        note(ui, i18n::t("preset.custom"));
    }
    changed
}

#[cfg(all(target_os = "linux", not(switch)))]
fn mangohud_card(app: &mut LauncherApp, ui: &mut Ui) -> bool {
    let mut changed = false;
    theme::card(ui, |ui| {
        ui.label(theme::title(i18n::t("graphics.mangohud")));
        ui.add_space(4.0);
        let overlay = &mut app.config.linux_overlay;
        changed |= layout::toggle(
            ui,
            &mut overlay.mangohud,
            &i18n::t("graphics.mangohud_toggle"),
            Some(&i18n::t("graphics.mangohud_hint")),
        );
        if overlay.mangohud {
            changed |= ui
                .add_sized(
                    [ui.available_width(), 22.0],
                    egui::TextEdit::singleline(&mut overlay.mangohud_config)
                        .hint_text(i18n::t("graphics.mangohud_file")),
                )
                .changed();
        }
    });
    changed
}

/// Renderer, resolution and output.
fn output_rows(g: &mut GraphicsConfig, gpus: &[VulkanGpuInfo], caps: &Capabilities, ui: &mut Ui) -> bool {
    let mut changed = backend_rows(g, ui);
    if gpus.len() < 2 && g.vulkan_device_override.is_empty() {
        // Nothing to choose from: the card in use is stated.
        let name = caps
            .gpu()
            .map(|gpu| format!("{} · Vulkan {}", gpu.name, gpu.api_version))
            .unwrap_or_else(|| i18n::t("hardware.vk_no_gpu"));
        layout::info_row(ui, &Opt::Gpu.label(), &name);
        ui.add_space(4.0);
    } else {
        changed |= row(ui, g, Opt::Gpu, |ui, g, label| {
            layout::field(ui, label, None, 240.0, |ui, w| {
                let auto = i18n::t("graphics.vk_gpu_auto");
                let chosen = &mut g.vulkan_device_override;
                let current = if chosen.is_empty() { auto.clone() } else { chosen.clone() };
                let options = std::iter::once((String::new(), auto, true))
                    .chain(gpus.iter().map(|gpu| (gpu.name.clone(), format!("{} ({})", gpu.name, gpu.device_type), true)));
                layout::choice(ui, "vk_gpu_select", w, chosen, current, options)
            })
        });
    }
    changed |= row(ui, g, Opt::Ps3Resolution, |ui, g, label| {
        let hint = i18n::t("graphics.ps3_res_hint");
        layout::field(ui, label, Some(&hint), 220.0, |ui, w| {
            let all = [Ps3VideoResolution::Auto, Ps3VideoResolution::P1080, Ps3VideoResolution::P720];
            let current = g.ps3_video_res.label_pt();
            layout::choice(ui, "ps3_video_res", w, &mut g.ps3_video_res, current, all.map(|r| (r, r.label_pt(), true)))
        })
    });
    changed |= if HANDHELD { handheld_sizes(g, caps, ui) } else { desktop_sizes(g, ui) };
    changed |= row(ui, g, Opt::DisplayMode, |ui, g, label| {
        layout::field(ui, label, None, 240.0, |ui, w| {
            let all = [DisplayMode::Windowed, DisplayMode::BorderlessFullscreen];
            let current = g.display_mode.label_pt();
            layout::choice(ui, "display_mode", w, &mut g.display_mode, current, all.map(|m| (m, m.label_pt(), true)))
        })
    });
    changed |= row(ui, g, Opt::AspectRatio, |ui, g, label| {
        let hint = i18n::t("graphics.aspect_hint");
        layout::field(ui, label, Some(&hint), 230.0, |ui, w| {
            let all = [
                AspectRatioSetting::Auto,
                AspectRatioSetting::Ratio16x9,
                AspectRatioSetting::Ratio4x3,
                AspectRatioSetting::Stretch,
            ];
            let current = g.aspect_ratio.label_pt();
            layout::choice(ui, "aspect_ratio", w, &mut g.aspect_ratio, current, all.map(|a| (a, a.label_pt(), true)))
        })
    });
    changed |= switch(ui, g, Opt::Ultrawide, "graphics.ultrawide_hint", |g| &mut g.ultrawide);
    changed |= row(ui, g, Opt::OutputFilter, |ui, g, label| {
        let hint = i18n::t("graphics.filter_hint");
        layout::field(ui, label, Some(&hint), 220.0, |ui, w| {
            let current = g.output_filter.label_pt();
            // FSR is the one entry without a value of its own: it cannot be picked.
            let mut picked = Some(g.output_filter);
            let options = [OutputScalingFilter::Bilinear, OutputScalingFilter::Nearest]
                .map(|f| (Some(f), f.label_pt(), true))
                .into_iter()
                .chain([(None, i18n::t("filter.fsr"), false)]);
            let hit = layout::choice(ui, "output_filter", w, &mut picked, current, options);
            g.output_filter = picked.unwrap_or(g.output_filter);
            hit
        })
    });
    changed |= row(ui, g, Opt::Anisotropy, |ui, g, label| {
        let hint = i18n::t("graphics.aniso_hint");
        layout::field(ui, label, Some(&hint), 220.0, |ui, w| {
            let text = |v: u32| match v {
                0 => i18n::t("aniso.auto"),
                v => i18n::tf("aniso.n", &[("n", &v.to_string())]),
            };
            let current = text(g.anisotropic_filter);
            let options = [0u32, 2, 4, 8, 16].map(|v| {
                let ok = caps.aniso(v);
                (v, offered(text(v), ok, "aniso.over_limit"), ok)
            });
            layout::choice(ui, "aniso_filter", w, &mut g.anisotropic_filter, current, options)
        })
    });
    changed
}

fn desktop_sizes(g: &mut GraphicsConfig, ui: &mut Ui) -> bool {
    let mut changed = row(ui, g, Opt::TargetResolution, |ui, g, label| {
        let hint = i18n::t("graphics.target_res_hint");
        layout::field(ui, label, Some(&hint), 210.0, |ui, w| {
            let mut size = (g.width, g.height);
            let current = format!("{} × {}", g.width, g.height);
            let presets = RESOLUTION_PRESETS.iter().map(|(label, w, h)| ((*w, *h), label.to_string(), true));
            let hit = layout::choice(ui, "res_preset", w, &mut size, current, presets);
            (g.width, g.height) = size;
            hit
        })
    });
    changed |= row(ui, g, Opt::CustomResolution, |ui, g, label| {
        layout::field(ui, label, None, 0.0, |ui, _| {
            ui.horizontal(|ui| {
                let width = ui.add(egui::DragValue::new(&mut g.width).range(320..=7680).speed(16).suffix(" px")).changed();
                ui.label("×");
                width | ui.add(egui::DragValue::new(&mut g.height).range(180..=4320).speed(16).suffix(" px")).changed()
            })
            .inner
        })
    });
    changed
}

/// Phones and the Switch have one screen: the size of the picture made for it is what changes.
fn handheld_sizes(g: &mut GraphicsConfig, caps: &Capabilities, ui: &mut Ui) -> bool {
    let mut changed = row(ui, g, Opt::TargetResolution, |ui, g, label| {
        let hint = i18n::t("graphics.target_res_android_hint");
        layout::field(ui, label, Some(&hint), 220.0, |ui, w| {
            let auto = i18n::t("graphics.res_auto");
            let current = if g.follows_dock() { auto.clone() } else { format!("{} × {}", g.width, g.height) };
            let follow = IS_SWITCH.then_some((0, auto, true));
            let fixed = [(720, "1280 × 720".to_string(), true), (1080, "1920 × 1080".to_string(), true)];
            layout::choice(ui, "res_preset", w, &mut g.height, current, follow.into_iter().chain(fixed))
        })
    });
    changed |= row(ui, g, Opt::CustomResolution, |ui, g, label| {
        layout::field(ui, label, None, 220.0, |ui, w| {
            let mut height = if g.follows_dock() { 1080 } else { g.height };
            let hit = layout::slider(ui, w, &mut height, MOBILE_HEIGHT_MIN..=1080, 0.0, 0, "p").changed();
            if hit {
                g.height = height;
            }
            hit
        })
    });
    changed |= row(ui, g, Opt::SceneResolution, |ui, g, label| {
        let hint = i18n::t("graphics.scene_res_hint");
        layout::field(ui, label, Some(&hint), 220.0, |ui, w| {
            let all = [SceneResolution::Auto, SceneResolution::Native, SceneResolution::P720];
            let current = g.scene_resolution.label();
            layout::choice(ui, "scene_res", w, &mut g.scene_resolution, current, all.map(|s| (s, s.label(), true)))
        })
    });
    if IS_ANDROID && g.scene_resolution == SceneResolution::Auto && g.height >= 1080 {
        if let Some(gpu) = caps.gpu() {
            note(ui, i18n::t(if gpu.texture_bc { "graphics.scene_auto_native" } else { "graphics.scene_auto_720" }));
        }
    }
    changed
}

/// VSync, pacing and the Vulkan pipeline.
fn pacing_rows(g: &mut GraphicsConfig, caps: &Capabilities, clear_cache: &mut bool, ui: &mut Ui) -> bool {
    let opengl = uses_opengl(g);
    let mut changed = row(ui, g, Opt::PresentMode, |ui, g, label| {
        let hint = i18n::t(if opengl { "graphics.mailbox_gl_hint" } else { "graphics.present_hint" });
        layout::field(ui, label, Some(&hint), 220.0, |ui, w| {
            let text = |mode: PresentModeSetting| match (opengl && mode == PresentModeSetting::Mailbox, caps.present(mode)) {
                (true, _) => (i18n::t("present.mailbox_gl_disabled"), false),
                (_, ok) => (offered(mode.label_pt(), opengl || ok, "present.not_offered"), opengl || ok),
            };
            let current = text(g.present_mode).0;
            let options = [PresentModeSetting::Mailbox, PresentModeSetting::Fifo, PresentModeSetting::Immediate].map(|mode| {
                let (label, ok) = text(mode);
                (mode, label, ok)
            });
            layout::choice(ui, "present_mode", w, &mut g.present_mode, current, options)
        })
    });
    changed |= row(ui, g, Opt::FpsLimit, |ui, g, label| {
        let hint = i18n::t("graphics.fps_limit_hint");
        layout::field(ui, label, Some(&hint), 160.0, |ui, w| {
            let custom = (true, if g.fps_limit == 0 { 60 } else { g.fps_limit });
            let text = |(custom, fps): (bool, u32)| match (custom, fps) {
                (true, _) => i18n::t("graphics.fps_custom"),
                (_, 0) => i18n::t("graphics.fps_unlimited"),
                (_, fps) => format!("{fps} FPS"),
            };
            let mut picked = (g.fps_custom, g.fps_limit);
            let current = text(picked);
            let options = FPS_PRESETS.map(|fps| (false, fps)).into_iter().chain([custom, (false, 0)]);
            let hit = layout::choice(ui, "fps_limit", w, &mut picked, current, options.map(|v| (v, text(v), true)));
            (g.fps_custom, g.fps_limit) = picked;
            hit
        })
    });
    if g.fps_custom {
        changed |= layout::field(ui, &i18n::t("graphics.fps_custom_value"), None, 100.0, |ui, w| {
            if HANDHELD {
                // Phone displays stop well below the desktop maximum.
                layout::slider(ui, w, &mut g.fps_limit, FPS_CUSTOM_MIN..=240, 0.0, 0, "").changed()
            } else {
                ui.add(egui::DragValue::new(&mut g.fps_limit).range(FPS_CUSTOM_MIN..=FPS_CUSTOM_MAX).suffix(" FPS")).changed()
            }
        });
    }
    changed |= row(ui, g, Opt::FrameWait, |ui, g, label| {
        let hint = i18n::t("graphics.frame_wait_hint");
        layout::field(ui, label, Some(&hint), 100.0, |ui, w| {
            layout::slider(ui, w, &mut g.frame_wait_ms, 0..=33, 0.0, 0, " ms").changed()
        })
    });
    changed |= switch(ui, g, Opt::GpuSync, "graphics.gpu_sync_hint", |g| &mut g.gpu_sync_strict);
    changed |= switch(ui, g, Opt::DrawBatching, "graphics.draw_batch_hint", |g| &mut g.draw_batching);
    changed |= switch(ui, g, Opt::FullBarrier, "graphics.full_barrier_hint", |g| &mut g.draw_batch_full_barrier);
    changed |= !IS_SWITCH && native_meshes_row(ui, g);    // built without it: runtime/switch/patch_sources.py
    changed |= switch(ui, g, Opt::DirectPresent, "graphics.direct_present_hint", |g| &mut g.direct_present);
    changed |= switch(ui, g, Opt::GuestShaders, "graphics.guest_shaders_hint", |g| &mut g.guest_shader_programs);
    changed |= switch(ui, g, Opt::FpsLog, "", |g| &mut g.fps_logging);
    changed |= switch(ui, g, Opt::PipelineCache, "", |g| &mut g.pipeline_cache_enabled);
    ui.add_enabled_ui(!opengl, |ui| {
        *clear_cache |= ui
            .button(i18n::t("graphics.clear_cache"))
            .on_disabled_hover_text(i18n::t("graphics.clear_cache_gl"))
            .clicked();
    });
    changed
}

/// The options RPCS3 has too.
fn renderer_rows(g: &mut GraphicsConfig, caps: &Capabilities, ui: &mut Ui) -> bool {
    let mut changed = row(ui, g, Opt::AntiAliasing, |ui, g, label| {
        let hint = i18n::t("graphics.aa_hint");
        layout::field(ui, label, Some(&hint), 250.0, |ui, w| {
            let current = g.anti_aliasing.label_pt();
            let options = [
                AntiAliasingSetting::Disabled,
                AntiAliasingSetting::Auto,
                AntiAliasingSetting::Msaa2x,
                AntiAliasingSetting::Msaa4x,
                AntiAliasingSetting::Msaa8x,
                AntiAliasingSetting::Fxaa,
            ]
            .map(|aa| {
                let ok = caps.msaa(aa);
                (aa, offered(aa.label_pt(), ok, "aa.unsupported_gpu"), aa.is_supported() && ok)
            });
            layout::choice(ui, "rpcs3_aa", w, &mut g.anti_aliasing, current, options)
        })
    });
    changed |= row(ui, g, Opt::ShaderMode, |ui, g, label| {
        let hint = i18n::t("graphics.shader_mode_hint");
        layout::field(ui, label, Some(&hint), 270.0, |ui, w| {
            let current = g.shader_mode.label_pt();
            let options = [
                Rpcs3ShaderMode::AsyncMultiThreaded,
                Rpcs3ShaderMode::Sync,
                Rpcs3ShaderMode::AsyncLegacy,
                Rpcs3ShaderMode::InterpreterOnly,
            ]
            .map(|m| (m, m.label_pt(), m.is_supported()));
            layout::choice(ui, "rpcs3_shader_mode", w, &mut g.shader_mode, current, options)
        })
    });
    changed |= row(ui, g, Opt::ShaderWorkers, |ui, g, label| {
        let hint = i18n::t("graphics.shader_workers_hint");
        layout::field(ui, label, Some(&hint), 270.0, |ui, w| {
            let text = |n: u32| if n == 0 { i18n::t("graphics.shader_workers_auto") } else { n.to_string() };
            let current = text(g.shader_workers);
            layout::choice(ui, "shader_workers", w, &mut g.shader_workers, current, (0..=MAX_WORKERS).map(|n| (n, text(n), true)))
        })
    });
    changed |= row(ui, g, Opt::ShaderQuality, |ui, g, label| {
        let hint = i18n::t("graphics.shader_quality_hint");
        layout::field(ui, label, Some(&hint), 270.0, |ui, w| {
            let current = g.shader_quality.label_pt();
            let all = [Rpcs3ShaderQuality::Auto, Rpcs3ShaderQuality::Low, Rpcs3ShaderQuality::High, Rpcs3ShaderQuality::Ultra];
            let options = all.map(|q| (q, offered(q.label_pt(), caps.quality(q), "aa.unsupported_gpu"), caps.quality(q)));
            layout::choice(ui, "rpcs3_shader_quality", w, &mut g.shader_quality, current, options)
        })
    });
    changed |= switch(ui, g, Opt::Wcb, "graphics.wcb_hint", |g| &mut g.write_color_buffers);
    changed |= switch(ui, g, Opt::Wdb, "graphics.wdb_hint", |g| &mut g.write_depth_buffer);
    changed |= switch(ui, g, Opt::Rcb, "graphics.rcb_hint", |g| &mut g.read_color_buffers);
    changed |= switch(ui, g, Opt::Rdb, "graphics.rdb_hint", |g| &mut g.read_depth_buffer);
    changed |= switch(ui, g, Opt::Strict, "graphics.strict_hint", |g| &mut g.strict_rendering_mode);
    changed |= switch(ui, g, Opt::RsxMt, "graphics.rsx_mt_hint", |g| &mut g.multithreaded_rsx);
    changed |= switch(ui, g, Opt::ZCull, "", |g| &mut g.disable_zcull_occlusion);
    changed
}

/// Android and the Switch have a single renderer, so it is stated instead of offered.
#[cfg(any(target_os = "android", switch))]
fn backend_rows(g: &mut GraphicsConfig, ui: &mut Ui) -> bool {
    layout::info_row(ui, &Opt::Renderer.label(), &g.backend.label());
    note(ui, i18n::t(if IS_SWITCH { "graphics.backend_switch" } else { "graphics.backend_android" }));
    ui.add_space(4.0);
    false
}

#[cfg(not(any(target_os = "android", switch)))]
fn backend_rows(g: &mut GraphicsConfig, ui: &mut Ui) -> bool {
    let hint = i18n::t("graphics.backend_help");
    let changed = layout::field(ui, &Opt::Renderer.label(), Some(&hint), 240.0, |ui, w| {
        let current = g.backend.label();
        let all = [
            (GraphicsBackendChoice::Vulkan, i18n::t("backend.vulkan_default"), true),
            (GraphicsBackendChoice::OpenGL, i18n::t("backend.opengl"), true),
        ];
        layout::choice(ui, "gfx_backend", w, &mut g.backend, current, all)
    });
    if uses_opengl(g) {
        note(ui, i18n::t("graphics.opengl_note"));
    }
    changed
}

fn clear_pipeline_cache(app: &mut LauncherApp) {
    let cache_file = app.paths.pipeline_cache_file();
    let prepared = app.paths.prepared_shaders_dir();
    let had_prepared = !HANDHELD && prepared.is_dir() && fs::remove_dir_all(&prepared).is_ok();
    if had_prepared && !cache_file.is_file() {
        app.show_toast(&i18n::t("graphics.cache_cleared"), false);
        return;
    }
    if !cache_file.is_file() {
        app.show_toast(&i18n::t("graphics.cache_missing"), false);
        return;
    }
    match fs::remove_file(&cache_file) {
        Ok(_) => app.show_toast(&i18n::t("graphics.cache_cleared"), false),
        Err(e) => app.show_toast(
            &i18n::tf("graphics.cache_clear_err", &[("err", &e.to_string())]),
            true,
        ),
    }
}

/// What this device offers and what the renderer really used in the last session.
fn effective_card(caps: &Capabilities, facts: &[String], ui: &mut Ui) {
    group(ui, "graphics.effective", |ui| {
        if let Some(gpu) = caps.gpu() {
            note(ui, gpu.capabilities_summary());
        }
        if caps.present_known() {
            let modes = [PresentModeSetting::Mailbox, PresentModeSetting::Fifo, PresentModeSetting::Immediate];
            let list: Vec<_> = modes.into_iter().filter(|m| caps.present(*m)).map(|m| m.label_pt()).collect();
            layout::text_row(ui, &Opt::PresentMode.label(), &list.join(", "), 12.0);
        }
        if facts.is_empty() {
            note(ui, i18n::t("diag.vk_not_run"));
        }
        for used in caps.session().used.iter().filter(|u| u.requested != u.applied || !u.reason.is_empty()) {
            let text = i18n::tf(
                "graphics.used_other",
                &[
                    ("name", &used.option.label()),
                    ("asked", &used.text(used.requested)),
                    ("used", &used.text(used.applied)),
                    ("reason", &used.why()),
                ],
            );
            ui.label(RichText::new(text).size(12.0).color(theme::WARN_AMBER));
        }
        egui::CollapsingHeader::new(i18n::t("graphics.renderer_log")).id_salt("gfx_facts").show(ui, |ui| {
            for line in facts {
                let problem = crate::runtime::is_renderer_problem(line);
                let color = if problem { theme::WARN_AMBER } else { theme::TEXT_SECONDARY };
                ui.label(RichText::new(line).monospace().size(11.0).color(color));
            }
        });
    });
}
