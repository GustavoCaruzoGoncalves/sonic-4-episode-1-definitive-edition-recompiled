"use client";
import { useState } from "react";
import { useOnline } from "@/lib/client";
import { ACTS, boardId, STAGES, stageName } from "@/lib/game";
import { fill } from "@/lib/i18n";
import type { BoardInfo, Ranking } from "@/lib/online/types";
import { Board } from "../home/Board";
import { useText } from "../LangProvider";
import { Load, Pager } from "../ui/Bits";

const PER = 25;
export function Rankings({ first }: { first: Ranking | null }) {
  const { lang, t } = useText();
  const r = t.community.rankings;
  const [stage, setStage] = useState<number | null>(null);
  const [metric, setMetric] = useState<BoardInfo["metric"]>("score");
  const [form, setForm] = useState<BoardInfo["form"]>("any");
  const [page, setPage] = useState(1);
  const board = boardId(stage, metric, form);
  const start = (page - 1) * PER + 1;
  const loaded = useOnline<Ranking>(`rankings/sonic4-ep1/boards/${board}?start=${start}&count=${PER}`);
  // The list that came with the page, until the first answer arrives.
  const initial = first && board === first.board.board && page === 1 && !loaded.data;
  const pick = <T,>(set: (v: T) => void) => (v: T) => { set(v); setPage(1); };
  const choices = <T extends string>(label: string, now: T, all: [T, string][], set: (v: T) => void) => (
    <div className="choice" role="group" aria-label={label}>
      {all.map(([v, name]) => <button key={v} type="button" className="tab" aria-pressed={now === v} onClick={() => set(v)}>{name}</button>)}
    </div>
  );
  return (
    <section aria-label={r.title}>
      <div className="board-filters">
        <label className="field"><span className="label">{r.stage}</span>
          <select className="input" value={stage ?? ""} onChange={(e) => pick(setStage)(e.target.value === "" ? null : Number(e.target.value))}>
            <option value="">{r.total}</option>
            {Array.from({ length: STAGES }, (_, i) => <option key={i} value={i}>{stageName(t, i)}</option>)}
          </select>
        </label>
        {stage !== null && choices(r.metric, metric, [["score", r.score], ["time", r.time]], pick(setMetric))}
        {stage !== null && stage < ACTS && choices(r.form, form, [["any", r.any], ["sonic", r.sonic], ["super", r.super]], pick(setForm))}
      </div>
      <Load from={initial ? { ...loaded, data: first } : loaded}>
        {(data) => (
          <>
            <p className="muted">{fill(r.players, { n: data.board.players })}</p>
            {data.entries.length ? <Board lang={lang} t={t} ranking={data} /> : <p className="center">{r.empty}</p>}
            {data.mine && !data.entries.some((e) => e.mine) && <div><h3>{r.yours}</h3><Board lang={lang} t={t} ranking={{ ...data, entries: [data.mine] }} /></div>}
            <Pager page={page} per={PER} total={data.board.players} onPage={setPage} />
          </>
        )}
      </Load>
      <p className="small muted note">{r.note}</p>
    </section>
  );
}
