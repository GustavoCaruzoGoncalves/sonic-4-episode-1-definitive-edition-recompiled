import { defineConfig } from "@playwright/test";

/**
 * Runs against a production build already started, connected to a TEST copy of the online server.
 * Never point it at the real one: it creates and deletes accounts. See README.md, Tests.
 */
const base = process.env.E2E_BASE ?? "http://localhost:3105";
if (!/^https?:\/\/(localhost|127\.0\.0\.1)(:|\/|$)/.test(base)) throw new Error("E2E_BASE must be on this machine");
export default defineConfig({
  testDir: "e2e",
  timeout: 45_000,
  expect: { timeout: 8000 },
  fullyParallel: true,
  workers: 4,
  reporter: "list",
  outputDir: process.env.E2E_OUT ?? "test-results",
  use: { baseURL: base, launchOptions: { executablePath: process.env.E2E_CHROME ?? "/usr/bin/google-chrome", args: ["--no-sandbox"] }, screenshot: "only-on-failure" },
});
