# Controls

The keyboard, the mouse and a controller play Shadow Tower as pad 1 through one binding table that
`settings.ini`'s `[controls]` section keeps. The mouse turns and looks. A small API lets a settings menu (the F1
menu's Controls tab) list, rebind and save all of it.

| File | What |
| --- | --- |
| `port/include/port/controls.h` | The API: actions, bindings, mouse settings, save, listen, block; the platform, renderer and game-side entry points |
| `port/include/port/control_schemes.h`, `port/platform/control_schemes.c` | The keys' and controller layouts' default bindings, the contexts and which actions clash; `st_control_schemes_test` |
| `port/platform/controls.c` | The binding table, `[controls]`, SDL events to pad bits, mouse capture, mouse look's accumulator, the lead (SDL3 builds; stubs in `platform_none.c`) |
| `port/platform/controls_menu.c` | What a menu action presses on each of the game's screens; the fixed menu keys |
| `port/platform/controls_synth.c` | `--kbm-events` |
| `game/st_quick_items.c` | The quick item selector (section 1) |
| `port/sdk/intro_skip.c`, `game/st_title.c` | Back and Confirm in the movies and at the title |
| `game/st_controls.c` | Game side: the `player_update_look` hook (mouse look), the game's button assignment, `pad_state.held`, menu open (`lighting.paused == 1`), `--kbm-log` |
| `game/render/st_render_world.c` | `port_controls_camera_captured()` as the tick's camera is recorded (the lead's bookkeeping) |
| `port/render/render.c`, `render_interp.c` | The mouse lead on the interpolated camera (`render_camera_turn`) |
| decomp `src/game/player/player_motion.c` | `KF_PORT_HOOK(player_update_look)`, retail-empty (decomp PR #32) |
| decomp `src/game/menu/options.c`, `creature_book_draw.c` | `KF_PORT_HOOK(menu_page_flip)`, retail-empty: the two-page screens (decomp branch `acranon/port-hooks-menu-pages`) |
| `port/include/port/sticks.h`, `port/platform/sticks.c` | A controller's analog sticks (section 5): the deadzones, curves and speeds, arithmetic alone; `st_sticks_test` |
| decomp `src/game/player/player_motion.c` | `KF_PORT_HOOK(player_turn_speed)`, `(player_look_speed)`, `(player_walk_velocity)`, retail-empty: where the sticks set a speed (`game/st_controls.c`; decomp branch `acranon/port-hooks-sticks`) |
| `port/ui/menu_controls.cpp` | The F1 menu's Controls tab: rebinding, keys bound to two actions highlighted |
| `game/st_menu_mouse.c` | The mouse in menus, game side: each screen's entries, cursor, steps and wheel (section 4) |
| decomp `src/game/menu/*_draw.c`, `src/game/save/card_screen_draw.c` | `KF_PORT_HOOK(menu_screen, PORT_MENU_*)`, retail-empty: the screen being drawn (decomp PR #36, branch `acranon/port-hooks-menu-mouse`) |
| `port/render/render_pipeline.c`, `render.c` | `render_map_point`, `render_window_to_screen`: a window point in the menu's screen coordinates |

## 1. Default controls

The player binds what the game does, not the PS1 pad's buttons (since 2026-12-19): Right-Hand Magic, Swap Left Hand, Next
Quick Item, Back. No PS1 button is named where a player reads; the PS1's buttons are only in this document and in the code.

**Contexts** (`port_action_context`). A press is read by where it comes:

- **In play**: the player is walking. `player_update_look` ran in the last 9 vblanks and no menu or pause screen is open.
- **In menus**: everything else. The game's menus, messages, the pause screen, the title, the movies, door scenes.
- **System**: the port's own keys (quick save, full screen, ...), which work in both.
- **In versus mode's fights**: each player's own.

So one key may do one thing in play and another in menus (E interacts, and confirms), and that is no clash. Two actions of
one context on a key are one, as is a system action beside any other (`port_actions_clash`); Key Bindings marks those red.

**Keys and layouts** (after Holyland's, since 2026-12-28). The first two of an action's four slots are keys and mouse
buttons, the last two controller buttons (`port/platform/control_schemes.c`). The keyboard, the mouse and a controller all
work at once.

- **The keys** are one set. The mouse turns, looks and has the hands; E interacts, as in the other Verdite ports (team
  poll, 2026-12-13). What the mouse does has a key too, for playing without one: Space and Left Ctrl are the hands, Z and C
  the quick items, the arrows turn, I and K look.
- **Controller Layout** (`controller_layout`) picks the controller's buttons:
  - **Original** (`classic`; the Original and Balanced presets'): the PS1 pad as it was, its two-press combinations included
    (below).
  - **Modern** (`souls`, the default; the Modern preset's): the hands on the bumpers, magic on the triggers, quick items on
    the D-pad.
  - **Modern (Triggers)** (`souls_triggers`): the hands on the triggers, magic on the bumpers, the rest as Modern.
- **Japanese Controls** (`japanese_controls`; off by default on either disc, and in no preset) has the Japanese release's
  Circle and Cross, whatever the layout: Circle confirms and examines, Cross goes back and has the quick items. A and B
  change places on `confirm`, `cancel`, `interact`, `quick_use` and `quick_items` (`port_japanese_swaps`) and in zeptar's own
  menus; a button the player put elsewhere stays. The game's own question where an item moves to pictures the buttons as
  they are now. The fights of versus mode and the flying camera keep their buttons: the two releases do not differ there.
- **Twin-Stick Controls** (`stick_controls`, section 5) is a switch of its own. Choosing a modern layout turns it on, as
  nothing else steps sideways or turns there; choosing Original leaves it as it is.

Changing the layout (F1 > Controls, the setup, a preset) puts that layout's buttons in the controller slots and saves them;
the keys stay.
Key Bindings > Reset to Defaults puts back every key, the layout's buttons and the mouse settings.

**Older files.** The settings file's words are older than the menu's names, so that every file still reads. `modern` was
Modern's word until 2026-12-26, with the hands on the triggers; such a file gets the buttons of now, unless one of the four was
changed by the player, when all stay. `twin_stick`, until 2026-12-28 a layout of Original's buttons with twin sticks, reads as
Original with Twin-Stick Controls on. There was a second set of keys too, Keyboard Only (Q and E turned, F interacted):
a file that has them keeps them, as every binding is in the file.

### In play

| Action (`[controls]` key) | Keyboard and Mouse | Modern | Modern (Triggers) | Original | Does |
| --- | --- | --- | --- | --- | --- |
| `forward` | W, Up | - | - | Pad dpup | walk forward (and the left stick) |
| `back` | S, Down | - | - | Pad dpdown | walk back |
| `strafe_left` | A | - | - | Pad leftshoulder | step left |
| `strafe_right` | D | - | - | Pad rightshoulder | step right |
| `turn_left` | Left | - | - | Pad dpleft | turn left (and the mouse, the right stick with twin sticks, the left without) |
| `turn_right` | Right | - | - | Pad dpright | turn right |
| `run` | Left Shift | Pad leftstick | Pad leftstick | Pad leftstick | held: run, with Run Button on ([GAMEPLAY.md](GAMEPLAY.md)); no row in Key Bindings, `settings.ini` alone changes it |
| `right_hand` | Mouse Left, Space | Pad rightshoulder | Pad righttrigger | Pad y | the right hand: attack |
| `left_hand` | Mouse Right, Left Ctrl | Pad leftshoulder | Pad lefttrigger | Pad x | the left hand: guard, a second weapon |
| `cast_right` | 1, Mouse X2 | Pad righttrigger | Pad rightshoulder | - | the right hand's magic, one press |
| `cast_left` | 2, Mouse X1 | Pad lefttrigger | Pad leftshoulder | - | the left hand's magic |
| `swap_right` | R | Pad y | Pad y | - | swap the right hand with its reserve |
| `swap_left` | T | Pad x | Pad x | - | swap the left hand with its reserve |
| `interact` | E, Mouse Middle | Pad a | Pad a | Pad a | examine, take, talk |
| `quick_next` | Wheel Down, C | Pad dpright | Pad dpright | - | select the next quick item ("Quick items" below) |
| `quick_previous` | Wheel Up, Z | Pad dpleft | Pad dpleft | - | select the one before |
| `quick_use` | Q | Pad b | Pad b | - | use the selected quick item |
| `quick_items` | - | - | - | Pad b | the PS1's own button for magic and quick items (Original) |
| `look_up` | PageUp, I | - | - | Pad lefttrigger | look up (and the mouse, the right stick) |
| `look_down` | PageDown, K | - | - | Pad righttrigger | look down |
| `look_center` | Home | Pad dpdown | Pad dpdown | - | level the view (Original: both triggers, as the PS1's L2 and R2) |
| `map` | M | Pad back | Pad back | - | the automap's full map, with the automap on ([AUTOMAP.md](AUTOMAP.md)) |
| `menu` | Escape, Tab | Pad start | Pad start | Pad back | the game's menu (the modern layouts: Start closes it too) |
| `pause` | P | - | - | Pad start | the pause screen |
| `cinematic_camera` | V | Pad misc1 | Pad misc1 | Pad misc1 | with the Cinematic Camera cheat on, start and end the flight ([F1_MENU.md](F1_MENU.md)) |
| `hide_hud` | H | - | - | - | with that cheat on, the HUD out of the picture and back |
| `freeze_world` | N | - | - | - | with that cheat on, the world held still and let go |
| `fly_up` | X | Pad rightshoulder | Pad rightshoulder | Pad y | rise, only while the camera flies |
| `fly_down` | Left Ctrl | Pad leftshoulder | Pad leftshoulder | Pad x | sink, only while the camera flies |
| `fly_fast` | Left Shift | Pad a | Pad a | Pad a | four times the speed, only while the camera flies |
| `zoom_in` | Wheel Up, ] | - | - | - | closer, only while the camera flies |
| `zoom_out` | Wheel Down, [ | - | - | - | wider, only while the camera flies |
| `camera_mark` | C | - | - | - | a mark of the camera path here, only while the camera flies |
| `camera_path` | Space | - | - | - | fly the camera path, or stop, only while the camera flies |
| `land_here` | G | - | - | - | put the player down here, only while the camera flies |

X and F do nothing in play (X rises in the flight).

### System, anywhere

| Action (`[controls]` key) | Keyboard and Mouse | Modern | Modern (Triggers) | Original | Does |
| --- | --- | --- | --- | --- | --- |
| `fast_forward` | `` ` `` | Pad rightstick | Pad rightstick | Pad rightstick | the game at 5 times its speed while held |
| `quick_save` | F2 | - | - | - | quick save ([SAVE_STATES.md](SAVE_STATES.md)) |
| `quick_load` | F4 | - | - | - | load the newest quick save |
| `teleport_next` | F9 | - | - | - | the next teleport target (with Shift the one before) |
| `teleport` | F10 | - | - | - | go there |
| `fullscreen` | F11 | - | - | - | full screen (Alt+Enter always does it too) |
| `release_mouse` | F8 | - | - | - | let the mouse go, or take it back |

F1 (and L3 with R3 on a controller) opens the options menu. It is fixed.

### In menus, messages, movies and at the title

| Action (`[controls]` key) | Keyboard and Mouse | Modern | Modern (Triggers) | Original | Does |
| --- | --- | --- | --- | --- | --- |
| `menu_up` | W, Up | Pad dpup | Pad dpup | Pad dpup | up (and the left stick) |
| `menu_down` | S, Down | Pad dpdown | Pad dpdown | Pad dpdown | down |
| `menu_left` | A, Left | Pad dpleft | Pad dpleft | Pad dpleft | left |
| `menu_right` | D, Right | Pad dpright | Pad dpright | Pad dpright | right |
| `confirm` | E, Space | Pad a | Pad a | Pad a | confirm (and Enter, Mouse Left) |
| `cancel` | Backspace, Tab | Pad b | Pad b | Pad b | Back (and Escape, Mouse Right) |
| `page_previous` | Z | Pad leftshoulder | Pad leftshoulder | Pad leftshoulder | the page before; a list by a page |
| `page_next` | C | Pad rightshoulder | Pad rightshoulder | Pad rightshoulder | the next page; a list by a page |
| `scroll_up` | PageUp | Pad lefttrigger | Pad lefttrigger | Pad lefttrigger | a list up by a page |
| `scroll_down` | PageDown | Pad righttrigger | Pad righttrigger | Pad righttrigger | a list down by a page |
| `details` | F | Pad y | Pad y | Pad y | Details / Switch View |
| `select_range` | Left Shift | Pad x | Pad x | Pad x | select a range in the arrange list |
| `tidy` | T | Pad back | Pad back | Pad back | close the gaps in the arrange list |
| `item_stats` | X | Pad x, Pad leftstick | Pad x, Pad leftstick | Pad x, Pad leftstick | the next page of figures on an item screen ([STATS.md](STATS.md)); on the arrange screens, where Pad x selects a range, Pad leftstick |

`item_stats` was `stats` until 2026-12-25, on F6. A file's own choice for it is kept; the old default F6 is not.

**Fixed.** In menus Enter and Mouse Left always confirm, and Escape and Mouse Right always go back, whatever they are
bound to (`controls_fixed_always`). The arrows, the D-pad and the A and B buttons do their usual thing in menus unless they
are bound to another menu action. So a player cannot lock themselves out. Escape and Enter do have their own action in play.

### In versus mode's fights

The same buttons with every layout. A controller button of player 2's is the second
controller's, so it is no clash that both players have the same (`port_actions_two_controllers`). Versus mode's menus take
the menus' actions above ("Versus mode" below).

| Action (`[controls]` key) | Keyboard and Mouse | Modern | Modern (Triggers) | Original | Does |
| --- | --- | --- | --- | --- | --- |
| `versus_1p_up` | W | Pad dpup | Pad dpup | Pad dpup | player 1: walk forward (2D Controls: up) |
| `versus_1p_down` | S | Pad dpdown | Pad dpdown | Pad dpdown | player 1: walk back (down) |
| `versus_1p_left` | A | Pad dpleft | Pad dpleft | Pad dpleft | player 1: turn left (left) |
| `versus_1p_right` | D | Pad dpright | Pad dpright | Pad dpright | player 1: turn right (right) |
| `versus_1p_attack` | F, I | Pad y | Pad y | Pad y | player 1: attack |
| `versus_1p_special` | R, U | Pad x | Pad x | Pad x | player 1: the special, with the gauge full |
| `versus_1p_guard` | Q, K | Pad b | Pad b | Pad b | player 1: held, guard; right after an attack or a special, change it to the second |
| `versus_1p_switch` | E, J | Pad a | Pad a | Pad a | player 1: right after an attack or a special, change it to the third |
| `versus_1p_face` | Space, L | Pad rightshoulder | Pad rightshoulder | Pad rightshoulder | player 1: held, turn to the opponent, twice as fast |
| `versus_1p_pause` | Tab, Escape | Pad start | Pad start | Pad start | player 1: the pause menu |
| `versus_2p_up` | Up | Pad dpup | Pad dpup | Pad dpup | player 2: walk forward (2D Controls: up) |
| `versus_2p_down` | Down | Pad dpdown | Pad dpdown | Pad dpdown | player 2: walk back (down) |
| `versus_2p_left` | Left | Pad dpleft | Pad dpleft | Pad dpleft | player 2: turn left (left) |
| `versus_2p_right` | Right | Pad dpright | Pad dpright | Pad dpright | player 2: turn right (right) |
| `versus_2p_attack` | Keypad 5, ; | Pad y | Pad y | Pad y | player 2: attack |
| `versus_2p_special` | Keypad 4, ' | Pad x | Pad x | Pad x | player 2: the special, with the gauge full |
| `versus_2p_guard` | Keypad 2, / | Pad b | Pad b | Pad b | player 2: held, guard; right after an attack or a special, change it to the second |
| `versus_2p_switch` | Keypad 1, . | Pad a | Pad a | Pad a | player 2: right after an attack or a special, change it to the third |
| `versus_2p_face` | Keypad 0, Right Shift | Pad rightshoulder | Pad rightshoulder | Pad rightshoulder | player 2: held, turn to the opponent, twice as fast |
| `versus_2p_pause` | Keypad Enter, Right Ctrl | Pad start | Pad start | Pad start | player 2: the pause menu |

`st_control_schemes_test` reads the tables above: each column is `control_schemes.c`'s, and no key is on two actions
that work at the same time.

### What each menu key does

Back, Confirm and the directions are the same on every screen. The rest press the PS1 button that does the job on the
screen shown (`controls_menu_bits` in `port/platform/controls_menu.c`, which asks `st_menu_mouse_query` for a list's page
buttons). Read off the decomp's loops (`src/game/menu`, `src/game/save`, `src/frontend`):

| Screen | Confirm | Back | Page, Scroll Page | Details / Switch View | Select Range | Tidy List |
| --- | --- | --- | --- | --- | --- |
| Main menu | CROSS: open the page. With Next Page held on ARRANGE ITEMS (R1 held): the icons instead of the list | CIRCLE: close | L1 / R1 | TRIANGLE: the area list | - | - |
| Area list | - | CIRCLE | L1 / R1: its two pages (left and right too) | - | - | - |
| Use item | CROSS: use | CIRCLE | LEFT / RIGHT: 5 rows | - | - | - |
| Soul Pod points | CROSS: one point | CIRCLE | - | - | - | - |
| Equip: slots, magic | CROSS | CIRCLE | R1 / R2: 5 rows | - | - | - |
| Equip: an item list | CROSS: equip | CIRCLE | - (left and right: one item) | - | - | - |
| Equip info | CROSS | CIRCLE | L1 / R1: its two pages | TRIANGLE held: the values | - | - |
| Arrange items, list | CROSS: pick up, put down | CIRCLE | L1 / L2 in the hand's list, R1 / R2 in the bag's: 11 rows | TRIANGLE: the details view | SQUARE: start, end a range | SELECT: close the gaps |
| Arrange items, icons | CROSS | CIRCLE | L1 / L2, R1 / R2: 5 rows | TRIANGLE: the details view | SQUARE held with UP / DOWN: pages | - |
| Creature book | CROSS: the entry | CIRCLE | R1 / R2: 3 rows | TRIANGLE: the entry | SQUARE held with UP / DOWN: pages | - |
| Creature's entry | - | CIRCLE | L1 / R1: its two pages (left and right too) | - | - | - |
| Options | CROSS | CIRCLE | - | - | - | - |
| Shops | CROSS | CIRCLE | - | - | - | - |
| Memory card, end game, game over | CROSS | CIRCLE | - | - | - | - |
| Pause screen | START | START | - | - | - | - |
| Messages | CROSS | CIRCLE | - | - | - | - |
| Item pick-up | CROSS: take | CIRCLE: leave it | - | - | - | - |
| Title: PRESS START | CROSS, given as START | - | - | - | - | - |
| Title: the menu | CROSS | nothing | - | - | - | - |
| Movies, logos, opening text, ending | skips | skips | - | - | - | - |

With Original a controller's buttons in menus are the PS1's own one by one (`controls_menu_ps1_bits`: the shoulders are L1 /
R1 and the triggers L2 / R2 everywhere), as a player of the PS1 version has them in the fingers.

### One press does one thing

- **Back always gets you out.** It backs out of a menu a page at a time, closes the main menu, the automap, the Load and
  Save screens and F1, leaves the pause screen (the PS1: START only) and skips the movies. With a controller Start skips
  the movies too, and the Pause key or Start leaves the pause screen.
- **A press ends where it acted.** When a menu or the pause screen opens or closes, what is held does nothing more until it
  is let go (`mode_changed`), so the Escape that closes a menu does not open the next. Movement is the exception: W held
  as a menu closes walks on. At a door, a message or a scene, a key held whose meaning differs on the two sides waits as
  well.
- **Skips.** The press that skips a movie is kept from what follows until it is let go (`port/sdk/intro_skip.c`), also
  across a change of program: it does not skip the next movie or choose at the title.
- **Start closes the menu it opened** (the modern layouts: the controller button of Game Menu, unless it is bound in menus too). From any
  page of the game's menu one press goes back to play: `controls_leave_bits` presses Back for the player, on each screen
  once it is drawn and only when the last Back was used, until the game goes on. It confirms and uses nothing. It stops
  where Back does not lead out (the PS1's card screens, a screen still there after four Backs) and as soon as the player
  presses something else. On the port's Load screen it backs out of that first. A save point's Save screen, a shop and the
  title keep what Start does there. On Original the menu's button is the PS1's SELECT, which tidies a list.
- **The title.** Confirm or Start opens PRESS START and does not choose NEW GAME with the same press. Back chooses
  nothing there.

### Quick items

On the PS1 CIRCLE opens a strip of five slots, and while it is open the hands' buttons choose and CROSS uses, so nobody can
attack. With the three quick item actions (`game/st_quick_items.c`):

- **Next and Previous** move the selection to the next slot that holds something, around the ends, with the cursor sound.
  The game's own strip shows for 2 seconds after the last step. With one item the strip shows and the selection
  stays; with none nothing happens.
- **Use** uses the selected item at once, strip showing or not, as the game does it: its effect, count, emptied slot,
  sounds and refusals. On an empty slot the game refuses and the strip shows.
- **Play goes on.** With the strip up the hands attack, Interact examines, and walking and looking go on.
- **Every wheel notch is one step**, however fast they come; a smooth wheel's small moves add up to notches.

How: the selection is the game's `viewer.quick_item_index`. The strip is the game's too: `world_render_frame` draws it when the
player's state is `VIEWER_STATE_QUICK_ITEM`, so the state is that only while a picture is drawn (`frame_open` to
`frame_drawn`). A use puts the state up at the end of one tick; in the next the game's own arm in `player_update` runs with
the event button as its only press, and puts the state back. The player's own presses are set aside for that tick and given back
after it. So a use comes one tick (50 ms) after the press. A use pressed while the player staggers or a door opens waits up to
half a second, then is dropped. None of it runs in an `--input` replay.

### The Original layout's combinations

| What | Original | Elsewhere |
| --- | --- | --- |
| Magic | B, then the hand's button | Right-Hand Magic, Left-Hand Magic |
| Swap a hand with its reserve | A, then the hand's button | Swap Right Hand, Swap Left Hand |
| Quick items | B opens, the hands' buttons choose, A uses, B closes | Next, Previous, Use Quick Item |
| Level the view | both triggers | Level View |
| The menu | Back, or B twice (the second within 40 vblanks) | Game Menu |

**While the cinematic camera flies** the game gets only the menu and the pause: walking, stepping, turning, looking and
the mouse move the camera, and every other key waits. So the actions that act only in flight (`fly_up` to `land_here`) may share a key with an action that
waits then (the hands, magic, the quick items, Interact), and Key Bindings marks such a pair as no clash. With the cheat off
none of the camera's actions does anything. Original has rise and sink on Y and
X, as its shoulders step, in the air too.

### The game's BUTTON page

The game's options page (pause menu, OPTIONS) has a BUTTON entry, its row 5, which opens the PS1's button
configuration (`menu_options_run`, mode 2: twelve actions on the pad's buttons, `pad_state.buttons`, kept in the
save). In normal play that page would be a second mapping under Key Bindings, so the port takes it over without a
change to the decomp:

- **The entry opens F1.** `port_controls_button_page` (`port/platform/controls.c`, called by `platform_pad_buttons`
  on pad 1's buttons each vblank) knows the options page is up from its `KF_PORT_HOOK(menu_screen, PORT_MENU_OPTIONS)`
  (drawn in the last 10 vblanks) and its cursor from `st_menu_mouse_query`. While the cursor is on BUTTON it takes
  CROSS out of what the game reads, so the game never enters its page; a new Confirm there (E, Enter, A, a
  click on the row) opens the player menu on Key Bindings, the focus on the first action's first controller slot
  (`menu_open_controller_bindings`, `player_menu::open_controller_bindings`). Back or F1 closes it and the game is
  where it was, on the options page with BUTTON lit.
- **No double presses.** What is held as the menu opens acts there only once pressed again (`block_held`, as the save
  screens), and what is held as it closes reaches the game only once let go (`menu_pad_filter`). CROSS held on
  BUTTON opens it once.
- **The game's assignment stays at its defaults.** Each vblank in ST.EXE the same function puts `pad_state.buttons`
  back to `pad_set_default_buttons`' (and the action mask) when they differ (`st_controls_default_buttons`), logged
  once a change: `[controls] the game's button configuration put back to its defaults`. So a save (or a save state)
  made after a player moved the buttons in the game's page loads with the PS1's defaults, and the bindings are the
  only mapping; the next save writes the defaults. The page cannot be reached, so nothing sets them again.
- **Replays keep the game's page.** With `--input`, `--timing` or `--state-out` (the PCSX-Redux comparisons, the
  state tests) nothing is taken over: CROSS reaches the game, BUTTON opens the PS1's page and its buttons stay as the
  game sets them, as `port_saves_active` leaves the memory card screen to the game.
- Test: `button_page` (`tools/kbm/button_page.txt`): the pause menu, OPTIONS, down to BUTTON, E: the log says the
  F1 menu opened on Key Bindings' controller slot and never `menu_button_config`; Escape closes it, the options page
  is still up on row 5, and a second E opens it again. `button_page_fallback`: with no player menu (headless, no
  `--ui-open`) the game's own page opens as on the PS1, and a button given there is put back at once.
- **No player menu.** Should the player menu not start, BUTTON opens the game's own page, but whatever it changes is
  put back to the defaults at once (above). Not set up yet (all twelve 0, before the game's start) counts as default.

- **The game's own button configuration.** In play, the game's actions press the button the game's assignment
  gives them (`pad_state.buttons`), which the port holds at the PS1's defaults (above); in a replay it is the game's.
- **Magic.** Retail casts a hand's spell with CIRCLE and then the hand's button within the combination window
  (`pad_read`, `PAD_COMBO_CAST_*`). `cast_right` and `cast_left` press CIRCLE first. They add the hand once the game
  has read CIRCLE (`pad_state.held`), and hold both while the key is down.
- **Swapping a hand with its reserve.** Retail swaps the right hand's item with the right reserve's (the left with
  the left) with CROSS (event) and then the hand's button within the combination window (`PAD_COMBO_SWAP_*`;
  `player_update_hands` calls `player_swap_hand_items` when no hand's action is under way and the reserve holds
  something). `swap_right` and `swap_left` press CROSS, add the hand once the game has read CROSS, and let both go
  once it has read the hand (a held hand would raise the shield). One press is one swap, carried through even
  when the key is let go first.
- **The combination window** (Original's, and the magic and swap keys'). `pad_read` pairs a press of a hand, CROSS or CIRCLE with the press before it if that
  came within `combo_window` (20) vblanks. Pressed inside a window an attack or an examine opened,
  CROSS or CIRCLE would close that window instead of starting a combination, and would examine or open the PS1's quick
  items. So the magic and swap keys wait for the window to close before their first press (a third of a second at
  most), and a swap also waits for the hands' action to end (a swing) and for the game to hold neither CROSS nor
  the hand, giving up after 90 vblanks (1.5 seconds). Press swap during an attack, and the swap comes when the
  swing is over.
- **Typed by hand, the combinations are those of a controller with the PS1's buttons alone** (`close_combo_window`). Interact and then a hand,
  however fast, examines and attacks on the keyboard, the mouse and the modern layouts, and never swaps; the same for the
  PS1's magic button bound to a key. The host knows which input each press came from: unless both are an Original
  controller's, or a magic or swap key's own, it closes the game's window (`st_controls_combo_close`) at the vblank after
  the first press, before the game reads the second. So an examine no longer waits a third of a second for a hand that may
  follow. A keyboard next to an Original controller changes nothing for either. In an `--input` replay the window is the
  game's.
- **Menus are found from the game's state.** Every screen that is not play gets the menu mapping, with no list of
  screens: a nested menu loop (the main menu and its pages, the pause screen, the memory card screens, game over,
  the end-game and save prompts) stops calling `player_update_look`, and so do the shops (`VIEWER_STATE_SHOP`),
  scripted scenes and warps (`VIEWER_STATE_SCRIPTED`), the pick-up view and the front end (another program). The
  main menu and the pause screen also set `lighting.paused` to 1, so they count as menus from their first frame.
- **Two-page screens.** The area list and a creature's entry in the creature book have two pages, flipped by L1 and R1, and
  read no LEFT or RIGHT; the arrow they draw points at the other page. There left and right press L1 and R1 instead. The
  screens are marked in the decomp by `KF_PORT_HOOK(menu_page_flip)` where their loop reads L1 and R1 (retail-empty). Not for
  Original's controller buttons, which stay the PS1's.
- **Menu actions in a scene.** With no menu screen up (a message, a door), only the directions, Confirm and Back press
  anything: the other buttons would be read as play goes on (SELECT opens the menu, TRIANGLE attacks).
- **Controllers.** Every button and both triggers go through the binding table (the PS1 pad's fixed map is gone). A trigger is
  pressed past 12000 of 32767 and let go below 8000. The left stick is the directions out of play; in play both sticks
  are analog (section 5). In the menus the right stick presses nothing. One controller is player 1: the first connected.
- **Alt.** Alt+Enter is the full screen's and never confirms, and Alt+Tab never goes back.
- **Fast forward.** Held, the game runs at 5 times its speed (or as fast as the machine can, when that is less), showing a
  picture per refresh of the display (or per `frame_cap` period), and pacing starts again from the moment it is let go. A
  picture every vblank would hold the game to the display's rate (the swap waits for it).

### Combinations and holds the game reads

Every place the game (ST.EXE) reads two buttons together, two in a row, or a hold, and the action that does it.
The decomp's `src/game/input/pad.c` (`pad_read`) makes the combinations; the rest are in the places named.

| What | Retail | Action |
| --- | --- | --- |
| The main menu (`PAD_COMBO_MENU`, `player_update`) | CIRCLE twice, or SELECT. The game wants the second CIRCLE within 20 vblanks; the port takes it up to 40 after the first, the quick items put away (`slow_menu_press`, `port/platform/double_press.c`; test `menu_twice`) | `menu` |
| Swap a hand with its reserve (`PAD_COMBO_SWAP_*`) | CROSS, then the hand | `swap_right`, `swap_left` |
| A hand's magic (`PAD_COMBO_CAST_*`) | CIRCLE, then the hand | `cast_right`, `cast_left` |
| Level the view (`player_update_look`) | L2 and R2 together | `look_center` |
| Guard, the weapon gauge (`player_hands.c`) | hold the hand: the shield stays up, the gauge refills only when let go | hold `left_hand`, `right_hand` |
| Scripted sequences, messages and warps (`objects_update.c`) | hold CROSS standing in or facing them | hold `interact` |
| Quick items (`player_update`, `VIEWER_STATE_QUICK_ITEM`) | CIRCLE opens (once the window has closed), the hands choose, CROSS uses, CIRCLE closes | `quick_next`, `quick_previous`, `quick_use` |
| Arrange items as icons (`menu_main.c`) | hold R1 while choosing ARRANGE ITEMS (else the list) | hold `page_next` (C, RB), then Confirm |
| Scroll a list by pages (arrange items, the creature book) | hold SQUARE with UP / DOWN | `scroll_up`, `scroll_down` |
| The equipment's values (EQUIP INFO) | hold TRIANGLE | hold `details` |
| The pause screen | START | `pause`; Back, Confirm or `pause` leaves it |

## 2. Settings (`settings.ini`, `[controls]`)

`[controls]` is a section of the renderer's `settings.ini`, which lives in the data folder, after the general keys
([M2_FEATURES.md](M2_FEATURES.md), "The settings file's layout"). The controls read only the section's keys; the
renderer's reader skips them, but takes a general key found in the section (earlier builds appended the menu's new
keys after it). With a window, a file that has no `[controls]` section
gets one at start, with the defaults. Headless runs read only the file that `--render-settings` names, and never
write.

```ini
[controls]
mouse_sensitivity = 1.000   # 1.0 turns 0.15 degrees a mouse count (0.05 .. 20)
mouse_invert_y = 0
version = 2                 # of this section (below)
layout = souls              # the controller layout the buttons below are for
forward = W, Up             # up to 4 per action, comma-separated
right_hand = Mouse Left, Pad rightshoulder
...
```

- **Names.** Keys use SDL's scancode names (`SDL_GetScancodeName`: `W`, `Up`, `Space`, `Left Ctrl`, `PageUp`,
  `Return`, `Escape`, `F8`, `1`, ...). The mouse uses `Mouse Left`, `Mouse Right`, `Mouse Middle`, `Mouse X1`,
  `Mouse X2`, `Wheel Up` and `Wheel Down`. A wheel notch counts as a press of 6 vblanks. A controller's buttons are
  `Pad ` and SDL's name (`Pad a`, `Pad b`, `Pad x`, `Pad y`, `Pad back`, `Pad start`, `Pad leftshoulder`,
  `Pad rightstick`, ...), its triggers `Pad lefttrigger` and `Pad righttrigger`.
- **Slots.** The first two of an action's four slots take the file's keys and mouse buttons first, the last two a
  controller's buttons, as the player menu's Key Bindings shows them.
- **Empty or unknown.** An empty value unbinds the action. An unknown name is logged and skipped.
- **Every binding is written**, the defaults too, so a file keeps the keys it had when a later build's defaults
  change.
- **An older section.** A `[controls]` without `version = 2` is from before the actions were the game's features. Its
  keys are not converted: every action gets its default (the controller layout's for its buttons), once, and
  the file is written again (with a window). The mouse's settings stay.
- **`layout`** is the layout the controller's buttons were written for. When it is not `controller_layout`'s (changed by
  hand, or on the command line), the controller slots get the new layout's defaults.
- **`circle_confirms`** says whether the buttons after it are Japanese Controls' (1). When it is not what `japanese_controls`
  says, A and B change places as the file is read. A file without it has the North American buttons.
- **Command line.** The command line wins over the file: `--mouse-sensitivity S`, `--mouse-invert-y 0|1`.
- **`mouse_look`** (until 2026-12-26 a switch for the mouse's turning) and **`scheme`** (until 2026-12-28 the set of default
  keys picked last) are read without a word and written no more.

### The API, for the F1 menu's Controls tab (`port/include/port/controls.h`)

| Call | Does |
| --- | --- |
| `port_controls_action_count()`, `_action_id(a)`, `_action_label(a)` | The actions (`PORT_ACT_*`), their settings keys and labels |
| `port_controls_binding(a, slot)`, `_set_binding(a, slot, name)` | Get or set a slot (0..3) by name. `""` or NULL clears it. Returns -1 for an unknown name |
| `port_controls_listen(a, slot)`, `_listen_kind(a, slot, kind)`, `_listening()`, `_listen_left_ms()` | Rebind: the next key, mouse button, wheel notch or controller button goes into the slot (`_listen_kind`: only keys and the mouse, `PORT_LISTEN_KEYS`, or only controller buttons, `PORT_LISTEN_PAD`; the other kind does nothing). Escape or F1 gives up, Delete empties the slot, and the wait ends by itself after 5 s (`PORT_CONTROLS_LISTEN_MS`; 300 vblanks with `--kbm-events`). The game sees nothing of that press |
| `port_controls_mouse_sensitivity()` / `_set_...`, `_mouse_invert_y` | The mouse settings |
| `port_controls_reset_defaults()` | Section 1's defaults: the keys, the controller layout's buttons, the mouse settings |
| `port_controls_event_is(e, a)`, `_key_is`, `_button_is` | Whether an event, a key or a controller button is bound to the action (the port's own screens) |
| `port_controls_first_key(a)` | The first key or mouse button of an action, for the prompts that name it (the automap's close key, the menus' notes) |
| `port_controls_save()` | Rewrite the file's `[controls]` section and keep the rest of the file, in its layout (`render.c`'s one writer) |
| `port_controls_set_blocked(1/0)` | The overlay opened or closed: the mouse is let go, the game gets nothing from the keyboard and mouse, and keys held when it closes are ignored until let go |

`port_controls_event(const SDL_Event *)` sees every event first, in `platform_pump`. It returns 1 only for the
events it uses itself: a rebinding press, and the click that takes the mouse back. When an ImGui overlay is open,
give it the events first, but still pass key-ups to `port_controls_event` (or call `set_blocked`, which
ignores what is held) so that no key sticks.

## 3. Mouse look

The mouse always turns and looks; there is no switch for it.

**How the game turns.** Turning is digital, at the game's tick. `player_update_look` (0x80041d4c) eases
`viewer.yaw_speed` by `yaw_speed_max / 4` per tick, up to 32 units a tick while walking and 40 standing (4096
units a turn, so at most 70 degrees a second). It then adds the speed to `viewer.view_rot.vy`. Pitch works the
same way with steps of 3, up to 32, and is held to `view_rot.vx` 3396..700 (signed -700..700, about 61 degrees each
way). There is no analog path. A mouse fed in as d-pad presses could only turn in those eased steps.

**The hook.** `KF_PORT_HOOK(player_update_look)` sits at the end of `player_update_look`, after the pad's turn and
the pitch limits. Retail expands it to nothing, and the 43 images are byte-identical (`E:\code\st-wsl\verify-kbm.sh`).
The port's `port_hook_player_update_look` (`game/st_controls.c`) does three things:
1. It asks `port_controls_take_look` for whole units of yaw and pitch.
2. It adds them to `view_rot`, holding the pitch to the same limits.
3. It reports what it applied.

The turn is the game's own state, so the next tick's camera, the hands' aim, the walking direction, saves and save
states all have it, just as they would have a pad's turn. With no input the hook writes nothing.

**Precision.**
- Mouse counts become game units as a double: 1.0 sensitivity is 0.15 degrees, or 1.7067 units, a count.
- Each tick takes the whole units (rounded towards zero) and carries the rest. Nothing is lost or rounded away: three
  one-count moves turn 5 units together, where rounding each one would give 3 or 6.
- The game's resolution is 1 unit, 0.088 degrees. That is the finest step the view can take.
- A turn of any size may wait between ticks. (Until 2026-12-26 at most 88 degrees did, and a fast sweep stood still for
  the rest of the tick.) Movement past a pitch limit is dropped as it comes, not stored.
- Mouse motion only counts in play, while the mouse is held (or the events are synthetic), the window is focused
  and the F1 menu is closed.

**The mouse lead (always on).** M2h draws pictures between the ticks one tick behind the game.
Without the lead, a mouse turn appears only after the game's next tick takes it, and then it is interpolated over
one more tick. That is roughly 50 to 100 ms, and it feels heavy on a mouse. With the lead, each picture swaps the
mouse's part of the interpolated camera for the mouse's whole turn so far. That whole turn is what the game has
taken plus what is still waiting, with the pitch held to the limits.
- The camera of each record holds the count of the mouse turn the game had taken when it was captured
  (`port_hook_world_draw`). The picture's camera is turned by `now - (prev + tcam * (cur - prev))` of that count
  (`render_camera_turn`): the yaw about the world's vertical, the pitch about the camera's horizontal.
- The camera between the two ticks is made without the mouse's part: the older one is turned by the mouse's turn of the
  tick first, so the two differ by the keys', the sticks' and the game's own turning alone, and the mouse's yaw and pitch
  are put on after, each about its own axis. Until 2026-12-26 the whole turn was slerped: the shortest way between two
  cameras that differ in yaw and pitch rolls the picture (6 degrees in a fast sweep), and past a quarter turn in a tick
  it counted as a cut, so the picture stood still until the next tick, about half the frame rate. Tests: `mouse_whip`,
  `mouse_whip_ps1`, `st_render_test`'s `ti_whip`.
- The display loop samples the mouse before each picture (`port_controls_sample_mouse`, motion events only).
- The keyboard's and pad's turns, the eye's position and the models stay interpolated as M2h draws them. When the
  tick takes the turn, the picture does not move (measured in the picture log: 105.0000 degrees from the mouse's
  vblank through the tick and its interpolation).

The trade-off:
- **Gain.** The picture turns within one display refresh of the mouse moving, like a native PC game, and it stays
  smooth at any refresh rate.
- **The picture shows a heading the game has not reached yet,** by up to one tick of mouse movement. An attack or
  a click acts on the game's heading, which is at most a tick of mouse movement (67 ms at Game Speed 100%) behind what is shown.
- **Culling at the screen's edge.** Models and effects the game culled at its last tick are missing at the edge,
  as they are in M2h when turning. The world's extra blocks are chosen from the turned camera, so the world does not
  pop.
- **The eye still lags.** The eye's position lags a tick while the rotation leads. Walking and turning at once is
  slightly inconsistent, and it cannot be seen.
- **At the tick itself.** A picture at t = 1 (the next record is late: a hitch, or before 12-13 a frame cap's
  slot that overran the vblank) keeps the lead too (`render_interp_lead`): the latest tick's camera turned by it,
  drawn through the turned view. Until 12-13 the lead was dropped there, and that one picture showed the game's
  camera, turned back by the mouse's waiting movement (0.1 to 4 degrees), the next turning forward again: the
  owner's ghost pictures with a frame cap (uncapped such a picture lasts a fraction of a millisecond), and likely
  Fatalis's mouse jitter (WRAPUP.md). Test: `cap_lead`, and `st_render_test`'s lead at t = 1.
- **Where it applies.** The lead only acts on interpolated pictures (and at t = 1, above), also in the PS1 look (its
  in-between pictures go through the turned view in the GTE's units: [M2_HIGHFPS.md](M2_HIGHFPS.md) section 10; test
  `cap_lead_ps1`). It never acts with interpolation off, in the comparison, or in headless runs without `--display-hz`.

**Capture.**
- Relative mouse mode is on while the window is focused, the player has not let go (F8), and the F1 menu is
  closed (`port_controls_set_blocked`).
- Losing focus lets the mouse go and drops everything held. Gaining focus takes it back.
- After F8, a click in the window takes the mouse back, and that click does nothing else.
- In the game's own menus the pointer is free and shown (section 4), and held again in play.

## 4. Mouse in menus

(The Load and Save screens, which take the memory card screen's place, are the port's own: their keys and
mouse are in [SAVE_STATES.md](SAVE_STATES.md), "Save screens".)

Always on (there is no setting: the pointer acts only when the mouse moves). In the game's own menus the pointer is free and shown, and:

- **Hover** puts the game's cursor on the entry under the pointer at once (by the menu's next frame), however far
  it is, with the game's cursor sound.
- **A left click** on an entry confirms it (CROSS) once the cursor is there. The press takes the cursor to the entry,
  the release on that same entry confirms: drag off it before letting go and nothing is confirmed. A click on an
  entry the cursor has not reached yet goes there first and then confirms. A click on a screen's arrow or switch
  presses its button (the page arrows L1 / R1, ON / OFF), also on the release over it. The volume slider takes
  the value under the pointer from the press, and while dragging.
- **A left click clear of everything** (pressed and let go more than 8 screen pixels from every entry, arrow and
  slider; 16 across on the 640-wide screens) backs out: CIRCLE, as the right button. Nearer than that it does
  nothing, so a click that just misses an entry neither confirms nor backs out. This is Verdite1's menu pointer
  (libverdite `MenuPointer`, its `margin_px`); `st_menu_mouse_near` checks the margin with the screen's own
  hit test at the eight points that far round the pointer (every entry is bigger than the margin).
- **The wheel** scrolls: UP / DOWN where the screen has a list (one entry a notch, in the long lists too), LEFT / RIGHT where it shows one item at a time, L1 / R1 on the
  two-page screens without a list. Notches are never dropped: a fast spin's steps queue up, and where the screen
  has its own page move (the arrange lists' L1 / L2 and R1 / R2, the creature book's R1 / R2) a queue of a page or
  more takes it. Turning the wheel back drops the steps still waiting.
- **The right button** is CIRCLE (back), as before.
- The keyboard and the gamepad work as before. A key pressed stops the mouse's moves until the mouse moves again,
  and a still pointer never pulls the cursor back.

**How it works.** As Verdite1's menu pointer (libverdite `MenuPointer`; there each menu loop takes the pointed row
beside its Up and Down). Each screen's draw function carries `KF_PORT_HOOK(menu_screen, PORT_MENU_*)` (decomp
branch `acranon/port-hooks-menu-mouse`, retail-empty, the 43 hashes unchanged), so the port knows which screen is
up. `game/st_menu_mouse.c` knows each screen's entries as its draw function lays them out (in the screen's own
coordinates: 320x240, or 640x240 for the equip info, arrange and creature book screens) and reads the game's own
cursor (`sp->cursor`, `main_row`, `file_row`, ...).

- **Hover and the click's move are a jump.** When the pointer moves onto an entry (or presses one), the host
  (`port/platform/controls.c`, `menu_mouse_bits`) asks for a jump; the next `menu_screen` hook of that screen, at
  the start of its draw, does it (`st_menu_mouse_jump`): the screen's `jump` writes the variable the loop's own
  moves write (and resets the cursor's blink where they do) and plays `play_cursor_sound`. By then the loop has
  taken this loop's input, so the jump stands where one of its moves would, and the frame drawn shows the cursor
  there. A jump never scrolls a list, so nothing a scroll loads is skipped; the arrange screens' details icon is
  loaded by their loop when the entry under the cursor changes, as for a pad. The equip info slot grid's loop
  plays the cursor sound itself when its cursor changes, so its jump plays none. The volume slider's click sets
  `game_settings.sfx_volume` to the value under the pointer (`st_menu_mouse_slide`), as its LEFT / RIGHT steps
  would, all at once.
- **Everything else is a pad press**: the confirm, back, the page arrows, ON / OFF and the wheel, so each loop's
  own arm runs (its sound, its checks). A press is held until the game has used it (the cursor or the scroll moved,
  or the loop cleared it from `pad_state.pressed_repeat`), 1 to 20 vblanks, never the 30 that would start the
  game's auto-repeat, then let go for one vblank so that `pad_read` sees a new press next: a step a loop (every 3
  vblanks, `gfx_flip`'s `VSync(3)`), as fast as the game takes any input. A click's confirm comes once the cursor is
  on the clicked entry, so a click that arrives with its move cannot confirm the entry the cursor was on.
- **The one move that still steps**: the arrange list's other side (LEFT / RIGHT), whose move also clears the range
  being moved; the host presses the step, then the row is a jump. A step that does not move the cursor is tried 3
  times, then the hover waits for the pointer to move.
- **Replays.** The mouse is not part of an `--input` script (with `--input` it is ignored), so the jumps change
  nothing there. `--kbm-events` runs repeat exactly (the jump is asked at a vblank and done at the next draw), and
  a save state taken between the two drops the request, as it drops the rest of the host's input state.

Speed (headless, `tools/kbm/menu_mouse_fast_events.txt`; vblanks from the pointer's move to the cursor drawn there):

| Move | First version | Stepping a loop | Jump, at the tick rate | Now (jump, menu frames) |
| --- | --- | --- | --- | --- |
| Main menu, top row to bottom row | 39 (0.65 s) | 3 | 3 | 1 |
| Main menu, row 0 to row 4 (the farthest) | 20 | 11 (0.18 s) | 1 to 3 | 1 |
| Equip slot list, row 0 to row 4 | 22 | 13 | 1 to 3 | 1 |
| Arrange list, row 0 to row 10 | 58 | 31 (0.52 s) | 1 to 3 | 1 |
| Equip info, empty slot to the helmet | - | 9 (three grid moves) | 1 to 3 | 1 |
| Volume slider, 63 to 31 | - | about 100 (a step a loop) | 1 to 3 | 1 |
| Wheel, a fast spin in the arrange list | 5 rows over 93 vblanks (5 notches) | 15 rows in 15 vblanks (5 notches, 3 rows each) | the same | 15 rows in 15 vblanks (15 notches, a row each) |

(Headless, at the PS1's 20 ticks a second, 3 vblanks a tick. Before menu frames, at 75% speed (4 vblanks a tick),
a jump waited up to 4 vblanks for the menu's next frame and its picture up to 4 more, and a row the pointer crossed
in less than a tick never lit up.)

**Menu frames.** The menus' loops ran at the game's speed (a frame a tick): the highlight trailed the pointer and
rows crossed quickly were skipped. Now `port_hook_menu_screen` calls `port_menu_frame` (port/sdk/etc.c) on each
frame a menu screen draws, and that frame's `gfx_flip` waits one vblank instead of the tick: the menu reads its
input and draws 60 times a second, so the highlight and its sound follow the pointer within a vblank, and every row
crossed lights up. The game's speed is not touched: play never marks a frame, and the first frame after the menu
closes waits the tick as before. The keyboard's and the pad's auto-repeat are counted in vblanks by `pad_read`, so
they keep their pace. The one thing the menu loops count in frames is the cursor's blink (`blink_phase`, once a
loop): `port_menu_frame` takes back a step that came sooner than a tick after the last, so it blinks as before (its
memory is in a save state, `etc`). Left at the game's speed: the memory card screens (their loops count frames as
waits) and the area list (its draw function keeps its own blink); an `--input` replay keeps retail's timing; with
the menu mouse off nothing changes.

**The pointer.** The window's point goes through the picture's fit into the window and the 4:3 screen centred in
the picture (`render_map_point`: the menus' 2D sits there whether the record is pillarboxed or widescreen; the
aspect setting and the PS1 look are followed). It is free while a screen with the hook was drawn in the last 90
vblanks (a screen's CD reads stall its loop) or the main menu or pause screen is open, and held again in play.
Motion in the first 3 vblanks after it goes free is SDL's own and ignored. The F1 menu still takes the mouse first
(`port_controls_set_blocked`). The automap (branch `feat/automap`) handles its own mouse while it is open.

| Screen (hook) | Entries (screen coordinates) | Cursor | Hover | Click | Wheel |
| --- | --- | --- | --- | --- | --- |
| Main menu (`menu_main_draw`, 320) | 8 rows, x 172..298, y 89 + 16i | `main_row` | jump | CROSS (opens the page) | UP / DOWN |
| Use item (`menu_use_item_draw`; Item Categories' list, `game/st_item_categories.c`, has the same rows) | up to 5 rows, x 23..299, y 69 + 26i | `cursor` (scroll kept) | jump | CROSS (uses) | UP / DOWN x3 (scrolls at the ends) |
| Soul Pod points (`menu_attribute_points_draw`) | 2 columns of 7, x 40..156 / 164..280, y 66 + 20i | `state.stats.selected` | jump | CROSS (one point a click) | UP / DOWN |
| Area list (`menu_area_info_draw`) | no cursor; the page arrows, the list's up / down arrows | page, `state.map.scroll` | - | R1 / L1, UP / DOWN | first page: down R1; list: UP / DOWN x3 |
| Options (`menu_options_draw`) | 6 rows, y 78 + 20i; ON x 186..236, OFF 236..292; the volume slider | `cursor` | jump | row 5 (BUTTON) opens Key Bindings in F1; ON LEFT, OFF RIGHT; the slider takes the value under the pointer at once (dragging works) | UP / DOWN |
| Button configuration (`menu_button_config_draw`; reached only in replays or with no player menu) | 2 columns of 6, y 79 + 18i; STANDARD SET, DONE | `cursor` 0..13 | jump | CROSS | UP / DOWN |
| End game, save prompt (`menu_end_game_draw`, `menu_save_prompt_draw`) | YES / NO halves | `cursor`, `main_row` | jump | CROSS | LEFT / RIGHT |
| Game over (`menu_game_over_draw`) | NEW GAME / LOAD GAME, x 80..240 | `state.word` | jump | CROSS | UP / DOWN |
| Equip: slot list, magic list (`menu_equip_draw`) | 5 rows, x 24..296, y 44 + 36i (the magic list's filled rows) | `cursor` (scroll kept) | jump | CROSS | UP / DOWN x3 (scrolls at the ends) |
| Equip: an item list | one item at a time; the arrows at (24, 100), (160, 100); the item from (20, 40) | `list_index` | - | arrows LEFT / RIGHT; the item CROSS (equips) | LEFT / RIGHT |
| Equip info: slot grid (`menu_equip_info_draw`, 640) | the 21 slot rectangles; the page arrows | `cursor` 0..21 | jump (the loop's own sound) | CROSS; arrows R1 / L1 | L1 / R1 (pages) |
| Equip info: an item list | one item at a time; arrows at (16, 72), (300, 72); the pictures | `choice_index` | - | arrows LEFT / RIGHT; the pictures CROSS | LEFT / RIGHT |
| Equip info with Merged Equipment, the gear page (`game/st_merged_equip.c`) | 16 rows of the slots, y 13 + 12i; an item list, 7 rows, y 27 + 12i; the page arrows; x 312..630, wider in a widescreen picture | `cursor`; the list's row | jump | CROSS; arrows R1 / L1 | UP / DOWN |
| Equip info: ring magic grid | 6 x 2 cells 48 x 24 at (11 + 49c, 12 + 25r) | `choice_index` | jump | CROSS | LEFT / RIGHT |
| Arrange items, icons (`menu_arrange_icons_draw`, 640) | hand and bag grids, 4 x 5 cells each (only the grid shown beside the details) | `cursor` 0..39 | jump | CROSS (the move prompt; a click on the prompt confirms) | UP / DOWN x3 (scrolls at the ends); 5 or more waiting: L1 / L2 or R1 / R2 (5 rows of the cursor's side) |
| Arrange items, list (`menu_arrange_list_draw`, 640) | hand and bag lists, 11 rows, y 33 + 16i | `cursor`, `arrange_list_state.grid` | LEFT / RIGHT (the other list, a step), then a jump | CROSS, as above | UP / DOWN x3; 11 or more waiting: L1 / L2 or R1 / R2 (11 rows of the cursor's list) |
| Creature book grid (`menu_creature_book_draw`, 640) | 5 x 3 cells 96 x 48 at (48 + 112c, 32 + 56r), the kinds seen | `cursor` (scroll kept) | jump | CROSS (the entry) | UP / DOWN; 3 or more waiting: R1 / R2 (3 rows) |
| Creature book entry | the page arrows | page | - | R1 / L1 | L1 / R1 |
| Shops (`shop_draw`) | up to 5 rows, y 44 + 36i (x 24..296, the trades 50..268); the confirm's two buttons at y 206 | `cursor`; `confirm_choice` | jump | CROSS | UP / DOWN x3 |
| Memory card (`card_screen_draw`) | the two slots (y 108, 132); the file list, 3 rows x 32..288, y 74 + 48i; the YES / NO questions | `port`, `file_row`, `dialog_choice` | jump | CROSS | UP / DOWN |

Tested on the disc (`kbm_menu_mouse`): the main menu, the equip slot list, the options, the equip info slot grid
(640 wide), the area list; `kbm_menu_mouse_fast`: the speed (each hover's cursor there within 3 vblanks with no
row between, the arrange list's wheel pages, the volume slider's value in one click); `kbm_menu_mouse_back`: a press on one row let go on another confirms
nothing, a click far from the rows backs out to play, clicks inside the margin press nothing. The other rows follow the decomp's draw and input code and have not
been driven by a
disc test (they need items, Cunes, a shop visit, a memory card or a game over).

Where the mouse does nothing new, and why:
- **The button configuration waiting for a button** (after CROSS on an action; replays or no player menu only): the game binds the next button
  pressed, whatever it is. The mouse presses nothing there, not even CIRCLE; press the button on the keyboard or
  the pad.
- **The quick items** are part of play: the wheel steps through them there (section 1).
- **Screens without the hook**: the pause screen, the memory card screens' messages (they wait for any
  button, with no picture of their own), dialogue and the front end (the title's NEW GAME / CONTINUE menu is
  another program with its own pad code). The left button is CROSS there as before, and the pointer is held as
  in play (free on the pause screen, which sets `lighting.paused`).
- **Wheel steps scroll a list only at its ends.** The game scrolls without moving the cursor only with its page
  keys, so a notch moves the cursor and the list follows at its ends; only a queue of a page or more takes the
  page key (L1 / L2, R1 / R2: never SQUARE with UP / DOWN, which would also toggle the arrange list's range).
- **The equip info screen** drops input for a frame or three after each move (its own debounce): a step it drops
  is pressed again.
- **Retail's own pressed-clear in the equip info and creature book entry draws** (they clear `pad_state.pressed`
  each frame) can drop a click that lands between the loop's read and the draw, as it can drop a pad press; click
  again.

## 5. The sticks

In play a controller's sticks are analog. `controller_layout` (F1 > Controls > Controller Layout; `--controller-layout`) is
their buttons; `stick_controls` (Twin-Stick Controls, the row below it; `--stick-controls`) is the sticks'. Choosing a modern
layout sets it to `twin`:

| | `twin` (Twin-Stick Controls on) | `tank` (off: the PS1's) |
| --- | --- | --- |
| Left stick | walks and steps sideways | walks and turns |
| Right stick | turns and looks | looks up and down; sideways does nothing |

The Original preset has it off, Balanced and Modern on. A settings file without `controller_layout` is from
before the layouts: its `stick_controls` is ignored and it gets Modern.

| Setting | Values | What |
| --- | --- | --- |
| `stick_turn_speed` | 100 .. 300 (100) | `twin`: the right stick's top speeds, in percent of the game's |
| `stick_invert_x` | 0, 1 (0) | `twin`: pushing the right stick left turns right |
| `stick_invert_y` | 0, 1 (0) | pushing the right stick up looks down |

They are general keys of `settings.ini`, not `[controls]`'.

- **The game's speeds.** A full push asks for the top speed a held button reaches this tick (`viewer.walk_speed_max`,
  `yaw_speed_max`, 32 for the look), so weight, slowness and paralysis count as ever; less of a push asks for less.
  The game turns at 32 a tick walking and 40 standing, told apart by the forward and back buttons, so the stick's
  walking is counted too.
- **The shape**, Holyland's and Verdite1's values: a round deadzone of 0.15, then straight for walking and to the power
  1.35 for the view. Tank's left stick has a deadzone of 0.3 on each axis and a turn to the power 2, so a thumb a
  little off straight ahead walks straight. The fraction of a unit a turn leaves over is kept for the next tick.
- **Easing.** Twin-stick's view has the stick's speed at once and stops when it is let go, as Holyland's. Tank's speeds
  up and slows down by the game's own step, as Verdite1's 3D. Walking has the stick's speed at once in both; let go,
  the game slows the player as it always has.
- **Diagonals.** `player_update_walk` scales each part of the velocity by its own share, which keeps two held buttons at
  the top speed but would bend a part-diagonal push towards the nearer axis. `port_stick_walk` gives it the velocity
  that comes out where the stick points.
- **With the buttons.** An axis the stick is not pushed along stays the buttons': the bound buttons, the keys
  and the mouse all work beside the sticks.
- **Out of play** the left stick is the d-pad, past half its throw. One still pushed as play stops presses nothing until
  it is let go, so a menu opened while walking does not move its cursor. While the F1 menu is open the sticks rest.
- **How.** Three hooks run once the game's buttons have moved a speed and before it is used: `player_turn_speed`,
  `player_look_speed` and `player_walk_velocity`. `game/st_controls.c` gives each to `port/platform/sticks.c` and
  writes back what it returns.
- **Not taken over**: Holyland's Attack Tracking (Shadow Tower's enemies do not turn as they attack; Enemy Tracking,
  [GAMEPLAY.md](GAMEPLAY.md), is what it has in its place), its other button layouts, and Verdite1's look acceleration.

### Instant WASD

`instant_wasd` (F1 > Controls > Instant WASD; `--instant-wasd 0|1`; off by default and in no preset), Holyland's setting:
the walk keys (Forward, Back, Step Left and Step Right as the keyboard and mouse hold them) are the left stick pushed all
the way, whatever the stick layout. So they have the top speed on the first tick and turn round in one, where the game's
own walking adds a quarter of it a tick (4 ticks to the top, and 8 to turn round). A diagonal goes no faster than straight
ahead, the limits are the game's (weight, slowness, paralysis, the run), and letting go slows down as the game does.
Only an axis whose button the game reads as held is touched, so a key still held from a menu does nothing, and a replay's
buttons and a controller's walk as before. `port_keys_walk` (`port/platform/sticks.c`), `port_controls_walk_keys`,
`port_hook_player_walk_velocity` (`game/st_controls.c`). Tests: `instant_wasd`, `st_sticks_test`.

## 6. Determinism

What reaches the game can only be:
- pad 1's 16 buttons at each vblank (`port_controls_pad_buttons`, ORed with the left stick's in
  `platform_pad_buttons`, read by LIBPAD's `port_pad_vblank`);
- whole yaw and pitch units at each `player_update_look`;
- the controller's sticks, as the three speeds of section 5;
- the quick item selector's steps and use (section 1), once a tick from `player_update_look`.

The first two can be written in an `--input` script (comparison build):
- `<frame> press <BUTTON> <frames>` lines;
- `<frame> look <yaw> <pitch>` lines (the port's own). These are given at the first `player_update_look` at or
  after the frame, summed. Where they have been given is part of a save state.

With `--input` the keyboard, mouse and gamepads are ignored, as before, and the quick item selector does nothing; the sticks also rest with `--timing` and
`--state-out`. An `--input` script has no line for a stick. With no keyboard or mouse input the hook
adds nothing, so every state comparison matches.

The controls' host state (what is held, the movement waiting) is not in a save state. A state load drops it all
(`port_controls_state_loaded`).

## 7. Tests and tools

- `--kbm-events FILE` pushes synthetic SDL events into SDL's own queue at given vblanks, headless too, so they take
  the real event path. The lines are `<vblank> key down|up NAME`, `button down|up Mouse Left`, `pad down|up Pad y`
  (a controller's button), `motion DX DY`, `move X Y` (the pointer to a point of the window, as it moves free in a
  menu), `wheel up|down`, `focus lost|gained` and `axis leftx|lefty|rightx|righty|lefttrigger|righttrigger VALUE` (a controller's
  axis, -32768 .. 32767, until its next line). The fuzzer's files are the same with ticks for vblanks and `do` lines
  ([FUZZING.md](FUZZING.md)). Headless, `move` points are in a window of `--kbm-window WxH`
  (default 1280x720).
- `--kbm-log` prints one line per `player_update_look`: the vblank, the view's yaw and signed pitch, the position,
  `pad_state.held`, and the mouse's turn this tick. Each time the hands or their reserves change it also prints
  `[kbm] vblank V hands right R reserve RR left L reserve LR` (the item ids, 65535 for none), as a hand starts or ends an
  action or magic points are spent `[kbm] vblank V hands busy|free mp M`, and for the quick items `[quick] vblank V
  selected slot S item I`, `use slot S item I` and `strip gone`.
- ctest `kbm_headless` (`cmake/kbm_check.cmake`, events in `tools/kbm/kbm_events.txt`):
  - W walks (UP held, x grows 3360 in 20 ticks);
  - 100 counts right turns 170 units at the next tick, and 50 counts up looks 85 up;
  - the Left arrow turns with the game's easing (10, 20, 30, 40 a tick);
  - the left button is TRIANGLE, and A is L1 (a step left);
  - three one-count moves turn 5 units (the carry);
  - a second run gives the identical log;
  - at a simulated 240 Hz the lead's picture at the mouse's vblank is already at 105.0 degrees (90 without).
- `st_sticks_test` (no disc): the sticks' deadzones, top speeds, easing and release, the carried fraction, and the
  direction and speed walked all round the stick once the game has evened out the diagonal.
- `sticks_tank`, `sticks_twin` (`cmake/sticks_check.cmake`, events in `tools/kbm/sticks_events.txt`): each layout's walk,
  step, turn and look to the unit, the look's limit, and the main menu opened with the stick pushed. `sticks_f1`
  (`tools/kbm/sticks_menu_events.txt`): the stick turns nothing while the F1 menu is open over a running game.
- `state_kbm` and `state_kbm_highfps`: save-state round trips across the same events (the loaded run replays them
  from the state's vblank).
- `kbm_menus` (events in `tools/kbm/menu_events.txt`; `--kbm-log` also prints the keyboard's pad bits and the
  mode each time they change, `[kbm] vblank V pad XXXX play|menu`): Tab opens the main menu, F its area
  list; there D is R1 (the list shown), S is DOWN, A is L1; Escape goes back, where D is RIGHT again and S
  moves the cursor; Tab closes the menu and W walks. `state_kbm_menus`: a save-state round trip saved with the
  area list open.
- `kbm_swap` (`cmake/kbm_swap_check.cmake`, events in `tools/kbm/swap_events.txt`): a LONG SWORD put in the right
  reserve, a SMALL SHIELD in the left hand and a BUCKLER in its reserve (`--auto-key-test`'s `equip` steps), then
  R swaps the right hand and back, T the left; R pressed 6 vblanks after an attack swaps when the swing and the window
  are over, with no CROSS before; R in the main menu presses nothing.
- `quick_items`, `state_quick_items` (`tools/kbm/quick_items_events.txt`): the wheel skips empty slots, three notches in one
  vblank are three steps, the hand attacks and the player walks while the strip shows, Interact uses nothing, the strip goes
  after two seconds, Q uses the selected item with and without it, an emptied slot is refused, nothing in a menu.
- `pad_modern`, `pad_original_tank`, `pad_original_twin` (`tools/kbm/pad_*_events.txt`): each layout's buttons. Modern: the triggers' press and release
  values, each hand's magic (the magic points are spent) and swap on one button, the D-pad and B, Start's menu. Original: the
  PS1's combinations, its quick items, L1 / R1 in the menu, Start in and out of the pause.
- `controls_modern`, `controls_modern_own`: a file with `modern`, Modern's word before 2026-12-26, its buttons moved, or kept with one of the
  player's own.
- `typed_combos_souls`, `_classic` (`tools/kbm/typed_combos_events.txt`): E or the PS1's magic button, then a
  hand, from the keyboard, each controller layout and both at once: only Original's A then Y swaps; R still does.
  `interact_then_hand`: the save point answers though a hand follows within the tick.
- `pad_start_closes` (`tools/kbm/pad_start_closes_events.txt`): Start out of the main menu, EQUIP's item list, USE ITEM, END
  GAME's question and the arrange list. `save_screens_back`: out of the Load screen, not out of a save point's.
- `back_and_confirm` (`tools/kbm/back_and_confirm_events.txt`): Escape, Backspace, Tab, Enter, P and the controller's B, each
  held 30 vblanks, in a page, the main menu, the pause screen and the map: each does one thing.
- `movies_skip` (`tools/kbm/movies_back_events.txt`): the boot's movies and logo, the title, the opening text.
  `st_intro_skip_test` (no disc) has the same rules by themselves, the ending's included.
- `menu_keys` (`tools/kbm/menu_keys_events.txt`): the page keys in the arrange list and the equip list, Details, Select
  Range and Tidy, and C held for the icons.
- `controls_rebound` (`tools/state_tests/controls_rebound.ini`, `tools/kbm/rebound_events.txt`): a key, a mouse button, the
  wheel, a controller button and a trigger bound in play, in menus and to a system action. `player_menu_rebind`: Key
  Bindings takes each of them.
- `st_control_schemes_test` (no disc): the defaults of the keys and the layouts are section 1's tables, no key or button
  is on two actions that work at the same time, each table fills only its own slots, every action in play has a
  key beside the mouse, older files' words read, and the owner's choices.
- `pad_modern_triggers`: that layout's hands and magic. `keys_alone`: the hands, the quick items, turning and looking without
  the mouse.
- `controls_twin_stick`: a file with the retired `twin_stick` layout keeps its buttons and its sticks. `setup_controls`: the
  setup's Controls page, stepped through the layouts.
- `cinematic_keys` (`cmake/cinematic_check.cmake`, events in `tools/kbm/cinematic_events.txt`): the flight by its keys
  ([F1_MENU.md](F1_MENU.md), "Cinematic Camera").
- `controls_old_defaults` / `controls_kept` (`tools/state_tests/controls_old.ini`, `controls_kept.ini`,
  `--print-settings 1`): an older section gets the new defaults and keeps the mouse's settings; one of this version is read
  as it is.
- `kbm_input_look` (comparison build): an `--input` script's `look` lines turn the view.
- `kbm_menu_mouse` (events in `tools/kbm/menu_mouse_events.txt`, the pointer in a 1280x720 window; `--kbm-log`
  prints `[mouse] vblank V screen S cursor C scroll S target T kind K at X Y` each time they change, each press
  the mouse makes, `jump (hover|click|slider) to T` as a jump is asked and `jumped at X Y` as it is done): hover moves the main menu's cursor down to row 4 and back up to row 1; a click beside the rows
  presses nothing; a click opens EQUIP; hover moves its slot list's cursor to row 2, then three wheel notches three
  entries (rows 3, 4, then scroll 1); right-click goes back; a click on OPTIONS from row 1 goes there and
  confirms; hover in the options; EQUIP INFO (640 wide) and hover over the helmet: the cursor goes 0 to 8 in one
  jump, by vblank 1802; the area list's arrows (R1, L1) and two wheel notches (scroll 2); play again after Tab.
  The hover to row 4 is drawn by vblank 402. `state_kbm_menu_mouse`: a save state round trip saved during the
  hover.
- `kbm_menu_mouse_fast` (`tools/kbm/menu_mouse_fast_events.txt`): the speed. Each hover's cursor is drawn on its
  row the vblank after the move, with no row between: the main menu's top row to its bottom row (by vblank 452)
  and back, the equip slot list's row 0 to row 4, ARRANGE ITEMS' list row 0 to row 10 (by vblank 1152) and back;
  a fast spin there (fifteen notches, three a vblank), 15 rows with one page move (L2, scroll 11), and
  fifteen back (L1, scroll 0); a click
  on the options' volume slider takes the row and the value (63 to 31) in one jump.
- `st_render_test` `test_menu_mouse_map`: window points in the screen's coordinates at 4:3, 16:9 (and a 4:3
  picture pillarboxed in it), a 16:9 picture letterboxed in a 4:3 window, a tall window, 21:9, and 640-wide pages.

## 8. Notes for later

- Recording a session to an `--input` script (presses and looks) would make playtest bugs replayable. Everything
  needed is in place: the pad bits per vblank and the hook's take per tick.
- The decomp hooks (`player_update_look`, decomp PR #32; `menu_page_flip`, branch `acranon/port-hooks-menu-pages`;
  `menu_screen`, decomp PR #36)
  are byte-identical to retail: the 43 hashes match decomp main's.

## Versus mode

VS.EXE (VS MODE on the title) reads the PS1's two pads itself. Its fights have bindings of their own, a set for each
player (F1 > Key Bindings, "Versus Mode: Player 1" and "Player 2"; section 1, "In versus mode's fights"). A button of a
controller with nothing bound to it is the PS1's there, unless the player has that one on another.

**Its menus take the menus' bindings**, as the game's own menus do, from the keyboard, the mouse and both controllers:
Confirm and Back, Details (a creature's entry; the controls window on the setup page and in the pause menu), Tidy List (the
controls window in creature select), Page and Scroll Page (a list by a page; an entry's two pages), Select Range held (a
list by a page with up and down). In the pause menu Back on the keyboard, and either player's Pause, go on with the fight.
The keyboard's go to player 1's pad, which each of its menus reads along with player 2's.

A fight is on while its fighters move (`port_controls_versus_fight`, from `KF_PORT_HOOK(vs_fight_frame)`). What is held as it
stops or goes on, and means something else then, does nothing until it is let go: Space held to face the opponent does not
choose in the pause menu.

Details on the setup page and in the pause menu, Tidy List in creature select: a window with these controls and the
creatures' moves ([VERSUS.md](VERSUS.md), "The controls window").

**The mouse in its menus** (`game/units/vs/vs_mouse.c`), as in the game's own menus (section
4): the pointer puts the cursor on what is under it, a click confirms, the right button or a click clear of everything
goes back, the wheel scrolls. It is free in the menus and the pause menu, and held again in the fight.

| Screen | Click | Also |
|---|---|---|
| Setup page | a line, a prompt's answer; the opponent's line goes to the next one | the wheel moves the cursor |
| Creature select | a picture: into the team. A place of the team: takes its creature up, and a click on another place puts it there | the wheel, a row a notch, or a click on an arrow; the middle button: the creature's entry; the right button while one is held: out of the team |
| A creature's entry | its arrow: the other page | the wheel |
| Item select | an item, then the prompt | the wheel, an item a notch, or a click on an arrow |
| LOAD or SAVE, the pause menu, the match end's question | an answer; the pause menu's CONTROLS | in the pause menu the right button goes on with the fight |

With 2D Controls on (F1 > Gameplay, [VERSUS.md](VERSUS.md) "2D controls") the directions are the screen's: left and right
walk toward the opponent or away from it, up and down around it, and Face Opponent is not needed.

The setup page and its screens take the keyboard and either controller on every line, and against the computer
([VERSUS.md](VERSUS.md)) both play player 1's creature. (`port_controls_versus_buttons`, `port/platform/controls.c`; port 2 is player 2's only in versus mode, `port/sdk/pad.c`.)
