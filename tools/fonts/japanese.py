#!/usr/bin/env python3
"""The fonts of the Japanese menus (docs/F1_MENU.md, "Languages"), made from their originals:

  python3 -I tools/fonts/japanese.py NotoSansJP.ttf fusion-pixel-12px-monospaced-ja.bdf

  third_party/noto_sans_jp/NotoSansJP-{Regular,Bold}.ttf  Noto Sans JP cut to JIS level 1 and what the tables use
  port/text/pixel_glyphs_japanese.inc                      Fusion Pixel's glyphs of the characters the tables use

Run it again when a translation (port/text/japanese*.cpp) brings a character st_ui_text_test says a font lacks. Where the
originals come from: the UPSTREAM.md beside each licence in third_party/. Needs fontTools."""
import pathlib
import sys

from fontTools import subset, ttLib
from fontTools.varLib import instancer

ROOT = pathlib.Path(__file__).resolve().parents[2]
CELL = 12
ASCENT = 10  # the cell's rows above the baseline


def table_characters():
    text = "".join(path.read_text(encoding="utf-8") for path in sorted((ROOT / "port/text").glob("japanese*.cpp")))
    return {c for c in text if ord(c) > 0x7e}


def jis_level_1():
    """The signs, kana and first 2965 kanji of JIS X 0208 (rows 1..8 and 16..47)"""
    out = set()
    for row in [*range(1, 9), *range(16, 48)]:
        for cell in range(1, 95):
            try:
                out.add(bytes([row + 0xa0, cell + 0xa0]).decode("euc_jp"))
            except UnicodeDecodeError:
                pass
    return out


def write_noto(original, characters):
    for name, weight in (("Regular", 400), ("Bold", 700)):
        font = instancer.instantiateVariableFont(ttLib.TTFont(original), {"wght": weight}, updateFontNames=True)
        options = subset.Options(layout_features=[], hinting=False, name_IDs=["*"], notdef_outline=True)
        cut = subset.Subsetter(options)
        cut.populate(unicodes=[ord(c) for c in characters])
        cut.subset(font)
        path = ROOT / f"third_party/noto_sans_jp/NotoSansJP-{name}.ttf"
        font["head"].modified = font["head"].created  # (the same file each time)
        font.recalcTimestamp = False
        font.save(path)
        print(path.name, path.stat().st_size, "bytes")


def read_bdf(path):
    """character -> CELL rows, the leftmost pixel the highest of CELL bits"""
    glyphs, code, box, rows = {}, None, None, None
    for line in path.read_text(encoding="utf-8").splitlines():
        words = line.split()
        if not words:
            continue
        if words[0] == "ENCODING":
            code = int(words[1])
        elif words[0] == "BBX":
            box = [int(n) for n in words[1:5]]
        elif words[0] == "BITMAP":
            rows = []
        elif words[0] == "ENDCHAR":
            width, height, left, below = box
            cell = [0] * CELL
            top = ASCENT - below - height
            for y, row in enumerate(rows):
                bits = int(row, 16) >> (len(row) * 4 - width)  # width bits
                shift = CELL - width - left
                if 0 <= top + y < CELL:
                    cell[top + y] = (bits << shift if shift >= 0 else bits >> -shift) & (1 << CELL) - 1
            glyphs[code] = cell
            rows = None
        elif rows is not None:
            rows.append(words[0])
    return glyphs


def placed(rows):
    """The glyph a pixel to the right where its last column is free, as the disc's own kanji lie in their cells"""
    return rows if any(row & 1 for row in rows) else [row >> 1 for row in rows]


def write_pixels(original, characters):
    glyphs = read_bdf(original)
    missing = [c for c in sorted(characters) if ord(c) not in glyphs]
    if missing:
        sys.exit("not in the pixel font: " + " ".join(missing))
    lines = ["/* Written by tools/fonts/japanese.py from Fusion Pixel (third_party/fusion_pixel): do not edit */"]
    for c in sorted(characters):
        lines.append(f"{{ 0x{ord(c):04x}, {{ " + ", ".join(f"0x{row:03x}" for row in placed(glyphs[ord(c)])) + " } }, /* " + c + " */")
    path = ROOT / "port/text/pixel_glyphs_japanese.inc"
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(path.name, len(characters), "characters")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    used = table_characters()
    write_pixels(pathlib.Path(sys.argv[2]), used)
    write_noto(sys.argv[1], used | jis_level_1())


main()
