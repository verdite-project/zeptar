/*
 * The game's own names, decoded from the disc (port/platform/names.c, docs/NAMES.md): the area,
 * world, creature and item names STAT.T holds as glyph codes, as UTF-8 text. Nothing of the game's
 * text is in the program: it is read off the disc at run time. Safe to include from game code.
 *
 * Every getter loads the names on its first call (the disc must be open, port_disc_open); NULL when
 * the id has no name or the names could not be read. The strings live until the program ends.
 */
#ifndef PORT_NAMES_H
#define PORT_NAMES_H

#define ST_NAMES_AREAS 48 /* area ids 0..47 (decomp include/game/area/area_ids.h) */
#define ST_NAMES_WORLDS 8 /* world 0..6 ("human" .. "death"), 7 the unknown one */
#define ST_NAMES_CREATURES 151 /* CreatureType.kind 0..150: the creature book's entries */
#define ST_NAMES_ITEMS 314 /* item ids 0..313 (ITEM_TYPES) */
#define ST_NAMES_DESCRIBED_FIRST 268 /* the first item USE ITEM lists (use_item.c), so the first with a description */
#define ST_NAMES_DESCRIPTIONS 374 /* member 3: an item's description is message 374 + id (menu_use_item_draw) */
#define ST_NAMES_FIRST_RING 196 /* the rings: item ids 196..231, a spell word each (menu_equip_open) */
#define ST_NAMES_RINGS 36
#define ST_NAMES_SPELLS 18 /* the spells: effect definitions 0..17 (effect_kinds.h) */
#define ST_NAMES_SPELL_BITS 0x3ffff

#ifdef __cplusplus
extern "C" {
#endif

/* reads STAT.T off the open disc; 0 on success (also when already loaded) */
int st_names_load(void);
/* loads from an image of STAT.T in memory (the tests); 0 on success */
int st_names_load_from(const unsigned char *stat_t, unsigned int size);
/* forgets what was loaded (the tests) */
void st_names_reset(void);

/* an area's title: its name message, the shops (44..47) a title made of the game's words */
const char *st_names_area(int area);
/* a world's name (the stats page: world id 90 + world) */
const char *st_names_world(int world);
/* a creature kind's name as the creature book shows it */
const char *st_names_creature(int kind);
/* A kind of item the mods add, numbered from 320 in the order of the calls (port/include/port/items.h): what it is called,
 * "" as `like`, the disc's item it is a copy of; `spells`: a ring's, -1 as `like`. Kept until the program ends; 0 when there is no room. */
int st_names_add_item(int like, const char *name, const char *description, int spells);
/* Magic the mods add, numbered from 256 in the order of the calls (port/include/port/magic.h), as st_names_add_item */
int st_names_add_spell(int like, const char *name);
/* The title of an area mods add by name (port/areas.h), before the game starts */
void st_names_add_area(int area, const char *title);
/* an item's name as the menus show it */
const char *st_names_item(int item);
/*
 * an item's description, the line USE ITEM shows under its list (member 3, message 374 + id), its lines joined by a
 * space; for ids ST_NAMES_DESCRIBED_FIRST..313 only (the ones USE ITEM can list), else NULL. What is there for an id
 * that is no real item is the slot's filler: the caller picks the items (stats_item_described)
 */
const char *st_names_item_description(int item);
/* the player's magic `spell` (0..17) as the equip screen shows it; NULL for the six that have none */
const char *st_names_spell(int spell);
/* where that name is in member 0's messages, -1 for those that have none (magic_name_messages, menu/equip.h) */
static inline int st_names_spell_message(int spell) {
    return spell >= 0 && spell < ST_NAMES_SPELLS && spell % 3 != 2 ? 916 + spell / 3 * 2 + spell % 3 : -1; /* (every third has none) */
}
/*
 * the spells ring `item` (ST_NAMES_FIRST_RING..+35) lets you equip: bit k = spell k (effect definition k), as the
 * equip screen's magic list and EQUIP INFO's ring grid read them (STAT.T member 1's block after its font picture,
 * a word per ring: menu_equip_open, menu_equip_info_run); -1 for any other id or without the block
 */
int st_names_ring_spells(int item);
/* any message of a STAT.T message table (members 0..4), lines split by '\n'; NULL past the table */
const char *st_names_message(int member, int id);

/* a character's cell in a font picture (member 0: the 320-wide pages' font, 1: the 640x240 screens'), a half-width one
 * where the font has one: `c` is Unicode (the Japanese release's fonts have kana and kanji), its w x h colours go into out
 * (15-bit, bit 15 the semi-transparency bit, 0x0000 transparent; no side longer than ST_NAMES_GLYPH_SIDE, or than
 * ST_NAMES_PAGE_GLYPH_SIDE in the pages' font). A character the disc's font lacks is pixel_glyphs.h's. 0 found, -1 none */
#define ST_NAMES_GLYPH_SIDE 14
#define ST_NAMES_PAGE_GLYPH_SIDE 12
int st_names_font_glyph(int member, unsigned int c, unsigned short *out, int *w, int *h);
/* the characters past ASCII st_names_font_glyph has of a font, up to `room` of them into out; how many (at most
 * ST_NAMES_MOST_PAST_ASCII) */
#define ST_NAMES_MOST_PAST_ASCII 1536
int st_names_font_characters(int member, unsigned int *out, int room);

/* glyph codes the names use that no table entry decodes (shown as "{code}"); after a load */
int st_names_unknown_glyphs(void);
/*
 * Checks the glyph tables against the fonts' pictures: each run of letters and digits must line up
 * with the same characters in the other fonts (the picture at the table's place looks more like its
 * twin than any shifted guess). The number of runs that do not line up (0: all do), or -1 without
 * the names; `report` (may be NULL) gets one line per comparison.
 */
int st_names_check_tables(char *report, unsigned int report_size);
/* writes every name to `path` as text; 0 on success */
int st_names_dump(const char *path);

#ifdef __cplusplus
}
#endif

#endif
