use std::fmt;

/// Stable error categories so each front-end can show its own localized text.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ErrorKind {
    Io,
    Cancelled,
    InvalidPkg,
    UnsupportedGame,
    InvalidRap,
    RapMismatch,
    MissingKeys,
    InvalidKeys,
    InvalidSelf,
    DecryptFailed,
    HashMismatch,
    InvalidZip,
    UnsafePath,
    MissingFiles,
}

impl ErrorKind {
    pub fn code(self) -> &'static str {
        match self {
            Self::Io => "io",
            Self::Cancelled => "cancelled",
            Self::InvalidPkg => "invalid_pkg",
            Self::UnsupportedGame => "unsupported_game",
            Self::InvalidRap => "invalid_rap",
            Self::RapMismatch => "rap_mismatch",
            Self::MissingKeys => "missing_keys",
            Self::InvalidKeys => "invalid_keys",
            Self::InvalidSelf => "invalid_self",
            Self::DecryptFailed => "decrypt_failed",
            Self::HashMismatch => "hash_mismatch",
            Self::InvalidZip => "invalid_zip",
            Self::UnsafePath => "unsafe_path",
            Self::MissingFiles => "missing_files",
        }
    }
}

#[derive(Debug, Clone)]
pub struct PrepError {
    pub kind: ErrorKind,
    pub message: String,
}

impl PrepError {
    pub fn new(kind: ErrorKind, message: impl Into<String>) -> Self {
        Self { kind, message: message.into() }
    }

    pub fn io(context: impl fmt::Display, err: std::io::Error) -> Self {
        Self::new(ErrorKind::Io, format!("{context}: {err}"))
    }
}

impl fmt::Display for PrepError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.message)
    }
}

impl std::error::Error for PrepError {}

impl From<PrepError> for String {
    fn from(e: PrepError) -> Self {
        e.message
    }
}

pub type PrepResult<T> = Result<T, PrepError>;
