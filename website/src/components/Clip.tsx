"use client";
import Image from "next/image";
import { useEffect, useRef, useState } from "react";
import { PauseIcon, PlayIcon } from "./icons";

interface Props { id: string; width: number; height: number; name: string; play: string; pause: string; unsupported: string; auto?: boolean; sizes?: string }

/** A gameplay clip. Only the still is loaded until the visitor asks for the video. */
export function Clip({ id, width, height, name, play, pause, unsupported, auto = false, sizes = "(max-width: 1240px) 100vw, 1240px" }: Props) {
  const [on, setOn] = useState(auto);
  const [paused, setPaused] = useState(false);
  const [failed, setFailed] = useState(false);
  const video = useRef<HTMLVideoElement>(null);
  useEffect(() => {
    const v = video.current;
    if (!on || !v) return;
    // Nothing plays where nobody is looking.
    const seen = new IntersectionObserver(([e]) => {
      if (!e?.isIntersecting) v.pause();
    });
    seen.observe(v);
    return () => seen.disconnect();
  }, [on]);
  return (
    <div className="clip" style={{ aspectRatio: `${width}/${height}` }}>
      <Image src={`/media/clips/${id}.jpg`} alt="" fill sizes={sizes} quality={85} />
      {on && !failed && (
        <video ref={video} autoPlay muted loop playsInline aria-label={name} onPlay={() => setPaused(false)} onPause={() => setPaused(true)}>
          <source src={`/media/clips/${id}.webm`} type='video/webm; codecs="av01.0.09M.08"' />
          <source src={`/media/clips/${id}.mp4`} type="video/mp4" onError={() => setFailed(true)} />
        </video>
      )}
      {failed ? <p className="clip-failed">{unsupported}</p> : !on ? (
        <button type="button" className="clip-play" onClick={() => setOn(true)} aria-label={play}><span><PlayIcon size={34} /></span></button>
      ) : (
        <button type="button" className="round clip-toggle" aria-label={paused ? play : pause} onClick={() => (paused ? void video.current?.play() : video.current?.pause())}>
          {paused ? <PlayIcon /> : <PauseIcon />}
        </button>
      )}
    </div>
  );
}
