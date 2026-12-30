# Deployment

This document describes how to run the site. It does not publish anything by itself.

## Build

On the machine that will serve the site, or on a build machine with the same Node version:

```bash
npm ci
npm run build
```

The build writes `.next/standalone`. `scripts/standalone.mjs` copies `public` and `.next/static` next to it.

## Process

Run **one** Node process. Release cache and session refresh live in that process.

```bash
cd /opt/sonic4-website
set -a
. /etc/sonic4-website.env
set +a
HOSTNAME=127.0.0.1 PORT=3000 node .next/standalone/server.js
```

A systemd unit is in `deploy/sonic4-website.service`. An nginx example is in `deploy/nginx.conf`.

Environment names are in `.env.example`. None of them is read by the browser. Do not put secrets in `NEXT_PUBLIC_*`.

## Proxy

Terminate TLS in front of Node. Forward `Host` and, if `API_FORWARD_CLIENT_IP=true`, replace `X-Real-IP` with the visitor's address. Do not pass a client-supplied `X-Real-IP` through.

Health check: `GET /api/health` returns `{"status":"ok"}` even when GitHub or the online API is down.

## After a new game release

Nothing to rebuild. The site reads GitHub. If the fallback list should match the new release when GitHub is unreachable, replace `src/content/releases-snapshot.json` with the GitHub releases payload and rebuild.

## What this repository does not do

It does not change the online server, the production host, or DNS. Those stay with whoever operates them.
