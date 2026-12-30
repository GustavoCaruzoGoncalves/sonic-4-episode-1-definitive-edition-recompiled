"use client";
import Link from "next/link";
import { useState, type ReactNode } from "react";
import { ago } from "@/lib/ago";
import { ApiError, online, useAction, useOnline } from "@/lib/client";
import { duration, stageName } from "@/lib/game";
import { fill } from "@/lib/i18n";
import type { Author, Friend, FriendList, FriendSettings, PublicProfile } from "@/lib/online/types";
import type { Content } from "@/content/en";
import { useText } from "../LangProvider";
import { Avatar } from "../ui/Avatar";
import { Ask, ErrorNote, Load } from "../ui/Bits";

const at = (name: string) => encodeURIComponent(name);

/** What a friend is doing, only from what the server chose to send. */
export function doing(t: Content, f: Friend): string {
  const x = t.account.friends;
  if (f.state === "playing") {
    const where = f.stage !== null ? stageName(t, f.stage) : f.in_menu ? x.inMenu : x.playing;
    return f.stage !== null && f.stage_seconds !== null ? `${where}, ${fill(x.for, { time: duration(t, f.stage_seconds) })}` : where;
  }
  if (f.state === "online") return x.online;
  return f.last_seen_seconds !== null ? fill(x.seen, { time: ago(t, f.last_seen_seconds) }) : x.offline;
}

export function Friends() {
  const { t } = useText();
  const f = t.account.friends;
  const list = useOnline<FriendList>("friends", 45_000);
  const { busy, error, run } = useAction();
  const [said, setSaid] = useState("");
  const [ask, setAsk] = useState<{ text: string; yes: string; job: () => Promise<unknown> } | null>(null);
  const act = async (job: () => Promise<unknown>, done = "") => {
    setSaid("");
    const ok = await run(job);
    // Even after an error: someone may have answered in the meantime.
    list.reload();
    if (ok) setSaid(done);
  };
  if (list.error instanceof ApiError && list.error.status === 404 && !list.data) return <p className="notice">{f.soon}</p>;
  return (
    <Load from={list}>
      {(d) => (
        <div className="friends">
          <div className="stack">
            <AddFriend onSent={(name, accepted) => { setSaid(fill(accepted ? f.accepted : f.sent, { name })); list.reload(); }} />
            {said && <p className="notice good" role="status">{said}</p>}
            <ErrorNote error={error} />
            {d.incoming.length > 0 && (
              <Group title={f.incoming} count={d.incoming.length}>
                {d.incoming.map((r) => (
                  <Person key={r.player.username} who={r.player}>
                    <button type="button" className="btn sm gold" disabled={busy} onClick={() => act(() => online(`friends/requests/${at(r.player.username)}/accept`, "POST"), fill(f.accepted, { name: r.player.display_name }))}>{f.accept}</button>
                    <button type="button" className="btn sm ghost" disabled={busy} onClick={() => act(() => online(`friends/requests/${at(r.player.username)}`, "DELETE"))}>{f.decline}</button>
                  </Person>
                ))}
              </Group>
            )}
            <Group title={f.title} note={fill(f.count, { n: d.friends.length, limit: d.limit })}>
              {d.friends.map((x) => (
                <Person key={x.player.username} who={x.player} state={x.state} line={doing(t, x)}>
                  <button type="button" className="linkish" disabled={busy} onClick={() => setAsk({ text: fill(f.removeAsk, { name: x.player.display_name }), yes: f.remove, job: () => online(`friends/by-name/${at(x.player.username)}`, "DELETE") })}>{f.remove}</button>
                  <button type="button" className="linkish" disabled={busy} onClick={() => setAsk({ text: fill(f.blockAsk, { name: x.player.display_name }), yes: f.block, job: () => online(`friends/blocks/${at(x.player.username)}`, "PUT") })}>{f.block}</button>
                </Person>
              ))}
              {d.friends.length === 0 && <li className="muted">{f.none}</li>}
            </Group>
            {d.outgoing.length > 0 && (
              <Group title={f.outgoing}>
                {d.outgoing.map((r) => <Person key={r.player.username} who={r.player}><button type="button" className="btn sm ghost" disabled={busy} onClick={() => act(() => online(`friends/requests/${at(r.player.username)}`, "DELETE"))}>{f.withdraw}</button></Person>)}
              </Group>
            )}
            {d.blocked.length > 0 && (
              <Group title={f.blocked}>
                {d.blocked.map((b) => <Person key={b.username} who={b}><button type="button" className="btn sm ghost" disabled={busy} onClick={() => act(() => online(`friends/blocks/${at(b.username)}`, "DELETE"))}>{f.unblock}</button></Person>)}
              </Group>
            )}
          </div>
          <aside className="stack">
            <Privacy settings={d.settings} onChange={(settings) => list.set({ ...d, settings })} />
            <p className="small muted">{f.siteNote}</p>
          </aside>
          {ask && <Ask text={ask.text} yes={ask.yes} busy={busy} onClose={() => setAsk(null)} onYes={async () => { await act(ask.job); setAsk(null); }} />}
        </div>
      )}
    </Load>
  );
}

function Group({ title, note, count, children }: { title: string; note?: string; count?: number; children: ReactNode }) {
  return <section><h2 className="group-title">{title}{note && <small className="muted">{note}</small>}{count !== undefined && <span className="badge">{count}</span>}</h2><ul className="people">{children}</ul></section>;
}
function Person({ who, state, line, children }: { who: Author; state?: Friend["state"]; line?: string; children: ReactNode }) {
  const { to } = useText();
  return (
    <li>
      <Avatar name={who.display_name} state={state} />
      <div className="person"><Link href={to(`/player/${at(who.username)}`)}>{who.display_name}</Link><span className="muted small">{line ?? `@${who.username}`}</span></div>
      <div className="row">{children}</div>
    </li>
  );
}

/** The server finds a player by the exact name only, so this looks one up before asking. */
function AddFriend({ onSent }: { onSent: (name: string, accepted: boolean) => void }) {
  const { t, to } = useText();
  const f = t.account.friends;
  const { busy, error, run, clear } = useAction();
  const [name, setName] = useState("");
  const [found, setFound] = useState<PublicProfile | null>(null);
  return (
    <section className="panel stack">
      <h2 className="group-title">{f.add}</h2>
      <form className="find" onSubmit={async (e) => {
        e.preventDefault();
        setFound(null);
        await run(async () => {
          const wanted = name.trim();
          if (!/^[A-Za-z0-9_-]{1,20}$/.test(wanted)) throw new ApiError(404, "unknown_player");
          try {
            setFound(await online<PublicProfile>(`profiles/${at(wanted)}`));
          } catch (x) {
            throw x instanceof ApiError && x.status === 404 ? new ApiError(404, "unknown_player") : x;
          }
        });
      }}>
        <label className="field"><span className="label">{f.name}</span><input className="input" value={name} onChange={(e) => { setName(e.target.value); setFound(null); clear(); }} required maxLength={20} autoCapitalize="none" autoComplete="off" spellCheck={false} aria-describedby="find-hint" /></label>
        <button className="btn" disabled={busy || !name.trim()}>{f.find}</button>
      </form>
      <p className="hint" id="find-hint">{f.hint}</p>
      <ErrorNote error={error} />
      {found && (
        <div className="found" role="status">
          <Avatar name={found.display_name} />
          <div className="person"><Link href={to(`/player/${at(found.username)}`)}>{found.display_name}</Link><span className="muted small">@{found.username}</span></div>
          <button type="button" className="btn gold sm" disabled={busy} onClick={() => run(async () => {
            const r = await online<{ accepted: boolean }>("friends/requests", "POST", { username: found.username });
            onSent(found.display_name, r.accepted);
            setFound(null);
            setName("");
          })}>{f.request}</button>
        </div>
      )}
    </section>
  );
}

function Privacy({ settings, onChange }: { settings: FriendSettings; onChange: (s: FriendSettings) => void }) {
  const { t } = useText();
  const f = t.account.friends;
  const { busy, error, run } = useAction();
  const keys = ["show_status", "show_stage", "show_time", "show_last_seen", "allow_requests"] as const;
  return (
    <section className="panel">
      <h2 className="group-title">{f.settings}</h2>
      <p className="small muted">{f.settingsLead}</p>
      {keys.map((k) => (
        <label key={k} className="check"><input type="checkbox" checked={settings[k]} disabled={busy || (k !== "show_status" && k !== "allow_requests" && !settings.show_status)}
          onChange={(e) => { const next = { ...settings, [k]: e.target.checked }; void run(async () => { await online("friends/settings", "PUT", next); onChange(next); }); }} />{f[k]}</label>
      ))}
      <ErrorNote error={error} />
    </section>
  );
}
