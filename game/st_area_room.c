/*
 * The mods' creatures, objects and items in the game's tables (port/include/port/area_room.h): the lists of an area file that go on after
 * the disc's, the sounds of their kinds, and what has become of them. The game remembers that for the disc's of every
 * area in game_progress, whose layout is the save's; the mods' are remembered here, and kept in a save by name.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBSND.H>
#include <game/area/area_ids.h>
#include <game/cd/cd.h>
#include <game/core/data.h>
#include <game/creature/creature.h>
#include <game/menu/menu.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <game/ui/text.h>
#include <port/area_room.h>
#include <port/book.h>
#include "release_text.h"

#define CREATURES_ADDED (CREATURE_ROOM - PORT_CREATURES_DISC)
#define OBJECTS_ADDED (OBJECT_ROOM - PORT_OBJECTS_DISC)
#define ITEMS_ADDED (GROUND_ITEM_ROOM - PORT_GROUND_ITEMS_DISC)
#define ALWAYS_COMES 100 /* Creature.spawn_chance */
#define NO_OBJECT 0xffff /* AreaObject.type, GroundItem.item: a free place */
#define SOUNDS_EACH 10
#define OBJECT_RECORD_BYTES 24

unsigned char port_creature_texture_tags[CREATURE_TYPE_ROOM];
unsigned char port_creature_model_flags[128] __attribute__((aligned(4)));

static u8 has_come[CREATURE_ROOM]; /* since the area was loaded */

/* what has become of those the mods added (PORT_THING_GONE...), by area and place after the disc's */
static u8 creatures[AREA_ROOM][CREATURES_ADDED];
static u8 objects[AREA_ROOM][OBJECTS_ADDED];
static u8 items[AREA_ROOM][ITEMS_ADDED];
static u8 pages[PORT_BOOK_ROOM]; /* of the creature book */

static int creatures_area; /* the one whose creatures the table has: they are drawn while the next is loaded, too */

int port_creatures_in_file(const void *src) {
    const u32 bytes = ((const u32 *)src)[-1]; /* (a section's length is before it) */
    const u32 count = bytes / sizeof(CreatureFileEntry);

    return bytes == PORT_CREATURE_FILE_BYTES ? PORT_CREATURES_DISC : count < CREATURE_ROOM ? (int)count : CREATURE_ROOM;
}

/* An empty place looks as creatures_load leaves the disc's */
void port_hook_creatures_load(void) {
    int i;

    creatures_area = area_state.area;
    for (i = 0; i < CREATURE_ROOM; i++) {
        vis_table_a.entries[i].spawn_chance = 0xff;
        vis_table_a.entries[i].state = CREATURE_STATE_WAITING;
        has_come[i] = 0;
    }
}

int port_creature_is_there(int index) {
    return index >= 0 && index < CREATURE_ROOM && !has_come[index] && vis_table_a.entries[index].spawn_chance == ALWAYS_COMES;
}

void port_creature_has_come(int index) {
    if (index >= 0 && index < CREATURE_ROOM) {
        has_come[index] = 1;
    }
}

int port_objects_in_file(const void *src) {
    const u32 bytes = ((const u32 *)src)[-1];
    const u32 count = bytes / OBJECT_RECORD_BYTES;

    return bytes == PORT_OBJECT_FILE_BYTES ? PORT_OBJECTS_DISC : count < OBJECT_ROOM ? (int)count : OBJECT_ROOM;
}

void port_hook_objects_load(void) {
    int i;

    for (i = PORT_OBJECTS_DISC; i < OBJECT_ROOM; i++) {
        vis_table_b.entries[i].type = NO_OBJECT;
        vis_table_b.entries[i].kind = OBJECT_KIND_NONE;
    }
}

/* The mods' items, as ground_items_load does with the disc's; but one that is gear lies there whether or not the player
 * has had its like, until it is picked up. In the list they have the places they have in the table: those between are the
 * drops' */
void port_hook_ground_items_load(const void *src) {
    const GroundItemFileEntry *from = src;
    const u32 count = ((const u32 *)src)[-1] / sizeof *from;
    int i;

    for (i = PORT_GROUND_ITEMS_DISC; i < GROUND_ITEM_ROOM; i++) {
        GroundItem *c = &vis_table_c.entries[i];
        const ItemType *type;

        c->item = (u32)i < count ? from[i].item : NO_OBJECT;
        c->state = GROUND_ITEM_NONE;
        if (c->item >= ITEM_ROOM) {
            c->item = NO_OBJECT;
            continue;
        }
        type = &vis_table_c.types[c->item];
        c->block = from[i].block;
        c->position.vx = from[i].cell_x * 4096 + from[i].offset_x;
        c->position.vy = from[i].cell_y * 4096 + from[i].offset_y;
        c->position.vz = from[i].cell_z * 4096 + from[i].offset_z;
        c->rotation.vx = (s16)(from[i].rot_x & 0xfff);
        c->rotation.vy = (s16)(from[i].facing & 0xfff);
        c->rotation.vz = (s16)(from[i].rot_z & 0xfff);
        c->item_flags = from[i].item_flags;
        c->vertical_speed = 0;
        c->area = area_state.area;
        c->depth_bias = (s8)type->ground_depth_bias;
        c->state = GROUND_ITEM_RESTING;
        vis_table_c.placed_bits[c->item / 32] |= 1u << (c->item % 32);
        vis_table_c.ground_item_counts[0]++;
        vis_table_c.ground_item_counts[1]++;
        if (vis_table_c.model_slots[ITEM_MODEL(type)] == 0xff) {
            vis_table_c.model_slots[ITEM_MODEL(type)] = ITEM_PICTURE_SLOT(ITEM_MODEL(type));
        }
    }
}

/* ---- Sounds: a kind has ten, all the same but for the bank they are in ---- */

static void fill_sounds(void) {
    int type, i;

    for (type = PORT_CREATURE_TYPES_DISC; type < CREATURE_TYPE_ROOM; type++) {
        for (i = 0; i < SOUNDS_EACH; i++) {
            StSound *sound = &sound_state.sounds[CREATURE_SOUNDS(type) + i];

            *sound = sound_state.sounds[CREATURE_SOUNDS(0) + i];
            sound->slot = (s16)CREATURE_BANK(type);
        }
    }
}

static void close_bank(int type) {
    StVabSlot *slot = &sound_state.slots[CREATURE_BANK(type)];

    if (slot->buf == NULL) {
        return;
    }
    while (slot->buf->state == ST_SOUND_BUF_LOADING) {
        cd_wait_frame();
    }
    SsVabClose(slot->vab);
    slot->vab = -1;
    slot->buf = NULL;
}

/* (the disc's that share its buffer are closed by creature_model_load itself) */
void port_hook_creature_bank_wanted(int type) {
    int other;

    for (other = PORT_CREATURE_TYPES_DISC; other < CREATURE_TYPE_ROOM; other++) {
        if (other != type && other % 4 == type % 4) {
            close_bank(other);
        }
    }
}

void port_hook_creature_banks_closed(void) {
    int type;

    for (type = PORT_CREATURE_TYPES_DISC; type < CREATURE_TYPE_ROOM; type++) {
        close_bank(type);
    }
    fill_sounds();
}

/* ---- What has become of them ---- */

/* (a pointer to the state of an added thing; NULL: it is no such) */
static u8 *state_of(PortThingKind kind, int area, int number) {
    if (area < 0 || area >= AREA_ROOM) {
        return NULL;
    }
    switch (kind) {
    case PORT_THING_CREATURE:
        return number >= PORT_CREATURES_DISC && number < CREATURE_ROOM ? &creatures[area][number - PORT_CREATURES_DISC] : NULL;
    case PORT_THING_OBJECT:
        return number >= PORT_OBJECTS_DISC && number < OBJECT_ROOM ? &objects[area][number - PORT_OBJECTS_DISC] : NULL;
    case PORT_THING_ITEM:
        return number >= PORT_GROUND_ITEMS_DISC && number < GROUND_ITEM_ROOM ? &items[area][number - PORT_GROUND_ITEMS_DISC] : NULL;
    case PORT_THING_PAGE:
        return area == 0 && number >= 0 && number < PORT_BOOK_ROOM ? &pages[number] : NULL;
    case PORT_THING_KINDS:
        break;
    }
    return NULL;
}

int port_thing_state(PortThingKind kind, int area, int number) {
    const u8 *state = state_of(kind, area, number);

    return state != NULL ? *state : 0;
}

static u8 object_state(const AreaObject *e) {
    if (e->type == NO_OBJECT) {
        return PORT_THING_GONE;
    }
    return (e->params.door.lock == DOOR_UNLOCKED ? PORT_THING_UNLOCKED : 0) | (e->state == 0xff ? PORT_THING_FINISHED : 0);
}

/* (as area_save_snapshot does with the disc's) */
void port_hook_area_kept(int area) {
    int i;

    for (i = 0; i < CREATURES_ADDED; i++) {
        const Creature *e = &vis_table_a.entries[PORT_CREATURES_DISC + i];
        const int is_dead = e->state == CREATURE_STATE_GONE || e->state == CREATURE_STATE_DYING;

        creatures[area][i] = e->spawn_chance != 0xff && is_dead ? PORT_THING_GONE : 0;
    }
    for (i = 0; i < OBJECTS_ADDED; i++) {
        objects[area][i] = object_state(&vis_table_b.entries[PORT_OBJECTS_DISC + i]);
    }
    for (i = 0; i < ITEMS_ADDED; i++) {
        items[area][i] = vis_table_c.entries[PORT_GROUND_ITEMS_DISC + i].state == GROUND_ITEM_NONE ? PORT_THING_GONE : 0;
    }
}

/* (the objects' are put back by area_restore_snapshot, which knows how each kind stands when it is finished) */
void port_hook_area_restored(int area) {
    int i;

    for (i = 0; i < CREATURES_ADDED; i++) {
        if (creatures[area][i] != 0) {
            vis_table_a.entries[PORT_CREATURES_DISC + i].state = CREATURE_STATE_GONE;
        }
    }
    for (i = 0; i < ITEMS_ADDED; i++) {
        if (items[area][i] != 0) {
            vis_table_c.entries[PORT_GROUND_ITEMS_DISC + i].state = GROUND_ITEM_NONE;
        }
    }
}

static void keep_all(PortThingKind kind, int first, int end) {
    const int areas = kind == PORT_THING_PAGE ? 1 : AREA_ROOM;
    int area, number;

    for (area = 0; area < areas; area++) {
        for (number = first; number < end; number++) {
            const PortKeptThing thing = { kind, area, number, port_thing_state(kind, area, number) };

            if (thing.state != 0) {
                port_things_keep(&thing);
            }
        }
    }
}

void port_area_room_save_packed(void) {
    port_things_keep_none();
    keep_all(PORT_THING_CREATURE, PORT_CREATURES_DISC, CREATURE_ROOM);
    keep_all(PORT_THING_OBJECT, PORT_OBJECTS_DISC, OBJECT_ROOM);
    keep_all(PORT_THING_ITEM, PORT_GROUND_ITEMS_DISC, GROUND_ITEM_ROOM);
    keep_all(PORT_THING_PAGE, 0, PORT_BOOK_ROOM);
}

void port_area_room_save_unpacked(void) {
    PortKeptThing thing;
    int i;

    memset(creatures, 0, sizeof creatures);
    memset(objects, 0, sizeof objects);
    memset(items, 0, sizeof items);
    memset(pages, 0, sizeof pages);
    for (i = 0; port_things_kept(i, &thing) != 0; i++) {
        u8 *state = state_of(thing.kind, thing.area, thing.number);

        if (state == NULL) {
            continue;
        }
        *state = (u8)thing.state;
        if (thing.kind == PORT_THING_CREATURE) {
            game_progress.area_kills[thing.area]++; /* (as save_unpack_data counts the disc's) */
        }
    }
}

/* ---- The creature book's pages of the mods' kinds (port/book.h) ---- */

int port_book_meet(int type, int kind) {
    const int page = port_book_page_of(creatures_area, type);

    if (page < 0 || page >= PORT_BOOK_ROOM) {
        return kind;
    }
    pages[page] = PORT_THING_GONE;
    return PORT_BOOK_NO_KIND;
}

const PortBookPage *port_book_page_of_kind(int kind) {
    return kind >= PORT_BOOK_DISC ? port_book_page(kind - PORT_BOOK_DISC) : NULL;
}

void port_hook_book_listed(unsigned short *kinds, short *count) {
    int page;

    for (page = 0; page < port_book_pages() && page < PORT_BOOK_ROOM; page++) {
        if (pages[page] != 0) {
            kinds[(*count)++] = (u16)(PORT_BOOK_DISC + page);
        }
    }
}

/* The lines where the picture of the disc's text has them (menu_creature_book_draw_entry's `pos`), further apart than ui_draw_text's */
void port_hook_book_text(int kind, void *colour) {
    enum { LEFT = 34, TOP = 155, LINE = 12, LETTERS = 32, NEW_LINE = 0, END = 0xffff };
    const PortBookPage *page = port_book_page_of_kind(kind);
    const u16 *from = page != NULL ? page->text : NULL;
    u16 line[LETTERS + 1];
    int y = TOP;

    release_lay_word_grid(RELEASE_BOOK_WORDS_X, RELEASE_BOOK_WORDS_Y, RELEASE_BOOK_WORDS_ROWS);
    while (from != NULL) {
        int count = 0;

        while (*from != NEW_LINE && *from != END && count < LETTERS) {
            line[count++] = *from++;
        }
        line[count] = END;
        ui_draw_text(line, LEFT, y, colour);
        y += LINE;
        from = *from == NEW_LINE ? from + 2 : NULL; /* (a code the game passes over follows it) */
    }
}
