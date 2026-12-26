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
| Status row | `status_display` | under the HP gauge: the game's own icons, moved by the renderer, darkening clockwise as their time passes | `port/render/render_status_row.c` ([AUTOMAP.md](AUTOMAP.md)) |
| Minimap | `automap` | a corner; not held to the rule (a map needs finer lines) | `port/ui/automap_view.cpp` ([AUTOMAP.md](AUTOMAP.md)) |
| Pick-up card | `stats_overlay` | beside an item held up, at two thirds of the HUD's size: its lines would not fit at the whole | `port/ui/stats_view.cpp` ([STATS.md](STATS.md)) |
| Two-Handed Note, the shops' EQUIPPED | `two_handed_note`, `stats_overlay` | on the game's own pages, in their font and size | `port/ui/stats_view.cpp` |
| Versus mode's button prompts | `versus_prompts` | the bottom of its menus | `port/ui/versus_view.cpp` ([VERSUS.md](VERSUS.md)) |

The other stats panels stand beside the game's menu pages, not over play, in finer print: they hold more than a page of the
game does.

What a message leaves out goes to the log: where exactly a teleport went, why a file could not be read.

## The HUD's fade

`hud_fade` in settings.ini, **F1 > Interface > HUD Fade**, `--hud-fade off|dim|hide`: **off** by default, as on the PS1. After
KF4 holyland's (its issue 302).

With Dim or Hide, the HUD fades after 4 seconds in which nothing it shows happened: HP and MP, the two gauges, the status icons
and the minimap go together, in 0.8 seconds, to a quarter (Dim) or to nothing (Hide). They are back in an
eighth of a second when

- you swing, guard, draw a bow or cast, and until the gauges have filled again;
- HP or MP moves by more than a point (a hit, healing, a spell's cost), or a damage number shows;
- the quick item row opens, or a timed effect or the durability warning begins or ends;
- play goes on after a menu or a load.

They stay in view while HP is at a quarter or less, and while you are poisoned, paralyzed, darkened, slowed or cursed. Walking,
running (which drains the gauges too), looking about and talking do not bring them back.

It is display only. The game draws its HUD every tick as ever; the native renderer draws those records see-through in its
modern picture (`render_2d.c` `hud_fades`, the shaders' flag 16384: the light a record adds and its opaque texels both times
what is left). `game/st_hud_fade.c` only reads the game. The PS1 look and the oracle renderer always show the HUD. Not faded:
damage numbers, the quick item row, the game's messages, versus mode's HUD, and the port's messages, hint and FPS counter.

Tests: `st_hud_fade_test` (the timing), `st_render_test` (which records fade), `hud_fade` (disc: `tools/kbm/hud_fade.txt`; what
brings the HUD back and what does not, from the log's `[hud] vblank N: faded` and `: back`), `st_osd_test` (the messages' places).
