import Link from "next/link";
import { notFound } from "next/navigation";
import { PageHead } from "@/components/ui/Section";
import { docs } from "@/lib/content";
import { LANGS } from "@/lib/i18n";
import { Markdown } from "@/lib/markdown";
import { pageMeta, pageText } from "@/lib/page";

type P = { params: Promise<{ lang: string; slug: string }> };
export const dynamicParams = false;
export const generateStaticParams = () => LANGS.flatMap((lang) => docs(lang).guides.map(({ slug }) => ({ lang, slug })));

export async function generateMetadata({ params }: P) {
  const { lang } = await pageText(params);
  const { slug } = await params;
  const g = docs(lang).guides.find((x) => x.slug === slug);
  return g ? pageMeta(lang, `/docs/${slug}`, g.title, g.description) : {};
}
export default async function Page({ params }: P) {
  const { lang, to } = await pageText(params);
  const { slug } = await params;
  const { title, guides } = docs(lang);
  const g = guides.find((x) => x.slug === slug) ?? notFound();
  return (
    <>
      <PageHead title={g.title} lead={g.description} />
      <div className="wrap docs">
        <nav className="side" aria-label={title}>{guides.map((x) => <Link key={x.slug} href={to(`/docs/${x.slug}`)} aria-current={x.slug === slug ? "page" : undefined}>{x.title}</Link>)}</nav>
        <article><Markdown text={g.body} top={1} ids /></article>
      </div>
    </>
  );
}
