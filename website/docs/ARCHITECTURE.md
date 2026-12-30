# Architecture

## Pages

`src/proxy.ts` sends English to `/en/...` internally and keeps every other language in the address. `src/lib/content.ts` is server-only: the sixteen UI catalogues and the sixteen documentation catalogues never go to the browser as a bundle of every language.

Public pages are rendered on each visit when they show releases, so a new GitHub version appears without a rebuild. Account pages read the session on the server.

## Releases

`src/lib/releases.ts` asks GitHub for the repository releases. One answer is shared:

- 10 seconds when `GITHUB_TOKEN` is set
- 75 seconds without a token

If GitHub fails, the site shows `src/content/releases-snapshot.json` and marks the list as not live. Open pages poll `/api/releases` every 20 seconds and refresh when the version hash changes.

The token, if any, stays on the server. Download buttons point at GitHub.

## Online server

The browser calls `/api/session` and `/api/online/...` on this site. Those routes:

- keep access and refresh tokens in httpOnly cookies
- check `Origin`
- allow only the paths in `src/lib/online/allowed.ts`
- refresh the session once when several requests arrive together

The account is the same one the launcher and the game use. This site has no database.

`API_FORWARD_CLIENT_IP=true` is only for a machine where the API is on loopback **and** the proxy in front of the site replaces `X-Real-IP`. Otherwise every visitor shares the rate limits of this server.

## Security headers

`next.config.ts` sets CSP, `nosniff`, a strict referrer policy, and denies framing. Scripts need `'unsafe-inline'` because the pages are static and Next.js writes inline bootstrapping. No page renders HTML written by a player.

## Fonts

Kanit italic for titles, Inter for text. Extra files cover latin-ext and Cyrillic. Japanese, Korean and Chinese use the system's Noto Sans CJK when it is installed, then the generic sans-serif.
