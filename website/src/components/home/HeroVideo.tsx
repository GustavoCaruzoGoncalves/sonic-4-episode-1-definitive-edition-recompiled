"use client";
import { useEffect, useRef, useState } from "react";
import { PauseIcon, PlayIcon } from "../icons";

type Net = { saveData?: boolean; effectiveType?: string };

/**
 * The still is part of the page and is what loads first. The video follows by itself only when the
 * connection, the device and the visitor's settings allow; otherwise the button starts it.
 */
export function HeroVideo({ play, pause, label }: { play: string; pause: string; label: string }) {
  const [on, setOn] = useState(false);
  const [shown, setShown] = useState(false);
  const [paused, setPaused] = useState(true);
  const byHand = useRef(false);
  const video = useRef<HTMLVideoElement>(null);

  useEffect(() => {
    const net = (navigator as Navigator & { connection?: Net }).connection;
    const memory = (navigator as Navigator & { deviceMemory?: number }).deviceMemory ?? 8;
    const slow = net?.saveData || (net?.effectiveType !== undefined && net.effectiveType !== "4g");
    if (matchMedia("(prefers-reduced-motion: reduce)").matches || slow || memory < 3) return;
    let timer = 0;
    const later = () => (timer = window.setTimeout(() => setOn(true), 600));
    if (document.readyState === "complete") later();
    else window.addEventListener("load", later, { once: true });
    return () => {
      clearTimeout(timer);
      window.removeEventListener("load", later);
    };
  }, []);

  useEffect(() => {
    const v = video.current;
    if (!on || !v) return;
    const seen = new IntersectionObserver(([e]) => {
      if (!e?.isIntersecting) v.pause();
      else if (!byHand.current) void v.play().catch(() => {});
    });
    seen.observe(v);
    return () => seen.disconnect();
  }, [on]);

  const toggle = () => {
    byHand.current = !paused;
    if (!on) setOn(true);
    else if (paused) void video.current?.play().catch(() => {});
    else video.current?.pause();
  };
  return (
    <>
      {on && (
        <video ref={video} className="hero-video" data-shown={shown} muted loop playsInline preload="auto" aria-label={label}
          onPlaying={() => { setShown(true); setPaused(false); }} onPause={() => setPaused(true)}>
          <source src="/media/hero.webm" type='video/webm; codecs="av01.0.09M.08"' />
          <source src="/media/hero.mp4" type="video/mp4" />
        </video>
      )}
      <button type="button" className="round hero-toggle" onClick={toggle} aria-label={paused ? play : pause}>{paused ? <PlayIcon /> : <PauseIcon />}</button>
    </>
  );
}
