# Versus mode: the computer opponent, the setup page and the rules

VS MODE on the title (VS.EXE, `--start vs`). On the PS1 it is for two players with a memory card each, and its setup
page gives 1P's lines to the first controller and 2P's to the second. The port keeps the fight as it is and adds:

- **A computer opponent**, at three levels.
- **One save is enough** for a match.
- **Either controller works the whole setup.**
- **Rules to choose**: the round's time, each player's damage, a 2D fighting game's controls, and creatures evened out
  (F1 > Gameplay > Versus Mode). With the defaults a match is the PS1's.

How the saves are loaded and written is in [FRONTEND_AND_MOVIES.md](FRONTEND_AND_MOVIES.md) ("The title's VS MODE"),
the keys in [CONTROLS.md](CONTROLS.md) ("Versus mode").

## The setup page

- An eighth line under the game's seven: VS SECOND PLAYER, VS EASY COMPUTER, VS NORMAL COMPUTER (the default), VS HARD
  COMPUTER. Left, right and Cross change it. The settings file keeps it (`versus_opponent`, 0..3; `--versus-opponent`).
- Outside a match both of the game's pads get the buttons of both controllers (`port_hook_vs_pads`), so the game's own
  checks (which controller is on 1P's line, on 2P's team) pass with either. In a match against a second player each
  controller has its fighter; against the computer both work player 1's.
- The first save loaded is lent to the other player (`lend`, `game/units/vs/vs_saves.c`): both choose from its
  creatures. Loading one for that player replaces it. A save lent is never written: its SAVE says that nothing is
  loaded. A match for items still needs the saves of two playthroughs, as on the PS1.
- 1P and 2P LOAD/SAVE say SELECT 1P SAVE FILE (`ask_for_save`), not to insert a memory card: the saves are files.
- The computer's team is 2P's: 2P CREATURE SELECT chooses it. Slots left empty are drawn by lot at each match, from all
  the creatures versus mode can fight with that can walk and attack, and are empty again after it.

## The menus' speed

On the PS1 a menu draws a picture every three vblanks, and every picture of the creature list is read from the disc, with
a wait of three vblanks before each read. Here:

- The setup page, creature select, item select and the LOAD or SAVE choice run a pass a vblank, as the game's own menus do
  (CONTROLS.md, "Menu frames"); the cursor's blink keeps its pace. A direction held repeats after 18 vblanks, then every 4
  (the PS1's 30 and 5). Not in an `--input` replay.
- With Instant Menus (`fast_menu_loads`, F1 > Interface) VS.EXE's reads take no time (`KF_PORT_TAKE_OVER(vs_cd_read_member)`
  in `cd_read_member`; an item's picture, `vs_item_picture`). Opening the creature list goes from about 60 vblanks to 3 or
  4, a row scrolled from about 18 to 4. The two teams' picture before a match stays for 75 vblanks all the same.

## The computer (`game/units/vs/vs_cpu.c`)

It writes the buttons of its fighter before the game reads them (`KF_PORT_HOOK(vs_fight_frame)`, before the two
`fighter_update` calls in `round_play`) and changes nothing else: it has the creature's own speed, reach, gauge and
hit points at every level. It reads the creature's data for how far each attack reaches, its lunge included.

What it does, in order: guards when the opponent's attack is coming and it faces it; turns to the opponent; steps back
after some of its attacks (not near the ring's edge); uses the special when the gauge is full; attacks when the attack
it drew reaches; walks up otherwise. The levels (`levels`):

| | Easy | Normal | Hard |
|---|---|---|---|
| Answers an attack after (vblanks) | 24 | 12 | 4 |
| Guards against | 15% | 45% | 85% |
| Waits between attacks (vblanks) | 45..119 | 12..51 | 0..9 |
| Uses a full gauge | 30% | 60% | 90% |
| Turns with R1 (twice as fast, in attacks too) | no | yes | yes |

Its choices come from a generator of its own, seeded with the vblank count, so a run with the same inputs plays the same.

With the 2D controls it uses the same movement as a player: it always faces its opponent, walks around it now and then
between its attacks, and out of the way of a special as often as it guards.

## Rules (`game/units/vs/vs_rules.c`)

| F1 menu | Settings key, option | Values |
|---|---|---|
| Round Time | `versus_time`, `--versus-time` | seconds, 10..99; 30 is the PS1's, 60 the Remake preset's; 0: no limit. Read as a round starts |
| Player 1 Damage | `versus_damage_1p`, `--versus-damage-1p` | the damage that player's fighter does, 10..400 percent |
| Player 2 Damage | `versus_damage_2p`, `--versus-damage-2p` | the same, for the computer too |
| 2D Controls | `versus_2d`, `--versus-2d` | 0, 1 (the Remake preset turns it on) |

- **No limit**: the clock is wound on by 15 seconds before it runs out, and shows an infinity sign, the clock's own 8 on
  its side.
- **Damage** is scaled where a hit's damage has been worked out, before it is taken off, so it is after the creatures'
  own attack and defence. A hit that does any damage does at least 1.
- **The music** (`port/music/versus_music.c`): VS_BGM.XA's three tracks are 30 seconds long and end in the middle of a
  bar. In a longer round the track loops over a whole number of bars, at the points `disc_tracks.c` has for them, and
  crossfades the join. The drive goes round the file for as long as the round lasts and its sectors get the
  loop's sound. A round of 30 seconds or less plays as before.
- **The pause menu** (at any round time): the music goes on from where it stopped, as a CD drive does. The port played it
  from its start again before.

## The controls window (`game/units/vs/vs_moves.c`, `port/ui/versus_view.cpp`)

Nothing in the game tells how a fight is controlled. How it works (`fighter_update`):

- Attack (Triangle on the PS1's pad) attacks. Special (Square) needs the second gauge full; it takes its cost off the
  gauge, which fills by one a vblank. Guard (Circle) held guards against attacks from the front, not specials.
- A second or third attack (ATTACK 2, SPECIAL 2 in the window): within 20 vblanks of an attack or a special beginning,
  Guard or Switch Attack (Cross) puts another one in its place, from its start. The first one has rarely hit by then. Of the 113
  creatures to choose from 28 have one for their attack and 25 for their special; 29 have no attack and 28 no special.

A window in the game's own frame and that mode's font, on its 640 x 240 screen ([ON_SCREEN.md](ON_SCREEN.md)), has two pages: the
controls, and the moves of the creatures that matter there. Left, Right, L1, R1 or the wheel turn them. It opens with

- CONTROLS in the pause menu, or Details (Triangle; F) there: both fighters' moves, with what each takes off the other
  in percent of its full hit points, all the rules and the balance counted (`vs_rules_estimate`). A special's is for
  each of its hits: some hit several times. 0% is an opponent immune to its kind of damage.
- Details on the setup page: the controls alone.
- Tidy List (Select; T) in creature select or on a creature's entry: that creature's moves, the second page.

The pause menu's CONTROLS, between CONTINUE and EXIT, is in the game's own lettering (`game/units/vs/vs_pause.c`): the disc's
banners are pictures of whole words, so it is put together from the letters of CONTINUE, PAUSE and EXIT.

Confirm, Back, Details, Tidy List or a click closes it; what is behind it gets no buttons meanwhile. Buttons are
shown as the input used last has them (the F1 menu's Button Prompts can keep them a controller's), in a match of two players for both.

Button Prompts (Versus Mode; `versus_prompts`, `--versus-prompts`; the Remake preset turns it on) shows what the buttons do
along the bottom of versus mode's menus.

## 2D controls (`game/units/vs/vs_2d.c`)

The PS1's controls are a tank's: up and down walk along the facing, left and right turn it. With the 2D controls:

- A fighter always faces its opponent, except while it is hurt or down. In an attack it turns after it only at its own
  turning speed, half of what R1 gives the PS1's controls, so walking around an attack can evade it. R1 does nothing.
- Left and right are the screen's: toward the opponent or away from it, whichever side it is on now.
- Up and down walk around it at the same distance, away from the camera or toward it. Diagonals do both.
- The attack, guard and special buttons are the same.

The walk is the game's own, at the creature's own speed. No creature has an animation for a side step, so for the
picture alone a creature walking around its opponent is drawn turned to where it goes, and turns back when it stops or
attacks. What decides whether an attack or a guard reaches goes by the opponent's direction all along. Creatures that
slide rather than walk stay turned to the opponent.

## Balanced creatures (`game/units/vs/vs_balance.c`)

`versus_balance`, `--versus-balance 0|1`, F1's Balanced Creatures (the Remake preset turns it on); from the next round.

A hit's damage is divided by the opponent's resistance to it, which goes from 10 to 65535, so the PS1's creatures are far
apart: the strongest wins nearly all of its fights and the slimes nearly none, and about one fight in six has an attack
that takes all of an opponent's hit points at once. With the option:

- Each creature has hit points and a percentage of its own damage from a table (`vs_balance_table.h`). Its attacks,
  their reach, its speed, its resistances and its gauge are the game's.
- One attack, all of its hits together, takes at most 40% of the opponent's full hit points (`VS_BALANCE_CAP`), so it
  takes three to win. F1's Player 1 and 2 Damage come after that: from 250% on an attack can take everything again.

The table is not made to make all equal: a creature that won all of its fights still wins about two of three, one that
won none about one of three. Single pairs can still be one-sided, by reach and speed: in two of five one side won all
four fights played (two of three with the game's numbers). It comes from `tools/versus/balance.py`, which has the computer play every creature against
every other, both ways round, at the Normal level with the game's controls and at Hard with the 2D ones, and moves each
creature's numbers until it wins as often as it should. Run it again when the computer's play or an attack changes. The
two kinds of controls give nearly the same order (with the game's numbers their win rates correlate at 0.97), so there is
one table.

`--versus-league IN OUT` (`game/units/vs/vs_league.c`) is what plays them: the game's own steps without drawing, some
700 fights a second. A line of IN is `creature creature seed hp damage hp damage cap`, as the tool writes it (a damage
of 0: the table's hit points, damage and cap); a line of OUT is the two creatures, the seed, who won (1, -1, 0), how
(`k` knocked out, `r` ring out, `t` time), the vblanks, the hit points each had left and the most one attack of each
took (both in thousandths of the full hit points).

## The speed

A fight runs at 30 frames a second, as on the console: `round_draw_frame` waits with `VSync(0)` and moves the fighters by
the vblanks that took (`frames_per_draw`), but the sky, the flames, the sparks, the specials and the camera by the frame.
The PS1 took two vblanks to draw one, so the port's `VSync(0)` waits for two there and says so (`port_versus_fight_frame`,
`port/sdk/etc.c`). An emulator with an overclocked CPU, or a port that draws at once, gives 60, and those effects run
twice as fast.

The steps go by the port's clock of the PS1's display (59.826 vblanks a second), not by the monitor: at 60, 144 and
240 Hz a fight takes the same time and comes out the same. Interpolation draws the pictures in between.

## The picture

The fight is drawn by the native renderer as the game is, with the same settings: widescreen (Hor+), interpolation,
perspective-correct textures without the PS1's wobble, resolution, MSAA, filters, occlusion, darkness, vignette, grain,
the CRT filter, and the PS1 look over all of them. The menus stay 4:3 between black bars, as the game's own pages do.

The menus are 640 by 240, which rarely fits a window evenly: some of their pixels came out wider or taller than others.
They are drawn at an even multiple of that below the window's height and brought up to it with linear filtering
(`render_present`), so all are the same size and their edges are blended over about one of the window's pixels. Not with
the PS1 look, nor with a fixed Internal Resolution.

- **Recording** (`game/units/vs/vs_render.c`): VS.EXE has its own copies of the game's model drawers. Hooks in them copy
  what they draw (the fighters, the arena, the effects) into the frame's record in the game's formats, and the camera
  as a world chunk without blocks. What VS.EXE builds polygon by polygon (shadows, the opening's lights, the guard
  flash) is recorded as small parts of the same kind (`RModelPart.made`), the sparks as points in the world
  (`port/render/render_points.c`).
- **Order.** The arena, the flames behind it and what lies on its floor are at fixed places at the back of retail's
  ordering table: they are drawn first, in its order and without depth (`R_PRIM_BACK`), so a fighter never sinks into
  the floor. The fighters and effects then use the depth buffer.
- **The HUD** (`versus_match`, `port/render/render_2d.c`): in a wide picture each fighter's bars, name and rounds won
  stay at their edge, the clock and banners in the middle. The bars move between the ticks too.
- **What does not apply**: Field of View (the fight's camera frames both fighters for the original view:
  `apply_fov`), Draw Distance, Reduce Pop-In, Geometry Fixes and the fog's settings (the arena has no fog and no
  blocks).
- Interpolation makes the fight's 30 frames a second as many as the display shows. A cut (the camera going to the winner)
  snaps.

With the PS1 look on, every picture of a fight matches the reference renderer's (`render_compare_vs_fight`; checked with
all 113 creatures).

## Tests

`--versus-demo N` has the computer play player 1's fighter too, at level N; each round's result is logged
(`[versus] ... wins`). `--versus-idle` has the computer stand still. `versus_cpu` (`cmake/versus_cpu.cmake`) tests the line, both controllers, the lent save and a
fight between two computers; `versus_rules` (`cmake/versus_rules.cmake`) the rules: when rounds end, the music's length,
its loop and the pause, the damage, the 2D controls, and that
no attack of a balanced creature takes more than 40%.

`versus_mouse` (`cmake/versus_mouse.cmake`) is a match set up with the mouse alone.

The decomp's hooks (`kf/lib/port_hook.h`): the menus' (`vs_creature_frame`, `vs_item_frame`, `vs_item_picture`,
`vs_card_port_frame`, `vs_choice_frame`), `vs_pads`, `vs_setup_frame`, `vs_setup_draw`, `vs_round_start`,
`vs_fight_frame`, the rules' (`vs_fighters_loaded`, `vs_round_time`, `vs_clock_value`, `vs_clock_digit`, `vs_damage`, `vs_fight_frame_end`,
`vs_fighter_draw`, `vs_fighter_drawn`), and the picture's (`vs_frame_begin` to `vs_sparks`). They expand to nothing in the retail build, which stays byte-identical.
