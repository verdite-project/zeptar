# Gameplay conveniences

Changes to how the game plays, each with a switch. They are not part of the PS1 look (`ps1_look` only changes
the picture) and work with either renderer, except the blackout's, which only changes the picture (native, modern). The state
comparison with PCSX-Redux turns off those that change the game (`tools/state-compare/run_case.sh` passes
`--auto-key 0 --tick-rate 20`), since retail has none of them.

Fixes that keep the game from getting stuck have no switch: they are always on (the last section, "The Void's
hall").

## Tick rate

`tick_rate` in settings.ini, the F1 menu's Gameplay tab "Tick Rate", `--tick-rate 12|15|20|30`. **15 by default**,
as Verdite1 (its `gameplay.tick_rate`).

The game ticks once a main-loop frame, and `gfx_flip` (src/game/gfx/display.c) ends each frame with `VSync(3)`:
at least 3 vblanks, so at most 20 ticks a second. That is a ceiling, not a rate: on the PS1 a frame that took
longer than 50 ms to build waited for the next vblank after it, and the game fell to 15 or 12 wherever a scene was
heavy. The port's frames never miss, so it would always run at 20. 15 stands for a typical rate on the console
(not measured). The game counts ticks, not time (`world_state.frame_rate` is measured and never used to scale
movement), so the rate is the game's speed: at 15 walking, turning, enemies, animation and timers run at three
quarters of 20's speed, in the menus too (whose loops draw every vblank with the menu mouse on, docs/CONTROLS.md
"Menu frames", their blink still at the tick rate). The music and movies keep their tempo (they run on the vblank). The
interpolated pictures between ticks measure the real interval (docs/M2_HIGHFPS.md), so they follow any rate.

How: the port's `VSync` (port/sdk/etc.c) waits the setting's whole vblanks of the 60 Hz clock (5, 4, 3 or 2)
where ST.EXE asks for 3. Nothing in the decomp changes; the front end, the ending's movie and versus mode keep
their own waits. A headless run (the tests, timed as retail) keeps the PS1's 20 unless `--tick-rate` is given;
a session with a window reads the setting, 15 when settings.ini does not name it. The PS1 look does not change
it: it is gameplay, not the picture.

Test: `tick_rate_15` (with the disc): headless at 15, the game's frames in play are 4 vblanks apart (245, 249,
253), and none falls between.

## Unlock with keys you carry

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `auto_key` (settings.ini) | `--auto-key 0\|1` | Gameplay, "Unlock With Keys You Carry" | 1 (on) |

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
item, 65535 for none, its model loaded with `player_load_equipment_model`: the swap keys' test, docs/CONTROLS.md).

## No blackout between areas

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `skip_area_blackout` (settings.ini) | `--skip-area-blackout 0\|1` | Gameplay, "No Blackout Between Areas" | 1 (on) |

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

## No loading screens in the pause menu

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `fast_menu_loads` (settings.ini) | `--fast-menu-loads 0\|1` | Gameplay, "No Loading Screens In Menus" | 1 with a window; 0 headless unless given |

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
mouse on, the tick rate's 2 to 5 with it off.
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

Not covered (unchanged): area changes, and the hitches inside a page
(turning a creature book page, scrolling the arrange icons, changing the equip info's list). Those in-page reads
show no loading picture; the page just stops for 4 vblanks a read, so the right fix there is a different one.

### Tests

`st_menu_load_test` (`ctest -R menu_load`): the window starts only at `menu_load_begin`, ends only at the second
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

### Tests

`ctest -R void_hall` (`cmake/void_hall_check.cmake`, with the disc): a new game warped (`--auto-key-test`, the
game's own `player_warp`, which loads the area as the image's load does) into the hall. With the knight and lizard
counted killed first (`V:gone:30:0`, `V:gone:30:3`), the hall is rebuilt (hall word 1), and walking back over the
hall's end twice holds the word at 0. With neither killed the player ends on the square. Headless with a quick save
made in the hall after the lizard (the image path, `--quick-image-only`), walking forward brought the king at the
second hall length; walking back first, the word stayed at 0, and three lengths forward brought him.
