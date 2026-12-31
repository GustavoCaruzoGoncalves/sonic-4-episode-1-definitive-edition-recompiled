//! The mods page: installing, on or off, the order, and what of each one is in use.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::i18n::{t, tf};
use crate::mods::{self, Item};
use crate::platform::{self, PickKind, HANDHELD};
use crate::runtime::open_in_explorer;
use eframe::egui::{Id, RichText, Ui, Vec2};
use sonic4_l10n::mods::{Report, Why};
use sonic4_l10n::sdk::{self, Choice, Choices, Kind, Problem, Sdk};
use std::collections::BTreeMap;
use std::time::{Duration, Instant};

/// What the page shows, read again now and then: the folders can also be changed from
/// outside.
#[derive(Default)]
pub struct Page {
    items: Vec<Item>,
    report: Report,
    sdk: BTreeMap<String, Sdk>,
    choices: Choices,
    problems: BTreeMap<String, Vec<Problem>>,
    /// What the scripts said the last time, by the id of the mod.
    messages: Vec<(String, String)>,
    read: Option<Instant>,
}

enum Act {
    Save,
    Move(usize, usize),
    Remove(String),
    Choose(String, Choice, String),
    Open(String),
    Check(String),
    Pack(String),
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
        let (items, dir) = (mods::list(&root), mods::folder(&root));
        app.mods_page = Page {
            report: mods::report(&cache),
            sdk: items.iter().map(|i| (i.info.folder.clone(), Sdk::read(&dir.join(&i.info.folder)))).collect(),
            choices: sdk::choices(&dir),
            problems: sdk::problems(&mods::active(&root)),
            messages: sdk::messages(&cache),
            items,
            read: Some(Instant::now()),
        };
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
        ui.add_space(6.0);
        let making = Id::NULL.with("making_mods");
        let mut on = ui.data(|d| d.get_temp::<bool>(making)).unwrap_or(false);
        if layout::toggle(ui, &mut on, &t("mods.making"), Some(&t("mods.making_help"))) {
            ui.data_mut(|d| d.insert_temp(making, on));
        }
        if on && layout::button(ui, t("mods.guide")).clicked() {
            let url = mods::guide();
            if !platform::open_url(&url) {
                app.show_toast(&url, false);
            }
        }
        if on && layout::button(ui, t("mods.create")).clicked() {
            match mods::create(&root) {
                Ok(dir) => {
                    app.show_toast(&tf("mods.created", &[("path", &dir.display().to_string())]), false);
                    open_in_explorer(&dir);
                }
                Err(e) => app.show_toast(&e, true),
            }
            app.mods_page.read = None;
        }
        // About 7,000 files: not something to do twice by accident, so only without a job.
        let cpk = app.selected_cpk().filter(|c| on && c.is_file() && !mods::installing());
        if let Some(cpk) = cpk {
            if layout::button(ui, t("mods.extract")).clicked() {
                let to = root.join("Game files");
                mods::start_task(move || {
                    let n = sdk::extract(&cpk, &to, "")?;
                    Ok(tf("mods.extracted", &[("n", &n.to_string()), ("path", &to.display().to_string())]))
                });
            }
        }
    });
    ui.add_space(8.0);
    let making = ui.data(|d| d.get_temp::<bool>(Id::NULL.with("making_mods"))).unwrap_or(false);
    let Page { items, report, sdk, choices, problems, messages, .. } = &mut app.mods_page;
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
            let folder = item.info.folder.clone();
            act = one(ui, i, on, item, report, making).or(act.take());
            let Some(sdk) = sdk.get(&folder).filter(|_| item.on) else { return };
            for p in problems.get(&folder).into_iter().flatten() {
                let text = match p {
                    Problem::Missing(m) => tf("mods.needs", &[("name", m)]),
                    Problem::Conflict(m) => tf("mods.conflict", &[("name", m)]),
                    Problem::Newer => t("mods.newer"),
                };
                ui.label(RichText::new(text).size(13.0).color(theme::RING_GOLD));
            }
            let said: Vec<_> = messages.iter().filter(|(m, l)| *m == sdk.id && (making || l.starts_with("error"))).collect();
            for (_, line) in said.iter().rev().take(if making { 12 } else { 1 }).rev() {
                ui.label(RichText::new(line).size(12.0).monospace().color(theme::TEXT_SECONDARY));
            }
            let mine = choices.get(&folder).cloned().unwrap_or_default();
            for o in &sdk.options {
                let now = mine.get(&o.key).map_or(o.default.clone(), |v| o.valid(v));
                if let Some(v) = option(ui, &folder, o, now) {
                    // At once: the page is read again only now and then.
                    choices.entry(folder.clone()).or_default().insert(o.key.clone(), v.clone());
                    act = Some(Act::Choose(folder.clone(), o.clone(), v));
                }
            }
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
        // The page keeps what it shows: a slider is still being moved.
        Some(Act::Choose(folder, o, v)) => {
            if let Err(e) = mods::choose(&root, &folder, &o, &v) {
                app.show_toast(&e, true);
            }
            return;
        }
        Some(Act::Pack(folder)) => {
            mods::start_task(move || {
                mods::pack(&root, &folder).map(|to| tf("mods.packed_to", &[("path", &to.display().to_string())]))
            });
            return;
        }
        Some(Act::Open(folder)) => {
            open_in_explorer(&mods::folder(&root).join(folder));
            return;
        }
        Some(Act::Check(folder)) => {
            let cpk = app.selected_cpk().filter(|c| c.is_file());
            mods::start_task(move || match sdk::check(&mods::folder(&root).join(folder), cpk.as_deref())? {
                l if l.is_empty() => Ok(t("mods.check_ok")),
                l => {
                    let more = if l.len() > 6 { format!("\n+{}", l.len() - 6) } else { String::new() };
                    Err(l[..l.len().min(6)].join("\n") + &more)
                }
            });
            return;
        }
    };
    app.mods_page.read = None;
    if let Err(e) = done {
        app.show_toast(&e, true);
    }
}

/// One option of a mod. The new value when it changed.
fn option(ui: &mut Ui, folder: &str, o: &Choice, now: String) -> Option<String> {
    let lang = crate::i18n::current_language();
    let (name, help) = (o.name.get(&lang), o.help.get(&lang));
    let hint = Some(help).filter(|h| !h.is_empty());
    let width = 240.0_f32.min(ui.available_width());
    match &o.kind {
        Kind::Toggle => {
            let mut on = now == "true";
            return layout::toggle(ui, &mut on, name, hint).then(|| on.to_string());
        }
        Kind::Choice(all) => {
            ui.label(RichText::new(name).size(14.0));
            let mut value = now;
            let shown = all.iter().find(|(v, _)| *v == value).map_or(value.clone(), |(_, t)| t.get(&lang).to_string());
            let list = all.iter().map(|(v, t)| (v.clone(), t.get(&lang).to_string(), true));
            let changed = layout::choice(ui, &format!("mod_{folder}_{}", o.key), width, &mut value, shown, list);
            if let Some(h) = hint {
                ui.label(RichText::new(h).size(12.0).color(theme::TEXT_SECONDARY));
            }
            changed.then_some(value)
        }
        Kind::Number { min, max, step } => {
            ui.label(RichText::new(name).size(14.0));
            let mut value: f64 = now.parse().unwrap_or(*min);
            let decimals = step.to_string().split_once('.').map_or(0, |(_, d)| d.len().min(3));
            let changed = ui.horizontal(|ui| layout::slider(ui, width, &mut value, *min..=*max, *step, decimals, "").changed()).inner;
            if let Some(h) = hint {
                ui.label(RichText::new(h).size(12.0).color(theme::TEXT_SECONDARY));
            }
            changed.then(|| value.to_string())
        }
    }
}

fn one(ui: &mut Ui, i: usize, on: usize, item: &mut Item, report: &Report, making: bool) -> Option<Act> {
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
        for (why, key) in [(Why::PcOnly, "mods.pc_only"), (Why::Unknown, "mods.unknown"), (Why::Format, "mods.format"), (Why::NotNeeded, "mods.not_needed")] {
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
        if making {
            if !HANDHELD && layout::button(ui, t("mods.open")).clicked() {
                act = Some(Act::Open(info.folder.clone()));
            }
            if layout::button(ui, t("mods.check")).clicked() {
                act = Some(Act::Check(info.folder.clone()));
            }
            if layout::button(ui, t("mods.pack")).clicked() {
                act = Some(Act::Pack(info.folder.clone()));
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
