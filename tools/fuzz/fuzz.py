#!/usr/bin/env python3
"""Plays the game many times at once with random input, headless and silent, and tells what broke (docs/FUZZING.md).

    fuzz.py --exe out/linux-clang-asan/zeptar --disc "Shadow Tower (USA).cue" --runs 16
    fuzz.py --exe ... --disc ... --budget 1200 -j 8      # new seeds for 20 minutes
    fuzz.py --exe ... --disc ... --seed 117 --runs 1     # one seed again
    fuzz.py --exe ... --disc ... --replay fuzz-out/000117    # what a run did, done again from its file
    fuzz.py --exe ... --disc ... --minimise fuzz-out/000117  # the fewest lines of it that still break the same way
    fuzz.py --exe ... --disc ... --twice --runs 4        # each seed twice: both runs must do the same

A seed decides how its run starts (the program, invincible or not, the renderer, the memory card, settings) and all
that is pressed. Each run has a folder with its own data folder, log.txt, input.txt (what was done, for --replay) and
run.json (the command). Best with a sanitizer build; any build works.

What a run can end as: ok, crash (a signal, or an exit the game made), report (ASan, UBSan), hang (no vblank for two
minutes), stuck (vblanks but no frame of the game), broken (a check of port/platform/fuzz.c). The same cause counts once
by its signature: the first two functions of the port or the game in the stack. Exit 1 when anything broke.
"""
import argparse
import concurrent.futures
import json
import os
import random
import re
import shutil
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SUPPRESSIONS = os.path.join(ROOT, 'tools', 'sanitizers', 'ubsan.supp').replace('\\', '/')

REPORT = re.compile(r'(?:==\d+==)?ERROR: AddressSanitizer(?: \(port\))?: (?P<asan>[\w-]+(?: on unknown address)?)'
                    r'|(?P<file>[\w./\\:-]+):(?P<line>\d+):\d+: runtime error: (?P<ubsan>.*)')
FRAME = re.compile(r'^\s*#\d+ 0x[0-9a-f]+ in (?P<function>\S+)(?: (?P<place>\S.*))?$')
NOT_THE_CAUSE = re.compile(r'^(__asan|__ubsan|__sanitizer|__interceptor|___interceptor|mem(cpy|set|move)|port_exit|'
                           r'port_backtrace|on_hang|__restore_rt|raise|abort|port_asan)')
EXIT = re.compile(r'\[port\] exit (?P<code>\d+) after \d+ vblanks: (?P<why>.*)')


def start_of(seed):
    """How the seed's run starts: the program's options, and the settings file's lines"""
    rng = random.Random(seed)
    args = ['--start', rng.choices(['st', 'title', 'vs', 'str', 'optxt', 'end'], [70, 8, 14, 3, 2, 3])[0]]
    if rng.random() < 0.65:
        args += ['--invincible']
    if rng.random() < 0.3:
        args += ['--enemies-ignore']
    if rng.random() < 0.5:
        args += ['--give', rng.choice(['all', 'equipment', 'items', 'equipment,stats'])]
    args += ['--renderer', rng.choices(['native', 'oracle'], [85, 15])[0]]
    args += rng.choice([[], ['--saves'], ['--card', 'card1.mcd'], ['--card', 'card1.mcd', '--card2', 'card2.mcd']])
    args += ['--rand-seed', str(rng.randrange(1, 1 << 31))]
    args += ['--fuzz-requests', str(rng.choice([0, 50, 100, 100, 200, 400]))]
    settings = {}
    for key, values in (('seamless_doors', '01'), ('automap', '01'), ('fast_menu_loads', '01'), ('run_button', '01'),
                        ('stats_overlay', '01'), ('auto_key', '01'), ('geometry_fixes', '01'), ('cheats_shown', '01'),
                        ('interpolate', '01'), ('skip_area_blackout', '01'), ('versus_opponent', '0123'),
                        ('controller_layout', ('modern', 'classic')), ('game_speed', ('60', '100', '150'))):
        if rng.random() < 0.5:
            settings[key] = rng.choice(values)
    return args, settings


class Run:
    def __init__(self, folder, args, settings):
        self.folder, self.args, self.settings = folder, args, settings
        self.kind, self.signature, self.detail, self.seconds = '', '', '', 0.0


def scan(text, code, killed):
    """(kind, signature, detail) of a run's log; ('ok', '', '') when nothing broke"""
    lines = text.splitlines()
    for i, line in enumerate(lines):
        m = REPORT.search(line)
        if not m:
            continue
        frames = frames_after(lines, i)
        what = m['asan'] or re.sub(r'-?\b\d+\b|0x[0-9a-f]+', 'N', m['ubsan'])
        return 'report', f'{what} in {" < ".join(frames[:2]) or m["file"]}', line.strip()
    for i, line in enumerate(lines):
        if line.startswith('[fuzz] hang'):
            return 'hang', 'hang in ' + (' < '.join(frames_after(lines, i)[:2]) or backtrace_after(lines, i)), line
        if line.startswith('[fuzz] stuck'):
            return 'stuck', 'stuck: ' + backtrace_after(lines, i), line
        if line.startswith('[port] crash'):
            return 'crash', re.sub(r'\(data address .*', '', line), line + backtrace_after(lines, i)
    for line in lines:
        if line.startswith('[fuzz] broken'):
            return 'broken', re.sub(r' at tick.*', '', line), line
    if killed:
        return 'hang', 'killed: the run took too long', (lines or [''])[-1]
    if code != 0:
        ends = [m for m in map(EXIT.search, lines) if m]
        return 'crash', f'exit {code}: {ends[-1]["why"] if ends else "nothing said"}', (lines or [''])[-1]
    return 'ok', '', ''


def frames_after(lines, i):
    out = []
    for line in lines[i + 1:i + 60]:
        m = FRAME.match(line)
        if m and not NOT_THE_CAUSE.match(m['function']):
            place = os.path.basename((m['place'] or '').split(' ')[0])
            out.append(m['function'] + (f' ({place})' if place else ''))
        elif out and not m:
            break
    return out


def backtrace_after(lines, i):
    return next((' ' + line for line in lines[i:i + 40] if 'backtrace' in line), '')


def play(run, opts, what):
    shutil.rmtree(run.folder, ignore_errors=True)
    os.makedirs(os.path.join(run.folder, 'data'))
    with open(os.path.join(run.folder, 'data', 'settings.ini'), 'w') as f:
        f.write('settings_version = 2\n' + ''.join(f'{k} = {v}\n' for k, v in run.settings.items()))
    command = [os.path.abspath(opts.exe), '--disc', os.path.abspath(opts.disc), '--headless', '--no-audio',
               '--menu-pause-headless', '--window', '1280x720', '--render-settings', 'data/settings.ini',
               *run.args, *what, '--fuzz-ticks', str(opts.ticks), *opts.option]
    with open(os.path.join(run.folder, 'run.json'), 'w') as f:
        json.dump({'args': run.args, 'settings': run.settings, 'ticks': opts.ticks, 'command': command}, f, indent=1)
    env = dict(os.environ, ST_DATA_DIR='data', ZEPTAR_REPORT_NO_OPEN='1', ZEPTAR_UPDATE_CHECK='0')
    env['ASAN_OPTIONS'] = 'halt_on_error=1:' + env.get('ASAN_OPTIONS', '')
    env['UBSAN_OPTIONS'] = (f'halt_on_error=1:print_stacktrace=1:suppressions="{SUPPRESSIONS}":'
                            + env.get('UBSAN_OPTIONS', ''))
    began, killed = time.time(), False
    with open(os.path.join(run.folder, 'log.txt'), 'w') as log:
        try:
            code = subprocess.run(command, cwd=run.folder, env=env, stdin=subprocess.DEVNULL, stdout=log,
                                  stderr=subprocess.STDOUT, timeout=opts.timeout).returncode
        except subprocess.TimeoutExpired:
            code, killed = -1, True
    run.seconds = time.time() - began
    with open(os.path.join(run.folder, 'log.txt'), errors='replace') as log:
        run.kind, run.signature, run.detail = scan(log.read(), code, killed)
    if run.kind == 'ok' and not opts.keep:
        shutil.rmtree(os.path.join(run.folder, 'data'), ignore_errors=True)
    return run


def play_seed(seed, opts, name=None):
    args, settings = start_of(seed)
    run = Run(os.path.join(opts.out, name or f'{seed:06d}'), args, settings)
    return play(run, opts, ['--fuzz', str(seed), '--fuzz-file', 'input.txt'])


def play_file(folder, opts, lines=None, name='replay'):
    """Again from a run's file, or from only these lines of it"""
    with open(os.path.join(folder, 'run.json')) as f:
        kept = json.load(f)
    if lines is None:
        with open(os.path.join(folder, 'input.txt')) as f:
            lines = f.readlines()
    opts.ticks = kept['ticks']
    path = os.path.abspath(folder.rstrip('/\\') + f'-{name}.txt')
    with open(path, 'w') as f:
        f.writelines(lines)
    run = Run(folder.rstrip('/\\') + '-' + name, kept['args'], kept['settings'])
    return play(run, opts, ['--fuzz-replay', path])


def tell(run):
    print(f'{os.path.basename(run.folder)}: {run.kind} ({run.seconds:.0f} s) {run.signature}', flush=True)


def campaign(opts):
    end = time.time() + opts.budget if opts.budget else None
    seeds = iter(range(opts.seed, sys.maxsize if end else opts.seed + opts.runs))
    lock, runs = threading.Lock(), []

    def starts():  # (the program not starting at all, a wrong path or option: no use in more seeds)
        return len(runs) < 4 or any('[fuzz] ' in open(os.path.join(r.folder, 'log.txt'), errors='replace').read() for r in runs[:4])

    def work():
        while (end is None or time.time() < end) and starts():
            with lock:
                seed = next(seeds, None)
            if seed is None:
                return
            run = play_seed(seed, opts)
            with lock:
                runs.append(run)
                tell(run)

    print(f'seeds from {opts.seed}, {opts.ticks} ticks each, {opts.jobs} at once, into {opts.out}', flush=True)
    with concurrent.futures.ThreadPoolExecutor(opts.jobs) as pool:
        for f in [pool.submit(work) for _ in range(opts.jobs)]:
            f.result()
    found, areas = {}, set()
    for run in sorted(runs, key=lambda r: r.folder):
        with open(os.path.join(run.folder, 'log.txt'), errors='replace') as log:
            areas.update(re.findall(r'^\[state\] Teleported: area (\d+)|^\[overlay\] \S+ \(area (\d+)\)', log.read(), re.M))
        if run.kind != 'ok':
            found.setdefault((run.kind, run.signature), []).append(run)
    seen = sorted({int(a or b) for a, b in areas})
    summary = [f'{len(runs)} runs, {sum(r.seconds for r in runs) / 60:.0f} minutes of play, areas {seen}', '']
    for (kind, signature), group in sorted(found.items(), key=lambda g: -len(g[1])):
        summary += [f'{kind}: {signature}', f'    {group[0].detail}',
                    f'    {len(group)} runs: ' + ' '.join(os.path.basename(r.folder) for r in group[:12]), '']
    summary.append('nothing broke' if not found else f'{len(found)} different findings')
    text = '\n'.join(summary) + '\n'
    with open(os.path.join(opts.out, 'findings.txt'), 'w') as f:
        f.write(text)
    print('\n' + text)
    return 1 if found else 0


def twice(opts):
    """Both runs of a seed must log the same (but for the folders' names)"""
    wrong = 0
    opts.keep = True

    def lines_of(folder):
        with open(os.path.join(folder, 'log.txt'), errors='replace') as log:
            return [line for line in log.read().replace(os.path.basename(folder), 'RUN').splitlines()
                    if line.startswith(('[fuzz]', '[quick]', '[overlay]', '[programs]', '[menu]', '[cheat]'))]

    for seed in range(opts.seed, opts.seed + opts.runs):
        with concurrent.futures.ThreadPoolExecutor(3) as pool:
            a, b = pool.map(lambda n: play_seed(seed, opts, f'{seed:06d}{n}'), 'ab')
        c = play_file(a.folder, opts, name='c')
        logs = [lines_of(r.folder) for r in (a, b, c)]
        logs = [[line for line in log if not line.startswith('[fuzz] seed')] for log in logs]
        same = logs[0] == logs[1] == logs[2]
        wrong += not same
        print(f'{seed:06d}: {"the same three times" if same else "DIFFERENT"} ({len(logs[0])} lines, {a.kind})', flush=True)
        if not same:
            for i, row in enumerate(zip(*logs)):
                if len(set(row)) > 1:
                    print(f'    first at line {i}:', *row, sep='\n        ')
                    break
    return 1 if wrong else 0


def minimise(folder, opts):
    """Delta debugging: halves, quarters, ... of the lines left out for as long as the finding stays the same"""
    with open(os.path.join(folder, 'input.txt')) as f:
        lines = f.readlines()
    whole = play_file(folder, opts, lines, 'min')
    tell(whole)
    if whole.kind == 'ok':
        return 1
    parts, tries = 2, 0
    lock = threading.Lock()
    while len(lines) > 1:
        size = -(-len(lines) // parts)
        without = [lines[:i] + lines[i + size:] for i in range(0, len(lines), size)]
        with concurrent.futures.ThreadPoolExecutor(opts.jobs) as pool:
            runs = list(pool.map(lambda k: (play_file(folder, opts, without[k], f'min{k}'), without[k]), range(len(without))))
        tries += len(runs)
        good = [left for run, left in runs if (run.kind, run.signature) == (whole.kind, whole.signature)]
        for run, _ in runs:
            shutil.rmtree(run.folder, ignore_errors=True)
            os.remove(run.folder + '.txt')
        if good:
            lines, parts = min(good, key=len), max(parts - 1, 2)
            print(f'{len(lines)} lines after {tries} runs', flush=True)
        elif size == 1 or tries >= opts.tries:
            break
        else:
            parts = min(parts * 2, len(lines))
    tell(play_file(folder, opts, lines, 'min'))
    print(f'{folder}-min.txt:\n' + ''.join(lines[:40]))
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--exe', required=True, help='the built game')
    p.add_argument('--disc', required=True)
    p.add_argument('--out', default='fuzz-out', help="the runs' folders and findings.txt")
    p.add_argument('--seed', type=int, default=None, help='the first seed (default: a new one)')
    p.add_argument('--runs', type=int, default=8, help='how many seeds')
    p.add_argument('--budget', type=float, default=0, help='instead of --runs: start new seeds for this many seconds')
    p.add_argument('--ticks', type=int, default=20000, help='vblanks and menu pictures a run (3600: a minute of play)')
    p.add_argument('--timeout', type=float, default=900, help='seconds before a run is killed')
    p.add_argument('-j', '--jobs', type=int, default=6)
    p.add_argument('--keep', action='store_true', help="keep the data folders of runs in which nothing broke")
    p.add_argument('--option', action='append', default=[], help='one more option for the game (repeatable: --option=--invincible)')
    p.add_argument('--tries', type=int, default=300, help='--minimise: the most runs')
    p.add_argument('--replay', metavar='FOLDER')
    p.add_argument('--minimise', metavar='FOLDER')
    p.add_argument('--twice', action='store_true')
    opts = p.parse_args()
    opts.seed = random.randrange(1, 900000) if opts.seed is None else opts.seed
    opts.out = os.path.abspath(opts.out)
    os.makedirs(opts.out, exist_ok=True)
    if opts.minimise:
        return minimise(os.path.abspath(opts.minimise), opts)
    if opts.replay:
        run = play_file(os.path.abspath(opts.replay), opts)
        tell(run)
        print(run.detail)
        return 0 if run.kind == 'ok' else 1
    return twice(opts) if opts.twice else campaign(opts)


if __name__ == '__main__':
    sys.exit(main())
