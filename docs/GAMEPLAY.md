# Gameplay conveniences

Changes to how the game plays, each with a switch. They are not part of the PS1 look (`ps1_look` only changes
the picture) and work with either renderer. The state comparison with PCSX-Redux turns them off
(`tools/state-compare/run_case.sh` passes `--auto-key 0 --tick-rate 20`), since retail has none of them.

## Tick rate

`tick_rate` in settings.ini, the F1 menu's Gameplay tab "Tick Rate", `--tick-rate 12|15|20|30`. **15 by default**,
as Verdite1 (its `gameplay.tick_rate`).

The game ticks once a main-loop frame, and `gfx_flip` (src/game/gfx/display.c) ends each frame with `VSync(3)`:
at least 3 vblanks, so at most 20 ticks a second. That is a ceiling, not a rate: on the PS1 a frame that took
longer than 50 ms to build waited for the next vblank after it, and the game fell to 15 or 12 wherever a scene was
heavy. The port's frames never miss, so it would always run at 20. 15 stands for a typical rate on the console
(not measured). The game counts ticks, not time (`world_state.frame_rate` is measured and never used to scale
movement), so the rate is the game's speed: at 15 walking, turning, enemies, animation and timers run at three
quarters of 20's speed, in the menus too. The music and movies keep their tempo (they run on the vblank). The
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
