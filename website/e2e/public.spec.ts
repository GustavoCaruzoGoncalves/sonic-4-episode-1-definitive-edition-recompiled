import { expect, test } from "@playwright/test";

const PAGES = ["/", "/download", "/project", "/gallery", "/community", "/developer", "/changelog", "/docs", "/docs/install", "/docs/controls", "/legal", "/privacy", "/login", "/register", "/forgot"];

for (const [lang, prefix] of [["en", ""], ["pt-BR", "/pt-BR"], ["ja", "/ja"], ["ru", "/ru"]] as const)
  test(`every page answers, with its own title, in ${lang}`, async ({ page }) => {
    const titles = new Set<string>();
    const errors: string[] = [];
    page.on("console", (m) => m.type() === "error" && errors.push(m.text()));
    page.on("pageerror", (e) => errors.push(String(e)));
    for (const p of PAGES) {
      const res = await page.goto((prefix + p).replace(/(.)\/$/, "$1"));
      expect(res!.status(), p).toBe(200);
      expect(await page.locator("html").getAttribute("lang")).toBe(lang);
      await expect(page.locator("h1")).toHaveCount(1);
      titles.add(await page.title());
      expect(await page.locator('link[rel="canonical"]').getAttribute("href"), p).toMatch(/^http/);
      expect(await page.locator('meta[property="og:image"]').getAttribute("content"), p).toMatch(/og-/);
      expect(await page.locator('link[rel="alternate"][hreflang="pt-BR"]').count(), p).toBe(1);
    }
    expect(titles.size).toBe(PAGES.length);
    expect(errors).toEqual([]);
  });

for (const width of [320, 390, 768, 1280])
  test(`nothing scrolls sideways at ${width} px`, async ({ page }) => {
    await page.setViewportSize({ width, height: 800 });
    for (const p of [...PAGES, "/pt-BR", "/pt-BR/download", "/pt-BR/project", "/ja", "/ja/download", "/ru", "/uk", "/zh-CN"]) {
      await page.goto(p);
      const [content, screen] = await page.evaluate(() => [document.documentElement.scrollWidth, document.documentElement.clientWidth]);
      expect(content, p).toBeLessThanOrEqual(screen!);
    }
  });

test("the menu leads to every section and marks the current one", async ({ page }) => {
  await page.goto("/");
  await page.getByRole("navigation", { name: "Main" }).getByRole("link", { name: "The project" }).click();
  await expect(page).toHaveURL(/\/project$/);
  await expect(page.getByRole("navigation", { name: "Main" }).getByRole("link", { name: "The project" })).toHaveAttribute("aria-current", "page");
});

test("the phone menu opens, closes with Escape and navigates", async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 800 });
  await page.goto("/");
  const menu = page.getByRole("button", { name: "Menu", exact: true });
  await menu.click();
  await expect(page.getByRole("dialog", { name: "Menu" })).toBeVisible();
  await page.keyboard.press("Escape");
  await expect(page.getByRole("dialog", { name: "Menu" })).toBeHidden();
  await menu.click();
  await page.getByRole("dialog").getByRole("link", { name: "Gallery" }).click();
  await expect(page).toHaveURL(/\/gallery$/);
  await expect(page.getByRole("dialog", { name: "Menu" })).toBeHidden();
});

test("the other language opens the same page", async ({ page }) => {
  await page.goto("/docs/controls");
  await page.locator("header .header-side > .lang-menu summary").click();
  await page.getByRole("link", { name: "Português (Brasil)" }).click();
  await expect(page).toHaveURL(/\/pt-BR\/docs\/controls$/);
  await page.locator("header .header-side > .lang-menu summary").click();
  await page.getByRole("link", { name: "日本語" }).click();
  await expect(page).toHaveURL(/\/ja\/docs\/controls$/);
  await expect(page.locator("html")).toHaveAttribute("lang", "ja");
  await expect(page.locator("h1")).not.toHaveText("Controls and moves");
  await page.locator("header .header-side > .lang-menu summary").click();
  await page.getByRole("link", { name: "English" }).click();
  await expect(page).toHaveURL(/\/docs\/controls$/);
});

test("Japanese pages are not left in English", async ({ page }) => {
  await page.goto("/ja");
  await expect(page.locator("html")).toHaveAttribute("lang", "ja");
  await expect(page).toHaveTitle(/エミュレーターなし/);
  await expect(page.locator("h1")).toContainText("エミュレーターなし");
  await page.goto("/ja/docs/install");
  await expect(page.locator("h1")).not.toHaveText("Install and first run");
});

test("downloads point at the real files of the release", async ({ page, request }) => {
  await page.goto("/download#switch");
  await expect(page.locator("#switch")).toBeVisible();
  await expect(page.locator("#windows")).toBeHidden();
  for (const id of ["windows", "linux", "android", "switch"]) {
    await page.locator(`.platform-pick a[href="#${id}"]`).click();
    const links = page.locator(`#${id} .file a.btn`);
    await expect(links).toHaveCount({ windows: 2, linux: 4, android: 1, switch: 1 }[id]!);
    for (const link of await links.all()) {
      const url = (await link.getAttribute("href"))!;
      expect(url).toMatch(/^https:\/\/github\.com\/GustavoCaruzoGoncalves\/.+\/releases\/download\/v/);
      if (process.env.E2E_NETWORK) expect((await request.head(url)).status(), url).toBe(200);
    }
  }
});

test("the download page suggests the visitor's system", async ({ browser }) => {
  for (const [ua, id] of [["Mozilla/5.0 (Linux; Android 14; Pixel 8) Chrome/140 Mobile", "android"], ["Mozilla/5.0 (Windows NT 10.0; Win64; x64) Chrome/140", "windows"]] as const) {
    const c = await browser.newContext({ userAgent: ua });
    const page = await c.newPage();
    await page.goto("/download");
    await expect(page.locator(`#${id}`)).toBeVisible();
    await expect(page.locator(`.platform-pick a[href="#${id}"]`)).toContainText("Suggested");
    await c.close();
  }
});

test("without scripts the downloads and texts are all there", async ({ browser }) => {
  const c = await browser.newContext({ javaScriptEnabled: false });
  const page = await c.newPage();
  await page.goto("/download");
  for (const id of ["windows", "linux", "android", "switch"]) await expect(page.locator(`#${id} .file a.btn`).first()).toBeVisible();
  await page.goto("/project");
  await expect(page.getByText("Translated game code")).toBeVisible();
  expect(await page.locator(".reveal").first().evaluate((e) => getComputedStyle(e).opacity)).toBe("1");
  await c.close();
});

test("the gallery enlarges, moves with the keyboard and closes", async ({ page }) => {
  await page.goto("/gallery");
  await page.getByRole("button", { name: /^Enlarge: Splash Hill Zone, Act 1/ }).click();
  const viewer = page.getByRole("dialog", { name: "Picture viewer" });
  await expect(viewer.getByRole("img")).toHaveJSProperty("complete", true);
  await expect(viewer).toContainText("1 / 13");
  await page.keyboard.press("ArrowRight");
  await expect(viewer).toContainText("2 / 13");
  await page.keyboard.press("ArrowLeft");
  await page.keyboard.press("ArrowLeft");
  await expect(viewer).toContainText("13 / 13");
  await page.keyboard.press("Escape");
  await expect(viewer).toBeHidden();
  await page.getByRole("button", { name: "Launcher", exact: true }).click();
  await expect(page.locator(".shots li")).toHaveCount(3);
});

test("a video loads only when asked, then plays and pauses", async ({ page }) => {
  const asked: string[] = [];
  page.on("request", (r) => /\/clips\/.*\.(webm|mp4)/.test(r.url()) && asked.push(r.url()));
  await page.goto("/gallery");
  await page.waitForLoadState("networkidle");
  expect(asked).toEqual([]);
  await page.getByRole("button", { name: "Play Casino Street Zone" }).click();
  const video = page.getByLabel("Casino Street Zone", { exact: true });
  await expect.poll(() => video.evaluate((v: HTMLVideoElement) => v.currentTime)).toBeGreaterThan(0.3);
  await page.getByRole("button", { name: "Pause the video" }).click();
  await expect(video).toHaveJSProperty("paused", true);
});

test("the opening video plays by itself, and not with reduced motion or saved data", async ({ browser }) => {
  const normal = await (await browser.newContext()).newPage();
  await normal.goto("/");
  await expect.poll(() => normal.locator(".hero-video").evaluate((v: HTMLVideoElement) => v.currentTime), { timeout: 15000 }).toBeGreaterThan(0.2);
  await normal.getByRole("button", { name: "Pause the video" }).click();
  await expect(normal.locator(".hero-video")).toHaveJSProperty("paused", true);

  const calm = await (await browser.newContext({ reducedMotion: "reduce" })).newPage();
  await calm.goto("/");
  const saver = await (await browser.newContext()).newPage();
  await saver.addInitScript(() => Object.defineProperty(navigator, "connection", { value: { saveData: true, effectiveType: "4g" } }));
  await saver.goto("/");
  await saver.waitForTimeout(2000);
  expect(await calm.locator(".hero-video").count()).toBe(0);
  expect(await saver.locator(".hero-video").count()).toBe(0);
  await calm.getByRole("button", { name: "Play the gameplay video" }).click();
  await expect(calm.locator(".hero-video")).toHaveCount(1);
});

test("unknown pages answer 404 in the visitor's language", async ({ page }) => {
  expect((await page.goto("/nothing/here"))!.status()).toBe(404);
  await expect(page.getByRole("heading", { name: "Out of bounds" })).toBeVisible();
  expect((await page.goto("/pt-BR/nada"))!.status()).toBe(404);
  expect(await page.locator("html").getAttribute("lang")).toBe("pt-BR");
});

test("search engines get the public pages and nothing private", async ({ page, request }) => {
  const map = await (await request.get("/sitemap.xml")).text();
  for (const p of ["/download", "/pt-BR/project", "/docs/faq", "/ja/project", "/zh-CN/docs/faq"]) expect(map).toContain(p + "</loc>");
  expect(map).not.toMatch(/\/account|\/login|\/player/);
  const robots = await (await request.get("/robots.txt")).text();
  expect(robots).toMatch(/Disallow: \/api\/[\s\S]*Sitemap: http/);
  await page.goto("/account");
  expect(await page.locator('meta[name="robots"]').getAttribute("content")).toContain("noindex");
  await page.goto("/");
  const data = JSON.parse((await page.locator('script[type="application/ld+json"]').textContent())!);
  expect(data["@type"]).toBe("SoftwareApplication");
  for (const f of ["/media/og-en.jpg", "/media/og-pt-BR.jpg", "/media/og-pt-PT.jpg", "/media/og-ja.jpg", "/media/og-ru.jpg", "/media/og-zh-CN.jpg", "/icon.png", "/favicon.ico"]) expect((await request.get(f)).status(), f).toBe(200);
});

test("security headers are sent and the health check answers", async ({ request }) => {
  const h = (await request.get("/")).headers();
  expect(h["content-security-policy"]).toContain("frame-ancestors 'none'");
  expect(h["content-security-policy"]).not.toContain("unsafe-eval");
  expect(h["x-content-type-options"]).toBe("nosniff");
  expect(h["x-powered-by"]).toBeUndefined();
  expect((await request.get("/api/health")).status()).toBe(200);
});
