"use client";
import { useEffect, useState, type ReactNode } from "react";
import { detect } from "@/lib/detect";
import type { PlatformId } from "@/lib/release-model";
import { PlatformIcon } from "../icons";

interface Panel { id: PlatformId; name: string; body: ReactNode }
const fromHash = (panels: Panel[]) => panels.find((p) => `#${p.id}` === location.hash)?.id;

/** Without scripts every platform is on the page, one after the other. */
export function PlatformTabs({ panels, label, suggested }: { panels: Panel[]; label: string; suggested: string }) {
  const [at, setAt] = useState<PlatformId>("windows");
  const [mine, setMine] = useState<PlatformId | null>(null);
  useEffect(() => {
    // Known only in the browser, so the choice made on the server is replaced here.
    const found = detect(navigator.userAgent);
    setMine(found);
    setAt(fromHash(panels) ?? found ?? "windows");
    const changed = () => setAt((old) => fromHash(panels) ?? old);
    window.addEventListener("hashchange", changed);
    return () => window.removeEventListener("hashchange", changed);
    // eslint-disable-next-line react-hooks/exhaustive-deps -- the list never changes while the page is open
  }, []);
  return (
    <div className="platform-tabs">
      <nav className="platform-pick" aria-label={label}>
        {panels.map((p) => (
          <a key={p.id} href={`#${p.id}`} aria-current={at === p.id ? "true" : undefined}
            onClick={(e) => { e.preventDefault(); setAt(p.id); history.replaceState(null, "", `#${p.id}`); }}>
            <PlatformIcon id={p.id} size={34} /><span><b>{p.name}</b>{mine === p.id && <small>{suggested}</small>}</span>
          </a>
        ))}
      </nav>
      {panels.map((p) => <section key={p.id} id={p.id} className="platform-panel" data-on={at === p.id} aria-label={p.name}>{p.body}</section>)}
    </div>
  );
}
