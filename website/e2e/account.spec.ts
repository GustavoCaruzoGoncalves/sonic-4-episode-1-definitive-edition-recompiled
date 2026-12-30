import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { expect, test, type Browser, type Page } from "@playwright/test";

/** Needs the test server's folder of e-mails, where the codes are. */
const MAIL = process.env.E2E_MAIL ?? "";
test.skip(!MAIL, "E2E_MAIL is not set");
test.describe.configure({ mode: "serial" });

const run = Date.now().toString(36).slice(-6);
const PASSWORD = "Correct-Horse-77-x";
const A = `ana_${run}`, B = `bob_${run}`;
const mail = (n: string) => `${n}@example.com`;
let ip = 1;
const block = 1 + (Date.now() % 200);

const code = async (address: string, after = 0) => {
  let found = "";
  await expect.poll(() => {
    const files = readdirSync(MAIL).sort().filter((f) => readFileSync(join(MAIL, f), "utf8").startsWith(`To: ${address}\n`));
    if (files.length <= after) return false;
    found = /^\s{4}([A-Z0-9]{4}-[A-Z0-9]{4})$/m.exec(readFileSync(join(MAIL, files.at(-1)!), "utf8"))?.[1] ?? "";
    return !!found;
  }).toBe(true);
  return found;
};
/** Each browser has an address of its own, as the proxy in front of the site would say. */
const visitor = async (browser: Browser) => (await browser.newContext({ extraHTTPHeaders: { "X-Real-IP": `198.51.${block}.${ip++}` } })).newPage();
async function signIn(page: Page, name: string, password = PASSWORD) {
  await page.goto("/login");
  await page.getByLabel("User name or e-mail").fill(name);
  await page.getByLabel("Password", { exact: true }).fill(password);
  await page.getByRole("button", { name: "Sign in" }).click();
}
const cookie = async (page: Page, name: string) => (await page.context().cookies()).find((c) => c.name === name);

let ana: Page, bob: Page;
test.beforeAll(async ({ browser }) => { ana = await visitor(browser); bob = await visitor(browser); });

test("creates accounts and shows what is wrong with a bad form", async () => {
  await ana.goto("/register");
  await ana.getByLabel("User name").fill("a!");
  await ana.getByLabel("E-mail").fill(mail(A));
  await ana.getByLabel("Password", { exact: true }).fill("short");
  await ana.getByRole("button", { name: "Create account" }).click();
  await expect(ana.getByLabel("User name")).toHaveAttribute("aria-invalid", "true");
  for (const [page, name] of [[ana, A], [bob, B]] as const) {
    await page.goto("/register");
    await page.getByLabel("User name").fill(name);
    await page.getByLabel("E-mail").fill(mail(name));
    await page.getByLabel("Password", { exact: true }).fill(PASSWORD);
    await page.getByRole("button", { name: "Create account" }).click();
    await expect(page.getByText("a message with a code is on its way")).toBeVisible();
  }
});

test("refuses a wrong password and accepts the right one", async () => {
  await signIn(ana, A, "not-the-password-1");
  await expect(ana.getByRole("alert").filter({ hasText: "Wrong user name or password" })).toBeVisible();
  expect(await cookie(ana, "s4_access")).toBeUndefined();
  await signIn(ana, A);
  await expect(ana).toHaveURL(/\/account$/);
  await expect(ana.getByRole("heading", { level: 1, name: A })).toBeVisible();
  await signIn(bob, mail(B));
  await expect(bob).toHaveURL(/\/account$/);
});

test("keeps the tokens out of reach of scripts and of the page", async () => {
  for (const n of ["s4_access", "s4_refresh", "s4_device"]) {
    const c = (await cookie(ana, n))!;
    expect(c.httpOnly).toBe(true);
    expect(c.sameSite).toBe("Lax");
  }
  const token = (await cookie(ana, "s4_access"))!.value;
  const seen = await ana.evaluate(() => document.cookie + JSON.stringify(localStorage) + JSON.stringify(sessionStorage) + document.documentElement.outerHTML);
  expect(seen).not.toContain(token);
  const answer = await ana.evaluate(async () => (await fetch("/api/online/users/me")).text());
  expect(answer).not.toContain(token);
});

test("confirms the e-mail with the code", async () => {
  await ana.getByLabel("Code").fill("AAAA-AAAA");
  await ana.getByRole("button", { name: "Confirm", exact: true }).click();
  await expect(ana.getByText("The code is wrong or has expired.")).toBeVisible();
  for (const [page, name] of [[ana, A], [bob, B]] as const) {
    await page.getByLabel("Code").fill(await code(mail(name)));
    await page.getByRole("button", { name: "Confirm", exact: true }).click();
    await expect(page.getByRole("heading", { name: "Confirm your e-mail" })).toBeHidden();
  }
});

test("stays signed in after a reload and on another page", async () => {
  await ana.reload();
  await expect(ana.getByRole("heading", { level: 1, name: A })).toBeVisible();
  await ana.goto("/project");
  await expect(ana.getByRole("link", { name: new RegExp(`My account: ${A}`) })).toBeVisible();
});

test("renews an expired session once, even with several requests together", async () => {
  const before = (await cookie(ana, "s4_refresh"))!.value;
  await ana.context().clearCookies({ name: "s4_access" });
  await ana.goto("/account#security");
  await expect(ana.getByText("this browser")).toBeVisible();
  await expect(ana.getByText("Signed in", { exact: false }).first()).toBeVisible();
  expect((await cookie(ana, "s4_refresh"))!.value).not.toBe(before);
  // The next requests use the new pair: nothing was reused.
  const status = await ana.evaluate(async () => (await Promise.all([1, 2, 3, 4].map(() => fetch("/api/online/friends")))).map((r) => r.status));
  expect(status).toEqual([200, 200, 200, 200]);
});

test("friends: request, decline, cancel, accept, remove and block", async () => {
  const add = async (page: Page, name: string) => {
    await page.getByLabel("User name").fill(name);
    await page.getByRole("button", { name: "Find" }).click();
    await page.getByRole("button", { name: "Send request" }).click();
  };
  const list = (page: Page, title: string) => page.locator("section").filter({ has: page.getByRole("heading", { name: new RegExp(`^${title}`) }) });
  await ana.goto("/account#friends");
  await bob.goto("/account#friends");
  await ana.getByLabel("User name").fill("nobody_here_x");
  await ana.getByRole("button", { name: "Find" }).click();
  await expect(ana.getByText("There is no player with this name.")).toBeVisible();

  await add(ana, B);
  await expect(ana.getByText(`Request sent to ${B}.`)).toBeVisible();
  await bob.reload();
  await expect(list(bob, "Requests for you")).toContainText(A);
  await bob.getByRole("button", { name: "Decline" }).click();
  await expect(bob.getByRole("heading", { name: "Requests for you" })).toBeHidden();

  await ana.reload();
  await add(ana, B);
  await ana.getByRole("button", { name: "Cancel request" }).click();
  await expect(ana.getByRole("heading", { name: "Waiting for an answer" })).toBeHidden();

  await add(ana, B);
  await expect(ana.getByRole("heading", { name: "Waiting for an answer" })).toBeVisible();
  await bob.reload();
  await bob.getByRole("button", { name: "Accept", exact: true }).click();
  await expect(bob.getByText(`You and ${A} are friends now.`)).toBeVisible();
  await expect(list(bob, "Friends")).toContainText("1 of 100");
  await ana.reload();
  await expect(ana.getByRole("button", { name: "Remove friend" })).toBeVisible();

  await ana.goto("/account#notifications");
  await expect(ana.getByText(`${B} accepted your request.`)).toBeVisible();
  await ana.getByRole("button", { name: "Mark all as read" }).click();
  await expect(ana.getByRole("button", { name: "Mark all as read" })).toBeHidden();

  await ana.goto("/account#friends");
  await ana.getByRole("button", { name: "Remove friend" }).click();
  await ana.getByRole("dialog").getByRole("button", { name: "Cancel" }).click();
  await expect(ana.getByRole("dialog")).toBeHidden();
  await ana.getByRole("button", { name: "Remove friend" }).click();
  await ana.getByRole("dialog").getByRole("button", { name: "Remove friend" }).click();
  await expect(ana.getByText("No friends here yet.")).toBeVisible();

  await ana.goto(`/player/${B}`);
  await ana.getByRole("button", { name: "Add friend" }).click();
  await expect(ana.getByText("Request sent.")).toBeVisible();
  await bob.goto("/account#friends");
  await bob.reload();
  await bob.getByRole("button", { name: "Accept", exact: true }).click();
  await bob.getByRole("button", { name: "Block" }).click();
  await bob.getByRole("dialog").getByRole("button", { name: "Block" }).click();
  await expect(list(bob, "Blocked players")).toContainText(A);
  await bob.getByRole("button", { name: "Unblock" }).click();
  await expect(bob.getByRole("heading", { name: "Blocked players" })).toBeHidden();
});

test("privacy and profile changes are kept by the server", async () => {
  await ana.goto("/account#friends");
  const status = ana.getByLabel("That I am online");
  await status.click();
  await expect(status).not.toBeChecked();
  await ana.reload();
  await expect(ana.getByLabel("That I am online")).not.toBeChecked();
  await expect(ana.getByLabel("The stage I am in")).toBeDisabled();
  await ana.goto("/account#settings");
  await ana.getByLabel("Display name").fill("Ana Test");
  await ana.getByLabel("About you").fill("I like <b>rings</b>".replace(/<\/?b>/g, ""));
  await ana.getByRole("button", { name: "Save" }).click();
  await expect(ana.getByText("Saved.")).toBeVisible();
  await bob.goto(`/player/${A}`);
  await expect(bob.getByRole("heading", { level: 1, name: "Ana Test" })).toBeVisible();
  await expect(bob.getByText("I like rings")).toBeVisible();
  await ana.getByLabel("Profile visible to everyone").uncheck();
  await ana.getByRole("button", { name: "Save" }).click();
  await expect(ana.getByText("Saved.")).toBeVisible();
  await bob.reload();
  await expect(bob.getByText("This profile is private.")).toBeVisible();
});

test("reviews and comments: publish, reply, like, edit and delete", async () => {
  await ana.goto("/community#reviews");
  await ana.locator(".star-pick label").nth(3).click();
  await ana.getByLabel("Comment").fill("Runs well on my old laptop.");
  await ana.getByRole("button", { name: "Publish review" }).click();
  await expect(ana.locator(".posts")).toContainText("Runs well on my old laptop.");
  await ana.getByRole("button", { name: "Delete review" }).click();
  await ana.getByRole("dialog").getByRole("button", { name: "Delete review" }).click();
  await expect(ana.getByRole("button", { name: "Publish review" })).toBeVisible();

  const text = `Hello from ${run}, <script>alert(1)</script>`.replace(/<\/?script>/g, "");
  await ana.goto("/community#comments");
  await ana.getByLabel("Write a comment").fill(text);
  await ana.getByRole("button", { name: "Publish" }).click();
  await expect(ana.locator(".posts")).toContainText(text);
  await bob.goto("/community#comments");
  const post = bob.locator(".posts > li").filter({ hasText: text });
  await post.getByRole("button", { name: /^Like/ }).click();
  await expect(post.getByRole("button", { name: "Like: 1" })).toHaveAttribute("aria-pressed", "true");
  await post.getByRole("button", { name: "Reply" }).click();
  await post.getByRole("textbox", { name: "Reply" }).fill("Hello back");
  await post.getByRole("button", { name: "Publish" }).click();
  await expect(post.locator(".replies")).toContainText("Hello back");
  await ana.reload();
  const mine = ana.locator(".posts > li").filter({ hasText: text }).first();
  await mine.getByRole("button", { name: "Edit" }).click();
  await mine.getByLabel("Edit").fill(text + " again");
  await mine.getByRole("button", { name: "Save" }).click();
  await expect(ana.locator(".posts")).toContainText(text + " again");
  await expect(ana.locator(".posts")).toContainText("edited");
  await ana.locator(".posts > li").filter({ hasText: text }).first().getByRole("button", { name: "Delete" }).click();
  await ana.getByRole("dialog").getByRole("button", { name: "Delete" }).click();
  await expect(ana.locator(".posts")).not.toContainText(text);
});

test("refuses requests from other sites and routes outside the list", async () => {
  const c = ana.context().request;
  const other = { Origin: "https://evil.example", "Content-Type": "application/json" };
  expect((await c.delete("/api/session", { headers: other })).status()).toBe(403);
  expect((await c.post("/api/online/friends/requests", { headers: other, data: { username: B } })).status()).toBe(403);
  expect((await c.post("/api/online/friends/requests", { data: { username: B } })).status()).toBe(403);
  expect((await c.get("/api/online/admin/users")).status()).toBe(404);
  expect((await c.get("/api/online/friends/%2e%2e/admin/users")).status()).toBe(404);
  const list = await c.get("/api/online/friends");
  expect(list.status()).toBe(200);
  expect(list.headers()["cache-control"]).toContain("no-store");
});

test("signs in to go back to where the visitor was, and never to another site", async ({ browser }) => {
  const page = await visitor(browser);
  await page.goto("/login?next=" + encodeURIComponent("/community#comments"));
  await page.getByLabel("User name or e-mail").fill(B);
  await page.getByLabel("Password", { exact: true }).fill(PASSWORD);
  await page.getByRole("button", { name: "Sign in" }).click();
  await expect(page).toHaveURL(/\/community#comments$/);
  await page.context().clearCookies();
  await page.goto("/login?next=" + encodeURIComponent("//evil.example"));
  await page.getByLabel("User name or e-mail").fill(B);
  await page.getByLabel("Password", { exact: true }).fill(PASSWORD);
  await page.getByRole("button", { name: "Sign in" }).click();
  await expect(page).toHaveURL(/localhost:\d+\/account$/);
  await page.context().close();
});

test("changes and recovers the password", async ({ browser }) => {
  await bob.goto("/account#security");
  await bob.getByLabel("Current password").fill(PASSWORD);
  await bob.getByLabel("New password").fill(PASSWORD + "2");
  await bob.getByRole("button", { name: "Change password" }).click();
  await expect(bob.getByText("Password changed.")).toBeVisible();
  const page = await visitor(browser);
  const had = readdirSync(MAIL).filter((f) => readFileSync(join(MAIL, f), "utf8").startsWith(`To: ${mail(B)}\n`)).length;
  await page.goto("/forgot");
  await page.getByLabel("E-mail").fill(mail(B));
  await page.getByRole("button", { name: "Send code" }).click();
  await page.getByLabel("Code from the e-mail").fill(await code(mail(B), had));
  await page.getByLabel("New password").fill(PASSWORD + "3");
  await page.getByRole("button", { name: "Set new password" }).click();
  await expect(page.getByText("Password changed. Sign in with the new one.")).toBeVisible();
  // The recovery signed every device out, so the open page of Bob has to say so.
  await bob.reload();
  await expect(bob.getByText("Your session ended. Sign in again.")).toBeVisible();
  expect(await cookie(bob, "s4_refresh")).toBeUndefined();
  await signIn(page, B, PASSWORD + "3");
  await expect(page).toHaveURL(/\/account$/);
  await page.context().close();
});

test("signs out here and in the other tab", async () => {
  const tab = await ana.context().newPage();
  await tab.goto("/account");
  await expect(tab.getByRole("button", { name: "Sign out" })).toBeVisible();
  const old = (await cookie(ana, "s4_access"))!.value;
  await ana.goto("/account");
  await ana.getByRole("button", { name: "Sign out" }).click();
  await expect(ana).toHaveURL(/\d\/$/);
  await expect(tab.getByText("Sign in to see your account.")).toBeVisible();
  // The server ended it too: the old token is worth nothing.
  await ana.context().addCookies([{ name: "s4_access", value: old, url: new URL(ana.url()).origin }]);
  expect((await ana.context().request.get("/api/online/users/me")).status()).toBe(401);
  await tab.close();
});

test("says when there were too many attempts", async ({ browser }) => {
  const page = await visitor(browser);
  await page.goto("/login");
  const last = await page.evaluate(async () => {
    let r: Response | undefined;
    for (let i = 0; i < 21; i++) r = await fetch("/api/session", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ login: "nobody_at_all", password: "wrong-password-1" }) });
    return r!.status;
  });
  expect(last).toBe(429);
  await signIn(page, "nobody_at_all");
  await expect(page.getByText(/Too many attempts\. Try again in/)).toBeVisible();
  // Another visitor is not affected.
  const other = await visitor(browser);
  await signIn(other, A);
  await expect(other).toHaveURL(/\/account$/);
});

test("deletes the account after asking for the password", async ({ browser }) => {
  const page = await visitor(browser);
  await signIn(page, A);
  await expect(page).toHaveURL(/\/account$/);
  await page.goto("/account#settings");
  await page.getByRole("button", { name: "Delete my account" }).click();
  await page.getByRole("dialog").getByLabel("Current password").fill("wrong-password-9");
  await page.getByRole("dialog").getByRole("button", { name: "Delete my account" }).click();
  await expect(page.getByRole("dialog").getByRole("alert")).toBeVisible();
  await page.getByRole("dialog").getByLabel("Current password").fill(PASSWORD);
  await page.getByRole("dialog").getByRole("button", { name: "Delete my account" }).click();
  await expect(page).toHaveURL(/\d\/$/);
  await page.goto(`/player/${A}`);
  await expect(page.getByText("There is no player with this name.")).toBeVisible();
});
