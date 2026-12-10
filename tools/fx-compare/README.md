# fx-compare: every spell and magic, native against the oracle

`fx_compare.py` makes the game show every effect it has (the creatures' spells and the player's
magics) and compares the native renderer's picture of it with the oracle's. How it works, what it
found and what was done about it: [docs/FX_COMPARE.md](../../docs/FX_COMPARE.md).

```sh
cmake --preset windows-clang-compare && cmake --build out/windows-clang-compare
python tools/fx-compare/fx_compare.py --exe out/windows-clang-compare/shadowtower.exe \
    --disc "Shadow Tower (USA).cue" --out out/fx-compare [--kinds 89,4] [--jobs 6] [--keep]
```

Needs the comparison build (`ST_STATE_COMPARE`: only it can leave the effects out of the oracle's
picture), Python 3 with numpy and Pillow, and the retail disc. Runs headless and silent. Writes
`report.txt` (one line per effect, worst first), `report.json`, `sheet.png` and
`evidence/<case>.png` (the worst frames: oracle | native | the two effect masks). The pictures are
of the game: keep them local, never commit them.
