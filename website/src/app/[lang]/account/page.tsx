import { Account } from "@/components/account/Account";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/account", t.account.title, t.account.description, { robots: { index: false } });
}
export default function Page() {
  return <div className="wrap tab-page"><Account /></div>;
}
