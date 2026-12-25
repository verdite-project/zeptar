"""New Game+ (docs/SAVE_STATES.md, "New Game+"; game/st_new_game_plus.c), headless with the retail disc.

  python3 new_game_plus_test.py ZEPTAR DISC DIR

A save made in play is marked cleared and given a bag, then a New Game+ is started from it as a player does (CONTINUE, the
slot, N, START). Its first quick save must be an ordinary new game's but for what is brought. Then: a piece the
player has lies nowhere, one lost can be found; the save loads again and keeps its mark; the second one is New Game+2 (controller); a save not cleared offers none.
"""
import os
import shutil
import struct
import subprocess
import sys

EXE, DISC, DIR = sys.argv[1], sys.argv[2], os.path.abspath(sys.argv[3])
FLAGS2, HP, SEEN, COLLECTED, KILLED, COUNTS, LINEUP, DURABILITY = 0x1450, 0x17F8, 0x14B4, 0x14CC, 0x18BC, 0x1A0C, 0x1B9C, 0x1BA8
SETTINGS, IMAGE = 0x18B4, 7560
CLEARED, PLUS = 1 << 7, 26
WORN, STORED, FOUND = 77, 0x80, 0x1802  # (a helmet that also lies on area 1's floor)
TRADED = 201  # (collected once, no more held)


def die(text):
    sys.exit("new_game_plus: " + text)


def key(at, name, kind="key"):
    return f"{at} {kind} down {name}\n{at + 4} {kind} up {name}\n"


def run(name, events, *arguments, saves=None, code=2):
    folder = os.path.join(DIR, name)
    os.makedirs(folder)
    if saves:
        shutil.copytree(saves, os.path.join(folder, "saves"))
    with open(os.path.join(folder, "events.txt"), "w") as f:
        f.write(events)
    done = subprocess.run([EXE, "--disc", DISC, "--headless", "--no-audio", "--renderer", "oracle", "--render-settings", "none",
                           "--saves", "--kbm-events", os.path.join(folder, "events.txt"), *arguments], stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, env=dict(os.environ, ST_DATA_DIR=folder))
    log = done.stdout.decode("utf-8", "replace")
    with open(os.path.join(folder, "log.txt"), "w") as f:
        f.write(log)
    if done.returncode != code:
        die(f"{name}: exit {done.returncode} ({folder}/log.txt)")
    return folder, log


def image_of(folder, path):
    with open(os.path.join(folder, "saves", path), "rb") as f:
        data = f.read()
    at = struct.unpack_from("<I", data, 12)[0]
    return bytearray(data[at:at + IMAGE])


def change(path, edit):
    with open(path, "r+b") as f:
        data = bytearray(f.read())
        at = struct.unpack_from("<I", data, 12)[0]
        image = data[at:at + IMAGE]
        edit(image)
        data[at:at + IMAGE] = image
        struct.pack_into("<I", data, 92, 0)  # (SaveFileHeader.image_hash: not kept)
        f.seek(0)
        f.write(data)


def word(image, at):
    return struct.unpack_from("<I", image, at)[0]


shutil.rmtree(DIR, ignore_errors=True)
os.makedirs(DIR)

# a manual save, marked as the game marks it at its end, with things brought (0 to 3 and 5) and not (the rest)
seed, _ = run("seed", key(480, "E"), "--skip-frontend", "--teleport", "1:1", "--saves-pick", "540:new", "--max-vblanks", "700")
bag = {WORN: 1 | STORED, 200: 2, 266: 48, 284: 95, 272: 1, 302: 5, 297: 1, 303: 1, 305: 1, 310: 4, 313: 2}
brought = {WORN, 200, 266, 284, 302}


def clear(image):
    struct.pack_into("<I", image, FLAGS2, word(image, FLAGS2) | CLEARED)
    for item, count in bag.items():
        image[COUNTS + item] = count
    image[DURABILITY + WORN] = 2
    for item in (WORN, 200, TRADED):
        image[COLLECTED + item // 8] |= 1 << item % 8
    image[SEEN:SEEN + 4] = b"\x0f\xf0\x55\xaa"
    image[KILLED:KILLED + 4] = b"\x01\x20\x44\x08"
    struct.pack_into("<3i", image, LINEUP, 3, 5, 7)
    image[SETTINGS + 2] ^= 1


first = os.path.join(seed, "saves", "slot01", "saves", "s0001.stsave")
uncleared = os.path.join(DIR, "uncleared")
shutil.copytree(os.path.join(seed, "saves"), uncleared)
change(first, clear)
old = image_of(seed, "slot01/saves/s0001.stsave")

CONTINUE = key(300, "E") + key(340, "Down") + key(400, "E") + key(470, "Return")
TEXT = "".join(key(at, "E") for at in range(900, 2400, 60))  # (the opening text passed by)
PLAY = ("--start", "title", "--press", "3000:F2", "--max-vblanks", "3100")

plain, _ = run("plain", key(300, "E") + key(360, "E") + key(470, "Return") + TEXT, *PLAY, saves=os.path.join(seed, "saves"))
START = CONTINUE + key(530, "N") + key(580, "Left") + key(620, "Return") + TEXT + key(3300, "E") + key(3500, "E")
WARPED = ("--start", "title", "--press", "3000:F2,3700:F2", "--auto-key-test", "3050:warp:1:287744:261044:260300:2048",
          "--max-vblanks", "3800")
plus, log = run("plus", START, *WARPED, saves=os.path.join(seed, "saves"))
for text in ("[saves] New Game+ in slot 2 from", "asking to start a New Game+", "[programs] running OPTXT.EXE"):
    if text not in log:
        die(f"'{text}' is not in {plus}/log.txt")
if image_of(plus, "slot01/saves/s0001.stsave") != old:
    die("the cleared save was changed")

new, base = image_of(plus, "slot02/quick/q0.stquick"), image_of(plain, "slot02/quick/q0.stquick")
if word(new, FLAGS2) != 1 << PLUS:
    die(f"event_flags2 is {word(new, FLAGS2):#x}")
for item in range(314):
    want = base[COUNTS + item]
    if item in brought:
        want = (1 if item < 266 else min(99, bag[item] & 0x7F)) | bag[item] & STORED
    if new[COUNTS + item] != want:
        die(f"item {item}: {new[COUNTS + item]}, not {want}")
held = [item for item in range(266) if new[COUNTS + item] & 0x7F]
collected = [item for item in range(266) if new[COLLECTED + item // 8] >> item % 8 & 1]
if held != collected or new[FOUND] != len(held) or WORN not in held or TRADED in held:
    die(f"held {held}, collected {collected}, {new[FOUND]} shown")
if new[DURABILITY + WORN] != 2:
    die("the worn piece's durability was not brought")
for at, size, what in ((SEEN, 20, "creature book"), (KILLED, 20, "versus creatures"), (LINEUP, 12, "lineup"), (SETTINGS, 6, "options")):
    if new[at:at + size] != old[at:at + size]:
        die(f"the {what} was not brought")
# all the rest is a new game's (but the save's id and the clock)
for at, size in ((0, 4), (0x17F4, 4), (FLAGS2, 4), (SEEN, 20), (KILLED, 20), (LINEUP, 12), (SETTINGS, 6), (COUNTS, 314), (COLLECTED, 36), (FOUND, 1), (DURABILITY, 314)):
    new[at:at + size] = base[at:at + size]
if new != base:
    die(f"not a new game's at {[hex(i) for i in range(IMAGE) if new[i] != base[i]][:20]}")

# the piece brought does not lie on area 1's floor; without it (the save in which it was traded) it does
found = image_of(plus, "slot02/quick/q1.stquick")
if found[COUNTS + WORN] & 0x7F != 1 or found[DURABILITY + WORN] != 2:
    die(f"the piece brought was found again: {found[COUNTS + WORN] & 0x7F} of them, durability {found[DURABILITY + WORN]}")
traded = os.path.join(DIR, "traded")
shutil.copytree(os.path.join(seed, "saves"), traded)


def trade(image):
    image[COUNTS + WORN] = 0


change(os.path.join(traded, "slot01", "saves", "s0001.stsave"), trade)
lost, _ = run("lost", START, *WARPED, saves=traded)
found = image_of(lost, "slot02/quick/q1.stquick")
if found[COUNTS + WORN] & 0x7F != 1 or found[DURABILITY + WORN] <= 2:
    die("the piece no more held was not there to find")

# loaded again it is still New Game+; cleared too it gives New Game+2, with the controller
again = os.path.join(DIR, "again")
shutil.copytree(os.path.join(seed, "saves"), again)
change(os.path.join(again, "slot01", "saves", "s0001.stsave"),
       lambda image: struct.pack_into("<I", image, FLAGS2, word(image, FLAGS2) | 1 << PLUS))
kept, _ = run("kept", CONTINUE + key(530, "Return"), "--start", "title", "--press", "1500:F2", "--max-vblanks", "1600", saves=again)
if word(image_of(kept, "slot01/quick/q0.stquick"), FLAGS2) >> PLUS != 1:
    die("the mark was lost over a load")
second, _ = run("second", CONTINUE + key(530, "Pad y", "pad") + key(580, "Pad dpleft", "pad") + key(620, "Pad a", "pad") + TEXT,
                *PLAY, saves=again)
if word(image_of(second, "slot02/quick/q0.stquick"), FLAGS2) != 2 << PLUS:
    die("the second is not New Game+2")

# a save that is not cleared: N and Y do nothing, and it loads
_, log = run("uncleared_run", CONTINUE + key(530, "N") + key(570, "Pad y", "pad") + key(620, "Return"), "--start", "title",
             "--max-vblanks", "1500", saves=uncleared)
if "asking" in log or "[saves] the title's choice is loaded" not in log:
    die("a save that is not cleared offered a New Game+")
print("new_game_plus: ok")
