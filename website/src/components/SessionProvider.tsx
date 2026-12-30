"use client";
import { createContext, useCallback, useContext, useEffect, useMemo, useState, type ReactNode } from "react";
import { ApiError, online, send, SESSION_ENDED } from "@/lib/client";
import type { Me } from "@/lib/online/types";

interface Session {
  /** undefined while it is being checked, null when nobody is signed in. */
  user: Me | null | undefined;
  /** The session ended by itself, not because the player signed out. */
  ended: boolean;
  /** The server did not answer, so nobody knows. */
  unreachable: boolean;
  signIn: (login: string, password: string) => Promise<void>;
  signOut: () => Promise<void>;
  refresh: () => Promise<void>;
  forget: () => void;
}
const Context = createContext<Session | null>(null);
export function useSession(): Session {
  const s = useContext(Context);
  if (!s) throw new Error("useSession outside SessionProvider");
  return s;
}
const channel = () => ("BroadcastChannel" in window ? new BroadcastChannel("s4-session") : null);

export function SessionProvider({ children }: { children: ReactNode }) {
  const [user, setUser] = useState<Me | null>();
  const [ended, setEnded] = useState(false);
  const [unreachable, setUnreachable] = useState(false);

  const refresh = useCallback(async () => {
    if (!/(^|; )s4_signed_in=1/.test(document.cookie)) {
      setUser(null);
      return;
    }
    try {
      setUser(await online<Me>("users/me"));
      setUnreachable(false);
    } catch (e) {
      setUser(null);
      setUnreachable(e instanceof ApiError && e.status !== 401 && e.status !== 403);
    }
  }, []);

  useEffect(() => {
    // The cookie that says whether to ask exists only in the browser.
    void refresh();
    const onEnd = () => {
      setUser(null);
      setEnded(true);
    };
    const c = channel();
    if (c) c.onmessage = () => void refresh();
    window.addEventListener(SESSION_ENDED, onEnd);
    return () => {
      window.removeEventListener(SESSION_ENDED, onEnd);
      c?.close();
    };
  }, [refresh]);

  const tellOthers = () => {
    const c = channel();
    c?.postMessage("changed");
    c?.close();
  };
  const signIn = useCallback(async (login: string, password: string) => {
    const me = await send<Me>("/api/session", "POST", { login, password });
    setUser(me);
    setEnded(false);
    setUnreachable(false);
    tellOthers();
  }, []);
  const forget = useCallback(() => {
    setUser(null);
    setEnded(false);
    tellOthers();
  }, []);
  const signOut = useCallback(async () => {
    await send("/api/session", "DELETE");
    forget();
  }, [forget]);

  const value = useMemo(
    () => ({ user, ended, unreachable, signIn, signOut, refresh, forget }),
    [user, ended, unreachable, signIn, signOut, refresh, forget],
  );
  return <Context value={value}>{children}</Context>;
}
