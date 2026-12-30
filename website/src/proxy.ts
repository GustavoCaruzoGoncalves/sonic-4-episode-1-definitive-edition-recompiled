import { NextResponse, type NextRequest } from "next/server";
import { isLang, LANG_COOKIE, langOf, preferred, type Lang } from "@/lib/i18n";

/**
 * English lives at the root: /download is served by /en/download, and /en/... redirects to it.
 * An address without a language opens in the one chosen in the menu, or else in the one the
 * browser asks for, which follows the system. An address with a language is always respected.
 */
const MARK = "x-s4-rewritten";
export function proxy(request: NextRequest) {
  // Behind another proxy the names differ and Next.js sends a rewritten request through here again.
  if (request.headers.has(MARK)) return NextResponse.next();
  const url = request.nextUrl.clone();
  const { pathname } = url;
  const first = pathname.split("/")[1] ?? "";
  const named = isLang(first) ? first : /^(pt|zh)$|^[a-z]{2}-[a-z]{2,4}$/i.test(first) ? langOf(first) : undefined;
  const rest = named ? pathname.slice(first.length + 1) : pathname === "/" ? "" : pathname;
  const go = (lang: Lang, status: 307 | 308) => {
    url.pathname = lang === "en" ? rest || "/" : `/${lang}${rest}`;
    return NextResponse.redirect(url, status);
  };

  // The language menu: remember the choice and show the clean address.
  const chosen = url.searchParams.get("lang");
  if (chosen && isLang(chosen)) {
    url.searchParams.delete("lang");
    const answer = go(chosen, 307);
    answer.cookies.set(LANG_COOKIE, chosen, { path: "/", maxAge: 365 * 86400, sameSite: "lax", httpOnly: true, secure: request.headers.get("x-forwarded-proto") === "https" || url.protocol === "https:" });
    return answer;
  }
  if (named) return named === first && named !== "en" ? NextResponse.next() : go(named, 308);

  const saved = request.cookies.get(LANG_COOKIE)?.value ?? "";
  const wanted = isLang(saved) ? saved : preferred(request.headers.get("accept-language"));
  if (wanted && wanted !== "en" && !request.headers.has("rsc")) {
    const answer = go(wanted, 307);
    answer.headers.set("Vary", "Accept-Language, Cookie");
    answer.headers.set("Cache-Control", "no-store");
    return answer;
  }
  url.pathname = `/en${rest}`;
  const headers = new Headers(request.headers);
  headers.set(MARK, "1");
  const answer = NextResponse.rewrite(url, { request: { headers } });
  answer.headers.append("Vary", "Accept-Language, Cookie");
  return answer;
}

export const config = {
  matcher: ["/((?!api|_next|media|.*\\.[a-z0-9]+$).*)"],
};
