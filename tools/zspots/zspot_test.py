#!/usr/bin/env python3
"""z-spots: views where a model part lies in the plane of a world face and the two could fight.

docs/M2_MODELS.md section 4 (decal-zfight, door-zfight). Each spot is a quick save (kept outside git: the
save data is a player's; give its folder with --saves or ST_ZSPOTS) and an --input script that turns the
view. The spot is played headless and silent with the native renderer (modern, 4x MSAA) and every picture
is dumped. Three tests:

- colour (decal-zfight): a colour only the decal has; a picture fails when the decal's pixels drop to under
  a quarter of what the pictures three before and three after show (the decal vanished for a picture or
  two while the view moved a little: a depth fight), not when it leaves the screen; a spot can also ask
  for the decal in a share of its pictures (decal-embed: a decal the wall hid in every picture);
- cover (door-zfight): the spot is played twice, the models alone (--draw-only model) and the world with
  them; the share of the models' pixels the world leaves as they are is measured in every picture, and a
  picture fails when it drops more than 2% under both its neighbours' (world faces in the model's plane won
  for a picture: the door's frame lost to its doorway's), judged where the models cover at least 1% of the
  picture and the neighbours show about as much of them (within 1.5 times: not where a model enters or
  leaves the view).
- shown (ground-embed): the same two runs; the share of the models' pixels the world leaves as they are must be
  at least the spot's `shown` in every picture where the models cover 100 pixels or more (a ground item or
  bone pile sunk into the floor that retail's OT draws over it: the floor hid it in every picture; floor-plates:
  plates whose inner discs dip under the floor, in one part with a vase standing beside them; cune-under-ground: a
  Cune under the floor face right over it, which retail's OT hides too).

    python tools/zspots/zspot_test.py --exe out/windows-clang-compare/shadowtower.exe \
        --disc "Shadow Tower (USA).cue" --saves E:/code/st-builds/bugs [--keep DIR] [spot...]

The PS1 look and the oracle are not tested: they keep retail's OT order, where the door's frame and its
doorway's faces take turns as the view moves.

The program must be a comparison build (--input). Needs Pillow and numpy. Exit 0: every spot passed.
"""
import argparse
import glob
import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

# name: quick save (relative to the saves folder), input script (relative to this folder), main-loop frames,
# the test (the decal's colour, or "cover"), the first picture to judge (after the area banner)
SPOTS = {
    "decal_area4": {
        "save": "zfight-decal-1205/quick1.stquick",
        "input": "decal_area4_look.txt",
        "frames": 360,
        "colour": "red",  # the painted writing: red over grey-brown stone
        "from": 41,
    },
    # decal-embed: area 27's red writing (the same object model 477), 120 units inside the wall face it shows on and
    # lifted by its OT depth bias (-5); the owner's view pitching down. Missing in every picture before the fix: the
    # decal must be seen in most pictures, not only never lost
    "walltext_area27": {
        "save": "walltext-invisible-1205/quick1.stquick",
        "input": "decal_area4_look.txt",
        "frames": 360,
        "colour": "bright_red",
        "from": 41,
        "seen": 0.5,
    },
    # a closed wooden door at a corridor's end: door model 131 (a creature) against its doorway's world faces; the
    # owner's view turning a little, then the player turning on the spot
    "door_corridor_look": {
        "save": "zfight-door-1205/spot1/quick1.stquick",
        "input": "door_look.txt",
        "frames": 460,
        "colour": "cover",
        "from": 100,
    },
    "door_corridor_turn": {
        "save": "zfight-door-1205/spot1/quick1.stquick",
        "input": "door_turn.txt",
        "sync": 300000,
        "frames": 480,
        "colour": "cover",
        "from": 100,
    },
    # the stairwell's door to the Solitary Region, close up: the same model against the closed door's block
    "door_stairwell_look": {
        "save": "zfight-door-1205/door2/quick1.stquick",
        "input": "door_look.txt",
        "frames": 460,
        "colour": "cover",
        "from": 100,
    },
    # ground-embed: area 12's Cune (item model 663), dropped by a creature and resting 56 to 74 units under its floor
    # face; retail's OT draws it over the floor (the floor's key, its farthest corner, is above the Cune's mean). The
    # owner's quick save with the view pitching down; hidden in every picture before the fix
    "cune_area12": {
        "save": "cune-underfloor-1206/quick1.stquick",
        "input": "decal_area4_look.txt",
        "frames": 360,
        "colour": "shown",
        "shown": 0.6,
        "from": 41,
    },
    # cune-under-ground: area 32's Cune (item model 663), 230 to 300 units under the sloping floor face right over it;
    # retail's OT draws that floor last too (its key 54, the Cune's 60), so the PS1 and the oracle hide it. The owner's
    # quick save with the view pitching down; hidden in every picture before the fix
    "cune_area32": {
        "save": "cune-under-ground-1207/quick1.stquick",
        "input": "decal_area4_look.txt",
        "frames": 360,
        "colour": "shown",
        "shown": 0.6,
        "tol": 12,  # (the full picture's look pass lifts the Cune by about 2 levels a channel here)
        "from": 41,
    },
    # area 12's bone pile (object models 440 and 441), sunk up to 150 units into the floor; the owner's quick save
    "skeleton_area12": {
        "save": "cune-underfloor-1206/skeleton/quick1.stquick",
        "input": "decal_area4_look.txt",
        "frames": 360,
        "colour": "shown",
        "shown": 0.6,
        "from": 41,
    },
    # floor-plates: area 5's table setting, one area object part (model 310) holding two plates lying on the floor and
    # a vase standing beside them; the plates' inner discs dip up to 36 units under the floor faces and retail's OT
    # draws them over the floor. Judged as one with the vase, the plates' discs stayed cut off; the owner's quick save
    "plates_area5": {
        "save": "plates-zfight-1206/quick0.stquick",
        "input": "decal_area4_look.txt",
        "frames": 360,
        "colour": "shown",
        "shown": 0.95,
        "from": 41,
    },
    "door_stairwell_turn": {
        "save": "zfight-door-1205/door2/quick1.stquick",
        "input": "door_turn.txt",
        "sync": 300000,
        "frames": 480,
        "colour": "cover",
        "from": 100,
    },
}


def decal_pixels(path, colour):
    a = np.asarray(Image.open(path).convert("RGB")).astype(int)
    a = a[int(a.shape[0] * 0.18):]  # (below the HP and MP bars, which have a pink line)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    if colour == "red":
        return int(((r > g + 20) & (r > b + 20)).sum())
    if colour == "bright_red":  # (area 27's walls are a reddish brown: the writing is far redder)
        return int(((r > 60) & (r * 10 > g * 17) & (r * 10 > b * 17)).sum())
    raise ValueError(colour)


def play(spot, save, args, out, pictures, extra):
    data = os.path.join(out, "data")
    os.makedirs(data, exist_ok=True)
    env = dict(os.environ, ST_DATA_DIR=data)
    cmd = [os.path.abspath(args.exe), "--disc", args.disc, "--headless", "--no-audio", "--start", "st", "--quick-load", save,
           "--renderer", "native", "--window", "1280x720", "--msaa", "4", "--frames", str(spot["frames"]),
           "--max-vblanks", str(spot["frames"] * 4 + 2000), "--input", os.path.join(HERE, spot["input"]),
           "--input-sync", str(spot.get("sync", 0)), "--dump-frames", os.path.join(out, pictures)] + extra
    with open(os.path.join(out, f"log_{pictures}.txt"), "w") as log:
        rc = subprocess.call(cmd, stdout=log, stderr=subprocess.STDOUT, env=env)
    found = sorted(glob.glob(os.path.join(out, pictures, "*.png")))
    return rc, found


def model_cover(model_path, full_path):
    """the models' pixels (model alone) and the share of them the full picture shows as they are"""
    a = np.asarray(Image.open(model_path).convert("RGB")).astype(int)
    b = np.asarray(Image.open(full_path).convert("RGB")).astype(int)
    m = a.sum(axis=2) > 0
    n = int(m.sum())
    if n < m.size // 100:
        return n, None
    return n, float(((np.abs(a - b).sum(axis=2) <= 6) & m).sum() / n)


def run_cover(name, spot, save, args, out):
    rc1, models = play(spot, save, args, out, "models", ["--draw-only", "model"])
    rc2, full = play(spot, save, args, out, "pictures", ["--draw-only", "world,model"])
    if rc1 != 0 or rc2 != 0 or not models or len(models) != len(full):
        print(f"{name}: FAIL (exit {rc1}/{rc2}, {len(models)}/{len(full)} pictures; {out}/log_*.txt)")
        return False
    covers = [(os.path.basename(p),) + model_cover(p, q) for p, q in zip(models, full)]
    bad, judged = [], 0
    for i in range(max(spot["from"], 1), len(covers) - 1):
        name_i, n, c = covers[i]
        near = (covers[i - 1], covers[i + 1])
        if c is None or any(x[2] is None or not (n / 1.5 <= x[1] <= n * 1.5) for x in near):
            continue
        judged += 1
        if c < min(x[2] for x in near) - 0.02:
            bad.append(f"{name_i} ({c:.3f})")
    if bad:
        print(f"{name}: FAIL: world faces covered the model in {len(bad)} of {judged} pictures: {' '.join(bad[:12])}")
        return False
    if judged == 0:
        print(f"{name}: FAIL (no picture to judge)")
        return False
    print(f"{name}: ok ({judged} pictures judged, the model never lost to the world)")
    return True


def run_shown(name, spot, save, args, out):
    rc1, models = play(spot, save, args, out, "models", ["--draw-only", "model"])
    rc2, full = play(spot, save, args, out, "pictures", ["--draw-only", "world,model"])
    if rc1 != 0 or rc2 != 0 or not models or len(models) != len(full):
        print(f"{name}: FAIL (exit {rc1}/{rc2}, {len(models)}/{len(full)} pictures; {out}/log_*.txt)")
        return False
    bad, judged, low = [], 0, 1.0
    for p, q in list(zip(models, full))[spot["from"]:]:
        a = np.asarray(Image.open(p).convert("RGB")).astype(int)
        b = np.asarray(Image.open(q).convert("RGB")).astype(int)
        m = a.sum(axis=2) > 0
        n = int(m.sum())
        if n < 100:
            continue
        judged += 1
        c = float(((np.abs(a - b).sum(axis=2) <= spot.get("tol", 6)) & m).sum() / n)
        low = min(low, c)
        if c < spot["shown"]:
            bad.append(f"{os.path.basename(q)} ({c:.3f})")
    if judged == 0:
        print(f"{name}: FAIL (no picture to judge)")
        return False
    if bad:
        print(f"{name}: FAIL: the floor hid the models in {len(bad)} of {judged} pictures: {' '.join(bad[:12])}")
        return False
    print(f"{name}: ok ({judged} pictures judged, at least {low:.3f} of the models' pixels shown)")
    return True


def run_spot(name, spot, args, out):
    save = os.path.join(args.saves, spot["save"])
    if not os.path.exists(save):
        print(f"{name}: SKIP (no {save})")
        return None
    os.makedirs(out, exist_ok=True)
    if spot["colour"] == "cover":
        return run_cover(name, spot, save, args, out)
    if spot["colour"] == "shown":
        return run_shown(name, spot, save, args, out)
    rc, pictures = play(spot, save, args, out, "pictures", [])
    if rc != 0 or not pictures:
        print(f"{name}: FAIL (exit {rc}, {len(pictures)} pictures; {out}/log_pictures.txt)")
        return False
    first = spot["from"]
    counts = [decal_pixels(p, spot["colour"]) for p in pictures]
    bad = []
    for i in range(first + 3, len(counts) - 3):
        if counts[i] * 4 < max(counts[i - 3], 1) and counts[i] * 4 < max(counts[i + 3], 1):
            bad.append(os.path.basename(pictures[i]))
    seen = sum(1 for c in counts[first:] if c > 0)
    if bad:
        print(f"{name}: FAIL: the decal vanished in {len(bad)} of {len(counts) - first} pictures: {' '.join(bad[:12])}")
        return False
    shown = sum(1 for c in counts[first:] if c >= 50)  # (a few stray pixels are not the decal)
    if shown < spot.get("seen", 0.0) * (len(counts) - first):
        print(f"{name}: FAIL: the decal shown (50 pixels or more) in only {shown} of {len(counts) - first} pictures")
        return False
    print(f"{name}: ok ({len(counts) - first} pictures, the decal in {seen}, never lost)")
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--disc", default=os.environ.get("ST_DISC"))
    ap.add_argument("--saves", default=os.environ.get("ST_ZSPOTS"))
    ap.add_argument("--keep", help="keep the pictures and logs here (default: a temporary folder)")
    ap.add_argument("spots", nargs="*")
    args = ap.parse_args()
    if not args.disc or not args.saves:
        ap.error("--disc (or ST_DISC) and --saves (or ST_ZSPOTS) are needed")
    names = args.spots or sorted(SPOTS)
    root = args.keep or tempfile.mkdtemp(prefix="zspots_")
    results = [run_spot(n, SPOTS[n], args, os.path.join(root, n)) for n in names]
    if not args.keep:
        print(f"(pictures in {root})")
    return 1 if any(r is False for r in results) else 0


if __name__ == "__main__":
    sys.exit(main())
