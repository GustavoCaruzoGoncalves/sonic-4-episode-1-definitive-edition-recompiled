export type PlatformId = "windows" | "linux" | "android" | "switch";
export type Format = "setup" | "portable" | "appimage" | "deb" | "rpm" | "targz" | "apk" | "sdcard";

export interface Asset {
  name: string;
  size: number;
  url: string;
  sha256: string | null;
  downloads: number;
  updatedAt: string;
  platform: PlatformId | null;
  format: Format | null;
}
export interface Release {
  tag: string;
  version: string;
  name: string;
  prerelease: boolean;
  publishedAt: string;
  url: string;
  body: string;
  assets: Asset[];
}

const FORMATS: [RegExp, PlatformId, Format][] = [
  [/windows.*setup.*\.exe$/i, "windows", "setup"],
  [/windows.*\.zip$/i, "windows", "portable"],
  [/linux.*\.appimage$/i, "linux", "appimage"],
  [/linux.*\.deb$/i, "linux", "deb"],
  [/linux.*\.rpm$/i, "linux", "rpm"],
  [/linux.*\.tar\.gz$/i, "linux", "targz"],
  [/android.*\.apk$/i, "android", "apk"],
  [/(nintendo-)?switch.*\.zip$/i, "switch", "sdcard"],
];

export function classify(name: string): Pick<Asset, "platform" | "format"> {
  for (const [re, platform, format] of FORMATS) if (re.test(name)) return { platform, format };
  return { platform: null, format: null };
}

type Raw = Record<string, unknown>;
const str = (v: unknown) => (typeof v === "string" ? v : "");
const isGithub = (url: string) => url.startsWith("https://github.com/");

/** Reads the answer of GitHub's API. Drafts and links outside GitHub are left out. */
export function parseReleases(json: unknown): Release[] {
  if (!Array.isArray(json)) return [];
  return (json as Raw[])
    .filter((r) => r && !r.draft && str(r.published_at) && isGithub(str(r.html_url)))
    .map((r) => ({
      tag: str(r.tag_name),
      version: str(r.tag_name).replace(/^v/, ""),
      name: str(r.name) || str(r.tag_name),
      prerelease: !!r.prerelease,
      publishedAt: str(r.published_at),
      url: str(r.html_url),
      body: str(r.body),
      assets: (Array.isArray(r.assets) ? (r.assets as Raw[]) : [])
        .filter((a) => isGithub(str(a.browser_download_url)))
        .map((a) => ({
          name: str(a.name),
          size: Number(a.size) || 0,
          url: str(a.browser_download_url),
          sha256: /^sha256:[0-9a-f]{64}$/.test(str(a.digest)) ? str(a.digest).slice(7) : null,
          downloads: Number(a.download_count) || 0,
          updatedAt: str(a.updated_at),
          ...classify(str(a.name)),
        })),
    }))
    .sort((a, b) => b.publishedAt.localeCompare(a.publishedAt));
}

/** Whether `version` is `since` or newer. Pre-release suffixes are ignored. */
export function reached(version: string | undefined, since: string): boolean {
  if (!version) return false;
  const n = (v: string) => v.split("-")[0]!.split(".").map(Number);
  const [a, b] = [n(version), n(since)];
  for (let i = 0; i < 3; i++) if ((a[i] ?? 0) !== (b[i] ?? 0)) return (a[i] ?? 0) > (b[i] ?? 0);
  return true;
}
