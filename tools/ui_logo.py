#!/usr/bin/env python3
"""The F1 menu's logo (port/ui/art/logo.png, logo_rurufon.png) as the raw pictures the program carries
(port/ui/res/*.rgba), so the program needs no PNG decoder: "ZRGB", the width and the height (32-bit little-endian),
then straight RGBA, rows top first (port/ui/logo_art.h reads it). Run after changing a picture; both are committed.
Needs Pillow.

With arguments, first makes the two PNGs from the trailer's logos (Mason Bold), WORD without Rurufon and FULL with her:
    tools/ui_logo.py WORD.png FULL.png
Both go on one canvas, FULL's own edges, with the word at the same place, so the menu's logo stays where it is when
she joins it."""
import struct
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageStat

WORD_TOP = 337  # where WORD's top edge lies in FULL (her blade reaches below the letters, so not at the bottom)
WIDTH = 504  # 84 dp (menu.rcss #logo) at 6 pixels a dp, which is 4K
ROOT = Path(__file__).resolve().parent.parent
ART, CARRIED = ROOT / "port/ui/art", ROOT / "port/ui/res"


def shrink(picture: Image.Image) -> Image.Image:
    height = round(WIDTH * picture.height / picture.width)
    # (premultiplied, so what is clear lends the edges no colour)
    return picture.convert("RGBa").resize((WIDTH, height), Image.Resampling.LANCZOS).convert("RGBA")


def check_word_in_place(alone: Image.Image, full: Image.Image) -> None:
    # (the R's end of the word, where she does not reach)
    end = (full.width * 5 // 6, 0, full.width, full.height)
    difference = ImageChops.difference(alone.crop(end).getchannel("A"), full.crop(end).getchannel("A"))
    if ImageStat.Stat(difference).mean[0] > 1.0:
        raise SystemExit("the word is not at the same place in both logos: WORD_TOP is wrong for these")


def make_art(word_file: str, full_file: str) -> None:
    word, full = Image.open(word_file).convert("RGBA"), Image.open(full_file).convert("RGBA")
    if word.width != full.width:
        raise SystemExit("the two logos differ in width: their words would not match")
    edges = full.getchannel("A").getbbox()
    alone = Image.new("RGBA", full.size)
    alone.paste(word, (0, WORD_TOP))
    check_word_in_place(alone, full)
    shrink(alone.crop(edges)).save(ART / "logo.png")
    shrink(full.crop(edges)).save(ART / "logo_rurufon.png")


def carry(name: str) -> None:
    picture = Image.open(ART / f"{name}.png").convert("RGBA")
    target = CARRIED / f"{name}.rgba"
    target.write_bytes(b"ZRGB" + struct.pack("<II", *picture.size) + picture.tobytes())
    print(f"{target}: {picture.width} x {picture.height}")


def main() -> int:
    if len(sys.argv) == 3:
        make_art(*sys.argv[1:])
    elif len(sys.argv) != 1:
        raise SystemExit(__doc__)
    carry("logo")
    carry("logo_rurufon")
    return 0


if __name__ == "__main__":
    sys.exit(main())
