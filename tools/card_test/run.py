#!/usr/bin/env python3
"""The game's own card screens with cards it did not write (docs/SANITIZERS.md, F4), headless and silent.

    run.py --exe out/windows-clang/zeptar --disc "Shadow Tower (USA).cue" --out out/card_test [--only NAME]

The cards are made up here: a directory, and files that are a header with a title and zeros. A run must go to its end
with the list shown. The good card is one the game writes first: it must list, save over and load as ever.
"""
import argparse
import concurrent.futures
import os
import shutil
import struct
import subprocess
import sys
import zlib

CARD, BLOCK, FRAME = 0x20000, 0x2000, 128
NAME = 'BASLUS-00863FS_ST'

# presses (vblank, key): the pause menu's LOAD DATA, slot 1, a file and YES (tools/kbm/automap_card_load.txt);
# area 1's save point, slot 1, a row and YES (automap_card_save.txt)
LOAD = [(400, 'Tab'), (494, 'Up'), (510, 'Up'), (544, 'E'), (668, 'E')]
SAVE = [(480, 'E'), (550, 'E')]
# versus mode's LOAD for player 1 (cmake/versus_saves.cmake), slot 1
VERSUS = [(300, 'S'), (340, 'E'), (480, 'E')]
DOWN = [(700 + 30 * i, 'S') for i in range(9)]


def frame(data):
    data = data.ljust(FRAME - 1, b'\0')
    check = 0
    for byte in data:
        check ^= byte
    return data + bytes([check])


def card(files):
    """An image of one-block files: (name, area)"""
    head = frame(b'MC')
    out = head
    for i in range(15):
        name = files[i][0].encode('latin-1') if i < len(files) else b''
        state, size = (0x51, BLOCK) if i < len(files) else (0xA0, 0)
        out += frame(struct.pack('<IIH', state, size, 0xFFFF) + name)
    out += frame(struct.pack('<I', 0xFFFFFFFF) + bytes(4) + b'\xff\xff') * 20
    out = out.ljust(BLOCK - FRAME, b'\0') + head
    for _, area in files:
        # the title: 57 bytes of text, the area, the SP, the items found, the data's sum
        out += (b'SC\x12\x01' + b'\x82\x60' * 28 + b'\0' + struct.pack('<BHHB', area, 65535, 65535, 0)).ljust(BLOCK, b'\0')
    return out.ljust(CARD, b'\0')


def numbered(count, area=1):
    return [(f'{NAME}{i + 1:02}', area) for i in range(count)]


# name: the card, what is pressed, the run's options
CASES = {
    'odd_number': (card([(NAME + '~~', 1)]), LOAD, []),
    'low_number': (card([(NAME + '\x01\x01', 1)]), LOAD, []),
    'no_number': (card([(NAME, 1)]), LOAD, []),
    'long_name': (card([(NAME + '01A', 1)]), LOAD, []),
    'number_8': (card([(NAME + '08', 1)]), LOAD, []),
    'full': (card(numbered(15)), LOAD + DOWN, []),
    'odd_area': (card([(NAME + '01', 48), (NAME + '02', 200), (NAME + '03', 255)]), LOAD, []),
    'save_room': (card(numbered(8)), SAVE + DOWN, ['--teleport', '1:1']),
    'save_odd_number': (card([(NAME + '\x01\x01', 255)]), SAVE + [(650, 'E'), (800, 'E')], ['--teleport', '1:1']),
    'versus_full': (card([(n, 255) for n, _ in numbered(15)]), VERSUS + DOWN, ['--start', 'vs']),
    'versus_odd': (card([(NAME + '~~', 200)]), VERSUS, ['--start', 'vs']),
}


def play(opts, name, run, image, presses, args, vblanks=1100):
    """One run; its log. `image`: the card's bytes, None to go on with the case's card"""
    folder = os.path.join(opts.out, name)
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, 'card.mcd')
    if image is not None:
        with open(path, 'wb') as f:
            f.write(image)
    events = os.path.join(folder, run + '.txt')
    with open(events, 'w', encoding='ascii', newline='\n') as f:
        for at, key in presses:
            f.write(f'{at} key down {key}\n{at + 4} key up {key}\n')
    if '--start' not in args:
        args = ['--skip-frontend'] + args
    env = dict(os.environ, ST_DATA_DIR=os.path.join(folder, run + '_data'))
    p = subprocess.run([opts.exe, '--disc', opts.disc, '--headless', '--no-audio', '--renderer', 'oracle',
                        '--render-settings', 'none', '--card', path, '--kbm-events', events, '-v',
                        '--dump-frames', os.path.join(folder, run + '_shots'), '--dump-every', '50',
                        '--max-vblanks', str(vblanks)] + args,
                       env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=600)
    log = p.stdout.decode('utf-8', 'replace')
    with open(os.path.join(folder, run + '.log'), 'w', encoding='utf-8') as f:
        f.write(log)
    return p.returncode, log


def outlined_row(folder):
    """The row (0..2) with the orange cursor in the run's last picture, None without the list"""
    last = sorted(os.listdir(folder))[-1]
    with open(os.path.join(folder, last), 'rb') as f:
        data = f.read()
    width, height, _, colours = struct.unpack('>IIBB', data[16:26])
    at, packed = 8, b''
    while at < len(data):
        size, kind = struct.unpack('>I4s', data[at:at + 8])
        if kind == b'IDAT':
            packed += data[at + 8:at + 8 + size]
        at += size + 12
    lines, each = zlib.decompress(packed), {2: 3, 6: 4}[colours]
    stride = width * each + 1
    if (width, height) != (320, 240) or any(lines[y * stride] for y in range(height)):
        raise ValueError(f'{last}: not a 320x240 picture without filters')
    for row in range(3):
        red, _, blue = lines[(74 + 48 * row) * stride + 1 + 100 * each:][:3]
        if red > 100 and red > blue + 40:
            return row
    return None


def files_on(path):
    """The names in a card's directory"""
    with open(path, 'rb') as f:
        image = f.read(BLOCK)
    frames = [image[i * FRAME:(i + 1) * FRAME] for i in range(1, 16)]
    return [f[10:31].split(b'\0')[0].decode('latin-1') for f in frames if f[0] == 0x51]


def odd_card(opts, name):
    """What is wrong with the case's run, None when the list is there and the game goes on"""
    image, presses, args = CASES[name]
    code, log = play(opts, name, 'run', image, presses, args)
    if code != 2 or 'crash' in log:
        return f'exit {code}, not the end of the run'
    row = outlined_row(os.path.join(opts.out, name, 'run_shots'))
    # (a name of 20 characters cannot be opened, as on the PS1: a message in place of the list)
    want = None if name == 'long_name' else 2 if DOWN[0] in presses else 0
    return None if row == want else f'the cursor is on row {row} of the list, not {want}'


def good_card(opts, name='good'):
    """Two saves on a new card, the first saved over, and loaded"""
    path = os.path.join(opts.out, name, 'card.mcd')
    yes = [(650, 'E'), (800, 'E')]
    first, second = NAME + '01', NAME + '02'
    steps = [('new', SAVE + yes, 1100, [first]), ('second', SAVE + [(620, 'S'), (680, 'E'), (800, 'E')], 1100, [first, second]),
             ('over', SAVE + yes, 1100, [first, second])]
    kept = b''
    for step, presses, vblanks, want in steps:
        code, log = play(opts, name, step, None, presses, ['--teleport', '1:1'], vblanks)
        if code != 2 or files_on(path) != want:
            return f'{step}: exit {code}, {files_on(path)} on the card, not {want}'
        with open(path, 'rb') as f:
            image = f.read()
        if step == 'over' and image[3 * BLOCK:] != kept[3 * BLOCK:]:
            return 'over: the second save changed'
        if ('created' in log) != (step != 'over'):
            return f'{step}: a file made or not made against the row chosen'
        kept = image
    code, log = play(opts, name, 'load', None, LOAD + [(872, 'E'), (1000, 'E')], [], 1800)
    if code != 2 or 'FDAT_012.BIN (area 1)' not in log:
        return f'load: exit {code}, area 1 not loaded'
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--exe', required=True)
    ap.add_argument('--disc', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--only', action='append', help='one case (more than once for more)')
    ap.add_argument('-j', type=int, default=3)
    opts = ap.parse_args()
    opts.exe, opts.out = os.path.abspath(opts.exe), os.path.abspath(opts.out)
    names = opts.only or ['good'] + list(CASES)
    for name in names:
        shutil.rmtree(os.path.join(opts.out, name), ignore_errors=True)
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(opts.j) as pool:
        for name, wrong in zip(names, pool.map(lambda n: (good_card if n == 'good' else odd_card)(opts, n), names)):
            print(f'{name}: {wrong or "ok"}', flush=True)
            failed += wrong is not None
    print(f'card_test: {len(names) - failed} of {len(names)} passed ({opts.out})')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
