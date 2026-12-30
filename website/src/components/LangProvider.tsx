"use client";
import { createContext, useContext, type ReactNode } from "react";
import type { Content } from "@/content/en";
import { href, type Lang } from "@/lib/i18n";

/** Texts for client components: the server sends only the language of the page. */
export type ClientContent = Pick<Content, "nav" | "common" | "community" | "auth" | "account" | "player" | "errors" | "time" | "notFound" | "failure"> & { achievements: string[][] };
const Context = createContext<{ lang: Lang; t: ClientContent } | null>(null);
export function LangProvider(p: { lang: Lang; t: ClientContent; children: ReactNode }) {
  return <Context value={{ lang: p.lang, t: p.t }}>{p.children}</Context>;
}
export function useText() {
  const c = useContext(Context);
  if (!c) throw new Error("useText outside LangProvider");
  return { ...c, t: c.t as Content & ClientContent, to: (path: string) => href(c.lang, path) };
}
