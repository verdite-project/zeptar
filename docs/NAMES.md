# The game's names

The automap (and anything else on the host side) labels areas, worlds, creatures and items with the
game's own text: English, or Japanese with the Japanese disc (below, and docs/DISCS.md). That text is read off the disc at run time and decoded by
`port/platform/names.c`. The program contains none of it, and the repo holds no game text or glyph
pictures. Tests that need game text are disc tests.

## API (`port/include/port/names.h`)

```c
const char *st_names_area(int area);      /* 0..47; shops 44..47 get "SHOP (...)" titles */
const char *st_names_world(int world);    /* 0..6, 7 = the unknown world (stats page id 90 + world) */
const char *st_names_creature(int kind);  /* CreatureType.kind 0..150, as the creature book names it */
const char *st_names_item(int item);      /* item id 0..313 */
const char *st_names_item_description(int item); /* USE ITEM's line for ids 268..313, else NULL */
int st_names_ring_spells(int item);       /* ring 196..231: the spells it lets you equip, bit k = spell k; else -1 */
const char *st_names_message(int member, int id); /* any STAT.T message, members 0..4 */
```

- Each getter loads the names on its first call. The disc must be open (`port_disc_open`).
- A load reads about 450 KiB of STAT.T and decodes it in a few milliseconds. `st_names_load()` can
  also be called up front.
- The strings are UTF-8, upper case as the game draws them (kana and kanji with the Japanese disc), and trimmed. A getter returns NULL when
  the id is out of range or the disc could not be read.
- Nothing here is game state, so names are not part of save states.
- The names are host code (`st_platform`). Game-side code can include the header too.

Plugging in the automap's stub:

```c
#include <port/names.h>

const char *automap_area_name(int area) {
    static char fallback[16];
    const char *name = st_names_area(area);

    if (name != NULL && name[0] != '\0') {
        return name;
    }
    snprintf(fallback, sizeof fallback, "Area %d", area);
    return fallback;
}
```

Use `st_names_message(0, 618)` for the stats page's "???" (MSG_AREA_UNKNOWN).

## The list

`zeptar --disc <image> --dump-names FILE` writes every name to FILE and exits without running
the game. The file also records the glyph check below.

## How the text is stored

- STAT.T members 0..4 each hold a message table followed by its own font picture, a 4-bit 256x256
  TIM (decomp `include/game/cd/archives.h`, `menu_load_main_messages`).
- A message is a list of u16 glyph codes ending at 0xffff. Code 0 breaks the line and skips the
  code after it (`ui_draw_text`).
- A code is a cell of the member's font picture (`ui_draw_glyph`):
  - **Low-resolution font** (members 0 and 3, the 320-wide pages): codes below 64 are 6x12
    half-width cells. Code c >= 64 is the 12x12 cell c - 32.
  - **640x240 font** (members 1, 2 and 4): codes below 4 are 7x10 cells. Code c >= 4 is the 12x10
    cell c - 2.
- Where the names are:
  - areas: member 0, message 700 + area (MSG_AREA_NAMES);
  - worlds: member 0, message 610 + world (MSG_WORLD_NAMES);
  - creatures: member 2, by kind;
  - items: member 3, by id;
  - item descriptions: member 3, message 374 + id, the line USE ITEM shows under its list
    (`menu_use_item_draw`), which lists ids 268.. only; lines joined by a space. Unused ids hold
    filler ("BLANK"); the extended stats pick the real items by category (docs/STATS.md).
- the rings' spells (not text, but STAT.T's too): member 1's block after its font picture, `[u32 size]`
  then 36 u32 words, one per ring from item 196, bit k = spell (effect definition) k (`menu_equip_open`,
  `menu_equip_info_run`). The disc test checks every ring has one and only the 12 named spells are set.
- The shops (44..47) have no name message: their slots hold "NEW GAME" filler. Their titles are
  built from the game's own words for what each shop does: BUY, the HEALING POTION and MAGIC POTION
  item names, and REPAIR.
- Ids that are not real areas (7, 16, 19, ...) return whatever text their slot holds, usually a
  neighbour's name.

## The glyph tables and how they are checked

The two fonts' character order is a short list of runs in `names.c`: digits and punctuation, A-Z,
and a few single cells such as the arrows and "lb". It names characters only, not game text. It is
checked against the disc's pictures in three ways:

1. **Blank cells.** A cell with no ink decodes as a space whatever the table says. A code the table
   does not know, or a known code whose cell is blank, decodes as `{code}` and is counted
   (`st_names_unknown_glyphs`).
2. **Shape check** (`st_names_check_tables`). Each run of letters and digits is compared, shape
   against shape, with its twins in the other font forms: half width, full width, and the 640x240
   serif font.
   - Each glyph is scaled from its bounding box to 8x10.
   - The mean distance at the table's alignment must be under 2/3 of the distance at every shift
     of 1..3 cells.
   - On the disc it is about half: for example, letters half/full width give 5.45 against 20.35.
   - A table off by one cell fails this check, and the unit test shows that it does.
3. **Known names** (`st_names_disc`). Checks SOLITARY REGION, SHADOW TOWER, HUMAN WORLD, UNKNOWN
   WORLD, "???", KING'S KEY and SOUL POD (5 SP). It also checks that every real area, every creature
   and every item has a name, that ids 268..313 have a description, and that no glyph is unknown.

## Tests

- `st_names_test`: always runs. It uses a made-up STAT.T with invented shapes and the test's own
  words.
- `st_names_disc`: a disc test. It writes the list to `test_names/names.txt` in the build folder.
- `dump_names`: a disc test of the CLI.

## The Japanese disc

Each of the Japanese STAT.T's five fonts has its own kana and kanji at its own codes, so there is no table of codes to
write down. `port/platform/names_glyphs.c` knows each character by a hash of its picture (no picture is in the repo), and
`names.c` reads which code draws which character off the disc. `japanese_names` checks that every code the names use is
known. `st_names_font_glyph` takes Unicode, and `st_names_font_characters` lists what a font has beyond ASCII.
A character the disc's font has not is drawn from `port/text/pixel_glyphs.c` (docs/F1_MENU.md, "Languages").
