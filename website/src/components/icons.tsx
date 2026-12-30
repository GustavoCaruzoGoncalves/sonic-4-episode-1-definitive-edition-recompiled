import type { PlatformId } from "@/lib/release-model";
import { ANDROID, TUX } from "./platform-paths";

const PATHS = {
  download: "M12 3v12m0 0 5-5m-5 5-5-5M4 20h16",
  arrow: "M4 12h15m0 0-6-6m6 6-6 6",
  external: "M14 4h6v6m0-6-9 9M18 14v6H4V6h6",
  menu: "M4 7h16M4 12h16M4 17h16",
  close: "m5 5 14 14M19 5 5 19",
  check: "m4 12.5 5 5L20 6.5",
  copy: "M9 9h11v11H9zM5 15H4V4h11v1",
  left: "m15 5-7 7 7 7",
  right: "m9 5 7 7-7 7",
  bell: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4zM10 21h4",
  trophy: "M7 4h10v5a5 5 0 0 1-10 0zM7 6H3v1a4 4 0 0 0 4 4M17 6h4v1a4 4 0 0 1-4 4M12 14v4m-4 3h8",
  lock: "M6 11h12v10H6zM8.5 11V7.5a3.5 3.5 0 0 1 7 0V11",
  up: "M7 11v9H4v-9zm0 0 4-7c1.7 0 2.4 1 2 3l-.6 3H19a1.6 1.6 0 0 1 1.6 2l-1.6 6.500a2 2 0 0 1-2 1.500H7",
  star: "m12 3 2.700 5.800 6.300.8-4.600 4.400 1.200 6.300L12 17.200l-5.600 3.100 1.200-6.300L3 9.600l6.300-.8z",
  globe: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18M3 12h18M12 3c5 5 5 13 0 18M12 3c-5 5-5 13 0 18",
  search: "M11 4a7 7 0 1 0 0 14 7 7 0 0 0 0-14m5.200 12.200L21 21",
} as const;

export function Icon({ name, size = 20, filled = false, className }: { name: keyof typeof PATHS; size?: number; filled?: boolean; className?: string }) {
  return (
    <svg className={className} width={size} height={size} viewBox="0 0 24 24" fill={filled ? "currentColor" : "none"} stroke="currentColor" strokeWidth="2.2" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
      <path d={PATHS[name]} />
    </svg>
  );
}
export const PlayIcon = ({ size = 20 }: { size?: number }) => (
  <svg width={size} height={size} viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M7 4.500v15l13-7.500z" /></svg>
);
export const PauseIcon = ({ size = 20 }: { size?: number }) => (
  <svg width={size} height={size} viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M6 4h4.500v16H6zM13.500 4H18v16h-4.500z" /></svg>
);

/**
 * Linux and Android use their own mascots, which anyone may use with credit. The Windows and Switch
 * logos are reserved trademarks, so those two are drawn for this site and do not copy them.
 */
export function PlatformIcon({ id, size = 40 }: { id: PlatformId; size?: number }) {
  const box = { width: size, height: size, viewBox: "0 0 24 24", fill: "currentColor", "aria-hidden": true };
  switch (id) {
    case "linux": return <svg {...box}><path d={TUX} /></svg>;
    case "android": return <svg {...box}><path d={ANDROID} /></svg>;
    // A desktop computer: screen with a window, stand and tower.
    case "windows": return <svg {...box}><path fillRule="evenodd" d="M1.500 3.500h14A1.500 1.500 0 0 1 17 5v10.500a1.500 1.500 0 0 1-1.500 1.500h-5v2h2.500v1.800H4V19h2.500v-2h-5A1.500 1.500 0 0 1 0 15.500V5a1.500 1.500 0 0 1 1.500-1.500m.5 2V15h13V5.500zm1.600 1.600h7.300v1.700H3.600zm0 2.600h7.300v3.700H3.600zM19.300 3.500h3.200A1.500 1.500 0 0 1 24 5v14.300a1.500 1.500 0 0 1-1.500 1.500h-3.200a1.500 1.500 0 0 1-1.500-1.500V5a1.500 1.500 0 0 1 1.500-1.500m.3 2.200v1.500h2.600V5.700zm0 2.700v1.500h2.600V8.400zm1.300 7.600a1.300 1.300 0 1 0 0 2.600 1.300 1.300 0 0 0 0-2.600" /></svg>;
    // A handheld console: grips with a direction pad and buttons around the screen.
    case "switch": return <svg {...box}><path fillRule="evenodd" d="M4.500 5.500h15A4.500 4.500 0 0 1 24 10v4a4.500 4.500 0 0 1-4.500 4.500h-15A4.500 4.500 0 0 1 0 14v-4a4.500 4.500 0 0 1 4.500-4.500M7 7.700v8.600h10V7.700zM2.900 9.800v1.300H1.600v1.500h1.300v1.300h1.500v-1.300h1.300v-1.500H4.400V9.800zm17.300-.4a1 1 0 1 0 0 2 1 1 0 0 0 0-2m0 3.600a1 1 0 1 0 0 2 1 1 0 0 0 0-2" /></svg>;
  }
}
