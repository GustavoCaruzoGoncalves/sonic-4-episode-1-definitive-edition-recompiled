import type { Content } from "./en";
import { ZONES } from "@/lib/game";
import { fill, type Lang } from "@/lib/i18n";

/** Everything shown was recorded or captured from the project itself, at 1920 × 1080. */
export const CLIPS = ["splash", "casino", "maze", "gear", "special"] as const;
export type ShotCategory = "game" | "launcher";
export interface Shot { id: string; src: string; category: ShotCategory; name: string }

/** Pictures with words in them exist once per language: name.LANG.jpg. */
export function shots(lang: Lang, t: Content): Shot[] {
  const s = t.gallery.shots;
  const act = (zone: number, n: number) => fill(s.act, { zone: `${ZONES[zone]} Zone`, act: fill(t.community.rankings.act, { n }) });
  const of = (category: ShotCategory, words: boolean) => (id: string, name: string): Shot => ({ id, category, name, src: `/media/shots/${id}${words ? `.${lang}` : ""}.jpg` });
  const plain = of("game", false), game = of("game", true), launcher = of("launcher", true);
  return [
    plain("splash-1", act(0, 1)), plain("splash-2", s.coast), plain("casino-1", act(1, 1)), plain("maze-1", act(2, 1)), plain("gear-1", act(3, 2)),
    plain("special-1", t.home.zones.items[4]!.name),
    game("title", s.title), game("stages", s.stages), game("card", s.card), game("pause", s.pause),
    launcher("launcher-home", s.home), launcher("launcher-achievements", s.achievements), launcher("launcher-graphics", s.graphics),
  ];
}
