import { NextResponse, type NextRequest } from "next/server";
import { allowed, cleanQuery } from "@/lib/online/allowed";
import { clearTokens, readTokens, renew, sameOrigin, setTokens } from "@/lib/online/session";
import { call, clientIp, unavailable, type Upstream } from "@/lib/online/upstream";
import type { TokenPair } from "@/lib/online/types";

export const dynamic = "force-dynamic";
const MAX_BODY = 32 * 1024;

function answer(r: Upstream) {
  const headers: Record<string, string> = { "Cache-Control": "private, no-store" };
  if (r.retryAfter) headers["Retry-After"] = r.retryAfter;
  if (r.status === 204) return new NextResponse(null, { status: 204, headers });
  return NextResponse.json(r.body, { status: r.status, headers });
}
const refuse = (status: number, code: string, message: string) =>
  answer({ status, body: { code, message }, retryAfter: null });

async function handle(req: NextRequest, ctx: { params: Promise<{ path: string[] }> }) {
  const path = (await ctx.params).path.join("/");
  const { method } = req;
  if (!allowed(method, path)) return refuse(404, "not_found", "the resource does not exist");
  let body: string | undefined;
  if (method !== "GET") {
    if (!sameOrigin(req)) return refuse(403, "wrong_origin", "this request did not come from this site");
    const text = await req.text();
    if (text.length > MAX_BODY) return refuse(413, "too_large", "the request is too large");
    if (text) {
      if (!req.headers.get("content-type")?.startsWith("application/json"))
        return refuse(415, "invalid_json", "send JSON");
      body = text;
    }
  }

  const ip = clientIp(req.headers);
  const { access, refresh } = readTokens(req);
  let token = access;
  let renewed: TokenPair | undefined;
  const ended = () => {
    const res = refuse(401, "session_ended", "sign in again");
    clearTokens(res);
    return res;
  };
  const tryRenew = async () => {
    const r = await renew(refresh!, ip);
    if (r.ok) {
      renewed = r.tokens;
      token = r.tokens.access_token;
    }
    return r;
  };

  if (!token && refresh) {
    const r = await tryRenew();
    if (!r.ok) return r.ended ? ended() : answer(unavailable);
  }
  const send = () => call(`/${path}${cleanQuery(req.nextUrl.searchParams)}`, { method, body, token, ip });
  let result = await send();
  const code = () => (result.body as { code?: string } | null)?.code;
  if (result.status === 401 && code() === "invalid_token" && token) {
    if (renewed || !refresh) return ended();
    const r = await tryRenew();
    if (!r.ok) return r.ended ? ended() : answer(unavailable);
    result = await send();
    if (result.status === 401 && code() === "invalid_token") return ended();
  }
  const res = answer(result);
  if (renewed) setTokens(res, renewed);
  if (method === "DELETE" && path === "users/me" && result.status === 204) clearTokens(res);
  return res;
}
export { handle as GET, handle as POST, handle as PUT, handle as PATCH, handle as DELETE };
