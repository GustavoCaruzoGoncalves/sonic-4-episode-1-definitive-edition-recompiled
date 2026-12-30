"use client";
import Link from "next/link";
import { agoSince } from "@/lib/ago";
import { online, useAction, useOnline } from "@/lib/client";
import { fill, formatDate, formatNumber } from "@/lib/i18n";
import type { AchievementList, GameStats, Notification, Page, PlayerRankings, SaveVersion } from "@/lib/online/types";
import type { Content } from "@/content/en";
import { Icon } from "../icons";
import { Records } from "../community/Player";
import { useText } from "../LangProvider";
import { useSession } from "../SessionProvider";
import { ErrorNote, Load } from "../ui/Bits";

const G = "sonic4-ep1";
export function Overview() {
  const { lang, t } = useText();
  const o = t.account.overview;
  const stats = useOnline<GameStats>(`game/${G}/stats`);
  const saves = useOnline<Page<SaveVersion>>(`saves/${G}/versions?per_page=10`);
  const n = (v: number) => formatNumber(lang, v);
  return (
    <div className="two">
      <section><h2 className="group-title">{o.progress}</h2>
        <Load from={stats}>
          {(s) => s.updated_at === null ? <p className="muted">{o.empty}</p> : (
            <>
              <dl className="facts big">
                <div><dt>{o.score}</dt><dd>{n(s.total_score)}</dd></div>
                <div><dt>{o.emeralds}</dt><dd>{s.emeralds}/7</dd></div>
                <div><dt>{o.acts}</dt><dd>{s.acts_recorded}/{s.act_count}</dd></div>
                <div><dt>{o.lives}</dt><dd>{n(s.lives)}</dd></div>
                <div><dt>{o.enemies}</dt><dd>{n(s.enemies_defeated)}</dd></div>
              </dl>
              <p className="small muted">{fill(o.updated, { date: formatDate(lang, s.updated_at) })}</p>
            </>
          )}
        </Load>
      </section>
      <section><h2 className="group-title">{o.history}</h2>
        <Load from={saves}>
          {(d) => d.items.length === 0 ? <p className="muted">–</p> : <ul className="lines">{d.items.map((s) => <li key={s.revision}><b>#{s.revision}</b><span>{formatDate(lang, s.created_at)}{s.device_name && ` ${fill(o.from, { device: s.device_name })}`}</span></li>)}</ul>}
        </Load>
      </section>
    </div>
  );
}

export function Achievements() {
  const { lang, t } = useText();
  const a = t.account.achievements;
  const list = useOnline<AchievementList>(`achievements/${G}`);
  return (
    <Load from={list}>
      {(d) => (
        <>
          <p className="lead">{fill(a.lead, { n: d.unlocked, total: d.total })}</p>
          <ul className="trophies">
            {d.achievements.map((x) => {
              const [name, how] = t.achievements[x.id] ?? ["?", ""];
              return (
                <li key={x.id} data-unlocked={x.unlocked} data-grade={x.grade}>
                  <Icon name={x.unlocked ? "trophy" : "lock"} size={34} />
                  <div><h3>{name}</h3><p>{how}</p>
                    <p className="small muted">{a.grades[x.grade]} · {x.unlocked && x.unlocked_at ? fill(a.unlockedOn, { date: formatDate(lang, x.unlocked_at) }) : a.locked}{x.server_verified && ` · ${a.confirmed}`}</p>
                    {!x.unlocked && x.progress !== null && x.target !== null && <div className="progress"><progress value={x.progress} max={x.target} aria-label={name} /><span className="small">{formatNumber(lang, x.progress)}/{formatNumber(lang, x.target)}</span></div>}
                  </div>
                </li>
              );
            })}
          </ul>
          <p className="small muted note">{a.note}</p>
        </>
      )}
    </Load>
  );
}

export function Results() {
  const { t } = useText();
  const { user } = useSession();
  const list = useOnline<PlayerRankings>(user ? `rankings/${G}/players/${encodeURIComponent(user.username)}` : null);
  return <section><h2 className="group-title">{t.account.results.title}</h2><Load from={list}>{(d) => (!d.total && d.records.length === 0 ? <p className="muted">{t.account.results.empty}</p> : <Records data={d} />)}</Load></section>;
}

const own = (n: Notification) => n.kind === "account" && n.subject === null && n.detail !== null;
/** Texts from the server are in English; the ones this site knows are written in the page's language. */
export function sentence(t: Content, n: Notification): string {
  const k = t.account.notifications.kinds;
  // Only these are the server's own codes; the detail of a reply is text another player wrote.
  const [what, name] = own(n) ? n.detail!.split(":") : [];
  if (what === "friend_request" && name) return fill(k.friend_request, { name });
  if (what === "friend_accepted" && name) return fill(k.friend_accepted, { name });
  if (what === "world_record") return k.world_record;
  if (what === "contender") return k.contender;
  if (n.kind === "comment_reply" && n.subject) return fill(k.comment_reply, { name: n.subject });
  if (n.kind === "account" && n.subject) return fill(k.new_device, { name: n.subject });
  if (n.kind === "sync_conflict" && n.subject) return fill(k.sync_conflict, { name: n.subject });
  return n.body ? `${n.title}: ${n.body}` : n.title;
}
export function Notifications() {
  const { t } = useText();
  const x = t.account.notifications;
  const list = useOnline<Page<Notification>>("notifications?per_page=30", 60_000);
  const { busy, error, run } = useAction();
  return (
    <Load from={list}>
      {(d) => d.items.length === 0 ? <p className="center">{x.none}</p> : (
        <section className="stack">
          <div className="row between"><h2 className="group-title">{x.title}</h2>
            {d.items.some((n) => !n.read) && <button type="button" className="btn ghost sm" disabled={busy} onClick={() => run(async () => { await online("notifications/read-all", "POST"); list.set({ ...d, items: d.items.map((n) => ({ ...n, read: true })) }); })}>{x.readAll}</button>}</div>
          <ErrorNote error={error} />
          <ul className="lines notes">
            {d.items.map((n) => (
              <li key={n.id} data-unread={!n.read || undefined}>
                <Icon name="bell" /><span>{own(n) && n.detail!.startsWith("friend_") ? <Link href="#friends">{sentence(t, n)}</Link> : sentence(t, n)}{!n.read && <span className="sr"> ({x.unread})</span>}</span>
                <time className="small muted" dateTime={n.created_at}>{agoSince(t, n.created_at)}</time>
              </li>
            ))}
          </ul>
        </section>
      )}
    </Load>
  );
}
