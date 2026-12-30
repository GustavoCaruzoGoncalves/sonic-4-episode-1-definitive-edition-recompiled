"use client";
import Link from "next/link";
import { useState } from "react";
import { ApiError, fieldText, online, useAction, useOnline } from "@/lib/client";
import { fill, formatDate, formatNumber } from "@/lib/i18n";
import type { Page, Review, ReviewStats } from "@/lib/online/types";
import { Icon } from "../icons";
import { useText } from "../LangProvider";
import { useSession } from "../SessionProvider";
import { Ask, ErrorNote, Load, Pager } from "../ui/Bits";
import { Stars } from "./Stars";

const G = "sonic4-ep1";
export function Reviews() {
  const { lang, t, to } = useText();
  const r = t.community.reviews;
  const { user } = useSession();
  const [sort, setSort] = useState<keyof typeof r.sorts>("relevant");
  const [page, setPage] = useState(1);
  const stats = useOnline<ReviewStats>(`reviews/${G}/stats`);
  const list = useOnline<Page<Review>>(`reviews/${G}?page=${page}&per_page=10&sort=${sort}`);
  const changed = () => { stats.reload(); list.reload(); };
  return (
    <section aria-label={r.title} className="reviews">
      <aside className="stack">
        <Load from={stats}>
          {(s) => s.average === null ? <p>{r.none}</p> : (
            <div className="average">
              <b>{formatNumber(lang, Math.round(s.average * 10) / 10)}</b>
              <Stars n={s.average} label={fill(r.average, { n: formatNumber(lang, Math.round(s.average * 10) / 10) })} />
              <span className="muted">{fill(r.total, { n: s.total })}</span>
              <ol className="spread">
                {[5, 4, 3, 2, 1].map((n) => { const c = s.distribution[n - 1] ?? 0; return <li key={n}><span>{n}</span><span className="bar" aria-hidden="true"><i style={{ width: `${s.total ? (c / s.total) * 100 : 0}%` }} /></span><span>{c}</span></li>; })}
              </ol>
            </div>
          )}
        </Load>
        {user ? <MyReview onChange={changed} /> : user === null && <p><Link href={to("/login?next=" + encodeURIComponent(to("/community#reviews")))}>{r.sign}</Link></p>}
      </aside>
      <div className="stack">
        <label className="field sort"><span className="label">{r.sort}</span>
          <select className="input" value={sort} onChange={(e) => { setSort(e.target.value as typeof sort); setPage(1); }}>
            {Object.entries(r.sorts).map(([v, name]) => <option key={v} value={v}>{name}</option>)}
          </select>
        </label>
        <Load from={list}>
          {(data) => data.items.length === 0 ? <p className="center">{r.none}</p> : (
            <>
              <ul className="posts">
                {data.items.map((x) => (
                  <li key={x.id}>
                    <div className="post-head"><Link href={to(`/player/${encodeURIComponent(x.author.username)}`)}>{x.author.display_name}</Link><Stars n={x.stars} label={fill(r.star, { n: x.stars })} /><time className="muted small" dateTime={x.updated_at}>{formatDate(lang, x.updated_at)}</time></div>
                    {x.comment && <p className="user-text">{x.comment}</p>}
                  </li>
                ))}
              </ul>
              <Pager page={page} per={data.page.per_page} total={data.page.total} onPage={setPage} />
            </>
          )}
        </Load>
      </div>
    </section>
  );
}

function MyReview({ onChange }: { onChange: () => void }) {
  const mine = useOnline<Review>(`reviews/${G}/mine`);
  const none = mine.error instanceof ApiError && mine.error.code === "not_found";
  if (none) return <Editor key="new" review={null} onDone={() => { mine.reload(); onChange(); }} />;
  return <Load from={mine}>{(x) => <Editor key={x.updated_at} review={x} onDone={() => { mine.reload(); onChange(); }} />}</Load>;
}
function Editor({ review, onDone }: { review: Review | null; onDone: () => void }) {
  const { t } = useText();
  const r = t.community.reviews;
  const [stars, setStars] = useState(review?.stars ?? 0);
  const [text, setText] = useState(review?.comment ?? "");
  const [ask, setAsk] = useState(false);
  const { busy, error, run } = useAction();
  return (
    <>
      <form className="stack panel" onSubmit={async (e) => {
        e.preventDefault();
        if (await run(() => online(`reviews/${G}/mine`, "PUT", { stars, comment: text.trim() || null }))) onDone();
      }}>
        <h3>{r.yours}</h3>
        {review?.status === "in_review" && <p className="notice gold">{t.community.comments.review}</p>}
        <fieldset className="star-pick">
          <legend className="sr">{r.stars}</legend>
          {[1, 2, 3, 4, 5].map((n) => (
            <label key={n} data-on={n <= stars || undefined}>
              <input type="radio" name="stars" value={n} checked={stars === n} onChange={() => setStars(n)} required className="sr" />
              <span className="sr">{fill(r.star, { n })}</span><Icon name="star" size={30} filled={n <= stars} />
            </label>
          ))}
        </fieldset>
        <label className="field"><span className="label">{r.comment} <small className="muted">({t.common.optional})</small></span>
          <textarea className="input" value={text} maxLength={2000} onChange={(e) => setText(e.target.value)} /></label>
        {fieldText(t, error, "comment") ? <p className="error-text" role="alert">{fieldText(t, error, "comment")}</p> : <ErrorNote error={error} />}
        <div className="row"><button className="btn" disabled={busy || !stars}>{review ? r.update : r.publish}</button>
          {review && <button type="button" className="linkish" onClick={() => setAsk(true)}>{r.remove}</button>}</div>
      </form>
      {ask && <Ask text={`${r.remove}?`} yes={r.remove} busy={busy} onClose={() => setAsk(false)} onYes={async () => { const ok = await run(() => online(`reviews/${G}/mine`, "DELETE")); setAsk(false); if (ok) onDone(); }} />}
    </>
  );
}
