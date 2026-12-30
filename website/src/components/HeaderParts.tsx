"use client";
import Link from "next/link";
import { usePathname } from "next/navigation";
import { useEffect, useRef, useState } from "react";
import { bare, href, LANG_NAMES, LANGS } from "@/lib/i18n";
import { useOnline } from "@/lib/client";
import { Icon } from "./icons";
import { useText } from "./LangProvider";
import { useSession } from "./SessionProvider";
import { Avatar } from "./ui/Avatar";

type NavItem = { href: string; label: string };

export function NavLink({ href: to, label, onClick }: NavItem & { onClick?: () => void }) {
  const path = usePathname();
  const here = path === to || path.startsWith(`${to}/`);
  return <Link href={to} aria-current={here ? "page" : undefined} onClick={onClick}>{label}</Link>;
}

/** The same page in the sixteen languages. Links, so it works before the scripts load. */
export function LanguageMenu({ up }: { up?: boolean }) {
  const { lang, t } = useText();
  const path = bare(usePathname());
  const box = useRef<HTMLDetailsElement>(null);
  useEffect(() => {
    const out = (e: Event) => {
      const d = box.current;
      if (!d?.open) return;
      if (e instanceof KeyboardEvent) {
        if (e.key !== "Escape") return;
        e.preventDefault();
        d.querySelector("summary")!.focus();
      } else if (d.contains(e.target as Node)) return;
      d.open = false;
    };
    document.addEventListener("pointerdown", out);
    document.addEventListener("keydown", out);
    return () => { document.removeEventListener("pointerdown", out); document.removeEventListener("keydown", out); };
  }, []);
  return (
    <details ref={box} className="lang-menu" data-up={up || undefined}>
      <summary aria-label={`${t.nav.language}: ${LANG_NAMES[lang]}`}><Icon name="globe" size={20} /> <span>{lang.toUpperCase()}</span></summary>
      <ul>
        {LANGS.map((l) => <li key={l}><a href={`${href(l, path)}?lang=${l}`} rel="nofollow" hrefLang={l} lang={l} aria-current={l === lang ? "true" : undefined}>{LANG_NAMES[l]}</a></li>)}
      </ul>
    </details>
  );
}

export function AccountButton() {
  const { t, to } = useText();
  const { user } = useSession();
  const unread = useOnline<{ unread: number }>(user ? "notifications/unread-count" : null, 120_000).data?.unread ?? 0;
  if (!user) return <Link href={to("/login")} className="header-account" data-wait={user === undefined}>{t.nav.signIn}</Link>;
  return (
    <Link href={to("/account")} className="header-account signed" aria-label={`${t.nav.account}: ${user.profile.display_name}`}>
      <Avatar name={user.profile.display_name} />
      {unread > 0 && <span className="badge">{unread > 99 ? "99+" : unread}</span>}
    </Link>
  );
}

export function MobileMenu({ links }: { links: NavItem[] }) {
  const { t, to } = useText();
  const { user } = useSession();
  const [open, setOpen] = useState(false);
  const dialog = useRef<HTMLDialogElement>(null);
  const close = () => setOpen(false);
  useEffect(() => {
    const d = dialog.current;
    if (!d) return;
    if (open && !d.open) d.showModal();
    if (!open && d.open) d.close();
  }, [open]);
  return (
    <>
      <button type="button" className="menu-btn" aria-label={t.nav.menu} aria-expanded={open} onClick={() => setOpen(true)}><Icon name="menu" size={26} /></button>
      <dialog ref={dialog} className="mobile-menu" aria-label={t.nav.menu} onClose={close}>
        <div className="mobile-menu-top">
          <LanguageMenu />
          <button type="button" className="menu-btn" aria-label={t.nav.close} onClick={close}><Icon name="close" size={26} /></button>
        </div>
        <nav aria-label={t.nav.main}>
          {links.map((l) => <NavLink key={l.href} {...l} onClick={close} />)}
        </nav>
        <div className="stack">
          <Link href={to("/download")} className="btn gold lg" onClick={close}><Icon name="download" /> {t.nav.download}</Link>
          <Link href={to(user ? "/account" : "/login")} className="btn ghost lg" onClick={close}>{user ? t.nav.account : t.nav.signIn}</Link>
        </div>
      </dialog>
    </>
  );
}
