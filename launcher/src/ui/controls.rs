//! Physical controllers of the game: `controls.conf`, in the words of the game's own code
//! (`launcher/native/controls.c`), with its texts. The Switch has settings for each kind of
//! controller; elsewhere they are all one kind.
use super::{layout, theme};
use crate::app::LauncherApp;
use crate::i18n;
use crate::platform::IS_SWITCH;
use eframe::egui::{self, RichText, Ui};
use std::ffi::{c_char, c_int, CStr, CString};
use std::path::{Path, PathBuf};

extern "C" {
    fn controls_parse(text: *const c_char);
    fn controls_print(kind: c_int) -> *const c_char;
    fn controls_language(language: *const c_char);
    fn controls_get(kind: c_int, field: c_int) -> c_int;
    fn controls_set(kind: c_int, field: c_int, value: c_int);
    fn controls_reset(kind: c_int);
    fn controls_buttons(kind: c_int, action: c_int, way: c_int) -> u32;
    fn controls_bind(kind: c_int, action: c_int, way: c_int, buttons: u32);
    fn controls_available(kind: c_int) -> u32;
    fn controls_conflict(kind: c_int, action: c_int, way: c_int) -> c_int;
    fn controls_text(which: c_int, n: c_int) -> *const c_char;
}

#[derive(Clone, Copy)]
enum Field { Preset, Vertical, Stick, SensitivityL, SensitivityR, DeadL, DeadR, InvertX, InvertY, Vibration, Pair, OnLoss }

#[derive(Clone, Copy)]
enum Text { Title, Buttons, Preset, PresetName, Hold, HoldName, Stick, StickName, Sensitivity, Dead, SensitivityOne, DeadOne,
    InvertX, InvertY, Vibration, Pair, OnLoss, Reset, SameAs, Unbound, Kind, Action }

const KINDS: c_int = 6;
const ONLY_LEFT: c_int = 2;
const ONLY_RIGHT: c_int = 3;
const MENU: c_int = 16;
/// The kind of every controller where the system does not tell them apart.
const OTHER: c_int = 5;
const LETTERS: c_int = 1;
/// Bits of `pad_map.h`, in its order.
const BUTTONS: [&str; 26] = if IS_SWITCH { ON_SWITCH } else { ELSEWHERE };
const ON_SWITCH: [&str; 26] = ["A", "B", "X", "Y", "L3", "R3", "L", "R", "ZL", "ZR", "+", "−", "←", "↑", "→", "↓", "SL", "SR",
    "LS ←", "LS ↑", "LS →", "LS ↓", "RS ←", "RS ↑", "RS →", "RS ↓"];
/// The same places on an Xbox and on a PlayStation controller.
const ELSEWHERE: [&str; 26] = ["B / ○", "A / ×", "Y / △", "X / □", "L3", "R3", "LB / L1", "RB / R1", "LT / L2", "RT / R2", "Start", "Select",
    "←", "↑", "→", "↓", "SL", "SR", "LS ←", "LS ↑", "LS →", "LS ↓", "RS ←", "RS ↑", "RS →", "RS ↓"];

// SAFETY, for this file: everything is called from the thread that draws, the C side checks
// every index, and its texts are constants.
fn text(which: Text, n: c_int) -> String {
    unsafe { CStr::from_ptr(controls_text(which as c_int, n)) }.to_string_lossy().into_owned()
}
fn get(kind: c_int, field: Field) -> c_int {
    unsafe { controls_get(kind, field as c_int) }
}
fn set(kind: c_int, field: Field, value: c_int) {
    unsafe { controls_set(kind, field as c_int, value) }
}

/// Beside the icons' file, where the game looks for it.
pub fn path(icons: &Path) -> PathBuf {
    icons.with_file_name("controls.conf")
}
fn read(path: &Path) {
    let text = CString::new(std::fs::read(path).unwrap_or_default().into_iter().filter(|b| *b != 0).collect::<Vec<_>>()).unwrap_or_default();
    unsafe { controls_parse(text.as_ptr()) };
}
/// What the settings on the page look like in the file.
fn printed() -> String {
    unsafe { CStr::from_ptr(controls_print(if IS_SWITCH { -1 } else { OTHER })) }.to_string_lossy().into_owned()
}
fn write(path: &Path) -> std::io::Result<()> {
    let part = path.with_extension("part");
    std::fs::write(&part, printed())?;
    if IS_SWITCH {
        let _ = std::fs::remove_file(path);
    }
    std::fs::rename(part, path)
}

fn names(bits: u32) -> String {
    let held: Vec<_> = BUTTONS.iter().enumerate().filter(|(i, _)| bits >> i & 1 != 0).map(|(_, n)| *n).collect();
    if held.is_empty() { "–".into() } else { held.join(" + ") }
}

fn pick(ui: &mut Ui, kind: c_int, field: Field, label: Text, name: Text, count: c_int) -> bool {
    layout::field(ui, &text(label, 0), None, 220.0, |ui, w| {
        let mut now = get(kind, field);
        // The letters are where a Nintendo controller has them.
        let named = |n| if !IS_SWITCH && matches!(name, Text::PresetName) && n == LETTERS { format!("{} (Nintendo)", text(name, n)) } else { text(name, n) };
        let list: Vec<_> = (0..count).map(|n| (n, named(n), true)).collect();
        let shown = named(now);
        let changed = layout::choice(ui, &format!("pad_{}", field as c_int), w, &mut now, shown, list);
        if changed {
            set(kind, field, now);
        }
        changed
    })
}

fn slide(ui: &mut Ui, kind: c_int, field: Field, label: String, range: std::ops::RangeInclusive<i32>) -> bool {
    let mut now = get(kind, field);
    let changed = layout::field(ui, &label, None, 220.0, |ui, w| layout::slider(ui, w, &mut now, range, 0.0, 0, "%").changed());
    if changed {
        set(kind, field, now);
    }
    changed
}

fn toggle(ui: &mut Ui, kind: c_int, field: Field, label: Text) -> bool {
    let mut on = get(kind, field) != 0;
    let changed = layout::toggle(ui, &mut on, &text(label, 0), None);
    if changed {
        set(kind, field, on as c_int);
    }
    changed
}

/// One action with its two ways. Buttons held together are chosen inside the game; here they
/// are shown and can be replaced.
fn action(ui: &mut Ui, kind: c_int, action: c_int) -> bool {
    let has = unsafe { controls_available(kind) };
    let mut changed = false;
    layout::field(ui, &text(Text::Action, action), None, 220.0, |ui, w| {
        for way in 0..2 {
            let mut now = unsafe { controls_buttons(kind, action, way) };
            let mut list = vec![(0, text(Text::Unbound, 0), true)];
            if now.count_ones() > 1 {
                list.push((now, names(now), true));
            }
            list.extend((0..BUTTONS.len()).map(|b| 1u32 << b).filter(|b| has & b != 0).map(|b| (b, names(b), true)));
            let shown = names(now);
            if layout::choice(ui, &format!("pad_{action}_{way}"), (w - 8.0) / 2.0, &mut now, shown, list) {
                unsafe { controls_bind(kind, action, way, now) };
                changed = true;
            }
        }
    });
    for way in 0..2 {
        let other = unsafe { controls_conflict(kind, action, way) };
        if other >= 0 {
            let same = format!("{} {}", text(Text::SameAs, 0), text(Text::Action, other));
            ui.label(RichText::new(same).size(12.5).color(theme::TEXT_SECONDARY));
        }
    }
    changed
}

pub fn section(app: &mut LauncherApp, ui: &mut Ui) {
    let file = path(&app.paths.glyphs_file());
    let id = egui::Id::unique("controls_conf");
    let language = CString::new(i18n::current_language()).unwrap_or_default();
    // The kind of controller on the page; none yet: the file was not read.
    let mut kind: c_int = ui.data(|d| d.get_temp(id)).unwrap_or_else(|| {
        read(&file);
        if IS_SWITCH { 0 } else { OTHER }
    });
    unsafe { controls_language(language.as_ptr()) };
    let single = |kind| kind == ONLY_LEFT || kind == ONLY_RIGHT;
    let mut changed = false;
    theme::card(ui, |ui| {
        ui.label(RichText::new(text(Text::Title, 0)).size(16.0).family(theme::bold()));
        ui.add_space(6.0);
        if IS_SWITCH {
            changed |= toggle(ui, 0, Field::Pair, Text::Pair);
        }
        changed |= toggle(ui, 0, Field::OnLoss, Text::OnLoss);
        if IS_SWITCH {
            layout::field(ui, &i18n::t("controls.kind"), None, 220.0, |ui, w| {
                let list: Vec<_> = (0..KINDS).map(|n| (n, text(Text::Kind, n), true)).collect();
                let shown = text(Text::Kind, kind);
                layout::choice(ui, "pad_kind", w, &mut kind, shown, list);
            });
        }
        if single(kind) {
            changed |= pick(ui, kind, Field::Vertical, Text::Hold, Text::HoldName, 2);
        }
        changed |= pick(ui, kind, Field::Preset, Text::Preset, Text::PresetName, 3);
        if single(kind) {
            changed |= slide(ui, kind, Field::SensitivityL, text(Text::SensitivityOne, 0), 50..=200);
            changed |= slide(ui, kind, Field::DeadL, text(Text::DeadOne, 0), 0..=60);
        } else {
            changed |= pick(ui, kind, Field::Stick, Text::Stick, Text::StickName, 3);
            for (n, field) in [Field::SensitivityL, Field::SensitivityR].into_iter().enumerate() {
                changed |= slide(ui, kind, field, text(Text::Sensitivity, n as c_int), 50..=200);
            }
            for (n, field) in [Field::DeadL, Field::DeadR].into_iter().enumerate() {
                changed |= slide(ui, kind, field, text(Text::Dead, n as c_int), 0..=60);
            }
        }
        changed |= toggle(ui, kind, Field::InvertX, Text::InvertX);
        changed |= toggle(ui, kind, Field::InvertY, Text::InvertY);
        changed |= slide(ui, kind, Field::Vibration, text(Text::Vibration, 0), 0..=100);
        egui::CollapsingHeader::new(RichText::new(text(Text::Buttons, 0)).family(theme::bold())).id_salt("pad_buttons").show(ui, |ui| {
            for n in 0..MENU {
                changed |= action(ui, kind, n);
            }
        });
        ui.add_space(6.0);
        if layout::button(ui, text(Text::Reset, 0)).clicked() {
            unsafe { controls_reset(kind) };
            changed = true;
        }
        if IS_SWITCH {
            let shortcut = names(unsafe { controls_buttons(kind, MENU, 0) });
            ui.label(RichText::new(i18n::tf("controls.in_game", &[("buttons", &shortcut)])).size(12.5).color(theme::TEXT_SECONDARY));
        }
    });
    if changed {
        if let Err(e) = write(&file) {
            app.show_toast(&format!("controls.conf: {e}"), true);
        }
    }
    ui.data_mut(|d| d.insert_temp(id, kind));
}
