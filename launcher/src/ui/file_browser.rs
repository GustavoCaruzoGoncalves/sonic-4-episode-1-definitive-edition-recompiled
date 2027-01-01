//! Choosing a file on the SD card (Nintendo Switch, which has no file dialog for this).
//!
//! It shows folders and the one kind of file that is asked for; nothing else is listed.

use crate::i18n::{t, tf};
use crate::platform::{push_pick_event, switch, PickEvent, PickKind};
use crate::ui::{icons, layout, pad_nav, theme};
use eframe::egui::{self, Align, Layout, RichText, Vec2};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

struct Entry {
    name: String,
    is_dir: bool,
    size: u64,
}

struct Browser {
    kind: PickKind,
    dir: PathBuf,
    entries: Vec<Entry>,
    error: Option<String>,
}

static OPEN: Mutex<Option<Browser>> = Mutex::new(None);
/// Where the last file was chosen: the licence is usually beside the game.
static LAST: Mutex<Option<PathBuf>> = Mutex::new(None);

fn extensions(kind: PickKind) -> &'static [&'static str] {
    match kind {
        PickKind::GameZip | PickKind::DiagnosticsZip => &["zip"],
        PickKind::Mod => &["zip", "rar", "7z"],
        PickKind::GamePkg => &["pkg"],
        PickKind::PhoneApp | PickKind::ClassicApp => &["ipa", "obb", "apk", "xapk", "zip"],
        PickKind::Prototype => &["pkg", "zip"],
        PickKind::RapLicense | PickKind::ReplaceRap => &["rap"],
        PickKind::DataDir => &[],
    }
}

fn read(dir: &Path, wanted: &[&str]) -> std::io::Result<Vec<Entry>> {
    let mut out = Vec::new();
    for entry in std::fs::read_dir(dir)?.flatten() {
        let name = entry.file_name().to_string_lossy().into_owned();
        let is_dir = entry.file_type().is_ok_and(|t| t.is_dir());
        let fits = Path::new(&name).extension().is_some_and(|e| wanted.iter().any(|w| e.eq_ignore_ascii_case(w)));
        if name.starts_with('.') || !(is_dir || fits) {
            continue;
        }
        let size = if is_dir { 0 } else { entry.metadata().map(|m| m.len()).unwrap_or(0) };
        out.push(Entry { name, is_dir, size });
    }
    out.sort_by_key(|e| (!e.is_dir, e.name.to_lowercase()));
    Ok(out)
}

impl Browser {
    fn go(&mut self, dir: PathBuf) {
        match read(&dir, extensions(self.kind)) {
            Ok(entries) => (self.entries, self.error) = (entries, None),
            Err(e) => (self.entries, self.error) = (Vec::new(), Some(e.to_string())),
        }
        self.dir = dir;
    }
}

pub fn open(kind: PickKind) {
    let last = LAST.lock().ok().and_then(|l| l.clone()).filter(|d| d.is_dir());
    let mut browser = Browser { kind, dir: PathBuf::new(), entries: Vec::new(), error: None };
    browser.go(last.unwrap_or_else(|| PathBuf::from("/")));
    if let Ok(mut open) = OPEN.lock() {
        *open = Some(browser);
    }
}

/// B: one folder up, then out.
pub fn back() -> bool {
    let Ok(mut open) = OPEN.lock() else { return false };
    let Some(browser) = open.as_mut() else { return false };
    match browser.dir.parent().map(Path::to_path_buf) {
        Some(up) => browser.go(up),
        None => *open = None,
    }
    true
}

pub fn show(ctx: &egui::Context) {
    let Ok(mut open) = OPEN.lock() else { return };
    let Some(browser) = open.as_mut() else { return };
    let (mut enter, mut chosen, mut close) = (None, None, false);
    let screen = ctx.content_rect().size();
    pad_nav::window(ctx, "files", Vec2::new(620.0, screen.y), |ui| {
        ui.label(theme::title(tf("browser.title", &[("ext", &extensions(browser.kind).join(" / .").to_uppercase())])));
        let shown = format!("sdmc:{}", browser.dir.display());
        ui.add(egui::Label::new(RichText::new(shown).size(12.5).color(theme::TEXT_SECONDARY)).truncate());
        ui.add_space(4.0);
        let room = (ui.available_height() - 52.0).max(80.0);
        layout::scroll_area().id_salt(browser.dir.clone()).max_height(room).min_scrolled_height(room).auto_shrink([false, false]).show(ui, |ui| {
            ui.spacing_mut().item_spacing.y = 4.0;
            for entry in &browser.entries {
                let text = if entry.is_dir { entry.name.clone() } else { format!("{}   ·   {}", entry.name, size_text(entry.size)) };
                ui.horizontal(|ui| {
                    let (icon, color) = if entry.is_dir { (icons::PACKAGE, theme::TEXT_MUTED) } else { (icons::DOWNLOAD, theme::RING_GOLD) };
                    icons::show(ui, icon, 20.0, color);
                    let button = egui::Button::new(RichText::new(text).size(14.0)).truncate().min_size(Vec2::new(ui.available_width() - 8.0, 38.0));
                    if ui.add(button).clicked() {
                        let path = browser.dir.join(&entry.name);
                        if entry.is_dir {
                            enter = Some(path);
                        } else {
                            chosen = Some(path);
                        }
                    }
                });
            }
            if let Some(error) = &browser.error {
                ui.label(RichText::new(error).color(theme::ERR_CRIMSON));
            } else if browser.entries.is_empty() {
                ui.label(RichText::new(t("browser.empty")).color(theme::TEXT_SECONDARY));
            }
            pad_nav::follow(ui);
        });
        ui.add_space(6.0);
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            close = layout::button(ui, t("common.cancel")).clicked();
            if let Some(up) = browser.dir.parent() {
                if layout::button(ui, t("browser.up")).clicked() {
                    enter = Some(up.to_path_buf());
                }
            }
        });
    });
    if let Some(dir) = enter {
        browser.go(dir);
    }
    if let Some(path) = chosen {
        if let Ok(mut last) = LAST.lock() {
            *last = path.parent().map(Path::to_path_buf);
        }
        push_pick_event(PickEvent::Picked(browser.kind, path));
        close = true;
    }
    if close {
        *open = None;
        switch::take_back();
    }
}

fn size_text(bytes: u64) -> String {
    match bytes {
        0..1024 => format!("{bytes} B"),
        1024..1_048_576 => format!("{} KiB", bytes.div_ceil(1 << 10)),
        _ => format!("{} MiB", bytes.div_ceil(1 << 20)),
    }
}
