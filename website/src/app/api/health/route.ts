import { NextResponse } from "next/server";

export const dynamic = "force-dynamic";
/** The site answers. It does not depend on the API or on GitHub: without them the pages still work. */
export const GET = () => NextResponse.json({ status: "ok" }, { headers: { "Cache-Control": "no-store" } });
