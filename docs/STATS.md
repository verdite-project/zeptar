# Extended stats

Pages on the game's item screens with what the game works out but never shows: the figures an item would
give you if you wore it, what its hidden bonuses do, and its durability and repair price. Everything is read from
the game's memory and recomputed by a copy of the game's own formulas; nothing is written back, so the game plays
exactly as on the PS1 (the state comparison with PCSX-Redux matches with them on).

Status: work in progress on branch `feat/stats` (one draft pull request, milestones as commits).

| Milestone | What | State |
| --- | --- | --- |
| S0 | decomp hooks, the game side, the model and its equivalence test, this document | done |
| S1 | compare panel and Special box on the equip item list, the shops (buy, trade, repair, confirm), the arrange lists and icons, the equip info (item list, and More figures beside the figure page), and the pick-up card in play | done, each screen tested headless |
| S1b | spell card on the equip screen's magic list and the equip info's ring grid; a ring's magics in its Special box; consumables: in the shops and on the pick-up card the game's own description (USE ITEM's line), elsewhere no panel; an effect's duration on both | done |
| S2 | Soul Pod helper with a live preview; extended status page (its first part, More figures, came with S1) | Soul Pod done; More figures as in S1 |
| S3 | consumable, spell and key lines; ailment lines; the F1 "Guide" tab | Guide done (ailments are in it); spells and consumables as in S1b |
| S4 | creature book: weaknesses (Weak / Strong, with their numbers), live vs book HP, hits to kill, drops | done |
| S5 | pages on the game's own screens in place of side panels, key and controller button | done |
| fixes | optional gameplay fixes, default off: `fix_weapon_element`, `fix_focus_speed`, `fix_magic_attack_display` | done (below) |

## Settings

| Key (settings.ini) | Default | Meaning |
| --- | --- | --- |
| `stats_overlay` | 1 | the pages, and the words and figures of an item held up, at all |
| `stats_compare` | 1 | the compare figures (the item against what you wear in its slot) |
| `stats_special` | 1 | the Special lines (hidden effects, durability, repair) |
| `stats_spoilers` | 1 | 0: the item's own figures and the compare only; 1: + hidden effects and formulas, a ring's magics; 2: + weaknesses of creatures not met yet (S4) |

`stats_side` and `stats_scale`, the place and size of the side panels these pages replaced on 2026-12-25, are left out of an
older file.

The Item Stats button (`item_stats`: X on the keyboard, Square / X on a controller; `Pad leftstick` on the arrange screens,
whose range has Square) shows the next page of figures; each screen that has some says so with the button's picture.

- **Equip screen's item list**: the figures change in place, in the game's own two columns: against what is worn (attacks,
  defenses, max HP), the element defenses and max MP, the attributes that change with the weight, then Special. The
  page stays from item to item; Back leaves the list as ever.
- **Every other item screen**: a page in the game's window over it, further ones when the figures take more than ten rows.
  The cursor still moves behind it, and Back (or Confirm) closes it, not the screen.
- The first page is the game's own again on another screen (`port_stats_offer`, port/stats/stats_options.c).

The F1 menu has them all under Interface, "Extended Stats" ([F1_MENU.md](F1_MENU.md)).

Units: weight as the game shows it (the record's weight * 100 / 454, with tenths); times in seconds at the game's
20 ticks a second.

## How it works

| Layer | File | What |
| --- | --- | --- |
| decomp hooks | decomp PR acranon/port-hooks-stats (#35) | `KF_PORT_HOOK(menu_focus, screen, id)` in the item screens' draw functions (the arrange screens: the list view, the icon caption and the detail panels); `ground_item_held(c)` / `ground_item_released(take)` around `ground_item_pick_up`'s hold. Retail-empty: the 43 images are unchanged |
| hook header | `port/include/port/stats.h` | the `PORT_FOCUS_*` names the decomp passes (only the port defines them: retail drops the arguments with the hook), the snapshot struct, the settings and test API |
| game side | `game/st_stats.c` | the hooks record the focus and the vblank; `st_stats_read` copies the viewer, the equipment, the 314 item records and the spells' element power, read only, at the vblank; the `--stats-test` steps |
| model | `port/stats/stats_model.c` | pure C, no game header: `stats_derive` mirrors `player_sum_equipment_bonuses` + `player_compute_derived_stats(0)` integer for integer; `stats_put` the equip screen's slot rules; damage, repair and weight helpers |
| settings, tests | `port/stats/stats_options.c` | the `stats_*` keys (render.c's one settings writer keeps them, general keys before `[controls]`), `--stats-test`, `--stats-log`, the pages' state (`port_stats_offer`, `_key`, `_back`) |
| content | `port/ui/stats_sheet.h` | a screen's figures and lines as words and numbers |
| look | `port/ui/stats_view.cpp` | the pages, an item held up and the marks on the HUD's canvas ([ON_SCREEN.md](ON_SCREEN.md)) |

The focus is "fresh" while its screen drew it in the last 8 vblanks; a pick-up's item is held between the two
pick-up hooks. The compare puts the focused item into its slot (`stats_put`: a two-hander empties the left hand, a
shield in the left hand empties a two-hander, full plate empties gloves and boots, gloves or boots take full plate
off, a new ring clears that hand's magic) and derives the figures with and without it.

Which slot an item is compared in: on the equip screen, the slot being changed (`equip_menu_state.slot`); on the
other screens, the first slot of its category (right hand for weapons, right ring, right bracelet).

The screens: the equip screen's item lists; the shops' BUY, TRADE and REPAIR lists and their confirm box; the
arrange lists and icon grid; the equip info's item list; the equip info's figure page (More figures, below); in play,
an item held up by a pick-up (its name over it, what it does under it: An item held up, below). A screen with nothing under its
cursor (an empty slot's "none", an empty list) shows nothing.

### What the panels show

Compare: max HP and MP, the three weapon attacks (slash, smash, pierce), the element attack a swing is meant to add,
defence and magic defence, the shield's figures while raised, the six element defences, the true spell levels
of the equipped magic, weight against the limit (red over it, with what overweight costs), every attribute that
changes, and the HP you would lose if the new maximum is lower than your HP.

Special (spoiler level 1): each hidden bonus of the item in our words with its figure and the total of what you
wear (regeneration per second below half, double damage chance, light, ailment shortening, HP or MP drain, seal),
its element and what that element does from this slot (armour pieces and bracelets: element defence; a shield:
defence while raised; a weapon: its element's damage on each hit and the level; rings and amulets: the attack bonus
the game works out for that element, amount / 5), the max HP and MP its
attributes give, durability and the repair price in HP. A ring also lists the magics it lets you equip (Magic,
below).

Magic (a ring's Special box, spoiler level 1 like its hidden effects, so also for a ring never worn): the spells the
equip screen's magic list offers once the ring is worn. A ring's spells are not one to one: the disc holds a word of
spell bits per ring (STAT.T member 1, the 36 words after its font picture, one per ring 196..231; `menu_equip_open`
copies them into `equip_magic_list.bits`, `menu_equip_info_run` into `ring_magic_bits`, both index them by ring id -
196; `st_names_ring_spells`, docs/NAMES.md). Rings grant 1 to 7 spells (231, BRACELET OF RESIST, none); RING OF
DESIRE, RING OF ICE and BLACK RING grant 4. Each spell: its name as the equip screen's magic list names it (member
0, 916 + `magic_name_messages`), then what the spell card shows, as one line: element, MP, shots a cast, and the
level a hit carries with that ring worn. The game has no description of a spell: the ring grid's line under the grid
(member 4, 512 + spell) is only a name, and a different one (FIREBALL where the magic list says EXPLOSIVE). It shows
wherever the Special box shows a ring: the equip screen's slot list (the worn ring) and item list, the shops, the
arrange lists, the equip info.

More figures (the equip info's figure page, which shows HP, MP, the attack range, the magic attacks, the defences,
the speeds and the weights): the three weapon attacks, the element attack, the six element defences, the shield's
element while raised, the true spell levels, and at spoiler level 1 what the gear worn adds up to (regeneration,
double damage, drain, ailment time, light, seal).

Worn items in the shops: the shops have two kinds of list of your own items, REPAIR (472: every item you carry
that is worn down, worn or not) and the two trades, TRADE FOR HP POTION (452, an item for a HEALING POTION 284) and
the one for a MAGIC POTION (462, 285): the potion shops. Neither marks what you wear. On those lists and their
confirm box the panel says so under the item's name: "Equipped (R HAND)", with the equip screen's slot names (STAT.T
member 0, 900 + the slot list's row; a quick item "QUICK 1" .. "QUICK 5"), several slots joined with commas; else
"Not worn." The REPAIR list also gets a mark: "EQUIPPED" in green at the right end of each worn row's name line,
in the game's font at the page's scale, for every row drawn (no cursor needed). Only `stats_overlay` gates them
(the equip screen shows what you wear: no spoiler).
The rows are the menu's own: `st_stats_read` copies `state.list.ids` from `scroll` (5 rows at most) and the
cursor, and `shop_draw_*_list` puts row i's name at y 48 + 36 i of the 320 x 240 screen, which sits in the
picture's middle at its full height (`render_map_point`), so the marks follow the scroll exactly.

Two-handed weapons: the equip screen's item panel does not say that a weapon (category 9) takes both hands and
empties the shield's slot. "TWO-HANDED / NO SHIELD" is written in the panel's empty lower right part, over the button's
prompt, in the game's font (`two_handed_note`). Its own setting gates it (`two_handed_note`, `--two-handed-note`, Gameplay,
"Two-Handed Note", on by default), not `stats_overlay`.

Copies: the equipment slots hold item ids and the inventory holds a count per id (`inventory.counts[id]`, the worn
ones included: equipping changes no count), and the durability lives in the item's record (`vis_table_c.types[id]`).
So two of one item are one row in every list, with one durability, and the game has no "which copy" to mark: the
row is marked when the id is in any slot, and with more carried than worn the panel adds "1 of the 2 you carry; the
copies share this row and one durability." (a repair mends them all). The trades are stricter: `shop_run` leaves out
every id that is in any of the 19 item slots (the hands, reserves, armour, rings, bracelets, amulet and the five
quick items), the spare copies too, so nothing you wear is ever on a TRADE list and there the panel says "Not worn
(this list hides worn items)." The BUY list is the shop's stock, not yours: no line there.

Above Special, the number carried. With the compare figures off, Special starts with the item's
name.

Spell card (the equip screen's magic list, the equip info's ring grid; the game shows the name and MP): element,
MP, shots a cast (`player_cast_magic`: 4, 3, 2 or 1; the dual one fires 2 at once), the level a hit carries (magic
base + the spell's element power + PARTICLE / MELTING / SOUL / 6, x3 against a creature) and its parts, the next
attribute or max MP value that adds a level, the ring's wear (1 durability a cast; a broken ring casts nothing),
the recast time with FOCUS's part as meant (the gauge: 15 ticks' wait, then (FOC / (FOC + 1000) x 36 + 36) x 2 a run,
two runs a tick, up to 5120), and on the ring grid whether this ring can cast it.

Soul Pod (`menu_attribute_points_run`; each CROSS spends a point at once, there is no taking it back): left, the
selected attribute in our words (what a point does, from the formulas above and `player_hands.c` /
`player_damage.c`) and what the next point would change; right, the points placed so far against the figures
before the pod (max HP and MP, defence, magic defence, the element defences, the spell levels, impact, recovery,
the weight limit). The points reach `viewer.base_attributes` when the last one is spent.

Pick-up card (in play, an item held up to take or put back; at two thirds of the HUD's pixel size, [ON_SCREEN.md](ON_SCREEN.md)): only what the item itself gives, one short line per
figure that is not zero: its part of the attacks, element attacks and defences (worn against its slot empty, the
rest of the gear kept), its attribute bonuses, its element amount, weight and durability, and at spoiler level 1
its hidden effects (regeneration, double damage, light, ailment shortening, drain, seal). A consumable gets the
same card in the same place, with what the shops show for it: the game's own description (below; no spoiler, only
`stats_overlay` gates it) and, at spoiler level 1, its measured duration. An item with neither shows no card.

Consumables: the game describes each one itself, but only on USE ITEM, a line under the list
(`menu_use_item_draw`: STAT.T member 3, message 374 + id, for the items from 268 of category 20 or 30 that the
screen lists; `st_names_item_description`, docs/NAMES.md). The shops' BUY and TRADE lists and their confirm box show
no description, so there the panel shows that same line, word for word off the disc, under the item's name (no
spoiler: the game shows it; only `stats_overlay` gates it). So does an item held up in play, under it and without the duration below. Items 300 and 301 (the
later two records of the pitcher 299) get none: their message is a developers' placeholder. An effect's duration,
which no screen gives, gets a line after it (spoiler level 1; in the shops also with `stats_special`, like the rest
of their Special side): the measured items below. On the other screens (arrange lists, equip info) a consumable gets
only the duration line, as before.

Guide (the F1 menu's Guide section and the developers' menu's Guide tab, one source: `port/ui/guide.cpp`; layout in
[F1_MENU.md](F1_MENU.md), "The Guide"): how the game works, with the true numbers, in topics (Item Stats,
Attributes, Combat Stats, Damage, Elements, Gear Effects, Ailments, Gauges, Durability, Weight, Soul Pods), each a
summary, then bullets and small tables. It describes the game as it runs, odd parts included (a weapon's element
always hits as the first element; FOCUS does not shorten the recast; a ward quarters its element's level, the poison
ward stops poison damage and poisoning; recovery and ailment-shortening gear never shorten a curse). Attribute and
element names come off the disc.

An item held up in play has its name over it and at most a few words under it: enough to tell whether it is worth a look
on the equip screen, which has the rest and compares it. What it gives itself, worn against its slot empty:

- a ring's spells, as many as fit in a row (then "+2 MORE");
- attack: slash, smash, pierce and the elements. The attributes behind them (SLA, SMH, PIR) would say it twice;
- defense, magic defense, the shield's, max HP and max MP, for weapons too: most give about as much defense as a helmet
  (5 or so; the LIVING AXE 37) and several hundred max HP;
- in red, durability under a quarter, and the hidden effects that do harm (drains, a seal, darkened sight; spoiler level 1).

A change of one point is left out, and so are the element defenses, the weight and the harmless hidden effects.

Creature book (the entry page; the book shows type, HP, Soul Points, size, attack and defence ranges, traits and
the kill bonuses): what each damage kind does to it, from its record's weights (`creature_calc_damage`: a level L
against weight R deals L * 50000 / (R * (1000 - L)), so damage goes as 1 / R and 50 is the usual weight): Weak at 40
or less, Strong at 63 or more, Immune from 1000, each name with its weight; its HP where it differs from the
book's (this area's record, else the one most areas hold; `port/stats/stats_creatures.c` reads every area's records
off FDAT.T); a full swing of what you hold against it and the hits that takes (a dead-centre close hit doubles); and
what the ones placed in this area drop, each item's real chance (`creature_roll_drops` takes the first item in order
the roll falls under, and skips one already found). Spoilers: the weights, swings and drops show at level 1 for
kinds you have killed, at level 2 for the rest; the HP line always.

### The look

The pages are drawn with the game's own menu font and window frame, read off the disc at run time
(nothing of the game's is in the repo):

- Text: STAT.T member 0's font picture (the 320-wide pages' font, `st_names_font_glyph` in `port/platform/names.c`), a
  texel to a pixel of the 320 x 240 screen. The font has capitals only, so the pages are in capitals like the menus.
  Values in the font's own colour, labels dimmer, titles in the menu cursor's orange, better in green, worse in red.
- Window: `ui_draw_window`'s tiles (`game_art.h` `window:WxH`) over a dark wash, nearly opaque over a page of the game's.
- On the equip screen the game's own figures are left out while a page is in their place (`render_2d.c`
  `drop_equip_figures`): of the picture only, the game draws them as ever.

The minimap and the full map use the same font and tiles through ImGui (`port/ui/game_look.h`).

The pages do not talk about retail bugs. Where a retail bug leaves an effect doing nothing, they describe what it
is meant to do, with the numbers the matching optional fix produces, whether that switch is on or not (the owner's
call): a weapon's element (`fix_weapon_element`), FOCUS's part of the recast (`fix_focus_speed`), the magic attack
(the level the damage code uses, as `fix_magic_attack_display` shows it). A ring's or the amulet's element shows the
attack bonus the game works out for it (`accessory_element_bonus`, amount / 5), which no code reads; no fix makes
it count. The Guide alone describes the game as it runs.

## The game's formulas (decomp names)

`player_sum_equipment_bonuses` (0x8003cb88): over the worn slots 0-3, 7-10, 13, 14, 16 (not the reserves 4 and
17, the magic slots 6 and 12, the gloves' mirror 15, nor the quick items), the item's three bonuses (kind, amount;
kind2/amount2 is a full byte each):

| Kind | Effect | Sum cap | Viewer figure |
| --- | --- | --- | --- |
| 1 | HP regeneration | 100 | `hp_regen_interval` = 100 / sum: +1 HP every that many ticks while HP < half (player_update) |
| 2 | MP regeneration | 100 | `mp_regen_interval` likewise |
| 3 | double damage | 20 | `double_damage_chance` = 5 x sum percent, rolled per hit on a creature |
| 4 | light | | amount 1 brighter, 2 darker; any darker piece wins |
| 5 | ailment shortening | 100 | `status_time_scale` = 100 - sum * 80 / 100 percent of the ailments' time caps |
| 6 / 7 | HP / MP drain | 100 | percent of the damage dealt |
| 8 | seal | | `blocks_magic`: no casting unless item 296's timer runs |
| 9..14 | element fire, cold, poison, acid, holy, dark (kind2 only) | | see below |

`player_total_attributes` (0x80059dc0): totals = base + the 11 worn slots' attributes (at most 999); SLOW halves
SPEED's base and bonus. 11 records in the order slot 0, 1, 2, 3, 7, 8, 9, 10, 13, 14, 16 carry each item's
element. Element amounts: rings, bracelets and the amulet into `accessory_elements` (read by nothing but the
unused `accessory_element_bonus`), helmet, armour, gloves, boots and bracelets into `armour_elements`.

`player_compute_derived_stats` (0x8005a3a8), apply 0:

| Figure | Formula |
| --- | --- |
| max HP | STR x 5 + SPD + DEF + BAL + SLA + SMH + PIR (totals, at least 0 each) |
| max MP | SPR x 5 + FOC + HAM + PUR + PAR + MEL + SOL |
| physical / magic base | max HP / 80, max MP / 80; halved while cursed; at least 1 |
| weapon attack slash / smash / pierce | physical base + the equipment's SLA / SMH / PIR / 2 (0 with no weapon): your own points do not count |
| weapon element attack | written in one slot only (the loop never advances its pointer): the dark level of a dark weapon (magic base + amount / 2 + a dark bracelet's amount / 4) lands in slot 0, which the damage code reads as fire; every other weapon gets 0 there; slots 1..5 keep what they held |
| magic attack (status page) | magic base + the spell's element power + attribute [spell / 3 + 11] / 6; the damage code uses attribute [spell / 6 + 11] (PARTICLE for fire and cold, MELTING for poison and acid, SOUL for holy and dark) and the x3 |
| defence | physical base + (DEF - the shield's DEF) / 4; the shield's DEF adds while it is raised |
| magic defence | magic base + (HAM - the shield's HAM) / 4; likewise |
| element defence | (PAR, PAR, MEL, MEL, SOL, SOL) / 4 + armour elements, all / 7; a raised shield adds its element amount / 2 |
| impact resistance, status recovery | BAL / 16 + 50, PUR / 16 + 50 |
| attack speed, magic speed | SPD / 8 + 100, FOC / 8 + 100: shown only; the swing code reads SPEED itself |
| weight limit | max HP / 12 + 120; the weight sums the 11 worn slots (reserves weigh nothing) |

Damage to a creature (`creature_take_damage`, `creature_calc_damage`): levels L[9] = slash, smash, pierce, fire,
cold, poison, acid, holy, dark against the creature type's resistances R[9] (0 counts as 1);
sum of L * 50000 / (R * (1000 - L)), x3 for spells (`effect_emit` passes crit 1), x power / 5120 (a swing's gauge),
x3/2 while item 293's boost runs, x2 on the double damage roll, x2 for a dead-centre close swing. A spell's element level:
its element power + magic base + PARTICLE / MELTING / SOUL / 6 (`effect_emit`). An arrow shot from a hand with a
magic equipped takes the bow shot's own fixed physical levels with the x3 instead of the weapon attack (code
reading of `effect_emit`: `level = magic / 6`, below 6 only with a magic in that hand; not measured yet).

Gauges: casting needs the magic gauge full (`player_update`), so it is the spell cooldown. `player_update_cast`
runs for both hands every tick and each run adds (FOC / (FOC + 1000) x 36 + 36) x 2 = 72 (the FOCUS part is
always 0 in integer maths) after a 30-run delay that also counts down twice a tick: 15 ticks, then 5120 / 144 =
36 ticks, about 2.5 s at any FOCUS. The weapon gauge's SPEED part (`player_hands.c` near line 834) is the same
0: 96 per update, halved while the left hand's action runs.

## Optional gameplay fixes (default off)

Owner's decision: separate switches, default off, each with its own row in F1 > Gameplay > Gameplay Fixes and its
key in settings.ini (render.c writes it with the others). Each is a decomp hook (`KF_PORT_HOOK(fix_...)`, empty in
retail, so ST.EXE stays byte-identical) whose port function (game/st_stats.c) does nothing while its switch is off:

| Switch | What changes | Hook (decomp) |
| --- | --- | --- |
| `fix_weapon_element` | each weapon element into its own slot of `weapon_element_attack`: a fire sword hits as fire (the game's loop never advances, so only a dark weapon's element counts, as fire). Changes damage | `fix_weapon_element`, end of the weapon element loop in `player_compute_derived_stats` |
| `fix_focus_speed` | FOCUS's part of the magic gauge refill (FOC x 36 / (FOC + 1000), doubled) and SPEED's part of the weapon gauge's idle refill (SPD x 96 / (SPD + 1000)), which the integer division leaves at 0. Small at low values (FOC 50: 74 a run against 72), up to about +50% near 999. Changes timing | `fix_focus_speed_magic` (`player_update_cast`), `fix_focus_speed_weapon(&inc)` (`player_update_hand_action`) |
| `fix_magic_attack_display` | the stats page's magic attacks show the level a spell hits with (its own attribute, SPELL / 6, x3). Only the stats page reads these figures | `fix_magic_attack_display`, after the two figures in `player_compute_derived_stats` |

The figures follow the switches (element attacks, the recast time). Tests: `stats_fix_off` and `stats_fix_on` (a fire
sword and a cold spell worn: element attacks 0 0 0 0 0 0 and magic attack 25 as the game has them; 44 in the fire
slot and 120 with the two switches on).

State comparison: with the switches off (the default) every schedule matches. The comparison's port reads the
settings file like any run (`%APPDATA%\zeptar` or `ST_DATA_DIR`), so keep the switches off there or point
`ST_DATA_DIR` at a clean folder. With one on, expect these differences against retail: `fix_magic_attack_display`
the viewer's two magic attack figures (`compare.py --ignore viewer`); `fix_weapon_element` those plus the element
attacks, and creature HP after any hit with an elemental weapon (`--ignore viewer creature`), and from there on
whatever that changes; `fix_focus_speed` the gauges, and with them the timing of every swing and cast after the
first, so a schedule with combat or casting stops matching at its first refill.

## Tests

| Test | What |
| --- | --- |
| `st_stats_test` | the model on made-up items, every figure worked by hand: the sword, a dark weapon with a dark bracelet (its level in slot 0), the magic attack's attribute index past SOUL, SLOW and CURSED, the shield's raised-only figures, the 999 cap, the slot rules, weight, repair and damage |
| `st_stats_pages_test` | the pages' state: turning, another item or screen, Back, the arrange screens' range |
| `stats_pages_equip`, `stats_pages_shop` (disc, SDL3) | the pages at 240 lines with the key and the controller's button; kept from item to item on the equip screen; Back closes them over the shop, not the shop |
| `stats_equiv` (disc) | `--stats-test 400:equiv:3000:7`: 3000 random equipment sets (any item anywhere now and then, random base attributes, SLOW and CURSED, random leftovers in the slots the game leaves alone); for each the game's own `player_sum_equipment_bonuses` + `player_compute_derived_stats(0)` against the model, every viewer figure; the viewer and the scratchpad put back after each. 0 differ (also 2 x 5000 sets, seeds 1 and 12345) |
| `stats_duration` (disc) | an item's timer measured: item 290's runs 600 ticks (twice its peak of 300), 1800 vblanks |
| `stats_panel` (disc, SDL3) | `tools/kbm/stats_equip_events.txt` through the menu to the right hand's list, paging it with three items given; the panel lines logged (`--stats-log`) and pictures (`--stats-shot`) |
| `stats_shop` (disc, SDL3) | Cunes given, `--teleport 400:44:1`: the shop opens after its keeper's line; S x9 down the BUY list to the first weapon; its compare and Special |
| `stats_shop_item` (disc, SDL3) | the same shop: the BUY list's first item (its description and measured duration), S to the second (its description), E: the confirm box (the same) |
| `stats_trade` (disc, SDL3) | `--teleport 400:45:1`: the TRADE list's first item, a weapon given |
| `stats_trade_worn` (disc, SDL3) | the FIERY LONG SWORD given twice, one in the right hand: the TRADE FOR HP POTION list leaves it out (rows 0 and 23), the SHORT SWORD's panel says "Not worn (this list hides worn items)." |
| `stats_repair_worn` (disc, SDL3) | the same on the REPAIR list: its rows 0, 7, 23 with 7 marked (`[stats] marks`), the SHORT SWORD "Not worn.", S to the sword: "Equipped (R HAND)" and "1 of the 2 carried", E: the confirm box says the same |
| `stats_repair` (disc, SDL3) | `--teleport 400:47:1`: the REPAIR list, S to a worn weapon; its durability and the repair price the list shows (507 HP) |
| `stats_equip_info` (disc, SDL3) | the figure page's More figures, then the attribute page, the right hand's list and Right through it (items given out of the bag: `V:own:ID`) |
| `stats_arrange` (disc, SDL3) | the arrange lists, S down to a helmet: compared against no helmet |
| `stats_spell` (disc, SDL3) | a fire ring given and worn; EQUIP's right magic list: the spell card (level 69, 30 MP, ring wear, recast 2.5 s) |
| `stats_ring_magic` (disc, SDL3) | EQUIP INFO's ring grid: a spell this ring cannot cast |
| `stats_ring_spells` (disc, SDL3) | two rings given, one worn: EQUIP's slot list on the right ring (its 4 magics in Special), its item list, then the other ring (1 magic, level 69) |
| `stats_soul_pod` (disc, SDL3) | USE ITEM, the 5-point Soul Pod: two points in STR, one in SPD, the panels after each |
| `stats_book` (disc, SDL3) | `V:killed:2`, the book's first entry: Weak / Strong with the weights, a full swing and the hits it takes |
| `stats_book_here` (disc, SDL3) | `V:seen:4`, `--teleport 250:26:1`: a kind seen, not killed, whose record here differs from the book: the HP line only |
| `stats_book_met` (disc, SDL3) | the same place, `V:killed:4`: Weak / Strong with the weights |
| `stats_fix_off`, `stats_fix_on` (disc) | the optional fixes off and on: the element attacks and the stats page's magic attack (`V:report`) |
| `stats_guide` (disc, SDL3) | `--ui-shot guide@500,guide:ailments@540,guide:damage:end@580`: the Guide drawn, a topic chosen by id, a page at its end |
| `stats_pickup` (disc, SDL3) | `--auto-key-test 400:warp:...` facing a helmet on area 1's floor, E: its name and own figures |
| `stats_pickup_potion` (disc, SDL3) | the same floor, facing a HEALING POTION (284), E: its name and the game's description |
| `stats_pickup_weapon`, `stats_pickup_ring` (disc, SDL3) | area 2's floor at 240 lines: a sword nearly worn out (attack, defense, max HP, its durability in red), a ring (its two spells first) |

`--stats-test` steps (each at its vblank, in play): `V:equiv:N[:SEED]`, `V:give:ID`, `V:own:ID` (given and out of
the bag: the equip info lists only items out of it), `V:equip:SLOT:ID` (as the equip screen puts it, then
`player_recalc_stats`), `V:use:ID` (and when each status timer it started runs out), `V:seen:KIND` / `V:killed:KIND` (the book lists the kind; killed counts as met), `V:report` (also the viewer's
place and the area's items on the ground, for the pick-up test). `--stats-log` logs the screens' focus, the pick-ups and each panel's lines when they change, and on the TRADE and
REPAIR lists the rows drawn (`[stats] marks shop_repair: 0 7* 23, cursor 1`: the item on each row, `*` worn).
`--stats-shot V[,...]` writes the window's picture with the figures as `DIR/stats_VVVVVV.png` (`--ui-shot-dir`).

## Measurements (S0)

| Question | Result |
| --- | --- |
| tick rate in play | 3 vblanks a tick, 20 ticks a second (headless, no load in the way) |
| timers last twice their peak | yes: item 268 6000 ticks (peak 3000) = 5 min; item 290 600 (300) = 30 s; item 292 1200 (600) = 60 s; item 293 600 (300) = 30 s |
| the model against the game | exact on 13,000 random sets |
| arrow with a magic on the bow hand | code reading as above; not measured |
| light kind 1 vs 2 | not looked at yet |
| spell definition byte 1, `ItemType.unk0` | no reader in ST.EXE or the overlays' sources; `ItemType.flags` is copied into dropped and saved ground items (`item_flags`) and never read |
| book table vs live creature records | most kinds hold one record in every area, with the book's HP (the kinds checked); some differ by area (SKELETON in area 26: 2100 HP, the book 384) |
| item 294's strong light suppressed | areas 14, 23, 25, 26 (`lighting.c`: `AREA_LINGERING_CURSE_LAYER`, `AREA_GATE_OF_THE_DEAD`, `AREA_DARK_CASTLE_LAYER`, `AREA_UNDEAD_LAYER`) |
