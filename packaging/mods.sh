#!/bin/sh
# packaging/mods.sh BUILD PROGRAMS LICENSES: what mods' scripts need, from the build folder to beside the program (both
# packages): verdot/ and libverdot, with its licence to LICENSES. Without libverdot (docs/BUILDING.md) mods' scripts would
# not run, so no package is made.
set -eu
build=$1
programs=$2
licenses=$3
cp -r "$build/verdot" "$programs/"
found=
for library in libverdot.so libverdot.dll libc++.dll libunwind.dll; do
  if [ -f "$build/$library" ]; then
    cp "$build/$library" "$programs/"
    found=1
  fi
done
if [ -z "$found" ]; then
  echo "libverdot is not in out/verdot, so mods' scripts would not run in this package: docs/PACKAGING.md, The script engine" >&2
  exit 1
fi
mv "$programs/verdot/GODOT_LICENSE.txt" "$licenses/Godot.txt"
