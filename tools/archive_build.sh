#!/bin/bash
# Keeps a copy of a play build, so that its save states still load after the next update
# (docs/SAVE_STATES.md, "Keeping builds"): a state loads only in the build that made it.
#
# usage: tools/archive_build.sh [BUILD_DIR]
#   BUILD_DIR  default out/windows-clang (Windows) or out/linux-clang
#
# Copies the program, its SDL3 library and st_state_tool to $ST_BUILDS/<commit>/ (default: the
# st-builds folder beside the checkout), with build_id.txt (the build id states carry) and
# commit.txt. A build with uncommitted changes goes to <commit>-dirty-<build id>. Bug states go in
# $ST_BUILDS/bugs/, named after the build folder they load in.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) exe=.exe; default=out/windows-clang ;;
    *) exe=; default=out/linux-clang ;;
esac
build=${1:-$root/$default}
[ -x "$build/zeptar$exe" ] || { echo "no $build/zeptar$exe: build it first" >&2; exit 1; }
builds=${ST_BUILDS:-$(cd "$root/.." && pwd)/st-builds}
id=$("$build/zeptar$exe" --build-id | tr -d '\r')
sha=$(git -C "$root" rev-parse --short=12 HEAD)
name=$sha
[ -n "$(git -C "$root" status --porcelain --untracked-files=no)" ] && name=$sha-dirty-$id
dest=$builds/$name
mkdir -p "$dest" "$builds/bugs"
cp "$build/zeptar$exe" "$dest/"
for f in "$build"/SDL3*.dll "$build"/libSDL3*.so* "$build/st_state_tool$exe"; do
    [ -e "$f" ] && cp "$f" "$dest/"
done
echo "$id" > "$dest/build_id.txt"
git -C "$root" log -1 --format='%H %cs %s' > "$dest/commit.txt"
echo "$dest (build $id)"
