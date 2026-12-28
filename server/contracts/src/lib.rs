//! Contracts shared by the API server and every launcher.
//!
//! Both sides compile these same types, so a change that breaks the wire format breaks the
//! build instead of a player's launcher. Nothing here does I/O.

pub mod achievements;
pub mod api;
pub mod rankings;
pub mod redact;
pub mod save;

/// Prefix of every endpoint.
pub const API_PREFIX: &str = "/api/v1";
/// The only game today. Others can be added as rows in `games` without API changes.
pub const GAME_SLUG: &str = "sonic4-ep1";
/// The official community invite. Launchers read it from here; do not repeat the URL.
pub const DISCORD_INVITE_URL: &str = "https://discord.gg/qnPu3VTdqx";
/// Version of the diagnostics notice. Bump it when the collected data or its use changes:
/// the server refuses reports that accepted an older text.
pub const DIAGNOSTICS_POLICY_VERSION: u32 = 1;
/// How long a report and its logs are kept.
pub const REPORT_RETENTION_DAYS: i64 = 180;
