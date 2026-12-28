#!/usr/bin/env bash
# Copies server/ and its documents into a clone of the API's own repository and commits there.
# It does not push. A push to main INSTALLS THE API IN PRODUCTION when the tests pass, so check
# first (server/README.md, "Publishing"), look at the result, then run `git push` in the clone.
#
#   scripts/publish-api.sh <clone of sonic4-online-api> "feat: what changed"
set -euo pipefail
[ $# -eq 2 ] || { sed -n '2,7s/^# \{0,1\}//p' "$0"; exit 2; }
root="$(cd "$(dirname "$0")/.." && pwd)"
clone="$(cd "$1" && pwd)"
[ -d "$clone/.git" ] && [ "$clone" != "$root" ] || { echo "error: $1 is not a clone" >&2; exit 1; }
[ -z "$(git -C "$clone" status --porcelain)" ] || { echo "error: $1 has uncommitted changes" >&2; exit 1; }

git -C "$clone" pull -q --ff-only

staging="$(mktemp -d)"
trap 'rm -rf "$staging"' EXIT
# Only what Git would track: ignored files (.env, dumps, build output) never leave.
# server/.gitignore alone decides: the public repository's .gitignore hides server/ itself.
(cd "$root/server" && git ls-files -z -co -X .gitignore -x /client-tests/ | xargs -0 cp --parents -t "$staging")
[ -f "$staging/Cargo.toml" ] && [ -d "$staging/migrations" ] || { echo "error: the copy of server/ is incomplete" >&2; exit 1; }
mkdir "$staging/docs"
cp "$root"/docs/online-platform/*.md "$staging/docs/"
# The ranking documents they link to.
cp "$root"/docs/ONLINE_INTEGRATION/{LEADERBOARD_ARCHITECTURE,SECURITY_AND_VALIDATION}.md "$staging/docs/"
sed -i 's#\.\./ONLINE_INTEGRATION/##g' "$staging"/docs/*.md
cp "$root/LICENSE" "$staging/"
sed -i 's#\.\./docs/online-platform/#docs/#g' "$staging/README.md"

# .github (CI and deployment) exists only in that repository, so it is never deleted from here.
rsync -a --checksum --delete --exclude .git --exclude /.github --exclude /target "$staging/" "$clone/"
git -C "$clone" add -A
git -C "$clone" diff --cached --quiet && { echo "nothing changed"; exit 0; }
git -C "$clone" commit -q -m "$2"
git -C "$clone" show --stat --oneline HEAD | tail -15

echo
echo "Not pushed. A push to main is installed in production, on a server with real players."
changed="$(git -C "$clone" diff --name-only '@{upstream}' HEAD)"
if grep '^migrations/' <<<"$changed"; then
    echo "WARNING: migrations change. If the new version fails after one, the API stays down until someone acts."
fi
if grep '^deploy/' <<<"$changed"; then
    echo "WARNING: deploy/ is not installed by the push. Run deploy/install.sh by hand on the server."
fi
