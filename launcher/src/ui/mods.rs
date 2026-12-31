//! The mods page: installing, on or off, the order, and what of each one is in use.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::i18n::{t, tf};
use crate::mods::{self, Item};
use crate::platform::{self, PickKind};
use eframe::egui::{Id, RichText, Ui, Vec2};
use sonic4_l10n::mods::{Report, Why};
use std::time::{Duration, Instant};

/// What the page shows, read again now and then: the folders can also be changed from
/// outside.
#[derive(Default)]
pub struct Page {
    items: Vec<Item>,
    report: Report,
    read: Option<Instant>,
}

enum Act {
    Save,
    Move(usize, usize),
    Remove(String),
}

pub fn render(app: &mut LauncherApp, ui: &mut Ui) {
    theme::section_heading(ui, &t("mods.title"), &t("gameplay.next_launch"));
    let root = app.paths.data_root.clone();
    match mods::finished() {
        Some(Ok(done)) => {
            app.mods_page.read = None;
            app.show_toast(&done, false);
        }
        Some(Err(e)) => app.show_toast(&e, true),
        None => {}
    }
    if app.mods_page.read.is_none_or(|t| t.elapsed() > Duration::from_secs(2)) {
        let cache = app.paths.game_cache_dir(&app.config.selected_title_id).join("l10n");
        app.mods_page = Page { items: mods::list(&root), report: mods::report(&cache), read: Some(Instant::now()) };
    }
    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.label(RichText::new(t("mods.what")).size(14.0).color(theme::TEXT_SECONDARY));
        ui.add_space(8.0);
        if mods::installing() {
            ui.horizontal(|ui| {
                ui.spinner();
                ui.label(t("mods.installing"));
            });
            ui.ctx().request_repaint_after(Duration::from_millis(200));
        } else if ui.add(theme::primary_button(&t("mods.choose"), layout::action_size(ui, Vec2::new(0.0, 40.0)))).clicked() {
            platform::pick(PickKind::Mod);
        }
    });
    ui.add_space(8.0);
    let Page { items, report, .. } = &mut app.mods_page;
    if items.is_empty() {
        ui.label(RichText::new(t("mods.none")).color(theme::TEXT_SECONDARY));
        return;
    }
    let on = items.iter().filter(|i| i.on).count();
    if on > 1 {
        ui.label(RichText::new(t("mods.order")).size(13.0).color(theme::TEXT_SECONDARY));
        ui.add_space(6.0);
    }
    let mut act = None;
    for (i, item) in items.iter_mut().enumerate() {
        theme::card(ui, |ui| {
            ui.set_width(ui.available_width());
            act = one(ui, i, on, item, report).or(act.take());
        });
        ui.add_space(8.0);
    }
    let done = match act {
        None => return,
        Some(Act::Save) => {
            // Those that are on stay together at the top.
            items.sort_by_key(|i| !i.on);
            mods::save(&root, items)
        }
        Some(Act::Move(from, to)) => {
            items.swap(from, to);
            mods::save(&root, items)
        }
        Some(Act::Remove(folder)) => mods::remove(&root, &folder),
    };
    app.mods_page.read = None;
    if let Err(e) = done {
        app.show_toast(&e, true);
    }
}

fn one(ui: &mut Ui, i: usize, on: usize, item: &mut Item, report: &Report) -> Option<Act> {
    let mut act = None;
    let small = |s: String| RichText::new(s).size(13.0).color(theme::TEXT_SECONDARY);
    let info = item.info.clone();
    if layout::toggle(ui, &mut item.on, &info.name, None) {
        act = Some(Act::Save);
    }
    let author = if info.author.is_empty() { String::new() } else { tf("mods.by", &[("author", &info.author)]) };
    let line = [author, info.version].into_iter().filter(|s| !s.is_empty()).collect::<Vec<_>>().join(" · ");
    for text in [line, info.description] {
        if !text.is_empty() {
            ui.label(small(text));
        }
    }
    if item.on {
        if let Some(n) = report.used.get(&info.folder) {
            ui.label(small(tf("mods.used", &[("n", &n.to_string())])));
        }
        if let Some(n) = report.reduced.get(&info.folder) {
            ui.label(small(tf("mods.reduced", &[("n", &n.to_string())])));
        }
        let left = report.skipped.get(&info.folder).map_or(&[][..], |l| l);
        for (why, key) in [(Why::PcOnly, "mods.pc_only"), (Why::Unknown, "mods.unknown"), (Why::Format, "mods.format")] {
            let n = left.iter().filter(|(_, w)| *w == why).count();
            if n > 0 {
                ui.label(RichText::new(tf(key, &[("n", &n.to_string())])).size(13.0).color(theme::RING_GOLD));
            }
        }
    }
    ui.add_space(6.0);
    ui.horizontal_wrapped(|ui| {
        if item.on && on > 1 {
            if ui.add_enabled_ui(i > 0, |ui| layout::button(ui, t("mods.up"))).inner.clicked() {
                act = Some(Act::Move(i, i - 1));
            }
            if ui.add_enabled_ui(i + 1 < on, |ui| layout::button(ui, t("mods.down"))).inner.clicked() {
                act = Some(Act::Move(i, i + 1));
            }
        }
        // The second press removes it.
        let asked = Id::NULL.with(("remove_mod", &info.folder));
        if ui.data(|d| d.get_temp::<bool>(asked)).is_some() {
            if ui.add(theme::danger_button(&t("mods.remove"), Vec2::new(0.0, 32.0))).clicked() {
                ui.data_mut(|d| d.remove::<bool>(asked));
                act = Some(Act::Remove(info.folder.clone()));
            }
            if layout::button(ui, t("common.cancel")).clicked() {
                ui.data_mut(|d| d.remove::<bool>(asked));
            }
        } else if layout::button(ui, t("mods.remove")).clicked() {
            ui.data_mut(|d| d.insert_temp(asked, true));
        }
    });
    act
}
