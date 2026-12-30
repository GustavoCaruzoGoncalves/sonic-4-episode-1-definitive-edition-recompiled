"use client";
import { useRouter } from "next/navigation";
import { useState, type FormEvent } from "react";
import { fieldText, online, useAction, useOnline } from "@/lib/client";
import { fill, formatDate } from "@/lib/i18n";
import type { Device, LoginEvent, Page } from "@/lib/online/types";
import { useText } from "../LangProvider";
import { useSession } from "../SessionProvider";
import { Ask, ErrorNote, Field, Load } from "../ui/Bits";

const values = (e: FormEvent<HTMLFormElement>) => {
  e.preventDefault();
  return Object.fromEntries(new FormData(e.currentTarget)) as Record<string, string>;
};

export function Settings() {
  return <div className="two"><Profile /><div className="stack"><Email /><Delete /></div></div>;
}
function Profile() {
  const { t } = useText();
  const s = t.account.settings;
  const { user, refresh } = useSession();
  const { busy, error, run } = useAction();
  const [saved, setSaved] = useState(false);
  if (!user) return null;
  const p = user.profile;
  return (
    <form className="panel stack" onChange={() => setSaved(false)} onSubmit={async (e) => {
      const v = values(e);
      const ok = await run(() => online("profiles/me", "PUT", { display_name: v.display_name!.trim(), bio: v.bio!.trim(), visibility: v.visible ? "public" : "private", show_achievements: !!v.show_achievements, show_progress: !!v.show_progress }));
      if (ok) { await refresh(); setSaved(true); }
    }}>
      <h2 className="group-title">{s.profile}</h2>
      <Field label={s.displayName} name="display_name" defaultValue={p.display_name} required maxLength={32} autoCapitalize="words" error={fieldText(t, error, "display_name")} />
      <label className="field"><span className="label">{s.bio}</span><textarea className="input" name="bio" defaultValue={p.bio} maxLength={500} /></label>
      {fieldText(t, error, "bio") && <p className="error-text">{fieldText(t, error, "bio")}</p>}
      <div>
        <label className="check"><input type="checkbox" name="visible" defaultChecked={p.visibility === "public"} />{s.visibility}</label>
        <label className="check"><input type="checkbox" name="show_achievements" defaultChecked={p.show_achievements} />{s.showAchievements}</label>
        <label className="check"><input type="checkbox" name="show_progress" defaultChecked={p.show_progress} />{s.showProgress}</label>
      </div>
      <ErrorNote error={error} />
      <div className="row"><button className="btn" disabled={busy}>{t.common.save}</button>{saved && <span role="status">{t.common.saved}</span>}</div>
    </form>
  );
}
function Email() {
  const { t } = useText();
  const s = t.account.settings;
  const { user, refresh } = useSession();
  const { busy, error, run } = useAction();
  const [step, setStep] = useState<"ask" | "code" | "done">("ask");
  if (!user) return null;
  return (
    <form key={step} className="panel stack" onSubmit={async (e) => {
      const v = values(e);
      if (step === "ask") { if (await run(() => online("auth/email/change", "POST", { current_password: v.password, new_email: v.email }))) setStep("code"); }
      else if (await run(() => online("auth/email/change/confirm", "POST", { code: v.code!.trim() }))) { await refresh(); setStep("done"); }
    }}>
      <h2 className="group-title">{s.emailTitle}</h2>
      <p>{fill(s.current, { email: user.email })}</p>
      {step === "done" && <p className="notice good" role="status">{s.changed}</p>}
      {step === "ask" && <><Field label={s.newEmail} name="email" type="email" autoComplete="email" required error={fieldText(t, error, "new_email") ?? fieldText(t, error, "email")} /><Field label={s.password} name="password" type="password" autoComplete="current-password" required /></>}
      {step === "code" && <Field label={t.auth.code} name="code" autoComplete="one-time-code" required maxLength={16} />}
      <ErrorNote error={error} />
      {step !== "done" && <div><button className="btn" disabled={busy}>{step === "ask" ? s.change : s.confirmChange}</button></div>}
    </form>
  );
}
function Delete() {
  const { t, to } = useText();
  const s = t.account.settings;
  const { forget } = useSession();
  const router = useRouter();
  const { busy, error, run } = useAction();
  const [ask, setAsk] = useState(false);
  const [password, setPassword] = useState("");
  return (
    <section className="panel stack">
      <h2 className="group-title">{s.deleteTitle}</h2>
      <p>{s.deleteText}</p>
      <div><button type="button" className="btn danger" onClick={() => setAsk(true)}>{s.delete}</button></div>
      {ask && (
        <Ask text={s.deleteAsk} yes={s.delete} busy={busy || !password} onClose={() => { setAsk(false); setPassword(""); }} onYes={async () => { if (await run(() => online("users/me", "DELETE", { password }))) { forget(); router.push(to("/")); } }}>
          <Field label={s.password} type="password" autoComplete="current-password" value={password} onChange={(e) => setPassword(e.target.value)} required />
          <ErrorNote error={error} />
        </Ask>
      )}
    </section>
  );
}

export function Security() {
  const { lang, t } = useText();
  const s = t.account.security;
  const devices = useOnline<Device[]>("devices");
  const logins = useOnline<LoginEvent[]>("users/me/logins");
  const { busy, error, run } = useAction();
  const [ask, setAsk] = useState<Device | null>(null);
  const [said, setSaid] = useState("");
  const act = async (job: () => Promise<unknown>, done = "") => { setSaid(""); if (await run(job)) { devices.reload(); setSaid(done); } };
  return (
    <div className="two">
      <section className="stack"><h2 className="group-title">{s.devices}</h2>
        <ErrorNote error={error} />{said && <p className="notice good" role="status">{said}</p>}
        <Load from={devices}>
          {(list) => (
            <>
              <ul className="lines">
                {list.map((d) => (
                  <li key={d.id}>
                    <span><b>{d.name}</b><br /><small className="muted">{d.current ? s.current : `${d.signed_in ? `${s.signedIn} · ` : ""}${fill(s.lastSeen, { date: formatDate(lang, d.last_seen_at) })}`}</small></span>
                    {!d.current && <span className="row">{d.signed_in && <button type="button" className="linkish" disabled={busy} onClick={() => act(() => online(`devices/${d.id}/sign-out`, "POST"))}>{s.signOut}</button>}<button type="button" className="linkish" disabled={busy} onClick={() => setAsk(d)}>{s.unlink}</button></span>}
                  </li>
                ))}
              </ul>
              {list.some((d) => !d.current && d.signed_in) && <div><button type="button" className="btn ghost sm" disabled={busy} onClick={() => act(() => online("devices/sign-out-others", "POST"), s.othersDone)}>{s.others}</button></div>}
            </>
          )}
        </Load>
        {ask && <Ask text={fill(s.unlinkAsk, { name: ask.name })} yes={s.unlink} busy={busy} onClose={() => setAsk(null)} onYes={async () => { await act(() => online(`devices/${ask.id}`, "DELETE")); setAsk(null); }} />}
        <h2 className="group-title">{s.logins}</h2>
        <Load from={logins}>
          {(list) => <ul className="lines">{list.slice(0, 10).map((l, i) => <li key={i}><span>{l.success ? s.ok : <span className="error-text">{s.failed}</span>}{l.device_name && ` · ${l.device_name}`}</span><time className="small muted" dateTime={l.at}>{formatDate(lang, l.at)}</time></li>)}</ul>}
        </Load>
      </section>
      <Password onDone={devices.reload} />
    </div>
  );
}
function Password({ onDone }: { onDone: () => void }) {
  const { t } = useText();
  const { busy, error, run } = useAction();
  const [done, setDone] = useState(0);
  return (
    <form key={done} className="panel stack" onSubmit={async (e) => {
      const v = values(e);
      if (await run(() => online("auth/password/change", "POST", { current_password: v.current, new_password: v.next }))) { setDone(done + 1); onDone(); }
    }}>
      <h2 className="group-title">{t.account.security.password}</h2>
      <Field label={t.account.settings.password} name="current" type="password" autoComplete="current-password" required />
      <Field label={t.auth.newPassword} hint={t.auth.passwordHint} error={fieldText(t, error, "new_password")} name="next" type="password" autoComplete="new-password" required maxLength={1024} />
      <ErrorNote error={error} />
      {done > 0 && !error && <p className="notice good" role="status">{t.account.security.passwordDone}</p>}
      <div><button className="btn" disabled={busy}>{t.account.security.password}</button></div>
    </form>
  );
}
