import Image from "next/image";
import { LiveReleases } from "@/components/download/LiveReleases";
import { Icon } from "@/components/icons";
import { PageHead, SectionHead } from "@/components/ui/Section";
import { DEVELOPER, DEVELOPER_URL, DISCORD_URL, REPO_URL, SERVER_REPO_URL, siteUrl } from "@/lib/config";
import { fill, formatNumber, href } from "@/lib/i18n";
import { inline } from "@/lib/markdown";
import { pageMeta, pageText, type LangParams } from "@/lib/page";
import { getReleases } from "@/lib/releases";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/developer", t.developer.title, t.developer.description, { openGraph: { type: "profile", title: DEVELOPER, description: t.developer.description, url: href(lang, "/developer"), images: [`/media/og-${lang}.jpg`] } });
}
export default async function Developer({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  const d = t.developer;
  const { all, latest, live, version } = await getReleases();
  const downloads = all.flatMap((r) => r.assets).filter((a) => a.platform).reduce((n, a) => n + a.downloads, 0);
  const platforms = new Set(latest?.assets.map((a) => a.platform).filter(Boolean)).size;
  const formats = new Set(latest?.assets.map((a) => a.format).filter(Boolean)).size;
  const numbers: [number, string][] = [[platforms, d.numbers.platforms], [16, d.numbers.languages], [formats, d.numbers.formats], [downloads, d.numbers.downloads]];
  const person = { "@context": "https://schema.org", "@type": "Person", name: DEVELOPER, url: siteUrl() + href(lang, "/developer"), image: `${siteUrl()}/media/gustavo.png`, sameAs: [DEVELOPER_URL] };
  return (
    <>
      <script type="application/ld+json" dangerouslySetInnerHTML={{ __html: JSON.stringify(person).replace(/</g, "\\u003c") }} />
      <LiveReleases version={live ? version : `${version}-old`} />
      <PageHead title={DEVELOPER} lead={d.role} media={<Image className="portrait" src="/media/gustavo.png" alt={fill(d.photo, { name: DEVELOPER })} width={460} height={460} priority sizes="(max-width: 700px) 160px, 260px" />}>
        <div className="row">
          <a className="btn" href={DEVELOPER_URL} rel="noopener me">{d.links.github} <Icon name="external" /></a>
          <a className="btn ghost" href={REPO_URL} rel="noopener">{d.links.repo}</a>
        </div>
      </PageHead>
      <section className="section wrap why">
        <h2>{d.lead}</h2>
        <div className="stack">{d.intro.map((x) => <p key={x} className="lead">{x}</p>)}</div>
      </section>
      <section className="numbers-band"><div className="checker" aria-hidden="true" />
        <div className="wrap">
          <h2 className="sr">{d.numbersTitle}</h2>
          <dl className="big-numbers">{numbers.filter(([n]) => n > 0).map(([n, label]) => <div key={label}><dt>{label}</dt><dd>{formatNumber(lang, n)}</dd></div>)}</dl>
        </div>
      </section>
      <section className="section wrap">
        <SectionHead title={d.challengesTitle} />
        <div className="challenges">
          {d.challenges.map((c) => <article key={c.title} className="reveal"><h3>{c.title}</h3><p className="problem">{c.problem}</p><p>{c.answer}</p></article>)}
        </div>
      </section>
      <section className="section stack-band">
        <Image src="/media/shots/maze-1.jpg" alt="" fill sizes="100vw" />
        <div className="wrap">
          <SectionHead title={d.stackTitle} />
          <dl className="stack-list">{d.stack.map((s) => <div key={s.area}><dt>{s.area}</dt><dd>{s.items.join(", ")}</dd></div>)}</dl>
        </div>
      </section>
      <section className="section wrap why">
        <h2>{d.contributorsTitle}</h2>
        <div className="stack"><p className="lead">{inline(d.contributors.replace(/@(\w+)/, "[@$1](https://github.com/$1)"))}</p>
          <h3>{d.linksTitle}</h3>
          <div className="row"><a className="btn sm" href={SERVER_REPO_URL} rel="noopener">{d.links.server}</a><a className="btn sm" href={DISCORD_URL} rel="noopener">{d.links.discord}</a></div>
        </div>
      </section>
    </>
  );
}
