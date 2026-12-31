# Gameplay conveniences

Changes to how the game plays, each with a switch. They are not part of the PS1 look (`ps1_look` only changes
the picture) and work with either renderer, except the blackout's, which only changes the picture (native, modern). The state
comparison with PCSX-Redux turns off those that change the game (`tools/state-compare/run_case.sh` passes
`--auto-key 0 --game-speed 133`), since retail has none of them.

Fixes that keep the game from getting stuck have no switch: they are always on (the last section, "The Void's
hall").

## Game speed

`game_speed` in settings.ini, **F1 > Gameplay > Game Speed**, `--game-speed 80..200`: the game's speed in percent, **100
by default**. 100 is 15 ticks a second, a typical speed on the PS1; 133 is the PS1's limit, 20 (a third more than 100,
taken as exactly that); 80 is 12 and 200 is 30; every whole percent works. In the menu Left and Right go between the presets
80, 100, 133, 167 and 200, and the mouse sets any percent.

The game ticks once a main-loop frame, and `gfx_flip` (src/game/gfx/display.c) ends each frame with `VSync(3)`:
at least 3 vblanks, so at most 20 ticks a second. That is a ceiling, not a rate: on the PS1 a frame that took
longer than 50 ms to build waited for the next vblank after it, and the game fell to 15 or 12 wherever a scene was
heavy. The port's frames never miss, so at the ceiling it always ran faster than the console did. 100% stands for a typical
speed there (not measured). The game counts ticks, not time (`world_state.frame_rate` is measured and never used to scale
movement), so the ticks a second are the game's speed: walking, turning, enemies, animation and timers all go by it, in the
menus too (whose loops draw every vblank with the menu mouse on, docs/CONTROLS.md "Menu frames", their blink still a step a
tick). The music, the movies and the sound keep their tempo (they run on the vblank).

**Older numbers.** Until 2026-12-26 100 was the PS1's limit and the range 60 to 150, so today's 100 was 75. In a settings
file older than `settings_version = 3`, 100 (every file's default) stays 100 and so becomes slower, as a new file's; any
other number was chosen, and becomes the one for the same speed (75 is 100, 125 is 167, 150 is 200). A run without a window
(the tests, the comparisons) has 133 unless it is told otherwise: the PS1's three vblanks a tick. (Until 2026-12-19 the
setting was `tick_rate`, in ticks a second; that key is ignored.)

**How.** The port's `VSync` (port/sdk/etc.c) waits the speed's vblanks of the 60 Hz clock where ST.EXE asks for 3. A tick
is 1200 / rate vblanks, the rate three times the percent (400 at 133%: `port_tick_rate`, port/include/port/host.h): 5, 4, 3
and 2 at 80, 100, 133 and 200%, not a whole number elsewhere (2.4 at 167%). Ticks can
come at a vblank alone, so `port/sdk/tick_clock.c` carries the remainder, in whole numbers: tick k comes at vblank
floor(k * 1200 / rate), 2 or 3 vblanks apart at 167%, and the average is exact however long the game runs.
Nothing is carried over a program's start, a state load (the remainder is in no save state), a frame of a menu, a wait
of another kind, a tick that came late, or a change of the speed: the count starts again there. What is carried is also
how long after its vblank a tick's even time lies, and the pictures between the ticks are placed by the even times, so
movement is even at every speed ([M2_HIGHFPS.md](M2_HIGHFPS.md) section 11). The cinematic camera moves by the same times.

With Frame Interpolation off a picture can only show a tick when it comes, so at the speeds between the four whole ones the
movement is uneven: ticks stay on the screen for 2 or 3 vblanks by turns at 167%. At 80, 100, 133 and 200% it is even.

Nothing in the decomp changes; the front end, the ending's movie and versus mode keep their own waits. The PS1 look
does not change the speed: it is gameplay, not the picture.

Tests: `st_tick_clock_test` (`port/sdk/tests/test_tick_clock.c`: every rate exact over a minute and an hour, what drops
the remainder, the blink, `--status-log`'s seconds), `st_render_test` (`ti_speed`: pictures at every percent),
`game_speed_100` (with the disc: the game's frames in play are 4 vblanks apart), `game_speed_even_133`, `_167`, `_183`
(with the disc, `cmake/game_speed_check.cmake`: the ticks' vblanks and an even turn at 240 Hz), `game_speed_menu` (the
presets by the keys, 1% by the mouse), `settings_migration` (older files' numbers), `st_player_menu_test`, `st_menu_rows_test`.

## Run Button

| settings.ini | Command line | Shift+F1 > Gameplay | Default |
| --- | --- | --- | --- |
| `run_button` | `--run-button 0\|1` | Run Button | 0, in every preset |
| `walk_speed` | `--walk-speed 50..100` | Walk Speed | 80 (percent of the game's walk; only with Run Button on) |

Not offered to players since 2026-12-26 (the owner's decision): the setup, the F1 menu and Key Bindings have no row for it.
settings.ini, the command line and the developers' menu (Shift+F1 > Gameplay) still do, and a file that has it on keeps it on.

Hold Run (Left Shift, or the left stick's click) while walking or stepping any way. Shadow Tower has no run; this one goes
by the rules of King's Field II and III, whose gauges work as Shadow Tower's do. Code: `game/st_run.c`; the decomp is unedited.

- **Speed**: 1.68 times the walk that Walk Speed gives, reached in 4 ticks. At 80 percent walk and run are 153 and 257 units a
  tick (the PS1's walk is 192), 2295 and 3855 a second at Game Speed 100% (15 ticks a second), 3060 and 5140 at 133%: that is
  close to King's Field II and III, whose 200 and 336 a tick are 3000 and 5040 a second at Verdite2's and Verdite3's 15.
- **Gauges**: the weapon and the magic gauge lose a tenth of a full one a tick, so a full one lasts 10 ticks (0.7 seconds at 100%). Running
  goes on with both empty.
- **The wait**: once the weapon gauge is empty it does not fill, and the right hand does not strike, until 40 ticks (2.7
  seconds at 100%) after the run. The game's own `weapon_gauge_delay` does it, as after a swing.
- **No attack** starts with the right hand while running. A swing under way goes on.
- **The PS1's quick items** (the Original layout's B): the right hand's button still goes to the next one, at a run and in the
  wait.
- **Defense**: the part of both defenses that is the player's own (from max HP and MP, DEF and magic DEF without gear) falls
  to a quarter in 24 ticks and comes back as fast. What the gear gives stays. The figures on the game's screens are not
  changed: it counts for the length of a hit.
- **Bows**: as in King's Field, the gauge is how far the bow is drawn and rests at 0, with no wait. So running with one costs
  the magic gauge and the defense alone. No shot is drawn while running; one already drawn is kept.
- **Walls**: a run's step is longer than the player's radius (256), which could take him out of a corner through the wall.
  Past 192 units it is made in several steps, each checked as the game checks a walk's (`st_run_walk`), and so is a faster
  walk that a mod's script asks for.
- **Not while** slowed, paralyzed, carrying too much or with the left hand up (a shield): the player walks.

Tests: `ctest -R run_` (`run_button`: `cmake/run_button_check.cmake`; `run_quick_items`; with the disc).

## Enemy Tracking

| settings.ini | Command line | F1 > Gameplay | Default |
| --- | --- | --- | --- |
| `enemy_tracking` | `--enemy-tracking off\|auto` | Enemy Tracking | off; the Modern preset sets auto |
| `shot_leading` | `--shot-leading 0\|1` | Shot Leading | 0, in every preset |

After Holyland's Attack Tracking, but another thing. King's Field IV's enemies turn at the player while they wind up an attack, and
Holyland makes that faster. Shadow Tower's do not turn in an attack at all (commands 32 and 48 of their scripts), so there is nothing
to make faster there, and nothing here changes an attack: a blow is stepped out of as ever.

Between attacks a Shadow Tower enemy picks the way to the player as a move begins and turns there until the move ends (25 ticks
mostly, 1.7 seconds at Game Speed 100%, up to 64), wherever he has gone meanwhile. The pad turns 40 units a tick at most (4096 a turn),
too slow to keep facing an enemy one walks round at a weapon's reach. A mouse is not.

- **Auto**: while the view was last turned with a mouse, or with the right stick at a Turn Speed over 100%, an enemy that turns at the
  player follows where he is now, and turns up to 1.5 times as fast (a stick at 120%: 1.2 times). With the pad's buttons, or a stick at 100%,
  nothing changes. Enemies that never turn still do not, one that turns away does as it did, and so does one a mod's script turns.
- **How**: `game/st_tracking.c` round the area's `creature_step_script` (`game/st_overlay.c`); the sums are
  `port/platform/enemy_tracking.c`. Most blocks of the map bend an enemy's heading (`heading_bias_x`, `_z`), and the new heading is bent the same way.
- **Shot Leading**: `creature_aim_shot` aims at the player's place as the shot leaves. With the setting it aims half as far ahead as he
  will have gone by the time it arrives, 12 ticks' worth at most. Breath and clouds are aimed as ever.

**How fair it is.** `tools/duel/duel.py` has the game's own enemies fight a player made of a few rules, who only moves (`--duel-test`).
The 73 kinds that can be walked round, 20 seconds each at 100%, two seeds; how a player who circles them fares (2026-12-28):

| | It has its back to him | He can strike it from its side | Its attacks a minute | Hits a minute |
| --- | --- | --- | --- | --- |
| Pad | 28% of the time | 55% | 10.6 | 8.3 |
| Mouse, off | 39% | 50% | 9.2 | 8.4 |
| Mouse, following alone (1.01x) | 31% | 42% | 13.3 | 10.2 |
| Mouse, auto (1.5x) | 28% | 41% | 13.9 | 10.1 |
| Mouse, 2x | 26% | 40% | 13.7 | 10.4 |
| Mouse, 3x | 27% | 39% | 14.3 | 10.3 |

So 1.5 is the least that takes a mouse's advantage away, and more does nothing. It attacks a third more often than against the pad; the
hits are not told apart from chance (+-2.6). A player who stands and steps aside is hit as often as before (11.7 and 12.3 a minute, +-1.1), and so is one
who backs off (23.1 and 23.2). Shot Leading, at 5000 units over all 114 kinds: no difference that can be told from chance (one who circles 10.5 and 9.8,
one who steps aside 8.3 and 9.0). What the rules do not have is a person's judgement: nobody strikes back, blocks or flees.

Tests: `st_enemy_tracking_test`, `enemy_tracking` (with the disc: the same fight with the pad does not change, with a mouse it does).

## Unlock with keys you carry

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `auto_key` (settings.ini) | `--auto-key 0\|1` | Gameplay, "Auto Unlock" | 1 (on) |

On the PS1, a locked door only gives the locked sound when you examine it, even when its key is in your bag:
you open the item menu and use the key, then examine the door again. With `auto_key` on, examining a door,
gate or key-worked mechanism (the hanging lamps the FIERY KEY lights) whose key you carry uses the key on it,
and the same press opens it. "Unlocked with BRASS KEY" shows on the message line (the game has no such message;
the key's name is the game's own, read off the disc: `port/include/port/names.h`).

### What the game does (decomp names)

- **Examining**: `player_handle_examine` -> `player_examine` (`src/game/item/item.c`) walks the table B entries
  in reach (`object_find_usable`, from the viewer's position 1600 up). A door, model door, gate or item gate
  (kinds 0, 1, 50, 51) whose `params.door.lock` is not `DOOR_UNLOCKED` (255) plays `play_locked_sound`
  (silent for the switch-worked codes 0xf0..0xf3; 251/252 unlock by themselves from one side); a shut unlocked
  one starts opening.
- **Using a key** from the item menu (`menu_use_item_run` -> `item_use`) or a quick-use slot
  (`player_update` -> `item_use`): the keys are items 272..280 (FIERY KEY, KING'S KEY, KEY OF KNOWLEDGE,
  BEAST KEY, FLOODGATE KEY, MERMAID KEY, KEY OF DELUSION, BRASS KEY, IRON KEY). `item_use`
  (`src/game/item/item_use.c`) walks the same entries from the same point and offers the key to each
  (`object_try_key`, `src/game/object/object.c`): a shut door/gate whose lock is `key - 272` gets
  `lock = DOOR_UNLOCKED`, then `play_unlock_sound` (the FLOODGATE KEY instead calls area 21's
  `map_use_key_on_object` through the area's `item_used` hook). An entry that is not a shut door ends the walk
  with nothing done, a lock of another key ends it with `play_cancel_sound`, an entry with no lock is passed.
- **Keys used up**: only the FLOODGATE KEY (276) and the KEY OF DELUSION (278) (`item_take`); the other seven
  stay in the bag. The quick-use slots drop a key used up.
- **Saved**: `area_save_snapshot` records `lock == DOOR_UNLOCKED` in `game_progress.objects_unlocked`, so the
  door stays open across saves and area changes.

### What the port does

The decomp's `KF_PORT_HOOK(examine_object, b)` sits in `player_examine` as it reaches each entry, before it
acts on it (retail expands it to nothing; `include/kf/lib/port_hook.h`). `game/st_auto_key.c`:

1. acts only on a shut door, model door, gate or item gate locked with key k (lock 0..8) while the bag holds
   item 272 + k, with `auto_key` on;
2. replays `item_use`'s walk without changing anything, and goes on only if the walk would reach this entry and
   unlock it (otherwise the menu's use would have done nothing here, or worked on another door);
3. calls the game's own `item_use(272 + k)`: the lock, the key count (used up exactly when the menu uses it up),
   the quick-use slots, the area hook, the sound and `player_stop_motion` are what the menu's use leaves;
4. puts back `vis_lists` and the use result, which `item_use`'s walk sets, so the rest of the examine runs as
   it would; `player_examine` then finds the entry unlocked and opens it.

Not covered: the area items that work like keys but go only to the area's own `item_used` hook (SPIRIT KEY 303,
FLAMING KEY 305, and the other area items 297..304), which decides by itself what they work on; group gates
(kind 52: `player_examine` never plays the locked sound for them).

### Tests

`ctest -R auto_key` (`cmake/auto_key_check.cmake`, with the disc): a new game warped (`--auto-key-test`, the
game's own `player_warp`) to the BRASS KEY's barred door in area 6 (Forgotten Region, object #11, lock 7), the
key given, the interact key pressed (`tools/state_tests/auto_key_events.txt`). With `auto_key` on the door is
unlocked and opening and the key kept; the area's locks and keys are exactly those after the item menu's call
(`item_use`) and the same press with `auto_key` off; the same with the PS1 look; with `auto_key` off and no use,
or without the key, the door stays locked.

`--auto-key-test STEP[,...]` (tests only) takes steps in play, in order, each at or after its vblank:
`V:warp:AREA:X:Y:Z:YAW`, `V:give:ITEM` (`item_add`), `V:drop:ITEM`, `V:use:ITEM` (`item_use`, as the item menu),
`V:report` (the viewer, the keys held and the area's key-locked doors, gates and mechanisms, logged as
`[autokey] report:` lines) and `V:equip:SLOT:ITEM` (a hand or reserve, `EQUIP_SLOT_*` 3, 4, 16 or 17, holds the
item, 65535 for none, its model loaded with `player_load_equipment_model`: the swap keys' test, docs/CONTROLS.md),
`V:removed:AREA:ENTRY` (an object counted removed in the save) and `V:flag:N` (event flag N, 0 to 31, set).

## No blackout between areas

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `skip_area_blackout` (settings.ini) | `--skip-area-blackout 0\|1` | Gameplay, "Skip Blackout" | 1 (on) |

On entering an area the screen goes black for 2 seconds, then the area's name fades in over the world. The game
keeps running under the black: creatures move, and the player can walk as soon as the area's data is in. With
`skip_area_blackout` on, the native renderer (in modern) leaves that black out: the world shows wherever the game draws it.
The area's name is kept. Only the picture changes (the game draws the black quad as before, the renderer does not
show it), so the game's state is the same either way and the state comparison needs no switch for it. The oracle
renderer always shows the black, and so does the PS1 look (the picture as the PS1 drew it; the native-against-oracle
comparison, `--render-compare`, draws native in the PS1 look and so matches across an area change).

### What the game does (decomp names)

- `area_request_load` (`src/game/area/area_load.c`) sets `area_state.entry_fade_start` to the tick counter
  (`cd_state.vsync_count`, one per vblank) for an area below the shops (`AREA_SHOP_BUY`, 44); the shops get none.
  A walk-in passage, a door and `player_warp` load the area itself first (`fade_run_frames` to black, the load,
  back in), then request its pictures and sounds, which load while the game runs. A seamless boundary loads the
  next area while the game runs.
- `area_draw_entry_fade` (`src/game/gfx/fade.c`, 0x80021654), from `world_render_frame` every tick: while the load
  has not reached step 2 it keeps restarting the timer. Then for 120 vblanks it adds a full-screen POLY_FT4 at OT
  entry 0, subtractive (tpage 896,256 with ABR 2, CLUT 560,496), its colour `elapsed * 2`: the picture is black
  within 3 vblanks. From 120 to 240 (longer while the load goes on) the area's title card (the 256x256 picture at
  960,256) fades in additively over the world, and from 240 to 360 it fades out.
- Nothing waits on the black itself. Some actions wait on the timer, title included (`entry_fade_start` back to
  -1, 360 vblanks or more): the menus on SELECT and START (`player_update`) and saving at a save point
  (`player_examine`). The setting leaves those as they are (it changes only the picture).

Measured in the port (headless, the schedule `s_area` from area 0 into area 4 over the seamless boundary, UP held
from vblank 878): the timer starts at vblank 847; the disc reads of area 4 run from vblank 849 to 912; the game draws
no world from 852 to 883 and runs no ticks from 884 to 902 (the load itself); from 903 the world is drawn and the
player walks (the position changes from vblank 905) under the black until the title at 970. So about 1.1 seconds
of the 2 seconds is black over a loaded world. On a PS1 (PCSX-Redux's timing replayed) the load takes longer and
the title fades in over a screen with no world yet, so there the black mostly covers the load; the port reads the
disc at once. After a door or a teleport the timer runs during the load the door waits for, and the setting shows
the warp's own fade back in (about 20 vblanks) instead of black.

### What the port does

`port_hook_world_draw` (`game/render/st_render_world.c`; it runs after `area_draw_entry_fade` in the same tick)
repeats `area_draw_entry_fade`'s tests and records the level of the black quad it drew, or -1
(`render_rec_entry_fade_dark`, `RFrame.entry_fade_dark`). With `skip_area_blackout` on, `render_2d_draw`
(`port/render/render_2d.c`) leaves out the first OT-entry-0 2D item that is exactly that packet (code 0x2e, the
tick's level, the coordinates, tpage, CLUT and texture coordinates; the pads beside uv2 and uv3 are not compared:
they hold whatever the packet buffer had). Every other fade, the warp fades and the title card are drawn. Where the
game draws no world (the load itself) the picture stays black. The exit log reports
`[render] area blackout: N pictures without it, M unmatched` (M: a tick that drew the quad but whose 2D held no
such packet; nothing is left out then).

### Tests

- `st_render_test` (`test_area_blackout`): a record with the packet: left out with the setting on, drawn with it
  off or in the PS1 look, drawn when the tick drew no black quad or one of another level.
- `ctest -R area_blackout` (comparison build, with the disc; `cmake/area_blackout_check.cmake`): `s_area` with the
  setting on and off, every picture of vblanks 840..1000 dumped: off, 33 of 47 pictures are black (the load's start
  to the title); on, 10 (the load itself), and the log reports the quads left out, none unmatched.
- The state comparison (15 schedules) matches with the default on: the setting changes no game state.

## Quick Interactions

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `quick_interactions` (settings.ini) | `--quick-interactions 0\|1` | Gameplay, "Quick Interactions" | 1 with a window; 0 headless unless given |

Picking up an item, talking, reading a sign and warping each take the controls away for a transition. With the setting on
those pass four times as fast at Game Speed 100, a spoken line can be skipped, a person says everything in one talk, and a menu
does not wait for an area's title.

| | The game (decomp names) | Off, at 100% | On |
| --- | --- | --- | --- |
| Item up to the eye, and away | `ground_item_pick_up`: 16 ticks each | 1.1 s each | 0.27 s each |
| Before and after a spoken line | `creature_talk`: as long as the speaker's gestures (32 ticks for area 11's), 24 without one | 2.1 s each | 0.5 s each |
| The line's words fading out | `talk_draw_overlay`: 16 ticks | 1.1 s | 0.27 s |
| A sign opening, and closing | `talk_show_message`: 32 ticks each | 2.1 s each | 0.5 s each |
| A warp's fade out, and in | `fade_run_frames`: 17 ticks each | 1.1 s each | 0.28 s each |
| Opening a menu, or saving, after entering an area | `area_draw_entry_fade`: waits for the title to go | up to 6 s | at once, when the area is loaded |

- **How**: such a tick lasts one vblank instead of the game speed's 2 to 5 (`st_quick_interactions_tick`, asked by `VSync`,
  port/sdk/etc.c). Every tick is still run, so what the game does is the same; the world outside does not move in these
  loops on the PS1 either. The statuses' timers go by ticks, so poison takes no more than it did.
- **At the game's speed**: an item held up to be looked at, a line being heard, a sign being read, scripted scenes' own
  movements, the player's death and the fade that ends the game.
- **Skipping a line**: Examine or Cancel (`PAD_ACTION_EVENT`, `PAD_ACTION_MAGIC_MENU`) once the line has begun, the shops' too. A press from
  before it does not count. The game is told that the line began over 3600 vblanks ago (`viewer.xa_start_tick`), its own
  test for one that never ends, and stops the voice itself.
- **Whole conversations**: six people have a conversation the game gives one line per talk (`game_progress.talk_counts`). With
  the setting on the next line follows in the same talk, the screen kept dark between them, as King's Field III's
  conversations run through their pages; skipping goes to the next line. The people, by voice (`CreatureType.talk_id`): 0 area
  1's man by the altar (4 lines), 5 Auriel in area 11 (3), 24 and 25 (Akryal) in area 10, 21 in area 17, 34 in area 26 (2 each).
  A talk begun half way goes on from there. No area event runs within a talk, so what follows a conversation (a gift, a
  person leaving) comes after its last line, as it does after the last talk without the setting.
  Every other voice with several lines speaks them on events (a boss's death, a door, an attack) and is left alone: the
  table is `conversations` in port/platform/quick_interactions.c.
- **The title**: the menu buttons, or examining a save point, end it once nothing loads (`entry_fade_start` -1, as the
  game leaves it).
- Off in a replay of retail (`--input`, `--timing`), as Instant Menus is, and while the cinematic camera has the game in slow motion.

Code: `game/st_quick_interactions.c`, `port/platform/quick_interactions.c`; the decomp is unedited. Tests:
`st_quick_interactions_test`, and with the disc `quick_interactions_item`, `_back`, `_talk`, `_skip`, `_conversation`, `_sign`, `_warp`, `_title`
(`cmake/quick_interactions_check.cmake`: the vblanks without the controls, with it off and on).

## No loading screens in the pause menu

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `fast_menu_loads` (settings.ini) | `--fast-menu-loads 0\|1` | Gameplay, "Instant Menus" | 1 with a window; 0 headless unless given |

It also makes versus mode's menus load at once ([VERSUS.md](VERSUS.md), "The menus' speed").

On the PS1, four pause-menu pages show a loading picture while the game reads from the CD, in both directions:

| Page (pause menu row) | Opening | Closing |
| --- | --- | --- |
| ARRANGE ITEMS (`menu_arrange_list_run`; R1 held: `menu_arrange_icons_run`) | "Now Loading" (LOAD02.TIM), then the reads | "Now Loading", then the reloads |
| CREATURE BOOK (`menu_creature_book_run`) | "Now Loading", then the reads | "Now Loading", then the reloads |
| EQUIP INFO (`menu_equip_info_run`) | a 16-frame fade to black, then the reads | "Now Loading", then the reloads |
| EQUIP (`menu_equip_run`) | no loading picture | "Now Loading", then the reloads, when equipment was changed for a piece not loaded yet (`menu_equip_close`) |

The port reads the disc almost at once, but every read still waits on simulated vblanks (`cd_read_sectors` does
`VSync(4)` before each), and a window paces those to real time, so the loading picture stays up for a visible
time. With `fast_menu_loads` on, the player goes straight from the pause menu to the page and straight back: no
loading picture, no fade, no wait.

### What the game does (decomp names)

- **Opening**: `menu_show_loading_screen` (`src/game/menu/menu_main.c`) calls `loading_screen_show` (the LOAD02
  picture under a dark quad), `loading_screen_end`, then the page's reads. `menu_equip_info_run`
  (`src/game/menu/equip_info.c`) instead starts with `ResetGraph(1)` and `fade_screen_to_black` (16 `VSync(0)`
  frames), then its reads.
- **Closing**: all four close paths end in `menu_reload_assets` (`menu_main.c`): the loading picture, the menu
  messages, `area_reload_images`, the four equipment models and two spells, then `loading_screen_end`.
- **The EQUIP page's close**: `menu_equip_close` (`src/game/menu/equip_open.c`) shows the loading picture only when
  a hand, reserve or magic slot now holds something other than when the page opened (and not nothing), then
  reloads the changed models and spells and calls `loading_screen_end`.
- **The waits**: `cd_read_sectors` (`src/game/cd/cd_file.c`) waits 4 vblanks before every read, so the creature
  book's opening (about 20 reads) takes more than a second; the loading screen's own `loading_screen_step` draws a
  frame during each CD wait.

### What the port does

The decomp carries `KF_PORT_HOOK(menu_load)` at the start of `menu_show_loading_screen`, `menu_reload_assets` and
`menu_equip_info_run`, and in `menu_equip_close` just before its loading picture (retail expands it to nothing; `include/kf/lib/port_hook.h`). `port_hook_menu_load`
(`port/platform/controls.c`) starts a window in `port/sdk/menu_load.c`, which ends once the new page (or the pause menu, after a close) is on the display. While the window is open, `platform_vblank`
(`port/platform/platform_sdl.c`) shows no picture, does not dump one, and does not pace the vblank to real time:
the load's vblanks pass as fast as the CPU runs them, and the first picture afterwards is the new page's first.

The game itself is not changed: it runs every vblank of every load, exactly as it does with the setting off
(only the host hides the pictures and drops the wait). The end is found on the host side, in display flips: after the
menu screen's hook (`port_hook_menu_screen`) the load hides until the second `PutDispEnv` (`port/sdk/gpu.c`). The
game flips the display before it draws a frame (`gfx_flip`, then `gfx_draw_ot`), and the display shows the picture
that was newest at the flip, so the screen's first flip still shows the load's last picture and its second shows
the screen's first. Counting flips rather than vblanks holds whatever a menu frame waits: one vblank with the menu
mouse on, the tick's 2 to 5 with it off.
A load with no screen after it is dropped after 600 vblanks (10 seconds), so a missed end cannot leave the game
hidden. The window is host state: it is not in a save state, and a program start, a state load and a quick load
drop any load in progress.

**The sound of a load.** The menu's selection sound (VAB 0, tone 12; tone 13 when a page closes) reaches the SPU on
the load's first vblank and lasts about 1.5 s with its reverb tail; the load's own code never keys a
voice on or off (`--spu-trace`: no event between the selection's key-on and the page's first sound). On the PS1
it plays out over the loading picture. Here the load's 26 to 96 vblanks (ARRANGE ITEMS' opening 26, CREATURE
BOOK's 30, EQUIP INFO's 40, every closing 96) run in a few milliseconds, so their sound is made at once.
`audio_device_vblank` used to send it to the device as usual: the device queue passed its 250 ms limit after
about 12 vblanks and the rest of the load's sound was dropped (the sound cut off about halfway, 200 ms into it),
and the queue stayed at 250 ms afterwards (every later sound a quarter second late, so the next load dropped
nearly all of its sound). Now `host_vblank` (`port/platform/savestate.c`) passes `menu_load_hiding` to
`audio_device_vblank`, and a hidden vblank's samples are summed into a mix buffer of the sound still to play
(`port/audio/rate.c`, `audio_feed_vblank`; docs/AUDIO.md, "Clocks"): a load's hidden vblank k at k vblanks from
the play position at the load's start, so the load is heard as if it had been paced. The device is kept at its
50 ms target from it during the load, and after the load it plays out in real time, mixed under the new page's
sound. The selection sound plays whole and nothing is later than with the setting off, also when loads follow
each other closely: a page closed and the next opened while the close's sound still plays (its 96-vblank load
keeps 1.6 s) overlap, as they would on the PS1 if its loads were that short. (A first version kept the sound in a
queue: each load's sound waited behind the last one's 1.6 s, and the owner heard each opening's sound at the
page's close.) Where the load is shorter than the sound (the openings),
the sound's later part, which the game has made by the load's end, plays under the kept part, so its reverb tail
(-40 dBFS and below by then) ends about the load's length early; a closing's load outlasts its sound and the
sound plays exactly as with the setting off. The game's sound (`--dump-audio`) is the same either way.

The setting is off for a replay of retail: `--input` or `--timing` turns it off. `tools/state-compare/run_case.sh`
also passes `--fast-menu-loads 0`, so its frame dumps keep retail's loading pictures. Headless it defaults to 0
(the tests, timed as retail) unless `--fast-menu-loads 1` is given; a session with a window reads the setting, 1
when settings.ini does not name it. The PS1 look (`ps1_look`) does not turn it off: it is about loading, not the
picture.

EQUIP INFO draws while its 20 item pictures are still coming, so its first picture does not end the hiding: its first
complete one does (`st_menu_mouse_loading`, `game/st_menu_mouse.c`).

**The reads inside a page** (scrolling the creature book or the arrange icons, an entry of the book, stepping through EQUIP
INFO's list) show no loading picture on the PS1: the page stands still, 4 vblanks and more a read (a row of the book: 20).
They are hidden loads too: `cd_read_sectors` calls `port_hook_disc_read` (`game/st_menu_reads.c`), which starts one when such
a page drew in the last 10 vblanks. A held button's repeat counts vblanks, so it stands still while a load is hidden
(`st_menu_pad_read`); otherwise a held direction would run through a list. A tick of play ends any load still hidden.

Not covered (unchanged): area changes. ARRANGE ITEMS' list reads an item's picture in the background, without stopping.

### Tests

`menu_reads` (disc): the creature book scrolled, by a tap and held. `st_menu_load_test` (`ctest -R menu_load`): the window starts only at `menu_load_begin`, ends only at the second
display flip after a screen's hook (with a menu frame of 1, 4 and 5 vblanks), hides nothing when disabled, and drops a load at 600 vblanks; `reset` ends one. `st_audio_test` replays a hidden load of 26, 40 and 96 vblanks
with a simulated device: the old feed cuts the sound's loud part and leaves the next sound about 230 ms late; the
mix buffer plays the loud part whole, with the game's energy, and the next page's sound is heard within the
device's 50 ms. A sequence (open 26, 20 paced, close 96, 20 paced, open 40, 20 paced, close 96) starts every sound
42 to 48 ms after its key-on and plays its loud part whole (the old feed: up to 940 ms late, cut to 17 ms).

With the disc, headless: open and close each page (ARRANGE ITEMS with and without R1, CREATURE BOOK, EQUIP INFO, EQUIP)
with `--fast-menu-loads 1 --realtime --interpolate 0 --dump-pictures DIR --dump-pictures-at A:B`. The pictures
between the pause menu and each page, and back, are the pause menu and then the page (and back): no "Now
Loading" picture and no darkening fade. The same run with `--fast-menu-loads 0` shows the loading picture and
the equip info's fade. The two runs also save the same states at the same vblanks (`st_state_tool same` says the
game is the same; only host stack bytes differ).

## Cheats

| F1 > Cheats ([F1_MENU.md](F1_MENU.md), "Cheats") | Command line |
| --- | --- |
| Player: Invincible | `--invincible` |
| Player: Enemies Ignore You | `--enemies-ignore` |
| Player: Infinite MP | `--infinite-mp` |
| Player: Move Speed | `--move-speed 25..200` |
| Filming: Film Mode, Hide HUD, Hide Hands, Freeze World | `--film-mode`, `--hide-hud`, `--hide-hands`, `--freeze-world` |
| Filming: Slow Motion | `--slow-motion 25..100` |
| Teleport: Area, Place, Teleport | `--teleport` ([SAVE_STATES.md](SAVE_STATES.md), "The teleport") |
| Give: All Equipment, All Items, Max Stats, Repair Equipment, Restore HP and MP, Give Everything | `--give equipment,items,stats,repair,restore` or `all` |

They bring KF4 holyland's Cheats page to this game. The Player and Filming cheats are off at every start: nothing
saves them, in settings.ini, a save or a save state. With every cheat off the game is as without them. What Give and
the teleport do is in the game's own data, so a save made afterwards keeps it.

Code: `port/include/port/cheats.h`, `port/platform/cheats.c` (the switches, requests and options), `game/st_cheats.c`
(the work), `port/ui/player_rows.cpp` (the rows).

### Invincible

Where the game takes HP or kills (decomp names), and what becomes of it:

| The game | With Invincible |
| --- | --- |
| `player_hit` (creatures, effects, traps, spikes, burning floors), `player_hit_in_radius` -> `player_take_damage` | the hit lands (the flash, the push, the shield's and armour's wear, the ailment) and HP are put back |
| `player_add_hp` below 0: poison, curses, acid, carrying too much | nothing taken |
| `effect_update`, kinds 243 to 245 (draining HP) | HP put back |
| `player_check_fall_death`: 1152 units a frame with no floor near | the fall goes on until it lands; after 60 frames without landing, back to the ground last stood on |
| area 6's frame hook: `player_kill` on block 68 (the spike pit) | back to the ground last stood on |

No other code lowers HP or calls `player_kill`, but a shop's repair, whose price is HP: the player's choice, still
paid. No scene of the game depends on the player dying. A curse or slowness still lowers maximum HP, and HP with it when
they are over it. MP are used and drained as ever.

The decomp is compiled unedited: `CMakeLists.txt` (`ST_SOURCE_PORT_RENAMES`) compiles the six functions above as
`st_<name>` in the source that defines each, and `game/st_cheats.c` defines the plain names, which every other
source's calls (the areas' too) reach. With the cheat off each only calls the game's.

### Enemies Ignore You

A creature notices in `creature_choose_action`, reached from the area's `creature_pick_move` and
`creature_step_script` handlers (some areas have their own): by the player's distance against its type's alert and near
ranges, or by its hurt script. `game/st_overlay.c` puts `st_cheats_creature` in front of both handlers; for their length
the player is out of every range and the creature not alerted, and then everything is put back. It keeps its default
actions (wandering, standing), hit or not. A dormant creature still wakes when hit, or it could not be killed. Creatures
that talk are left alone, since they turn to face the player. Shots already in the air still hit.

### Infinite MP and Move Speed

MP are filled at each frame hook, so a spell still needs its MP at once and has them back before the next. Move Speed
scales `viewer.walk_speed_max` where the mods' pace does (`game/st_player_moves.c`), the two together to 200% at most:
the longest step the game's walls stop.

### Filming

- **Hide HUD** leaves the HUD's records out of the picture (`port/render/render_2d.c`), and the port's own minimap,
  notices and FPS counter. The game's texts, menus and fades stay. In a free flight notices show, since
  they answer the keys pressed there. **Hide Hands** leaves out the hands' models. The native renderer's; display only.
- **Freeze World**: the main loop's `objects_update`, `creatures_update`, `ground_items_update` and `effects_run` do not
  run (`CMakeLists.txt`, `--wrap`). Moving textures (lava, water) go on. Not held: a scene under way, and the frame after a warp. An
  area change, a teleport or a load ends it.
- **Slow Motion** lengthens the ticks, as Game Speed does (the two multiply, 25% at the least): the pictures between
  them are still drawn at the display's rate. The camera, its path and the music keep their own time.

### Give

Taken at the area's frame hook, in play (not in a menu, shop, scene or load): pressed in the menu, they are applied
when play resumes, with a message.

- **All Equipment**: one of each of the 265 pieces not held yet (weapons, armor, shields, rings, bracelets, amulets;
  ids 0 to 265 but the unused 70), at full durability, through `item_add`. The Equip page's lists have exactly that
  much room; a list that is full gets no more. They are not marked as found (`collected_bits`, `items_found`), so the
  world still holds them.
- **All Items**: the 17 usable kinds (cunes, TORCH, LAMP, SACRED FEATHER, the potions and cures, wards and boosts,
  DORADO'S ASHES) up to 99 each, where `item_add` stops. Left out: the keys (272 to 280, 303, 305), the items only an
  area's script uses (297 to 301, 304) and the soul pods, whose points Max Stats covers.
- **Max Stats**: the 14 attributes to 999, the most the soul pods' page gives. Maximum HP and MP come from them
  (10989 each). The soul points' total is kept to four digits (9999), as the status menu and the save's title show it.
- **Repair Equipment**: full durability for all equipment held (durability is kept for each kind, not each piece).
- **Restore HP and MP**: both filled, poison, paralysis, darkness, slowness and curse cured.

KF4's Spell Level and All Spells have no meaning here: Shadow Tower has no learned spells or spell levels. Its 18
spells come from the rings worn, which All Equipment gives. Max Magic became Max Stats, since HP and MP both come from
the attributes.

### Tests

`ctest -R filming_` (`cmake/filming_check.cmake`, with the disc): the filming cheats, Infinite MP, Move Speed, the camera
path and Land Here. `ctest -R cheat_` (`cmake/cheats_check.cmake`, with the disc), each with control runs without the cheat:
`cheat_invincible` (a hit, an HP loss, the drain, poison, a 40000-unit fall, area 6's spike pit, area 3's attacking
creature: each costs HP or kills without it), `cheat_ignore` (a wounded creature of area 4 comes and attacks without
it and stays with it; area 3's kills the player without it), `cheat_give` (each request, what the inventory then holds
against the Equip page's lists). `player_menu_cheats_use` (`tools/kbm/player_menu_cheats_use.txt`) uses the menu's rows.

`--cheat-test STEP[,...]` (tests only) takes steps in play, in order, each at or after its vblank:
`V:invincible:0|1`, `V:ignore:0|1`, `V:mp:0|1`, `V:freeze:0|1`, `V:cast:MAGIC` (the right hand casts it), `V:give:NAME`, `V:hp:N`, `V:hit:DAMAGE:EFFECT` (`player_hit`), `V:hurt:N`
(`player_add_hp` of -N), `V:lift:N` (N units up), `V:drain:KIND`, `V:object:N` (the player put on table B entry N),
`V:wound:ENTRY` (a creature hit), `V:wear` (equipment worn to 1), `V:log:N` (the player and creatures every N frames)
and `V:report`.

## The Void's hall

Always on, no switch: without these fixes the game cannot be finished.

The last hall of the Void (area 30) is one stretch of corridor walked forever. The demon king comes only after
the armored knight and the lizard it turns into are beaten and the player has walked far enough forward. Two things
could stop that:

- **A quick save made in the hall** (a port feature: the PS1 has no save point in the Void) loaded from its save
  image left the hall empty for good. The king never came, and nothing could set the hall up again, because the
  player was already past the square that does it. Now loading the area with the player in the hall rebuilds it.
  If the knight and the lizard are both beaten, the hall is as it was after the lizard: two hall lengths forward
  bring the king. If either is not beaten, the hall starts over from its square: the knight wakes again (a beaten
  knight too, since the lizard comes only from the knight's death).
- **Walking the wrong way** (a retail trap). The game counts hall lengths, forward +1 and back -1, with no floor,
  and the king comes at exactly 3. A player who walked back after the lizard's speech had to walk every length
  back again before the king could come, with nothing to say so (one player reached -28). Now the count does not
  fall below 0, so however far you wander, turning round takes at most 3 hall lengths.

### What the game does (decomp names)

`src/maps/302_void/`, the overlay's words static in its `header.c`:

- `map_update_events` (`map.c`): past z 288768 the player and every creature move back 24576 and the hall word
  (`fdat_801ee470`) goes up by 1; below z 264192 they move forward 24576 and it goes down by 1. Until the lizard
  (table A entry 3) is beaten (`fdat_801ee478` 0xff, after its fade and talk 1) the word is held at 1 at most. At
  exactly 3 the king (entry 5) is let in (`map_set_block_zones(2)`, `spawn_chance` 100). He talks once the
  player is past z 266240.
- Table B entry 9's square (`map_warp_player`, `step_creature.c`): the player put in the hall facing +z, the word
  1 (0 the same frame: the arrival, z 262144, is below the hall), the knight (entry 0) woken. The knight's death
  runs `map_transform_creature`, which brings the lizard and leaves `fdat_801ee474` 0xff.
- `map_restore_progress` (`map.c`), the area's loaded hook, after `area_restore_snapshot` has set the creatures
  killed there GONE: zeroes the knight's and the lizard's words, while the hall word starts over at 0 with the
  overlay's `.bss`. A quick save image's load (docs/SAVE_STATES.md) loads the area as the card load does, so it
  runs. The lizard is GONE but has the file's hp, never 0, so it is never seen beaten.

### What the port does

The decomp's `KF_PORT_HOOK(void_hall_loaded, &hall, &knight_scene, &lizard_beaten)` ends `map_restore_progress`,
and `KF_PORT_HOOK(void_hall_back, &hall)` follows the hall's forward move in `map_update_events` (retail expands
both to nothing; `include/kf/lib/port_hook.h`). `game/st_void_hall.c`:

1. `void_hall_loaded`, with the player in the hall (z 264192..288768 within 8192 of the arrival's x 284672 and
   y 260544; the way to the square runs beside it at x 262144): with the knight and the lizard both GONE, sets
   their words to 0xff and the hall word to 1; otherwise moves the player onto the square (x and z of table B
   entry 9), which `map_update_events` takes on the next frame. Elsewhere it does nothing, so entering the area
   as the PS1 does is unchanged.
2. `void_hall_back`: a hall word below 0 becomes 0.

An exact quick state (same build) restores the overlay's words with the rest of memory and needs neither.

### The door to the hall

The door (table B entry 0) and the six bosses' orbs (entries 1..6) stand at the end of the way to the hall. A
player on the PS1 found a black doorway with one orb and no door, and could not go on
(https://noahsbarks.com/guide/shadow-tower-softlock/). Counting the door and the other five orbs removed in the save
(`game_progress.objects_removed`, `area_restore_snapshot`'s type 0xffff) gives the same picture and the same dead
end. How that save came to be so is not known: beating Desire last, as that player did, does not do it here.

Nothing in the game removes these seven, so `void_hall_loaded` puts back any that the save counts removed
(`restore_door`), on every load of the area. The next save then has them right.

### A speech while the model loads

A creature about to speak waits for its model (`creature_finish_fade_in`). On the PS1 the CD's interrupts load it
meanwhile; here nothing did, and the game hung. Turning back just as the demon king was let in did it. Now each
pass of the wait with no model lets one vertical blank pass (`KF_PORT_HOOK(creature_model_wait, file)`,
`port/sdk/etc.c`). Closing ARRANGE ITEMS waits for the CD in the same way (`menu_arrange_list_close`,
`KF_BUSY_WAIT`).

### Tests

`ctest -R void_hall` (`cmake/void_hall_check.cmake`, with the disc): a new game warped (`--auto-key-test`, the
game's own `player_warp`, which loads the area as the image's load does) into the hall. With the knight and lizard
counted killed first (`V:gone:30:0`, `V:gone:30:3`), the hall is rebuilt (hall word 1), and walking back over the
hall's end twice holds the word at 0. With neither killed the player ends on the square. Headless with a quick save
made in the hall after the lizard (the image path, `--quick-image-only`), walking forward brought the king at the
second hall length; walking back first, the word stayed at 0, and three lengths forward brought him.

The same test also loads the area with the door and five orbs counted removed (`V:removed:30:N`, with the bosses'
flags set by `V:flag:N`): they are put back, the door opens and the player walks into the hall. And it turns back as
the king is let in, which hung before.

## Item Categories

F1 > Interface > Item Categories (`item_categories`, `--item-categories`, off in every preset), after Holyland's: USE ITEM
lists the kinds of items the player has first, with how many different ones, then the chosen one's items on the game's
own page. Back returns to the categories, the cursor where it was; an item used closes the menu, as always. A category
with nothing in it is not listed.

| Category | Items |
| --- | --- |
| Recovery | the two potions, ANTI-VENOM, ANTI-PARALYTIC, DIVINE SYMBOL, DORADO'S ASHES |
| Support | EVIL EYE to SPIRIT BOOK (290 to 296): what lasts for a time |
| Tools | TORCH, LAMP, SACRED FEATHER |
| Keys | the nine keys, SPIRIT KEY, FLAMING KEY |
| Other | the Soul Pods, SEALED SWORD STONE, YOUNG DRAGON GEM, PITCHER OF NADYA, BLUE CRYSTAL |

A mod's item goes with the disc's item it is a copy of. Potions First orders the items inside a category.

What is in which is `port/menu/item_categories.c`; the list is `game/st_item_categories.c`, which has the
`menu_use_item_run` the pause menu calls (the game's is built as `menu_use_item_page_run`). It reads nothing from the
disc. Tests: `st_item_categories_test`, `item_categories`, `item_categories_mouse`.

## Merged Equipment

F1 > Interface > Merged Equipment (`merged_equipment`, `--merged-equipment`, off in every preset): EQUIP and EQUIP INFO are
one screen, EQUIP INFO's, with a page more. EQUIP opens it on the gear page, EQUIP INFO on the stats.

- **Moving.** On every page up and down walk the slots, round the ends, and left and right (or L1 / R1) turn the page: gear,
  stats, attributes, as the arrows at its sides say.
- **Gear page.** Every slot by name beside the figure: the hands, the armour, the jewels, the quick items. The box on the
  figure and the one in the list are the same cursor. Both glide to the next slot in an eighth of a second, taking its size
  on the way, as Lunacid's does, and leave ghosts that fade in under half a second
  (`port/include/port/menu_glide.h`). 16 of the 20 rows show, and a small arrow says there are more. A name
  in red has a durability under 4. At the foot, the durability of what is under the cursor and the weight worn against what
  can be carried.
- **Choosing.** Confirm on a slot lists what fits it, with durability, NO EQUIP last and what is worn now in yellow; the
  picture and the words stay on the left. Under the list, the 14 attributes with the item worn, each with how much more or
  less that is (with TRIANGLE held, the item's own figures), and the weight. L1 / R1 show the other pages meanwhile. Back, or
  the item worn, returns to the page before.
- **Quick presses count.** The game drops what is pressed while it loads an item's picture. The list's cursor is the page's
  own: it moves at once, the picture loads when it rests (8 vblanks), and a confirm on the way takes the row it is on. With
  Instant Menus on nothing has to rest: opening a list, a step in it and wearing an item load unseen and take no time.
- **At 240 lines.** The words are in the 320-wide pages' font, an art pixel to a HUD pixel ([ON_SCREEN.md](ON_SCREEN.md)); a
  name too long for its row ends in two dots, and passes by under the cursor. The page needs the native renderer. The lines on
  an item (under its picture) are the disc's own pictures.
- **A ring's magic** is the game's grid, the slots beside it.
- **Widescreen.** The page has the whole picture, not the 4:3 box: the figure at its left edge and the page out to the right
  one, up to 21:9 (a wider picture has it in the middle). From 16:10 the slots' rows show durability, from 16:9 the slots and
  the attributes have their full names. It follows the window (`render_page_columns`, `render_rec_wide_page`).

The loop, its lists and every rule of what goes with what are the game's (`menu_equip_info_run`).
`game/st_merged_equip.c` has the three functions round it (`menu_equip_run`, `menu_equip_info_run`, `menu_equip_info_draw`; the
game's are built as `menu_equip_slots_run`, `menu_equip_info_page_run`, `menu_equip_info_page_draw`): it draws the page and
gives the loop the buttons it knows. The rows and the moves are `port/menu/merged_equip.c`. Tests: `st_merged_equip_test`,
`merged_equip`, `merged_equip_mouse`, `merged_equip_taps`, `merged_equip_off`.
