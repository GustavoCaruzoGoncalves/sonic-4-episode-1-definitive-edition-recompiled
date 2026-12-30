import Link from "next/link";
import { LiveReleases } from "@/components/download/LiveReleases";
import { PlatformTabs } from "@/components/download/PlatformTabs";
import { Icon } from "@/components/icons";
import { Copy } from "@/components/ui/Copy";
import { PageHead } from "@/components/ui/Section";
import { doc, RECOMPLAUNCHER_URL, REPO_URL } from "@/lib/config";
import { fill, formatDate, formatNumber, formatSize } from "@/lib/i18n";
import { pageMeta, pageText, type LangParams } from "@/lib/page";
import { reached, type Asset, type Format, type PlatformId, type Release } from "@/lib/release-model";
import { getReleases } from "@/lib/releases";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/download", t.download.title, t.download.description);
}

const ORDER: Record<PlatformId, Format[]> = {
  windows: ["setup", "portable"], linux: ["appimage", "deb", "rpm", "targz"], android: ["apk"], switch: ["sdcard"],
};
export default async function Download({ params }: LangParams) {
  const { lang, t, to } = await pageText(params);
  const d = t.download;
  const { all, latest, live, version } = await getReleases();
  const replaced = (a: Asset, r: Release) => Date.parse(a.updatedAt) - Date.parse(r.publishedAt) > 6 * 3600_000;

  const file = (a: Asset, r: Release, main: boolean) => {
    const f = t.formats[a.format!];
    return (
      <li key={a.name} className={main ? "file main" : "file"}>
        <a href={a.url} className={main ? "btn gold lg" : "btn ghost"}><Icon name="download" /> {f.name}</a>
        <div>
          <p>{f.hint}. {formatSize(lang, a.size)} · {fill(d.count, { n: formatNumber(lang, a.downloads) })}{replaced(a, r) && <> · {fill(d.updatedAsset, { date: formatDate(lang, a.updatedAt) })}</>}</p>
          <p className="file-name">{a.name}</p>
          {a.sha256 && <details><summary>{d.checksum}</summary><code>{a.sha256}</code> <Copy text={a.sha256} label={t.common.copy} done={t.common.copied} /></details>}
        </div>
      </li>
    );
  };
  const panels = latest ? (Object.keys(ORDER) as PlatformId[]).map((id) => {
    const p = t.platforms[id];
    const g = d.guides[id];
    const files = ORDER[id].flatMap((f) => latest.assets.filter((a) => a.platform === id && a.format === f));
    // The black screen on some phones is fixed from 1.1.0 on.
    const good = id === "android" && reached(latest.version, "1.1.0") ? g.good.slice(0, -1) : g.good;
    return {
      id, name: p.name,
      body: (
        <div className="platform-body">
          <div className="stack">
            <h2>{p.name} <small>{p.arch}</small></h2>
            {files.length ? <ul className="files">{files.map((a, i) => file(a, latest, i === 0))}</ul> : <p>{d.none}</p>}
          </div>
          <div className="platform-info">
            <div><h3>{d.requirements}</h3><ul className="dots">{g.req.map((x) => <li key={x}>{x}</li>)}</ul></div>
            <div><h3>{d.install}</h3><ol className="numbers">{g.steps.map((x) => <li key={x}>{x}</li>)}</ol></div>
            <div><h3>{d.good}</h3><ul className="dots">{good.map((x) => <li key={x}>{x}</li>)}</ul></div>
          </div>
        </div>
      ),
    };
  }) : [];

  return (
    <>
      <PageHead title={d.title} lead={d.lead}>
        {latest && (
          <p className="row">
            <span className="tag good">{d.stable}</span><b className="version">{latest.version}</b>
            <span>{fill(d.published, { date: formatDate(lang, latest.publishedAt, "long") })}</span>
            <Link href={to(`/changelog#v${latest.version}`)}>{d.notes}</Link>
          </p>
        )}
      </PageHead>
      <div className="wrap download">
        <LiveReleases version={live ? version : `${version}-old`} text={live ? d.live : undefined} />
        {!live && <p className="notice gold" role="status"><span>{d.offline} <a href={`${REPO_URL}/releases`} rel="noopener">GitHub</a>.</span></p>}
        {latest ? <PlatformTabs panels={panels} label={d.title} suggested={d.recommended} />
          : <p className="notice bad">{d.noStable} <a href={`${REPO_URL}/releases`} rel="noopener">GitHub</a>.</p>}

        <section className="need">
          <h2>{d.need.title}</h2>
          <div className="stack"><p className="lead">{d.need.text}</p><p><a href={doc("docs/KEYS.md")} rel="noopener">{d.need.why}</a></p></div>
        </section>

        <section className="manager">
          <div><h2>{d.recompLauncher.title}</h2><p>{d.recompLauncher.text}</p></div>
          <a className="btn" href={RECOMPLAUNCHER_URL} rel="noopener">{d.recompLauncher.cta} <Icon name="external" /></a>
        </section>

        <section className="history">
          <h2>{d.history.title}</h2>
          <p className="muted">{d.history.lead}</p>
          <div className="history-list">
            {all.filter((r) => r !== latest).map((r) => (
              <details key={r.tag}>
                <summary>
                  <b>{r.version}</b>
                  <span className={r.prerelease ? "tag gold" : "tag good"}>{r.prerelease ? d.preview : d.stable}</span>
                  <time dateTime={r.publishedAt}>{formatDate(lang, r.publishedAt)}</time>
                </summary>
                <ul>
                  {r.assets.filter((a) => a.platform).map((a) => <li key={a.name}><a href={a.url}>{a.name}</a> <span className="muted">{formatSize(lang, a.size)}</span></li>)}
                  <li><Link href={to(`/changelog#v${r.version}`)}>{d.history.notes}</Link> · <a href={r.url} rel="noopener">{d.allFiles}</a></li>
                </ul>
              </details>
            ))}
          </div>
        </section>
      </div>
    </>
  );
}
