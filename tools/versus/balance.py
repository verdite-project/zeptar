#!/usr/bin/env python3
"""Makes game/units/vs/vs_balance_table.h (docs/VERSUS.md "Balanced creatures").

    python3 tools/versus/balance.py --exe out/zeptar --disc GAME.cue [--rounds 30] [--jobs N] [--check]

The computer plays every creature against every other, both ways round, with --versus-league. A creature that wins less
often than it should gets more hit points and damage, one that wins more often less, and the next round is played with
those. "Should" is half of its fights, and 3/10 of how far off half it was with the game's own numbers. --check plays the
table of the build and only reports. Needs Python 3 alone; a round is some 25,000 fights.
"""
import argparse
import math
import os
import re
import subprocess
import tempfile

TOP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
TABLE = os.path.join(TOP, "game/units/vs/vs_balance_table.h")
KEYS = os.path.join(TOP, "tools/kbm/versus_fight.txt")
DATA = os.path.join(TOP, "decomp/src/versus/fighter/fighter_data.c")
# menu_creature_select_run's: no fighters of these
NONE = {3, 5, 6, 7, 9, 10, 11, 19, 25, 26, 33, 38, 42, 54, 55, 67, 70, 73, 83, 84, 85, 86, 89, 90, 91, 92, 106, 108,
        109, 116, 118, 131, 132, 133, 135, 140, 142, 150}
CREATURES = [i for i in range(151) if i not in NONE]
CAP = 40  # VS_BALANCE_CAP
KEEP = 0.3  # of a creature's distance from winning half of its fights
SECONDS = 14  # the median fight


def game_hit_points():
    text = open(DATA).read()
    text = re.sub(r"/\*.*?\*/", "", text[text.index("fighter_data[151] ="):], flags=re.S)
    text = text[text.index("=") + 1:].strip().rstrip(";").replace("{", "[").replace("}", "]")
    return [record[11] for record in eval(text)]  # (VsFighterData.max_hp)


def play(args, fights, flat, level):
    rows = []
    with tempfile.TemporaryDirectory() as d:
        runs = []
        for j in range(args.jobs):
            with open(f"{d}/{j}.in", "w") as f:
                f.writelines(" ".join(map(str, x)) + "\n" for x in fights[j::args.jobs])
            os.mkdir(f"{d}/{j}")
            runs.append(subprocess.Popen(
                [args.exe, "--disc", args.disc, "--headless", "--no-audio", "--renderer", "oracle", "--render-settings",
                 "none", "--start", "vs", "--kbm-events", KEYS, "--versus-demo", str(level), "--versus-opponent",
                 str(level), "--versus-2d", str(flat), "--versus-league", f"{d}/{j}.in", f"{d}/{j}.out"],
                env=dict(os.environ, ST_DATA_DIR=f"{d}/{j}"), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        for j, run in enumerate(runs):
            if run.wait() != 0:
                raise SystemExit(f"the league ended with {run.returncode}")
            for line in open(f"{d}/{j}.out"):
                w = line.split()
                rows.append([int(w[0]), int(w[1]), int(w[3]), w[4], int(w[5]), int(w[8]), int(w[9])])
    return rows


def league(args, numbers, cap, seed):
    fights = []
    for a in CREATURES:
        for b in CREATURES:
            if a != b:
                seed += 1
                fights.append((a, b, seed, *numbers[a], *numbers[b], cap))
    return play(args, fights, 0, 2) + play(args, fights, 1, 3)


def rates(rows):
    won, count = dict.fromkeys(CREATURES, 0.0), dict.fromkeys(CREATURES, 0)
    for a, b, winner, *_ in rows:
        won[a] += (1 + winner) / 2
        won[b] += (1 - winner) / 2
        count[a] += 1
        count[b] += 1
    return {i: won[i] / count[i] for i in CREATURES}


def seconds(rows):
    return sorted(r[4] for r in rows)[len(rows) // 2] / 60


def report(name, rows):
    rate = rates(rows)
    alone = sum(max(r[5], r[6]) >= 1000 for r in rows) / len(rows)
    print(f"{name}: win rates {min(rate.values()):.2f}..{max(rate.values()):.2f}, median fight {seconds(rows):.1f} s, "
          f"fights with an attack that takes everything {alone:.1%}, the most one takes {max(max(r[5], r[6]) for r in rows) / 10:.0f}%",
          flush=True)
    return rate


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True)
    p.add_argument("--disc", required=True)
    p.add_argument("--rounds", type=int, default=30)
    p.add_argument("--jobs", type=int, default=os.cpu_count())
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    game = report("the game's", league(args, dict.fromkeys(CREATURES, (0, 100)), 0, 0))
    if args.check:
        report("the table's", league(args, dict.fromkeys(CREATURES, (0, 0)), 0, 1000000))
        return
    full = game_hit_points()
    # the order of the creatures' health, evened out
    base = {i: min(max(1200 * math.sqrt(full[i] / 1100), 700), 2200) for i in CREATURES}
    hp, damage = dict(base), dict.fromkeys(CREATURES, 100.0)

    def numbers():
        return {i: (round(hp[i] / 10) * 10, round(damage[i])) for i in CREATURES}

    for n in range(args.rounds):
        rows = league(args, numbers(), CAP, (n + 1) * 100000)
        rate = report(f"round {n + 1}", rows)
        step = 2.0 if n < args.rounds / 2 else 1.0 if n < args.rounds * 3 / 4 else 0.5
        length = math.sqrt(seconds(rows) / SECONDS) if n < args.rounds * 3 / 4 else 1
        for i in CREATURES:
            off = step * (0.5 + KEEP * (game[i] - 0.5) - rate[i])
            damage[i] = min(max(damage[i] * math.exp(0.6 * off) * length, 12), 600)
            hp[i] = min(max(hp[i] * math.exp(0.4 * off), base[i] * 0.6), min(base[i] * 3.2, 4000))
    write(numbers())


def write(numbers):
    with open(TABLE, "w") as f:
        f.write("/* Made by tools/versus/balance.py (docs/VERSUS.md \"Balanced creatures\"): full hit points, percent of the "
                "game's\n * damage. The creatures left out are no fighters. */\n")
        f.writelines(f"[{i}] = {{ {numbers[i][0]}, {numbers[i][1]} }},\n" for i in CREATURES)


if __name__ == "__main__":
    main()
