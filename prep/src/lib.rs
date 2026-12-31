//! Game import and preparation shared by the Windows launcher and the Android app.
//!
//! No PlayStation 3 key material is compiled into this crate. The importer
//! loads platform constants from RPCS3's public `key_vault` sources at run
//! time. The user supplies only the PKG and the RAP (see `docs/KEYS.md`).

pub mod catalog;
pub mod edat;
pub mod error;
pub mod keys;
pub mod keyvault;
pub mod pkg;
pub mod prepare;
pub mod prototype;
pub mod rap;
pub mod selfdec;
pub mod sfo;
pub mod util;
pub mod zipimp;

pub use error::{PrepError, PrepResult};

pub const VERSION: &str = env!("CARGO_PKG_VERSION");
