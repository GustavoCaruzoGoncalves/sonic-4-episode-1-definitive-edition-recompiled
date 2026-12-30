import Image from "next/image";
import Link from "next/link";
import { LiveReleases } from "@/components/download/LiveReleases";
import { Board } from "@/components/home/Board";
import { HeroVideo } from "@/components/home/HeroVideo";
import { Zones } from "@/components/home/Zones";
import { Icon, PlatformIcon } from "@/components/icons";
import { SectionHead } from "@/components/ui/Section";
import { DEVELOPER, DEVELOPER_URL, GAME, REPO_URL, siteUrl } from "@/lib/config";
import { fill, formatDate, href, LANG_NAMES, LANGS } from "@/lib/i18n";
import { pageMeta, pageText, type LangParams } from "@/lib/page";
import { readPublic } from "@/lib/online/upstream";
import type { Ranking } from "@/lib/online/types";
import type { PlatformId } from "@/lib/release-model";
import { getReleases } from "@/lib/releases";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/", undefined, t.meta.description);
}

const PPC = `lwz   r4, 0x10(r3)
addi  r4, r4, 1
stw   r4, 0x10(r3)
blr`;
const CPP = `r4 = load32(r3 + 0x10);
r4 = r4 + 1;
store32(r3 + 0x10, r4);
return;`;
const X64 = `movbe eax, [rbx+rdi+10h]
inc   eax
movbe [rbx+rdi+10h], eax
ret`;

export default async function Home({ params }: LangParams) {
  const { lang, t, to } = await pageText(params);
  const h = t.home;
  const [{ latest, live, version }, ranking] = await Promise.all([
    getReleases(),
    readPublic<Ranking>(`/rankings/${GAME}/boards/116?count=5`),
  ]);
  const has = (p: PlatformId) => latest?.assets.some((a) => a.platform === p);
  const platforms = Object.entries(t.platforms) as [PlatformId, (typeof t.platforms)[PlatformId]][];
  const f = (id: string) => h.features.items.find((x) => x.id === id)!;
  const structured = {
    "@context": "https://schema.org", "@type": "SoftwareApplication", name: t.meta.name, description: t.meta.description,
    applicationCategory: "GameApplication", operatingSystem: "Windows 10, Windows 11, Linux, Android 10", url: siteUrl() + href(lang, "/"),
    ...(latest && { softwareVersion: latest.version, datePublished: latest.publishedAt }),
    downloadUrl: siteUrl() + href(lang, "/download"), isAccessibleForFree: true, license: `${REPO_URL}/blob/main/LICENSE`,
    offers: { "@type": "Offer", price: 0, priceCurrency: "USD" }, author: { "@type": "Person", name: DEVELOPER, url: DEVELOPER_URL },
  };
  return (
    <>
      <script type="application/ld+json" dangerouslySetInnerHTML={{ __html: JSON.stringify(structured).replace(/</g, "\\u003c") }} />
      <LiveReleases version={live ? version : `${version}-old`} />
      <section className="hero">
        <Image className="hero-still" src="/media/hero.jpg" alt="" fill priority quality={75} sizes="100vw" />
        <div className="hero-in wrap">
          <div className="hero-copy">
            <p className="hero-kicker">{h.kicker}</p>
            <h1>{h.title.map((line) => <span key={line}>{line}</span>)}</h1>
            <p className="lead">{h.lead}</p>
            <div className="row">
              <Link href={to("/download")} className="btn gold lg"><Icon name="download" /> {h.download}</Link>
              <Link href={to("/project")} className="btn ghost lg">{h.discover}</Link>
            </div>
            <p className="small hero-note">
              {latest && <>{fill(h.latest, { v: latest.version, date: formatDate(lang, latest.publishedAt, "long") })}<br /></>}{h.owned}
            </p>
          </div>
          <Image className="hero-emblem" src="/media/emblem.png" alt={t.meta.name} width={1186} height={1186} priority quality={85} sizes="(max-width: 900px) 60vw, 520px" />
        </div>
        <HeroVideo play={h.playVideo} pause={h.pauseVideo} label={h.videoLabel} />
        <ul className="hero-platforms wrap">
          {platforms.map(([id, p]) => <li key={id}><Link href={to(`/download#${id}`)}><PlatformIcon id={id} size={30} /><span><b>{p.name}</b> {p.arch}</span></Link></li>)}
        </ul>
      </section>
      <div className="checker" aria-hidden="true" />

      <section className="section wrap">
        <SectionHead title={h.zones.title} lead={h.zones.lead} />
        <Zones label={h.zones.title} pause={h.pauseVideo} unsupported={t.gallery.unsupported}
          zones={h.zones.items.map((z) => ({ ...z, play: fill(t.gallery.play, { name: z.name }) }))} />
      </section>

      <section className="section recomp">
        <div className="wrap">
          <SectionHead title={h.recomp.title} lead={h.recomp.lead} />
          <ol className="steps">
            {h.recomp.steps.map((s, i) => (
              <li key={s.name} className="reveal" style={{ "--d": `${i * 0.12}s` } as React.CSSProperties}>
                <h3>{s.name}</h3>
                <pre aria-label={h.recomp.example}><code>{[PPC, CPP, X64][i]}</code></pre>
                <p>{s.text}</p>
              </li>
            ))}
          </ol>
          <p className="small muted steps-note">{h.recomp.example}. {h.recomp.note}</p>
        </div>
      </section>

      <section className="section wrap">
        <SectionHead title={h.features.title} lead={h.features.lead} />
        <div className="bento">
          <article className="bento-launcher reveal">
            <Image src={`/media/shots/launcher-home.${lang}.jpg`} alt="" width={1920} height={1080} sizes="(max-width: 800px) 100vw, 760px" />
            <div><h3>{f("auto").title}</h3><p>{f("auto").text}</p></div>
          </article>
          <article className="bento-speed reveal">
            <p className="speed-num" aria-hidden="true">59.94</p><i className="ticks" aria-hidden="true" />
            <h3>{f("speed").title}</h3><p>{f("speed").text}</p>
          </article>
          <article className="bento-wide reveal">
            <div className="ratios" aria-hidden="true"><i>32:9</i><i>21:9</i><i>16:9</i></div>
            <div><h3>{f("display").title}</h3><p>{f("display").text}</p></div>
          </article>
          <article className="bento-moves reveal">
            <Image src="/media/shots/splash-2.jpg" alt="" fill sizes="(max-width: 800px) 100vw, 620px" />
            <div><h3>{f("moves").title}</h3><p>{f("moves").text}</p></div>
          </article>
          <article className="bento-icons reveal">
            <h3>{f("icons").title}</h3><p>{f("icons").text}</p>
          </article>
          <article className="bento-langs reveal">
            <p className="langs" aria-hidden="true">{LANGS.map((l) => <span key={l} lang={l}>{LANG_NAMES[l]}</span>)}</p>
            <h3>{f("langs").title}</h3><p>{f("langs").text}</p>
          </article>
        </div>
      </section>

      <section className="section platforms-band">
        <div className="wrap platforms-in">
          <div>
            <SectionHead title={h.platforms.title} lead={h.platforms.lead} />
            <ul className="platform-list">
              {platforms.map(([id, p]) => (
                <li key={id}>
                  <Link href={to(`/download#${id}`)}>
                    <PlatformIcon id={id} /><span><b>{p.name}</b><small>{p.short}</small></span>
                    {has(id) && latest && <span className="tag">{latest.version}</span>}<Icon name="arrow" />
                  </Link>
                </li>
              ))}
            </ul>
          </div>
          <div className="same-launcher reveal">
            <Image src={`/media/shots/launcher-graphics.${lang}.jpg`} alt="" width={1920} height={1080} sizes="(max-width: 900px) 100vw, 640px" />
          </div>
        </div>
      </section>

      <section className="section wrap online-band">
        <div className="stack reveal">
          <h2>{h.online.title}</h2>
          <p className="lead">{h.online.lead}</p>
          <div className="row"><Link href={to("/community")} className="btn">{h.online.cta}</Link><Link href={to("/register")} className="btn ghost">{h.online.create}</Link></div>
        </div>
        <div className="board-box reveal">
          <h3>{h.online.board}</h3>
          {ranking === null ? <p>{h.online.unavailable}</p> : ranking.entries.length ? <Board lang={lang} t={t} ranking={ranking} /> : <p>{h.online.empty}</p>}
        </div>
      </section>

      <section className="section dev-band">
        <div className="wrap stack reveal">
          <h2>{h.dev.title}</h2>
          <p className="lead">{fill(h.dev.lead, { name: DEVELOPER })}</p>
          <div><Link href={to("/developer")} className="btn">{h.dev.cta} <Icon name="arrow" /></Link></div>
        </div>
      </section>

      <section className="final">
        <Image src="/media/shots/casino-1.jpg" alt="" fill sizes="100vw" />
        <div className="wrap stack reveal">
          <h2>{h.final.title}</h2>
          <p className="lead">{h.final.lead}</p>
          <div className="row"><Link href={to("/download")} className="btn gold lg"><Icon name="download" /> {h.download}</Link><a className="btn ghost lg" href={REPO_URL} rel="noopener">GitHub</a></div>
        </div>
      </section>
    </>
  );
}
