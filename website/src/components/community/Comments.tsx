"use client";
import Link from "next/link";
import { useState } from "react";
import { agoSince } from "@/lib/ago";
import { fieldText, online, useAction, useOnline } from "@/lib/client";
import { fill } from "@/lib/i18n";
import type { Comment, Page } from "@/lib/online/types";
import { Icon } from "../icons";
import { useText } from "../LangProvider";
import { useSession } from "../SessionProvider";
import { Ask, ErrorNote, Load, Pager } from "../ui/Bits";

const G = "sonic4-ep1";
export function Comments() {
  const { t, to } = useText();
  const c = t.community.comments;
  const { user } = useSession();
  const [sort, setSort] = useState<keyof typeof c.sorts>("newest");
  const [page, setPage] = useState(1);
  const list = useOnline<Page<Comment>>(`comments/${G}?page=${page}&per_page=20&sort=${sort}`);
  return (
    <section aria-label={c.title} className="comments stack">
      {user ? <Write label={c.write} yes={c.publish} onSend={async (body) => { await online(`comments/${G}`, "POST", { body, parent_id: null }); list.reload(); }} />
        : user === null && <p><Link href={to("/login?next=" + encodeURIComponent(to("/community#comments")))}>{c.sign}</Link></p>}
      <div className="choice" role="group" aria-label={t.community.reviews.sort}>
        {Object.entries(c.sorts).map(([v, name]) => <button key={v} type="button" className="tab" aria-pressed={sort === v} onClick={() => { setSort(v as typeof sort); setPage(1); }}>{name}</button>)}
      </div>
      <Load from={list}>
        {(data) => data.items.length === 0 ? <p className="center">{c.none}</p> : (
          <>
            <ul className="posts">{data.items.map((x) => <Item key={x.id} x={x} onChange={list.reload} />)}</ul>
            <Pager page={page} per={data.page.per_page} total={data.page.total} onPage={setPage} />
          </>
        )}
      </Load>
    </section>
  );
}

function Write({ label, yes, start = "", onSend, onCancel }: { label: string; yes: string; start?: string; onSend: (body: string) => Promise<void>; onCancel?: () => void }) {
  const { t } = useText();
  const [body, setBody] = useState(start);
  const { busy, error, run } = useAction();
  const field = fieldText(t, error, "body");
  return (
    <form className="stack" onSubmit={async (e) => { e.preventDefault(); if (await run(() => onSend(body.trim()))) setBody(""); }}>
      <label className="field"><span className="label">{label}</span><textarea className="input" required maxLength={2000} value={body} onChange={(e) => setBody(e.target.value)} /></label>
      {field ? <p className="error-text" role="alert">{field}</p> : <ErrorNote error={error} />}
      <div className="row"><button className="btn sm" disabled={busy || !body.trim()}>{yes}</button>{onCancel && <button type="button" className="linkish" onClick={onCancel}>{t.common.cancel}</button>}</div>
    </form>
  );
}

function Item({ x, onChange, reply = false }: { x: Comment; onChange: () => void; reply?: boolean }) {
  const { t, to } = useText();
  const c = t.community.comments;
  const { user } = useSession();
  const [mode, setMode] = useState<"" | "reply" | "edit" | "delete" | "flag">("");
  const [open, setOpen] = useState(false);
  const [reason, setReason] = useState<keyof typeof c.reasons>("spam");
  const [flagged, setFlagged] = useState(false);
  const { busy, error, run } = useAction();
  const replies = useOnline<Page<Comment>>(open ? `comments/${G}/${x.id}/replies?per_page=50` : null);
  const gone = x.body === null;
  const act = async (job: () => Promise<unknown>) => { if (await run(job)) { setMode(""); onChange(); } };
  const react = (kind: "like" | "dislike") => act(() => x.my_reaction === kind ? online(`comments/by-id/${x.id}/reaction`, "DELETE") : online(`comments/by-id/${x.id}/reaction`, "PUT", { kind }));
  return (
    <li>
      <div className="post-head">
        {x.author ? <Link href={to(`/player/${encodeURIComponent(x.author.username)}`)}>{x.author.display_name}</Link> : <span className="muted">{c.deleted}</span>}
        <time className="muted small" dateTime={x.created_at}>{agoSince(t, x.created_at)}{x.edited_at && ` · ${c.edited}`}</time>
      </div>
      {x.status === "in_review" && <p className="notice gold small">{c.review}</p>}
      {mode === "edit" ? <Write label={c.edit} yes={t.common.save} start={x.body ?? ""} onCancel={() => setMode("")} onSend={async (body) => { await online(`comments/by-id/${x.id}`, "PATCH", { body }); setMode(""); onChange(); }} />
        : <p className={gone ? "muted" : "user-text"}>{gone ? (x.status === "hidden" ? c.hidden : c.removed) : x.body}</p>}
      {!gone && (
        <div className="post-actions">
          {(["like", "dislike"] as const).map((k) => (
            <button key={k} type="button" className="linkish" disabled={!user || x.mine || busy} aria-pressed={x.my_reaction === k} aria-label={`${c[k]}: ${k === "like" ? x.likes : x.dislikes}`} onClick={() => react(k)}>
              <Icon name="up" size={18} filled={x.my_reaction === k} className={k === "dislike" ? "flip" : undefined} />&nbsp;{k === "like" ? x.likes : x.dislikes}
            </button>
          ))}
          {user && !reply && <button type="button" className="linkish" onClick={() => setMode(mode === "reply" ? "" : "reply")}>{c.reply}</button>}
          {x.mine && <><button type="button" className="linkish" onClick={() => setMode("edit")}>{c.edit}</button><button type="button" className="linkish" onClick={() => setMode("delete")}>{c.remove}</button></>}
          {user && !x.mine && !flagged && <button type="button" className="linkish" onClick={() => setMode("flag")}>{c.flag}</button>}
        </div>
      )}
      {flagged && <p className="small" role="status">{c.flagged}</p>}
      <ErrorNote error={error} />
      {mode === "reply" && <Write label={c.reply} yes={c.publish} onCancel={() => setMode("")} onSend={async (body) => { await online(`comments/${G}`, "POST", { body, parent_id: x.id }); setMode(""); if (open) replies.reload(); setOpen(true); onChange(); }} />}
      {!reply && x.replies > 0 && <button type="button" className="linkish" aria-expanded={open} onClick={() => setOpen(!open)}>{open ? c.hide : fill(c.replies, { n: x.replies })}</button>}
      {open && <Load from={replies}>{(d) => <ul className="posts replies">{d.items.map((r) => <Item key={r.id} x={r} reply onChange={() => { replies.reload(); onChange(); }} />)}</ul>}</Load>}
      {mode === "delete" && <Ask text={`${c.remove}?`} yes={c.remove} busy={busy} onClose={() => setMode("")} onYes={() => act(() => online(`comments/by-id/${x.id}`, "DELETE"))} />}
      {mode === "flag" && (
        <Ask text={c.flagTitle} yes={c.flag} busy={busy} onClose={() => setMode("")} onYes={async () => { if (await run(() => online(`comments/by-id/${x.id}/flag`, "POST", { reason, details: null }))) setFlagged(true); setMode(""); }}>
          <div>{Object.entries(c.reasons).map(([v, name]) => <label key={v} className="check"><input type="radio" name="reason" checked={reason === v} onChange={() => setReason(v as typeof reason)} /> {name}</label>)}</div>
        </Ask>
      )}
    </li>
  );
}
