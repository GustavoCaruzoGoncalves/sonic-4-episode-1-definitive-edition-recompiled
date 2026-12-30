"use client";
import { useSyncExternalStore } from "react";

const listen = (f: () => void) => {
  window.addEventListener("hashchange", f);
  return () => window.removeEventListener("hashchange", f);
};
/** The open tab lives in the address, so it survives a reload and can be shared. */
export function useHashTab<T extends string>(tabs: readonly T[]): T {
  const hash = useSyncExternalStore(listen, () => location.hash.slice(1), () => "");
  return tabs.find((t) => t === hash) ?? tabs[0]!;
}
