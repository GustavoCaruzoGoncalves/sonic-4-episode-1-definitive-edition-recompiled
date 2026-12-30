import Image from "next/image";
import Link from "next/link";
import type { Content } from "@/content/en";
import { DISCORD_URL, RECOMPLAUNCHER_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import { href, type Lang } from "@/lib/i18n";

export function Footer({ lang, t }: { lang: Lang; t: Content }) {
  const f = t.footer;
  const to = (p: string) => href(lang, p);
  return (
    <footer className="footer">
      <div className="checker" aria-hidden="true" />
      <div className="wrap footer-in">
        <div className="stack">
          <Image src="/media/emblem.png" alt="" width={110} height={110} />
          <p>{f.line}</p>
          <a className="btn sm" href={DISCORD_URL} rel="noopener"><Image src="/media/discord.svg" alt="" width={22} height={17} unoptimized /> Discord</a>
        </div>
        <nav aria-label={f.game}>
          <h2 className="label">{f.game}</h2>
          <Link href={to("/download")}>{t.nav.download}</Link>
          <Link href={to("/project")}>{t.nav.project}</Link>
          <Link href={to("/gallery")}>{t.nav.gallery}</Link>
          <Link href={to("/changelog")}>{t.nav.changelog}</Link>
          <Link href={to("/docs")}>{t.nav.docs}</Link>
          <a href={RECOMPLAUNCHER_URL} rel="noopener">RecompLauncher</a>
        </nav>
        <nav aria-label={f.online}>
          <h2 className="label">{f.online}</h2>
          <Link href={to("/community")}>{t.nav.community}</Link>
          <Link href={to("/account")}>{t.nav.account}</Link>
          <Link href={to("/privacy")}>{f.privacyLink}</Link>
          <Link href={to("/legal")}>{f.legalLink}</Link>
        </nav>
        <nav aria-label={f.source}>
          <h2 className="label">{f.source}</h2>
          <a href={REPO_URL} rel="noopener">GitHub</a>
          <a href={`${REPO_URL}/releases`} rel="noopener">{f.releases}</a>
          <a href={`${REPO_URL}/issues`} rel="noopener">{f.issues}</a>
          <a href={SERVER_REPO_URL} rel="noopener">{f.serverSource}</a>
          <Link href={to("/developer")}>{t.nav.developer}</Link>
        </nav>
        <div className="footer-legal">
          <h2 className="label">{f.legalTitle}</h2>
          <p>{f.legal} {f.licence}</p>
        </div>
      </div>
    </footer>
  );
}
