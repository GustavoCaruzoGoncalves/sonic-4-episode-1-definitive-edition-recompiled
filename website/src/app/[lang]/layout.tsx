import type { Metadata, Viewport } from "next";
import localFont from "next/font/local";
import { notFound } from "next/navigation";
import type { ReactNode } from "react";
import { Footer } from "@/components/Footer";
import { Header } from "@/components/Header";
import { LangProvider } from "@/components/LangProvider";
import { Reveal } from "@/components/Reveal";
import { SessionProvider } from "@/components/SessionProvider";
import { siteUrl } from "@/lib/config";
import { achievements, content } from "@/lib/content";
import { isLang, LANGS } from "@/lib/i18n";
import "../globals.css";
import "../site.css";

const display = localFont({ src: "../../fonts/kanit-latin-800-italic.woff2", weight: "800", style: "italic", variable: "--font-display", display: "swap" });
const body = localFont({ src: "../../fonts/inter-latin-wght-normal.woff2", weight: "100 900", variable: "--font-body", display: "swap" });

export const dynamicParams = true;
export const generateStaticParams = () => LANGS.map((lang) => ({ lang }));
export const viewport: Viewport = { themeColor: "#050a1f", colorScheme: "dark" };

type Params = { params: Promise<{ lang: string }> };
export async function generateMetadata({ params }: Params): Promise<Metadata> {
  const { lang } = await params;
  if (!isLang(lang)) return {};
  const { meta } = content(lang);
  return {
    metadataBase: new URL(siteUrl()),
    title: { default: `${meta.name} – ${meta.tagline}`, template: `%s – ${meta.name}` },
    description: meta.description,
    applicationName: meta.name,
  };
}

export default async function Layout({ children, params }: Params & { children: ReactNode }) {
  const { lang } = await params;
  if (!isLang(lang)) notFound();
  const t = content(lang);
  const { nav, common, community, auth, account, player, errors, time, notFound: missing, failure } = t;
  return (
    <html lang={lang} className={`${display.variable} ${body.variable}`} suppressHydrationWarning>
      <body>
        <script dangerouslySetInnerHTML={{ __html: "document.documentElement.classList.add('js')" }} />
        <LangProvider lang={lang} t={{ nav, common, community, auth, account, player, errors, time, notFound: missing, failure, achievements: achievements(lang) }}>
          <SessionProvider>
            <a className="skip" href="#content">{t.nav.skip}</a>
            <Header lang={lang} t={t} />
            <main id="content" tabIndex={-1}>{children}</main>
            <Footer lang={lang} t={t} />
            <Reveal />
          </SessionProvider>
        </LangProvider>
      </body>
    </html>
  );
}
