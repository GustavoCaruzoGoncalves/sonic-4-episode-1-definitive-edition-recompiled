import "server-only";
import { isIP } from "node:net";

const base = () => (process.env.API_BASE_URL || "").replace(/\/$/, "");
export const apiConfigured = () => base() !== "";
const forwards = () => process.env.API_FORWARD_CLIENT_IP === "true";

/** The visitor's address as the proxy in front of this site gave it; never the browser's own claim. */
export function clientIp(headers: Headers): string | null {
  const ip = headers.get("x-real-ip")?.trim() ?? "";
  return isIP(ip) ? ip : null;
}

export interface Upstream { status: number; body: unknown; retryAfter: string | null }

/** Headers the API expects from its own proxy, when this site reaches it on the loopback address. */
export function proxyHeaders(ip: string | null): Record<string, string> {
  return forwards() ? { "X-Forwarded-Proto": "https", "X-Forwarded-For": ip ?? "127.0.0.1" } : {};
}

export const unavailable: Upstream = {
  status: 503,
  body: { code: "server_unavailable", message: "the online server did not answer" },
  retryAfter: null,
};

/** One call to the online API. Never throws: a server that does not answer is a 503. */
export async function call(
  path: string,
  o: { method?: string; body?: string; token?: string; ip: string | null },
): Promise<Upstream> {
  if (!apiConfigured()) return unavailable;
  const headers: Record<string, string> = { Accept: "application/json", ...proxyHeaders(o.ip) };
  if (o.token) headers.Authorization = `Bearer ${o.token}`;
  if (o.body !== undefined) headers["Content-Type"] = "application/json";
  try {
    const res = await fetch(`${base()}/api/v1${path}`, {
      method: o.method ?? "GET",
      headers,
      body: o.body,
      cache: "no-store",
      redirect: "error",
      signal: AbortSignal.timeout(15000),
    });
    const text = await res.text();
    let body: unknown = null;
    if (text) {
      try {
        body = JSON.parse(text);
      } catch {
        return unavailable; // an error page of the proxy, not the API
      }
    }
    return { status: res.status, body, retryAfter: res.headers.get("retry-after") };
  } catch (e) {
    console.error(`[online] ${o.method ?? "GET"} ${path.split("?")[0]}:`, e instanceof Error ? e.message : e);
    return unavailable;
  }
}

/** Public data for server-rendered pages: the same for everyone, so it can be cached. */
export async function readPublic<T>(path: string, seconds = 60): Promise<T | null> {
  if (!apiConfigured()) return null;
  try {
    const res = await fetch(`${base()}/api/v1${path}`, {
      headers: { Accept: "application/json", ...proxyHeaders(null) },
      next: { revalidate: seconds },
      signal: AbortSignal.timeout(6000),
    });
    return res.ok ? ((await res.json()) as T) : null;
  } catch {
    return null;
  }
}
