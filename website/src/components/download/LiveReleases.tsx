"use client";
import { useRouter } from "next/navigation";
import { useEffect, useRef } from "react";

const EVERY = 20_000;
/** Keeps an open page equal to GitHub: asks the site for the current version and redraws when it changed. */
export function LiveReleases({ version, text }: { version: string; text?: string }) {
  const router = useRouter();
  const shown = useRef(version);
  useEffect(() => { shown.current = version; }, [version]);
  useEffect(() => {
    let last = Date.now();
    const check = async () => {
      if (document.hidden) return;
      last = Date.now();
      try {
        const res = await fetch("/api/releases", { cache: "no-store" });
        if (res.ok && (await res.json()).version !== shown.current) router.refresh();
      } catch { /* the next turn tries again */ }
    };
    const timer = setInterval(check, EVERY);
    const back = () => { if (Date.now() - last > 5000) void check(); };
    document.addEventListener("visibilitychange", back);
    return () => { clearInterval(timer); document.removeEventListener("visibilitychange", back); };
  }, [router]);
  return text ? <p className="live-note"><i aria-hidden="true" /> {text}</p> : null;
}
