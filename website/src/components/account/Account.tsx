"use client";
import Link from "next/link";
import { useRouter } from "next/navigation";
import { useState, type ReactNode } from "react";
import { online, useAction, useOnline } from "@/lib/client";
import { fill } from "@/lib/i18n";
import { useText } from "../LangProvider";
import { useSession } from "../SessionProvider";
import { Avatar } from "../ui/Avatar";
import { ErrorNote, Field, Loading } from "../ui/Bits";
import { useHashTab } from "../ui/useHashTab";
import { Friends } from "./Friends";
import { Achievements, Notifications, Overview, Results } from "./Game";
import { Security, Settings } from "./Settings";

const TABS = ["overview", "friends", "achievements", "results", "notifications", "settings", "security"] as const;
const BODY: Record<(typeof TABS)[number], () => ReactNode> = {
  overview: () => <Overview />, friends: () => <Friends />, achievements: () => <Achievements />, results: () => <Results />,
  notifications: () => <Notifications />, settings: () => <Settings />, security: () => <Security />,
};

export function Account() {
  const { t, to } = useText();
  const session = useSession();
  const { user } = session;
  const router = useRouter();
  const tab = useHashTab(TABS);
  const out = useAction();
  const unread = useOnline<{ unread: number }>(user ? "notifications/unread-count" : null).data?.unread ?? 0;
  if (user === undefined) return <Loading />;
  if (user === null)
    return (
      <div className="center">
        <h1>{t.account.title}</h1>
        {session.unreachable ? <><p role="alert">{t.errors.server_unavailable}</p><button type="button" className="btn" onClick={() => void session.refresh()}>{t.common.retry}</button></>
          : <><p role={session.ended ? "alert" : undefined}>{session.ended ? t.account.ended : t.account.needSignIn}</p><Link className="btn gold" href={to("/login")}>{t.auth.signIn}</Link></>}
      </div>
    );
  return (
    <div className="account">
      <header className="account-head">
        <Avatar name={user.profile.display_name} big />
        <div><h1>{user.profile.display_name}</h1><p className="muted">@{user.username} · <Link href={to(`/player/${user.username}`)}>{t.account.publicProfile}</Link></p></div>
        <button type="button" className="btn ghost sm" disabled={out.busy} onClick={async () => { if (await out.run(session.signOut)) router.push(to("/")); }}>{t.nav.signOut}</button>
      </header>
      <ErrorNote error={out.error} />
      {!user.email_verified && <Verify email={user.email} />}
      <nav className="tabs" aria-label={t.account.title}>
        {TABS.map((x) => <a key={x} href={`#${x}`} className="tab" aria-current={x === tab ? "page" : undefined}>{t.account.tabs[x]}{x === "notifications" && unread > 0 && <span className="badge">{unread}</span>}</a>)}
      </nav>
      <div className="tab-body">{BODY[tab]()}</div>
    </div>
  );
}

function Verify({ email }: { email: string }) {
  const { t } = useText();
  const v = t.account.verify;
  const { refresh } = useSession();
  const { busy, error, run } = useAction();
  const [sent, setSent] = useState(false);
  return (
    <form className="panel verify" onSubmit={async (e) => {
      e.preventDefault();
      const code = String(new FormData(e.currentTarget).get("code")).trim();
      if (await run(() => online("auth/email/verify", "POST", { code }))) await refresh();
    }}>
      <div><h2>{v.title}</h2><p>{fill(v.text, { email })}</p></div>
      <div className="row">
        <Field label={v.code} name="code" autoComplete="one-time-code" required maxLength={16} />
        <button className="btn gold" disabled={busy}>{v.confirm}</button>
        <button type="button" className="linkish" disabled={busy} onClick={async () => { if (await run(() => online("auth/email/resend", "POST"))) setSent(true); }}>{v.resend}</button>
      </div>
      {sent && <p role="status">{v.sent}</p>}
      <ErrorNote error={error} />
    </form>
  );
}
