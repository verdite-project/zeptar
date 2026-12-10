#!/usr/bin/env python3
"""Effects in the native renderer against the oracle, effect by effect (docs/FX_COMPARE.md).

For every effect the game can show (the creatures' spells, effect kinds 48 up, and the player's magics 0..17) the
port is run headless with --fx-test making the game show it (a creature of an area that attacks with it is put in
front of the viewer and runs its attack script; a magic is cast), twice from the same start:
  - all paths drawn, and
  - every path but `effect` drawn (--draw-only; the oracle's side needs the comparison build, ST_STATE_COMPARE).
Both runs draw the oracle and native (modern look, 4:3, drawn at 2x and filtered down to the oracle's size) beside
each other for every picture (--render-compare-look modern --render-compare-all). Drawing changes no game state, so
the two runs are the same game frame for frame, and in each renderer the difference between them is the effect's
own pixels: its mask. The masks are compared, not the pictures (native never matches the oracle pixel for pixel):
  missing = oracle effect pixels with no native effect pixel within 2 pixels (an effect native does not show),
  extra   = the other way round.
The report ranks the effects by their missing share; the evidence pictures show the worst frames.

Usage:
  fx_compare.py --exe out/windows-clang-compare/shadowtower.exe --disc "Shadow Tower (USA).cue" --out DIR
                [--kinds 89,0,1] [--jobs 6] [--keep]
Needs Python 3 with numpy and Pillow. Writes DIR/report.txt, DIR/report.json, DIR/sheet.png and
DIR/evidence/<case>.png; the raw pictures are deleted unless --keep. Nothing written holds more than pictures of
the game, which stay local (never commit them).
"""
import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

AREAS = range(0, 42)      # the play areas the teleport reaches (42..47: menus and shops)
START = 700               # the vblank the effect is started at (the area's title card is gone by then)
LENGTH = 420              # vblanks recorded from START
THRESHOLD = 24            # a pixel is the effect's when a channel moved by more than this
GROW = 2                  # pixels of slack between the two renderers' masks
MAGICS = range(0, 18)
NO_EFFECT_PATHS = "world,model,2d,frontend,other"


def run(exe, disc, args, log=None):
    env = dict(os.environ, ST_DISC=disc)
    p = subprocess.run([exe, "--headless", "--no-audio", "--skip-frontend"] + args, env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if log is not None:
        with open(log, "w") as f:
            f.write(p.stdout)
    return p.stdout


TYPE_RE = re.compile(r'\[fx\] type (\d+) kind (-?\d+) "([^"]*)" live (\d+) effects (.*)')


def catalog(exe, disc, jobs):
    """{effect kind: (area, creature kind, name)}: the first area with a live creature attacking with it"""
    def one(area):
        out = run(exe, disc, ["--teleport", str(area), "--fx-test", "300:list", "--max-vblanks", "400"])
        rows = []
        for line in out.splitlines():
            m = TYPE_RE.search(line)
            if m and int(m.group(2)) >= 0 and int(m.group(4)) > 0 and m.group(5).strip() != "none":
                rows += [(int(k), area, int(m.group(2)), m.group(3)) for k in m.group(5).split()]
        return rows

    found = {}
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        for rows in ex.map(one, AREAS):
            for kind, area, ckind, name in rows:
                if kind not in found or area < found[kind][0]:
                    found[kind] = (area, ckind, name)
    return found


def load(d):
    idx = {}
    with open(os.path.join(d, "index.txt")) as f:
        for line in f:
            n, v = line.split()
            idx[int(v)] = int(n)
    return idx


def picture(d, n, side):
    return np.asarray(Image.open(os.path.join(d, "frame_%06d_%s.png" % (n, side))).convert("RGB"), dtype=np.int16)


def grow(m, r):
    out = m.copy()
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            s = np.roll(np.roll(m, dy, 0), dx, 1)
            out |= s
    return out


def mask(a, b):
    return np.abs(a - b).max(axis=2) > THRESHOLD


def analyse(fx_dir, no_dir):
    a, b = load(fx_dir), load(no_dir)
    frames = []
    for v in sorted(set(a) & set(b)):
        if v < START:
            continue
        of, nf = picture(fx_dir, a[v], "oracle"), picture(fx_dir, a[v], "native")
        on, nn = picture(no_dir, b[v], "oracle"), picture(no_dir, b[v], "native")
        mo, mn = mask(of, on), mask(nf, nn)
        o, n = int(mo.sum()), int(mn.sum())
        miss = int((mo & ~grow(mn, GROW)).sum())
        extra = int((mn & ~grow(mo, GROW)).sum())
        frames.append({"vblank": v, "fx": a[v], "no": b[v], "oracle": o, "native": n, "missing": miss,
                       "extra": extra})
    return frames


def overlay(of, mo, mn):
    """the oracle picture darkened, oracle-only effect pixels red, native-only green, both yellow"""
    img = (of.astype(np.float32) * 0.35).astype(np.uint8)
    img[mo & ~mn] = (255, 40, 40)
    img[mn & ~mo] = (40, 255, 40)
    img[mo & mn] = (255, 230, 40)
    return img


def evidence(case, fx_dir, no_dir, frames, path):
    """the worst frames (two by missing, two by extra): oracle | native | masks"""
    by_missing = sorted(frames, key=lambda f: (f["missing"], f["oracle"]), reverse=True)[:2]
    by_extra = sorted(frames, key=lambda f: (f["extra"], f["native"]), reverse=True)[:2]
    pick = sorted({f["vblank"]: f for f in by_missing + by_extra if f["oracle"] + f["native"] > 0}.values(),
                  key=lambda f: f["vblank"])
    if not pick:
        return None
    w, h = 320, 240
    sheet = Image.new("RGB", (w * 3, (h + 14) * len(pick) + 16), (20, 20, 20))
    dr = ImageDraw.Draw(sheet)
    dr.text((4, 2), "%s   oracle | native | effect masks (red: oracle only, green: native only, yellow: both)"
            % case, fill=(230, 230, 230))
    for i, f in enumerate(pick):
        of, nf = picture(fx_dir, f["fx"], "oracle"), picture(fx_dir, f["fx"], "native")
        on, nn = picture(no_dir, f["no"], "oracle"), picture(no_dir, f["no"], "native")
        mo, mn = mask(of, on), mask(nf, nn)
        y = 16 + i * (h + 14)
        dr.text((4, y), "vblank %d: oracle %d px, native %d, missing %d, extra %d"
                % (f["vblank"], f["oracle"], f["native"], f["missing"], f["extra"]), fill=(200, 200, 200))
        sheet.paste(Image.fromarray(of.astype(np.uint8)), (0, y + 12))
        sheet.paste(Image.fromarray(nf.astype(np.uint8)), (w, y + 12))
        sheet.paste(Image.fromarray(overlay(of, mo, mn)), (2 * w, y + 12))
    sheet.save(path)
    return pick[0]["vblank"]


def run_case(args, case):
    name, steps = case["name"], case["steps"]
    base = os.path.join(args.out, "runs", name)
    fx_dir, no_dir = base + "_fx", base + "_no"
    for d in (fx_dir, no_dir):
        shutil.rmtree(d, ignore_errors=True)
    common = ["--teleport", str(case["area"]),
              "--fx-test", steps, "--max-vblanks", str(START + LENGTH),
              "--render-compare-look", "modern", "--render-compare-scale", "2", "--render-compare-all", "1",
              "--render-compare-from", str(START)]
    log = run(args.exe, args.disc, common + ["--render-compare", fx_dir], fx_dir + ".log")
    run(args.exe, args.disc, common + ["--render-compare", no_dir, "--draw-only", NO_EFFECT_PATHS],
        no_dir + ".log")
    spawned = sorted({int(k) for k in re.findall(r"\[fx\] trace: vblank \d+ slot \d+ kind (\d+)", log)})
    notes = [l.split("] ", 1)[1] for l in log.splitlines() if l.startswith("[fx] ") and "trace" not in l]
    result = dict(case)
    result.update({"spawned": spawned, "notes": notes})
    if not os.path.exists(os.path.join(fx_dir, "index.txt")) or not os.path.exists(os.path.join(no_dir, "index.txt")):
        result.update({"error": "no pictures"})
        return result
    frames = analyse(fx_dir, no_dir)
    o = sum(f["oracle"] for f in frames)
    n = sum(f["native"] for f in frames)
    miss = sum(f["missing"] for f in frames)
    extra = sum(f["extra"] for f in frames)
    result.update({"oracle_px": o, "native_px": n, "missing_px": miss, "extra_px": extra,
                   "missing_share": miss / o if o else 0.0, "extra_share": extra / n if n else 0.0,
                   "frames": len(frames),
                   "worst_missing_frame": max(frames, key=lambda f: f["missing"]) if frames else None})
    ev = os.path.join(args.out, "evidence", name + ".png")
    result["evidence"] = ev if evidence(name, fx_dir, no_dir, frames, ev) is not None else None
    if not args.keep:
        shutil.rmtree(fx_dir, ignore_errors=True)
        shutil.rmtree(no_dir, ignore_errors=True)
    return result


def sheet(results, path):
    rows = [r for r in results if r.get("evidence")]
    if not rows:
        return
    w, h = 960, 254
    img = Image.new("RGB", (w, (h // 2 + 14) * len(rows)), (20, 20, 20))
    dr = ImageDraw.Draw(img)
    for i, r in enumerate(rows):
        y = i * (h // 2 + 14)
        dr.text((4, y), "%-28s missing %.3f extra %.3f (oracle %d px)" % (r["name"], r["missing_share"],
                r["extra_share"], r["oracle_px"]), fill=(230, 230, 230))
        ev = Image.open(r["evidence"])
        # the first picked frame's row, at half size
        img.paste(ev.crop((0, 28, w, 28 + 240)).resize((w // 2, 120)), (0, y + 12))
        ev.close()
    img.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True, help="the comparison build's shadowtower (ST_STATE_COMPARE)")
    ap.add_argument("--disc", default=os.environ.get("ST_DISC"), help="the disc's .cue (or ST_DISC)")
    ap.add_argument("--out", required=True)
    ap.add_argument("--kinds", help="only these effect kinds (comma separated; 0..17 are the magics)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument("--dist", type=int, default=5000, help="the caster's distance in front of the viewer")
    ap.add_argument("--keep", action="store_true", help="keep every picture (runs/)")
    args = ap.parse_args()
    if not args.disc:
        sys.exit("--disc or ST_DISC: the disc's .cue")
    args.exe = os.path.abspath(args.exe)
    os.makedirs(os.path.join(args.out, "evidence"), exist_ok=True)
    os.makedirs(os.path.join(args.out, "runs"), exist_ok=True)
    only = {int(k) for k in args.kinds.split(",")} if args.kinds else None

    found = catalog(args.exe, args.disc, args.jobs)
    cases = []
    for kind in MAGICS:
        if only is None or kind in only:
            cases.append({"name": "magic_%02d" % kind, "kind": kind, "area": 18, "creature": "(the player)",
                          "steps": "300:heal,300:still,%d:magic:%d,%d:trace:%d" % (START, kind, START, LENGTH // 3)})
    for kind in sorted(found):
        if only is not None and kind not in only:
            continue
        area, ckind, name = found[kind]
        cases.append({"name": "kind_%03d_%s" % (kind, re.sub(r"\W+", "_", name).strip("_").lower()), "kind": kind,
                      "area": area, "creature": "%s (kind %d)" % (name, ckind),
                      "steps": "300:heal,300:still,%d:cast:%d:%d,%d:trace:%d" % (START, kind, args.dist, START,
                                                                                LENGTH // 3)})
    print("%d cases" % len(cases), flush=True)
    results = []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as ex:
        for r in ex.map(lambda c: run_case(args, c), cases):
            results.append(r)
            print("%-34s %s" % (r["name"], "error: " + r["error"] if "error" in r else
                                "missing %.3f extra %.3f oracle %d px spawned %s" % (
                                    r["missing_share"], r["extra_share"], r["oracle_px"], r["spawned"])), flush=True)
    results.sort(key=lambda r: (-(r.get("missing_share") or 0.0), r["name"]))
    with open(os.path.join(args.out, "report.json"), "w") as f:
        json.dump(results, f, indent=1)
    with open(os.path.join(args.out, "report.txt"), "w") as f:
        f.write("# effect, area, caster, oracle effect px, native px, missing share, extra share, worst missing "
                "frame (vblank: px), effects spawned\n")
        for r in results:
            if "error" in r:
                f.write("%-34s area %2d %-28s ERROR %s\n" % (r["name"], r["area"], r["creature"], r["error"]))
                continue
            wf = r["worst_missing_frame"] or {"vblank": 0, "missing": 0}
            f.write("%-34s area %2d %-28s oracle %7d native %7d missing %.3f extra %.3f worst %d:%d spawned %s\n"
                    % (r["name"], r["area"], r["creature"], r["oracle_px"], r["native_px"], r["missing_share"],
                       r["extra_share"], wf["vblank"], wf["missing"], ",".join(map(str, r["spawned"])) or "none"))
    sheet(results, os.path.join(args.out, "sheet.png"))
    print("report: %s" % os.path.join(args.out, "report.txt"))


if __name__ == "__main__":
    main()
