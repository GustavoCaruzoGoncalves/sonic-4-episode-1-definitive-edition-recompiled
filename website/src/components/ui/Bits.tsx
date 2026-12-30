"use client";
import { useEffect, useId, useRef, useState, type InputHTMLAttributes, type ReactNode } from "react";
import { errorText, type Loaded } from "@/lib/client";
import { useText } from "../LangProvider";

export function Loading() {
  const { t } = useText();
  return <div className="center" role="status"><span className="spinner" /><span className="muted">{t.common.loading}</span></div>;
}
export function Failed({ error, retry }: { error: unknown; retry: () => void }) {
  const { t } = useText();
  return <div className="center" role="alert"><p>{errorText(t, error)}</p><button type="button" className="btn sm" onClick={retry}>{t.common.retry}</button></div>;
}
/** Loading, error or content: the three states of everything that comes from the server. */
export function Load<T>({ from, children }: { from: Loaded<T>; children: (data: T) => ReactNode }) {
  if (from.data !== undefined) return <>{children(from.data)}</>;
  if (from.error !== undefined) return <Failed error={from.error} retry={from.reload} />;
  return <Loading />;
}
export function ErrorNote({ error }: { error: unknown }) {
  const { t } = useText();
  return error === undefined ? null : <p className="notice bad" role="alert">{errorText(t, error)}</p>;
}

export function Field({ label, hint, error, ...input }: { label: string; hint?: string; error?: string } & InputHTMLAttributes<HTMLInputElement>) {
  const id = useId();
  const { t } = useText();
  const [shown, setShown] = useState(false);
  const secret = input.type === "password";
  return (
    <div className="field">
      <label htmlFor={id}>{label}</label>
      <div className={secret ? "secret" : undefined}>
        <input id={id} className="input" autoCapitalize="none" spellCheck={false} aria-invalid={!!error} aria-describedby={hint || error ? `${id}-d` : undefined} {...input} type={secret && shown ? "text" : input.type} />
        {secret && <button type="button" className="linkish" aria-pressed={shown} onClick={() => setShown(!shown)}>{shown ? t.auth.hide : t.auth.show}</button>}
      </div>
      {(error || hint) && <p id={`${id}-d`} className={error ? "error-text" : "hint"}>{error ?? hint}</p>}
    </div>
  );
}

/** Asks before something that cannot be taken back. */
export function Ask({ text, yes, danger = true, busy, onYes, onClose, children }: { text: string; yes: string; danger?: boolean; busy?: boolean; onYes: () => void; onClose: () => void; children?: ReactNode }) {
  const { t } = useText();
  const dialog = useRef<HTMLDialogElement>(null);
  useEffect(() => {
    const d = dialog.current;
    if (d && !d.open) d.showModal();
  }, []);
  return (
    <dialog ref={dialog} className="dialog" onClose={onClose} aria-label={text}>
      <form className="stack" onSubmit={(e) => { e.preventDefault(); onYes(); }}>
        <p>{text}</p>
        {children}
        <div className="row">
          <button type="button" className={danger ? "btn danger" : "btn"} disabled={busy} onClick={onYes}>{yes}</button>
          <button type="button" className="btn ghost" onClick={onClose}>{t.common.cancel}</button>
        </div>
      </form>
    </dialog>
  );
}
export function Pager({ page, total, per, onPage }: { page: number; total: number; per: number; onPage: (n: number) => void }) {
  const { t } = useText();
  const pages = Math.ceil(total / per);
  if (pages < 2) return null;
  return (
    <nav className="row pager" aria-label={t.common.page.replace("{page}", String(page)).replace("{pages}", String(pages))}>
      <button type="button" className="btn ghost sm" disabled={page <= 1} onClick={() => onPage(page - 1)}>{t.common.previous}</button>
      <span>{t.common.page.replace("{page}", String(page)).replace("{pages}", String(pages))}</span>
      <button type="button" className="btn ghost sm" disabled={page >= pages} onClick={() => onPage(page + 1)}>{t.common.next}</button>
    </nav>
  );
}
