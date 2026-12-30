use super::widgets::*;
use super::Section;
use crate::i18n::{t, tf};
use crate::online::Online;
use crate::ui::{layout, theme};
use eframe::egui::{RichText, Ui};
use sonic4_online_client::cache::Scope;
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::profiles::{Profile, Profiles};
use sonic4_online_client::{Client, Error};

#[derive(Default, Clone, Copy, PartialEq, Eq)]
enum Entry {
    #[default]
    SignIn,
    SignUp,
    Recover,
}

#[derive(Default)]
pub struct Form {
    entry: Entry,
    login: String,
    username: String,
    email: String,
    password: String,
    new_password: String,
    repeat: String,
    code: String,
    code_sent: bool,
    server: Option<String>,
    profile: Option<ProfileSettings>,
    rename: Option<(String, String)>,
    refreshed: bool,
    /// Another account is being added while one is signed in.
    adding: bool,
    /// The profile whose buttons are open.
    open: Option<String>,
}

impl Form {
    fn start(&mut self, entry: Entry) {
        self.entry = entry;
        self.clear_secrets();
        self.code_sent = false;
    }
    pub fn start_sign_up(&mut self) {
        self.start(Entry::SignUp);
    }
    pub fn start_sign_in(&mut self) {
        self.start(Entry::SignIn);
    }
    /// The profile chosen belongs to an account that is signed out.
    pub fn ask_password_of(&mut self, username: String) {
        self.start(Entry::SignIn);
        self.login = username;
    }
    fn clear_secrets(&mut self) {
        for field in [&mut self.password, &mut self.new_password, &mut self.repeat, &mut self.code] {
            field.clear();
        }
    }
}

/// Codes are shown in capitals; accept what a phone keyboard makes of them.
fn parse_code(typed: &str) -> String {
    typed.chars().filter(|c| c.is_ascii_alphanumeric()).collect::<String>().to_ascii_uppercase()
}

/// Signs in to the profile of that account, which becomes the one who plays.
fn sign_in(
    (profiles, device): &(Profiles, Result<DeviceInfo, Error>),
    client: &Client,
    cancel: &sonic4_online_client::task::Cancel,
    login: &str,
    password: &str,
) -> Result<(), Error> {
    profiles.sign_in(client, cancel, login, password, device.clone()?).map(|_| ())
}

fn who_signs_in(o: &Online) -> (Profiles, Result<DeviceInfo, Error>) {
    (o.profiles.clone(), o.device())
}

pub fn render(ui: &mut Ui, o: &mut Online) {
    if let Some(session) = o.client.session() {
        signed_in(ui, o, session.user);
    }
}

/// Where the API is. Shown alone when this build has no address.
pub fn server_card(ui: &mut Ui, o: &mut Online) {
    card(ui, |ui| {
        muted(ui, &t(if o.client.server().is_none() { "online.error.not_configured" } else { "online.server_hint" }));
        let mut address = o.screens.account.server.take().unwrap_or_else(|| o.settings.server.clone());
        text(ui, "online_server", &t("online.server"), &mut address, false);
        let valid = address.trim().is_empty() || sonic4_online_client::http::normalize_server(&address).is_ok();
        if !valid {
            muted(ui, &t("online.server_invalid"));
        }
        if main_button(ui, o, valid && address.trim() != o.settings.server, &t("online.save")) {
            o.use_server(&address);
        } else {
            o.screens.account.server = Some(address);
        }
    });
}

/// Sign in, create an account or recover one.
pub fn entry_card(ui: &mut Ui, o: &mut Online) {
    card(ui, |ui| {
        let mut entry = o.screens.account.entry;
        let options = [(Entry::SignIn, t("online.sign_in")), (Entry::SignUp, t("online.sign_up"))];
        if entry == Entry::Recover {
            heading(ui, &t("online.recover"));
        } else if layout::segments(ui, &mut entry, &options) {
            o.screens.account.start(entry);
            o.failure = None;
        }
        ui.add_space(6.0);
        match entry {
            Entry::SignIn => sign_in_form(ui, o),
            Entry::SignUp => sign_up_form(ui, o),
            Entry::Recover => recover_form(ui, o),
        }
        feedback(ui, o, "entry");
        let other = match entry {
            Entry::SignIn => Some((Entry::Recover, "online.recover")),
            Entry::Recover => Some((Entry::SignIn, "online.back")),
            Entry::SignUp => None,
        };
        if let Some((entry, key)) = other {
            if theme::link(ui, &t(key)).clicked() {
                o.screens.account.start(entry);
                o.failure = None;
            }
        }
    });
    ui.collapsing(t("online.own_server"), |ui| server_card(ui, o));
}

fn auto_sync_toggle(ui: &mut Ui, o: &mut Online) {
    if layout::toggle(ui, &mut o.settings.auto_sync, &t("online.sync.auto"), Some(&t("online.sync.auto_hint"))) {
        o.save_settings();
    }
}

fn entered(o: &mut Online) {
    o.follow_profile();
    o.reset();
}

fn name_of(p: &Profile) -> String {
    if p.username.is_empty() { t("accounts.none") } else { p.username.clone() }
}

/// Everyone who plays on this device. Shown signed out too, if there is somebody to change to.
pub fn accounts_card(ui: &mut Ui, o: &mut Online) {
    if crate::platform::IS_SWITCH {
        muted(ui, &t("accounts.console"));
        ui.add_space(8.0);
        return;
    }
    card(ui, |ui| {
        heading(ui, &t("accounts.title"));
        muted(ui, &t("accounts.hint"));
        // The game reads and writes the files of whoever plays.
        let free = !o.is_playing() && !o.syncing() && !o.busy();
        for p in o.accounts.clone() {
            ui.separator();
            let current = p.id == o.profile.id;
            ui.horizontal_wrapped(|ui| {
                if theme::link(ui, &name_of(&p)).clicked() {
                    let open = o.screens.account.open.as_ref() == Some(&p.id);
                    o.screens.account.open = (!open).then(|| p.id.clone());
                    o.screens.confirm = None;
                }
                if current {
                    theme::status_badge(ui, t("online.current"), theme::EMERALD_OK);
                }
                if p.user_id.is_some() && !o.is_signed_in(&p.id) {
                    theme::status_badge(ui, t("online.signed_out_state"), theme::TEXT_MUTED);
                }
            });
            if o.screens.account.open.as_ref() != Some(&p.id) {
                continue;
            }
            ui.add_enabled_ui(free, |ui| {
                layout::actions(ui, |ui| {
                    if !current && button(ui, o, &t("accounts.use")) {
                        o.play_as(&p.id);
                    }
                    if confirmed(ui, o, "forget_account", &t("accounts.remove"), &t("accounts.remove_hint")) {
                        let client = o.client_of(&p.id);
                        let id = p.id.clone();
                        o.act(
                            ui.ctx(),
                            "accounts",
                            move |_, cancel| {
                                if client.session().is_some() {
                                    let _ = client.logout(cancel);
                                }
                                Ok(())
                            },
                            move |o, ()| {
                                o.forget_profile(&id);
                                o.reset();
                            },
                        );
                    }
                });
            });
        }
        if o.is_playing() {
            muted(ui, &t("online.sync.playing"));
        }
        if o.signed_in() && !o.screens.account.adding {
            ui.separator();
            ui.add_enabled_ui(free, |ui| {
                if button(ui, o, &t("accounts.add")) {
                    o.screens.account = Form { adding: true, refreshed: true, ..Default::default() };
                }
            });
        }
        feedback(ui, o, "accounts");
    });
}

fn sign_in_form(ui: &mut Ui, o: &mut Online) {
    let f = &mut o.screens.account;
    text(ui, "online_login", &t("online.login_name"), &mut f.login, false);
    text(ui, "online_password", &t("online.password"), &mut f.password, true);
    let ready = !f.login.trim().is_empty() && !f.password.is_empty();
    auto_sync_toggle(ui, o);
    let enter = ready && !o.busy() && ui.input(|i| i.key_pressed(eframe::egui::Key::Enter));
    if main_button(ui, o, ready, &t("online.sign_in")) || enter {
        let (login, password) = (o.screens.account.login.clone(), o.screens.account.password.clone());
        let who = who_signs_in(o);
        o.act(ui.ctx(), "entry", move |c, cancel| sign_in(&who, c, cancel, &login, &password), |o, _| entered(o));
    }
}

fn sign_up_form(ui: &mut Ui, o: &mut Online) {
    let f = &mut o.screens.account;
    text(ui, "online_username", &t("online.username"), &mut f.username, false);
    text(ui, "online_email", &t("online.email"), &mut f.email, false);
    text(ui, "online_password", &t("online.password"), &mut f.password, true);
    text(ui, "online_repeat", &t("online.repeat_password"), &mut f.repeat, true);
    muted(ui, &t("online.sign_up_hint"));
    let differs = !f.repeat.is_empty() && f.repeat != f.password;
    if differs {
        muted(ui, &t("online.passwords_differ"));
    }
    let ready = !f.username.trim().is_empty() && f.email.contains('@') && !f.password.is_empty() && f.repeat == f.password;
    auto_sync_toggle(ui, o);
    if main_button(ui, o, ready, &t("online.sign_up")) {
        let f = &o.screens.account;
        let request = RegisterRequest {
            username: f.username.trim().into(),
            email: f.email.trim().into(),
            password: f.password.clone(),
        };
        let who = who_signs_in(o);
        o.act(
            ui.ctx(),
            "entry",
            move |c, cancel| {
                c.register(cancel, &request)?;
                // The server never says that an address is taken; it writes to its owner instead.
                match sign_in(&who, c, cancel, &request.username, &request.password) {
                    Err(Error::Refused { code, .. }) if code == "invalid_credentials" => Ok(false),
                    other => other.map(|_| true),
                }
            },
            |o, signed_in| {
                if signed_in {
                    entered(o);
                } else {
                    o.say(t("online.check_mail"), false);
                }
            },
        );
    }
}

fn recover_form(ui: &mut Ui, o: &mut Online) {
    let f = &mut o.screens.account;
    text(ui, "online_email", &t("online.email"), &mut f.email, false);
    if !f.code_sent {
        let ready = f.email.contains('@');
        if main_button(ui, o, ready, &t("online.send_code")) {
            let email = o.screens.account.email.clone();
            o.act(ui.ctx(), "entry", move |c, cancel| c.forgot_password(cancel, &email), |o, _| {
                o.screens.account.code_sent = true;
                o.say(t("online.check_mail"), false);
            });
        }
        return;
    }
    text(ui, "online_code", &t("online.code"), &mut f.code, false);
    text(ui, "online_new_password", &t("online.new_password"), &mut f.new_password, true);
    let ready = !f.code.trim().is_empty() && !f.new_password.is_empty();
    if main_button(ui, o, ready, &t("online.change_password")) {
        let f = &o.screens.account;
        let request = ResetPasswordRequest {
            email: f.email.trim().into(),
            code: parse_code(&f.code),
            new_password: f.new_password.clone(),
        };
        o.act(ui.ctx(), "entry", move |c, cancel| c.reset_password(cancel, &request), |o, ()| {
            let email = o.screens.account.email.clone();
            o.screens.account = Form { login: email, ..Default::default() };
            o.say(t("online.password_changed"), false);
        });
    }
}

fn signed_in(ui: &mut Ui, o: &mut Online, me: Me) {
    if o.screens.account.adding {
        heading(ui, &t("accounts.add"));
        muted(ui, &t("accounts.hint"));
        entry_card(ui, o);
        if layout::button(ui, t("online.cancel")).clicked() {
            o.screens.account = Form { refreshed: true, ..Default::default() };
            o.failure = None;
        }
        return;
    }
    if !o.screens.account.refreshed && !o.busy() {
        o.screens.account.refreshed = true;
        o.act(ui.ctx(), "refresh", |c, cancel| c.me(cancel), |_, _| {});
    }
    feedback(ui, o, "refresh");
    if !me.email_verified {
        verify_card(ui, o, &me);
    }
    let (profile, adding) = (o.profile.id.clone(), o.screens.account.adding);
    accounts_card(ui, o);
    if (&profile, adding) != (&o.profile.id, o.screens.account.adding) {
        // `me` is no longer who plays; the rest is for the next frame.
        ui.ctx().request_repaint();
        return;
    }
    profile_card(ui, o, &me);
    devices_card(ui, o);
    security_card(ui, o, &me);
    card(ui, |ui| {
        layout::actions(ui, |ui| {
            if button(ui, o, &t("online.sign_out")) {
                o.act(ui.ctx(), "leave", |c, cancel| Ok(c.logout(cancel)), |o, _| o.reset());
            }
        });
        feedback(ui, o, "leave");
        ui.separator();
        heading(ui, &t("online.delete_account"));
        muted(ui, &t("online.delete_account_hint"));
        text(ui, "online_delete_password", &t("online.password"), &mut o.screens.account.password, true);
        if confirmed(ui, o, "delete_account", &t("online.delete_account"), &t("online.cannot_undo")) {
            let password = o.screens.account.password.clone();
            let (profiles, id) = (o.profiles.clone(), o.profile.id.clone());
            let work = move |c: &Client, cancel: &_| {
                c.delete_account(cancel, &password)?;
                profiles.account_deleted(&id)
            };
            o.act(ui.ctx(), "delete", work, |o, ()| {
                o.follow_profile();
                o.reset();
                o.say(t("online.account_deleted"), false);
            });
        }
        feedback(ui, o, "delete");
    });
    ui.collapsing(t("online.own_server"), |ui| server_card(ui, o));
}

fn verify_card(ui: &mut Ui, o: &mut Online, me: &Me) {
    theme::accent_card(ui, theme::RING_GOLD, |ui| {
        ui.set_width(ui.available_width());
        heading(ui, &t("online.verify"));
        ui.label(tf("online.verify_hint", &[("email", &me.email)]));
        text(ui, "online_verify_code", &t("online.code"), &mut o.screens.account.code, false);
        layout::actions(ui, |ui| {
            let ready = !o.screens.account.code.trim().is_empty();
            if main_button(ui, o, ready, &t("online.confirm")) {
                let code = parse_code(&o.screens.account.code);
                o.act(
                    ui.ctx(),
                    "verify",
                    move |c, cancel| {
                        c.verify_email(cancel, &code)?;
                        c.me(cancel)
                    },
                    |o, _| {
                        o.screens.account.code.clear();
                        o.say(t("online.verified"), false);
                    },
                );
            }
            if button(ui, o, &t("online.send_code")) {
                o.act(ui.ctx(), "verify", |c, cancel| c.resend_verification(cancel), |o, _| o.say(t("online.check_mail"), false));
            }
        });
        feedback(ui, o, "verify");
    });
    ui.add_space(8.0);
}

fn profile_card(ui: &mut Ui, o: &mut Online, me: &Me) {
    card(ui, |ui| {
        heading(ui, &t("online.profile"));
        let mut p = o.screens.account.profile.take().unwrap_or_else(|| me.profile.clone());
        text(ui, "online_display_name", &t("online.display_name"), &mut p.display_name, false);
        text_area(ui, "online_bio", &mut p.bio, &t("online.bio"), 500);
        let mut public = p.visibility == Visibility::Public;
        if layout::toggle(ui, &mut public, &t("online.profile_public"), Some(&t("online.profile_public_hint"))) {
            p.visibility = if public { Visibility::Public } else { Visibility::Private };
        }
        layout::toggle(ui, &mut p.show_achievements, &t("online.show_achievements"), None);
        layout::toggle(ui, &mut p.show_progress, &t("online.show_progress"), None);
        layout::actions(ui, |ui| {
            if main_button(ui, o, true, &t("online.save")) {
                let profile = p.clone();
                o.act(
                    ui.ctx(),
                    "profile",
                    move |c, cancel| {
                        c.save_profile(cancel, &profile)?;
                        c.me(cancel)
                    },
                    |o, _| {
                        o.screens.account.profile = None;
                        o.say(t("online.saved"), false);
                    },
                );
            }
            if layout::button(ui, t("online.view_profile")).clicked() {
                o.screens.viewing = Some(me.username.clone());
                o.screens.profile = Default::default();
            }
        });
        o.screens.account.profile = Some(p);
        feedback(ui, o, "profile");
    });
}

fn devices_card(ui: &mut Ui, o: &mut Online) {
    card(ui, |ui| {
        heading(ui, &t("online.devices"));
        let client = o.client.clone();
        let devices = o.screens.devices.show_cached(ui, &client, Scope::Private, "devices", |c, cancel| c.devices(cancel));
        fn changed(o: &mut Online) {
            o.screens.devices.reload();
            o.screens.account.rename = None;
        }
        for d in devices.iter().flat_map(|d| d.iter()) {
            ui.separator();
            ui.horizontal_wrapped(|ui| {
                ui.label(RichText::new(&d.name).family(theme::bold()));
                if d.current {
                    theme::status_badge(ui, t("online.this_device"), theme::EMERALD_OK);
                } else if !d.signed_in {
                    theme::status_badge(ui, t("online.signed_out_state"), theme::TEXT_MUTED);
                }
            });
            muted(ui, &format!("{} · {} · {}", d.platform.as_str(), d.launcher_version, tf("online.last_seen", &[("date", &date(d.last_seen_at))])));
            muted(ui, &tf("online.linked", &[("date", &date(d.linked_at))]));
            let id = d.id;
            let key = id.to_string();
            if o.screens.account.rename.as_ref().is_some_and(|(k, _)| *k == key) {
                let (_, mut name) = o.screens.account.rename.take().expect("checked");
                text(ui, "online_device_name", &t("online.device_name"), &mut name, false);
                let save = button(ui, o, &t("online.save"));
                o.screens.account.rename = Some((key, name.clone()));
                if save {
                    o.act(ui.ctx(), "devices", move |c, cancel| c.rename_device(cancel, id, &name), |o, ()| changed(o));
                }
                continue;
            }
            layout::actions(ui, |ui| {
                if button(ui, o, &t("online.rename")) {
                    o.screens.account.rename = Some((key, d.name.clone()));
                }
                if !d.current {
                    if d.signed_in && button(ui, o, &t("online.sign_out")) {
                        o.act(ui.ctx(), "devices", move |c, cancel| c.sign_out_device(cancel, id), |o, ()| changed(o));
                    }
                    if button(ui, o, &t("online.unlink")) {
                        o.act(ui.ctx(), "devices", move |c, cancel| c.revoke_device(cancel, id), |o, ()| changed(o));
                    }
                }
            });
        }
        if devices.is_some_and(|d| d.iter().any(|d| !d.current && d.signed_in)) {
            ui.separator();
            if button(ui, o, &t("online.sign_out_others")) {
                o.act(ui.ctx(), "devices", |c, cancel| c.sign_out_others(cancel), |o, ()| changed(o));
            }
        }
        feedback(ui, o, "devices");
    });
}

fn security_card(ui: &mut Ui, o: &mut Online, me: &Me) {
    card(ui, |ui| {
        heading(ui, &t("online.security"));
        let password_title = t("online.change_password");
        ui.collapsing(&password_title, |ui| {
            let f = &mut o.screens.account;
            text(ui, "online_password", &t("online.password"), &mut f.password, true);
            text(ui, "online_new_password", &t("online.new_password"), &mut f.new_password, true);
            let ready = !f.password.is_empty() && !f.new_password.is_empty();
            if main_button(ui, o, ready, &t("online.save")) {
                let (old, new) = (o.screens.account.password.clone(), o.screens.account.new_password.clone());
                o.act(ui.ctx(), "password", move |c, cancel| c.change_password(cancel, &old, &new), |o, ()| {
                    o.screens.account.clear_secrets();
                    o.screens.devices.reload();
                    o.say(t("online.password_changed"), false);
                });
            }
            feedback(ui, o, "password");
        });
        ui.collapsing(t("online.change_email"), |ui| {
            muted(ui, &me.email);
            let f = &mut o.screens.account;
            if !f.code_sent {
                text(ui, "online_new_email", &t("online.email"), &mut f.email, false);
                text(ui, "online_password_email", &t("online.password"), &mut f.password, true);
                let ready = f.email.contains('@') && !f.password.is_empty();
                if main_button(ui, o, ready, &t("online.send_code")) {
                    let (password, email) = (o.screens.account.password.clone(), o.screens.account.email.clone());
                    o.act(ui.ctx(), "email", move |c, cancel| c.change_email(cancel, &password, &email), |o, _| {
                        o.screens.account.clear_secrets();
                        o.screens.account.code_sent = true;
                        o.say(t("online.check_mail"), false);
                    });
                }
            } else {
                text(ui, "online_email_code", &t("online.code"), &mut f.code, false);
                let ready = !f.code.trim().is_empty();
                if main_button(ui, o, ready, &t("online.confirm")) {
                    let code = parse_code(&o.screens.account.code);
                    o.act(
                        ui.ctx(),
                        "email",
                        move |c, cancel| {
                            c.confirm_email_change(cancel, &code)?;
                            c.me(cancel)
                        },
                        |o, _| {
                            o.screens.account = Form { refreshed: true, ..Default::default() };
                            o.say(t("online.saved"), false);
                        },
                    );
                }
                if layout::button(ui, t("online.cancel")).clicked() {
                    o.screens.account.code_sent = false;
                }
            }
            feedback(ui, o, "email");
        });
        ui.collapsing(t("online.recent_access"), |ui| {
            let client = o.client.clone();
            let logins = o.screens.logins.show(ui, &client, |c, cancel| c.logins(cancel));
            for l in logins.iter().flat_map(|l| l.iter()) {
                let what = t(if l.success { "online.access_ok" } else { "online.access_failed" });
                let from = l.device_name.clone().unwrap_or_default();
                let color = if l.success { theme::TEXT_SECONDARY } else { theme::WARN_AMBER };
                ui.label(RichText::new(format!("{} · {what} · {from}", date(l.at))).size(12.5).color(color));
            }
        });
    });
    if o.screens.section != Section::Account {
        o.screens.account.clear_secrets();
    }
}
