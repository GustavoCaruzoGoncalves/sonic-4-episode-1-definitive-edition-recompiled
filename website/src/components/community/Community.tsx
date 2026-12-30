"use client";
import { useOnline } from "@/lib/client";
import { formatDate } from "@/lib/i18n";
import type { Announcement, Page, Ranking } from "@/lib/online/types";
import { useText } from "../LangProvider";
import { Load } from "../ui/Bits";
import { useHashTab } from "../ui/useHashTab";
import { Comments } from "./Comments";
import { Rankings } from "./Rankings";
import { Reviews } from "./Reviews";

const TABS = ["rankings", "reviews", "comments", "news"] as const;
export function Community({ first }: { first: Ranking | null }) {
  const { t } = useText();
  const tab = useHashTab(TABS);
  return (
    <>
      <nav className="tabs" aria-label={t.community.title}>
        {TABS.map((x) => <a key={x} href={`#${x}`} className="tab" aria-current={x === tab ? "page" : undefined}>{t.community.tabs[x]}</a>)}
      </nav>
      <div className="tab-body">
        {tab === "rankings" && <Rankings first={first} />}
        {tab === "reviews" && <Reviews />}
        {tab === "comments" && <Comments />}
        {tab === "news" && <News />}
      </div>
    </>
  );
}
function News() {
  const { lang, t } = useText();
  const list = useOnline<Page<Announcement>>("announcements");
  return <Load from={list}>{(d) => d.items.length === 0 ? <p className="center">{t.community.news.none}</p> : <ul className="posts">{d.items.map((n) => <li key={n.id}><div className="post-head"><h3>{n.title}</h3><time className="muted small">{formatDate(lang, n.published_at)}</time></div><p className="user-text">{n.body}</p></li>)}</ul>}</Load>;
}
