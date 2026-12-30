import { Community } from "@/components/community/Community";
import { Icon } from "@/components/icons";
import { PageHead } from "@/components/ui/Section";
import { DISCORD_URL, GAME } from "@/lib/config";
import { pageMeta, pageText, type LangParams } from "@/lib/page";
import { readPublic } from "@/lib/online/upstream";
import type { Ranking } from "@/lib/online/types";

export const revalidate = 60;
export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/community", t.community.title, t.community.description);
}
export default async function Page({ params }: LangParams) {
  const { t } = await pageText(params);
  const first = await readPublic<Ranking>(`/rankings/${GAME}/boards/116?start=1&count=25`);
  return (
    <>
      <PageHead title={t.community.title} lead={t.community.lead}>
        <div><a className="btn sm" href={DISCORD_URL} rel="noopener">{t.community.discord} <Icon name="external" /></a></div>
      </PageHead>
      <div className="wrap tab-page"><Community first={first} /></div>
    </>
  );
}
