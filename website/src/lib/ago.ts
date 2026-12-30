import type { Content } from "@/content/en";
import { duration } from "./game";
import { fill } from "./i18n";

export function ago(t: Content, seconds: number): string {
  return seconds < 60 ? t.time.now : fill(t.time.ago, { t: duration(t, seconds) });
}
export const agoSince = (t: Content, iso: string) => ago(t, (Date.now() - Date.parse(iso)) / 1000);
