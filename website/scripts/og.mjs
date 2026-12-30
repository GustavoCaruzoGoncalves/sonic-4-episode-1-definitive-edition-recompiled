// Draws the pictures shown when a page is shared: node scripts/og.mjs
import { readFileSync } from "node:fs";
import { chromium } from "@playwright/test";
const root = new URL("..", import.meta.url);
const data = (f, type) => `data:${type};base64,${readFileSync(new URL(f, root)).toString("base64")}`;
const file = (f) => readFileSync(new URL(f, root), "utf8");
const titleOf = (lang) => {
  const src = file(lang === "en" ? "src/content/en.ts" : `src/content/${lang}.ts`);
  const title = /title: \["([^"]+)", "([^"]+)"\]/.exec(src);
  const platforms = /platforms: \{ title: "([^"]+)"/.exec(src);
  if (!title || !platforms) throw new Error(`missing title in ${lang}`);
  return [title[1], title[2], platforms[1]];
};
const langs = ["en", "pt-BR", "pt-PT", "es", "fr", "de", "it", "nl", "pl", "tr", "ru", "uk", "ja", "ko", "zh-CN", "zh-TW"];
const cjk = { ja: "Noto Sans CJK JP", ko: "Noto Sans CJK KR", "zh-CN": "Noto Sans CJK SC", "zh-TW": "Noto Sans CJK TC" };
const browser = await chromium.launch({ executablePath: process.env.E2E_CHROME ?? "/usr/bin/google-chrome", args: ["--no-sandbox"] });
const page = await browser.newPage({ viewport: { width: 1200, height: 630 } });
for (const lang of langs) {
  const [a, b, c] = titleOf(lang);
  const display = cjk[lang] ? `"${cjk[lang]}"` : /^(ru|uk)$/.test(lang) ? "X" : "K";
  const body = cjk[lang] ? `"${cjk[lang]}"` : "I";
  await page.setContent(`<style>
    @font-face { font-family: K; src: url(${data("src/fonts/kanit-latin-800-italic.woff2", "font/woff2")}); }
    @font-face { font-family: K; src: url(${data("src/fonts/kanit-latin-ext-800-italic.woff2", "font/woff2")}); }
    @font-face { font-family: X; src: url(${data("src/fonts/exo-2-cyrillic-wght-italic.woff2", "font/woff2")}); font-weight: 100 900; font-style: italic; }
    @font-face { font-family: X; src: url(${data("src/fonts/exo-2-cyrillic-ext-wght-italic.woff2", "font/woff2")}); font-weight: 100 900; font-style: italic; }
    @font-face { font-family: I; src: url(${data("src/fonts/inter-latin-wght-normal.woff2", "font/woff2")}); font-weight: 100 900; }
    @font-face { font-family: I; src: url(${data("src/fonts/inter-latin-ext-wght-normal.woff2", "font/woff2")}); font-weight: 100 900; }
    @font-face { font-family: I; src: url(${data("src/fonts/inter-cyrillic-wght-normal.woff2", "font/woff2")}); font-weight: 100 900; }
    @font-face { font-family: I; src: url(${data("src/fonts/inter-cyrillic-ext-wght-normal.woff2", "font/woff2")}); font-weight: 100 900; }
    body { margin: 0; width: 1200px; height: 630px; position: relative; overflow: hidden; color: #fff; background: linear-gradient(95deg, #050a1ff5 25%, #050a1f66), url(${data("public/media/hero.jpg", "image/jpeg")}) center / cover; }
    h1 { position: absolute; left: 64px; top: 118px; margin: 0; font: italic 800 84px/.98 ${display}, sans-serif; letter-spacing: -1px; white-space: nowrap; } h1 b { display: block; margin-left: 28px; color: #ffcc28; font-weight: 800; white-space: nowrap; }
    p { position: absolute; left: 66px; top: 360px; width: 560px; margin: 0; font: 600 28px/1.35 ${body}, sans-serif; }
    img { position: absolute; right: 28px; top: 34px; width: 500px; }
    i { position: absolute; inset: auto 0 0; height: 40px; border-top: 7px solid #ffcc28; background: conic-gradient(#1c47c9 25%, #0b2a94 0 50%, #1c47c9 0 75%, #0b2a94 0) 0 0 / 40px 40px; }
  </style><h1>${a}<b>${b}</b></h1><p>${c}</p><img src="${data("public/media/emblem.png", "image/png")}"><i></i>`);
  await page.evaluate(() => document.fonts.ready);
  await page.evaluate(() => {
    const h1 = document.querySelector("h1");
    const line = h1.querySelector("b");
    let size = parseFloat(getComputedStyle(h1).fontSize);
    while (size > 36 && (h1.scrollWidth > 620 || line.scrollWidth > 592)) {
      size -= 2;
      h1.style.fontSize = `${size}px`;
    }
    const p = document.querySelector("p");
    p.style.top = `${Math.max(340, h1.offsetTop + h1.offsetHeight + 28)}px`;
  });
  await page.screenshot({ path: new URL(`public/media/og-${lang}.jpg`, root).pathname, type: "jpeg", quality: 86 });
}
await browser.close();
