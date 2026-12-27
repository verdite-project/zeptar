#!/usr/bin/env bash
# One real update of the AppImage, from the title's offer to the new version playing (docs/LAUNCHER.md, "Testing"):
#   packaging/appimage/update_test.sh OLD.AppImage NEW.AppImage DISC.cue
# The old AppImage runs the real game on the disc; its launcher finds the made-up release (packaging/test_release.sh), the
# title offers it, Enter chooses Update, and the launcher checks, installs and starts the new one. Then a release whose
# file was changed after signing, which must be refused. Needs a desktop (the update
# opens the launcher's window), FUSE, curl and OpenSSL. Settings and saves are a scratch folder's, never the player's.
set -euo pipefail
[ $# -eq 3 ] || { echo "usage: $0 OLD.AppImage NEW.AppImage DISC.cue" >&2; exit 2; }
root=$(cd "$(dirname "$0")/../.." && pwd)
old=$(realpath "$1") new=$(realpath "$2") disc=$(realpath "$3")
version_of() { "$1" --version | sed 's/^Zeptar launcher //'; }
old_version=$(version_of "$old")
new_version=$(version_of "$new")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fail() {
    echo "FAILED: $1" >&2
    tail -n 40 "$work"/*.log >&2 || true
    exit 1
}

"$root/packaging/test_release.sh" "$work/release" "$new_version" "$new"
export HOME="$work/home" XDG_DATA_HOME="$work/home/.local/share" XDG_CONFIG_HOME="$work/home/.config"
export ST_DATA_DIR="$work/data"
mkdir -p "$XDG_DATA_HOME" "$XDG_CONFIG_HOME" "$ST_DATA_DIR/saves" "$work/app"
echo "a save" > "$ST_DATA_DIR/saves/kept.txt"
printf '%s\n' "$disc" > "$ST_DATA_DIR/disc.txt"
installed="$work/app/Zeptar.AppImage"
export ZEPTAR_UPDATE_LATEST_URL ZEPTAR_UPDATE_URL ZEPTAR_UPDATE_KEY
ZEPTAR_UPDATE_LATEST_URL=$(cat "$work/release/url")
ZEPTAR_UPDATE_URL=$ZEPTAR_UPDATE_LATEST_URL
ZEPTAR_UPDATE_KEY=$(cat "$work/release/key.pub")
# (Enter at the offer, which holds the game still: scripted keys go on through that only headless; the new version, which
# offers nothing, leaves the title for the opening movie)
printf '900 key down Return\n902 key up Return\n' > "$work/enter.txt"
game=(--headless --realtime --menu-pause-headless --no-audio --start title --until-program str --kbm-events "$work/enter.txt")

run_old() { # LOG: the old version installed and played until its launcher ends
    cp "$old" "$installed"
    chmod +x "$installed"
    rm -f "$ST_DATA_DIR/update.json"
    timeout 60 "$installed" -- "${game[@]}" > "$1" 2>&1 || true
}

echo "== $old_version updates to $new_version"
run_old "$work/update.log"
grep -q "v$new_version offered at the title" "$work/update.log" || fail "the title did not offer v$new_version"
grep -q "v$new_version is in place; starting it" "$work/update.log" || fail "the launcher did not install v$new_version"
cmp -s "$installed" "$new" || fail "the installed AppImage is not the new release's file"
[ "$(version_of "$installed")" = "$new_version" ] || fail "the installed AppImage is not $new_version"
# the new one started by itself: its game's log takes the old one's place in the data folder
for _ in $(seq 90); do
    grep -q "STR.EXE starts: the run ends here" "$ST_DATA_DIR/zeptar.log" 2>/dev/null && break
    sleep 1
done
grep -q "STR.EXE starts: the run ends here" "$ST_DATA_DIR/zeptar.log" || fail "the new version did not start and play"
! grep -q "offered at the title" "$ST_DATA_DIR/zeptar.log" || fail "the new version offers itself"
grep -q "a save" "$ST_DATA_DIR/saves/kept.txt" || fail "the saves were touched"
echo "   offered at the title, installed, started again by itself; saves kept"

echo "== a release changed after signing is refused"
printf 'x' >> "$work/release/$(basename "$new")"
run_old "$work/refused.log"
grep -q "the update stopped: The download's checksum does not match" "$work/refused.log" || fail "a changed file was not refused"
cmp -s "$installed" "$old" || fail "a refused update changed the AppImage"
echo "   refused; still $old_version"
echo "AppImage update: passed"
