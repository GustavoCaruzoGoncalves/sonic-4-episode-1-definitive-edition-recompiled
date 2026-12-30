import type { MetadataRoute } from "next";
import { siteUrl } from "@/lib/config";
import { docs } from "@/lib/content";
import { href, LANGS } from "@/lib/i18n";
import { getReleases } from "@/lib/releases";

export default async function sitemap(): Promise<MetadataRoute.Sitemap> {
  const { latest } = await getReleases();
  const base = siteUrl();
  const follows = new Set(["/", "/download", "/changelog", "/project"]);
  const paths = ["/", "/download", "/project", "/gallery", "/community", "/developer", "/changelog", "/docs", ...docs("en").guides.map((g) => `/docs/${g.slug}`), "/legal", "/privacy"];
  return paths.flatMap((p) => LANGS.map((lang) => ({
    url: base + href(lang, p),
    ...(latest && follows.has(p) && { lastModified: latest.publishedAt }),
    alternates: { languages: Object.fromEntries(LANGS.map((l) => [l, base + href(l, p)])) },
  })));
}
