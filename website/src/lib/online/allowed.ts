/** What the browser may ask of the API through this site. Everything else is a 404. */
const G = "sonic4-ep1";
const NAME = "[A-Za-z0-9_-]{1,20}";
const ID = "[0-9a-f-]{36}";

const RULES: [methods: string, path: string][] = [
  // Account
  ["POST", "auth/register"],
  ["POST", "auth/password/(forgot|reset|change)"],
  ["POST", "auth/email/(resend|verify|change|change/confirm)"],
  ["GET DELETE", "users/me"],
  ["GET", "users/me/logins"],
  ["PUT", "profiles/me"],
  ["GET", `profiles/${NAME}`],
  ["GET", "devices"],
  ["POST", "devices/sign-out-others"],
  ["PATCH DELETE", `devices/${ID}`],
  ["POST", `devices/${ID}/sign-out`],
  // Friends
  ["GET", "friends"],
  ["POST", "friends/requests"],
  ["POST", `friends/requests/${NAME}/accept`],
  ["DELETE", `friends/requests/${NAME}`],
  ["DELETE", `friends/by-name/${NAME}`],
  ["PUT DELETE", `friends/blocks/${NAME}`],
  ["PUT", "friends/settings"],
  // Game: reading only. Results, unlocks and saves come from the game itself.
  ["GET", `achievements/${G}`],
  ["GET", `game/${G}/stats`],
  ["GET", `saves/${G}/versions`],
  ["GET", `rankings/${G}/(mine|mine/history)`],
  ["GET", `rankings/${G}/boards/\\d{1,3}`],
  ["GET", `rankings/${G}/players/${NAME}`],
  // Community
  ["GET", `reviews/${G}`],
  ["GET", `reviews/${G}/stats`],
  ["GET PUT DELETE", `reviews/${G}/mine`],
  ["GET POST", `comments/${G}`],
  ["GET", `comments/${G}/${ID}/replies`],
  ["PATCH DELETE", `comments/by-id/${ID}`],
  ["PUT DELETE", `comments/by-id/${ID}/reaction`],
  ["POST", `comments/by-id/${ID}/flag`],
  // Messages
  ["GET", "announcements"],
  ["GET", "notifications"],
  ["GET", "notifications/unread-count"],
  ["POST", `notifications/(read-all|${ID}/read)`],
];
const compiled = RULES.map(([m, p]) => [new Set(m.split(" ")), new RegExp(`^${p}$`)] as const);

export const allowed = (method: string, path: string) =>
  compiled.some(([methods, re]) => methods.has(method) && re.test(path));

const QUERY = new Set(["page", "per_page", "sort", "stars", "with_comment", "start", "count"]);
export function cleanQuery(params: URLSearchParams): string {
  const out = new URLSearchParams();
  for (const [k, v] of params) if (QUERY.has(k) && /^[a-z0-9_]{1,12}$/.test(v)) out.set(k, v);
  const s = out.toString();
  return s ? `?${s}` : "";
}
