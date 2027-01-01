#!/usr/bin/env python3
"""The Language row's flags (port/ui/art/flag_*.svg, Wikimedia Commons, public domain) as the raw pictures the program
carries (port/ui/res/flag_*.rgba; tools/ui_logo.py has the form). Run after changing one; both are committed. Needs
Pillow, and ImageMagick with librsvg."""
import struct
import subprocess
import sys
from io import BytesIO
from pathlib import Path

from PIL import Image

HEIGHT = 72  # 10 dp (menu.rcss, flag) at 7 pixels a dp, which is past 4K
ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    for source in sorted((ROOT / "port/ui/art").glob("flag_*.svg")):
        drawn = subprocess.run(["magick", "-background", "none", "-density", "300", f"RSVG:{source}", "png:-"],
                               check=True, capture_output=True).stdout
        picture = Image.open(BytesIO(drawn)).convert("RGBA")
        picture = picture.resize((round(HEIGHT * picture.width / picture.height), HEIGHT), Image.Resampling.LANCZOS)
        target = ROOT / "port/ui/res" / f"{source.stem}.rgba"
        target.write_bytes(b"ZRGB" + struct.pack("<II", *picture.size) + picture.tobytes())
        print(f"{target}: {picture.width} x {picture.height}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
