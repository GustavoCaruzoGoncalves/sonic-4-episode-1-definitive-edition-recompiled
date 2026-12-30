/** Languages, addresses and formats. The texts are in content.ts, which never reaches the browser. */
export const LANGS = ["en", "pt-BR", "pt-PT", "es", "fr", "de", "it", "nl", "pl", "tr", "ru", "uk", "ja", "ko", "zh-CN", "zh-TW"] as const;
export type Lang = (typeof LANGS)[number];
export const isLang = (v: string): v is Lang => (LANGS as readonly string[]).includes(v);

/** Each language by its own name, in the order of the menu. */
export const LANG_NAMES: Record<Lang, string> = {
  en: "English", "pt-BR": "Português (Brasil)", "pt-PT": "Português (Portugal)", es: "Español", fr: "Français", de: "Deutsch", it: "Italiano",
  nl: "Nederlands", pl: "Polski", tr: "Türkçe", ru: "Русский", uk: "Українська", ja: "日本語", ko: "한국어", "zh-CN": "简体中文", "zh-TW": "繁體中文",
};
/** The language a code asks for, whatever the case and the region: "pt-br" is pt-BR, "es-MX" is es, "zh-Hant-HK" is zh-TW. */
export function langOf(code: string): Lang | undefined {
  const s = code.toLowerCase();
  if (/^pt-(?!br)/.test(s)) return "pt-PT";
  if (/^zh-(hant|tw|hk|mo)/.test(s)) return "zh-TW";
  const base = s.split("-")[0]!;
  return LANGS.find((l) => l.toLowerCase() === base) ?? ({ pt: "pt-BR", zh: "zh-CN" } as const)[base as "pt"];
}
/** First language of an Accept-Language header that the site has, in the reader's order. */
export function preferred(header: string | null): Lang | undefined {
  return (header ?? "").split(",").map((part) => {
    const [code = "", ...rest] = part.trim().split(";");
    const q = Number(rest.find((x) => x.trim().startsWith("q="))?.trim().slice(2) ?? 1);
    return { code: code.trim(), q: Number.isFinite(q) ? q : 0 };
  }).filter((x) => /^[a-z]{2,3}(-[a-z0-9]+)*$/i.test(x.code) && x.q > 0).sort((a, b) => b.q - a.q).map((x) => langOf(x.code)).find(Boolean);
}
export const LANG_COOKIE = "s4_lang";

/** Address of a page: English has no prefix. */
export const href = (lang: Lang, path: string) =>
  lang === "en" ? path : `/${lang}${path === "/" ? "" : path}`;

export function formatDate(lang: Lang, iso: string, style: "medium" | "long" = "medium") {
  return new Intl.DateTimeFormat(lang, { dateStyle: style, timeZone: "UTC" }).format(new Date(iso));
}
export const formatNumber = (lang: Lang, n: number) => new Intl.NumberFormat(lang).format(n);
export function formatSize(lang: Lang, bytes: number) {
  return `${new Intl.NumberFormat(lang, { maximumFractionDigits: 1 }).format(bytes / 1e6)} MB`;
}
/** An address without its language. */
export const bare = (path: string) => (isLang(path.split("/")[1] ?? "") ? path.replace(/^\/[^/]+/, "") : path) || "/";
/** "{n} players" with n = 3. */
export const fill = (text: string, values: Record<string, string | number>) =>
  text.replace(/\{(\w+)\}/g, (all, k: string) => (k in values ? String(values[k]) : all));
