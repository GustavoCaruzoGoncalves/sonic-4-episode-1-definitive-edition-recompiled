//! What is on the panel and what its buttons do. Nothing here waits: calls run as tasks.

use super::{Description, Event, Key, Reason};
use crate::bridge::Bridge;
use sonic4_online_client::contracts::api::*;
use sonic4_online_client::contracts::save::SaveSummary;
use sonic4_online_client::profiles::{Profile, MAIN};
use sonic4_online_client::slots::Slots;
use sonic4_online_client::sync::{Mode, Outcome};
use sonic4_online_client::task::{Cancel, Task};
use sonic4_online_client::{uuid::Uuid, Client, Error};
use std::cell::RefCell;
use std::sync::mpsc::Sender;
use std::sync::{Arc, Mutex};

const ZONES: [&str; 5] = ["Splash Hill", "Casino Street", "Lost Labyrinth", "Mad Gear", "E.G.G. Station"];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum F {
    Login,
    Username,
    Email,
    Password,
    Repeat,
    Code,
    NewPassword,
    Display,
    Bio,
    Friend,
}
const FIELDS: usize = 10;

impl F {
    pub fn secret(self) -> bool {
        matches!(self, F::Password | F::Repeat | F::NewPassword)
    }
    fn longest(self) -> usize {
        match self {
            F::Bio => 500,
            F::Email | F::Login => 254,
            F::Password | F::Repeat | F::NewPassword => 128,
            F::Code => 16,
            F::Display => 40,
            _ => 20,
        }
    }
}

#[derive(Clone, PartialEq, Debug)]
pub enum Page {
    Welcome,
    SignIn,
    SignUp,
    Recover,
    Verify,
    Account,
    Accounts,
    Saves,
    Leave(String),
    Security,
    Password,
    Email,
    Profile,
    Devices,
    Unlink(Uuid, String),
    Delete,
    Friends,
    Friend(String),
    AddFriend,
    Privacy,
    Blocked,
    Block(String),
    Conflict(i64, String, String),
}

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Switch {
    Public,
    Achievements,
    Progress,
    Status,
    Stage,
    Time,
    LastSeen,
    Requests,
}

#[derive(Clone, PartialEq, Debug)]
pub enum Act {
    Go(Page),
    Back,
    Close,
    Type(F),
    Flip(Switch),
    SignIn,
    SignUp,
    SendRecover,
    Reset,
    Verify,
    Resend,
    ChangePassword,
    ChangeEmail,
    ConfirmEmail,
    SaveProfile,
    Unlink(Uuid),
    SignOutOthers,
    SignOut,
    Use(String),
    Forget(String),
    Delete,
    Ask,
    Accept(String),
    Dismiss(String),
    RemoveFriend(String),
    Block(String, bool),
    Sync(Mode),
    /// Goes on with this game, or starts it.
    Play(u8),
}

#[derive(Clone, PartialEq, Debug)]
pub enum Row {
    Text(String),
    Head(String),
    Button(String, Act),
    Item { left: String, right: String, lit: bool, act: Act },
    Field(F, String),
    Toggle(String, bool, Act),
}

impl Row {
    pub fn act(&self) -> Option<&Act> {
        match self {
            Row::Text(_) | Row::Head(_) => None,
            Row::Button(_, a) | Row::Item { act: a, .. } | Row::Toggle(_, _, a) => Some(a),
            Row::Field(..) => None,
        }
    }
    pub fn can_stand(&self) -> bool {
        !matches!(self, Row::Text(_) | Row::Head(_))
    }
}

/// For the badge.
#[derive(Clone, PartialEq, Debug)]
pub struct Account {
    pub username: Option<String>,
}

pub struct Frame {
    pub page: Page,
    /// Which of the rows one can stand on.
    pub at: usize,
    pub scroll: f32,
}

pub struct Typing {
    pub field: F,
    before: String,
    pub board: Keyboard,
}

/// Letters to choose with the pad. Another keyboard may write at the same time.
#[derive(Default)]
pub struct Keyboard {
    pub x: usize,
    pub y: usize,
    /// 0 small, 1 capitals, 2 signs.
    pub layer: usize,
}
const LAYERS: [[&str; 4]; 3] = [
    ["1234567890", "qwertyuiop", "asdfghjkl@", "zxcvbnm.-_"],
    ["1234567890", "QWERTYUIOP", "ASDFGHJKL@", "ZXCVBNM.-_"],
    ["!\"#$%&'()*", "+,-./:;<=>", "?@[\\]^_`{|", "}~€£¿¡çñßº"],
];
pub const COLUMNS: usize = 10;
/// The last row: capitals, signs, space, delete, done, two columns each.
pub const TOOLS: usize = 5;

impl Keyboard {
    pub fn letter(&self, x: usize, y: usize) -> Option<char> {
        LAYERS[self.layer].get(y)?.chars().nth(x)
    }
}

type Done = Box<dyn FnOnce(&mut Panel) + Send>;

/// Lets a player leave while a save is being compared, but not while it is being written.
#[derive(Default)]
struct Gate {
    stopped: bool,
    asked: u32,
}

pub struct Panel {
    bridge: &'static Bridge,
    pub d: Description,
    post: Sender<Event>,
    pub open: bool,
    reason: Reason,
    pub stack: Vec<Frame>,
    fields: [String; FIELDS],
    pub typing: Option<Typing>,
    task: Option<Task<Done>>,
    gate: Option<Arc<Mutex<Gate>>>,
    /// The words, and whether they are bad news.
    pub note: Option<(String, bool)>,
    code_sent: bool,
    friends: Option<FriendList>,
    devices: Option<Vec<Device>>,
    profile: Option<ProfileSettings>,
    /// The rows as they were last made. Making them can mean reading every saved game.
    kept: RefCell<Option<Vec<Row>>>,
    keeping: bool,
    /// Games in progress in the account; None while unknown.
    online_saves: Option<Vec<SaveSlot>>,
}

/// Codes are shown in capitals; accept them as typed.
fn code(typed: &str) -> String {
    typed.chars().filter(|c| c.is_ascii_alphanumeric()).collect::<String>().to_ascii_uppercase()
}

impl Panel {
    pub fn new(bridge: &'static Bridge, d: Description, post: Sender<Event>) -> Self {
        Self {
            bridge,
            d,
            post,
            open: false,
            reason: Reason::Title,
            stack: Vec::new(),
            fields: Default::default(),
            typing: None,
            task: None,
            gate: None,
            note: None,
            code_sent: false,
            friends: None,
            devices: None,
            profile: None,
            kept: RefCell::new(None),
            keeping: true,
            online_saves: None,
        }
    }

    /// Runs what may change more than where one stands.
    pub fn with_new_rows(&mut self, work: impl FnOnce(&mut Self)) {
        self.keeping = false;
        work(self);
        self.keeping = true;
        self.kept.replace(None);
    }

    /// Nobody pressed anything for a while: what others changed. Not the saved games, a key would
    /// have to wait for the card.
    pub fn look_again(&mut self) {
        if self.page() != Page::Saves {
            self.kept.replace(None);
        }
    }

    /// Before it is asked for: the pictures of the first page.
    pub fn rehearse(&mut self, look: impl FnOnce(&mut Self)) {
        if self.open {
            return;
        }
        let page = if self.signed_in() { Page::Account } else { Page::Welcome };
        self.stack = vec![Frame { page, at: 0, scroll: 0.0 }];
        self.with_new_rows(look);
        self.stack.clear();
    }

    /// False in a build without a server: the panel then has the saved games alone.
    pub fn online(&self) -> bool {
        !self.bridge.server.is_empty()
    }
    pub fn me(&self) -> Option<Me> {
        self.bridge.client().session().filter(|_| self.online()).map(|s| s.user)
    }
    pub fn signed_in(&self) -> bool {
        self.me().is_some()
    }
    pub fn account(&self) -> Account {
        Account { username: self.me().map(|m| m.username) }
    }
    pub fn busy(&self) -> bool {
        self.task.is_some()
    }
    pub fn field(&self, f: F) -> &str {
        &self.fields[f as usize]
    }
    fn set(&mut self, f: F, value: impl Into<String>) {
        self.fields[f as usize] = value.into();
    }
    fn forget_secrets(&mut self) {
        for f in [F::Password, F::Repeat, F::NewPassword, F::Code] {
            self.set(f, "");
        }
    }
    fn t(&self, key: &str) -> String {
        self.d.t(key)
    }

    // ---- moving between pages ----

    pub fn show(&mut self, reason: Reason) {
        // Asked for again while it is open: the game missed that, nothing is lost.
        if self.open && self.reason == reason && !self.stack.is_empty() {
            return;
        }
        self.reason = reason;
        self.open = true;
        self.start_over();
        if reason == Reason::Changed {
            if self.signed_in() && self.d.auto_sync {
                self.synchronize(Mode::Automatic);
            } else {
                self.close();
            }
        }
    }

    fn start_over(&mut self) {
        (self.typing, self.note, self.friends, self.devices, self.profile) = (None, None, None, None, None);
        self.code_sent = false;
        self.fields = Default::default();
        self.stack.clear();
        self.go(if self.signed_in() { Page::Account } else { Page::Welcome });
    }

    pub fn page(&self) -> Page {
        self.stack.last().map_or(Page::Welcome, |f| f.page.clone())
    }

    fn go(&mut self, page: Page) {
        self.forget_secrets();
        self.code_sent = false;
        self.note = None;
        match page {
            Page::Friends if self.friends.is_none() => self.load_friends(),
            Page::Devices => self.load_devices(),
            Page::Profile => {
                self.profile = self.me().map(|m| m.profile);
                if let Some(p) = self.profile.clone() {
                    self.set(F::Display, p.display_name);
                    self.set(F::Bio, p.bio);
                }
            }
            Page::Saves => {
                self.online_saves = None;
                if self.signed_in() {
                    self.run(|c, cancel| c.save_slots(cancel), |p, s| p.online_saves = Some(s.map(|s| s.slots).unwrap_or_default()));
                }
            }
            Page::AddFriend => self.set(F::Friend, ""),
            _ => {}
        }
        self.stack.push(Frame { page, at: 0, scroll: 0.0 });
    }

    fn back(&mut self) {
        self.forget_secrets();
        self.note = None;
        self.stack.pop();
        if self.stack.is_empty() {
            self.close();
        }
    }

    fn back_to(&mut self, page: &Page) {
        while self.stack.len() > 1 && self.stack.last().is_some_and(|f| f.page != *page) {
            self.stack.pop();
        }
    }

    fn close(&mut self) {
        self.open = false;
        self.stack.clear();
        self.typing = None;
        self.note = None;
        self.fields = Default::default();
        self.friends = None;
    }

    // ---- calls ----

    fn run<T: Send + 'static>(
        &mut self,
        work: impl FnOnce(&Client, &Cancel) -> Result<T, Error> + Send + 'static,
        done: impl FnOnce(&mut Panel, T) + Send + 'static,
    ) {
        if self.busy() {
            return;
        }
        self.note = None;
        let (client, post) = (self.bridge.client(), self.post.clone());
        self.task = Some(Task::spawn(
            move || drop(post.send(Event::Wake)),
            move |cancel| {
                let value = work(&client, cancel)?;
                Ok(Box::new(move |p: &mut Panel| done(p, value)) as Done)
            },
        ));
    }

    pub fn poll(&mut self) {
        let Some(answer) = self.task.as_ref().and_then(|t| t.poll()) else { return };
        self.task = None;
        let stopped = self.gate.take().is_some_and(|g| crate::bridge::lock(&g).stopped);
        match answer {
            Ok(done) => done(self),
            Err(Error::Cancelled) => {}
            Err(e) => {
                if matches!(e, Error::SignedOut) {
                    self.bridge.account_changed();
                    self.start_over();
                }
                self.note = Some((self.words_for(&e), true));
                // Playing does not wait for a server.
                if self.reason == Reason::Changed {
                    self.close();
                }
            }
        }
        if stopped {
            self.close();
        }
    }

    fn words_for(&self, e: &Error) -> String {
        match e {
            Error::NotConfigured => self.t("online.error.not_configured"),
            Error::Offline(_) => self.t("online.error.offline"),
            Error::SignedOut => self.t("online.error.signed_out"),
            Error::RateLimited { seconds } => self.d.tf("online.error.rate_limited", &[("s", &seconds.to_string())]),
            Error::Conflict(_) => self.t("online.sync.conflict"),
            Error::Refused { code, message, fields, .. } => {
                let known = self.d.words.get(&format!("online.error.{code}")).cloned();
                let mut text = known.unwrap_or_else(|| message.clone());
                let problems: Vec<_> = fields.values().map(|p| p.to_string()).collect();
                if !problems.is_empty() {
                    text = format!("{text} {}", problems.join("; "));
                }
                text
            }
            Error::Local(why) => why.clone(),
            Error::Cancelled => String::new(),
        }
    }

    fn device(&self, client: &Client) -> Result<DeviceInfo, Error> {
        // One device for the account, whichever profile it is in.
        let _ = client;
        let base = Client::new(None, self.bridge.profiles.dir(MAIN), "");
        Ok(DeviceInfo {
            install_id: base.installation()?.device_id,
            name: self.d.device_name.clone(),
            platform: if cfg!(target_os = "android") {
                Platform::Android
            } else if cfg!(target_os = "windows") {
                Platform::Windows
            } else {
                Platform::Linux
            },
            launcher_version: self.d.launcher_version.clone(),
        })
    }

    /// Whoever is signed in stays so in their own profile.
    fn sign_in(&mut self, new: Option<RegisterRequest>) {
        let device = match self.device(&self.bridge.client()) {
            Ok(d) => d,
            Err(e) => return self.note = Some((e.to_string(), true)),
        };
        let (login, password) = match &new {
            Some(r) => (r.username.clone(), r.password.clone()),
            None => (self.field(F::Login).trim().to_string(), self.field(F::Password).to_string()),
        };
        let profiles = self.bridge.profiles.clone();
        self.run(
            move |client, cancel| {
                if let Some(request) = &new {
                    client.register(cancel, request)?;
                }
                match profiles.sign_in(client, cancel, &login, &password, device) {
                    // The server never says that an address is taken; it writes to its owner.
                    Err(Error::Refused { code, .. }) if new.is_some() && code == "invalid_credentials" => Ok(None),
                    other => other.map(|(_, me)| Some(me)),
                }
            },
            |p, me| match me {
                Some(me) => p.arrived(me),
                None => p.note = Some((p.t("online.check_mail"), false)),
            },
        );
    }

    fn arrived(&mut self, me: Me) {
        let other = self.bridge.follow();
        self.start_over();
        if !me.email_verified {
            self.go(Page::Verify);
        }
        self.settle(other);
    }

    /// After somebody signed in or another profile was chosen.
    fn settle(&mut self, other: bool) {
        match self.reason {
            Reason::Rankings if self.page() != Page::Verify || other => self.close(),
            // The save of this profile is not in the game's memory before START is pressed.
            Reason::Title if self.signed_in() && self.d.auto_sync => self.synchronize(Mode::Automatic),
            _ => {}
        }
    }

    fn synchronize(&mut self, mode: Mode) {
        // Only the title screen is a safe place: elsewhere the game holds the save in memory.
        if self.reason == Reason::Rankings {
            return;
        }
        let slots = self.slots();
        let gate = Arc::new(Mutex::new(Gate::default()));
        let theirs = gate.clone();
        self.run(
            move |client, cancel| {
                let leaving = || {
                    let mut g = crate::bridge::lock(&theirs);
                    g.asked += 1;
                    g.stopped
                };
                slots.synchronize(client, cancel, mode, &leaving)
            },
            move |p, (outcome, moved)| {
                if moved {
                    p.bridge.save_changed();
                }
                match outcome {
                Outcome::Conflict { local, online } => {
                    let page = Page::Conflict(online.revision, p.summary(&local), p.summary(&online.summary));
                    p.go(page);
                }
                Outcome::NothingToSync => {
                    if p.reason == Reason::Changed {
                        p.close();
                    }
                }
                other => {
                    let words = match &other {
                        Outcome::Downloaded(v) => p.d.tf("online.sync.downloaded", &[("device", v.device_name.as_deref().unwrap_or("?"))]),
                        _ if moved => p.t("saves.moved"),
                        _ => p.t("online.sync.done"),
                    };
                    if matches!(p.page(), Page::Conflict(..)) {
                        p.stack.pop();
                    }
                    p.note = Some((words, false));
                    if p.reason == Reason::Changed && !moved {
                        p.close();
                    }
                }
                }
            },
        );
        self.gate = Some(gate);
    }

    fn slots(&self) -> Slots {
        self.bridge.slots(&self.d.backups)
    }

    fn summary(&self, s: &SaveSummary) -> String {
        let acts = self.d.tf("online.acts", &[("n", &s.acts_recorded().to_string()), ("total", &s.acts.len().to_string())]);
        format!("{acts}   {}", self.stat("online.emeralds", s.emerald_count() as u64))
    }

    fn play(&mut self, slot: u8) {
        let slots = self.slots();
        if slot == slots.active() {
            return self.close();
        }
        if let Err(e) = slots.activate(slot) {
            self.note = Some((e.to_string(), true));
            return;
        }
        self.bridge.save_changed();
        self.start_over();
        if self.signed_in() && self.d.auto_sync {
            self.synchronize(Mode::Automatic);
        } else {
            self.close();
        }
    }

    fn stat(&self, key: &str, n: u64) -> String {
        self.d.tf(key, &[("n", &n.to_string())])
    }

    fn load_friends(&mut self) {
        let bridge = self.bridge;
        self.run(
            move |client, cancel| {
                let list = client.friends(cancel)?;
                bridge.keep_friends(client, &list);
                Ok(list)
            },
            |p, list| p.friends = Some(list),
        );
    }

    /// One change among friends, then the list as it is now.
    fn among_friends(&mut self, leave: bool, work: impl FnOnce(&Client, &Cancel) -> Result<Option<&'static str>, Error> + Send + 'static) {
        let bridge = self.bridge;
        self.run(
            move |client, cancel| {
                let said = work(client, cancel)?;
                let list = client.friends(cancel)?;
                bridge.keep_friends(client, &list);
                Ok((said, list))
            },
            move |p, (said, list)| {
                p.friends = Some(list);
                if leave {
                    p.back_to(&Page::Friends);
                }
                p.note = said.map(|key| (p.t(key), false));
                p.stand_somewhere();
                p.bridge.account_changed();
            },
        );
    }

    fn load_devices(&mut self) {
        self.run(|client, cancel| client.devices(cancel), |p, list| p.devices = Some(list));
    }

    fn say(&mut self, key: &str) {
        self.note = Some((self.t(key), false));
    }

    pub fn act(&mut self, act: Act) {
        if self.busy() {
            return;
        }
        let client = |f: &Panel, field: F| f.field(field).trim().to_string();
        match act {
            Act::Go(page) => self.go(page),
            Act::Back => self.back(),
            Act::Close => self.close(),
            Act::Type(field) => {
                let before = self.field(field).to_string();
                self.note = None;
                self.typing = Some(Typing { field, before, board: Keyboard { x: 0, y: 1, layer: 0 } });
            }
            Act::Flip(s) => self.flip(s),
            Act::SignIn => self.sign_in(None),
            Act::SignUp => {
                if self.field(F::Password) != self.field(F::Repeat) {
                    self.note = Some((self.t("online.passwords_differ"), true));
                    return;
                }
                let request = RegisterRequest {
                    username: client(self, F::Username),
                    email: client(self, F::Email),
                    password: self.field(F::Password).into(),
                };
                self.sign_in(Some(request));
            }
            Act::SendRecover => {
                let email = client(self, F::Email);
                self.run(move |c, cancel| c.forgot_password(cancel, &email), |p, _| {
                    p.code_sent = true;
                    p.say("online.check_mail");
                });
            }
            Act::Reset => {
                let request = ResetPasswordRequest {
                    email: client(self, F::Email),
                    code: code(self.field(F::Code)),
                    new_password: self.field(F::NewPassword).into(),
                };
                self.run(move |c, cancel| c.reset_password(cancel, &request), |p, ()| {
                    let email = p.field(F::Email).to_string();
                    p.back();
                    p.set(F::Login, email);
                    p.say("online.password_changed");
                });
            }
            Act::Verify => {
                let code = code(self.field(F::Code));
                self.run(
                    move |c, cancel| {
                        c.verify_email(cancel, &code)?;
                        c.me(cancel)
                    },
                    |p, _| {
                        p.back();
                        if p.reason == Reason::Rankings {
                            p.close();
                        } else {
                            p.say("online.verified");
                        }
                    },
                );
            }
            Act::Resend => self.run(|c, cancel| c.resend_verification(cancel), |p, _| p.say("online.check_mail")),
            Act::ChangePassword => {
                let (old, new) = (self.field(F::Password).to_string(), self.field(F::NewPassword).to_string());
                self.run(move |c, cancel| c.change_password(cancel, &old, &new), |p, ()| {
                    p.back();
                    p.say("online.password_changed");
                });
            }
            Act::ChangeEmail => {
                let (password, email) = (self.field(F::Password).to_string(), client(self, F::Email));
                self.run(move |c, cancel| c.change_email(cancel, &password, &email), |p, _| {
                    p.code_sent = true;
                    p.say("online.check_mail");
                });
            }
            Act::ConfirmEmail => {
                let code = code(self.field(F::Code));
                self.run(
                    move |c, cancel| {
                        c.confirm_email_change(cancel, &code)?;
                        c.me(cancel)
                    },
                    |p, _| {
                        p.back();
                        p.say("online.verified");
                    },
                );
            }
            Act::SaveProfile => {
                let Some(mut profile) = self.profile.clone() else { return };
                (profile.display_name, profile.bio) = (client(self, F::Display), client(self, F::Bio));
                self.run(
                    move |c, cancel| {
                        c.save_profile(cancel, &profile)?;
                        c.me(cancel)
                    },
                    |p, _| {
                        p.back();
                        p.say("online.saved");
                    },
                );
            }
            Act::Unlink(id) => self.run(
                move |c, cancel| {
                    c.revoke_device(cancel, id)?;
                    c.devices(cancel)
                },
                |p, list| {
                    p.devices = Some(list);
                    p.back_to(&Page::Devices);
                    p.stand_somewhere();
                },
            ),
            Act::SignOutOthers => self.run(
                |c, cancel| {
                    c.sign_out_others(cancel)?;
                    c.devices(cancel)
                },
                |p, list| {
                    p.devices = Some(list);
                    p.say("online.saved");
                },
            ),
            Act::SignOut => self.run(|c, cancel| c.logout(cancel).or(Ok(())), |p, ()| p.left()),
            Act::Use(id) => self.use_profile(&id),
            Act::Forget(id) => {
                let profiles = self.bridge.profiles.clone();
                let (server, agent) = (self.bridge.server.clone(), self.bridge.agent.clone());
                self.run(
                    move |_, cancel| {
                        // Without a connection the session still leaves this device.
                        let _ = Client::new(Some(&server), profiles.dir(&id), &agent).logout(cancel);
                        profiles.remove(&id)
                    },
                    |p, ()| {
                        p.bridge.follow();
                        p.start_over();
                        p.go(Page::Accounts);
                    },
                );
            }
            Act::Delete => {
                let password = self.field(F::Password).to_string();
                let (profiles, id) = (self.bridge.profiles.clone(), self.bridge.profile());
                self.run(
                    move |c, cancel| {
                        c.delete_account(cancel, &password)?;
                        profiles.account_deleted(&id)
                    },
                    |p, ()| {
                        p.left();
                        p.say("online.account_deleted");
                    },
                );
            }
            Act::Ask => {
                let name = client(self, F::Friend);
                self.among_friends(true, move |c, cancel| {
                    Ok(Some(if c.ask_friend(cancel, &name)?.accepted { "friends.accepted" } else { "friends.sent" }))
                });
            }
            Act::Accept(name) => self.among_friends(true, move |c, cancel| c.accept_friend(cancel, &name).map(|()| Some("friends.accepted"))),
            Act::Dismiss(name) => self.among_friends(true, move |c, cancel| c.dismiss_request(cancel, &name).map(|()| None)),
            Act::RemoveFriend(name) => self.among_friends(true, move |c, cancel| c.remove_friend(cancel, &name).map(|()| None)),
            Act::Block(name, on) => self.among_friends(on, move |c, cancel| c.block_player(cancel, &name, on).map(|()| None)),
            Act::Sync(mode) => self.synchronize(mode),
            Act::Play(slot) => self.play(slot),
        }
    }

    /// Nobody is signed in here any more. The profile and its save stay.
    fn left(&mut self) {
        self.bridge.account_changed();
        self.start_over();
    }

    fn use_profile(&mut self, id: &str) {
        if id == self.bridge.profile() {
            return self.close();
        }
        let name = self.bridge.profiles.list().into_iter().find(|p| p.id == id).map(|p| p.username).unwrap_or_default();
        if let Err(e) = self.bridge.profiles.activate(id) {
            self.note = Some((e.to_string(), true));
            return;
        }
        let other = self.bridge.follow();
        self.start_over();
        if !self.signed_in() && !name.is_empty() {
            self.go(Page::SignIn);
            self.set(F::Login, name);
            return;
        }
        self.settle(other);
    }

    fn flip(&mut self, s: Switch) {
        let friends = |p: &mut Panel, change: fn(&mut FriendSettings)| {
            let Some(mut settings) = p.friends.as_ref().map(|f| f.settings.clone()) else { return };
            change(&mut settings);
            p.among_friends(false, move |c, cancel| c.save_friend_settings(cancel, &settings).map(|_| None));
        };
        match s {
            Switch::Status => return friends(self, |f| f.show_status = !f.show_status),
            Switch::Stage => return friends(self, |f| f.show_stage = !f.show_stage),
            Switch::Time => return friends(self, |f| f.show_time = !f.show_time),
            Switch::LastSeen => return friends(self, |f| f.show_last_seen = !f.show_last_seen),
            Switch::Requests => return friends(self, |f| f.allow_requests = !f.allow_requests),
            _ => {}
        }
        let Some(p) = &mut self.profile else { return };
        match s {
            Switch::Public => p.visibility = if p.visibility == Visibility::Public { Visibility::Private } else { Visibility::Public },
            Switch::Achievements => p.show_achievements = !p.show_achievements,
            _ => p.show_progress = !p.show_progress,
        }
    }

    // ---- the pages ----

    pub fn title(&self) -> String {
        self.t(match self.page() {
            Page::Welcome | Page::Account | Page::Leave(_) => "online.tab.account",
            Page::SignIn => "online.sign_in",
            Page::SignUp => "online.sign_up",
            Page::Recover => "online.recover",
            Page::Verify => "online.verify",
            Page::Accounts => "accounts.title",
            Page::Saves => "saves.title",
            Page::Security => "online.security",
            Page::Password => "online.change_password",
            Page::Email => "online.change_email",
            Page::Profile => "online.profile",
            Page::Devices | Page::Unlink(..) => "online.devices",
            Page::Delete => "online.delete_account",
            Page::Friends => "friends.title",
            Page::Friend(name) | Page::Block(name) => return name,
            Page::AddFriend => "friends.add",
            Page::Privacy => "friends.privacy",
            Page::Blocked => "friends.blocked",
            Page::Conflict(..) => "online.sync.conflict",
        })
    }

    pub fn rows(&self) -> Vec<Row> {
        if !self.keeping {
            return self.make_rows();
        }
        self.kept.borrow_mut().get_or_insert_with(|| self.make_rows()).clone()
    }

    fn make_rows(&self) -> Vec<Row> {
        let mut rows = Vec::new();
        let t = |key: &str| self.t(key);
        let field = |f: F, key: &str| Row::Field(f, self.t(key));
        let button = |key: &str, act: Act| Row::Button(self.t(key), act);
        let go = |key: &str, page: Page| Row::Button(self.t(key), Act::Go(page));
        let toggle = |key: &str, on: bool, s: Switch| Row::Toggle(self.t(key), on, Act::Flip(s));
        match self.page() {
            Page::Welcome if !self.online() => {
                rows.push(Row::Text(t("online.error.not_configured")));
                rows.push(go("saves.title", Page::Saves));
                if self.d.several && self.bridge.profiles.list().len() > 1 {
                    rows.push(go("accounts.title", Page::Accounts));
                }
                rows.push(button("common.close", Act::Close));
            }
            Page::Welcome => {
                rows.push(Row::Text(t(if self.reason == Reason::Rankings { "accounts.for_rankings" } else { "accounts.pitch" })));
                rows.push(go("online.sign_in", Page::SignIn));
                rows.push(go("online.sign_up", Page::SignUp));
                if self.d.several && self.bridge.profiles.list().len() > 1 {
                    rows.push(go("accounts.title", Page::Accounts));
                }
                if self.reason == Reason::Title {
                    rows.push(go("saves.title", Page::Saves));
                }
                rows.push(button("accounts.not_now", Act::Close));
                rows.push(Row::Text(t("online.optional")));
            }
            Page::SignIn => rows.extend([
                field(F::Login, "online.login_name"),
                field(F::Password, "online.password"),
                button("online.sign_in", Act::SignIn),
                go("online.recover", Page::Recover),
                go("online.sign_up", Page::SignUp),
            ]),
            Page::SignUp => rows.extend([
                field(F::Username, "online.username"),
                field(F::Email, "online.email"),
                field(F::Password, "online.password"),
                field(F::Repeat, "online.repeat_password"),
                button("online.sign_up", Act::SignUp),
                Row::Text(t("online.sign_up_hint")),
            ]),
            Page::Recover => {
                rows.push(field(F::Email, "online.email"));
                rows.push(button("online.send_code", Act::SendRecover));
                if self.code_sent {
                    rows.push(field(F::Code, "online.code"));
                    rows.push(field(F::NewPassword, "online.new_password"));
                    rows.push(button("online.change_password", Act::Reset));
                }
            }
            Page::Verify => {
                let email = self.me().map(|m| m.email).unwrap_or_default();
                rows.push(Row::Text(self.d.tf("online.verify_hint", &[("email", &email)])));
                rows.push(field(F::Code, "online.code"));
                rows.push(button("online.confirm", Act::Verify));
                rows.push(button("online.send_code", Act::Resend));
                rows.push(button("accounts.not_now", if self.reason == Reason::Rankings { Act::Close } else { Act::Back }));
            }
            Page::Account => {
                if self.d.several {
                    rows.push(go("accounts.switch", Page::Accounts));
                }
                rows.push(go("friends.title", Page::Friends));
                if self.me().is_some_and(|m| !m.email_verified) {
                    rows.push(go("online.verify", Page::Verify));
                }
                rows.push(go("online.profile", Page::Profile));
                rows.push(go("online.security", Page::Security));
                if self.reason != Reason::Rankings {
                    rows.push(go("saves.title", Page::Saves));
                    rows.push(button("online.sync.now", Act::Sync(Mode::Manual)));
                }
                rows.push(button("online.sign_out", Act::SignOut));
                if !self.d.several {
                    rows.push(Row::Text(t("accounts.console")));
                }
            }
            Page::Accounts => {
                rows.push(Row::Text(t("accounts.hint")));
                let active = self.bridge.profile();
                for p in self.bridge.profiles.list() {
                    let on = self.bridge.profiles.signed_in(&p.id, &self.bridge.server);
                    let right = if p.id == active {
                        t("online.current")
                    } else if !on && p.user_id.is_some() {
                        t("online.signed_out_state")
                    } else {
                        String::new()
                    };
                    rows.push(Row::Item { left: self.name_of(&p), right, lit: p.id == active, act: Act::Go(Page::Leave(p.id)) });
                }
                if self.online() {
                    rows.push(go("accounts.add", Page::SignIn));
                }
            }
            Page::Saves => {
                rows.push(Row::Text(t("saves.hint")));
                let slots = self.slots();
                let online = self.online_saves.as_deref().unwrap_or_default();
                for slot in 0..SAVE_SLOTS {
                    let there = online.iter().find(|s| s.slot == slot).map(|s| s.head.summary.clone());
                    let here = slots.save(slot).summary().ok().flatten();
                    let active = slot == slots.active();
                    if here.is_none() && there.is_none() && !active {
                        continue;
                    }
                    let right = here.or(there).map_or(t("saves.empty"), |s| self.summary(&s));
                    rows.push(Row::Item { left: self.stat("saves.game", u64::from(slot) + 1), right, lit: active, act: Act::Play(slot) });
                }
                let used: Vec<u8> = online.iter().map(|s| s.slot).collect();
                // Without the list a new game could land on one that is only online.
                if let Some(free) = slots.free(&used).filter(|f| *f != slots.active() && (self.online_saves.is_some() || !self.signed_in())) {
                    rows.push(button("saves.new", Act::Play(free)));
                }
            }
            Page::Leave(id) => {
                let Some(p) = self.bridge.profiles.list().into_iter().find(|p| p.id == id) else { return vec![button("online.back", Act::Back)] };
                rows.push(Row::Head(self.name_of(&p)));
                if id != self.bridge.profile() {
                    rows.push(button("accounts.use", Act::Use(id.clone())));
                }
                rows.push(button("accounts.remove", Act::Forget(id)));
                rows.push(Row::Text(t("accounts.remove_hint")));
                rows.push(button("online.back", Act::Back));
            }
            Page::Security => rows.extend([
                go("online.change_password", Page::Password),
                go("online.change_email", Page::Email),
                go("online.devices", Page::Devices),
                go("online.delete_account", Page::Delete),
            ]),
            Page::Password => rows.extend([
                field(F::Password, "online.password"),
                field(F::NewPassword, "online.new_password"),
                button("online.change_password", Act::ChangePassword),
            ]),
            Page::Email => {
                rows.push(field(F::Email, "online.email"));
                rows.push(field(F::Password, "online.password"));
                rows.push(button("online.send_code", Act::ChangeEmail));
                if self.code_sent {
                    rows.push(field(F::Code, "online.code"));
                    rows.push(button("online.confirm", Act::ConfirmEmail));
                }
            }
            Page::Profile => {
                rows.push(field(F::Display, "online.display_name"));
                rows.push(field(F::Bio, "online.bio"));
                if let Some(p) = &self.profile {
                    rows.push(toggle("online.profile_public", p.visibility == Visibility::Public, Switch::Public));
                    rows.push(toggle("online.show_achievements", p.show_achievements, Switch::Achievements));
                    rows.push(toggle("online.show_progress", p.show_progress, Switch::Progress));
                }
                rows.push(button("online.save", Act::SaveProfile));
            }
            Page::Devices => {
                for d in self.devices.iter().flatten() {
                    let right = t(if d.current { "online.this_device" } else if d.signed_in { "online.access_ok" } else { "online.signed_out_state" });
                    let act = Act::Go(Page::Unlink(d.id, d.name.clone()));
                    rows.push(Row::Item { left: d.name.clone(), right, lit: d.current, act });
                }
                rows.push(button("online.sign_out_others", Act::SignOutOthers));
            }
            Page::Unlink(id, name) => {
                rows.push(Row::Head(name));
                rows.push(button("online.back", Act::Back));
                rows.push(button("online.unlink", Act::Unlink(id)));
            }
            Page::Delete => rows.extend([
                Row::Text(t("online.delete_account_hint")),
                Row::Text(t("online.cannot_undo")),
                field(F::Password, "online.password"),
                button("online.cancel", Act::Back),
                button("online.delete_account", Act::Delete),
            ]),
            Page::Friends => {
                rows.push(go("friends.add", Page::AddFriend));
                let Some(list) = &self.friends else { return rows };
                if !list.incoming.is_empty() {
                    rows.push(Row::Head(t("friends.incoming")));
                    rows.extend(list.incoming.iter().map(|p| self.person(&p.player.username, String::new(), true)));
                }
                if !list.friends.is_empty() {
                    rows.push(Row::Head(format!("{} · {}/{}", t("friends.title"), list.friends.len(), list.limit)));
                    rows.extend(list.friends.iter().map(|f| self.person(&f.player.username, self.status(f), f.state != FriendState::Offline)));
                } else if list.incoming.is_empty() {
                    rows.push(Row::Text(t("friends.empty")));
                }
                if !list.outgoing.is_empty() {
                    rows.push(Row::Head(t("friends.outgoing")));
                    rows.extend(list.outgoing.iter().map(|p| self.person(&p.player.username, String::new(), false)));
                }
                rows.push(go("friends.privacy", Page::Privacy));
                if !list.blocked.is_empty() {
                    rows.push(go("friends.blocked", Page::Blocked));
                }
            }
            Page::Friend(name) => {
                let Some(list) = &self.friends else { return vec![button("online.back", Act::Back)] };
                if let Some(f) = list.friends.iter().find(|f| f.player.username == name) {
                    rows.push(Row::Text(self.status(f)));
                    rows.push(button("online.back", Act::Back));
                    rows.push(button("friends.remove", Act::RemoveFriend(name.clone())));
                } else if list.incoming.iter().any(|p| p.player.username == name) {
                    rows.push(button("friends.accept", Act::Accept(name.clone())));
                    rows.push(button("friends.decline", Act::Dismiss(name.clone())));
                } else {
                    rows.push(button("online.back", Act::Back));
                    rows.push(button("friends.withdraw", Act::Dismiss(name.clone())));
                }
                rows.push(go("friends.block", Page::Block(name)));
            }
            Page::Block(name) => rows.extend([
                Row::Text(t("friends.block_hint")),
                button("online.back", Act::Back),
                button("friends.block", Act::Block(name, true)),
            ]),
            Page::AddFriend => rows.extend([
                Row::Text(t("friends.add_hint")),
                field(F::Friend, "online.username"),
                button("friends.ask", Act::Ask),
            ]),
            Page::Privacy => {
                rows.push(Row::Text(t("friends.privacy_hint")));
                if let Some(s) = self.friends.as_ref().map(|f| &f.settings) {
                    rows.push(toggle("friends.show_status", s.show_status, Switch::Status));
                    if s.show_status {
                        rows.push(toggle("friends.show_stage", s.show_stage, Switch::Stage));
                        rows.push(toggle("friends.show_time", s.show_time, Switch::Time));
                        rows.push(toggle("friends.show_last_seen", s.show_last_seen, Switch::LastSeen));
                    }
                    rows.push(toggle("friends.allow_requests", s.allow_requests, Switch::Requests));
                }
            }
            Page::Blocked => {
                for b in self.friends.iter().flat_map(|f| &f.blocked) {
                    rows.push(Row::Item { left: b.username.clone(), right: t("friends.unblock"), lit: false, act: Act::Block(b.username.clone(), false) });
                }
                rows.push(button("online.back", Act::Back));
            }
            Page::Conflict(seen, local, online) => rows.extend([
                Row::Text(t("online.sync.conflict_hint")),
                Row::Head(t("online.this_device")),
                Row::Text(local),
                button("online.sync.keep_local", Act::Sync(Mode::KeepLocal { seen })),
                Row::Head(t("online.sync.account")),
                Row::Text(online),
                button("online.sync.keep_online", Act::Sync(Mode::KeepOnline { seen })),
                Row::Text(t("saves.both_hint")),
                button("saves.both", Act::Sync(Mode::KeepBoth)),
                button("accounts.not_now", Act::Close),
            ]),
        }
        rows
    }

    fn name_of(&self, p: &Profile) -> String {
        if p.username.is_empty() { self.t("accounts.none") } else { p.username.clone() }
    }

    fn person(&self, name: &str, right: String, lit: bool) -> Row {
        Row::Item { left: name.into(), right, lit, act: Act::Go(Page::Friend(name.into())) }
    }

    fn length(&self, seconds: u64) -> String {
        let (key, n) = match seconds {
            0..=3599 => ("friends.minutes", (seconds / 60).max(1)),
            3600..=86_399 => ("friends.hours", seconds / 3600),
            _ => ("friends.days", seconds / 86_400),
        };
        self.stat(key, n)
    }

    fn stage(&self, stage: u8) -> String {
        match stage {
            16 => ZONES[4].into(),
            0..=15 => {
                let act = stage % 4 + 1;
                let act = if act == 4 { self.t("rank.boss") } else { self.stat("rank.act", act.into()) };
                format!("{} · {act}", ZONES[usize::from(stage / 4)])
            }
            _ => self.stat("rank.special", u64::from(stage) - 16),
        }
    }

    /// Where a friend is, and for how long.
    fn status(&self, f: &Friend) -> String {
        match f.state {
            FriendState::Playing => {
                let place = match f.stage {
                    Some(s) => self.stage(s),
                    None => self.t(if f.in_menu { "friends.in_menu" } else { "friends.playing" }),
                };
                match f.stage_seconds {
                    Some(s) if f.stage.is_some() => format!("{place} · {}", self.length(s)),
                    _ => place,
                }
            }
            FriendState::Online => self.t("online.state.online"),
            FriendState::Offline => match f.last_seen_seconds {
                Some(s) => self.d.tf("friends.seen", &[("time", &self.length(s))]),
                None => self.t("online.state.offline"),
            },
        }
    }

    // ---- buttons and letters ----

    /// The rows one can stand on, among all rows.
    pub fn standing(&self, rows: &[Row]) -> Option<usize> {
        let at = self.stack.last()?.at;
        rows.iter().enumerate().filter(|(_, r)| r.can_stand()).nth(at).map(|(i, _)| i)
    }

    fn stand_somewhere(&mut self) {
        let n = self.rows().iter().filter(|r| r.can_stand()).count();
        if let Some(f) = self.stack.last_mut() {
            f.at = f.at.min(n.saturating_sub(1));
        }
    }

    pub fn key(&mut self, key: Key) {
        if !self.open {
            return;
        }
        if self.busy() {
            if key == Key::Back {
                self.stop();
            }
            return;
        }
        if self.typing.is_some() {
            return self.type_key(key);
        }
        let rows = self.rows();
        let n = rows.iter().filter(|r| r.can_stand()).count();
        let Some(row) = self.standing(&rows).map(|i| rows[i].clone()) else { return self.back() };
        let Some(frame) = self.stack.last_mut() else { return self.close() };
        match key {
            Key::Up => frame.at = (frame.at + n - 1) % n,
            Key::Down => frame.at = (frame.at + 1) % n,
            Key::Back => self.back(),
            Key::Confirm => match (row.act().cloned(), row) {
                (Some(act), _) => self.act(act),
                (None, Row::Field(f, _)) => self.act(Act::Type(f)),
                _ => {}
            },
            Key::Left | Key::Right if matches!(row, Row::Toggle(..)) => {
                if let Some(act) = row.act() {
                    self.act(act.clone());
                }
            }
            _ => {}
        }
    }

    fn stop(&mut self) {
        if let Some(gate) = &self.gate {
            let mut g = crate::bridge::lock(gate);
            g.stopped = true;
            // Asked twice: the save is being written this moment. `poll` closes afterwards.
            if g.asked >= 2 {
                return;
            }
        }
        let syncing = self.gate.take().is_some();
        self.task = None;
        if syncing && self.reason == Reason::Changed {
            self.close();
        }
    }

    fn type_key(&mut self, key: Key) {
        let Some(typing) = &mut self.typing else { return };
        let b = &mut typing.board;
        let tools = LAYERS[0].len();
        match key {
            Key::Up => b.y = (b.y + tools) % (tools + 1),
            Key::Down => b.y = (b.y + 1) % (tools + 1),
            Key::Left if b.y == tools => b.x = ((b.x / 2 + TOOLS - 1) % TOOLS) * 2,
            Key::Right if b.y == tools => b.x = (b.x / 2 + 1) % TOOLS * 2,
            Key::Left => b.x = (b.x + COLUMNS - 1) % COLUMNS,
            Key::Right => b.x = (b.x + 1) % COLUMNS,
            Key::Shift => b.layer = usize::from(b.layer == 0),
            Key::Delete => self.text("\u{8}"),
            Key::Done => self.text("\n"),
            Key::Back => self.text("\u{1b}"),
            Key::Confirm if b.y == tools => match b.x / 2 {
                0 => b.layer = usize::from(b.layer == 0),
                1 => b.layer = if b.layer == 2 { 0 } else { 2 },
                2 => self.text(" "),
                3 => self.text("\u{8}"),
                _ => self.text("\n"),
            },
            Key::Confirm => {
                if let Some(c) = b.letter(b.x, b.y) {
                    self.text(&c.to_string());
                }
            }
        }
    }

    /// The next field, when it is still empty: a form is written in one go.
    fn write_next(&mut self) {
        let at = self.stack.last().map_or(0, |f| f.at);
        let next = self.rows().into_iter().filter(Row::can_stand).nth(at);
        if let Some(Row::Field(f, _)) = next {
            if self.field(f).is_empty() {
                self.act(Act::Type(f));
            }
        }
    }

    /// Name and content of the field being written. A password stays here.
    pub fn written(&self) -> Option<(String, String, bool)> {
        let field = self.typing.as_ref()?.field;
        let name = self.rows().into_iter().find_map(|r| match r {
            Row::Field(f, name) if f == field => Some(name),
            _ => None,
        });
        let value = if field.secret() { String::new() } else { self.field(field).to_string() };
        Some((name.unwrap_or_default(), value, field.secret()))
    }

    pub fn text(&mut self, typed: &str) {
        // The Escape key of a keyboard, with nothing being written.
        if self.typing.is_none() && typed == "\u{1b}" {
            return self.key(Key::Back);
        }
        let mut ended = false;
        for c in typed.chars() {
            let ends = matches!(c, '\n' | '\r' | '\t');
            if std::mem::replace(&mut ended, ends) && ends {
                continue; // one key may arrive as two
            }
            let Some(typing) = &self.typing else { return };
            let field = typing.field;
            match c {
                // All of it goes: a keyboard with a line of its own sends the whole text.
                '\u{18}' => self.fields[field as usize].clear(),
                '\u{8}' => drop(self.fields[field as usize].pop()),
                '\u{1b}' => {
                    let before = typing.before.clone();
                    self.set(field, before);
                    self.typing = None;
                }
                '\n' | '\r' | '\t' => {
                    self.typing = None;
                    if let Some(f) = self.stack.last_mut() {
                        f.at += 1;
                    }
                    self.stand_somewhere();
                    self.write_next();
                }
                c if c.is_control() => {}
                // No name, address or code has a space; a keyboard may add one by itself.
                ' ' if !matches!(field, F::Bio | F::Display) && !field.secret() => {}
                c => {
                    if self.field(field).chars().count() < field.longest() {
                        self.fields[field as usize].push(c);
                    }
                }
            }
        }
    }
}
