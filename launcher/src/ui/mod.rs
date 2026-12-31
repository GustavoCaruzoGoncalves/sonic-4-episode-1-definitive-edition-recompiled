pub mod about;
pub mod achievements;
pub mod audio_input;
#[cfg(not(switch))]
pub mod auto_graphics;
pub mod button_look;
pub mod diagnostics_view;
#[cfg(switch)]
pub mod file_browser;
pub mod gameplay;
pub mod games;
pub mod graphics;
pub mod home;
mod icon_data;
pub mod icons;
pub mod import_wizard;
pub mod layout;
pub mod mods;
pub mod online;
#[cfg(switch)]
pub mod pad_nav;
pub mod perf_overlay;
pub mod classic_sonic;
pub mod phone_textures;
pub mod settings;
pub mod shell;
#[cfg(not(switch))]
mod stage_video;
#[cfg(switch)]
pub mod stage_video;
pub mod suggestions;
#[cfg(switch)]
pub mod switch_defaults;
#[cfg(switch)]
pub mod switch_user;
pub mod theme;
#[cfg(switch)]
pub mod touch_switch;
pub mod controls;
mod next_row;
pub mod updates;
pub mod welcome;
