"use client";
import Link from "next/link";
import { useState } from "react";
import { ApiError, online, useAction, useOnline } from "@/lib/client";
import { formatTime, stageName } from "@/lib/game";
import { fill, formatDate, formatNumber } from "@/lib/i18n";
import type { FriendList, PersonalRecord, PlayerRankings, PublicProfile } from "@/lib/online/types";
import { Icon } from "../icons";
import { useText } from "../LangProvider";
import { useSession } from "../SessionProvider";
import { Avatar } from "../ui/Avatar";
import { ErrorNote, Load } from "../ui/Bits";

export function Records({ data }: { data: PlayerRankings }) {
  const { lang, t } = useText();
  const r = t.community.rankings;
  const metric = (x: PersonalRecord) => (x.board.metric === "time" ? formatTime(x.value) : formatNumber(lang, x.value));
  if (!data.total && data.records.length === 0) return <p className="muted">{t.player.noRecords}</p>;
  const rows = [...(data.total ? [data.total] : []), ...data.records.filter((x) => x.board.form === "any")];
  return (
    <div className="table-scroll" tabIndex={0}><table className="board">
      <thead><tr><th scope="col">{r.rank}</th><th scope="col">{r.stage}</th><th scope="col">{r.result}</th></tr></thead>
      <tbody>{rows.map((x) => <tr key={x.board.board} data-rank={x.rank}><td>{x.rank}</td><td>{x.board.stage === null ? r.total : `${stageName(t, x.board.stage)}, ${x.board.metric === "time" ? r.time : r.score}`}</td><td>{metric(x)}</td></tr>)}</tbody>
    </table></div>
  );
}

export function Player({ name }: { name: string }) {
  const { lang, t } = useText();
  const p = t.player;
  const { user } = useSession();
  const path = encodeURIComponent(name);
  const profile = useOnline<PublicProfile>(/^[A-Za-z0-9_-]{1,20}$/.test(name) ? `profiles/${path}` : null);
  const shown = profile.data && !profile.data.is_private;
  const ranks = useOnline<PlayerRankings>(shown ? `rankings/sonic4-ep1/players/${path}` : null);
  const missing = !/^[A-Za-z0-9_-]{1,20}$/.test(name) || (profile.error instanceof ApiError && profile.error.status === 404);
  if (missing) return <p className="center lead">{p.missing}</p>;
  return (
    <Load from={profile}>
      {(d) => (
        <div className="player">
          <header>
            <Avatar name={d.display_name} big />
            <div><h1>{d.display_name}</h1><p className="muted">@{d.username}{d.member_since && <> · {fill(p.since, { date: formatDate(lang, d.member_since) })}</>}</p></div>
            {user && user.username.toLowerCase() !== d.username.toLowerCase() && <AddFriend name={d.username} />}
          </header>
          {d.is_private ? <p className="notice"><Icon name="lock" /> {p.private}</p> : (
            <>
              {d.bio && <p className="lead user-text">{d.bio}</p>}
              <div className="player-grid">
                <section><h2>{p.records}</h2><Load from={ranks}>{(x) => <Records data={x} />}</Load></section>
                <div className="stack">
                  <section><h2>{p.progress}</h2>
                    {d.progress ? <dl className="facts"><div><dt>{p.score}</dt><dd>{formatNumber(lang, d.progress.total_score)}</dd></div><div><dt>{p.emeralds}</dt><dd>{d.progress.emeralds}/7</dd></div><div><dt>{p.acts}</dt><dd>{d.progress.acts_recorded}/{d.progress.act_count}</dd></div></dl> : <p className="muted">{p.hidden}</p>}
                  </section>
                  <section><h2>{p.achievements}</h2>
                    {d.achievements ? <ul className="mini-trophies">{d.achievements.map((a) => <li key={a.id} data-grade={a.grade}><Icon name="trophy" size={22} />{t.achievements[a.id]?.[0]}</li>)}{d.achievements.length === 0 && <li className="muted">0/12</li>}</ul> : <p className="muted">{p.hidden}</p>}
                  </section>
                </div>
              </div>
            </>
          )}
        </div>
      )}
    </Load>
  );
}

function AddFriend({ name }: { name: string }) {
  const { t, to } = useText();
  const list = useOnline<FriendList>("friends");
  const { busy, error, run } = useAction();
  const [answer, setAnswer] = useState("");
  const same = (n: string) => n.toLowerCase() === name.toLowerCase();
  if (!list.data) return null;
  if (answer) return <p className="notice good" role="status">{answer}</p>;
  if (list.data.friends.some((f) => same(f.player.username))) return <Link className="tag good" href={to("/account#friends")}><Icon name="check" size={16} /> {t.account.friends.title}</Link>;
  if (list.data.outgoing.some((f) => same(f.player.username))) return <span className="tag">{t.account.friends.outgoing}</span>;
  if (list.data.blocked.some((f) => same(f.username))) return <span className="tag red">{t.account.friends.blocked}</span>;
  return (
    <div className="stack">
      <button type="button" className="btn gold" disabled={busy} onClick={() => run(async () => {
        const r = await online<{ accepted: boolean }>("friends/requests", "POST", { username: name });
        setAnswer(r.accepted ? t.player.nowFriends : t.player.sent);
      })}>{t.player.add}</button>
      <ErrorNote error={error} />
    </div>
  );
}
