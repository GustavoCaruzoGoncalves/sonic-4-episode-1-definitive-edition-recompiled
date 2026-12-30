import { Clip } from "@/components/Clip";
import { Shots } from "@/components/gallery/Shots";
import { PageHead, SectionHead } from "@/components/ui/Section";
import { CLIPS, shots } from "@/content/media";
import { fill } from "@/lib/i18n";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/gallery", t.gallery.title, t.gallery.description);
}
export default async function Gallery({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  const g = t.gallery;
  return (
    <>
      <PageHead title={g.title} lead={g.lead} />
      <section className="section wrap">
        <SectionHead title={g.videos} lead={g.videosLead} />
        <ul className="clips">
          {CLIPS.map((id) => {
            const { name } = t.home.zones.items.find((z) => z.id === id)!;
            return (
              <li key={id}>
                <Clip id={id} width={1920} height={1080} name={name} play={fill(g.play, { name })} pause={t.home.pauseVideo} unsupported={g.unsupported} sizes="(max-width: 800px) 100vw, 800px" />
                <h3>{name}</h3><p className="muted small">{g.clip}</p>
              </li>
            );
          })}
        </ul>
      </section>
      <section className="section wrap" style={{ paddingTop: 0 }}>
        <SectionHead title={g.screens} />
        <Shots
          shots={shots(lang, t).map((s) => ({ ...s, open: fill(g.open, { name: s.name }) }))}
          text={{ all: g.all, categories: g.categories, viewer: g.viewer, close: t.common.close, previous: t.common.previous, next: t.common.next }}
        />
      </section>
    </>
  );
}
