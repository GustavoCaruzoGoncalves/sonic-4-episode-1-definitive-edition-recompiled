"use client";
import Link from "next/link";
import { useRouter } from "next/navigation";
import { useState, type FormEvent, type ReactNode } from "react";
import { fieldText, online, useAction } from "@/lib/client";
import { fill } from "@/lib/i18n";
import { useText } from "../LangProvider";
import { useSession } from "../SessionProvider";
import { ErrorNote, Field } from "../ui/Bits";

const values = (e: FormEvent<HTMLFormElement>) => {
  e.preventDefault();
  return Object.fromEntries(new FormData(e.currentTarget)) as Record<string, string>;
};
/** Only addresses of this site: `//host` and `/\host` would leave it. */
const inside = (v: string | null) => (v && /^\/(?![/\\])/.test(v) ? v : null);

function Already({ children }: { children: ReactNode }) {
  const { t, to } = useText();
  const { user } = useSession();
  if (!user) return <>{children}</>;
  return <div className="stack"><p className="lead">{fill(t.auth.already, { name: user.profile.display_name })}</p><div><Link className="btn" href={to("/account")}>{t.auth.go}</Link></div></div>;
}

export function LoginForm() {
  const { t, to } = useText();
  const a = t.auth;
  const session = useSession();
  const router = useRouter();
  const { busy, error, run } = useAction();
  const submit = async (e: FormEvent<HTMLFormElement>) => {
    const v = values(e);
    const next = inside(new URLSearchParams(location.search).get("next"));
    if (await run(() => session.signIn(v.login!, v.password!))) router.push(next ?? to("/account"));
  };
  return (
    <Already>
      <form className="stack" method="post" onSubmit={submit}>
        {session.ended && <p className="notice gold" role="status">{t.account.ended}</p>}
        {session.unreachable && <p className="notice bad" role="alert">{t.errors.server_unavailable}</p>}
        <Field label={a.login} name="login" autoComplete="username" required maxLength={254} />
        <Field label={a.password} name="password" type="password" autoComplete="current-password" required maxLength={1024} />
        <ErrorNote error={error} />
        <button className="btn gold lg" disabled={busy}>{busy ? t.common.loading : a.signIn}</button>
        <p className="hint">{a.device}</p>
        <div className="row between"><Link href={to("/forgot")}>{a.forgot}</Link><span>{a.noAccount} <Link href={to("/register")}>{a.create}</Link></span></div>
      </form>
    </Already>
  );
}

export function RegisterForm() {
  const { t, to } = useText();
  const a = t.auth;
  const { busy, error, run } = useAction();
  const [done, setDone] = useState(false);
  if (done) return <div className="stack" role="status"><p className="notice good">{a.registered}</p><div><Link className="btn gold" href={to("/login")}>{a.signIn}</Link></div></div>;
  return (
    <Already>
      <form className="stack" method="post" onSubmit={async (e) => {
        const v = values(e);
        if (await run(() => online("auth/register", "POST", { username: v.username, email: v.email, password: v.password }))) setDone(true);
      }}>
        <Field label={a.username} hint={a.usernameHint} error={fieldText(t, error, "username")} name="username" autoComplete="username" required maxLength={20} />
        <Field label={a.email} hint={a.emailHint} error={fieldText(t, error, "email")} name="email" type="email" autoComplete="email" required maxLength={254} />
        <Field label={a.password} hint={a.passwordHint} error={fieldText(t, error, "password")} name="password" type="password" autoComplete="new-password" required maxLength={1024} />
        <ErrorNote error={error} />
        <button className="btn gold lg" disabled={busy}>{busy ? t.common.loading : a.create}</button>
        <div className="row between"><Link href={to("/privacy")}>{a.privacy}</Link><span>{a.haveAccount} <Link href={to("/login")}>{a.signIn}</Link></span></div>
      </form>
    </Already>
  );
}

export function ForgotForm() {
  const { t, to } = useText();
  const a = t.auth;
  const { busy, error, run } = useAction();
  const [step, setStep] = useState<"ask" | "code" | "done">("ask");
  const [email, setEmail] = useState("");
  if (step === "done") return <div className="stack" role="status"><p className="notice good">{a.resetDone}</p><div><Link className="btn gold" href={to("/login")}>{a.signIn}</Link></div></div>;
  if (step === "code")
    return (
      <form key="code" className="stack" method="post" onSubmit={async (e) => {
        const v = values(e);
        if (await run(() => online("auth/password/reset", "POST", { email, code: v.code!.trim(), new_password: v.password }))) setStep("done");
      }}>
        <p className="notice" role="status">{a.codeSent}</p>
        <Field label={a.code} name="code" autoComplete="one-time-code" required maxLength={16} />
        <Field label={a.newPassword} hint={a.passwordHint} error={fieldText(t, error, "new_password")} name="password" type="password" autoComplete="new-password" required maxLength={1024} />
        <ErrorNote error={error} />
        <button className="btn gold lg" disabled={busy}>{a.reset}</button>
        <button type="button" className="linkish" onClick={() => setStep("ask")}>{t.common.back}</button>
      </form>
    );
  return (
    <form key="ask" className="stack" method="post" onSubmit={async (e) => {
      const v = values(e);
      if (await run(() => online("auth/password/forgot", "POST", { email: v.email }))) {
        setEmail(v.email!);
        setStep("code");
      }
    }}>
      <Field label={a.email} error={fieldText(t, error, "email")} name="email" type="email" autoComplete="email" defaultValue={email} required maxLength={254} />
      <ErrorNote error={error} />
      <button className="btn gold lg" disabled={busy}>{a.send}</button>
      <Link href={to("/login")}>{t.common.back}</Link>
    </form>
  );
}
