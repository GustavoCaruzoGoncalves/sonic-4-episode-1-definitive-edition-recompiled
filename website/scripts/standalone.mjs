// Next.js leaves these two folders out of the standalone server.
import { cpSync, rmSync } from "node:fs";
for (const [from, to] of [["public", ".next/standalone/public"], [".next/static", ".next/standalone/.next/static"]]) {
  rmSync(to, { recursive: true, force: true });
  cpSync(from, to, { recursive: true });
}
