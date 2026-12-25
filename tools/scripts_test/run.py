#!/usr/bin/env python3
"""The mods' scripts in the game (docs/MODS.md "Scripts"): run.py --zeptar PROGRAM --disc CUE --work FOLDER

Runs the mods beside this file headless, at the same time where one does not need another's save, and looks for what they
log. Exits 77 (skipped) when libverdot is not beside the program.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import disc_files
import tone
from picture import mean_colour, write_red

HERE = Path(__file__).resolve().parent
WARP = "50:flag:14,60:warp:17:316720:260544:256900:1156"
# The menu, CREATURE BOOK, the second in the list and its page
BOOK_KEYS = ((400, "Tab"), (450, "S"), (490, "S"), (530, "S"), (580, "E"), (700, "D"), (740, "E"))
CAST = ["--fx-test", "300:magic:0:0,450:magic:0"]
HELD_STILL = """extends ZeptarMagicBehavior


func on_shot(shot: ZeptarShot) -> void:
	shot.position += shot.velocity.normalized() * 2.0
	shot.velocity = shot.velocity.normalized() * 0.02
	shot.size = 6.0
	shot.seconds_left = 20.0
	game.log("test: held")
"""
WEARER = """extends ZeptarModBehavior

func on_loaded() -> void:
	await game.wait(2.0)
	for item: String in ["living_gear/swift_boots", "living_gear/thirsty_lamp", "living_gear/grudge"]:
		game.give(item)
		player.equip(item)
	var mp := player.mp
	await game.wait(0.2)
	game.log("test: pace %.1f, a torch %d, burnt %d" % [player.pace, player.ailment(ZeptarPlayer.Ailment.TORCH), mp - player.mp])
	player.take_off(ZeptarPlayer.Slot.BOOTS)
	player.take_off(ZeptarPlayer.Slot.AMULET)
	player.take_off(ZeptarPlayer.Slot.RIGHT_HAND)
	await game.wait(0.2)
	game.log("test: pace %.1f, a torch %d, still in hand %s" % [player.pace, player.ailment(ZeptarPlayer.Ailment.TORCH), player.is_wearing("living_gear/grudge")])
"""
KILLER = """extends ZeptarModBehavior

func on_area_entered(area: int) -> void:
	if area == 17:
		await game.wait(1.0)
		game.spawn(5)
		await game.wait(16.0)
		game.log("test: over")

func on_creature_spawned(creature: ZeptarCreature) -> void:
	if creature.place == 5:
		game.log("test: it came")
		await game.wait(1.0)
		creature.kill()
"""
RELOADED = 'extends ZeptarModBehavior\n\nfunc on_loaded() -> void:\n\tgame.log("test: version two, save %s" % save.x)\n'
RELOADS = """extends ZeptarModBehavior

var _frames := 0


func on_loaded() -> void:
	save.x = 7


func on_frame(_seconds: float) -> void:
	_frames += 1
	if _frames == 40:
		var file := FileAccess.open("%s", FileAccess.WRITE)
		file.store_string(%s)
		file.close()
"""

EVENTS = [
    r"test: loaded, start 1, noted nothing", r"test: area 17 SCREECHING AREA", r"test: frames run",
    r"broken\.gd is turned off after 5 errors", r"test: attributes STRENGTH to SOUL",
    r"test: player hp 752/752 at \(316\.72, -262\.144, -256\.9\) heading 102", r"test: hp 45",
    r"test: took true, have 2, too many false", r"test: flag true false", r"test: raised by 3",
    r"test: creature 48 AURIEL kind 30 hp 7560/7560 4\.5 m away", r"test: spawned true, again false, none there false",
    r"test: OBLID 5 came, hp 3500", r"test: 5 does 0", r"test: 5 hurt by 5", r"test: 5 dies", r"test: killed OBLID, alive false",
    r"test: arrived <OBLID>", r"\[quick\] saved: ", r"test: potion used, by itself true", r"test: used 284, used up true",
]


class Runs:
    def __init__(self, program: Path, disc: str, work: Path):
        self.program, self.disc, self.work = program, disc, work
        self.zeptar_folder = program.parent
        self.problems: list[str] = []

    def run(self, name: str, mods: Path | str, on: list[str], *options: str, chosen: dict | None = None, ends_with: int = 2) -> str:
        data = self.work / name
        data.mkdir(parents=True, exist_ok=True)
        (data / "mods.json").write_text(json.dumps(chosen or {mod: {"on": True} for mod in on}))
        done = subprocess.run(
            [self.program, "--disc", self.disc, "--headless", "--no-audio", "--start", "st", "--mods", mods, *options],
            env=os.environ | {"ST_DATA_DIR": str(data)}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace",
            timeout=300)
        (self.work / f"{name}.log").write_text(done.stdout)
        if done.returncode != ends_with:  # (2: --max-vblanks was reached)
            self.problems.append(f"{name}: it ended with {done.returncode}")
        return done.stdout

    def look(self, name: str, log: str, wanted: list[str], unwanted: list[str] = []) -> None:
        self.problems += [f"{name}: no line has {line}" for line in wanted if not re.search(line, log)]
        self.problems += [f"{name}: a line has {line}" for line in unwanted if re.search(line, log)]

    def events_and_saves(self) -> None:
        save = self.work / "a.stquick"
        log = self.run("events", HERE, ["scripted"], "--auto-key-test", WARP + ",680:use:284", "--quick-save-at", f"650:{save}",
                       "--max-vblanks", "750")
        self.look("events", log, EVENTS, [r"this is not told", r"arrived <>"])
        load = ["--quick-image-only", "--quick-load", str(save), "--max-vblanks", "700"]
        with ThreadPoolExecutor() as both:
            with_mod = both.submit(self.run, "loaded", HERE, ["scripted"], *load)
            without = both.submit(self.run, "without", "none", [], *load, "--quick-save-at", f"400:{self.work / 'again.stquick'}")
        self.look("loaded", with_mod.result(), [r"\[quick\] loaded: ", r'start 2, noted \{ "list": \[1, 2\.5, "three"\], "yes": true \}'])
        self.look("without", without.result(), [r"\[quick\] loaded: "], [r"\[scripts\]"])
        again = self.work / "again.stquick"
        if b'"starts":1' not in save.read_bytes() or b'"starts":1' not in again.read_bytes():
            self.problems.append("a save made without the mod lost what the mod kept")

    def endless(self) -> None:
        log = self.run("endless", HERE, ["endless"], "--max-vblanks", "500")
        self.look("endless", log, [r"the endless loop begins", r"a script ran for 2 s: stopped", r"and the game went on"])

    def additions(self) -> None:
        log = self.run("additions", HERE, ["additions"], "--auto-key-test", WARP, "--max-vblanks", "700")
        self.look("additions", log, [r"test: area THE QUIET PLACE", r"test: have 1 MOON BLADE", r"test: MARSH IMP came, hp 77",
                                     r"test: the imp can do \[\d"], [r"\[mods\]   "])

    def switched_off(self) -> None:
        """Area 17's own code keeps AURIEL (creature 48) away until event flag 14 is set: without the code that is not so"""
        warp = ["--auto-key-test", "60:warp:17:316720:260544:256900:1156", "--max-vblanks", "600"]
        mods = self.work / "switched_off_mods"
        state = self.work / "switched_off.state"
        for name, off in (("as_it_is", []), ("switched_off", ["arrival", "frame", "creatures"])):
            mod = mods / name
            (mod / "maps").mkdir(parents=True)
            (mod / "mod.json").write_text('{"game": "zeptar"}')
            (mod / "auriel.gd").write_text('extends ZeptarCreatureBehavior\n\nfunc on_spawn() -> void:\n\tgame.log("test: %s came" % creature.name)\n')
            (mod / "maps/017.json").write_text(json.dumps(
                {"format": 1, "area": 17, "events_off": off, "changed": {"creatures": {"48": {"behaviour": "auriel.gd"}}}}))
        self.look("as_it_is", self.run("as_it_is", mods, ["as_it_is"], *warp), [r"1 mods' scripts run"], [r"AURIEL came"])
        self.look("switched_off", self.run("switched_off", mods, ["switched_off"], *warp, "--save-state-at", f"590:{state}"), [r"test: AURIEL came"])
        self.look("same_events", self.run("same_events", mods, ["switched_off"], "--load-state", str(state), "--max-vblanks", "620"), [r"State loaded"])
        self.look("other_events", self.run("other_events", mods, ["as_it_is"], "--load-state", str(state), "--max-vblanks", "620", ends_with=1), [r"saved with other mods on"])

    def orders(self) -> None:
        """A creature sent away from the player and then at the player with walk_to, run_to_player and attack"""
        log = self.run("orders", HERE, ["orders"], "--auto-key-test", WARP, "--max-vblanks", "1000", "--invincible")
        self.look("orders", log, [r"test: it walks true, runs true, stands true", r"test: went there", r"test: came to the player", r"test: attacks true"], [r"\[mods\]   "])

    def called(self) -> None:
        """A creature brought before the player, alive and after its death; and magic let go for no MP"""
        log = self.run("called", HERE, ["called"], "--auto-key-test", WARP, "--max-vblanks", "1100", "--invincible")
        self.look("called", log, [r"launched without false, with true, at once again false, mp 0", r"a shot of 1", r"a creature is brought to a place", r"called true, again false",
                                  r"it is [0-2]\.\d m from there", r"called back true", r"came 2 times"], [r"a cast is told"])

    def restless(self) -> None:
        """The example of creatures called in: one is killed twice, and rises once"""
        mods = self.work / "restless_mods"
        shutil.copytree(HERE.parents[1] / "modding/examples/restless", mods / "restless")
        (mods / "killer").mkdir()
        (mods / "killer/mod.json").write_text('{"game": "zeptar", "script": "killer.gd"}')
        (mods / "killer/killer.gd").write_text(KILLER)
        log = self.run("restless", mods, ["restless", "killer"], "--auto-key-test", WARP, "--max-vblanks", "1500", "--invincible")
        self.look("restless", log, [r"test: it came\n(.*\n)*.*test: it came\n(.*\n)*.*test: over"], [r"\.gd:", r"\[mods\]   ", r"(test: it came\n(.*\n)*.*){3}"])

    def moves(self) -> None:
        """The player's pace, a push and leaps, one of them as fast as may be under a roof"""
        keys = self.work / "moves_keys.txt"
        keys.write_text("150 key down W\n")
        log = self.run("moves", HERE, ["moves"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", "--max-vblanks", "1400", "--invincible", "--kbm-events", str(keys))
        self.look("moves", log, [r"test: pace 1\.00", r"test: on the ground true", r"ratio (1\.[89]|2\.[0-3])", r"pushed 1\.[6-9]", r"leapt 0\.[78]\d, in the air true, down again true, moved 0\.00",
                                 r"leapt 1\.\d\d, in the air true, down again true, moved 0\.00"], [r"\.gd:"])

    def light_feet(self) -> None:
        """The example of a leap and a dash without code: with its keys pressed the player is over the ground, and then further on"""
        mods, keys = self.work / "light_mods", self.work / "light_keys.txt"
        shutil.copytree(HERE.parents[1] / "modding/examples/light_feet", mods / "light_feet")
        keys.write_text("440 key down N\n444 key up N\n560 key down H\n564 key up H\n")
        log = self.run("light", mods, ["light_feet"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024,430:report,455:report,550:report,620:report",
                       "--max-vblanks", "640", "--invincible", "--kbm-events", str(keys))
        at = [tuple(map(int, found)) for found in re.findall(r"report: vblank \d+ area 17 viewer (\d+) (\d+) ", log)]
        if len(at) != 4 or at[1][1] > at[0][1] - 500 or at[2][1] != at[0][1] or not at[1][0] > at[2][0] > at[3][0] + 1500:
            self.problems.append(f"light_feet: the player was at {at}")

    def own_screens(self) -> None:
        """The example of a mod's own HUD: its pictures in the window, in both renderers, and a page over them once its key was pressed"""
        mods, keys = self.work / "screens_mods", self.work / "screens_keys.txt"
        shutil.copytree(HERE.parents[1] / "modding/examples/own_screens", mods / "own_screens")
        keys.write_text("430 key down N\n434 key up N\n")
        for renderer in ("native", "oracle"):
            for on in (True, False):
                name = f"screens_{renderer}" + ("" if on else "_off")
                shots = self.work / name
                shots.mkdir()
                log = self.run(name, mods, ["own_screens"] if on else [], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", "--invincible",
                               "--kbm-events", str(keys), "--renderer", renderer, "--window", "320x240", "--ui-shot", "game@400,game@490", "--ui-shot-dir", str(shots),
                               "--max-vblanks", "520", chosen=None if on else {"own_screens": {"on": False}})
                self.look(name, log, [], [r"\.gd:", r"show_picture"])
                before, after = (sum(mean_colour(shots / f"ui_game_{at:06d}.png")) for at in (400, 490))
                if (after > before + 60) != on:
                    self.problems.append(f"{name}: the window's colours were {before:.0f}, then {after:.0f}")

    def menu(self) -> None:
        """A mod's own menu: its buttons in turn, and the game still as long as it is open"""
        keys = self.work / "menu_keys.txt"
        keys.write_text("".join(f"{at} key down {key}\n{at + 4} key up {key}\n" for at, key in
                                ((430, "N"), (500, "W"), (540, "S"), (580, "A"), (620, "D"), (660, "Up"), (700, "E"), (780, "N"), (840, "Backspace"))))
        log = self.run("menu", HERE, ["menu"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", "--invincible", "--kbm-events", str(keys),
                       "--max-vblanks", "960")
        self.look("menu", log, [r"a second menu gets ''", r"pressed up down left right up accept, frames 1", r"goes on true", r"pressed back, frames 1"], [r"\.gd:"])

    def gear(self) -> None:
        """What a script puts on the player by the equip screen's rules, and what it ails them with; told again after a load"""
        save = self.work / "gear.stquick"
        log = self.run("gear", HERE, ["gear"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", "--quick-save-at", f"1000:{save}", "--max-vblanks", "1020")
        self.look("gear", log, [r"not carried false", r"on true, wearing true", r"shield 161, moved true", r"two hands, shield -1", r"a suit alone true, then none true",
                                r"magic without a ring false, with one true", r"poison 2 for 20 s, slowness 1, curse 0", r"it hurt true, 18 s left, slowness is over true",
                                r"cured true, hurts no more true", r"gear/blade is put on, worn true", r"gear/blade is taken off, worn false",
                                r"at the end \[.*gear/blade.*\], magic 4", r"left hand 161 for -1", r"left hand -1 for 161"], [r"\.gd:"])
        again = self.run("gear_loaded", HERE, ["gear"], "--quick-image-only", "--quick-load", str(save), "--max-vblanks", "500")
        self.look("gear_loaded", again, [r"test: loaded\n(.*\n)*.*gear/blade is put on, worn true", r"gear/band is put on"], [r"\.gd:", r"is taken off"])

    def living_gear(self) -> None:
        """The example of equipment that does things while it is worn"""
        mods = self.work / "living_mods"
        shutil.copytree(HERE.parents[1] / "modding/examples/living_gear", mods / "living_gear")
        (mods / "wearer").mkdir()
        (mods / "wearer/mod.json").write_text('{"game": "zeptar", "script": "wearer.gd"}')
        (mods / "wearer/wearer.gd").write_text(WEARER)
        log = self.run("living_gear", mods, ["living_gear", "wearer"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", "--invincible", "--max-vblanks", "620")
        self.look("living_gear", log, [r"pace 1\.5, a torch 1, burnt 1", r"pace 1\.0, a torch 0, still in hand true"], [r"\.gd:", r"\[mods\]   "])

    def shots(self) -> None:
        """A shot of the player's magic in a script's hands: turned, larger, two of it, ended and faded"""
        log = self.run("shots", HERE, ["shots"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", *CAST, "--max-vblanks", "620")
        self.look("shots", log, [r"shot of 0, ahead 14\.0 m/s, up to 2\.5 s, size 1\.00", r"split true, moving 4\.0", r"went 1\.20 and 1\.20, 90 degrees apart, size 1\.00 times",
                               r"ended true, the first flies true", r"faded true, told of its flight true"], [r"\.gd:", r"that shot is gone"])

    def wild_magic(self) -> None:
        """The example of magic with a flight of its own: each of the three cast, and what they cost taken"""
        mods = self.work / "wild_mods"
        shutil.copytree(HERE.parents[1] / "modding/examples/wild_magic", mods / "wild_magic")
        for number in (256, 257, 258):  # (one a run: whom it hits may have something to say, and the game stands)
            name = f"wild_magic_{number}"
            log = self.run(name, mods, ["wild_magic"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", "--invincible", "--fx-test",
                           f"300:magic:{number}:0,420:magic:{number}", "--max-vblanks", "620")
            self.look(name, log, [rf"\[fx\] magic {number}: shots 1"], [r"\.gd:", r"that shot is gone", r"\[mods\]   "])

    def own_shot(self) -> None:
        """A mod's own model for what flies, held still and large before the player: its red is seen, and not without its files"""
        def redness(name: str, has_model: bool) -> float:
            mods, frames = self.work / f"{name}_mods", self.work / f"{name}_frames"
            shutil.copytree(HERE.parents[1] / "modding/examples/wild_magic", mods / "wild_magic")
            (mods / "wild_magic/scripts/hunter.gd").write_text(HELD_STILL)
            if not has_model:
                shutil.rmtree(mods / "wild_magic/magic")
            log = self.run(name, mods, ["wild_magic"], "--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:1024", "--invincible", "--fx-test",
                           "300:magic:256:0,420:magic:256", "--window", "320x240", "--dump-frames", str(frames), "--max-vblanks", "520")
            self.look(name, log, [r"\[fx\] magic 256: shots 1", r"test: held"], [r"\.gd:", r"\[mods\]   "])
            red, green, _ = mean_colour(max(frames.iterdir()))
            return red / green
        own, disc = redness("own_shot", True), redness("own_shot_none", False)
        if not own > disc * 1.1:
            self.problems.append(f"own_shot: the picture has {own:.2f} times as much red as green, and {disc:.2f} with the disc's model")

    def magic(self) -> None:
        """EXPLOSIVE renamed, given to a ring and scripted: its cost is what the script says"""
        log = self.run("magic", HERE, ["spells"], "--auto-key-test", WARP, *CAST, "--max-vblanks", "560")
        self.look("magic", log, [r"test: SPARK costs 9", r"test: the mod saw 0 cast for 2", r"test: 2 taken", r"test: 0 hits OBLID, by magic true"], [r"\[mods\]   "])

    def sorcery(self) -> None:
        """Magic of a mod's own: cast, told to its script and hitting as itself; in the hands again in a save, when another mod
        has taken the first numbers, and after the mod was away"""
        save, state, again = (self.work / name for name in ("sorcery.stquick", "sorcery.state", "sorcery_again.stquick"))
        mods = self.work / "sorcery_mods"
        shutil.copytree(HERE / "sorcery", mods / "sorcery")
        (mods / "a_before").mkdir()
        (mods / "a_before/mod.json").write_text('{"game": "zeptar"}')
        (mods / "a_before/shared.json").write_text(json.dumps({"format": 1, "new": {"magic": {f"m{i}": {"copy_of": i % 2} for i in range(100)}}}))
        alone = {"sorcery": {"on": True}, "a_before": {"on": False}}
        steps = ["--auto-key-test", WARP, "--stats-test", "300:give:320,301:equip:0:320,302:equip:12:258,303:equip:6:256,540:equip:6:257",
                 "--fx-test", "450:magic:256,560:magic:257"]
        log = self.run("sorcery", mods, ["sorcery"], *steps, "--quick-save-at", f"650:{save}", "--save-state-at", f"650:{state}", "--max-vblanks", "700", chosen=alone)
        self.look("sorcery", log, [r"magic 256 is sorcery/frost", r"test: Frost costs 9", r"test: cast sorcery/frost, is in hand true",
                                   r"test: sorcery/frost hits AURIEL for [1-9]", r"test: cast sorcery/rime, is in hand true"], [r"\[mods\]   "])
        load = ["--quick-image-only", "--quick-load", str(save), "--max-vblanks", "700"]
        has = r"test: right sorcery/rime, left sorcery/sleet, frost is sorcery/frost"
        self.look("sorcery_loaded", self.run("sorcery_loaded", mods, ["sorcery"], *load, chosen=alone), [has])
        self.look("sorcery_moved", self.run("sorcery_moved", mods, ["a_before", "sorcery"], *load), [r"magic 356 is sorcery/frost", has])
        self.run("sorcery_without", "none", [], *load, "--quick-save-at", f"600:{again}")
        load[2] = str(again)
        self.look("sorcery_again", self.run("sorcery_again", mods, ["a_before", "sorcery"], *load), [has])
        exact = ["--load-state", str(state), "--max-vblanks", "1150"]  # (first Auriel, whom it hit, has something to say)
        self.look("sorcery_exact", self.run("sorcery_exact", mods, ["sorcery"], *exact, "--fx-test", "660:magic:257", chosen=alone),
                  [r"State loaded", r"test: cast sorcery/rime, is in hand true"])
        self.look("sorcery_exact_moved", self.run("sorcery_exact_moved", mods, ["a_before", "sorcery"], *exact, ends_with=1), [r"saved with other mods on"])

    def settings(self) -> None:
        """What the player chose and presses; a change by the script is kept, and what another mod chose stays"""
        presses = self.work / "presses.txt"
        presses.write_text("400 key down K\n420 key up K\n440 pad down Pad y\n445 pad up Pad y\n")
        log = self.run("settings", HERE, ["settings"], "--kbm-events", str(presses), "--max-vblanks", "500",
                       chosen={"settings": {"on": True, "settings": {"size": 2, "speed": 5}}, "elsewhere": {"on": False, "settings": {"x": 1}}})
        self.look("settings", log, [r"test: loud 1, size 2, speed 5", r"test: speed now 8; open is K, shut is Pad y",
                                    r"test: pressed open, held true", r"test: let go", r"test: pressed shut"], [r"\[mods\]   "])
        kept = json.loads((self.work / "settings/mods.json").read_text())
        if kept != {"settings": {"on": True, "settings": {"size": 2, "speed": 8}}, "elsewhere": {"on": False, "settings": {"x": 1}}}:
            self.problems.append(f"settings: mods.json has {kept}")

    def pages(self) -> None:
        """Two pages: the second choice of the first taken with the keys, the second closed; without a menu both close themselves"""
        presses = self.work / "page_presses.txt"
        presses.write_text("".join(f"{at} key down {key}\n{at + 3} key up {key}\n" for at, key in
                                   [(400, "Down"), (420, "Return"), (450, "Escape")]))
        log = self.run("pages", HERE, ["pages"], "--menu-pause-headless", "--kbm-events", str(presses), "--max-vblanks", "420")
        self.look("pages", log, [r"test: asked, and the script goes on", r"a mod's page opens: The Smith", r"test: took 1",
                                 r"a mod's page opens: A Sign", r"test: read -1"])
        log = self.run("pages_no_menu", HERE, ["pages"], "--max-vblanks", "420")
        self.look("pages_no_menu", log, [r"test: took -1", r"test: read -1"], [r"page opens"])

    def tale(self) -> None:
        """A story.json: events, conditions, a talk with choices, a shop, a quest and its journal, marks in a save"""
        save, presses = self.work / "tale.stquick", self.work / "tale_presses.txt"
        presses.write_text("".join(f"{at} key down {key}\n{at + 3} key up {key}\n" for at, key in
                                   [(500, "E"), (530, "Return"), (560, "Return"), (590, "Return"), (620, "Return"), (650, "Escape"), (720, "E"), (770, "J"), (790, "Return"), (805, "Escape"), (815, "Escape")]))
        log = self.run("tale", HERE, ["tale"], "--auto-key-test", WARP, "--menu-pause-headless", "--kbm-events", str(presses),
                       "--quick-save-at", f"660:{save}", "--max-vblanks", "830")
        told = r'"marks":\{"as_it_should":1,"begun":1,"met":1,"met_again":1,"near":1,"rats":3,"visits":1\},"once":\{"1":true\},"quests":\{"song":\["heard"\]\},"sold":\{"herbs:284":1\}'
        self.look("tale", log, [r'tale: story\.json: events\[0\]\.do\[1\]: "do" must be one of', r"a mod's page opens: The Singer", r"a mod's page opens: Herbs", r"a mod's page opens: Journal", r"a mod's page opens: The Song",
                                r'"sold":\{"herbs:284":1\}\}, 30 cunes, 1 herbs', told], [r"nothing to say", r'"wrong"'])
        # the mod with its story alone has no code: it is on by itself, and goes on from the save
        shutil.copytree(HERE / "tale", self.work / "tale_mods/tale", ignore=shutil.ignore_patterns("scripts"))
        (self.work / "tale_mods/tale/mod.json").write_text('{"game": "zeptar"}')
        again = self.work / "tale_again.stquick"
        log = self.run("tale_alone", self.work / "tale_mods", [], "--quick-image-only", "--quick-load", str(save), "--quick-save-at", f"500:{again}",
                       "--max-vblanks", "520", chosen={"nothing": {}})
        self.look("tale_alone", log, [r"1 mods' scripts run"], [r"tale: off", r"does nothing"])
        self.look("tale_again", self.run("tale_again", HERE, ["tale"], "--quick-image-only", "--quick-load", str(again), "--max-vblanks", "500"),
                  [r'"met":1,"met_again":1,"near":[23],"rats":3,"visits":1.*30 cunes, 1 herbs'], [r"50 cunes", r'"wrong"'])

    def sounds(self) -> None:
        """Music and a sound of a mod's own files, by its story, heard in the output for as long as they should be"""
        mods = self.work / "sounds_mods"
        shutil.copytree(HERE / "stories/sounds", mods / "sounds")
        tone.write_wav(mods / "sounds/music/hum.wav", hz=3000, seconds=0.2)
        shutil.copy(HERE.parent.parent / "third_party/verdot/sound/tests/tone.ogg", mods / "sounds/bell.ogg")
        out = self.work / "sounds.wav"
        log = self.run("sounds", mods, ["sounds"], "--auto-key-test", WARP, "--dump-audio", str(out), "--max-vblanks", "700")
        self.look("sounds", log, [r"1 mods' scripts run"], [r"sounds: ", r"no such file"])
        for name, hz, least, most in [("music", 3000, 3.0, 3.8), ("sound", 441, 0.4, 0.7)]:
            seconds = tone.seconds_heard(out, hz)
            if not least <= seconds <= most:
                self.problems.append(f"sounds: the {name} was heard for {seconds:.2f} s")

    def film(self) -> None:
        """A story's film: the camera is at its first shot at once and goes to the second, then from the third, asked for in one breath with
        the fourth, to that; the player held meanwhile although a key asks them to walk, and walks when it is over"""
        keys = self.work / "film_keys.txt"
        keys.write_text("150 key down W\n")
        frames = self.work / "film_frames"
        mods = self.work / "film_mods"
        shutil.copytree(HERE / "stories/film", mods / "film")
        log = self.run("film", mods, ["film"], "--auto-key-test", WARP, "--kbm-events", str(keys), "--cinematic-log", "--invincible",
                       "--window", "320x240", "--dump-frames", str(frames), "--max-vblanks", "850")
        self.look("film", log, [r"1 mods' scripts run", r"flight ended: the film is over"], [r"film: "])
        ticks = [[float(part) for part in found] for found in re.findall(
            r"eye (\S+) (\S+) (\S+) yaw (\S+) pitch (\S+) zoom \S+ player (\S+) (\S+) (\S+)", log)]
        if not ticks:
            self.problems.append("film: there was none")
            return
        jumps = [at for at in range(1, len(ticks)) if abs(ticks[at][0] - ticks[at - 1][0]) > 200]
        if len(jumps) != 1:
            self.problems.append(f"film: the camera jumped {len(jumps)} times, not once")
            return
        ends = [ticks[at][:3] for at in (0, jumps[0] - 1, jumps[0], -1)]
        wanted = [[317000, 258000, 254000], [321000, 258000, 254000], [319000, 257000, 253000], [319500, 257000, 253000]]
        if any(abs(a - b) > 20 for at, to in zip(ends, wanted) for a, b in zip(at, to)):  # (its first picture may be a moment after its start)
            self.problems.append(f"film: it was at {ends}")
        if len({tuple(tick[5:]) for tick in ticks[10:]}) != 1: # (their last step may still be under way as it begins)
            self.problems.append("film: the player moved during it")

    def lights(self) -> None:
        """An area of the disc's in another light, and a place in it with one of its own: seen in the pictures"""
        def seen(name: str, on: bool, x: int) -> tuple[float, float, float]:
            frames = self.work / f"{name}_frames"
            self.run(name, HERE, ["lights"] if on else [], "--auto-key-test", f"50:flag:14,60:warp:17:{x}:260544:256900:1156",
                     "--window", "320x240", "--dump-frames", str(frames), "--max-vblanks", "400", chosen=None if on else {"lights": {"on": False}})
            return mean_colour(max(frames.iterdir()))
        red, _, blue = (now / before for now, before in zip(seen("lights_all", True, 316720), seen("lights_none", False, 316720)))
        if not (red < 0.95 and blue > 1.1):
            self.problems.append(f"lights: the area has {red:.2f} of its red and {blue:.2f} of its blue")
        red, _, blue = (now / before for now, before in zip(seen("lights_place", True, 313000), seen("lights_place_none", False, 313000)))
        if not (red > 1.5 and blue < 1.0):
            self.problems.append(f"lights: the place has {red:.2f} of its red and {blue:.2f} of its blue")

    def rooms(self) -> None:
        """A door where area 17 has a wall, walked through into the room behind it; then a block of another area and a file's
        map to stand on, where the disc has nothing"""
        keys = self.work / "rooms_keys.txt"
        keys.write_text("200 key down W\n")
        examples = HERE.parent.parent / "modding/examples"
        mods = self.work / "rooms_mods"
        shutil.copytree(examples / "new_rooms", mods / "rooms")
        walk = ["--auto-key-test", "50:flag:14,60:warp:17:319488:260544:256900:2048,640:report", "--kbm-events", str(keys), "--invincible", "--max-vblanks", "650"]
        log = self.run("rooms", mods, [], *walk)
        self.look("rooms", log, [r"viewer 319488 260544 242\d\d\d "], [r"\[mods\]   "])
        self.look("rooms_none", self.run("rooms_none", "none", [], *walk), [r"viewer 319488 260544 25\d\d\d\d "])
        more = mods / "more"
        shutil.copytree(examples / "new_areas/areas/sunken_hall", more / "pieces/hall")
        (more / "maps").mkdir()
        (more / "mod.json").write_text('{"game": "zeptar"}')
        (more / "maps/017.json").write_text(json.dumps({"format": 1, "area": 17, "pieces": [{"files": "pieces/hall", "position": [319488, 262144, 196608]}],
                                                        "added": {"blocks": [{"copy_of": 131, "from_area": 17, "position": [360448, 262144, 196608]}]}}))
        for name, place in (("hall", "319488:260544:196608"), ("block", "360448:260544:196608")):
            log = self.run(f"rooms_{name}", mods, [], "--auto-key-test", f"50:flag:14,60:warp:17:{place}:2048,440:report", "--max-vblanks", "450")
            self.look(f"rooms_{name}", log, [rf"viewer {place.replace(':', ' ')} "], [r"\[mods\]   "])

    def things(self) -> None:
        """Items of a mod's own: given, worn, used and saved by name. The save is loaded with the same mods, after another
        mod has taken the first numbers, and without the mod; what that saves again still has them."""
        save, state, again = (self.work / name for name in ("things.stquick", "things.state", "things_again.stquick"))
        mods = self.work / "things_mods"
        shutil.copytree(HERE / "things", mods / "things")
        (mods / "before").mkdir()
        (mods / "before/mod.json").write_text('{"game": "zeptar"}')
        (mods / "before/shared.json").write_text(json.dumps(
            {"format": 1, "new": {"item_types": {f"thing_{i}": {"copy_of": i % 300, "name": f"Thing {i}"} for i in range(500)}}}))
        alone = {"things": {"on": True}, "before": {"on": False}}  # (a mod nobody chose about is on)
        steps = ["--auto-key-test", WARP + ",300:equip:3:320,320:use:322"]
        log = self.run("things", mods, ["things"], *steps, "--quick-save-at", f"400:{save}", "--save-state-at", f"400:{state}", "--max-vblanks", "500", chosen=alone)
        self.look("things", log, [r"item 320 is things/moon_blade", r"item 323 is things/band", r"test: weighs less, band 1, none -1",
                                  r"test: the herb is used, used up true, 2 left"], [r"\[mods\]   "])
        load = ["--quick-image-only", "--quick-load", str(save), "--max-vblanks", "700"]
        has = r"test: has 1 of Moon Blade, wears things/moon_blade, item %d is things/herb"
        self.look("things_loaded", self.run("things_loaded", mods, ["things"], *load, chosen=alone), [has % 322])
        self.look("things_moved", self.run("things_moved", mods, ["before", "things"], *load), [r"item 820 is things/moon_blade", has % 822])
        self.run("things_without", "none", [], *load, "--quick-save-at", f"600:{again}")
        load[2] = str(again)
        self.look("things_again", self.run("things_again", mods, ["before", "things"], *load), [has % 822])
        exact = ["--load-state", str(state), "--max-vblanks", "430"]
        self.look("things_exact", self.run("things_exact", mods, ["things"], *exact, chosen=alone), [r"State loaded"])
        self.look("things_exact_moved", self.run("things_exact_moved", mods, ["before", "things"], *exact, ends_with=1), [r"saved with other mods on"])

    def creatures(self) -> None:
        """Kinds of creature of a mod's own: one killed stays so when the area is entered again and in a save, loaded with the
        same mods and after another mod has taken the first places"""
        save = self.work / "creatures.stquick"
        mods = self.work / "creatures_mods"
        shutil.copytree(HERE / "creatures", mods / "creatures")
        (mods / "before/maps").mkdir(parents=True)
        (mods / "before/mod.json").write_text('{"game": "zeptar"}')
        (mods / "before/maps/017.json").write_text(json.dumps({"format": 1, "area": 17, "added": {"creatures": [
            {"copy_of": 0, "position": [316720 + 300 * i, 262144, 261200]} for i in range(3)]}}))
        alone = {"creatures": {"on": True}, "before": {"on": False}}
        both, friend = "creatures/guard (creatures/maid, %d)", "creatures/friend (creatures/tall_maid, %d)"
        met = r"test: met the maid %s, the tall one %s, of the disc's \[30\]"  # (30 lives there; the kinds they are copies of are not met)
        here = lambda *who: re.escape("test: here are [" + ", ".join(f'"{one}"' for one in who) + "]")
        log = self.run("creatures", mods, ["creatures"], "--auto-key-test", WARP + ",1500:warp:17:316720:260544:256900:1156", "--teleport", "900:1:1",
                       "--quick-save-at", f"1850:{save}", "--max-vblanks", "1900", "--invincible", chosen=alone)
        self.look("creatures", log, [r"test: creatures/friend comes as Stone Maid with 90", here(both % 64, friend % 65), here(friend % 65),
                                     r"test: friend comes again false", met % ("true", "true")], [r"\[mods\]   "])
        load = ["--quick-image-only", "--quick-load", str(save), "--max-vblanks", "700", "--invincible"]
        self.look("creatures_loaded", self.run("creatures_loaded", mods, ["creatures"], *load, chosen=alone), [here(friend % 65), met % ("true", "true")], [r"creatures/guard"])
        self.look("creatures_moved", self.run("creatures_moved", mods, ["before", "creatures"], *load), [here(friend % 68), met % ("true", "true")], [r"creatures/guard"])

    def book(self) -> None:
        """The creature book's page of a mod's kind, with a picture of its own: red"""
        mods, shots = self.work / "book_mods", self.work / "book_shots"
        shutil.copytree(HERE.parents[1] / "modding/examples/new_creatures", mods / "new_creatures")
        folder = mods / "new_creatures/creatures/pale_spider"
        folder.mkdir(parents=True)
        write_red(folder / "book.png", 300, 200)
        shots.mkdir()
        events = self.work / "book_events.txt"
        events.write_text("".join(f"{at} key down {key}\n{at + 4} key up {key}\n" for at, key in BOOK_KEYS))
        log = self.run("book", mods, ["new_creatures"], "--auto-key-test", "60:warp:0:272500:270400:258048:3072", "--kbm-events", str(events),
                       "--ui-shot-dir", str(shots), "--ui-shot", "game@690,game@790", "--max-vblanks", "800")
        self.look("book", log, [r"1 mods' scripts run"], [r"\[mods\]   "])
        for name, least in (("ui_game_000690.png", 1.5), ("ui_game_000790.png", 15.0)):  # (the list, with it small in it, and its page)
            red, green, _ = mean_colour(shots / name)
            if red - green < least:
                self.problems.append(f"book: {name} is not red enough: {red - green:.1f}")

    def places(self) -> None:
        """More objects and items of a mod's than the disc's lists hold: a gate opened, an object and an item gone, and all so
        again as in `creatures`"""
        save = self.work / "places.stquick"
        mods = self.work / "places_mods"
        shutil.copytree(HERE / "places", mods / "places")
        spot = lambda i: [316720 + 40 * (i % 20) - 400, 262144, 256900 + 40 * (i // 20) + 600]
        many = [{"type": 0, "position": spot(i)} for i in range(300)]
        items = [{"item": 266, "id": "coin" if i == 90 else f"item{i}", "position": spot(i)} for i in range(100)]
        gate = {"type": 32, "id": "gate", "position": [318870, 262144, 260623], "params": [255, 252, 0, 0, 0, 0, 16, 0]}
        stone = {"type": 0, "id": "stone", "position": [320443, 262144, 259050]}
        for name, added in (("places", {"objects": many + [gate, stone], "items": items}),
                            ("before", {"objects": many[:3], "items": items[:2]})):
            (mods / name / "maps").mkdir(parents=True, exist_ok=True)
            (mods / name / "mod.json").write_text('{"game": "zeptar", "script": "scripts/main.gd"}' if name == "places" else '{"game": "zeptar"}')
            (mods / name / "maps/017.json").write_text(json.dumps({"format": 1, "area": 17, "added": added}))
        alone = {"places": {"on": True}, "before": {"on": False}}
        first = r"test: gate places/gate locked true state 0, stone true, coin true, 100 of ours lie there, none here false"
        later = r"test: gate places/gate locked false state 255, stone false, coin false, "
        log = self.run("places", mods, ["places"], "--auto-key-test", WARP + ",1500:warp:17:316720:260544:256900:1156", "--teleport", "900:1:1",
                       "--quick-save-at", f"1850:{save}", "--max-vblanks", "1900", "--invincible", chosen=alone)
        self.look("places", log, [first, r"test: opened true", r"test: coin there still false, stone false", later + "99 "], [r"\[mods\]   "])
        load = ["--quick-image-only", "--quick-load", str(save), "--max-vblanks", "700", "--invincible"]
        self.look("places_loaded", self.run("places_loaded", mods, ["places"], *load, chosen=alone), [later + "99 "])
        self.look("places_moved", self.run("places_moved", mods, ["before", "places"], *load), [later + "101 "])

    def moving(self) -> None:
        """An object moved, turned, resized and hidden by a script, and held magic shown, which hurts nobody"""
        mods = self.work / "moving_mods"
        shutil.copytree(HERE / "moving", mods / "moving")
        (mods / "moving/mod.json").write_text('{"game": "zeptar", "script": "scripts/main.gd"}')
        (mods / "moving/maps").mkdir()
        (mods / "moving/maps/017.json").write_text(json.dumps({"format": 1, "area": 17, "added": {"objects": [
            {"type": 0, "id": "stone", "position": [320443, 262144, 259050]}]}}))
        turned_away = WARP.replace("1156", "3204")  # (whom a shot hits, talks)
        log = self.run("moving", mods, ["moving"], "--auto-key-test", turned_away, "--invincible", "--fx-test", "500:magic:0:0,650:magic:0", "--max-vblanks", "1060")
        self.look("moving", log, [r"test: turned \(10\.0, 90\.0, -20\.0\), scaled \(0\.5, 2\.0, 1\.0\), shown true", r"test: hidden true, shown true",
                                  r"test: went \(1\.0, 2\.0, 0\.0\), turned 180", r"that is no place in the area", r"scale is from 0\.01 to 7\.9",
                                  r"test: went \(1\.0, 2\.0, 0\.0\), scaled \(0\.5, 2\.0, 1\.0\)", r"test: a shot is told of",
                                  r"test: shown true, one not in hand false, one with no direction false", r"test: [1-9]\d* creatures, hurt 0, the player 0"], [r"\[mods\]   "])
        if log.count("test: a shot is told of") != 1:
            self.problems.append("moving: magic that is only shown was told of as the player's")

    def areas(self) -> None:
        """Areas of a mod's by name, with the disc's map of area 17: an item taken in one and a creature killed there are gone on coming back and in a save;
        in the save when a mod before it takes their numbers; without the mod the game goes on at the last save point"""
        save = self.work / "areas.stquick"
        mods = self.work / "areas_mods"
        shutil.copytree(HERE / "areas", mods / "areas")
        map_files = {name: disc_files.member(self.disc, "COM/FDAT.T", 170 + part)
                     for name, part in (("blocks.bin", 1), ("drawn.bin", 4), ("walked.bin", 5), ("pictures.bin", 6))}
        start = {"position": [316720, 262144, 256900], "heading": 1156}
        coin = {"item": 266, "id": "coin", "position": [317720, 262144, 257900]}
        guard = {"type": "maid", "id": "guard", "position": [318870, 262144, 260623], "spawn_chance": 100}
        for name, area, given in (("a_before", "other", {}), ("a_before", "another", {}),
                                  ("areas", "first", {"new_area": {"name": "HALL (1)", "start": start}, "added": {"items": [coin], "creatures": [guard]}}),
                                  ("areas", "second", {"new_area": {"start": start}})):
            folder = mods / name / "areas" / area
            folder.mkdir(parents=True)
            (mods / name / "mod.json").write_text('{"game": "zeptar", "script": "scripts/main.gd"}' if name == "areas" else '{"game": "zeptar"}')
            (folder / "area.json").write_text(json.dumps({"format": 1} | given))
            for file, data in map_files.items():
                (folder / file).write_bytes(data)
        alone = {"areas": {"on": True}, "a_before": {"on": False}}
        place = r"at \(317\.0, -26[0-9]\.0, -257\.0\)"
        first, back = r"test: in areas/first, HALL \(1\), number right true, 1 coins, guard Stone Maid true, " + place, r"test: in areas/first, HALL \(1\), number right true, 0 coins, guard none, " + place
        log = self.run("areas", mods, ["areas"], "--auto-key-test", WARP, "--quick-save-at", f"1500:{save}", "--max-vblanks", "1550",
                       "--invincible", chosen=alone)
        self.look("areas", log, [first, r"test: in areas/second, SECOND, number right true, 0 coins", back, r"area 100 is new: areas/first"], [r"\[mods\]   [^a]"])
        load = ["--quick-image-only", "--quick-load", str(save), "--max-vblanks", "700", "--invincible"]
        self.look("areas_loaded", self.run("areas_loaded", mods, ["areas"], *load, chosen=alone), [back])
        self.look("areas_moved", self.run("areas_moved", mods, ["a_before", "areas"], *load), [r"area 102 is new: areas/first", back])
        off = {"areas": {"on": False}, "a_before": {"on": True}}
        again = self.work / "areas_off.stquick"
        log = self.run("areas_off", mods, [], *load, "--auto-key-test", "690:report", "--quick-save-at", f"650:{again}", chosen=off)
        self.look("areas_off", log, [r"it goes on at", r"report: vblank \d+ area 0 "])
        load[2] = str(again)
        self.look("areas_on_again", self.run("areas_on_again", mods, ["areas"], *load, "--teleport", "300:areas/first:1", chosen=alone), [back])
        # continued from the title, without the exact state: there the game chooses the area's light before it loads any of it
        keys = self.work / "areas_title.txt"
        keys.write_text("".join(f"{at} key down {key}\n{at + 4} key up {key}\n" for at, key in
                                ((300, "E"), (340, "Down"), (400, "E"), (460, "Return"), (520, "Return"))))
        slot = self.work / "areas_title/saves/slot01/quick/q0.stquick"
        slot.parent.mkdir(parents=True)
        shutil.copy(save, slot)
        self.look("areas_title", self.run("areas_title", mods, ["areas"], "--start", "title", "--menu-pause-headless", "--saves", "--kbm-events", str(keys),
                                          "--max-vblanks", "1500", chosen=alone), [r"the title's choice is loaded", back])

    def beginning(self) -> None:
        """A new game that begins as a mod's new_game.json has it: in an area of the mod's; as a later mod's when two have one"""
        mods = self.work / "beginning_mods"
        shutil.copytree(HERE / "beginning", mods / "beginning")
        folder = mods / "beginning/areas/first"
        folder.mkdir(parents=True)
        (folder / "area.json").write_text(json.dumps({"format": 1, "new_area": {"start": {"position": [316720, 262144, 256900], "heading": 1156}}}))
        for name, part in (("blocks.bin", 1), ("drawn.bin", 4), ("walked.bin", 5), ("pictures.bin", 6)):
            (folder / name).write_bytes(disc_files.member(self.disc, "COM/FDAT.T", 170 + part))
        steps = ["--auto-key-test", "300:report", "--max-vblanks", "350"]
        self.look("beginning", self.run("beginning", mods, ["beginning"], *steps),
                  [r"new_game.json: \"items\": there is no nothing", r"test: in beginning/first at \(316\.7, -262\.1, -256\.9\) heading \d+",
                   r"test: wears beginning/blade, 3, beginning/band, 196, magic beginning/spark, 4 herbs, 50 cunes, 0 swords, 1 blades",
                   r"test: soul \d+, flags true true false, full true"])
        shutil.copytree(HERE.parents[1] / "modding/examples/new_beginning", mods / "new_beginning")
        self.look("beginning_later", self.run("beginning_later", mods, ["beginning"], *steps),
                  [r"begins as new_beginning has it", r"report: vblank \d+ area 17 viewer 316720 260544 256900 yaw 1156"])

    def titled(self) -> None:
        """A mod's title.json: no logos, its picture and music at the title, no opening text after New Game, and no ending after the end"""
        mods, keys, frames, out = self.work / "titled_mods", self.work / "titled_keys.txt", self.work / "titled_frames", self.work / "titled.wav"
        shutil.copytree(HERE / "titled", mods / "titled")
        write_red(mods / "titled/title.png", 64, 48)
        tone.write_wav(mods / "titled/hum.wav", hz=3000, seconds=0.2)
        keys.write_text("".join(f"{at} key down {key}\n{at + 4} key up {key}\n" for at, key in  # (then the game asks whether to save: no)
                                ((200, "Return"), (260, "Return"), (800, "D"), (830, "Return"))))
        log = self.run("titled", mods, ["titled"], "--start", "str", "--kbm-events", str(keys), "--window", "320x240", "--dump-frames", str(frames),
                       "--dump-audio", str(out), "--max-vblanks", "1300")
        self.look("titled", log, [r'title\.json: "skip" is a list', r"STR\.EXE left out by a mod: on to TITLE", r"OPTXT\.EXE left out", r"test: the end",
                                  r"END\.EXE left out by a mod: on to TITLE\.EXE\n.*\n.*running TITLE\.EXE"], [r"running (STR|OPTXT|END)\.EXE"])
        red, green, _ = mean_colour(sorted(frames.iterdir())[60])
        if not (red > 100 and green < 40):
            self.problems.append(f"titled: the title has {red:.0f} of red and {green:.0f} of green")
        seconds = tone.seconds_heard(out, 3000)
        if not seconds > 3:
            self.problems.append(f"titled: its music was heard for {seconds:.2f} s")

    def whole(self) -> None:
        """The example that is a game of its own (modding/examples/whole_game), played to its end: its people, places, quest and title"""
        mods, keys = self.work / "whole_mods", self.work / "whole_keys.txt"
        shutil.copytree(HERE.parents[1] / "modding/examples/whole_game", mods / "whole_game")
        # The keys' clock goes on while a page is open and the game's does not. So the one key that talks, takes and turns pages is pressed
        # again and again, and then, once the end asks whether to save, those for no
        presses = [(at, "E") for at in range(560, 2200, 40)] + [(at, "D" if at % 80 else "Return") for at in range(2760, 3600, 40)]
        keys.write_text("".join(f"{at} key down {key}\n{at + 8} key up {key}\n" for at, key in presses))
        ringer, clapper = "101:262155:260544:260000:2048", "100:264144:256544:241900:0"
        log = self.run("whole", mods, [], "--auto-key-test", f"600:warp:{ringer},900:warp:{clapper},1290:warp:{ringer}", "--menu-pause-headless",
                       "--kbm-events", str(keys), "--invincible", "--max-vblanks", "2600", chosen={"nothing": {}})
        self.look("whole", log, [r"the game begins as|area 101 is new: whole_game/drowned_nave", r"a mod's page opens: The Drowned Bell", r"a mod's page opens: The Ringer",
                                 r"END\.EXE left out by a mod: on to TITLE\.EXE\n.*\n.*running TITLE\.EXE"], [r"whole_game: ", r"left out:", r"keeps its shape"])

    def warps(self) -> None:
        """The example of a new area (modding/examples/new_areas), which has no script: through its warp and back"""
        mods = self.work / "warps_mods"
        shutil.copytree(HERE.parents[1] / "modding/examples/new_areas", mods / "new_areas")
        presses = self.work / "warps_presses.txt"
        presses.write_text("900 key down E\n904 key up E\n1900 key down E\n1904 key up E\n")
        there, back = "330:warp:0:253000:264000:258048:3072", "1300:warp:100:264144:256544:241000:0"
        log = self.run("warps", mods, ["new_areas"], "--auto-key-test", f"50:flag:14,{there},880:report,1290:report,{back},1890:report,2390:report",
                       "--kbm-events", str(presses), "--max-vblanks", "2400", "--invincible")
        self.look("warps", log, [r"vblank 88\d area 0 ", r"vblank 129\d area 100 viewer 262144 260544 262144 yaw 0",
                                 r"vblank 189\d area 100 ", r"vblank 239\d area 0 viewer 251008 263616 258048 yaw 3072"], ["left out", "leads_to"])

    def native(self) -> None:
        """The example with native code (modding/examples/hello) before the scripts of `spells`; what it keeps is in the save"""
        mods = self.work / "native_mods"
        shutil.copytree(self.zeptar_folder / "example_mods/hello", mods / "hello")
        shutil.copytree(HERE / "spells", mods / "spells")
        save = self.work / "native.stquick"
        presses = self.work / "native_presses.txt"
        presses.write_text("400 key down K\n410 key up K\n")
        log = self.run("native", mods, ["hello", "spells"], "--auto-key-test", WARP, *CAST, "--quick-save-at", f"640:{save}", "--kbm-events", str(presses), "--max-vblanks", "700")
        self.look("native", log, [r"hello: its plugin runs", r"\[hello\] Zeptar \"\", its own files in .*mod-data.hello", r"\[hello\] 0 killed before", r"\[hello\] the right hand casts", r"\[hello\] 0 killed, says K",
                                  r"\[hello\] magic 0 costs 4, not 9", r"test: SPARK costs 4", r"test: 2 taken", r"\[hello\] OBLID was killed"])
        log = self.run("native_loaded", mods, ["hello"], "--quick-image-only", "--quick-load", str(save), "--max-vblanks", "450")
        self.look("native_loaded", log, [r"\[hello\] 1 killed before"], [r"\[scripts\]"])

    def reload(self) -> None:
        mod = self.work / "reload_mods" / "changing"
        script = mod / "main.gd"
        mod.mkdir(parents=True)
        (mod / "mod.json").write_text('{"game": "zeptar", "script": "main.gd"}')
        script.write_text(RELOADS % (script.as_posix(), json.dumps(RELOADED)))
        log = self.run("reload", mod.parent, ["changing"], "--watch-scripts", "--max-vblanks", "700")
        self.look("reload", log, [r"the scripts changed: loaded again", r"test: version two, save 7"])


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--zeptar", type=Path, required=True)
    parser.add_argument("--disc", required=True)
    parser.add_argument("--work", type=Path, required=True)
    given = parser.parse_args()
    if not any((given.zeptar.parent / name).exists() for name in ("libverdot.so", "libverdot.dll")):
        print("SKIP: libverdot is not beside the program")
        return 77
    work = given.work.resolve() / "scripts_test"
    shutil.rmtree(work, ignore_errors=True)
    runs = Runs(given.zeptar.resolve(), given.disc, work)
    with ThreadPoolExecutor() as pool:
        for done in [pool.submit(part) for part in (runs.events_and_saves, runs.endless, runs.additions, runs.switched_off, runs.magic, runs.sorcery, runs.things, runs.creatures, runs.book, runs.places, runs.moving, runs.areas, runs.beginning, runs.titled, runs.whole, runs.warps, runs.settings, runs.orders, runs.called, runs.restless, runs.moves, runs.light_feet, runs.own_screens, runs.menu, runs.shots, runs.gear, runs.living_gear, runs.wild_magic, runs.own_shot, runs.pages, runs.tale, runs.sounds, runs.film, runs.lights, runs.rooms, runs.native, runs.reload)]:
            done.result()
    print("\n".join(runs.problems) or "scripts: ok")
    return 1 if runs.problems else 0


if __name__ == "__main__":
    sys.exit(main())
