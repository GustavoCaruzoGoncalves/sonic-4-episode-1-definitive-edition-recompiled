import type { PlatformId } from "./release-model";

export function detect(ua: string): PlatformId | null {
  if (/Nintendo Switch/i.test(ua)) return "switch";
  if (/Android/i.test(ua)) return "android";
  if (/Windows/i.test(ua)) return "windows";
  if (/Linux|X11/i.test(ua) && !/CrOS/i.test(ua)) return "linux";
  return null;
}
