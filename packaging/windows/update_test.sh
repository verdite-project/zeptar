#!/usr/bin/env bash
# Real updates on Windows, one of the unpacked zip and one of an installed copy (docs/LAUNCHER.md, "Testing";
# release.yml's windows-installer job runs it in Git Bash):
#   packaging/windows/update_test.sh DIST OLD_VERSION NEW_VERSION FAKE_GAME.exe
# DIST holds both versions' Zeptar-VERSION-win-x64.zip and -setup.exe. The launchers are the packages' own; the game is a
# pretend one (launcher/tests/fake_game.cpp, FAKE_GAME_UPDATE_TO), as CI has no disc: it asks for the update as the
# game's Update does, once, and notes each time it is played. The new launcher must put itself in place and play it again.
set -euo pipefail
[ $# -eq 4 ] || { echo "usage: $0 DIST OLD_VERSION NEW_VERSION FAKE_GAME.exe" >&2; exit 2; }
root=$(cd "$(dirname "$0")/../.." && pwd)
dist=$(cd "$1" && pwd) old=$2 new=$3 fake=$(realpath "$4")
work=$(mktemp -d)
fail() {
    echo "FAILED: $1" >&2
    cat "$work"/*.log >&2 || true
    ls -la "$work"/* >&2 || true
    exit 1
}
version_of() { "$1/zeptar-launcher.exe" --version | tr -d '\r' | sed 's/^Zeptar launcher //'; }

"$root/packaging/test_release.sh" "$work/release" "$new" "$dist/Zeptar-$new-win-x64.zip" "$dist/Zeptar-$new-win-x64-setup.exe"
ZEPTAR_UPDATE_LATEST_URL=$(cat "$work/release/url")
ZEPTAR_UPDATE_KEY=$(cat "$work/release/key.pub")
export ZEPTAR_UPDATE_LATEST_URL ZEPTAR_UPDATE_KEY
export ZEPTAR_UPDATE_URL=$ZEPTAR_UPDATE_LATEST_URL
ZEPTAR_LAUNCHER_GAME=$(cygpath -m "$fake")
export ZEPTAR_LAUNCHER_GAME FAKE_GAME_DISC=pretend.cue FAKE_GAME_UPDATE_TO="v$new"

update() { # KIND FOLDER: the copy in FOLDER updates itself
    local kind=$1 folder=$2 data="$work/data-$1"
    mkdir -p "$data"
    FAKE_GAME_FOLDER=$(cygpath -m "$data")
    export FAKE_GAME_FOLDER
    [ "$(version_of "$folder")" = "$old" ] || fail "$kind: the copy to update is not $old"
    timeout 120 "$folder/zeptar-launcher.exe" > "$work/$kind.log" 2>&1 || true
    for _ in $(seq 120); do
        [ "$(cat "$data/plays.txt" 2>/dev/null | wc -l)" -ge 2 ] && break
        sleep 1
    done
    [ "$(cat "$data/plays.txt" 2>/dev/null | wc -l)" -eq 2 ] || fail "$kind: the new launcher did not start and play"
    [ "$(version_of "$folder")" = "$new" ] || fail "$kind: the copy is still $(version_of "$folder")"
    echo "$kind: $old updated itself to $new and started again"
}

mkdir -p "$work/zip"
(cd "$work/zip" && /c/Windows/System32/tar.exe -xf "$(cygpath -m "$dist/Zeptar-$old-win-x64.zip")")
update zip "$work/zip/Zeptar-$old-win-x64"

MSYS2_ARG_CONV_EXCL='*' "$dist/Zeptar-$old-win-x64-setup.exe" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART \
    "/DIR=$(cygpath -w "$work/installed")"
update installer "$work/installed"
sleep 5 # (the launcher that was started last, ending)
MSYS2_ARG_CONV_EXCL='*' "$work/installed/unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART
echo "Windows updates: passed"
