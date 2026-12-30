import Image from "next/image";
import type { ReactNode } from "react";

export function AuthPage({ title, lead, children }: { title: string; lead: string; children: ReactNode }) {
  return (
    <div className="auth">
      <Image src="/media/shots/splash-1.jpg" alt="" fill sizes="100vw" priority />
      <div className="auth-card">
        <h1>{title}</h1>
        <p>{lead}</p>
        {children}
      </div>
    </div>
  );
}
