# What the port draws over play

The PS1 game's own screen is 320 x 240: HP and MP with the weapon and magic gauges along the top (rows 16 to 42), status
icons at the sides, damage numbers at the lower left, the quick item row at the bottom. What the port adds keeps to one rule:
**it could have been on that screen.** That is

- in the game's menu font (read from the player's disc) or with its art, at the HUD's own pixel size, so nothing is lost when
  the window is 320 x 240;
- short, a line where a line will do;
- not over the game's HUD.

| Element | Setting | Where | Code |
| --- | --- | --- | --- |
| Messages ("Saved", "Unlocked with BRASS KEY") | - | one line, centred over the gauges, 3 seconds; one too long for that in up to 4 lines under them | `port/platform/osd.c` |
| Mods' texts and pictures | the mod's | where the mod puts them ([MODS.md](MODS.md)) | `port/platform/osd.c` |
| FPS counter ("60 FPS") | `show_fps` | over the MP gauge, ending where it ends | `port/ui/menu.cpp` |
| Hint ("F1 OPTIONS") | - | under the MP gauge, ending where it ends, 8 seconds at the start of play | `port/ui/player_menu.cpp` ([F1_MENU.md](F1_MENU.md)) |
| Status timers | `status_display` | by the minimap: the game's icons at their own size, seconds, a bar | `port/ui/status_view.cpp` ([AUTOMAP.md](AUTOMAP.md)) |
| Minimap | `automap` | a corner; not held to the rule (a map needs finer lines) | `port/ui/automap_view.cpp` ([AUTOMAP.md](AUTOMAP.md)) |
| Pick-up card | `stats_overlay` | beside an item held up, at two thirds of the HUD's size: its lines would not fit at the whole | `port/ui/stats_view.cpp` ([STATS.md](STATS.md)) |
| Two-Handed Note, the shops' EQUIPPED | `two_handed_note`, `stats_overlay` | on the game's own pages, in their font and size | `port/ui/stats_view.cpp` |
| Versus mode's button prompts | `versus_prompts` | the bottom of its menus | `port/ui/versus_view.cpp` ([VERSUS.md](VERSUS.md)) |

The other stats panels stand beside the game's menu pages, not over play, in finer print: they hold more than a page of the
game does.

What a message leaves out goes to the log: where exactly a teleport went, why a file could not be read.
