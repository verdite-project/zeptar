#!/usr/bin/env bash
# A made-up GitHub release for the update tests (docs/LAUNCHER.md, "Testing"), never published: signed as
# scripts/release-sign.sh signs a real one, but with a key made here for this one test.
#   packaging/test_release.sh DIR VERSION FILE...   -> DIR/release.json, SHA256SUMS, SHA256SUMS.sig, key.pub, url
# The launcher reads it with ZEPTAR_UPDATE_LATEST_URL and ZEPTAR_UPDATE_URL set to what DIR/url says, and
# ZEPTAR_UPDATE_KEY to what DIR/key.pub says. Linux, or Git Bash on Windows.
set -euo pipefail
[ $# -ge 3 ] || { echo "usage: $0 DIR VERSION FILE..." >&2; exit 2; }
root=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$1"
dir=$(cd "$1" && pwd)
version=$2
shift 2

file_url() {
    if command -v cygpath >/dev/null; then
        echo "file:///$(cygpath -m "$1")"
    else
        echo "file://$1"
    fi
}
asset() { # its entry in GitHub's answer
    printf '{"name": "%s", "size": %s, "browser_download_url": "%s"}' \
        "$(basename "$1")" "$(wc -c < "$1" | tr -d ' ')" "$(file_url "$1")"
}

for file in "$@"; do
    cp "$file" "$dir/"
done
(cd "$dir" && for file in "$@"; do sha256sum "$(basename "$file")"; done > SHA256SUMS)
openssl genpkey -algorithm ed25519 -out "$dir/key.pem"
"$root/scripts/release-sign.sh" public-key "$dir/key.pem" > "$dir/key.pub"
RELEASE_SIGNING_KEY_FILE="$dir/key.pem" RELEASE_PUBLIC_KEY="$(cat "$dir/key.pub")" \
    "$root/scripts/release-sign.sh" sign "$dir/SHA256SUMS"
{
    printf '{"tag_name": "v%s", "html_url": "https://github.com/verdite-project/zeptar/releases/tag/v%s", "assets": [' \
        "$version" "$version"
    asset "$dir/SHA256SUMS"
    printf ', '
    asset "$dir/SHA256SUMS.sig"
    for file in "$@"; do
        printf ', '
        asset "$dir/$(basename "$file")"
    done
    printf ']}\n'
} > "$dir/release.json"
file_url "$dir/release.json" > "$dir/url"
