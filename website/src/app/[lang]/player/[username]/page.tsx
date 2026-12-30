import { Player } from "@/components/community/Player";
import { pageMeta, pageText } from "@/lib/page";

type P = { params: Promise<{ lang: string; username: string }> };
export const dynamicParams = true;
export const generateStaticParams = () => [];
/** Profiles are the players' own: they are not offered to search engines. */
export async function generateMetadata({ params }: P) {
  const { lang, t } = await pageText(params);
  const name = decodeURIComponent((await params).username).slice(0, 20);
  return pageMeta(lang, `/player/${encodeURIComponent(name)}`, name, t.community.description, { robots: { index: false } });
}
export default async function Page({ params }: P) {
  const name = decodeURIComponent((await params).username);
  return <div className="wrap tab-page"><Player name={name} /></div>;
}
