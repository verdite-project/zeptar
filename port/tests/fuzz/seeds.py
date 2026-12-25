#!/usr/bin/env python3
"""Writes the starting files of the parser fuzz targets into corpus/ (docs/FUZZING.md). All of them are made up here:
nothing of the game's disc, a save or a mod is in them. The corpus is in the repo; run this again after a change of a
format. Files named regress_* are kept as they are: each broke a reader once."""
import io
import json
import os
import struct
import zipfile

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'corpus')


def put(target, name, data):
    folder = os.path.join(HERE, target)
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, name), 'wb') as f:
        f.write(data)


def record(name, lba, size, folder=False):
    """An ISO 9660 directory record"""
    length = 33 + len(name) + (len(name) + 1) % 2
    r = bytearray(length)
    r[0] = length
    r[2:6], r[10:14] = struct.pack('<I', lba), struct.pack('<I', size)
    r[25], r[32] = 2 if folder else 0, len(name)
    r[33:33 + len(name)] = name
    return bytes(r)


def sector(data):
    return data + bytes(2048 - len(data))


def iso():
    root = record(b'\0', 17, 2048, True)
    descriptor = bytearray(sector(b'\1CD001\1'))
    descriptor[156:156 + len(root)] = root
    return b''.join([
        bytes(descriptor),
        sector(root + record(b'SYSTEM.CNF;1', 20, 40) + record(b'ST', 18, 2048, True)),
        sector(record(b'\0', 18, 2048, True) + record(b'COM', 19, 2048, True)),
        sector(record(b'\0', 19, 2048, True) + record(b'FDAT.T;1', 20, 2048) + record(b'STAT.T;1', 20, 2048)),
        sector(b'BOOT = cdrom:\\GAME.EXE;1\r\n'),
    ])


def disc():
    put('disc_image', 'cue', b'\0FILE "no such.bin" BINARY\r\n  TRACK 01 MODE2/2352\r\n    INDEX 01 00:00:00\r\n')
    put('disc_image', 'iso', b'\1' + iso())
    put('names', 'unchanged', bytes(4))
    put('names', 'message', struct.pack('<I', 0x800)[:3] + b'\4\0\x0c\0\0')


def mods_part(text):
    """port/platform/mods_part.c: the text, then its size, a hash and a magic. Only the shape: the reader checks it"""
    h = 0x811C9DC5
    for c in text:
        h = (h ^ c) * 0x01000193 & 0xFFFFFFFF
    return text + struct.pack('<II', len(text), h) + b'STMODS1\0'


def saves():
    image = bytes(range(256)) * 32
    for version, size in ((1, 88), (2, 104)):
        head = b'STQUICK\0' + struct.pack('<IIII', version, size, len(image), 7) + struct.pack('<qQ', 1000, 1)
        put('save_files', f'save_v{version}', b'\0\0\0\0' + head + bytes(size - len(head)) + image)
    put('save_files', 'thumb', b'\0\0\0\0STTHUMB\0' + struct.pack('<HHI', 4, 2, 0) + bytes(32))
    put('save_files', 'mods', b'\0\0\0\0' + mods_part(b'{"a_mod":{"a":1}}'))
    raw = b'a section'.ljust(16, b'\0') + struct.pack('<Q', 40) + bytes(40)
    put('save_files', 'state_stored', b'\1' + struct.pack('<H', len(raw)) + b'\0' + struct.pack('<II', len(raw), len(raw)) + raw)
    lz = b'\x1f' + b'a' + b'\1\0' + b'\x20' + b'\x50' + b'bcdef'
    put('save_files', 'state_packed', b'\1' + struct.pack('<H', 57) + b'\0' + struct.pack('<II', 57, len(lz)) + lz)
    put('save_files', 'lz4', b'\2' + struct.pack('<H', 57) + b'\0' + lz)


def cards():
    """A memory card's directory: free blocks, and files (state, size, the next block, name)"""
    def card(files):
        frames = [b'MC'.ljust(127, b'\0')]
        for i in range(15):
            state, size, after, name = files[i] if i < len(files) else (0xA0, 0, 0xFFFF, b'')
            frames.append(struct.pack('<IIH', state, size, after) + name.ljust(117, b'\0'))
        out = b''
        for frame in frames:
            check = 0
            for byte in frame:
                check ^= byte
            out += frame + bytes([check])
        return out
    name = b'BASLUS-00863FS_ST0'
    put('memory_card', 'blank', card([]))
    put('memory_card', 'unformatted', bytes(64))
    put('memory_card', 'a_save', card([(0x51, 8192, 0xFFFF, name)]))
    put('memory_card', 'two_blocks', card([(0x51, 16384, 1, name), (0x53, 0, 0xFFFF, b''), (0xA1, 8192, 0xFFFF, b'GONE')]))
    put('memory_card', 'a_ring', card([(0x51, 0xFFFFFFFF, 1, name), (0x52, 0, 0, b'')]))
    put('memory_card', 'full', card([(0x51, 8192, 0xFFFF, name + bytes([65 + i])) for i in range(15)]))


def fog(version, area_bytes, tail=b''):
    """One area with two cells seen, run-length packed (automap_fog.c pack)"""
    packed, left = b'\1\x11\x01', area_bytes - 2
    while left:
        run = min(left, 130)
        if run < 3:
            packed += bytes([run - 1]) + bytes(run)
        else:
            packed += bytes([run + 125, 0])
        left -= run
    return b'STAMAP\0\0' + struct.pack('<IIII', version, 1, 48 if version == 4 else 3, len(packed)) + packed + tail


def automap():
    trail = struct.pack('<II', 5000, 2) + struct.pack('<HBBI', 4, 17, 3, 100) + struct.pack('<HBBI', 511, 255, 3, 4900)
    put('automap_fog', 'v1', fog(1, 512 * 64))
    put('automap_fog', 'v2', fog(2, 512 * 64, trail))
    put('automap_fog', 'v3', fog(3, 512 * 256, trail))
    put('automap_fog', 'v4', fog(4, 512 * 256, trail + struct.pack('<III', 1, 48, 8) + b'mod/area'))


MANIFEST = {
    'name': 'A Mod', 'version': '1.0', 'game': 'zeptar', 'author': 'nobody', 'description': 'For the fuzzer.',
    'needs': ['other'], 'after': ['third'], 'script': 'scripts/a.gd', 'plugins': {'linux-x64': 'bin/a.so'},
    'settings': [{'key': 'speed', 'label': 'Speed', 'type': 'number', 'min': 0, 'max': 10, 'step': 1, 'default': 5},
                 {'key': 'look', 'label': 'Look', 'type': 'choice', 'choices': ['a', 'b'], 'default': 0},
                 {'key': 'on', 'label': 'On', 'type': 'toggle', 'default': 1}],
    'keys': [{'key': 'jump', 'label': 'Jump', 'default': 'J'}],
}


def mods():
    text = json.dumps(MANIFEST).encode()
    for name, way in (('stored', zipfile.ZIP_STORED), ('deflated', zipfile.ZIP_DEFLATED)):
        out = io.BytesIO()
        with zipfile.ZipFile(out, 'w', way) as z:
            for path, data in (('a_mod/mod.json', text), ('a_mod/files/COM/FDAT.T/0005.bin', b'member' * 9)):
                z.writestr(zipfile.ZipInfo(path, (2000, 1, 1, 0, 0, 0)), data, way)
        put('mod_files', 'package_' + name, b'\0' + out.getvalue())
    put('mod_files', 'manifest', b'\1' + text)
    original = bytes((i * 7 + i // 256) & 255 for i in range(5000))

    def fnv(data):
        h = 0xCBF29CE484222325
        for c in data:
            h = (h ^ c) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
        return h
    result = original[:100] + b'new' + original[4000:]
    steps = struct.pack('<III', 0, 100, 3) + b'new' + struct.pack('<III', 4000, 1000, 0)
    put('mod_files', 'delta', b'\2STDELTA1' + struct.pack('<QIQI', fnv(original), 5000, fnv(result), len(result)) + steps)
    table = struct.pack('<H', 5) + struct.pack('<5H', 1, 3, 4, 4, 9)
    put('mod_files', 'archive', b'\3' + sector(table) + bytes([1, 0, 60, 1, 4, 0, 9, 0, 2, 0, 0, 0]))
    put('mod_files', 'choices', b'\4' + json.dumps({'a_mod': {'on': True, 'settings': {'speed': 3}}}).encode())


def entry():
    put('mod_entry', 'entry', b'zeptar://install/a-mod\n' + json.dumps({
        'id': 'a-mod', 'game': 'zeptar', 'name': 'A Mod', 'author': 'nobody', 'version': '1.0', 'summary': 'For the fuzzer.',
        'requires': ['other'], 'has_code': False,
        'download': {'folder': 'a_mod', 'url': 'https://example.invalid/a_mod.stmod', 'sha256': '0' * 64, 'size_bytes': 1000},
    }).encode())


if __name__ == '__main__':
    disc()
    saves()
    cards()
    automap()
    mods()
    entry()
