//! Pieces shared by the sections: loading, errors, paging and text fields.

use super::error_text;
use crate::i18n::{self, t, tf};
use crate::online::Online;
use crate::ui::{icons, layout, shell, theme};
use chrono::{DateTime, Local, Utc};
use eframe::egui::{self, RichText, Ui};
use serde::{de::DeserializeOwned, Serialize};
use sonic4_online_client::cache::{self, Scope};
use sonic4_online_client::contracts::api::PageInfo;
use sonic4_online_client::task::{Cancel, Task};
use sonic4_online_client::{Client, Connection, Error};
use std::sync::Arc;
use std::time::{Duration, Instant};

/// Data from the server: what was loaded last, and the call bringing a newer version.
pub struct Slot<T> {
    value: Option<Arc<T>>,
    task: Option<Task<T>>,
    error: Option<Error>,
    asked: bool,
    failed_at: Option<Instant>,
    /// Set while the value comes from the cache.
    saved_at: Option<DateTime<Utc>>,
}

impl<T> Default for Slot<T> {
    fn default() -> Self {
        Self { value: None, task: None, error: None, asked: false, failed_at: None, saved_at: None }
    }
}

impl<T: Send + 'static> Slot<T> {
    /// Load again when next shown, keeping the current value on screen meanwhile.
    pub fn reload(&mut self) {
        self.asked = false;
    }
    /// What is there, without asking for anything.
    pub fn value(&self) -> Option<Arc<T>> {
        self.value.clone()
    }
    pub fn set(&mut self, value: T) {
        *self = Self { value: Some(Arc::new(value)), asked: true, ..Default::default() };
    }

    /// Starts the call if needed and takes its answer, drawing nothing. After a lost
    /// connection it asks again by itself: soon once anything else gets through, or in a minute.
    fn poll(
        &mut self,
        ctx: &egui::Context,
        client: &Arc<Client>,
        load: impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static,
    ) {
        if let (Some(Error::Offline(_)), Some(at)) = (&self.error, self.failed_at) {
            let back = client.connection() == Connection::Online;
            let wait = Duration::from_secs(if back { 10 } else { 60 });
            if at.elapsed() >= wait {
                (self.error, self.failed_at, self.asked) = (None, None, false);
            } else {
                ctx.request_repaint_after(Duration::from_secs(5));
            }
        }
        if !self.asked {
            self.asked = true;
            let (client, ctx) = (client.clone(), ctx.clone());
            self.task = Some(Task::spawn(move || ctx.request_repaint(), move |c| load(&client, c)));
        }
        match self.task.as_ref().and_then(Task::poll) {
            Some(Ok(value)) => self.set(value),
            Some(Err(e)) => {
                self.task = None;
                self.error = Some(e);
                self.failed_at = Some(Instant::now());
            }
            None => {}
        }
    }

    /// Draws loading, error and offline states around `poll`.
    /// `client` is the only thing borrowed from the page, so callers can act on the result.
    pub fn show(
        &mut self,
        ui: &mut Ui,
        client: &Arc<Client>,
        load: impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static,
    ) -> Option<Arc<T>> {
        self.poll(ui.ctx(), client, load);
        if let Some(e) = self.error.clone().filter(|_| self.task.is_none()) {
            let mut again = false;
            theme::accent_card(ui, theme::WARN_AMBER, |ui| {
                ui.set_width(ui.available_width());
                ui.label(error_text(&e));
                if let Some(at) = self.saved_at {
                    muted(ui, &tf("online.cached", &[("date", &date(at))]));
                }
                again = layout::button(ui, t("online.retry")).clicked();
            });
            if again {
                self.error = None;
                self.asked = false;
                ui.ctx().request_repaint();
            }
        } else if self.task.is_some() && self.value.is_none() {
            ui.horizontal(|ui| {
                ui.spinner();
                muted(ui, &t("online.loading"));
            });
        }
        self.value.clone()
    }

    /// Like `show`, starting from the last answer saved on this device.
    pub fn show_cached(
        &mut self,
        ui: &mut Ui,
        client: &Arc<Client>,
        scope: Scope,
        name: &'static str,
        load: impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static,
    ) -> Option<Arc<T>>
    where
        T: Serialize + DeserializeOwned,
    {
        self.recall(client, scope, name);
        self.show(ui, client, storing(scope, name, load))
    }

    /// `show_cached` for places that only show an answer if there is one.
    pub fn quiet_cached(
        &mut self,
        ctx: &egui::Context,
        client: &Arc<Client>,
        scope: Scope,
        name: &'static str,
        load: impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static,
    ) -> Option<Arc<T>>
    where
        T: Serialize + DeserializeOwned,
    {
        self.recall(client, scope, name);
        self.poll(ctx, client, storing(scope, name, load));
        self.value.clone()
    }

    fn recall(&mut self, client: &Client, scope: Scope, name: &'static str)
    where
        T: DeserializeOwned,
    {
        if !self.asked && self.value.is_none() {
            if let Some(old) = cache::get::<T>(client, scope, name) {
                (self.value, self.saved_at) = (Some(Arc::new(old.value)), Some(old.saved_at));
            }
        }
    }
}

fn storing<T: Serialize>(
    scope: Scope,
    name: &'static str,
    load: impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static,
) -> impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static {
    move |client, cancel| {
        let value = load(client, cancel)?;
        cache::put(client, scope, name, &value);
        Ok(value)
    }
}

pub fn muted(ui: &mut Ui, text: &str) {
    ui.label(RichText::new(text).size(12.5).color(theme::TEXT_SECONDARY));
}

pub fn heading(ui: &mut Ui, text: &str) {
    ui.label(RichText::new(text).size(16.0).family(theme::bold()));
    ui.add_space(2.0);
}

pub fn card(ui: &mut Ui, add: impl FnOnce(&mut Ui)) {
    theme::card(ui, |ui| {
        ui.set_width(ui.available_width());
        add(ui)
    });
    ui.add_space(8.0);
}

pub fn date(at: DateTime<Utc>) -> String {
    i18n::format_datetime_local(&at.with_timezone(&Local).format("%Y-%m-%d %H:%M:%S").to_string())
}

/// Spinner or error of the actions started from this place.
pub fn feedback(ui: &mut Ui, o: &Online, place: &'static str) {
    if o.busy_at(place) {
        ui.spinner();
    }
    if let Some((_, e)) = o.failure.as_ref().filter(|(p, _)| *p == place) {
        ui.label(RichText::new(error_text(e)).color(theme::ERR_CRIMSON).size(13.0));
    }
}

/// A button that is off while an action runs.
pub fn button(ui: &mut Ui, o: &Online, text: &str) -> bool {
    layout::fit_button(ui, text);
    ui.add_enabled(!o.busy(), egui::Button::new(text)).clicked()
}
pub fn main_button(ui: &mut Ui, o: &Online, enabled: bool, text: &str) -> bool {
    let size = layout::action_size(ui, egui::vec2(190.0, 40.0));
    // In a row the text is centred, as in every other main button of the launcher.
    ui.horizontal(|ui| ui.add_enabled(enabled && !o.busy(), theme::primary_button(text, size)).clicked()).inner
}

/// Asks once more before something that cannot be undone. True on the second press.
pub fn confirmed(ui: &mut Ui, o: &mut Online, id: &'static str, label: &str, warning: &str) -> bool {
    let danger = |ui: &mut Ui, text: &str, on: bool| {
        ui.add_enabled(on, theme::danger_button(text, egui::vec2(120.0, 34.0))).clicked()
    };
    if o.screens.confirm != Some(id) {
        if danger(ui, label, !o.busy()) {
            o.screens.confirm = Some(id);
        }
        return false;
    }
    let mut yes = false;
    ui.vertical(|ui| {
        ui.label(RichText::new(warning).color(theme::WARN_AMBER));
        layout::actions(ui, |ui| {
            yes = danger(ui, &t("online.confirm"), !o.busy());
            if layout::button(ui, t("online.cancel")).clicked() || yes {
                o.screens.confirm = None;
            }
        });
    });
    yes
}

/// Previous and next. True when the page changed. Pages start at 1; 0 means the first one.
pub fn pager(ui: &mut Ui, page: &mut u64, info: &PageInfo) -> bool {
    let pages = info.total.div_ceil(info.per_page.max(1)).max(1);
    *page = (*page).max(1);
    if pages == 1 && *page == 1 {
        return false;
    }
    let before = *page;
    ui.horizontal(|ui| {
        let step = |ui: &mut Ui, on: bool, icon, key: &str| {
            ui.add_enabled_ui(on, |ui| shell::icon_button(ui, icon, &t(key), false).clicked()).inner
        };
        if step(ui, *page > 1, icons::CHEVRON_LEFT, "common.previous") {
            *page -= 1;
        }
        ui.label(format!("{page} / {pages}"));
        if step(ui, *page < pages, icons::CHEVRON_RIGHT, "common.next") {
            *page += 1;
        }
    });
    *page != before
}

pub fn text(ui: &mut Ui, id: &str, label: &str, value: &mut String, password: bool) {
    ui.scope(|ui| {
        ui.spacing_mut().item_spacing.y = 3.0;
        ui.label(RichText::new(label).size(12.5).color(theme::TEXT_SECONDARY));
        let width = (ui.available_width() - 2.0).min(420.0);
        let hint = if crate::platform::HANDHELD { label } else { "" };
        layout::text_input(ui, id, value, hint, width, password);
    });
}

/// Several lines. Android uses the system editor, as `layout::text_input` does.
pub fn text_area(ui: &mut Ui, id: &str, value: &mut String, hint: &str, limit: usize) {
    let width = ui.available_width().min(760.0);
    #[cfg(switch)]
    {
        layout::field_button(ui, id, value, hint, width, false, 2);
        if value.chars().count() > limit {
            *value = value.chars().take(limit).collect();
        }
    }
    #[cfg(not(switch))]
    {
        let response = ui.add(egui::TextEdit::multiline(value).hint_text(hint).desired_rows(3).desired_width(width).char_limit(limit));
        #[cfg(target_os = "android")]
        {
            if response.gained_focus() {
                crate::platform::edit_text(id, hint, value, false);
                response.surrender_focus();
            }
            if let Some(text) = crate::platform::android::take_edited_text(id) {
                *value = text.chars().take(limit).collect();
            }
        }
        #[cfg(not(target_os = "android"))]
        let _ = (response, id);
    }
    muted(ui, &format!("{} / {limit}", value.chars().count()));
}

/// The author's name, which opens the profile.
pub fn author(ui: &mut Ui, o: &mut Online, author: Option<&sonic4_online_client::contracts::api::Author>) {
    match author {
        Some(a) => {
            let name = RichText::new(&a.display_name).family(theme::bold()).color(theme::ELECTRIC_BLUE);
            if ui.add(egui::Button::new(name).frame(false)).on_hover_text(format!("@{}", a.username)).clicked() {
                o.screens.viewing = Some(a.username.clone());
                o.screens.profile = Slot::default();
                o.screens.profile_rankings = Slot::default();
            }
        }
        None => muted(ui, &t("online.deleted_user")),
    }
}

/// Drop-down over a fixed list. True when the choice changed.
pub fn pick<T: PartialEq + Copy>(ui: &mut Ui, id: &str, width: f32, current: &mut T, values: &[T], name: impl Fn(T) -> String) -> bool {
    let shown = name(*current);
    layout::choice(ui, id, width, current, shown, values.iter().map(|v| (*v, name(*v), true)))
}

/// A share of a whole. Unlike egui's own bar, zero is drawn as empty.
pub fn bar(ui: &mut Ui, share: f32, width: f32, color: egui::Color32) {
    let (rect, _) = ui.allocate_exact_size(egui::vec2(width, 10.0), egui::Sense::hover());
    ui.painter().rect_filled(rect, 5, ui.visuals().extreme_bg_color);
    if share > 0.0 {
        let filled = egui::vec2((width * share.min(1.0)).max(10.0), 10.0);
        ui.painter().rect_filled(egui::Rect::from_min_size(rect.min, filled), 5, color);
    }
}
