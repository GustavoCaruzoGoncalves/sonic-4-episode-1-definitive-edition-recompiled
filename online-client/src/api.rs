//! Every endpoint the launchers use, one method each.

use crate::http::{parse, to_body, Call, Client, Error};
use crate::session::Session;
use crate::task::Cancel;
use serde::de::DeserializeOwned;
use sonic4_online_contracts::api::*;
use sonic4_online_contracts::GAME_SLUG;
use uuid::Uuid;

type Query = Vec<(&'static str, String)>;

fn call<'a>(method: &'static str, path: &'a str, query: Query, body: Option<Vec<u8>>) -> Call<'a> {
    // POST creates or changes something; the other methods can be repeated.
    Call { method, path, query, body, repeatable: method != "POST" }
}

/// Only what a username can have, so it cannot change the address.
fn name(username: &str) -> String {
    username.chars().filter(|c| c.is_ascii_alphanumeric() || "_-".contains(*c)).collect()
}

/// Left out for the first game, as servers and launchers before there were several expect.
fn slot_of(slot: u8) -> Vec<(&'static str, String)> {
    if slot == 0 { vec![] } else { vec![("slot", slot.to_string())] }
}

impl Client {
    fn signed<T: DeserializeOwned>(&self, cancel: &Cancel, call: Call) -> Result<T, Error> {
        parse(&self.send_signed(call, cancel)?)
    }
    fn open<T: DeserializeOwned>(&self, cancel: &Cancel, call: Call) -> Result<T, Error> {
        parse(&self.send(call, cancel)?)
    }

    /// Creates the account. It answers the same for an address already in use, and does not
    /// sign in.
    pub fn register(&self, cancel: &Cancel, req: &RegisterRequest) -> Result<Message, Error> {
        self.open(cancel, call("POST", "/auth/register", vec![], Some(to_body(req)?)))
    }

    /// Signs in without keeping the session: see [`crate::profiles::Profiles::sign_in`].
    pub(crate) fn authenticate(&self, cancel: &Cancel, login: &str, password: &str, device: DeviceInfo) -> Result<Session, Error> {
        let server = self.server().ok_or(Error::NotConfigured)?.to_string();
        let req = LoginRequest { login: login.trim().into(), password: password.into(), device };
        // Without the token of whoever is signed in now.
        let answer: LoginResponse = parse(&self.send_anonymous(call("POST", "/auth/login", vec![], Some(to_body(&req)?)), cancel)?)?;
        Ok(Session { server, tokens: answer.tokens, user: answer.user })
    }

    pub fn login(&self, cancel: &Cancel, login: &str, password: &str, device: DeviceInfo) -> Result<Me, Error> {
        let session = self.authenticate(cancel, login, password, device)?;
        let user = session.user.clone();
        if self.session().is_some_and(|old| old.user.id != user.id) {
            self.forget_session();
        }
        self.set_session(session)?;
        Ok(user)
    }

    /// Ends the session here even when the server cannot be told.
    pub fn logout(&self, cancel: &Cancel) -> Result<(), Error> {
        let told = self.signed(cancel, call("POST", "/auth/logout", vec![], None));
        self.forget_session();
        told
    }

    pub fn me(&self, cancel: &Cancel) -> Result<Me, Error> {
        let me: Me = self.signed(cancel, call("GET", "/users/me", vec![], None))?;
        self.update_user(me.clone())?;
        Ok(me)
    }

    pub fn delete_account(&self, cancel: &Cancel, password: &str) -> Result<(), Error> {
        let body = to_body(&DeleteAccountRequest { password: password.into() })?;
        self.signed::<()>(cancel, call("DELETE", "/users/me", vec![], Some(body)))?;
        self.forget_session();
        Ok(())
    }

    /// The player's own review; None when there is none.
    pub fn my_review(&self, cancel: &Cancel) -> Result<Option<Review>, Error> {
        match self.signed(cancel, call("GET", &format!("/reviews/{GAME_SLUG}/mine"), vec![], None)) {
            Err(Error::Refused { status: 404, .. }) => Ok(None),
            other => other.map(Some),
        }
    }

    pub fn resend_verification(&self, cancel: &Cancel) -> Result<Message, Error> {
        self.signed(cancel, call("POST", "/auth/email/resend", vec![], None))
    }

    pub fn verify_email(&self, cancel: &Cancel, code: &str) -> Result<(), Error> {
        self.signed(cancel, call("POST", "/auth/email/verify", vec![], Some(to_body(&CodeRequest { code: code.trim().into() })?)))
    }

    /// Answers the same whether or not the address has an account.
    pub fn forgot_password(&self, cancel: &Cancel, email: &str) -> Result<Message, Error> {
        self.open(cancel, call("POST", "/auth/password/forgot", vec![], Some(to_body(&EmailRequest { email: email.trim().into() })?)))
    }

    pub fn reset_password(&self, cancel: &Cancel, req: &ResetPasswordRequest) -> Result<(), Error> {
        self.open(cancel, call("POST", "/auth/password/reset", vec![], Some(to_body(req)?)))
    }

    /// Signs the other devices out.
    pub fn change_password(&self, cancel: &Cancel, current: &str, new: &str) -> Result<(), Error> {
        self.signed(cancel, call("POST", "/auth/password/change", vec![], Some(to_body(&ChangePasswordRequest { current_password: current.into(), new_password: new.into() })?)))
    }

    /// Sends a code to the new address.
    pub fn change_email(&self, cancel: &Cancel, password: &str, new_email: &str) -> Result<Message, Error> {
        self.signed(cancel, call("POST", "/auth/email/change", vec![], Some(to_body(&ChangeEmailRequest { current_password: password.into(), new_email: new_email.trim().into() })?)))
    }

    pub fn confirm_email_change(&self, cancel: &Cancel, code: &str) -> Result<(), Error> {
        self.signed(cancel, call("POST", "/auth/email/change/confirm", vec![], Some(to_body(&CodeRequest { code: code.trim().into() })?)))
    }

    /// Recent sign-ins and failed attempts.
    pub fn logins(&self, cancel: &Cancel) -> Result<Vec<LoginEvent>, Error> {
        self.signed(cancel, call("GET", "/users/me/logins", vec![], None))
    }

    pub fn save_profile(&self, cancel: &Cancel, profile: &ProfileSettings) -> Result<ProfileSettings, Error> {
        self.signed(cancel, call("PUT", "/profiles/me", vec![], Some(to_body(profile)?)))
    }

    pub fn profile(&self, cancel: &Cancel, username: &str) -> Result<PublicProfile, Error> {
        self.open(cancel, call("GET", &format!("/profiles/{}", name(username)), vec![], None))
    }

    pub fn devices(&self, cancel: &Cancel) -> Result<Vec<Device>, Error> {
        self.signed(cancel, call("GET", "/devices", vec![], None))
    }

    pub fn rename_device(&self, cancel: &Cancel, id: Uuid, name: &str) -> Result<(), Error> {
        self.signed(cancel, call("PATCH", &format!("/devices/{id}"), vec![], Some(to_body(&RenameDeviceRequest { name: name.trim().into() })?)))
    }

    /// Unlinks the device and ends its session.
    pub fn revoke_device(&self, cancel: &Cancel, id: Uuid) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/devices/{id}"), vec![], None))
    }

    pub fn sign_out_device(&self, cancel: &Cancel, id: Uuid) -> Result<(), Error> {
        self.signed(cancel, call("POST", &format!("/devices/{id}/sign-out"), vec![], None))
    }

    pub fn sign_out_others(&self, cancel: &Cancel) -> Result<(), Error> {
        self.signed(cancel, call("POST", "/devices/sign-out-others", vec![], None))
    }

    pub fn game(&self, cancel: &Cancel) -> Result<GameInfo, Error> {
        self.open(cancel, call("GET", &format!("/game/{GAME_SLUG}"), vec![], None))
    }

    pub fn stats(&self, cancel: &Cancel) -> Result<GameStats, Error> {
        self.signed(cancel, call("GET", &format!("/game/{GAME_SLUG}/stats"), vec![], None))
    }

    pub fn save_head(&self, cancel: &Cancel, slot: u8) -> Result<SaveHead, Error> {
        self.signed(cancel, call("GET", &format!("/saves/{GAME_SLUG}"), slot_of(slot), None))
    }

    /// The games in progress. None: this server knows only one.
    pub fn save_slots(&self, cancel: &Cancel) -> Result<Option<SaveSlots>, Error> {
        match self.signed(cancel, call("GET", &format!("/saves/{GAME_SLUG}/slots"), vec![], None)) {
            Err(Error::Refused { status: 404 | 405, .. }) => Ok(None),
            other => other.map(Some),
        }
    }

    pub fn save_versions(&self, cancel: &Cancel, slot: u8, page: u64) -> Result<Page<SaveVersion>, Error> {
        self.signed(cancel, call("GET", &format!("/saves/{GAME_SLUG}/versions"), [slot_of(slot), vec![("page", page.to_string())]].concat(), None))
    }

    pub fn save_content(&self, cancel: &Cancel, slot: u8, revision: i64) -> Result<SaveContent, Error> {
        self.signed(cancel, call("GET", &format!("/saves/{GAME_SLUG}/versions/{revision}"), slot_of(slot), None))
    }

    /// Repeating it is safe: the server recognises content it already has.
    pub fn upload_save(&self, cancel: &Cancel, slot: u8, req: &UploadSaveRequest) -> Result<SaveVersion, Error> {
        self.signed(cancel, Call { repeatable: true, ..call("POST", &format!("/saves/{GAME_SLUG}/versions"), slot_of(slot), Some(to_body(req)?)) })
    }

    /// Puts an old revision back on top, as a new revision.
    pub fn restore_save(&self, cancel: &Cancel, slot: u8, revision: i64, base_revision: i64) -> Result<SaveVersion, Error> {
        self.signed(cancel, call("POST", &format!("/saves/{GAME_SLUG}/versions/{revision}/restore"), slot_of(slot), Some(to_body(&RestoreSaveRequest { base_revision })?)))
    }

    /// Deletes every online version. Local files are not touched.
    /// Every version of one game; the others stay.
    pub fn delete_slot(&self, cancel: &Cancel, slot: u8) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/saves/{GAME_SLUG}"), vec![("slot", slot.to_string())], None))
    }

    pub fn delete_saves(&self, cancel: &Cancel) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/saves/{GAME_SLUG}"), vec![], None))
    }

    pub fn achievements(&self, cancel: &Cancel) -> Result<AchievementList, Error> {
        self.signed(cancel, call("GET", &format!("/achievements/{GAME_SLUG}"), vec![], None))
    }

    pub fn sync_achievements(&self, cancel: &Cancel, unlocks: Vec<UnlockClaim>) -> Result<AchievementList, Error> {
        self.signed(cancel, Call { repeatable: true, ..call("POST", &format!("/achievements/{GAME_SLUG}/sync"), vec![], Some(to_body(&SyncAchievementsRequest { unlocks })?)) })
    }

    pub fn boards(&self, cancel: &Cancel) -> Result<Vec<BoardInfo>, Error> {
        self.open(cancel, call("GET", &format!("/rankings/{GAME_SLUG}"), vec![], None))
    }

    /// `count` entries from position `start`, which begins at 1.
    pub fn ranking(&self, cancel: &Cancel, board: u16, start: u64, count: u64) -> Result<Ranking, Error> {
        let query = vec![("start", start.to_string()), ("count", count.to_string())];
        self.open(cancel, call("GET", &format!("/rankings/{GAME_SLUG}/boards/{board}"), query, None))
    }

    /// Repeating it is safe: the server knows each result by its ID.
    pub fn submit_results(&self, cancel: &Cancel, results: Vec<StageResult>) -> Result<SubmitResultsResponse, Error> {
        self.signed(cancel, Call { repeatable: true, ..call("POST", &format!("/rankings/{GAME_SLUG}/results"), vec![], Some(to_body(&SubmitResultsRequest { results })?)) })
    }

    pub fn my_rankings(&self, cancel: &Cancel) -> Result<PlayerRankings, Error> {
        self.signed(cancel, call("GET", &format!("/rankings/{GAME_SLUG}/mine"), vec![], None))
    }

    pub fn result_history(&self, cancel: &Cancel, page: u64) -> Result<Page<ResultRecord>, Error> {
        self.signed(cancel, call("GET", &format!("/rankings/{GAME_SLUG}/mine/history"), vec![("page", page.to_string())], None))
    }

    /// None when the player keeps them private.
    pub fn player_rankings(&self, cancel: &Cancel, username: &str) -> Result<Option<PlayerRankings>, Error> {
        match self.open(cancel, call("GET", &format!("/rankings/{GAME_SLUG}/players/{}", name(username)), vec![], None)) {
            Err(Error::Refused { status: 404, .. }) => Ok(None),
            other => other.map(Some),
        }
    }

    /// Deletes the player's results and leaves every board.
    pub fn delete_results(&self, cancel: &Cancel) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/rankings/{GAME_SLUG}/mine"), vec![], None))
    }

    /// The board with only the player and their friends, each with the place on the whole board.
    pub fn friends_ranking(&self, cancel: &Cancel, board: u16) -> Result<Ranking, Error> {
        self.signed(cancel, call("GET", &format!("/rankings/{GAME_SLUG}/boards/{board}/friends"), vec![], None))
    }

    pub fn friends(&self, cancel: &Cancel) -> Result<FriendList, Error> {
        self.signed(cancel, call("GET", "/friends", vec![], None))
    }

    /// Asks for a friendship, or accepts the one the other player asked for.
    pub fn ask_friend(&self, cancel: &Cancel, username: &str) -> Result<FriendRequestAnswer, Error> {
        self.signed(cancel, Call { repeatable: true, ..call("POST", "/friends/requests", vec![], Some(to_body(&FriendRequest { username: username.trim().into() })?)) })
    }

    pub fn accept_friend(&self, cancel: &Cancel, username: &str) -> Result<(), Error> {
        self.signed(cancel, Call { repeatable: true, ..call("POST", &format!("/friends/requests/{}/accept", name(username)), vec![], None) })
    }

    /// Declines a request, or takes back one's own.
    pub fn dismiss_request(&self, cancel: &Cancel, username: &str) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/friends/requests/{}", name(username)), vec![], None))
    }

    pub fn remove_friend(&self, cancel: &Cancel, username: &str) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/friends/by-name/{}", name(username)), vec![], None))
    }

    /// Also ends a friendship or a request.
    pub fn block_player(&self, cancel: &Cancel, username: &str, block: bool) -> Result<(), Error> {
        self.signed(cancel, call(if block { "PUT" } else { "DELETE" }, &format!("/friends/blocks/{}", name(username)), vec![], None))
    }

    pub fn save_friend_settings(&self, cancel: &Cancel, settings: &FriendSettings) -> Result<FriendSettings, Error> {
        self.signed(cancel, call("PUT", "/friends/settings", vec![], Some(to_body(settings)?)))
    }

    pub fn send_presence(&self, cancel: &Cancel, update: &PresenceUpdate) -> Result<PresenceAnswer, Error> {
        self.signed(cancel, Call { repeatable: false, ..call("PUT", "/presence", vec![], Some(to_body(update)?)) })
    }

    pub fn review_stats(&self, cancel: &Cancel) -> Result<ReviewStats, Error> {
        self.open(cancel, call("GET", &format!("/reviews/{GAME_SLUG}/stats"), vec![], None))
    }

    pub fn reviews(&self, cancel: &Cancel, page: u64, sort: ReviewSort, stars: Option<u8>, with_comment: bool) -> Result<Page<Review>, Error> {
        let mut query = vec![("page", page.to_string()), ("sort", sort.as_str().into())];
        query.extend(stars.map(|s| ("stars", s.to_string())));
        if with_comment {
            query.push(("with_comment", "true".into()));
        }
        self.open(cancel, call("GET", &format!("/reviews/{GAME_SLUG}"), query, None))
    }

    pub fn put_review(&self, cancel: &Cancel, req: &PutReviewRequest) -> Result<Review, Error> {
        self.signed(cancel, call("PUT", &format!("/reviews/{GAME_SLUG}/mine"), vec![], Some(to_body(req)?)))
    }

    pub fn delete_review(&self, cancel: &Cancel) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/reviews/{GAME_SLUG}/mine"), vec![], None))
    }

    pub fn comments(&self, cancel: &Cancel, page: u64, sort: CommentSort) -> Result<Page<Comment>, Error> {
        self.open(cancel, call("GET", &format!("/comments/{GAME_SLUG}"), vec![("page", page.to_string()), ("sort", sort.as_str().into())], None))
    }

    pub fn replies(&self, cancel: &Cancel, id: Uuid, page: u64) -> Result<Page<Comment>, Error> {
        self.open(cancel, call("GET", &format!("/comments/{GAME_SLUG}/{id}/replies"), vec![("page", page.to_string())], None))
    }

    pub fn post_comment(&self, cancel: &Cancel, body: &str, parent_id: Option<Uuid>) -> Result<Comment, Error> {
        self.signed(cancel, call("POST", &format!("/comments/{GAME_SLUG}"), vec![], Some(to_body(&CreateCommentRequest { body: body.into(), parent_id })?)))
    }

    pub fn edit_comment(&self, cancel: &Cancel, id: Uuid, body: &str) -> Result<Comment, Error> {
        self.signed(cancel, call("PATCH", &format!("/comments/by-id/{id}"), vec![], Some(to_body(&EditCommentRequest { body: body.into() })?)))
    }

    pub fn delete_comment(&self, cancel: &Cancel, id: Uuid) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/comments/by-id/{id}"), vec![], None))
    }

    pub fn react(&self, cancel: &Cancel, id: Uuid, kind: ReactionKind) -> Result<Comment, Error> {
        self.signed(cancel, call("PUT", &format!("/comments/by-id/{id}/reaction"), vec![], Some(to_body(&ReactRequest { kind })?)))
    }

    pub fn unreact(&self, cancel: &Cancel, id: Uuid) -> Result<Comment, Error> {
        self.signed(cancel, call("DELETE", &format!("/comments/by-id/{id}/reaction"), vec![], None))
    }

    pub fn flag_comment(&self, cancel: &Cancel, id: Uuid, reason: FlagReason, details: Option<String>) -> Result<(), Error> {
        self.signed(cancel, call("POST", &format!("/comments/by-id/{id}/flag"), vec![], Some(to_body(&FlagRequest { reason, details })?)))
    }

    /// Never repeated by itself: a second copy would be a second report.
    pub fn create_report(&self, cancel: &Cancel, req: &CreateReportRequest) -> Result<ReportCreated, Error> {
        self.open(cancel, call("POST", "/reports", vec![], Some(to_body(req)?)))
    }

    pub fn reports(&self, cancel: &Cancel, page: u64) -> Result<Page<ReportSummary>, Error> {
        self.signed(cancel, call("GET", "/reports", vec![("page", page.to_string())], None))
    }

    pub fn report(&self, cancel: &Cancel, id: Uuid) -> Result<ReportDetail, Error> {
        self.signed(cancel, call("GET", &format!("/reports/{id}"), vec![], None))
    }

    pub fn delete_report(&self, cancel: &Cancel, id: Uuid) -> Result<(), Error> {
        self.signed(cancel, call("DELETE", &format!("/reports/{id}"), vec![], None))
    }

    pub fn delete_report_with_code(&self, cancel: &Cancel, id: Uuid, code: &str) -> Result<(), Error> {
        self.open(cancel, call("POST", &format!("/reports/{id}/delete"), vec![], Some(to_body(&DeleteReportRequest { deletion_code: code.trim().into() })?)))
    }

    pub fn notifications(&self, cancel: &Cancel, page: u64) -> Result<Page<Notification>, Error> {
        self.signed(cancel, call("GET", "/notifications", vec![("page", page.to_string())], None))
    }

    pub fn unread_count(&self, cancel: &Cancel) -> Result<UnreadCount, Error> {
        self.signed(cancel, call("GET", "/notifications/unread-count", vec![], None))
    }

    pub fn read_notification(&self, cancel: &Cancel, id: Uuid) -> Result<(), Error> {
        self.signed(cancel, Call { repeatable: true, ..call("POST", &format!("/notifications/{id}/read"), vec![], None) })
    }

    pub fn read_all_notifications(&self, cancel: &Cancel) -> Result<(), Error> {
        self.signed(cancel, Call { repeatable: true, ..call("POST", "/notifications/read-all", vec![], None) })
    }

    pub fn announcements(&self, cancel: &Cancel, page: u64) -> Result<Page<Announcement>, Error> {
        self.open(cancel, call("GET", "/announcements", vec![("page", page.to_string())], None))
    }
}
