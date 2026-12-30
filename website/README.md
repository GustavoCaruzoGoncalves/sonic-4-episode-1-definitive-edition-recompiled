# Sonic 4 Episode I Recompiled — official website

Public site of the fan project. It presents the game, serves the GitHub downloads, and talks to the existing online server. It does not ship game files, keys, or a second account system.

This folder is the website source inside the public game repository. The production address planned for the site is `https://sonic4recomp.gustavocaruzo.cloud`. Hosting is a separate step.

## What it is

- Next.js App Router, React and TypeScript.
- English at the root. The other fifteen languages of the launcher and the game live under `/<lang>/`.
- Session tokens stay in httpOnly cookies. The browser never talks to the API directly.
- Releases come from GitHub. If GitHub does not answer, the last saved list is shown.

## Run it

Node 22 or newer.

```bash
cp .env.example .env.production   # or export the same names
npm ci
npm run dev                       # http://localhost:3000
```

`SITE_URL` is the public address of this site. `API_BASE_URL` is the online server, without `/api/v1`. For a local look at the live project:

```bash
SITE_URL=http://localhost:3000 API_BASE_URL=https://sonic4ep1apirecomp.gustavocaruzo.cloud npm run dev
```

Do not point account tests at the production API.

## Production build

```bash
npm run build
SITE_URL=https://example.com API_BASE_URL=http://127.0.0.1:8080 npm start
```

`npm start` runs `.next/standalone/server.js`. See [docs/DEPLOYMENT.md](docs/DEPLOYMENT.md).

## Tests

```bash
npm run typecheck
npm test
```

There is no ESLint config in this repository. TypeScript is the static check.

End-to-end tests need a production build already listening, and a **test** copy of the online server. They create and delete accounts.

```bash
# public pages, against a local production server
E2E_BASE=http://localhost:3105 npm run test:e2e -- e2e/public.spec.ts

# accounts, only with the test server's mail folder
E2E_BASE=http://localhost:3105 E2E_MAIL=/path/to/test-mail npm run test:e2e -- e2e/account.spec.ts
```

`E2E_BASE` must be localhost. `E2E_NETWORK=1` also asks GitHub whether each download address answers.

## Languages and pictures

The language is the one chosen in the menu (`s4_lang`), otherwise the browser's `Accept-Language`, otherwise English.

Pictures that contain words exist once per language: `public/media/shots/name.LANG.jpg`. Open Graph pictures are `public/media/og-LANG.jpg`, drawn by `node scripts/og.mjs`.

## Online features

The site uses the routes listed in `src/lib/online/allowed.ts`. There is no user search beyond the exact name (`GET /profiles/{username}`). The server has no avatars. Presence is read from `GET /friends`; the site does not publish presence of its own.

Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/LIMITATIONS.md](docs/LIMITATIONS.md).
