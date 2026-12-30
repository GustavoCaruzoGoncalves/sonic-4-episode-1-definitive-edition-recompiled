"use client";
import { useState } from "react";
import { Icon } from "../icons";

export function Copy({ text, label, done }: { text: string; label: string; done: string }) {
  const [ok, setOk] = useState(false);
  return (
    <button type="button" className="linkish" onClick={async () => {
      try {
        await navigator.clipboard.writeText(text);
        setOk(true);
        setTimeout(() => setOk(false), 2000);
      } catch { /* the text is on the page and can be selected */ }
    }}>
      <Icon name={ok ? "check" : "copy"} size={17} />&nbsp;<span aria-live="polite">{ok ? done : label}</span>
    </button>
  );
}
