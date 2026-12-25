#!/bin/sh
# packaging/licenses.sh REPO SDL3_LICENSE DEST: the licences of what a package carries, into DEST (both packages)
set -eu
repo=$1
sdl=$2
dest=$3
mkdir -p "$dest"
cp "$repo/LICENSE" "$dest/Zeptar.txt"
cp "$repo/decomp/LICENSE" "$dest/shadow-tower-decomp.txt"
cp "$sdl" "$dest/SDL3.txt"
cp "$repo/third_party/rmlui/LICENSE.txt" "$dest/RmlUi.txt"
cp "$repo/third_party/freetype/FTL.TXT" "$dest/FreeType.txt"
cp "$repo/third_party/imgui/LICENSE.txt" "$dest/DearImGui.txt"
cp "$repo/third_party/cabin/OFL.txt" "$dest/Cabin-OFL.txt"
cp "$repo/third_party/barlow/OFL.txt" "$dest/Barlow-OFL.txt"
cp "$repo/third_party/cjson/LICENSE" "$dest/cJSON.txt"
cp "$repo/third_party/verdot/pictures/third_party/README.md" "$dest/stb_image.txt"
cp "$repo/third_party/verdot/sound/third_party/libogg/COPYING" "$dest/libogg.txt"
cp "$repo/third_party/verdot/sound/third_party/libvorbis/COPYING" "$dest/libvorbis.txt"
cp "$repo/third_party/monocypher/LICENCE.md" "$dest/Monocypher.txt"
cp "$repo/third_party/kenney_input_prompts/CC0-Kenney-Input-Prompts.txt" "$dest/Kenney-Input-Prompts.txt"
