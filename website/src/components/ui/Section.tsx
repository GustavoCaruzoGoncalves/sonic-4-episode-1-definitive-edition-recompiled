import type { ReactNode } from "react";

/** A section title set like the game's act cards: a number, a name and a cut edge. */
export function SectionHead({ title, lead, children }: { title: string; lead?: string; children?: ReactNode }) {
  return (
    <div className="section-head reveal">
      <h2>{title}</h2>
      {lead && <p className="lead">{lead}</p>}
      {children}
    </div>
  );
}
export function PageHead({ title, lead, media, children }: { title: string; lead?: string; media?: ReactNode; children?: ReactNode }) {
  return (
    <div className="page-head">
      <div className={media ? "wrap has-media" : "wrap"}>
        {media}
        <h1>{title}</h1>
        {lead && <p className="lead">{lead}</p>}
        {children}
      </div>
      <div className="checker" aria-hidden="true" />
    </div>
  );
}
