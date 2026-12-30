import { PageHead } from "@/components/ui/Section";
import { docs } from "@/lib/content";
import { Markdown } from "@/lib/markdown";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang } = await pageText(params);
  const d = docs(lang).privacy;
  return pageMeta(lang, "/privacy", d.title, d.description);
}
export default async function Page({ params }: LangParams) {
  const { lang } = await pageText(params);
  const d = docs(lang).privacy;
  return (
    <>
      <PageHead title={d.title} />
      <div className="wrap section"><div className="narrow"><Markdown text={d.body} top={1} ids /></div></div>
    </>
  );
}
