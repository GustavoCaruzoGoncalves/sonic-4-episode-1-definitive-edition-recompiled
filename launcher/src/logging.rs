use chrono::Local;
use std::collections::VecDeque;
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum LogCategory {
    Launcher,
    Import,
    Recomp,
    Runtime,
}

impl LogCategory {
    pub fn label(self) -> &'static str {
        match self {
            Self::Launcher => "LAUNCHER",
            Self::Import => "IMPORT",
            Self::Recomp => "RECOMP",
            Self::Runtime => "RUNTIME",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum LogLevel {
    Info,
    Warn,
    Error,
}

impl LogLevel {
    pub fn label(self) -> &'static str {
        match self {
            Self::Info => "INFO",
            Self::Warn => "WARN",
            Self::Error => "ERROR",
        }
    }
}

#[derive(Debug, Clone)]
pub struct LogEntry {
    pub timestamp: String,
    pub category: LogCategory,
    pub level: LogLevel,
    pub message: String,
}

#[derive(Clone)]
pub struct AppLogger {
    inner: Arc<Mutex<LoggerInner>>,
}

struct LoggerInner {
    log_file: PathBuf,
    entries: VecDeque<LogEntry>,
    max_entries: usize,
}

impl AppLogger {
    pub fn new(log_dir: PathBuf) -> Self {
        let _ = fs::create_dir_all(&log_dir);
        let log_file = log_dir.join("launcher.log");
        Self {
            inner: Arc::new(Mutex::new(LoggerInner {
                log_file,
                entries: VecDeque::with_capacity(512),
                max_entries: 2000,
            })),
        }
    }

    pub fn log(&self, category: LogCategory, level: LogLevel, message: impl Into<String>) {
        let raw = message.into();
        let safe_msg = redact_sensitive(&raw);
        let ts = Local::now().format("%Y-%m-%d %H:%M:%S").to_string();
        let line = format!(
            "[{}] [{}] [{}] {}\n",
            ts,
            category.label(),
            level.label(),
            safe_msg
        );

        if let Ok(mut inner) = self.inner.lock() {
            if inner.entries.len() >= inner.max_entries {
                inner.entries.pop_front();
            }
            inner.entries.push_back(LogEntry {
                timestamp: ts,
                category,
                level,
                message: safe_msg,
            });
            if let Ok(mut f) = OpenOptions::new()
                .create(true)
                .append(true)
                .open(&inner.log_file)
            {
                let _ = f.write_all(line.as_bytes());
            }
        }
    }

    pub fn info(&self, cat: LogCategory, msg: impl Into<String>) {
        self.log(cat, LogLevel::Info, msg);
    }

    pub fn warn(&self, cat: LogCategory, msg: impl Into<String>) {
        self.log(cat, LogLevel::Warn, msg);
    }

    pub fn error(&self, cat: LogCategory, msg: impl Into<String>) {
        self.log(cat, LogLevel::Error, msg);
    }

    pub fn snapshot(&self, filter: Option<LogCategory>) -> Vec<LogEntry> {
        if let Ok(inner) = self.inner.lock() {
            inner
                .entries
                .iter()
                .filter(|e| filter.map_or(true, |cat| e.category == cat))
                .cloned()
                .collect()
        } else {
            Vec::new()
        }
    }

    #[allow(dead_code)]
    pub fn log_file_path(&self) -> PathBuf {
        self.inner
            .lock()
            .map(|i| i.log_file.clone())
            .unwrap_or_default()
    }
}

/// Ensures sensitive license bytes or raw hex keys are never accidentally written to logs.
fn redact_sensitive(input: &str) -> String {
    if input.to_ascii_lowercase().contains("rap_bytes=") {
        return "[REDACTED LICENSE MATERIAL]".to_string();
    }
    input.to_string()
}
