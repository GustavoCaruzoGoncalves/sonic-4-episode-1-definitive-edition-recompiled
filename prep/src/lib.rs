//! Game import and preparation shared by the Windows launcher and the Android app.
//!
//! No PlayStation 3 key material is compiled into this crate. Every key is read
//! at run time from a keys file supplied by the user (see `docs/KEYS.md`).

pub mod catalog;
pub mod error;
pub mod keys;
pub mod pkg;
pub mod prepare;
pub mod rap;
pub mod selfdec;
pub mod sfo;
pub mod util;
pub mod zipimp;

pub use error::{PrepError, PrepResult};

pub const VERSION: &str = env!("CARGO_PKG_VERSION");
