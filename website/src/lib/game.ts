import type { Content } from "@/content/en";
import { fill } from "./i18n";
import type { BoardInfo } from "./online/types";

/** Stages as the game numbers them: 0-16 are the acts, 17-23 the special stages. */
export const ZONES = ["Splash Hill", "Casino Street", "Lost Labyrinth", "Mad Gear", "E.G.G. Station"] as const;
export const ACTS = 17;
export const STAGES = 24;

export function stageName(t: Content, stage: number): string {
  const r = t.community.rankings;
  if (stage >= ACTS) return fill(r.special, { n: stage - ACTS + 1 });
  if (stage === ACTS - 1) return `${ZONES[4]} – ${r.boss}`;
  const act = stage % 4;
  return `${ZONES[Math.floor(stage / 4)]} – ${act === 3 ? r.boss : fill(r.act, { n: act + 1 })}`;
}

/** Number of a board: see contracts/src/rankings.rs. `null` is the total of all stages. */
export function boardId(stage: number | null, metric: BoardInfo["metric"], form: BoardInfo["form"]): number {
  if (stage === null) return 116;
  const score = metric === "score" ? 1 : 0;
  if (stage >= ACTS) return 6 * ACTS + 2 * (stage - ACTS) + score;
  return 6 * stage + 3 * score + { any: 0, sonic: 1, super: 2 }[form];
}

/** 1'23"45, as the game writes a time: 60 frames a second, shown as 0 to 59 over 59. */
export function formatTime(frames: number): string {
  const seconds = Math.floor(frames / 60);
  const two = (n: number) => String(n).padStart(2, "0");
  return `${Math.floor(seconds / 60)}'${two(seconds % 60)}"${two(Math.min(99, Math.floor(((frames % 60) * 100) / 59)))}`;
}

export const GRADES = ["bronze", "bronze", "bronze", "bronze", "bronze", "bronze", "bronze", "bronze", "silver", "silver", "silver", "gold"] as const;

export function duration(t: Content, seconds: number): string {
  if (seconds < 60) return fill(t.time.seconds, { n: Math.max(0, Math.floor(seconds)) });
  if (seconds < 3600) return fill(t.time.minutes, { n: Math.floor(seconds / 60) });
  if (seconds < 86400) return fill(t.time.hours, { n: Math.floor(seconds / 3600) });
  return fill(t.time.days, { n: Math.floor(seconds / 86400) });
}
