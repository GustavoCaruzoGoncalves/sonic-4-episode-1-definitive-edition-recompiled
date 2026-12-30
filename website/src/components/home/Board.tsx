import Link from "next/link";
import type { Content } from "@/content/en";
import { formatNumber, href, type Lang } from "@/lib/i18n";
import { formatTime } from "@/lib/game";
import type { Ranking } from "@/lib/online/types";

/** Rows of a ranking, as the server gave them. */
export function Board({ lang, t, ranking }: { lang: Lang; t: Content; ranking: Ranking }) {
  const r = t.community.rankings;
  const time = ranking.board.metric === "time";
  return (
    <table className="board">
      <thead><tr><th scope="col">{r.rank}</th><th scope="col">{r.player}</th><th scope="col">{time ? r.time : r.score}</th></tr></thead>
      <tbody>
        {ranking.entries.map((e) => (
          <tr key={e.position} data-rank={e.rank} data-mine={e.mine || undefined}>
            <td>{e.rank}</td>
            <td><Link href={href(lang, `/player/${encodeURIComponent(e.username)}`)}>{e.display_name}</Link>{e.super_sonic && <span className="tag gold">{r.super}</span>}</td>
            <td>{time ? formatTime(e.value) : formatNumber(lang, e.value)}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}
