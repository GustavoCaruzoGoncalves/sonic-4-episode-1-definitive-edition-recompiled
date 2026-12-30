import Link from "next/link";
import { PageHead } from "@/components/ui/Section";
import { docs } from "@/lib/content";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang } = await pageText(params);
  const d = docs(lang);
  return pageMeta(lang, "/docs", d.title, d.description);
}
export default async function Page({ params }: LangParams) {
  const { lang, to } = await pageText(params);
  const d = docs(lang);
  return (
    <>
      <PageHead title={d.title} lead={d.lead} />
      <ul className="wrap doc-cards">{d.guides.map((g) => <li key={g.slug}><Link href={to(`/docs/${g.slug}`)}><h2>{g.title}</h2><p>{g.description}</p></Link></li>)}</ul>
    </>
  );
}
