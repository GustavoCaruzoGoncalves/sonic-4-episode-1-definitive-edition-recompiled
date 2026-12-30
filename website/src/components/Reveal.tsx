"use client";
import { usePathname } from "next/navigation";
import { useEffect } from "react";

/** Slides elements marked `reveal` in as they enter the screen. One observer for the whole page. */
export function Reveal() {
  const path = usePathname();
  useEffect(() => {
    const seen = new IntersectionObserver(
      (entries) => {
        for (const e of entries)
          if (e.isIntersecting) {
            e.target.classList.add("in");
            seen.unobserve(e.target);
          }
      },
      { rootMargin: "0px 0px -8% 0px" },
    );
    const add = () => document.querySelectorAll(".reveal:not(.in)").forEach((el) => seen.observe(el));
    add();
    // Parts of a page can arrive after the page itself.
    const changes = new MutationObserver(add);
    changes.observe(document.getElementById("content") ?? document.body, { childList: true, subtree: true });
    return () => {
      seen.disconnect();
      changes.disconnect();
    };
  }, [path]);
  return null;
}
