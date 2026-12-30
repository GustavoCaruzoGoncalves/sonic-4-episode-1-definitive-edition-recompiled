import { AuthPage } from "@/components/auth/AuthPage";
import { ForgotForm } from "@/components/auth/Forms";
import { pageMeta, pageText, type LangParams } from "@/lib/page";

export async function generateMetadata({ params }: LangParams) {
  const { lang, t } = await pageText(params);
  return pageMeta(lang, "/forgot", t.auth.forgotTitle, t.auth.forgotLead, { robots: { index: false } });
}
export default async function Page({ params }: LangParams) {
  const { t } = await pageText(params);
  return <AuthPage title={t.auth.forgotTitle} lead={t.auth.forgotLead}><ForgotForm /></AuthPage>;
}
