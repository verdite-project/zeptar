#!/usr/bin/env python3
"""The display loop's pacing from a --frame-log (a window, or headless --realtime): docs/M2_HIGHFPS.md.

usage: frame_log.py FRAME_LOG [--skip SECONDS] [--window MS]

Prints, for the whole log and then for the focused and the unfocused pictures apart (a window's log), the
pictures a second, the pictures per WINDOW ms (default 125, as the F1 menu's fps counter sees about 30
pictures) from the least to the most, the intervals between picture starts (median, 99th percentile, max, how
many over 1.5 refreshes of the median) and each phase's time (the game's slice and the event pump per vblank;
building the picture, the GPU and swap wait, the simulated vsync per picture). A display loop that keeps up
shows the display's rate in every window and no long intervals; a pacing fault shows as windows well under it
in a cycle (12-06: 176..240 at 240 Hz, every 1.4 s). The first SECONDS (default 2) are skipped.
"""
import sys


def pct(v, p):
    if not v:
        return 0.0
    s = sorted(v)
    return s[min(len(s) - 1, int(p / 100.0 * len(s)))]


def summary(name, rows, window_ms):
    if len(rows) < 3:
        print('%s: %d pictures' % (name, len(rows)))
        return
    starts = [r['start'] for r in rows]
    iv = [b - a for a, b in zip(starts, starts[1:]) if b - a < 1000.0]  # (a gap of a second: focus/menu changes)
    med = pct(iv, 50)
    span = starts[-1] - starts[0]
    per_window, k = [], 0
    while starts[0] + (k + 1) * window_ms <= starts[-1]:
        lo, hi = starts[0] + k * window_ms, starts[0] + (k + 1) * window_ms
        n = sum(1 for t in starts if lo <= t < hi)
        if n > 0:
            per_window.append(n * 1000.0 / window_ms)
        k += 1
    print('%s: %d pictures, %.1f a second' % (name, len(rows), (len(rows) - 1) * 1000.0 / span if span > 0 else 0))
    if per_window:
        print('  per %g ms: min %.0f, 5%% %.0f, median %.0f, max %.0f' % (window_ms, min(per_window),
              pct(per_window, 5), pct(per_window, 50), max(per_window)))
    print('  intervals: median %.3f ms, p99 %.3f, max %.3f; %d of %d over %.2f ms' % (med, pct(iv, 99), max(iv),
          sum(1 for i in iv if i > med * 1.5), len(iv), med * 1.5))
    firsts = [r for r in rows if r['pic'] == 0]
    for label, key, src in (('slice', 'slice', firsts), ('events', 'events', firsts), ('present', 'present', rows),
                            ('finish', 'finish', rows), ('vsync', 'vsync', rows)):
        v = [r[key] for r in src]
        if v and max(v) > 0:
            print('  %-8s mean %.3f ms, p99 %.3f, max %.3f' % (label, sum(v) / len(v), pct(v, 99), max(v)))


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 1
    skip, window_ms = 2.0, 125.0
    if '--skip' in args:
        skip = float(args[args.index('--skip') + 1])
    if '--window' in args:
        window_ms = float(args[args.index('--window') + 1])
    rows = []
    with open(args[0]) as f:
        for line in f:
            if line.startswith('#'):
                continue
            p = line.split()
            if len(p) < 10:
                continue
            rows.append({'vblank': int(p[0]), 'pic': int(p[1]), 'start': float(p[2]), 'slice': float(p[3]),
                         'events': float(p[4]), 'present': float(p[5]), 'finish': float(p[6]),
                         'vsync': float(p[7]), 'ahead': float(p[8]), 'focus': int(p[9])})
    if not rows:
        print('no pictures')
        return 1
    t0 = rows[0]['start'] + skip * 1000.0
    rows = [r for r in rows if r['start'] >= t0]
    summary('all', rows, window_ms)
    focused = [r for r in rows if r['focus'] == 1]
    unfocused = [r for r in rows if r['focus'] == 0]
    if focused and unfocused:
        summary('focused', focused, window_ms)
        summary('unfocused', unfocused, window_ms)
    return 0


if __name__ == '__main__':
    sys.exit(main())
