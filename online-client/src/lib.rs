//! Client of the online platform, shared by the launchers and, through `game-bridge`, by the game.
//!
//! Every call blocks its thread; [`task::Task`] runs it on another one and hands the result to
//! the interface when it is ready. Nothing here is needed to start the game or read local saves.

pub mod api;
pub mod cache;
pub mod files;
pub mod http;
pub mod presence;
pub mod profiles;
pub mod report;
pub mod results;
pub mod session;
pub mod slots;
pub mod sync;
pub mod task;
pub mod trophies;

pub use http::{Client, Connection, Error};
pub use sonic4_online_contracts as contracts;
pub use uuid;
