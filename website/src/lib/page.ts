import type { Metadata } from "next";
import { notFound } from "next/navigation";
import type { Content } from "@/content/en";
import { content } from "./content";
import { href, isLang, LANGS, type Lang } from "./i18n";

export type LangParams = { params: Promise<{ lang: string }> };
export async function pageText(params: LangParams["params"]): Promise<{ lang: Lang; t: Content; to: (path: string) => string }> {
  const { lang } = await params;
  if (!isLang(lang)) notFound();
  return { lang, t: content(lang), to: (path) => href(lang, path) };
}

/** Title, description, canonical address, the other languages and the picture for sharing. */
export function pageMeta(lang: Lang, path: string, title: string | undefined, description: string, extra: Metadata = {}): Metadata {
  const t = content(lang);
  const shown = title ? `${title} – ${t.meta.name}` : `${t.meta.name} – ${t.meta.tagline}`;
  const image = { url: `/media/og-${lang}.jpg`, width: 1200, height: 630, alt: `${t.meta.name}. ${t.meta.tagline}` };
  return {
    ...(title ? { title } : {}),
    description,
    alternates: {
      canonical: href(lang, path),
      languages: { ...Object.fromEntries(LANGS.map((l) => [l, href(l, path)])), "x-default": href("en", path) },
    },
    openGraph: { type: "website", siteName: t.meta.name, title: shown, description, url: href(lang, path), locale: lang.replace("-", "_"), images: [image] },
    twitter: { card: "summary_large_image", title: shown, description, images: [image.url] },
    ...extra,
  };
}
