import { AuthPage } from "@/components/auth/AuthPage";
import { RegisterForm } from "@/components/auth/Forms";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/register", t.auth.create, t.auth.createLead, { robots: { index: false } });
}
export default async function Page({ params }: LangParams) {
  const { t } = await pageText(params);
  return <AuthPage title={t.auth.create} lead={t.auth.createLead}><RegisterForm /></AuthPage>;
}
