"use client";
import Image from "next/image";
import { useEffect, useRef, useState, type KeyboardEvent, type PointerEvent } from "react";
import type { ShotCategory } from "@/content/media";
import { Icon } from "../icons";

interface Item { id: string; src: string; category: ShotCategory; name: string; open: string }
interface Text { all: string; categories: Record<ShotCategory, string>; viewer: string; close: string; previous: string; next: string }

export function Shots({ shots, text }: { shots: Item[]; text: Text }) {
  const [category, setCategory] = useState<ShotCategory | "all">("all");
  const [at, setAt] = useState<number | null>(null);
  const dialog = useRef<HTMLDialogElement>(null);
  const from = useRef(0);
  const list = category === "all" ? shots : shots.filter((s) => s.category === category);
  const current = at === null ? undefined : list[at];

  useEffect(() => {
    const d = dialog.current;
    if (!d) return;
    if (at !== null && !d.open) d.showModal();
    if (at === null && d.open) d.close();
  }, [at]);

  const move = (by: number) => setAt((i) => (i === null ? i : (i + by + list.length) % list.length));
  const keys = (e: KeyboardEvent) => {
    if (e.key === "ArrowRight") move(1);
    if (e.key === "ArrowLeft") move(-1);
  };
  const up = (e: PointerEvent) => {
    const by = e.clientX - from.current;
    if (e.pointerType === "touch" && Math.abs(by) > 50) move(by < 0 ? 1 : -1);
  };
  return (
    <>
      <div className="tabs">
        {(["all", ...Object.keys(text.categories)] as (ShotCategory | "all")[]).map((c) => (
          <button key={c} type="button" className="tab" aria-pressed={category === c} onClick={() => { setCategory(c); setAt(null); }}>{c === "all" ? text.all : text.categories[c]}</button>
        ))}
      </div>
      <ul className="shots">
        {list.map((s, i) => (
          <li key={s.id}>
            <button type="button" onClick={() => setAt(i)} aria-label={s.open}>
              <Image src={s.src} alt="" width={1920} height={1080} sizes="(max-width: 700px) 100vw, (max-width: 1100px) 50vw, 420px" />
              <span>{s.name}</span>
            </button>
          </li>
        ))}
      </ul>
      <dialog ref={dialog} className="viewer" aria-label={text.viewer} onClose={() => setAt(null)} onKeyDown={keys}
        onClick={(e) => e.target === e.currentTarget && setAt(null)}>
        {current && (
          <figure onPointerDown={(e) => (from.current = e.clientX)} onPointerUp={up}>
            <Image key={current.id} src={current.src} alt={current.name} width={1920} height={1080} sizes="100vw" quality={85} draggable={false} />
            <figcaption aria-live="polite">{current.name}<span>{at! + 1} / {list.length}</span></figcaption>
          </figure>
        )}
        <button type="button" className="round viewer-prev" aria-label={text.previous} onClick={() => move(-1)}><Icon name="left" /></button>
        <button type="button" className="round viewer-next" aria-label={text.next} onClick={() => move(1)}><Icon name="right" /></button>
        <button type="button" className="round viewer-close" aria-label={text.close} onClick={() => setAt(null)}><Icon name="close" /></button>
      </dialog>
    </>
  );
}
