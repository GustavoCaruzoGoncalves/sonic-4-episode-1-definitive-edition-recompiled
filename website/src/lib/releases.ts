import "server-only";
import { createHash } from "node:crypto";
import { connection } from "next/server";
import { REPO } from "./config";
import { parseReleases, type Release } from "./release-model";
import snapshot from "@/content/releases-snapshot.json";

export interface Releases {
  all: Release[];
  /** Newest stable release: the only one recommended. */
  latest: Release | undefined;
  /** False when GitHub did not answer and an older list is shown. */
  live: boolean;
  /** Changes whenever a release, a file or a download count changes. */
  version: string;
}

/**
 * Releases as GitHub has them now. One answer is shared by every visitor for a few
 * seconds: GitHub allows 60 requests an hour without a token and 5000 with one.
 */
const keepMs = () => (process.env.GITHUB_TOKEN ? 10_000 : 75_000);
interface Store { value?: Releases; etag?: string; checked: number; failed: boolean; running?: Promise<void> }
const box = globalThis as { __s4releases?: Store };
const store = (box.__s4releases ??= { checked: 0, failed: false });

function build(all: Release[], live: boolean): Releases {
  const version = createHash("sha256").update(JSON.stringify(all)).digest("hex").slice(0, 16);
  return { all, latest: all.find((r) => !r.prerelease), live, version };
}

async function refresh() {
  try {
    const headers: Record<string, string> = {
      Accept: "application/vnd.github+json",
      "X-GitHub-Api-Version": "2022-11-28",
      "User-Agent": "sonic4-website",
    };
    if (process.env.GITHUB_TOKEN) headers.Authorization = `Bearer ${process.env.GITHUB_TOKEN}`;
    if (store.etag) headers["If-None-Match"] = store.etag;
    const base = process.env.GITHUB_API_URL || "https://api.github.com";
    const res = await fetch(`${base}/repos/${REPO}/releases?per_page=50`, {
      headers, cache: "no-store", signal: AbortSignal.timeout(store.value ? 4000 : 8000),
    });
    if (res.status === 304 && store.value) {
      store.failed = false;
      return;
    }
    if (!res.ok) throw new Error(`status ${res.status}`);
    const all = parseReleases(await res.json());
    if (!all.length) throw new Error("no release in the answer");
    store.value = build(all, true);
    store.etag = res.headers.get("etag") ?? undefined;
    store.failed = false;
  } catch (e) {
    store.failed = true;
    console.error("[releases] GitHub did not answer:", e instanceof Error ? e.message : e);
  } finally {
    store.checked = Date.now();
  }
}

export async function readReleases(): Promise<Releases> {
  if (Date.now() - store.checked >= keepMs()) await (store.running ??= refresh().finally(() => { store.running = undefined; }));
  const value = store.value ?? build(parseReleases(snapshot), false);
  return store.failed ? { ...value, live: false } : value;
}

/** For pages: they are made at each visit, never at build time. */
export async function getReleases(): Promise<Releases> {
  await connection();
  return readReleases();
}
