use super::widgets::*;
use crate::app::LauncherApp;
use crate::i18n::{t, tf};
use crate::online::{technical, Online};
use crate::ui::{layout, theme};
use eframe::egui::{RichText, Ui};
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::contracts::REPORT_RETENTION_DAYS;
use sonic4_online_client::report::{self, Accepted, Draft};

#[derive(Default)]
pub struct State {
    title: String,
    description: String,
    category: Option<ReportCategory>,
    severity: Option<Severity>,
    accepted: bool,
    created: Option<ReportCreated>,
    list: Slot<Page<ReportSummary>>,
    page: u64,
    id: String,
    code: String,
}

/// Paths and values the launcher already has. Nothing is read or measured here.
pub fn input(app: &LauncherApp) -> technical::Input {
    let record = app.selected_game_record();
    technical::Input {
        hardware: app.hardware.clone(),
        game_version: record.map(|r| r.app_version.clone()).filter(|v| !v.is_empty()).unwrap_or_else(|| "not installed".into()),
        runtime_build: record.map(|r| r.runtime_exe_sha256.clone()).unwrap_or_default(),
        session: app.runtime.current_session(),
        backend: format!("{:?}", app.config.global_graphics.backend),
        launcher_log: app.paths.launcher_logs_dir().join("launcher.log"),
        import_log: app.paths.game_logs_dir(&app.config.selected_title_id).join("import.log"),
    }
}

pub fn render(ui: &mut Ui, o: &mut Online, technical: technical::Input) {
    if let Some(done) = o.screens.reports.created.clone() {
        created(ui, o, &done);
        return;
    }
    card(ui, |ui| {
        heading(ui, &t("online.new_report"));
        let s = &mut o.screens.reports;
        text(ui, "online_report_title", &t("online.report_title"), &mut s.title, false);
        let mut category = s.category.unwrap_or(ReportCategory::Crash);
        let name = |c: ReportCategory| t(&format!("online.category.{}", c.as_str()));
        layout::field(ui, &t("online.category"), None, 220.0, |ui, width| {
            pick(ui, "online_report_category", width, &mut category, ReportCategory::ALL, name)
        });
        s.category = Some(category);
        let mut severity = s.severity.unwrap_or(Severity::Medium);
        let name = |c: Severity| t(&format!("online.severity.{}", c.as_str()));
        layout::field(ui, &t("online.severity"), None, 220.0, |ui, width| {
            pick(ui, "online_report_severity", width, &mut severity, Severity::ALL, name)
        });
        s.severity = Some(severity);
        text_area(ui, "online_report_text", &mut s.description, &t("online.report_text"), 5000);
    });
    theme::accent_card(ui, theme::ELECTRIC_BLUE, |ui| {
        ui.set_width(ui.available_width());
        heading(ui, &t("online.notice.title"));
        let days = REPORT_RETENTION_DAYS.to_string();
        for key in ["online.notice.what", "online.notice.logs", "online.notice.never", "online.notice.why"] {
            ui.label(format!("• {}", t(key)));
        }
        ui.label(format!("• {}", tf("online.notice.kept", &[("days", &days)])));
        ui.label(format!("• {}", t(if o.signed_in() { "online.notice.linked" } else { "online.notice.anonymous" })));
        ui.label(RichText::new(t("online.notice.required")).family(theme::bold()));
        layout::toggle(ui, &mut o.screens.reports.accepted, &t("online.notice.accept"), None);
        let s = &o.screens.reports;
        let ready = s.accepted && !s.title.trim().is_empty() && !s.description.trim().is_empty();
        if main_button(ui, o, ready, &t("online.send_report")) {
            send(ui, o, technical);
        }
        feedback(ui, o, "report");
    });
    ui.add_space(8.0);
    if o.signed_in() {
        mine(ui, o);
    }
    ui.collapsing(t("online.delete_with_code"), |ui| {
        text(ui, "online_report_id", "ID", &mut o.screens.reports.id, false);
        text(ui, "online_report_code", &t("online.deletion_code"), &mut o.screens.reports.code, false);
        let id = o.screens.reports.id.trim().parse().ok();
        if main_button(ui, o, id.is_some() && !o.screens.reports.code.trim().is_empty(), &t("online.delete")) {
            let (Some(id), code) = (id, o.screens.reports.code.clone()) else { return };
            o.act(ui.ctx(), "report_code", move |c, cancel| c.delete_report_with_code(cancel, id, &code), |o, ()| {
                (o.screens.reports.id, o.screens.reports.code) = Default::default();
                o.say(t("online.report_deleted"), false);
            });
        }
        feedback(ui, o, "report_code");
    });
}

fn send(ui: &mut Ui, o: &mut Online, input: technical::Input) {
    let s = &o.screens.reports;
    let draft = Draft {
        title: s.title.clone(),
        description: s.description.clone(),
        category: s.category.unwrap_or(ReportCategory::Other),
        severity: s.severity.unwrap_or(Severity::Medium),
    };
    // Made by the confirmation button only; the data is collected after this point.
    let accepted = Accepted::by_the_player();
    o.act(
        ui.ctx(),
        "report",
        move |client, cancel| {
            let (technical, logs) = technical::collect(input);
            client.create_report(cancel, &report::build(client, draft, technical, logs, accepted)?)
        },
        |o, created| {
            o.screens.reports = State { created: Some(created), ..Default::default() };
        },
    );
}

fn created(ui: &mut Ui, o: &mut Online, done: &ReportCreated) {
    theme::accent_card(ui, theme::EMERALD_OK, |ui| {
        ui.set_width(ui.available_width());
        heading(ui, &t("online.report_sent"));
        layout::info_row(ui, "ID", &done.id.to_string());
        layout::info_row(ui, &t("online.deletion_code"), &done.deletion_code);
        muted(ui, &tf("online.report_sent_hint", &[("date", &date(done.expires_at))]));
        layout::actions(ui, |ui| {
            if layout::button(ui, t("online.copy")).clicked() {
                ui.ctx().copy_text(format!("{} {}", done.id, done.deletion_code));
            }
            if layout::button(ui, t("online.back")).clicked() {
                o.screens.reports.created = None;
            }
        });
    });
}

fn mine(ui: &mut Ui, o: &mut Online) {
    heading(ui, &t("online.my_reports"));
    let client = o.client.clone();
    let page = o.screens.reports.page.max(1);
    let Some(list) = o.screens.reports.list.show(ui, &client, move |c, cancel| c.reports(cancel, page)) else { return };
    if list.items.is_empty() {
        muted(ui, &t("online.empty"));
    }
    for r in &list.items {
        card(ui, |ui| {
            ui.horizontal_wrapped(|ui| {
                ui.label(RichText::new(&r.title).family(theme::bold()));
                theme::status_badge(ui, t(&format!("online.report_status.{}", r.status.as_str())), theme::ELECTRIC_BLUE);
            });
            muted(ui, &format!("{} · {}", t(&format!("online.category.{}", r.category.as_str())), date(r.created_at)));
            let id = r.id;
            if button(ui, o, &t("online.delete")) {
                o.act(ui.ctx(), "my_reports", move |c, cancel| c.delete_report(cancel, id), |o, ()| {
                    o.screens.reports.list.reload();
                    o.say(t("online.report_deleted"), false);
                });
            }
        });
    }
    feedback(ui, o, "my_reports");
    if pager(ui, &mut o.screens.reports.page, &list.page) {
        o.screens.reports.list.reload();
    }
}
