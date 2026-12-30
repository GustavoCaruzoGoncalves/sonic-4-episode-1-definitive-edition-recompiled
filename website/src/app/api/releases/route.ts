import { readReleases } from "@/lib/releases";

export const dynamic = "force-dynamic";
/** What an open page asks now and then, to know if GitHub has something new. */
export async function GET() {
  const { version, live, latest } = await readReleases();
  return Response.json({ version: `${version}${live ? "" : "-old"}`, latest: latest?.version ?? null }, { headers: { "Cache-Control": "no-store" } });
}
