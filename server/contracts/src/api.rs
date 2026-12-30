//! Request and response bodies.
//!
//! Requests use `deny_unknown_fields`: a body that tries to set `role`, `status` or an owner is
//! refused instead of being silently ignored.

use crate::save::SaveSummary;
use chrono::{DateTime, Utc};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use uuid::Uuid;

macro_rules! request {
    ($($(#[$m:meta])* $name:ident { $($(#[$fm:meta])* $f:ident : $t:ty),* $(,)? })*) => {$(
        $(#[$m])*
        #[derive(Debug, Clone, Serialize, Deserialize)]
        #[cfg_attr(feature = "openapi", derive(utoipa::ToSchema))]
        #[serde(deny_unknown_fields)]
        pub struct $name { $($(#[$fm])* pub $f: $t),* }
    )*};
}
macro_rules! response {
    ($($(#[$m:meta])* $name:ident { $($(#[$fm:meta])* $f:ident : $t:ty),* $(,)? })*) => {$(
        $(#[$m])*
        #[derive(Debug, Clone, Serialize, Deserialize)]
        #[cfg_attr(feature = "openapi", derive(utoipa::ToSchema))]
        pub struct $name { $($(#[$fm])* pub $f: $t),* }
    )*};
}
/// A closed set of strings, stored in the database with the same spelling as on the wire.
macro_rules! word {
    ($($(#[$m:meta])* $name:ident { $($v:ident = $s:literal),* $(,)? })*) => {$(
        $(#[$m])*
        #[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
        pub enum $name { $(#[serde(rename = $s)] $v),* }
        impl $name {
            pub const ALL: &'static [$name] = &[$($name::$v),*];
            pub fn as_str(self) -> &'static str { match self { $($name::$v => $s),* } }
            pub fn parse(s: &str) -> Option<Self> { match s { $($s => Some($name::$v),)* _ => None } }
        }
        // By hand: the derive cannot read a `rename` that comes from a macro variable.
        #[cfg(feature = "openapi")]
        impl utoipa::PartialSchema for $name {
            fn schema() -> utoipa::openapi::RefOr<utoipa::openapi::schema::Schema> {
                utoipa::openapi::ObjectBuilder::new()
                    .schema_type(utoipa::openapi::schema::Type::String)
                    .enum_values(Some([$($s),*]))
                    .into()
            }
        }
        #[cfg(feature = "openapi")]
        impl utoipa::ToSchema for $name {}
    )*};
}

word! {
    Role { User = "user", Moderator = "moderator", Admin = "admin" }
    AccountStatus { Active = "active", Suspended = "suspended" }
    Visibility { Public = "public", Private = "private" }
    Platform { Windows = "windows", Linux = "linux", Android = "android" }
    ContentStatus { Published = "published", InReview = "in_review", Hidden = "hidden", Removed = "removed" }
    ReactionKind { Like = "like", Dislike = "dislike" }
    FlagReason { Spam = "spam", Abuse = "abuse", MaliciousLink = "malicious_link", Spoiler = "spoiler", Other = "other" }
    ReportCategory {
        Crash = "crash", Graphics = "graphics", Audio = "audio", Performance = "performance",
        Controls = "controls", Install = "install", Update = "update", Achievements = "achievements",
        Sync = "sync", Other = "other",
    }
    Severity { Low = "low", Medium = "medium", High = "high", Critical = "critical" }
    ReportStatus {
        Open = "open", Triaged = "triaged", InProgress = "in_progress",
        Resolved = "resolved", Closed = "closed",
    }
    NotificationKind {
        GameUpdate = "game_update", LauncherUpdate = "launcher_update", CommentReply = "comment_reply",
        Moderation = "moderation", SyncConflict = "sync_conflict", Account = "account", Report = "report",
    }
    AnnouncementKind {
        News = "news", GameUpdate = "game_update", LauncherUpdate = "launcher_update",
        Maintenance = "maintenance", Community = "community",
    }
    /// How far an unlock can be trusted. Both levels start on the player's machine.
    UnlockEvidence { ClientReported = "client_reported", SaveCorroborated = "save_corroborated" }
    ReviewSort { Relevant = "relevant", Newest = "newest", Oldest = "oldest", Highest = "highest", Lowest = "lowest" }
    CommentSort { Newest = "newest", Oldest = "oldest", Top = "top" }
    Metric { Time = "time", Score = "score" }
    /// Whose record: any form, normal Sonic or Super Sonic.
    RecordForm { Any = "any", Sonic = "sonic", Super = "super" }
    /// Sent as an act ended, or by the game's own Rankings screen from the save.
    ResultSource { ActResult = "act_result", RankingUpload = "ranking_upload" }
    /// `unranked`: registered, but made with moves the original game does not have.
    /// `held`: waits for a moderator. `rejected`: not a possible result, or refused by one.
    ResultStatus { Accepted = "accepted", Unranked = "unranked", Held = "held", Rejected = "rejected" }
    /// What a player's game or launcher says it is doing.
    Activity { Launcher = "launcher", Menu = "menu", Stage = "stage" }
    /// What friends see of it. `online`: only the launcher is open.
    FriendState { Offline = "offline", Online = "online", Playing = "playing" }
    SaveSource { Upload = "upload", Restore = "restore", ConflictResolution = "conflict_resolution" }
}

// ---- envelope ----

response! {
    /// Every error has this body. `code` is stable and meant for programs; `message` is English.
    ErrorBody { code: String, message: String, #[serde(default, skip_serializing_if = "BTreeMap::is_empty")] fields: BTreeMap<String, String> }
    Message { message: String }
    PageInfo { page: u64, per_page: u64, total: u64 }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[cfg_attr(feature = "openapi", derive(utoipa::ToSchema))]
pub struct Page<T> {
    pub items: Vec<T>,
    pub page: PageInfo,
}

// ---- auth ----

request! {
    /// The device a session is opened from. `install_id` is random, made by the launcher.
    DeviceInfo { install_id: Uuid, name: String, platform: Platform, launcher_version: String }
    RegisterRequest { username: String, email: String, password: String }
    LoginRequest { /// Username or e-mail.
        login: String, password: String, device: DeviceInfo }
    RefreshRequest { refresh_token: String }
    EmailRequest { email: String }
    CodeRequest { code: String }
    ResetPasswordRequest { email: String, code: String, new_password: String }
    ChangePasswordRequest { current_password: String, new_password: String }
    ChangeEmailRequest { current_password: String, new_email: String }
    DeleteAccountRequest { password: String }
}
response! {
    TokenPair { access_token: String, access_expires_at: DateTime<Utc>, refresh_token: String, refresh_expires_at: DateTime<Utc> }
    LoginResponse { tokens: TokenPair, user: Me }
    Me {
        id: Uuid, username: String, email: String, email_verified: bool, role: Role,
        profile: ProfileSettings, created_at: DateTime<Utc>,
    }
    LoginEvent { at: DateTime<Utc>, success: bool, platform: Option<Platform>, device_name: Option<String> }
}

// ---- profiles, devices ----

request! {
    ProfileSettings {
        display_name: String, bio: String, visibility: Visibility,
        show_achievements: bool, show_progress: bool,
    }
    RenameDeviceRequest { name: String }
}
response! {
    /// Fields the owner chose not to show are null.
    PublicProfile {
        username: String, display_name: String, is_private: bool, bio: Option<String>, member_since: Option<DateTime<Utc>>,
        achievements: Option<Vec<UnlockedAchievement>>, progress: Option<PublicProgress>,
    }
    PublicProgress { acts_recorded: u32, act_count: u32, emeralds: u32, total_score: u64, updated_at: DateTime<Utc> }
    Author { username: String, display_name: String }
    Device {
        id: Uuid, name: String, platform: Platform, launcher_version: String,
        linked_at: DateTime<Utc>, last_seen_at: DateTime<Utc>, signed_in: bool, current: bool,
    }
}

// ---- saves ----

request! {
    /// `base_revision` is the revision this device last synced (null when it never did).
    /// If the account has moved on, the server answers 409 with a [`SaveConflict`] and stores nothing.
    UploadSaveRequest {
        base_revision: Option<i64>,
        /// SDATA000.DAT, base64.
        sdata: String,
        /// PARAM.SFO, base64.
        param_sfo: Option<String>,
        /// Set when the player looked at both sides and chose this one.
        #[serde(default)] resolves_conflict: bool,
    }
    RestoreSaveRequest { base_revision: i64 }
}
response! {
    SaveVersion {
        revision: i64, sha256: String, size: u32, source: SaveSource, summary: SaveSummary,
        /// Server clock. Device clocks are never used to order saves.
        created_at: DateTime<Utc>,
        device_name: Option<String>, platform: Option<Platform>, based_on: Option<i64>,
    }
    SaveHead { head: Option<SaveVersion> }
    /// One of the games a player has in progress. Achievements, rankings and the progress others
    /// see belong to the account, whichever game they were made in.
    SaveSlot { slot: u8, head: SaveVersion }
    SaveSlots { slots: Vec<SaveSlot>, limit: u8 }
    SaveContent { version: SaveVersion, sdata: String, param_sfo: Option<String> }
    SaveConflict { code: String, message: String, remote: SaveVersion }
}

/// Games in progress an account can have, numbered from 0.
pub const SAVE_SLOTS: u8 = 5;

// ---- achievements ----

request! {
    UnlockClaim { id: u32, /// Time recorded by the runtime, Unix seconds.
        unlocked_at: i64 }
    SyncAchievementsRequest { unlocks: Vec<UnlockClaim> }
}
response! {
    UnlockedAchievement { id: u32, grade: String, unlocked_at: DateTime<Utc>, evidence: UnlockEvidence, #[serde(default)] server_verified: bool }
    Achievement {
        id: u32, grade: String, unlocked: bool, unlocked_at: Option<DateTime<Utc>>,
        /// When the server first learned of it.
        recorded_at: Option<DateTime<Utc>>,
        evidence: Option<UnlockEvidence>,
        /// The server itself saw the condition met. Only "Contender" can be: its condition is
        /// to register results here.
        #[serde(default)] server_verified: bool,
        progress: Option<u32>, target: Option<u32>,
    }
    AchievementList { set_id: String, unlocked: u32, total: u32, achievements: Vec<Achievement> }
    GameStats {
        lives: u32, enemies_defeated: u32, emeralds: u32, acts_recorded: u32, act_count: u32,
        total_score: u64, save_versions: u64, achievements_unlocked: u32, updated_at: Option<DateTime<Utc>>,
    }
}

// ---- rankings ----

request! {
    /// How the game adds up the score of an act.
    ScoreParts { base: u32, /// 100 for each ring.
        ring_bonus: u32, time_bonus: u32 }
    /// One result of one stage. The boards it counts for follow from it; see [`crate::rankings`].
    StageResult {
        /// Made by the client, once per result: sending it again changes nothing.
        id: Uuid,
        /// 0 to 16: acts. 17 to 23: special stages.
        stage: u8,
        source: ResultSource, metric: Metric,
        /// Points, or frames at 60 per second.
        value: u32,
        super_sonic: bool,
        /// Length of the act in frames, when the result is a score.
        #[serde(default)] time_frames: Option<u32>,
        /// For the score of an act sent as it ended; has to add up to `value`.
        #[serde(default)] parts: Option<ScoreParts>,
        /// Added moves used in the act: 1 Drop Dash, 2 Peel Out.
        #[serde(default)] abilities: u8,
        /// The small number the game stores beside a record and shows as an icon.
        #[serde(default)] tag: u8,
        /// Device clock, Unix milliseconds. Shown to players; never decides a position.
        achieved_at: i64,
        #[serde(default)] game_version: String,
    }
    SubmitResultsRequest { results: Vec<StageResult> }
    ReviewResultRequest { accept: bool, reason: String }
}
response! {
    ResultOutcome {
        id: Uuid, status: ResultStatus,
        /// Why it is held or rejected, as a stable code.
        reason: Option<String>,
        /// This result was already registered.
        duplicate: bool,
        personal_best: bool, world_record: bool,
        /// Position on the stage's board after this result, when it is ranked there.
        rank: Option<u64>,
    }
    SubmitResultsResponse {
        /// In the order they were sent.
        results: Vec<ResultOutcome>,
        /// Achievements the server confirmed with this request.
        unlocked: Vec<u32>,
    }
    BoardInfo {
        board: u16,
        /// Null for the total over all stages.
        stage: Option<u8>,
        metric: Metric, form: RecordForm, lower_is_better: bool, players: u64,
    }
    RankingEntry {
        /// Place in the list, without repetition.
        position: u64,
        /// Equal results share it.
        rank: u64,
        username: String, display_name: String, value: u64, super_sonic: bool, tag: u8,
        achieved_at: DateTime<Utc>, mine: bool,
    }
    Ranking {
        board: BoardInfo, start: u64, entries: Vec<RankingEntry>,
        /// The signed-in player's own entry, wherever it is.
        mine: Option<RankingEntry>,
    }
    PersonalRecord { board: BoardInfo, rank: u64, value: u64, super_sonic: bool, achieved_at: DateTime<Utc> }
    PlayerRankings {
        username: String, display_name: String,
        /// Sum of the best scores.
        total: Option<PersonalRecord>, records: Vec<PersonalRecord>,
    }
    ResultRecord {
        id: Uuid, stage: u8, metric: Metric, value: u32, super_sonic: bool, abilities: u8,
        source: ResultSource, status: ResultStatus, reason: Option<String>,
        personal_best: bool, world_record: bool,
        achieved_at: DateTime<Utc>, received_at: DateTime<Utc>,
    }
    AdminResult { user_id: Uuid, player: Author, result: ResultRecord, game_version: String, time_frames: Option<u32>, parts: Option<ScoreParts> }
}

// ---- friends ----

/// Friends an account can have: as many as the game reads for its own Friends ranking.
pub const MAX_FRIENDS: u64 = 100;
/// Seconds after the last sign of life in which a player still counts as there.
pub const PRESENCE_TTL: i64 = 150;

request! {
    FriendRequest { username: String }
    /// What accepted friends may see, and who may ask to be one. Nobody else sees any of it.
    FriendSettings {
        /// False: always shown as offline, and nothing is kept on the server.
        show_status: bool,
        show_stage: bool, show_time: bool, show_last_seen: bool,
        allow_requests: bool,
    }
    PresenceUpdate {
        activity: Activity,
        /// 0 to 16: acts. 17 to 23: special stages. Only with the activity `stage`.
        #[serde(default)] stage: Option<u8>,
        /// How long the player has been there.
        #[serde(default)] seconds: u32,
    }
}
response! {
    /// Durations, not times: the clocks of two devices do not have to agree.
    Friend {
        player: Author, friends_since: DateTime<Utc>, state: FriendState,
        /// In the game, but in no stage.
        in_menu: bool,
        stage: Option<u8>, stage_seconds: Option<u64>, last_seen_seconds: Option<u64>,
    }
    PendingFriend { player: Author, created_at: DateTime<Utc> }
    FriendList {
        friends: Vec<Friend>, incoming: Vec<PendingFriend>, outgoing: Vec<PendingFriend>,
        blocked: Vec<Author>, settings: FriendSettings, limit: u64,
    }
    /// `accepted`: you are friends now, because the other player had already asked.
    FriendRequestAnswer { accepted: bool }
    /// `shared` is false when nobody can see it: no friends, or turned off. Nothing was kept then.
    PresenceAnswer { shared: bool }
}

// ---- reviews, comments ----

request! {
    PutReviewRequest { stars: i16, comment: Option<String> }
    CreateCommentRequest { body: String, parent_id: Option<Uuid> }
    EditCommentRequest { body: String }
    ReactRequest { kind: ReactionKind }
    FlagRequest { reason: FlagReason, details: Option<String> }
}
response! {
    Review {
        id: Uuid, author: Author, stars: i16, comment: Option<String>, status: ContentStatus,
        created_at: DateTime<Utc>, updated_at: DateTime<Utc>, mine: bool,
    }
    /// `distribution[0]` counts one-star reviews.
    ReviewStats { average: Option<f64>, total: u64, distribution: [u64; 5] }
    Comment {
        id: Uuid, parent_id: Option<Uuid>,
        /// Null once the author deleted the account.
        author: Option<Author>,
        /// Null when the comment was removed or hidden; the thread keeps its shape.
        body: Option<String>, status: ContentStatus, created_at: DateTime<Utc>, edited_at: Option<DateTime<Utc>>,
        likes: u64, dislikes: u64, replies: u64, my_reaction: Option<ReactionKind>, mine: bool,
    }
}

// ---- reports ----

request! {
    /// Proof that the player saw the notice. Without it the report is refused.
    ReportConsent { accepted: bool, policy_version: u32 }
    /// Technical data that every report needs to be useful. `details` holds the
    /// platform-specific values; only the keys in [`HARDWARE_KEYS`] are accepted.
    TechnicalInfo {
        platform: Platform, os_version: String, arch: String, game_version: String,
        launcher_version: String, details: BTreeMap<String, String>,
    }
    LogAttachment { name: String, content: String }
    CreateReportRequest {
        title: String, description: String, category: ReportCategory, severity: Severity,
        /// Random per installation; unrelated to hardware identifiers.
        install_id: Uuid,
        consent: ReportConsent, technical: TechnicalInfo,
        #[serde(default)] logs: Vec<LogAttachment>,
    }
    DeleteReportRequest { deletion_code: String }
}
pub const HARDWARE_KEYS: &[&str] = &[
    "manufacturer",
    "model",
    "soc",
    "gpu",
    "gpu_driver",
    "graphics_api",
    "graphics_backend",
    "vulkan_version",
    "vulkan_extensions",
    "graphics_status",
    "cpu",
    "cpu_cores",
    "ram_mb",
    "resolution",
    "kernel",
    "distribution",
    "os_build",
    "audio",
    "runtime_version",
    "runtime_build",
    "performance",
    "last_exit_code",
    "startup",
];
pub const MAX_LOGS: usize = 4;
pub const MAX_LOG_BYTES: usize = 256 * 1024;
pub const MAX_DETAIL_BYTES: usize = 4000;

response! {
    ReportCreated {
        id: Uuid, expires_at: DateTime<Utc>,
        /// Shown once. Deletes the report without an account.
        deletion_code: String,
    }
    ReportSummary {
        id: Uuid, title: String, category: ReportCategory, severity: Severity, status: ReportStatus,
        created_at: DateTime<Utc>, updated_at: DateTime<Utc>, expires_at: DateTime<Utc>,
    }
    ReportAttachment { id: Uuid, name: String, size: i64 }
    ReportDetail {
        summary: ReportSummary, description: String, install_id: Uuid, technical: TechnicalInfo,
        attachments: Vec<ReportAttachment>, reporter: Option<Author>,
    }
}

// ---- notifications, announcements, versions ----

response! {
    /// `title` and `body` are English. A client that knows the kind words it itself from
    /// `subject` and `detail`: comment_reply (username, excerpt), moderation (comment or review,
    /// reason), sync_conflict and account (device name), report (title, report status).
    Notification {
        id: Uuid, kind: NotificationKind, title: String, body: String,
        subject: Option<String>, detail: Option<String>,
        created_at: DateTime<Utc>, read: bool,
    }
    UnreadCount { unread: u64 }
    Announcement { id: Uuid, kind: AnnouncementKind, title: String, body: String, published_at: DateTime<Utc> }
    GameInfo { slug: String, title: String, versions: Vec<GameVersion> }
}
request! {
    AnnouncementRequest { kind: AnnouncementKind, title: String, body: String }
    GameVersion {
        version: String, platform: Platform, notes: String, released_at: DateTime<Utc>,
        /// False once withdrawn.
        available: bool,
    }
}

// ---- administration ----

request! {
    SuspendRequest { reason: String }
    SetRoleRequest { role: Role }
    ModerateRequest { status: ContentStatus, reason: String }
    ReportStatusRequest { status: ReportStatus }
}
response! {
    AdminUser {
        id: Uuid, username: String, email: String, email_verified: bool, role: Role, status: AccountStatus,
        created_at: DateTime<Utc>, suspended_reason: Option<String>,
    }
    /// The moderator's view: the text stays readable whatever the status.
    ModeratedComment { id: Uuid, author: Option<Author>, body: String, status: ContentStatus, created_at: DateTime<Utc>, flags: u64 }
    AuditEntry { at: DateTime<Utc>, actor: Option<String>, action: String, target: String, detail: Option<String> }
    Metrics {
        users: u64, verified_users: u64, suspended_users: u64, active_sessions: u64, devices: u64,
        save_versions: u64, reviews: u64, comments: u64, comments_waiting: u64,
        open_reports: u64,
    }
}

impl Default for FriendSettings {
    fn default() -> Self {
        Self {
            show_status: true,
            show_stage: true,
            show_time: true,
            show_last_seen: true,
            allow_requests: true,
        }
    }
}
