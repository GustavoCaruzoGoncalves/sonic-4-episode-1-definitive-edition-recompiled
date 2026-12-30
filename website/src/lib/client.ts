"use client";
import { useCallback, useEffect, useRef, useState } from "react";
import type { Content } from "@/content/en";
import { fill } from "./i18n";
import type { ErrorBody } from "./online/types";
import { duration } from "./game";

export class ApiError extends Error {
  constructor(readonly status: number, readonly code: string, readonly fields: Record<string, string> = {}, readonly retryAfter = 0) {
    super(code);
  }
}
export const SESSION_ENDED = "s4:session-ended";

/** One request to this site's own routes; they talk to the online API. */
export async function send<T = void>(url: string, method = "GET", body?: unknown, signal?: AbortSignal): Promise<T> {
  let res: Response;
  try {
    res = await fetch(url, {
      method, signal, credentials: "same-origin",
      headers: body === undefined ? undefined : { "Content-Type": "application/json" },
      body: body === undefined ? undefined : JSON.stringify(body),
    });
  } catch (e) {
    if (e instanceof DOMException && e.name === "AbortError") throw e;
    throw new ApiError(0, "network");
  }
  if (res.status === 204) return undefined as T;
  const data = (await res.json().catch(() => null)) as unknown;
  if (res.ok) return data as T;
  const e = (data ?? {}) as Partial<ErrorBody>;
  if (e.code === "session_ended") window.dispatchEvent(new Event(SESSION_ENDED));
  throw new ApiError(res.status, e.code ?? "unknown", e.fields, Number(res.headers.get("retry-after")) || 0);
}
export const online = <T = void>(path: string, method = "GET", body?: unknown, signal?: AbortSignal) =>
  send<T>(`/api/online/${path}`, method, body, signal);

export function errorText(t: Content, e: unknown): string {
  const errors = t.errors as unknown as Record<string, string>;
  if (!(e instanceof ApiError)) return errors.unknown!;
  if (e.code === "rate_limited") return fill(t.errors.rate_limited, { time: duration(t, e.retryAfter || 60) });
  const text = errors[e.code];
  return typeof text === "string" ? text : errors.unknown!;
}
export function fieldText(t: Content, e: unknown, field: string): string | undefined {
  if (!(e instanceof ApiError) || !(field in e.fields)) return undefined;
  return (t.errors.fields as Record<string, string>)[field] ?? t.errors.unknown;
}

export interface Loaded<T> { data: T | undefined; error: unknown; loading: boolean; reload: () => void; set: (v: T) => void }

/** Reads from the online API. `null` waits. An answer that arrives late for an old path is dropped. */
export function useOnline<T>(path: string | null, every = 0): Loaded<T> {
  const [state, setState] = useState<{ path: string | null; data?: T; error?: unknown }>({ path: null });
  const [turn, setTurn] = useState(0);
  const reload = useCallback(() => setTurn((n) => n + 1), []);
  useEffect(() => {
    if (path === null) return;
    const stop = new AbortController();
    online<T>(path, "GET", undefined, stop.signal).then(
      (data) => setState({ path, data }),
      (error) => {
        if (!stop.signal.aborted) setState((s) => ({ path, error, data: s.path === path ? s.data : undefined }));
      },
    );
    return () => stop.abort();
  }, [path, turn]);
  useEffect(() => {
    if (!every || path === null) return;
    const id = setInterval(() => document.visibilityState === "visible" && reload(), every);
    return () => clearInterval(id);
  }, [every, path, reload]);
  const current = state.path === path;
  return {
    data: current ? state.data : undefined,
    error: current ? state.error : undefined,
    loading: path !== null && (!current || (state.data === undefined && state.error === undefined)),
    reload,
    set: (data) => setState({ path, data }),
  };
}

/** Runs one action at a time and keeps its error. */
export function useAction() {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<unknown>();
  const running = useRef(false);
  const run = useCallback(async (job: () => Promise<unknown>): Promise<boolean> => {
    if (running.current) return false;
    running.current = true;
    setBusy(true);
    setError(undefined);
    try {
      await job();
      return true;
    } catch (e) {
      setError(e);
      return false;
    } finally {
      running.current = false;
      setBusy(false);
    }
  }, []);
  return { busy, error, run, clear: () => setError(undefined) };
}
