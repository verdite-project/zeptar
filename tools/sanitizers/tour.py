#!/usr/bin/env python3
"""The sanitizer tour (docs/SANITIZERS.md, "The tour"): a scripted, headless and silent run through the
game's subsystems and every map, repeatable as a test. Built for the *-asan presets, where every leg must
end without an ASan or UBSan report; it runs the same on any build with the comparison's input replay
(ST_STATE_COMPARE: the *-compare and *-asan presets), where only the legs' own checks count.

    tour.py --exe out/linux-clang-asan/shadowtower --disc "Shadow Tower (USA).cue" [--runs RUNS] [--card CARD]
            [--out DIR] [-j N] [--only REGEX] [--list]

Legs:
  front end   a fresh boot through the boot movies and the AGETEC logo, the title, a new game and the opening
              text into ST, then walking, turning and attacking; the title left idle until its attract
              movie and back; the ending (END.EXE) to the title
  maps        every arrival point of every area (the teleport's, docs/SAVE_STATES.md): walk, turn, attack
              with both hands, idle with the creatures active, then the game's own warp out to another
              area; in some, a save state saved and loaded (F5, F7) on the way
  death       a creature's area left idle until the player dies, the game over screen
  states      the save state keys in play, after an area change, and a quick save and load
  schedules   with --runs (the recorded PCSX-Redux runs of tools/state-compare, port-only): the 14
              schedules and s_end, each compared with the retail game frame by frame as run_case.sh does:
              menus, items, equipment, the card screen (LOAD DATA, --card), combat and pickup, death and
              game over with a second new game, the shop's tablet warp, the area change, the soak, END

Exit 0 when every leg passed (and, in a sanitizer build, reported nothing).
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

# The teleport's arrival points per area (game/st_teleport.c; `-v --start st --teleport 0` logs them)
PLACES = {0: 1, 1: 1, 2: 1, 3: 6, 4: 6, 5: 1, 6: 2, 8: 2, 9: 1, 10: 1, 11: 1, 12: 1, 13: 5, 14: 1, 15: 3, 17: 2,
          18: 2, 20: 2, 21: 1, 23: 1, 24: 2, 25: 2, 26: 1, 27: 1, 28: 1, 30: 1, 32: 1, 33: 1, 37: 1, 38: 2,
          40: 6, 41: 1, 44: 1, 45: 1, 46: 1, 47: 1}
AREAS = sorted(PLACES)
# legs that also save and load a state on the way (F5, then F7 a little later)
STATE_LEGS = {(0, 1), (4, 2), (13, 1), (25, 1), (40, 1), (5, 1)}

FINDING = re.compile(r'^==\d+==ERROR: AddressSanitizer|runtime error:|^==ERROR: AddressSanitizer \(port\)|'
                     r'^==\d+==ERROR: LeakSanitizer')


def press_lines(base, presses):
    return ''.join(f'{base + f} press {b} {n}\n' for f, b, n in presses)


# In play, after an arrival: forward, turn, attack with each hand, look, back off, idle (vblanks from the
# first main-loop frame; a press lasts n vblanks)
PLAY = [(420, 'UP', 60), (500, 'R2', 20), (540, 'TRIANGLE', 4), (600, 'L2', 20), (640, 'SQUARE', 4),
        (700, 'RIGHT', 30), (760, 'UP', 40), (820, 'TRIANGLE', 4), (880, 'L1', 20), (920, 'R1', 20),
        (960, 'LEFT', 30), (1000, 'DOWN', 40), (1080, 'SQUARE', 4)]


class Leg:
    def __init__(self, name, args, expect, ok_codes=(0,), schedule=None, kind='run', what='', after_first=()):
        self.name, self.args, self.expect, self.ok_codes = name, args, expect, ok_codes
        self.after_first = after_first  # each anywhere after the first expectation's match
        self.schedule, self.kind, self.what = schedule, kind, what


def legs(opts):
    out = []
    st_in = 300000  # the schedule frame of ST.EXE's first main-loop frame (--input-sync)
    # ---- front end ----
    # power-on, no skipping: STR (AGETEC logo, the boot movie) -> TITLE (START, START: a new game) -> OPTXT -> ST
    sched = press_lines(100000, [(330, 'START', 10), (430, 'START', 10)]) + press_lines(st_in, PLAY)
    out.append(Leg('fe_new_game', ['--frames', '450', '--max-vblanks', '40000', '--input-fe', '0,100000,200000',
                                   '--input-sync', str(st_in)],
                   [r'running STR\.EXE', r'running TITLE\.EXE', r'running OPTXT\.EXE', r'running ST\.EXE',
                    r'reached 450 main-loop frames'], schedule=sched,
                   what='fresh boot: movies, AGETEC logo, title, new game, opening text, ST, walk and attack'))
    out.append(Leg('fe_title_attract', ['--start', 'title', '--max-vblanks', '9000'],
                   [r'running TITLE\.EXE', r'running STR\.EXE', r'next program 1'], ok_codes=(2,),
                   what='the title left idle: its timeout to the attract movie (STR.EXE) and back'))
    out.append(Leg('fe_end', ['--start', 'end', '--until-program', 'title', '--max-vblanks', '12000'],
                   [r'running END\.EXE', r'TITLE\.EXE starts: the run ends here'],
                   what='the ending: END.EXE, its two movies and the staff roll, to the title'))
    # ---- every map ----
    for i, area in enumerate(AREAS):
        nxt = AREAS[(i + 1) % len(AREAS)]
        for place in range(1, PLACES[area] + 1):
            args = ['--start', 'st', '--teleport', f'{area}:{place}', '--teleport', f'1250:{nxt}:1',
                    '--frames', '600', '--max-vblanks', '6000', '--input-sync', str(st_in)]
            # out of the area: the warp, or the leg left it otherwise first (a door's warp loaded another
            # area, or the player died there: the game over screen; a shop keeps the player in its menu)
            expect = [rf'Teleported: area {area} ']
            out_of = [rf'Teleported: area {nxt} |\[quick\] waiting: (the player is dead|in a shop)|\[overlay\] \S+ \(area (?!{area}\))']
            what = f'area {area} point {place}: walk, turn, attack, idle; warp out to area {nxt}'
            if (area, place) in STATE_LEGS:
                args += ['--press', '1150:F5,1200:F7']
                expect += [r'State saved: slot', r'State loaded: slot']
                what += '; F5 and F7'
            out.append(Leg(f'map_{area:02d}_{place}', args, expect, ok_codes=(0, 2),
                           schedule=press_lines(st_in, PLAY), what=what, after_first=out_of))
    # ---- death: a creature reaches a new character standing in area 20 (docs/SAVE_STATES.md) ----
    out.append(Leg('death_area20', ['--start', 'st', '--teleport', '20', '--max-vblanks', '9000',
                                    '--input-sync', str(st_in)],
                   [r'Teleported: area 20 '], ok_codes=(2,),
                   schedule=press_lines(st_in, [(6000, 'CROSS', 4), (6300, 'CROSS', 4), (6600, 'START', 4)]),
                   what='killed standing in area 20; the game over screen'))
    # ---- states and quick saves ----
    out.append(Leg('states_keys', ['--start', 'st', '--teleport', '3:2', '--max-vblanks', '2400', '--frames', '700',
                                   '--press', '200:F5,900:F5,1300:F7,1500:F2,1700:F4'],
                   [r'State saved: slot', r'State loaded: slot', r'Quick saved: slot', r'Quick loaded|quick.*load'],
                   ok_codes=(0, 2), what='F5 during an area change and after it, F7, F2, F4'))
    # ---- the recorded schedules ----
    if opts.runs:
        for name, frames in SCHEDULES:
            out.append(Leg(f'sched_{name}', [], [], kind='schedule', schedule=(name, frames),
                           what=f'tools/state-compare {name}, compared with the retail run'))
    return out


# the schedules (tools/state-compare/README.md)
# (run_case.sh stops at the frames the retail run captured: a large number takes them all)
SCHEDULES = [(n, 1 if n == 's_end' else 100000) for n in
             ('s_idle', 's_move_x', 's_main', 's_walk', 's_area', 's_death', 's_combat', 's_items', 's_soak',
              's_card', 's_area5', 's_equip_info', 's_menus', 's_tablet', 's_end')]


def run_leg(leg, opts):
    d = os.path.join(opts.out, leg.name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    log = os.path.join(d, 'log.txt')
    env = dict(os.environ)
    env['ST_DATA_DIR'] = os.path.join(d, 'data')
    # a sanitizer build: every finding of the run, not the first only (the program's defaults halt)
    env['ASAN_OPTIONS'] = 'halt_on_error=0:' + env.get('ASAN_OPTIONS', '')
    # (and UBSan's suppressions and options here too: on Windows its runtime, a DLL, does not see the
    # program's __ubsan_default_options)
    supp = os.path.join(ROOT, 'tools', 'sanitizers', 'ubsan.supp').replace('\\', '/')
    env['UBSAN_OPTIONS'] = (f'halt_on_error=0:print_stacktrace=1:report_error_type=1:suppressions="{supp}":'
                            + env.get('UBSAN_OPTIONS', ''))
    t0 = time.time()
    if leg.kind == 'schedule':
        name, frames = leg.schedule
        rc, problems = run_schedule(name, frames, d, log, env, opts)
    else:
        # (the oracle by name, as before the native renderer became the default; a leg's own --renderer wins)
        cmd = [os.path.abspath(opts.exe), '--disc', opts.disc, '--headless', '--no-audio',
               '--renderer', 'oracle'] + leg.args
        if leg.schedule is not None:
            path = os.path.join(d, 'input.txt')
            with open(path, 'w') as f:
                f.write(leg.schedule)
            cmd += ['--input', path]
        with open(log, 'w') as f:
            f.write('# ' + ' '.join(cmd) + '\n')
            f.flush()
            try:
                rc = subprocess.call(cmd, stdout=f, stderr=subprocess.STDOUT, env=env, timeout=opts.timeout)
            except subprocess.TimeoutExpired:
                rc = 'timeout'
        problems = []
        text = open(log, errors='replace').read()
        if rc not in leg.ok_codes:
            problems.append(f'exit {rc} (want {"/".join(map(str, leg.ok_codes))})')
        pos = first = 0
        for e in leg.expect:
            m = re.compile(e).search(text, pos)
            if not m:
                problems.append(f'no "{e}"' + (' after the previous' if pos else ''))
            else:
                pos = m.end()
                first = first or pos
        for e in leg.after_first:
            if first and not re.compile(e).search(text, first):
                problems.append(f'no "{e}" after the arrival')
    findings = scan(log)
    return leg, rc, problems, findings, time.time() - t0


def run_schedule(name, frames, d, log, env, opts):
    """run_case.sh --port-only against the recorded run, as the comparison does; then compare.py's verdict"""
    sc = os.path.join(ROOT, 'tools', 'state-compare')
    runs = os.path.join(sc, 'runs')
    src = os.path.join(opts.runs, 'r_' + name)
    if not os.path.isdir(src):
        return 'missing', [f'no recorded run {src}']
    os.makedirs(runs, exist_ok=True)
    dst = os.path.join(runs, 'r_' + name)
    if os.path.abspath(src) != os.path.abspath(dst) and not os.path.isdir(dst):
        shutil.copytree(src, dst)
    env = dict(env)
    env['ST_PORT'] = os.path.abspath(opts.exe)
    env['ST_DISC'] = opts.disc
    env['ST_WSL_DISTRO'] = ''
    if name == 's_card' and opts.card:
        env['ST_CARD'] = opts.card
    args = ['bash', os.path.join(sc, 'run_case.sh'), name, str(frames), '--port-only']
    if name == 's_end':
        env['ST_FRONTEND_ONLY'] = '1'
        env['ST_PORT_ARGS'] = '--start end --until-program title --max-vblanks 12000'
    with open(log, 'w') as f:
        try:
            rc = subprocess.call(args, stdout=f, stderr=subprocess.STDOUT, env=env, timeout=opts.timeout, cwd=sc)
        except subprocess.TimeoutExpired:
            rc = 'timeout'
    problems = []
    text = open(log, errors='replace').read()
    # the port's own output (sanitizer reports) is in its stdout.log
    plog = os.path.join(runs, 'p_' + name, 'stdout.log')
    if os.path.exists(plog):
        shutil.copy(plog, os.path.join(d, 'port.txt'))
    # compare.py: "MATCH: N frames identical" or "FIRST DIVERGENCE ..."; frontend_compare.py: per run
    # "fe_<run>_<program>: MATCH ..." or "first difference" (movie pixels are rounding: reported only)
    if name != 's_end' and not re.search(r'^MATCH: \d+ frames identical', text, re.M):
        bad = [l for l in text.splitlines() if 'DIVERGENCE' in l or 'exit' in l.lower()] or text.splitlines()[-2:]
        problems.append(f'run_case.sh exit {rc}: ' + ' | '.join(b.strip() for b in bad[:2]))
    for l in text.splitlines():
        # (the end of STR.EXE's movie: its frame pacing differs, README.md, Status; the baseline)
        if re.match(r'fe_\d+_str: first difference at frame 383 \(retail 385, port 394 frames', l):
            continue
        if re.match(r'fe_\d+_\w+: first difference', l):
            problems.append('front end: ' + l.strip()[:120])
    if name == 's_end' and not re.search(r'fe_0_end: MATCH', text):
        problems.append('END.EXE does not match the retail run')
    return rc, problems


def load_known():
    """known.txt: (regex, status) of the findings understood and fixed elsewhere, or open"""
    out = []
    with open(os.path.join(ROOT, 'tools', 'sanitizers', 'known.txt'), encoding='utf-8') as f:
        for line in f:
            line = line.rstrip('\r\n')
            if line and not line.startswith('#'):
                pattern, status = line.split('\t', 1)
                out.append((re.compile(pattern), status))
    return out


def known_status(known, finding):
    kind, where = finding
    for pattern, status in known:
        if pattern.search(f'{where} {kind}'):
            return status
    return None


def scan(log):
    """the sanitizer findings of a leg: (kind, where) per report, where = its first frame in the program"""
    files = [log]
    port = os.path.join(os.path.dirname(log), 'port.txt')
    if os.path.exists(port):
        files.append(port)
    out = []
    for path in files:
        lines = open(path, errors='replace').read().splitlines()
        for i, line in enumerate(lines):
            if not FINDING.search(line):
                continue
            if 'runtime error:' in line:
                where = line.split(': runtime error:')[0]
                kind = 'ubsan: ' + re.sub(r'0x[0-9a-f]+|-?\d+', 'N', line.split('runtime error: ')[1])[:90]
            else:
                kind = re.sub(r'.*ERROR: ', '', line)
                kind = re.sub(r' on address.*| \(0x.*', '', kind)
                where = '?'
                for l in lines[i + 1:i + 30]:
                    m = re.match(r'\s+#\d+ 0x[0-9a-f]+ in (\S+) (\S+)', l)
                    if m and not re.search(r'asan_|ubsan_|sanitizer|interceptor|compiler-rt', l):
                        where = f'{m.group(2)} ({m.group(1)})'
                        break
            out.append((kind, re.sub(r'.*/(decomp|port|game|tools)/', r'\1/', where)))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--exe', required=True, help='the program, built with ST_STATE_COMPARE (*-compare, *-asan)')
    ap.add_argument('--disc', default=os.environ.get('ST_DISC'), help='the disc image (.cue); default ST_DISC')
    ap.add_argument('--runs', help='the recorded PCSX-Redux runs (tools/state-compare/runs: r_s_*): adds the schedules')
    ap.add_argument('--card', help='the blank memory card image s_card starts from (ST_CARD)')
    ap.add_argument('--out', default='tour-out', help='where each leg writes its log (default tour-out)')
    ap.add_argument('-j', type=int, default=os.cpu_count() or 4, help='legs at once')
    ap.add_argument('--only', help='only the legs whose name matches this regex')
    ap.add_argument('--timeout', type=int, default=1800, help='seconds per leg')
    ap.add_argument('--list', action='store_true', help='list the legs and exit')
    opts = ap.parse_args()
    if not opts.disc and not opts.list:
        ap.error('--disc or ST_DISC is needed')
    todo = [l for l in legs(opts) if not opts.only or re.search(opts.only, l.name)]
    if opts.list:
        for l in todo:
            print(f'{l.name:20} {l.what}')
        return 0
    os.makedirs(opts.out, exist_ok=True)
    opts.out = os.path.abspath(opts.out)
    # the schedules share tools/state-compare/runs/p_<name>: one at a time each, but beside the other legs
    known = load_known()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, opts.j)) as pool:
        futures = [pool.submit(run_leg, l, opts) for l in todo]
        for fu in concurrent.futures.as_completed(futures):
            leg, rc, problems, findings, secs = fu.result()
            new = [f for f in findings if known_status(known, f) is None]
            status = 'PASS' if not problems and not new else 'FAIL'
            print(f'{status} {leg.name:20} {secs:6.1f}s exit {rc}'
                  + (f'; {len(new)} sanitizer reports' if new else '')
                  + (f'; {len(findings) - len(new)} known' if len(findings) > len(new) else '')
                  + (f'; {"; ".join(problems)}' if problems else ''), flush=True)
            results.append((leg, rc, problems, findings))
    # every distinct finding, with the legs that hit it
    seen = {}
    for leg, rc, problems, findings in results:
        for f in findings:
            seen.setdefault(f, set()).add(leg.name)
    with open(os.path.join(opts.out, 'findings.txt'), 'w') as f:
        for (kind, where), names in sorted(seen.items(), key=lambda kv: (kv[0][1], kv[0][0])):
            status = known_status(known, (kind, where)) or 'NEW'
            f.write(f'{where}\t{kind}\t{status}\t{len(names)} legs: {" ".join(sorted(names))}\n')
    failed = [r for r in results if r[2] or any(known_status(known, f) is None for f in r[3])]
    new = [k for k in seen if known_status(known, k) is None]
    print(f'\n{len(results) - len(failed)} of {len(results)} legs passed; {len(new)} new and {len(seen) - len(new)}'
          f' known distinct sanitizer findings ({os.path.join(opts.out, "findings.txt")})')
    for (kind, where), names in sorted(seen.items(), key=lambda kv: kv[0][1]):
        status = known_status(known, (kind, where))
        print(f'  {status.split(":")[0] if status else "NEW"} {where}: {kind} [{len(names)} legs]')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
