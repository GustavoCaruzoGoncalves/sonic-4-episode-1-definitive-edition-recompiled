import { PageHead } from "@/components/ui/Section";
import { docs } from "@/lib/content";
import { Markdown } from "@/lib/markdown";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang } = await pageText(params);
  const d = docs(lang).legal;
  return pageMeta(lang, "/legal", d.title, d.description);
}
export default async function Page({ params }: LangParams) {
  const { lang } = await pageText(params);
  const d = docs(lang).legal;
  return (
    <>
      <PageHead title={d.title} />
      <div className="wrap section"><div className="narrow"><Markdown text={d.body} top={1} ids /></div></div>
    </>
  );
}
