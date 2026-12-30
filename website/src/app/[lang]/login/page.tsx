import { AuthPage } from "@/components/auth/AuthPage";
import { LoginForm } from "@/components/auth/Forms";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/login", t.auth.signIn, t.auth.signInLead, { robots: { index: false } });
}
export default async function Page({ params }: LangParams) {
  const { t } = await pageText(params);
  return <AuthPage title={t.auth.signIn} lead={t.auth.signInLead}><LoginForm /></AuthPage>;
}
