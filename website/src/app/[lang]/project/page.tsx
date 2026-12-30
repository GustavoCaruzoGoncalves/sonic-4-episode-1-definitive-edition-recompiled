import Image from "next/image";
import Link from "next/link";
import { LiveReleases } from "@/components/download/LiveReleases";
import { Icon } from "@/components/icons";
import { PageHead, SectionHead } from "@/components/ui/Section";
import { doc, PS3RECOMP_URL, REPO_URL } from "@/lib/config";
import { fill, formatDate } from "@/lib/i18n";
import { pageMeta, pageText, type LangParams } from "@/lib/page";
import { reached } from "@/lib/release-model";
import { getReleases } from "@/lib/releases";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/project", t.project.title, t.project.description);
}
export default async function Project({ params }: LangParams) {
  const { lang, t, to } = await pageText(params);
  const p = t.project;
  const { all, latest, live, version } = await getReleases();
  const done = p.features.filter((f) => reached(latest?.version, f.since));
  const building = p.features.filter((f) => !reached(latest?.version, f.since));
  // A version without a date here is announced once it is out, with GitHub's date.
  const timeline = p.timeline.map((x) => ({ ...x, date: x.date || all.find((r) => r.version === x.title && !r.prerelease)?.publishedAt || "" })).filter((x) => x.date);
  return (
    <>
      <LiveReleases version={live ? version : `${version}-old`} />
      <PageHead title={p.title} lead={p.lead} />
      <section className="section wrap why">
        <h2 className="reveal">{p.whyTitle}</h2>
        <div className="stack reveal">{p.why.map((x) => <p key={x} className="lead">{x}</p>)}</div>
      </section>

      <section className="section layers-band">
        <div className="wrap">
          <SectionHead title={p.layersTitle} />
          <dl className="layers">
            {p.layers.map((l) => <div key={l.title} className="reveal"><dt>{l.title}</dt><dd>{l.text}</dd></div>)}
          </dl>
        </div>
      </section>

      <section className="section wrap">
        <SectionHead title={p.measuredTitle} lead={p.measuredLead} />
        <ul className="measured">
          {p.measured.map((m) => {
            const n = parseFloat(m.value);
            return (
              <li key={m.device} className="reveal">
                <span>{m.device}</span>
                <span className="bar" aria-hidden="true"><i style={{ width: `${(n / 60) * 100}%` }} data-low={n < 55} /></span>
                <b>{m.value} <small>{p.fps}</small></b>
              </li>
            );
          })}
        </ul>
        <p className="small muted" style={{ marginTop: "1.5rem" }}><a href={doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")} rel="noopener">{t.common.readMore}</a></p>
      </section>

      <section className="section wrap status">
        <h2 className="reveal">{p.statusTitle}</h2>
        <div className="status-grid">
          <div className="panel reveal"><h3 className="tag good">{p.status.available}</h3><p>{fill(p.statusLead.available, { v: latest?.version ?? "–" })}</p>
            <ul>{done.map((f) => <li key={f.text}><Icon name="check" />{f.text}</li>)}</ul></div>
          {building.length > 0 && <div className="panel reveal"><h3 className="tag gold">{p.status.building}</h3><p>{p.statusLead.building}</p>
            <ul className="dots">{building.map((f) => <li key={f.text}>{f.text}</li>)}</ul></div>}
          <div className="panel reveal"><h3 className="tag">{p.status.planned}</h3><p>{p.statusLead.planned}</p>
            <ul className="dots">{p.planned.map((f) => <li key={f}>{f}</li>)}</ul></div>
        </div>
      </section>

      <section className="section timeline-band">
        <Image src="/media/shots/gear-1.jpg" alt="" fill sizes="100vw" />
        <div className="wrap">
          <SectionHead title={p.timelineTitle} />
          <ol className="timeline">
            {timeline.map((x) => <li key={x.title} className="reveal"><time dateTime={x.date}>{formatDate(lang, x.date)}</time><h3>{x.title}</h3><p>{x.text}</p></li>)}
          </ol>
          <Link href={to("/changelog")}>{t.nav.changelog}</Link>
        </div>
      </section>

      <section className="section wrap why">
        <h2>{p.creditsTitle}</h2>
        <div className="stack"><p className="lead">{p.credits}</p>
          <div className="row"><a href={doc("THIRD_PARTY_NOTICES.md")} rel="noopener">{p.creditsLink}</a><a href={PS3RECOMP_URL} rel="noopener">ps3recomp</a><a href={REPO_URL} rel="noopener">GitHub</a></div></div>
      </section>
    </>
  );
}
