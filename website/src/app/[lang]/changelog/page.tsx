import Link from "next/link";
import { LiveReleases } from "@/components/download/LiveReleases";
import { PageHead } from "@/components/ui/Section";
import { REPO_URL } from "@/lib/config";
import { formatDate } from "@/lib/i18n";
import { Markdown } from "@/lib/markdown";
import { pageMeta, pageText, type LangParams } from "@/lib/page";
import { getReleases } from "@/lib/releases";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/changelog", t.changelog.title, t.changelog.description);
}
export default async function Changelog({ params }: LangParams) {
  const { lang, t, to } = await pageText(params);
  const { all, latest, live, version } = await getReleases();
  return (
    <>
      <LiveReleases version={live ? version : `${version}-old`} />
      <PageHead title={t.changelog.title} lead={t.changelog.lead} />
      <div className="wrap changelog">
        <nav className="side" aria-label={t.changelog.title}>
          {all.map((r) => <a key={r.tag} href={`#v${r.version}`}>{r.version}</a>)}
        </nav>
        <div>
          {!live && <p className="notice gold" role="status"><span>{t.download.offline} <a href={`${REPO_URL}/releases`} rel="noopener">GitHub</a>.</span></p>}
          {all.map((r) => (
            <article key={r.tag} id={`v${r.version}`} className="release" lang="en">
              <header lang={lang}>
                <h2>{r.version}</h2>
                <span className={r.prerelease ? "tag gold" : "tag good"}>{r.prerelease ? t.download.preview : t.download.stable}</span>
                <time dateTime={r.publishedAt}>{formatDate(lang, r.publishedAt, "long")}</time>
                {r === latest && <Link href={to("/download")}>{t.changelog.download}</Link>}
                <a href={r.url} rel="noopener">GitHub</a>
              </header>
              <Markdown text={r.body} top={3} base={`${REPO_URL}/blob/${r.tag}/`} />
            </article>
          ))}
        </div>
      </div>
    </>
  );
}
