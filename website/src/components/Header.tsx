import Image from "next/image";
import Link from "next/link";
import type { Content } from "@/content/en";
import { href, type Lang } from "@/lib/i18n";
import { AccountButton, LanguageMenu, MobileMenu, NavLink } from "./HeaderParts";

export function Header({ lang, t }: { lang: Lang; t: Content }) {
  const links = [
    ["/project", t.nav.project], ["/gallery", t.nav.gallery], ["/community", t.nav.community],
    ["/docs", t.nav.docs], ["/developer", t.nav.developer],
  ].map(([path, label]) => ({ href: href(lang, path!), label: label! }));
  return (
    <header className="header">
      <div className="wrap header-in">
        <Link href={href(lang, "/")} className="brand" aria-label={t.meta.name}>
          <Image src="/media/emblem.png" alt="" width={56} height={56} priority />
          <span>Sonic 4 <b>Recompiled</b></span>
        </Link>
        <nav className="nav" aria-label={t.nav.main}>
          {links.map((l) => <NavLink key={l.href} {...l} />)}
        </nav>
        <div className="header-side">
          <LanguageMenu />
          <AccountButton />
          <Link href={href(lang, "/download")} className="btn gold sm header-dl">{t.nav.download}</Link>
          <MobileMenu links={[...links, { href: href(lang, "/changelog"), label: t.nav.changelog }]} />
        </div>
      </div>
    </header>
  );
}
