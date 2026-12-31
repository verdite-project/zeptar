/*
 * The mods' magic in the game (port/include/port/magic.h has what it is). The game knows what an effect came of by its kind,
 * a byte with no room for a mod's: which magic is in each hand, and which one each effect came of, is kept here beside it.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <kf/lib/port_items.h>
#include <game/cd/cd.h>
#include <game/core/data.h>
#include <game/effect/effect.h>
#include <game/gfx/gfx.h>
#include <game/math/math.h>
#include <game/menu/menu.h>
#include <game/menu/equip.h>
#include <game/player/player.h>
#include <game/player/equip_slots.h>
#include <game/ui/text.h>
#include <port/magic.h>
#include <port/magic_hooks.h>
#include "release_text.h"
#include "st_magic.h"
#include "st_shots.h"

/* The running game's, so a part of its state (st_magic_state) */
static struct {
    u16 in_hand[2];
    u16 came_of[ST_EFFECT_SLOTS]; /* 0: none of the mods' */
    u16 shooting, running;        /* what an effect made now comes of; 0 as above */
} magic = { { EQUIP_NONE, EQUIP_NONE }, { 0 }, 0, 0 };

void st_magic_state(PortStateIo *io) {
    PORT_STATE(io, magic);
}

/* ---- What was cast ---- */

int st_magic_in_hand(int hand) {
    return magic.in_hand[hand != 0];
}

int st_magic_came_of(const StEffect *e) {
    return magic.came_of[e - effects.slots];
}

void st_magic_set_came_of(StEffect *e, int number) {
    magic.came_of[e - effects.slots] = (u16)number;
    st_shots_effect_made(e);
}

void st_magic_spawns_for(const StEffect *e) {
    magic.running = e != NULL ? magic.came_of[e - effects.slots] : 0;
}

int st_magic_of_effect(const StEffect *e) {
    const int slot = (int)(e - effects.slots);
    const int number = slot >= 0 && slot < ST_EFFECT_SLOTS ? magic.came_of[slot] : 0;

    return number != 0 && port_magic_like(number) == e->kind ? number : e->kind;
}

int st_magic_run(const StEffect *e) {
    magic.running = magic.came_of[e - effects.slots];
    return st_magic_of_effect(e);
}

void port_hook_effects_ran(void) {
    magic.running = 0;
}

void port_hook_magic_loaded(int number, int hand) {
    magic.in_hand[hand != 0] = (u16)number;
}

void port_hook_magic_shot(int kind, int hand) {
    const int number = st_magic_in_hand(hand);

    magic.shooting = port_magic_is_new(number) && port_magic_like(number) == kind ? (u16)number : 0;
    st_shots_firing(kind);
}

void port_hook_magic_shot_fired(void) {
    magic.shooting = 0;
    st_shots_fired();
}

void port_hook_effect_spawned(StEffect *e) {
    st_magic_set_came_of(e, magic.shooting != 0 ? magic.shooting : magic.running);
}

/* ---- Magic that is only seen ---- */

#define OF_THE_AREA 4 /* StEffect.flags: whose it is; one of the area's strikes only the area (effect_attack) */
#define HAND_MODELS 5 /* the bit that has the left hand's models */
#define SPAWNER 10
#define NO_MAGIC 255

/* As player_shoot_magic sends each off: units a tick, and its size in 4096ths */
static const struct {
    u8 kind;
    s16 speed, size;
} flights[] = {
    { EFFECT_KIND_EXPLOSIVE, 700, 4096 },      { EFFECT_KIND_CORROSIVE_ELEMENTS, 700, 2048 }, { EFFECT_KIND_DUAL_POISON, 700, 1024 },
    { EFFECT_KIND_BLAZE, 256, 1024 },          { EFFECT_KIND_FROZEN_HORNET, 384, 512 },       { EFFECT_KIND_BUBBLE_SHOWER, 256, 768 },
    { EFFECT_KIND_QUEEN_EYES, 512, 3072 },     { EFFECT_KIND_ICE_SABRE, 384, 8192 },          { EFFECT_KIND_JUDGEMENT, 384, 2048 },
    { EFFECT_KIND_CLEANSING_RAY, 320, 8192 },  { EFFECT_KIND_SLAYER, 768, 1024 },             { EFFECT_KIND_UNHOLY_SPIRITS, 320, 1024 },
};

int st_magic_show(int hand, VECTOR at, const VECTOR *direction) {
    const int number = st_magic_in_hand(hand), kind = viewer.magic_ids[hand != 0];
    const double x = direction->vx, y = direction->vy, z = direction->vz, length = __builtin_sqrt(x * x + y * y + z * z);
    SVECTOR velocity = { 0 }, rotation = { 0 };
    const StEffect *made;
    unsigned int i = 0;

    while (i < sizeof flights / sizeof flights[0] && flights[i].kind != kind) {
        i++;
    }
    if (kind == NO_MAGIC || i == sizeof flights / sizeof flights[0] || !(length > 0)) {
        return 0;
    }
    velocity.vx = (short)(x * flights[i].speed / length);
    velocity.vy = (short)(y * flights[i].speed / length);
    velocity.vz = (short)(z * flights[i].speed / length);
    vector_to_angles(velocity.vx, velocity.vy, velocity.vz, &rotation);
    magic.shooting = port_magic_is_new(number) && port_magic_like(number) == kind ? (u16)number : 0;
    made = effect_spawn(SPAWNER, (u8)(OF_THE_AREA | (hand != 0) << HAND_MODELS), (u8)kind, &at, &velocity, flights[i].size, &rotation, 0);
    magic.shooting = 0;
    if (made == NULL || made->flags == ST_EFFECT_FREE) {
        return 0;
    }
    if (port_magic_has_own_shot(number)) {
        effects.slots[made - effects.slots].rotation = rotation;
    }
    return 1;
}

/* ---- The equip screen's list ---- */

void port_hook_magic_listed(void) {
    const int is_right = equip_menu_state.slot == &viewer.equipment[EQUIP_SLOT_RIGHT_MAGIC];
    const int room = (int)(sizeof equip_magic_list.entries / sizeof equip_magic_list.entries[0]);
    unsigned short added[PORT_MAGIC_OF_RING];
    const int count = port_magic_of_ring(viewer.equipment[is_right ? EQUIP_SLOT_RIGHT_RING : EQUIP_SLOT_LEFT_RING], added);
    int i;

    for (i = 0; i < count && equip_magic_list.count < room; i++) {
        equip_magic_list.entries[equip_magic_list.count++] = added[i];
    }
}

/* ---- The status screen's grid: six columns of three cells, whose third the game does not show ---- */

#define GRID_CELLS 18
#define GRID_ROWS 3

static int is_shown(int cell) {
    return cell >= 0 && cell < GRID_CELLS && cell % GRID_ROWS != GRID_ROWS - 1;
}

/* The ring's added magic by cell, 0 none: in the order of the ring, where it has none of the disc's */
static void read_grid(u16 *cells) {
    const int left = 13; /* (the cursor's place: 6 the right hand's magic, 13 the left's) */
    const int ring = viewer.equipment[MENU_SCRATCH->cursor == left ? EQUIP_SLOT_LEFT_RING : EQUIP_SLOT_RIGHT_RING];
    const u32 bits = ring != EQUIP_NONE ? *ITEM_RING_BITS(MENU_SCRATCH->ring_magic_bits, ring) : 0;
    unsigned short added[PORT_MAGIC_OF_RING];
    const int count = port_magic_of_ring(ring, added);
    int cell, next = 0;

    for (cell = 0; cell < GRID_CELLS; cell++) {
        const int is_free = is_shown(cell) && (bits & (1u << cell)) == 0;

        cells[cell] = is_free && next < count ? added[next++] : 0;
    }
}

int st_magic_cell(int number) {
    u16 cells[GRID_CELLS];
    int cell;

    if (!port_magic_is_new(number)) {
        return number;
    }
    read_grid(cells);
    for (cell = 0; cell < GRID_CELLS; cell++) {
        if (cells[cell] == number) {
            return cell;
        }
    }
    return 0; /* (the ring no longer gives it) */
}

int st_magic_in_cell(int cell) {
    u16 cells[GRID_CELLS];

    if (!is_shown(cell)) {
        return cell;
    }
    read_grid(cells);
    return cells[cell] != 0 ? cells[cell] : cell;
}

int st_magic_cell_is_lit(const unsigned int *bits, int cell) {
    return port_magic_is_new(st_magic_in_cell(cell)) || (cell >= 0 && cell < GRID_CELLS && (*bits & (1u << cell)) != 0);
}

void port_hook_magic_grid(void) {
    const int left = 640, width = 48, height = 24; /* (where the grid's picture is in video memory, and a cell of it) */
    u16 cells[GRID_CELLS];
    int cell;

    read_grid(cells);
    for (cell = 0; cell < GRID_CELLS; cell++) {
        if (cells[cell] != 0) {
            DVECTOR at = { (short)(left + cell / GRID_ROWS * width), (short)(cell % GRID_ROWS * height) };

            cd_read_member(ARCHIVE_EQUIP, port_magic_file(cells[cell], PORT_MAGIC_ICON), (u_long *)cd_file_buffer);
            tim_load_images_at((u_long *)cd_file_buffer, &at, NULL, 1);
        }
    }
}

void port_hook_magic_words(int number) {
    const int x = 16, y = 152; /* (under its name, where the disc's pictures have theirs) */
    const unsigned short *words = port_magic_text(number, PORT_ITEM_DESCRIPTION, PORT_ITEM_FONT_WIDE);

    release_lay_word_grid(RELEASE_ITEM_WORDS_X, RELEASE_ITEM_WORDS_Y, RELEASE_ITEM_WORDS_ROWS);
    if (words != NULL) {
        ui_draw_text((u16 *)words, x, y, &MENU_SCRATCH->style[0]);
    }
}
