#!/usr/bin/env bash
# Signs a release's SHA256SUMS with the project's Ed25519 release key (docs/LAUNCHER.md, "Updates"), as
# Verdite1's scripts/release-sign.sh does. The launcher puts an update in place only when SHA256SUMS.sig is good for
# deploy/release-key.pub (compiled in by CMake) and the file's SHA-256 is in SHA256SUMS.
#
#   scripts/release-sign.sh release v0.4.0     # the draft's SHA256SUMS signed; SHA256SUMS.sig uploaded to it
#   scripts/release-sign.sh sign FILE          # writes FILE.sig
#   scripts/release-sign.sh verify FILE        # 0 when FILE.sig is good
#   scripts/release-sign.sh public-key PEM     # the 64 hex digits for deploy/release-key.pub
#   scripts/release-sign.sh new-key            # makes the key, once; refuses to replace one
#
# The private key is a PEM Ed25519 key kept by the owner, outside the repository and off GitHub:
# $RELEASE_SIGNING_KEY_FILE, else ~/.config/zeptar-release/release-signing-key.pem. The signature is the file's
# exact bytes signed, as 128 hex digits and a line end. RELEASE_PUBLIC_KEY (64 hex digits) verifies against another
# key than deploy/release-key.pub (a test's). Needs OpenSSL 3 and, for `release`, gh.
set -euo pipefail

usage() {
    echo "usage: $0 release TAG | sign FILE | verify FILE | public-key PEM | new-key" >&2
    exit 2
}

root=$(cd "$(dirname "$0")/.." && pwd)
key_file="${RELEASE_SIGNING_KEY_FILE:-$HOME/.config/zeptar-release/release-signing-key.pem}"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# raw bytes from hex on stdin (no xxd everywhere)
from_hex() {
    python3 -c 'import sys; sys.stdout.buffer.write(bytes.fromhex(sys.stdin.read().strip()))'
}
to_hex() {
    od -An -v -tx1 | tr -d ' \n'
}

sign() {
    [ -f "$key_file" ] || { echo "$0: no signing key at $key_file" >&2; exit 1; }
    openssl pkeyutl -sign -rawin -inkey "$key_file" -in "$1" -out "$work/signature"
    { to_hex < "$work/signature"; echo; } > "$1.sig"
    verify "$1"
}

verify() {
    local public
    tr -d ' \n' < "$1.sig" | from_hex > "$work/signature"
    # any one of the keys, as the launcher takes it
    for public in ${RELEASE_PUBLIC_KEY:-$(cat "$root/deploy/release-key.pub")}; do
        # an Ed25519 SubjectPublicKeyInfo: its fixed 12 bytes, then the key
        printf '302a300506032b6570032100%s' "$public" | from_hex > "$work/public.der"
        if openssl pkeyutl -verify -rawin -pubin -inkey "$work/public.der" -keyform DER -in "$1" \
            -sigfile "$work/signature" >/dev/null 2>&1; then
            echo "$1.sig: good (key ${public:0:16}...)"
            return
        fi
    done
    echo "$1.sig: NOT good for any release key" >&2
    exit 1
}

public_key() {
    openssl pkey -in "$1" -pubout -outform DER | tail -c 32 | to_hex
    echo
}

case "${1:-}" in
release)
    [ $# -eq 2 ] || usage
    gh release download "$2" --pattern SHA256SUMS --dir "$work"
    # every file of the release is listed, so none was added or replaced after the workflow wrote the list
    gh release view "$2" --json assets -q '.assets[].name' | grep -vx 'SHA256SUMS\|SHA256SUMS.sig' | sort > "$work/assets"
    sed 's/^[0-9a-f]\{64\} [ *]//' "$work/SHA256SUMS" | sort > "$work/listed"
    if ! cmp -s "$work/assets" "$work/listed"; then
        echo "$0: SHA256SUMS does not list exactly the release's files:" >&2
        diff "$work/listed" "$work/assets" >&2 || true
        exit 1
    fi
    sign "$work/SHA256SUMS"
    gh release upload "$2" "$work/SHA256SUMS.sig" --clobber
    echo "Signed $2. Publishing the draft is what players' launchers see."
    ;;
sign)
    [ $# -eq 2 ] || usage
    sign "$2"
    ;;
verify)
    [ $# -eq 2 ] || usage
    verify "$2"
    ;;
public-key)
    [ $# -eq 2 ] || usage
    public_key "$2"
    ;;
new-key)
    [ $# -eq 1 ] || usage
    [ ! -e "$key_file" ] || { echo "$0: $key_file already exists; a new key strands every launcher already out" >&2; exit 1; }
    mkdir -p "$(dirname "$key_file")"
    (umask 077 && openssl genpkey -algorithm ed25519 -out "$key_file")
    echo "Made $key_file. Back it up: without it no release can update a player's launcher again."
    echo "Its public half, a line of its own in deploy/release-key.pub:"
    public_key "$key_file"
    ;;
*)
    usage
    ;;
esac
