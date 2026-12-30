/** The parts of the API's contract this site uses (server/contracts/src/api.rs, /api/v1). */
export interface ErrorBody { code: string; message: string; fields?: Record<string, string> }
export interface Page<T> { items: T[]; page: { page: number; per_page: number; total: number } }
export interface Author { username: string; display_name: string }
export type Platform = "windows" | "linux" | "android";
export interface ProfileSettings {
  display_name: string; bio: string; visibility: "public" | "private";
  show_achievements: boolean; show_progress: boolean;
}
export interface Me {
  id: string; username: string; email: string; email_verified: boolean;
  role: "user" | "moderator" | "admin"; profile: ProfileSettings; created_at: string;
}
export interface TokenPair {
  access_token: string; access_expires_at: string; refresh_token: string; refresh_expires_at: string;
}
export interface UnlockedAchievement { id: number; grade: string; unlocked_at: string; server_verified: boolean }
export interface PublicProfile {
  username: string; display_name: string; is_private: boolean; bio: string | null; member_since: string | null;
  achievements: UnlockedAchievement[] | null;
  progress: { acts_recorded: number; act_count: number; emeralds: number; total_score: number; updated_at: string } | null;
}
export interface Device {
  id: string; name: string; platform: Platform; launcher_version: string;
  linked_at: string; last_seen_at: string; signed_in: boolean; current: boolean;
}
export interface LoginEvent { at: string; success: boolean; platform: Platform | null; device_name: string | null }
export interface Achievement {
  id: number; grade: "bronze" | "silver" | "gold"; unlocked: boolean; unlocked_at: string | null;
  server_verified: boolean; progress: number | null; target: number | null;
}
export interface AchievementList { unlocked: number; total: number; achievements: Achievement[] }
export interface GameStats {
  lives: number; enemies_defeated: number; emeralds: number; acts_recorded: number; act_count: number;
  total_score: number; save_versions: number; achievements_unlocked: number; updated_at: string | null;
}
export interface SaveVersion {
  revision: number; size: number; source: "upload" | "restore" | "conflict_resolution"; created_at: string;
  device_name: string | null; platform: Platform | null;
}
export interface BoardInfo {
  board: number; stage: number | null; metric: "time" | "score"; form: "any" | "sonic" | "super";
  lower_is_better: boolean; players: number;
}
export interface RankingEntry {
  position: number; rank: number; username: string; display_name: string; value: number;
  super_sonic: boolean; achieved_at: string; mine: boolean;
}
export interface Ranking { board: BoardInfo; start: number; entries: RankingEntry[]; mine: RankingEntry | null }
export interface PersonalRecord { board: BoardInfo; rank: number; value: number; super_sonic: boolean; achieved_at: string }
export interface PlayerRankings { username: string; display_name: string; total: PersonalRecord | null; records: PersonalRecord[] }
export interface Friend {
  player: Author; friends_since: string; state: "offline" | "online" | "playing"; in_menu: boolean;
  stage: number | null; stage_seconds: number | null; last_seen_seconds: number | null;
}
export interface PendingFriend { player: Author; created_at: string }
export interface FriendSettings {
  show_status: boolean; show_stage: boolean; show_time: boolean; show_last_seen: boolean; allow_requests: boolean;
}
export interface FriendList {
  friends: Friend[]; incoming: PendingFriend[]; outgoing: PendingFriend[]; blocked: Author[];
  settings: FriendSettings; limit: number;
}
export type ContentStatus = "published" | "in_review" | "hidden" | "removed";
export interface Review {
  id: string; author: Author; stars: number; comment: string | null; status: ContentStatus;
  created_at: string; updated_at: string; mine: boolean;
}
export interface ReviewStats { average: number | null; total: number; distribution: number[] }
export interface Comment {
  id: string; parent_id: string | null; author: Author | null; body: string | null; status: ContentStatus;
  created_at: string; edited_at: string | null; likes: number; dislikes: number; replies: number;
  my_reaction: "like" | "dislike" | null; mine: boolean;
}
export interface Notification {
  id: string; kind: string; title: string; body: string; subject: string | null; detail: string | null;
  created_at: string; read: boolean;
}
export interface Announcement { id: string; kind: string; title: string; body: string; published_at: string }
