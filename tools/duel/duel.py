#!/usr/bin/env python3
"""How a fight against each kind of enemy goes for a player who only moves (docs/GAMEPLAY.md, "Enemy Tracking").

  tools/duel/duel.py --exe out/linux-clang/zeptar --disc GAME.cue --list out/duel_list.json --find
  tools/duel/duel.py --exe ... --disc ... --list out/duel_list.json circle_pad circle_mouse:auto circle_mouse:auto,lead

--find looks through every area for its creatures and keeps one of each kind (one that attacks) in the list. After that, each
argument is a style of --duel-test, with ":auto" for Enemy Tracking and ",lead" for Shot Leading; every one of the list's kinds fights
it, and a line sums them up. The same seeds each time, so two runs differ only by what is compared.
"""
import argparse
import json
import os
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor

AREAS = 41
TYPES = 16
FIELDS = ('ticks', 'attacks', 'hits', 'strikes', 'open', 'behind', 'apart', 'blocked')
TICKS_A_MINUTE = 15 * 60  # (Game Speed 100%)


def fight(args, area, kind_type, style, ticks, seed, options=()):
    """One duel: its counts, or None (no such creature here, or the run failed)."""
    command = [args.exe, '--disc', args.disc, '--headless', '--no-audio', '--render-settings', 'none', '--skip-frontend',
               '--renderer', 'oracle', '--invincible', '--max-vblanks', str(1500 + 5 * ticks), '--teleport', str(area),
               '--duel-test', f'{area}:{kind_type}:{style}:{ticks}:{args.distance}', '--rand-seed', str(seed), *options]
    try:
        out = subprocess.run(command, capture_output=True, text=True, errors='replace', timeout=60)
    except subprocess.TimeoutExpired:
        return None
    line = re.search(r'\[duel\] (area .*)', out.stdout + out.stderr)
    if line is None:
        return None
    words = line.group(1).split()
    return {words[i]: int(words[i + 1]) for i in range(0, len(words) - 1, 2)}


def find(args, pool):
    places = [(a, t) for a in range(AREAS) for t in range(TYPES)]
    found = pool.map(lambda p: fight(args, *p, 'dodge_pad', 150, 1), places)
    kinds = {}
    for got in found:
        if got and got['attacks'] and got['kind'] >= 0:
            kinds.setdefault(got['kind'], (got['area'], got['type']))
    with open(args.list, 'w', encoding='utf-8') as f:
        json.dump(kinds, f)
    print(f'{len(kinds)} kinds that attack')


def sum_up(args, pool, what, kinds):
    style, _, extra = what.partition(':')
    options = (['--enemy-tracking', 'auto'] if 'auto' in extra else []) + (['--shot-leading', '1'] if 'lead' in extra else [])
    jobs = [(a, t, style, args.ticks, seed, options) for a, t in kinds.values() for seed in range(1, args.seeds + 1)]
    got = [g for g in pool.map(lambda j: fight(args, *j), jobs) if g and g['ticks'] > 0]
    total = {k: sum(g[k] for g in got) for k in FIELDS}
    ticks, strikes = total['ticks'], max(total['strikes'], 1)
    print(f'{what:22} fights {len(got):4}  a minute: attacks {total["attacks"] * TICKS_A_MINUTE / ticks:5.1f} '
          f'hits {total["hits"] * TICKS_A_MINUTE / ticks:5.1f}  can strike {100 * total["strikes"] / ticks:3.0f}% '
          f'of it from its side {100 * total["open"] / strikes:3.0f}%  behind it {100 * total["behind"] / ticks:3.0f}%  '
          f'walls {100 * total["blocked"] / ticks:3.0f}%', flush=True)
    return got


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--exe', required=True)
    parser.add_argument('--disc', required=True)
    parser.add_argument('--list', required=True)
    parser.add_argument('--find', action='store_true')
    parser.add_argument('--ticks', type=int, default=450)
    parser.add_argument('--distance', type=int, default=0, help='from the creature; 0: a weapon\'s reach')
    parser.add_argument('--seeds', type=int, default=1)
    parser.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) * 5 // 8))
    parser.add_argument('--save', help='every fight, as JSON')
    parser.add_argument('styles', nargs='*')
    args = parser.parse_args()
    with ThreadPoolExecutor(args.jobs) as pool:
        if args.find:
            find(args, pool)
        with open(args.list, encoding='utf-8') as f:
            kinds = json.load(f)
        fights = {what: sum_up(args, pool, what, kinds) for what in args.styles}
    if args.save:
        with open(args.save, 'w', encoding='utf-8') as f:
            json.dump(fights, f)


if __name__ == '__main__':
    main()
