pub mod about;
pub mod achievements;
pub mod audio_input;
#[cfg(not(switch))]
pub mod auto_graphics;
pub mod button_look;
pub mod diagnostics_view;
#[cfg(switch)]
pub mod file_browser;
#[cfg(not(any(switch, target_os = "android")))]
pub mod gameplay;
pub mod games;
pub mod graphics;
pub mod home;
mod icon_data;
pub mod icons;
pub mod import_wizard;
pub mod layout;
pub mod online;
#[cfg(switch)]
pub mod pad_nav;
pub mod perf_overlay;
pub mod settings;
pub mod shell;
#[cfg(not(switch))]
mod stage_video;
#[cfg(switch)]
pub mod stage_video;
pub mod suggestions;
#[cfg(switch)]
pub mod switch_defaults;
pub mod theme;
#[cfg(switch)]
pub mod touch_switch;
#[cfg(switch)]
pub mod controls_switch;
mod next_row;
pub mod updates;
pub mod welcome;
