import { NextResponse, type NextRequest } from "next/server";
import { clearTokens, describeBrowser, deviceId, readTokens, renew, sameOrigin, setDevice, setTokens } from "@/lib/online/session";
import { call, clientIp } from "@/lib/online/upstream";
import type { Me, TokenPair } from "@/lib/online/types";

export const dynamic = "force-dynamic";
const headers = { "Cache-Control": "private, no-store" };
const refuse = (status: number, code: string, message: string) =>
  NextResponse.json({ code, message }, { status, headers });

/** Signs in with the account of the game. The tokens stay in cookies scripts cannot read. */
export async function POST(req: NextRequest) {
  if (!sameOrigin(req)) return refuse(403, "wrong_origin", "this request did not come from this site");
  const input = (await req.json().catch(() => null)) as { login?: unknown; password?: unknown } | null;
  if (typeof input?.login !== "string" || typeof input.password !== "string" || input.password.length > 1024)
    return refuse(400, "invalid_json", "login and password are required");
  const install_id = deviceId(req);
  const { platform, name } = describeBrowser(req.headers.get("user-agent") ?? "");
  const r = await call("/auth/login", {
    method: "POST",
    ip: clientIp(req.headers),
    body: JSON.stringify({
      login: input.login.trim(),
      password: input.password,
      device: { install_id, name, platform, launcher_version: "website" },
    }),
  });
  if (r.status !== 200) {
    const res = NextResponse.json(r.body, { status: r.status, headers });
    if (r.retryAfter) res.headers.set("Retry-After", r.retryAfter);
    return res;
  }
  const { tokens, user } = r.body as { tokens: TokenPair; user: Me };
  const res = NextResponse.json(user, { headers });
  setTokens(res, tokens);
  setDevice(res, install_id);
  return res;
}

/** Signs out here even when the API cannot be reached. */
export async function DELETE(req: NextRequest) {
  if (!sameOrigin(req)) return refuse(403, "wrong_origin", "this request did not come from this site");
  const ip = clientIp(req.headers);
  const { access, refresh } = readTokens(req);
  let token = access;
  if (!token && refresh) {
    const r = await renew(refresh, ip);
    if (r.ok) token = r.tokens.access_token;
  }
  if (token) await call("/auth/logout", { method: "POST", token, ip });
  const res = new NextResponse(null, { status: 204, headers });
  clearTokens(res);
  return res;
}
