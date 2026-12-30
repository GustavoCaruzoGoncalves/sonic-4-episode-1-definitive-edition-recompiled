"use client";
import { useRef, useState, type KeyboardEvent } from "react";
import { Clip } from "../Clip";

export interface Zone { id: string; name: string; text: string; play: string }

/** One zone at a time. Choosing a zone is what loads its video. */
export function Zones({ zones, label, pause, unsupported }: { zones: Zone[]; label: string; pause: string; unsupported: string }) {
  const [at, setAt] = useState(0);
  const [asked, setAsked] = useState(false);
  const tabs = useRef<(HTMLButtonElement | null)[]>([]);
  const choose = (i: number) => {
    setAt(i);
    setAsked(!matchMedia("(prefers-reduced-motion: reduce)").matches);
  };
  const keys = (e: KeyboardEvent) => {
    const to = { ArrowRight: at + 1, ArrowDown: at + 1, ArrowLeft: at - 1, ArrowUp: at - 1, Home: 0, End: zones.length - 1 }[e.key];
    if (to === undefined) return;
    e.preventDefault();
    const next = (to + zones.length) % zones.length;
    choose(next);
    tabs.current[next]?.focus();
  };
  const z = zones[at]!;
  return (
    <div className="zones">
      <div className="zone-list" role="tablist" aria-label={label} onKeyDown={keys}>
        {zones.map((zone, i) => (
          <button key={zone.id} ref={(el) => { tabs.current[i] = el; }} type="button" role="tab" id={`zone-${zone.id}`} aria-selected={i === at} aria-controls="zone-panel" tabIndex={i === at ? 0 : -1} onClick={() => choose(i)}>
            {zone.name}
          </button>
        ))}
      </div>
      <div className="zone-panel" role="tabpanel" id="zone-panel" aria-labelledby={`zone-${z.id}`}>
        <Clip key={z.id} id={z.id} width={1920} height={1080} name={z.name} play={z.play} pause={pause} unsupported={unsupported} auto={asked} />
        <p>{z.text}</p>
      </div>
    </div>
  );
}
