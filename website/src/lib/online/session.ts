import "server-only";
import { createHash, randomUUID } from "node:crypto";
import type { NextRequest, NextResponse } from "next/server";
import { siteUrl } from "../config";
import { call } from "./upstream";
import type { TokenPair } from "./types";

/**
 * The browser holds the API's two tokens in cookies that scripts cannot read. Only route handlers
 * see them. There is no session store here: the API stays the only owner of accounts and sessions.
 */
const secure = () => siteUrl().startsWith("https://");
const name = (n: string) => (secure() ? `__Host-${n}` : n);
const ACCESS = "s4_access";
const REFRESH = "s4_refresh";
const DEVICE = "s4_device";
/** Readable by scripts and worth nothing: it only spares anonymous visitors a request. */
export const HINT = "s4_signed_in";

const base = () => ({ path: "/", sameSite: "lax" as const, secure: secure() });

export function setTokens(res: NextResponse, t: TokenPair) {
  // A little early, so a token does not expire on its way to the API.
  const access = new Date(Date.parse(t.access_expires_at) - 30_000);
  const refresh = new Date(t.refresh_expires_at);
  res.cookies.set(name(ACCESS), t.access_token, { ...base(), httpOnly: true, expires: access });
  res.cookies.set(name(REFRESH), t.refresh_token, { ...base(), httpOnly: true, expires: refresh });
  res.cookies.set(HINT, "1", { ...base(), expires: refresh });
}
export function clearTokens(res: NextResponse) {
  for (const n of [name(ACCESS), name(REFRESH)]) res.cookies.set(n, "", { ...base(), httpOnly: true, maxAge: 0 });
  res.cookies.set(HINT, "", { ...base(), maxAge: 0 });
}
export const readTokens = (req: NextRequest) => ({
  access: req.cookies.get(name(ACCESS))?.value,
  refresh: req.cookies.get(name(REFRESH))?.value,
});

const UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;
/** One id per browser, so signing in again does not add a device to the account. */
export function deviceId(req: NextRequest): string {
  const v = req.cookies.get(name(DEVICE))?.value ?? "";
  return UUID.test(v) ? v : randomUUID();
}
export function setDevice(res: NextResponse, id: string) {
  res.cookies.set(name(DEVICE), id, { ...base(), httpOnly: true, maxAge: 63072000 });
}

type Refreshed = { ok: true; tokens: TokenPair } | { ok: false; ended: boolean };

// A refresh token works once and using it twice ends the session, so requests that arrive
// together, or a moment later with the old cookie, share one renewal. Kept in this process:
// run a single process of the site (docs/DEPLOYMENT.md).
const store = globalThis as unknown as { s4Renewals?: Map<string, Promise<Refreshed>> };
const renewals = (store.s4Renewals ??= new Map());

export function renew(refresh: string, ip: string | null): Promise<Refreshed> {
  const key = createHash("sha256").update(refresh).digest("hex");
  const running = renewals.get(key);
  if (running) return running;
  const job = (async (): Promise<Refreshed> => {
    const r = await call("/auth/refresh", { method: "POST", body: JSON.stringify({ refresh_token: refresh }), ip });
    if (r.status === 200) return { ok: true, tokens: r.body as TokenPair };
    // 401: used or expired. 403: suspended. Anything else may work later.
    return { ok: false, ended: r.status === 401 || r.status === 403 };
  })();
  renewals.set(key, job);
  void job.then((r) => {
    const forget = () => renewals.delete(key);
    if (r.ok) setTimeout(forget, 60_000).unref();
    else forget();
  });
  return job;
}

/** Browsers send Origin with every request that changes something; another site's is refused. */
export function sameOrigin(req: NextRequest): boolean {
  const origin = req.headers.get("origin");
  if (!origin) return false;
  try {
    return new URL(origin).origin === new URL(siteUrl()).origin;
  } catch {
    return false;
  }
}

/** What the player sees in the list of devices. At most 40 characters. */
export function describeBrowser(ua: string): { platform: "windows" | "linux" | "android"; name: string } {
  const browser = /Edg\//.test(ua) ? "Edge" : /OPR\//.test(ua) ? "Opera" : /Firefox\/|FxiOS/.test(ua) ? "Firefox"
    : /Chrome\/|CriOS/.test(ua) ? "Chrome" : /Safari\//.test(ua) ? "Safari" : "browser";
  const [system, platform] = /Windows/.test(ua) ? (["Windows", "windows"] as const)
    : /Android/.test(ua) ? (["Android", "android"] as const)
    : /iPhone|iPad/.test(ua) ? (["iOS", "linux"] as const)
    : /Mac OS X/.test(ua) ? (["macOS", "linux"] as const)
    : (["Linux", "linux"] as const);
  // The API knows windows, linux and android only; the name says what the device really is.
  return { platform, name: `Website (${browser}, ${system})` };
}
