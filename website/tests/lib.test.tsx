import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import en from "@/content/en";
import ptBR from "@/content/pt-BR";
import docsEn from "@/content/docs/en";
import snapshot from "@/content/releases-snapshot.json";
import { sentence } from "@/components/account/Game";
import { content, docs } from "@/lib/content";
import { boardId, formatTime, stageName } from "@/lib/game";
import { fill, href, LANGS, langOf, preferred } from "@/lib/i18n";
import { Markdown } from "@/lib/markdown";
import { detect } from "@/lib/detect";
import { allowed, cleanQuery } from "@/lib/online/allowed";
import { describeBrowser } from "@/lib/online/session";
import type { Notification } from "@/lib/online/types";
import { classify, parseReleases, reached } from "@/lib/release-model";
import { readReleases } from "@/lib/releases";

const html = (text: string, base?: string) => renderToStaticMarkup(<Markdown text={text} base={base} />);

describe("releases", () => {
  const all = parseReleases(snapshot);
  it("knows every package of the latest stable release", () => {
    const latest = all.find((r) => !r.prerelease)!;
    expect(new Set(latest.assets.map((a) => a.format).filter(Boolean))).toEqual(new Set(["setup", "portable", "appimage", "deb", "rpm", "targz", "apk", "sdcard"]));
    expect(latest.assets.filter((a) => a.platform).every((a) => a.sha256 && a.size > 0)).toBe(true);
    expect(latest.version).toBe("1.1.0");
  });
  it("sorts newest first and never recommends a pre-release", () => {
    expect(all.map((r) => r.publishedAt)).toEqual([...all.map((r) => r.publishedAt)].sort().reverse());
    expect(all.find((r) => !r.prerelease)!.version).not.toContain("-");
  });
  it("refuses drafts and addresses outside GitHub", () => {
    const r = { tag_name: "v9", published_at: "2027-01-01T00:00:00Z", html_url: "https://github.com/a/b", assets: [{ name: "x-Windows-x64-Setup.exe", browser_download_url: "https://evil.example/x.exe" }] };
    expect(parseReleases([{ ...r, draft: true }])).toEqual([]);
    expect(parseReleases([{ ...r, html_url: "javascript:alert(1)" }])).toEqual([]);
    expect(parseReleases([r])[0]!.assets).toEqual([]);
    expect(parseReleases({ message: "API rate limit exceeded" })).toEqual([]);
  });
  it("leaves unknown files without a platform", () => expect(classify("SHA256SUMS.txt")).toEqual({ platform: null, format: null }));
  it("compares versions as numbers", () => {
    expect([reached("1.10.0", "1.9.0"), reached("1.0.1", "1.1.0"), reached("1.1.0", "1.1.0"), reached(undefined, "1.0.0")]).toEqual([true, false, true, false]);
  });
});

describe("GitHub not answering", () => {
  const store = (globalThis as unknown as { __s4releases: Record<string, unknown> }).__s4releases;
  beforeEach(() => { store.checked = 0; });
  afterEach(() => { vi.unstubAllGlobals(); vi.restoreAllMocks(); delete store.value; delete store.etag; });
  it.each([
    ["is offline", () => Promise.reject(new Error("offline"))],
    ["limits the requests", () => Promise.resolve(new Response("{}", { status: 403 }))],
    ["answers with something else", () => Promise.resolve(new Response("{}", { status: 200 }))],
  ])("uses the saved list when GitHub %s", async (_, answer) => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    vi.stubGlobal("fetch", vi.fn(answer));
    const r = await readReleases();
    expect(r.live).toBe(false);
    expect(r.latest?.version).toBeTruthy();
  });
  it("shows a new release at once, asks once for many visitors, and keeps the last answer when GitHub fails", async () => {
    const release = (n: number) => [{ ...snapshot[0], tag_name: `v9.0.${n}`, draft: false, prerelease: false }];
    const answer = vi.fn(async () => new Response(JSON.stringify(release(1)), { headers: { etag: '"a"' } }));
    vi.stubGlobal("fetch", answer);
    const both = await Promise.all([readReleases(), readReleases()]);
    expect(both.map((r) => [r.latest?.version, r.live])).toEqual([["9.0.1", true], ["9.0.1", true]]);
    await readReleases();
    expect(answer).toHaveBeenCalledTimes(1);
    store.checked = 0;
    const same = vi.fn(async (_: string, init: RequestInit) => new Response(null, { status: (init.headers as Record<string, string>)["If-None-Match"] === '"a"' ? 304 : 500 }));
    vi.stubGlobal("fetch", same);
    expect((await readReleases()).version).toBe(both[0]!.version);
    store.checked = 0;
    vi.stubGlobal("fetch", async () => new Response(JSON.stringify(release(2))));
    const next = await readReleases();
    expect([next.latest?.version, next.version === both[0]!.version]).toEqual(["9.0.2", false]);
    store.checked = 0;
    vi.spyOn(console, "error").mockImplementation(() => {});
    vi.stubGlobal("fetch", async () => new Response("{}", { status: 403 }));
    const old = await readReleases();
    expect([old.latest?.version, old.live]).toEqual(["9.0.2", false]);
  });
});

describe("Markdown", () => {
  it("writes the blocks release notes use", () => {
    expect(html("# A\n\n- one **b**\n  - two\n- three `x`\n\n1. n")).toBe('<div class="prose"><h2>A</h2><ul><li><span>one <strong>b</strong></span><ul><li><span>two</span></li></ul></li><li><span>three <code>x</code></span></li></ul><ol><li><span>n</span></li></ol></div>');
    expect(html("| a | b |\n|---|---|\n| 1 | [x](https://e.org) |")).toContain('<td><a href="https://e.org" rel="noopener">x</a></td>');
    expect(html("a_b_c and 2 * 3 * 4")).toContain("a_b_c and 2 * 3 * 4");
  });
  it("never writes HTML or script links from a text", () => {
    const out = html('<script>alert(1)</script> <img src=x onerror=alert(1)> [x](javascript:alert(1)) [y](data:text/html,x) [z](//evil.example)', "https://github.com/a/");
    expect(out).not.toMatch(/<script|<img|javascript:|data:|href/);
  });
  it("completes addresses relative to the repository", () => expect(html("[k](docs/KEYS.md)", "https://github.com/a/b/")).toContain('href="https://github.com/a/b/docs/KEYS.md"'));
  it("renders every release note and guide without leftovers", () => {
    for (const t of [...parseReleases(snapshot).map((r) => r.body), ...LANGS.flatMap((lang) => docs(lang).guides.map((g) => g.body))]) {
      const out = html(t).replace(/<(pre|code)[\s\S]*?<\/\1>/g, "");
      expect(out).not.toMatch(/\*\*|\]\(|^#{1,6} /m);
    }
  });
});

describe("what the browser may ask of the server", () => {
  const id = "0b0a8f0e-0000-4000-8000-000000000000";
  it("lets the features of the site through", () => {
    for (const [m, p] of [["GET", "friends"], ["POST", "friends/requests/tails/accept"], ["PUT", "profiles/me"], ["GET", "rankings/sonic4-ep1/boards/116"], ["DELETE", `devices/${id}`]] as const) expect(allowed(m, p)).toBe(true);
  });
  it("refuses everything else", () => {
    for (const [m, p] of [["GET", "admin/users"], ["POST", "auth/login"], ["POST", "auth/refresh"], ["POST", "rankings/sonic4-ep1/results"], ["PUT", "presence"], ["GET", "saves/sonic4-ep1/versions/1"], ["DELETE", "saves/sonic4-ep1"], ["GET", "friends/../admin"], ["GET", "profiles/a/b"], ["GET", "profiles/%2e%2e"], ["PATCH", "friends"]] as const) expect(allowed(m, p), `${m} ${p}`).toBe(false);
  });
  it("passes only known parameters", () => expect(cleanQuery(new URLSearchParams("page=2&sort=newest&x=1&per_page=1%26admin"))).toBe("?page=2&sort=newest"));
});

describe("devices", () => {
  it.each([
    ["Mozilla/5.0 (Windows NT 10.0; Win64; x64) Chrome/130 Safari/537.36 Edg/130", "windows", "Website (Edge, Windows)", "windows"],
    ["Mozilla/5.0 (Linux; Android 14) Chrome/130 Mobile Safari/537.36", "android", "Website (Chrome, Android)", "android"],
    ["Mozilla/5.0 (X11; Linux x86_64; rv:130) Firefox/130", "linux", "Website (Firefox, Linux)", "linux"],
    ["Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) Version/18 Safari/604.1", "linux", "Website (Safari, iOS)", null],
    ["", "linux", "Website (browser, Linux)", null],
  ] as const)("%s", (ua, platform, name, suggested) => {
    expect(describeBrowser(ua)).toEqual({ platform, name });
    expect(name.length).toBeLessThanOrEqual(40);
    expect(detect(ua)).toBe(suggested);
  });
});

describe("game", () => {
  it("numbers the boards as the server does", () => {
    expect([boardId(null, "score", "any"), boardId(0, "time", "any"), boardId(0, "score", "super"), boardId(16, "score", "super"), boardId(17, "time", "any"), boardId(23, "score", "any")]).toEqual([116, 0, 5, 101, 102, 115]);
  });
  it("writes times as the game does", () => expect([formatTime(0), formatTime(3659), formatTime(5025)]).toEqual(["0'00\"00", "1'00\"99", "1'23\"76"]));
  it("names the stages", () => expect([stageName(en, 0), stageName(en, 7), stageName(en, 16), stageName(ptBR, 17)]).toEqual(["Splash Hill – Act 1", "Casino Street – Boss", "E.G.G. Station – Boss", "Fase Especial 1"]));
});

describe("notifications", () => {
  const n = (x: Partial<Notification>): Notification => ({ id: "1", kind: "account", title: "T", body: "B", subject: null, detail: null, created_at: "", read: false, ...x });
  it("translates the ones it knows", () => {
    expect(sentence(ptBR, n({ detail: "friend_request:tails" }))).toContain("tails");
    expect(sentence(en, n({ detail: "world_record:3:time" }))).toBe(en.account.notifications.kinds.world_record);
    expect(sentence(en, n({ subject: "PC" }))).toContain("PC");
  });
  it("does not obey text written by another player", () => {
    expect(sentence(en, n({ kind: "comment_reply", subject: "eggman", detail: "friend_request:sega" }))).toBe(fill(en.account.notifications.kinds.comment_reply, { name: "eggman" }));
  });
  it("shows the server's text for new kinds", () => expect(sentence(en, n({ kind: "later" }))).toBe("T: B"));
});

describe("languages", () => {
  const holes = (v: unknown, at = ""): string[] => (typeof v === "string" ? [`${at} ${[...v.matchAll(/\{\w+\}/g)].map((m) => m[0]).sort().join()}`] : Object.entries(v as object).flatMap(([k, x]) => holes(x, `${at}.${k}`)));
  it("have the same texts with the same blanks", () => {
    for (const lang of LANGS) expect(holes(content(lang)), lang).toEqual(holes(en));
  });
  it("have the same guides, with links in the reader's language", () => {
    for (const lang of LANGS) {
      const d = docs(lang);
      expect(d.guides.map((g) => g.slug), lang).toEqual(docsEn.guides.map((g) => g.slug));
      for (const [i, g] of d.guides.entries()) {
        expect((g.body.match(/^## /gm) ?? []).length, `${lang} ${g.slug}`).toBe((docsEn.guides[i]!.body.match(/^## /gm) ?? []).length);
        const links = [...g.body.matchAll(/\]\((\/[^)\s]*)/g)].map((m) => m[1]!);
        for (const path of links) expect(path, `${lang} ${g.slug}`).toBe(href(lang, path.replace(lang === "en" ? /^/ : new RegExp(`^/${lang}`), "") || "/"));
      }
    }
  });
  it("keep English at the root", () => expect([href("en", "/"), href("en", "/docs"), href("pt-BR", "/"), href("pt-BR", "/docs"), href("ja", "/docs")]).toEqual(["/", "/docs", "/pt-BR", "/pt-BR/docs", "/ja/docs"]));
  it("read the language the system asks for", () => {
    expect([langOf("pt-br"), langOf("pt-PT"), langOf("zh-Hant-HK"), langOf("es-MX"), preferred("ja,en;q=0.8"), preferred("de-DE,de;q=0.9,en;q=0.8")]).toEqual(["pt-BR", "pt-PT", "zh-TW", "es", "ja", "de"]);
  });
});
