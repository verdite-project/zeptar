/*
 * The mods' scripts and the game (port/include/port/scripts.h): what happens told to them, from the decomp's hooks
 * (port/include/port/script_hooks.h) and once a frame of play, and the functions they call.
 *
 * A script's call runs on Godot's thread while the game waits, so it reads and changes the game's globals as the game's
 * own code does; what waits for the disc or a vblank (a warp) is asked for and done at the next frame.
 *
 * Creatures are told of by comparing each frame with the last: whatever fills or empties a place in table A (spawns,
 * area loads, saves, a script's own hurt), the scripts hear of it once. The hooks only add what a frame would miss: one
 * replaced within it, or choosing what to do before the next.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/area/area.h>
#include <game/area/area_ids.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <game/anim/anim.h>
#include <game/creature/creature.h>
#include <game/effect/effect.h>
#include <game/item/item.h>
#include <game/menu/menu.h>
#include <game/menu/menu_ids.h>
#include <game/player/player.h>
#include <game/player/equip_slots.h>
#include <game/player/player_ids.h>
#include <game/sound/sound.h>
#include <port/area_room.h>
#include <port/areas.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/host.h>
#include <port/magic.h>
#include <port/mod_menu.h>
#include <port/mod_pages.h>
#include <port/mod_settings.h>
#include <port/screen_pictures.h>
#include <port/screen_texts.h>
#include <port/names.h>
#include <port/player_moves.h>
#include <port/savestate.h>
#include <port/script_hooks.h>
#include <port/scripts.h>

#include "st_ailments.h"
#include "st_gear.h"
#include "st_magic.h"
#include "st_shots.h"

#define CREATURES CREATURE_ROOM
#define LIVES (1 << 24) /* (a handle fits an int) */
#define OBJECTS OBJECT_ROOM
#define OBJECT_SOUNDS 1108 /* the first of the sounds objects make (objects_update) */
#define OBJECTS_AN_AREA 4096 /* (an object's number: its area * this + its place) */
#define EVENT_FLAGS 32
#define LONGEST_FRAME 10     /* vblanks: a longer one had a menu, a talk or a load in it, which is not time in play */
#define EYES 1600           /* the viewer is this far above its feet */
#define UNITS_A_METRE 1000.0
#define NO_MAGIC 255 /* viewer.magic_ids, shot_magic */
#define MOST_MP 0x7fff
#define TURN 4096
#define TICKS_A_SECOND 20.0
#define MOST_PUSH_M_S 30.0
#define MOST_SHOT_M_S 40.0
#define MOST_SHOT_SIZE 700 /* percent */
#define MOST_SHOT_TIME_MS 60000
#define MS_A_TICK 50
#define MOST_PACE_ASKED 400 /* more than PORT_PACE_MOST is that */
#define LONGEST_SHOT_S 600.0
#define SCRIPT_DONE 255     /* Creature.script_state: no script runs */
#define SCRIPT_KEPT 240     /* one that is not to be replaced */
#define SCRIPT_BEGUN 0
#define NO_OBJECT 0xffff    /* AreaObject.type: a free place */

static struct {
    int life; /* which creature of this place: in its handle, so an old handle is not the new creature's */
    int told;          /* the scripts know it */
    int told_dying;
    int roams;       /* a script moved it or sends it somewhere: the game's own creatures stand still outside their region */
    int home_region; /* while it roams: the region it had */
    int turned;      /* a script turned it since it last chose: to `heading`, over what the game's choice turns it to */
    s16 heading;
} places[CREATURES];
static int told_area = -1;
static u16 told_gear[ST_GEAR_PLACES]; /* 0: nothing, else the item and one */
static unsigned int told_vblank;
static int invincible;
static int is_launching;       /* a script's launch(): magic that costs nothing, and that no script is asked about */
static int forced_damage = -1; /* a script's hurt(): what creature_take_damage takes, whatever the creature resists */
static StWarp warp;
static int warp_asked;

/* ---- What happens ------------------------------------------------------------------------------------------------ */

/* (the leaves of doors between areas: no script is told of them) */
static int is_door_leaf(int place) {
    return place >= 56 && place < PORT_CREATURES_DISC;
}

static int handle_of(int place) {
    return place + CREATURES * places[place].life;
}

static PortScriptsInt tell(PortScriptsEvent event, PortScriptsInt a, PortScriptsInt b, PortScriptsInt c, int count, PortScriptsInt otherwise) {
    PortScriptsInt args[3];

    args[0] = a;
    args[1] = b;
    args[2] = c;
    return port_scripts_event(event, args, count, otherwise);
}

static int in_play(const Creature *e) {
    return e->spawn_chance != 0xff &&
        (e->state == CREATURE_STATE_ACTIVE || e->state == CREATURE_STATE_ACTIVE_NEAR || e->state == CREATURE_STATE_DYING);
}

static void see_dying(int place) {
    if (places[place].told && !places[place].told_dying && vis_table_a.entries[place].state == CREATURE_STATE_DYING) {
        places[place].told_dying = 1;
        tell(PORT_SCRIPTS_CREATURE_KILLED, handle_of(place), 0, 0, 1, 0);
    }
}

static void roam(int place) {
    if (!places[place].roams) {
        places[place].roams = 1;
        places[place].home_region = vis_table_a.entries[place].region;
    }
}

static void keep_orders(int place) {
    Creature *e = &vis_table_a.entries[place];

    if (places[place].roams) {
        e->region = vis_records[e->block].region;
    }
    if (places[place].turned) {
        e->target_heading = e->unk5A = places[place].heading;
    }
}

static void forget_orders(int place) {
    if (places[place].roams) {
        vis_table_a.entries[place].region = places[place].home_region;
    }
    places[place].roams = places[place].turned = 0;
}

static void forget(int place) {
    forget_orders(place);
    if (places[place].told) {
        places[place].told = 0;
        tell(PORT_SCRIPTS_CREATURE_GONE, handle_of(place), 0, 0, 1, 0);
    }
}

static void meet(int place) {
    if (!places[place].told && !is_door_leaf(place)) {
        places[place].told = 1;
        places[place].told_dying = 0;
        places[place].life = (places[place].life + 1) % LIVES;
        tell(PORT_SCRIPTS_CREATURE_SPAWNED, handle_of(place), place, vis_table_a.entries[place].type, 3, 0);
    }
}

static int place_of(const Creature *e) {
    return (int)(e - vis_table_a.entries);
}

static void compare_creatures(void) {
    int i;

    for (i = 0; i < CREATURES; i++) {
        if (in_play(&vis_table_a.entries[i])) {
            meet(i);
            see_dying(i);
            keep_orders(i);
        } else {
            forget(i);
        }
    }
}

static void compare_gear(void) {
    int i;

    for (i = 0; i < ST_GEAR_PLACES; i++) {
        const int slot = st_gear_slot(i), before = told_gear[i];
        const u16 now = (u16)(viewer.equipment[slot] + 1); /* (EQUIP_NONE: 0) */

        if (now != before) {
            told_gear[i] = now;
            tell(PORT_SCRIPTS_GEAR_CHANGED, slot, now - 1, before - 1, 3, 0);
        }
    }
}

int st_scripts_frame(void) {
    unsigned int since = port_vblank_count - told_vblank;
    int i, page, choice, shot;

    if (port_scripts_take_game()) {
        for (i = 0; i < CREATURES; i++) {
            places[i].told = places[i].roams = places[i].turned = 0; /* (the scripts have dropped them) */
        }
        told_area = -1;
        for (i = 0; i < ST_GEAR_PLACES; i++) {
            told_gear[i] = 0;
        }
        since = 0;
        tell(PORT_SCRIPTS_LOADED, 0, 0, 0, 0, 0);
    }
    told_vblank = port_vblank_count;
    port_screen_texts_in_play(port_vblank_count);
    if (since > LONGEST_FRAME) {
        since = LONGEST_FRAME;
    }
    if (area_state.loaded_area != told_area && area_state.loaded_area != AREA_NONE) { /* (AREA_NONE while one loads) */
        for (i = 0; i < CREATURES; i++) {
            forget(i);
        }
        told_area = area_state.loaded_area;
        tell(PORT_SCRIPTS_AREA_ENTERED, told_area, 0, 0, 1, 0);
    }
    if (told_area >= 0) {
        compare_creatures();
    }
    compare_gear();
    for (i = 0; i < port_mods_key_count(); i++) {
        int presses = port_controls_take_presses(port_mods_key(i).action);

        while (presses-- > 0) {
            tell(PORT_SCRIPTS_KEY_PRESSED, i, 0, 0, 1, 0);
        }
    }
    while (port_mod_pages_take_answer(&page, &choice)) {
        tell(PORT_SCRIPTS_PAGE_ANSWERED, page, choice, 0, 2, 0);
    }
    while ((shot = st_shots_take_new()) != 0) {
        tell(PORT_SCRIPTS_SHOT_FIRED, shot, st_magic_of_effect(st_shot_effect(shot)), 0, 2, 0);
    }
    tell(PORT_SCRIPTS_FRAME, since, 0, 0, 1, 0);
    st_mod_menu_run();
    st_gear_run();
    if (warp_asked) {
        warp_asked = 0;
        player_warp(&warp, 0);
        return 1;
    }
    return 0;
}

void port_hook_player_hurt(int *lost) {
    if (invincible) {
        *lost = 0;
    }
    if (*lost > 0 && viewer.state != VIEWER_STATE_DYING) {
        *lost = (int)tell(PORT_SCRIPTS_PLAYER_HURT, *lost, 0, 0, 1, *lost);
    }
}

/* -1: the weapon's, or the shot of a bow in the hand. An effect hurts while it is the one being run (effect_emit_current). */
static int magic_of_hit(int kind) {
    const int by_effect = 1;

    return kind == by_effect && effects.cur != NULL && effects.cur->kind < ST_NAMES_SPELLS ? st_magic_of_effect(effects.cur) : -1;
}

void port_hook_creature_hurt(Creature *e, int kind, int *lost) {
    if (forced_damage >= 0) {
        *lost = forced_damage;
        return;
    }
    if (places[place_of(e)].told) {
        *lost = (int)tell(PORT_SCRIPTS_CREATURE_HURT, handle_of(place_of(e)), *lost, magic_of_hit(kind), 3, *lost);
    }
}

void port_hook_creature_spawned(Creature *e) {
    port_creature_has_come((int)(e - vis_table_a.entries));
    forget(place_of(e)); /* (another in its place: met at the next frame, when it is whole) */
}

void port_hook_creature_gone(Creature *e) {
    forget(place_of(e));
}

int port_scripts_turn_creature(const Creature *e) {
    return places[place_of(e)].turned;
}

int port_take_over_creature_choice(int *result, Creature *e) {
    if (e->script_state == SCRIPT_KEPT || e->script_state == SCRIPT_BEGUN) {
        return 0;
    }
    if (port_scripts_any() && told_area != area_state.loaded_area) {
        *result = 0;
        return 1; /* (it is there before the scripts know of the area: nothing until they can say what it does) */
    }
    meet(place_of(e));
    places[place_of(e)].turned = 0;
    if (places[place_of(e)].told) {
        tell(PORT_SCRIPTS_CREATURE_CHOOSING, handle_of(place_of(e)), 0, 0, 1, 0);
    }
    *result = 1;
    return e->script_state == SCRIPT_BEGUN; /* (creature_act was called) */
}

int port_skip_creature_examined(Creature *e) {
    const int place = place_of(e);

    meet(place);
    return places[place].told && tell(PORT_SCRIPTS_CREATURE_USED, handle_of(place), 1, 0, 2, 1) == 0;
}

void port_hook_item_used(int item, int *result) {
    *result = (int)tell(PORT_SCRIPTS_ITEM_USED, item, *result, 0, 2, *result);
}

void port_hook_item_picked_up(int item) {
    tell(PORT_SCRIPTS_ITEM_PICKED_UP, item, 0, 0, 1, 0);
}

void port_hook_magic_cast(int magic, int *cost) {
    int now = is_launching ? 0 : (int)tell(PORT_SCRIPTS_MAGIC_CAST, magic, *cost, 0, 2, *cost);

    *cost = now < 0 ? 0 : now > viewer.mp ? viewer.mp : now;
}

void st_scripts_object_used(int index) {
    tell(PORT_SCRIPTS_OBJECT_USED, (PortScriptsInt)area_state.loaded_area * OBJECTS_AN_AREA + index, 0, 0, 1, 0);
}

int st_scripts_parse_option(int argc, char **argv, int *i) {
    (void)argc;
    if (__builtin_strcmp(argv[*i], "--invincible") != 0) {
        return 0;
    }
    invincible = 1;
    return 1;
}

/* ---- What they ask ----------------------------------------------------------------------------------------------- */

typedef PortScriptsValue Value;

static const char *const kNumber = "it takes a number";
static const char *const kNoCreature = "that creature is gone";
static const char *const kNoObject = "that object's area is not the one the player is in";
static const char *const kNoAttribute = "the attributes are 0 to 13";
static const char *const kNoItem = "there is no such item";

static void give_int(Value *to, PortScriptsInt number) {
    to->type = PORT_SCRIPTS_INT;
    to->number = number;
}

static void give_bool(Value *to, int yes) {
    to->type = PORT_SCRIPTS_BOOL;
    to->number = yes != 0;
}

static void give_text(Value *to, const char *text) {
    to->type = PORT_SCRIPTS_TEXT;
    to->text = text != NULL ? text : "";
}

/* the game's space has y down, the editor's y up and z the other way (docs/AREA_FILES.md) */
static void give_place(Value *to, int x, int y, int z) {
    to->type = PORT_SCRIPTS_VECTOR;
    to->vector[0] = (float)(x / UNITS_A_METRE);
    to->vector[1] = (float)(-y / UNITS_A_METRE);
    to->vector[2] = (float)(-z / UNITS_A_METRE);
}

/* argument `n` as a whole number from `least` to `most` */
static int take_int(const Value *args, int count, int n, PortScriptsInt least, PortScriptsInt most, PortScriptsInt *out) {
    if (n >= count || args[n].type != PORT_SCRIPTS_INT || args[n].number < least || args[n].number > most) {
        return 0;
    }
    *out = args[n].number;
    return 1;
}

/* an item there is: its number, or a mod's by name */
static int take_item(const Value *args, int count, int n, PortScriptsInt *out) {
    if (n < count && args[n].type == PORT_SCRIPTS_TEXT) {
        *out = port_item_number(args[n].text);
        return *out >= 0;
    }
    return take_int(args, count, n, 0, port_items_limit() - 1, out) && (*out < ITEM_TYPES || port_item_is_new((int)*out));
}

/* an area there is: its number, or a mod's by name */
static int take_area(const Value *args, int count, int n, PortScriptsInt *out) {
    if (n < count && args[n].type == PORT_SCRIPTS_TEXT) {
        *out = port_area_number(args[n].text);
        return *out >= 0;
    }
    return take_int(args, count, n, 0, PORT_AREAS_ROOM - 1, out);
}

/* a place in the game's 128 cells each way */
static int take_place(const Value *args, int count, int n, VECTOR *out) {
    const double most = 128 * 4096;
    double at[3];
    int i;

    if (n >= count || args[n].type != PORT_SCRIPTS_VECTOR) {
        return 0;
    }
    at[0] = args[n].vector[0] * UNITS_A_METRE;
    at[1] = -args[n].vector[1] * UNITS_A_METRE;
    at[2] = -args[n].vector[2] * UNITS_A_METRE;
    for (i = 0; i < 3; i++) {
        if (!(at[i] >= 0 && at[i] < most)) {
            return 0;
        }
    }
    out->vx = (int)at[0];
    out->vy = (int)at[1];
    out->vz = (int)at[2];
    return 1;
}

static int take_vector(const Value *args, int count, int n, double least, double most) {
    int i;

    if (n >= count || args[n].type != PORT_SCRIPTS_VECTOR) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        if (!(args[n].vector[i] >= least && args[n].vector[i] <= most)) {
            return 0;
        }
    }
    return 1;
}

static void give_vector(Value *to, double x, double y, double z) {
    to->type = PORT_SCRIPTS_VECTOR;
    to->vector[0] = (float)x;
    to->vector[1] = (float)y;
    to->vector[2] = (float)z;
}

/* A speed in metres a second as units a tick */
static int speed_a_tick(double metres_a_second, double most) {
    double kept = metres_a_second > most ? most : metres_a_second < -most ? -most : metres_a_second;

    return kept == kept ? (int)(kept * UNITS_A_METRE / TICKS_A_SECOND) : 0; /* (not a number: none) */
}

static Creature *take_creature(const Value *args, int count) {
    PortScriptsInt handle;
    int place;

    if (!take_int(args, count, 0, 0, 0x7fffffffffffffff, &handle)) {
        return NULL;
    }
    place = (int)(handle % CREATURES);
    return places[place].told && handle_of(place) == handle ? &vis_table_a.entries[place] : NULL;
}

static AreaObject *take_object(const Value *args, int count) {
    PortScriptsInt number;
    AreaObject *b;

    if (!take_int(args, count, 0, 0, PORT_AREAS_ROOM * OBJECTS_AN_AREA - 1, &number) ||
        number / OBJECTS_AN_AREA != area_state.loaded_area || number % OBJECTS_AN_AREA >= OBJECTS) {
        return NULL;
    }
    b = &vis_table_b.entries[number % OBJECTS_AN_AREA];
    return b->type != NO_OBJECT ? b : NULL;
}

static const char *notice(const Value *args, int count, Value *result) {
    (void)result;
    if (count != 1 || args[0].type != PORT_SCRIPTS_TEXT) {
        return "it takes a text";
    }
    port_state_notify("%s", args[0].text);
    return NULL;
}

/* a page in the menu's window, the game held still: (title, words, choices one a line); its number, for the event that
 * answers it */
static const char *ask_page(const Value *args, int count, Value *result) {
    int page;

    if (count != 3 || args[0].type != PORT_SCRIPTS_TEXT || args[1].type != PORT_SCRIPTS_TEXT || args[2].type != PORT_SCRIPTS_TEXT) {
        return "it takes a title, words and choices, as texts";
    }
    page = port_mod_pages_add(args[0].text, args[1].text, args[2].text);
    if (page == 0) {
        return "16 pages wait already, or it has more than 64 choices";
    }
    give_int(result, page);
    return NULL;
}

/* (the mod, a key, the text, thousandths across and down) */
static const char *show_text(const Value *args, int count, Value *result) {
    PortScriptsInt across, down;

    (void)result;
    if (count != 5 || args[0].type != PORT_SCRIPTS_TEXT || args[1].type != PORT_SCRIPTS_TEXT || args[2].type != PORT_SCRIPTS_TEXT ||
        !take_int(args, count, 3, 0, PORT_SCREEN_TEXT_WHOLE, &across) || !take_int(args, count, 4, 0, PORT_SCREEN_TEXT_WHOLE, &down)) {
        return "it takes a mod, a name, a text, and a place within the picture";
    }
    return port_screen_text_set(args[0].text, args[1].text, args[2].text, (int)across, (int)down)
        ? NULL : "32 texts are shown already, or its name is too long";
}

static const char *show_picture(const Value *args, int count, Value *result) {
    const char *problem;
    PortScriptsInt at[4];
    PortPicturePlace place;
    int i;

    if (count != 7 || args[0].type != PORT_SCRIPTS_TEXT || args[1].type != PORT_SCRIPTS_TEXT || args[2].type != PORT_SCRIPTS_TEXT) {
        return "it takes a mod, a name, a file, a place within the screen, a height and how much is shown";
    }
    for (i = 0; i < 4; i++) {
        if (!take_int(args, count, 3 + i, 0, PORT_SCREEN_PICTURE_WHOLE, &at[i])) {
            return "a picture's place, height and part are 0 to 1000";
        }
    }
    place.across = (int)at[0];
    place.down = (int)at[1];
    place.height = (int)at[2];
    place.part = (int)at[3];
    problem = port_screen_picture_set(args[0].text, args[1].text, args[2].text, &place);
    give_bool(result, problem == NULL);
    return problem;
}

static const char *hide_picture(const Value *args, int count, Value *result) {
    (void)result;
    if (count != 2 || args[0].type != PORT_SCRIPTS_TEXT || args[1].type != PORT_SCRIPTS_TEXT) {
        return "it takes a mod and a name";
    }
    port_screen_picture_remove(args[0].text, args[1].text);
    return NULL;
}

/* ---- The shots of the player's magic (st_shots.h) ---- */

static const char *const kNoShot = "that shot is gone";

static StEffect *take_shot(const Value *args, int count) {
    PortScriptsInt shot;

    return take_int(args, count, 0, 1, 0x7fffffff, &shot) ? st_shot_effect((int)shot) : NULL;
}

/* argument 1 */
static int take_shot_velocity(const Value *args, int count, SVECTOR *out) {
    if (count < 2 || args[1].type != PORT_SCRIPTS_VECTOR) {
        return 0;
    }
    out->vx = (short)speed_a_tick(args[1].vector[0], MOST_SHOT_M_S);
    out->vy = (short)speed_a_tick(-args[1].vector[1], MOST_SHOT_M_S);
    out->vz = (short)speed_a_tick(-args[1].vector[2], MOST_SHOT_M_S);
    out->pad = 0;
    return 1;
}

static const char *shot_is_flying(const Value *args, int count, Value *result) {
    give_bool(result, take_shot(args, count) != NULL);
    return NULL;
}

static const char *shot_position(const Value *args, int count, Value *result) {
    const StEffect *e = take_shot(args, count);

    if (e == NULL) {
        return kNoShot;
    }
    give_place(result, e->position.vx, e->position.vy, e->position.vz);
    return NULL;
}

static const char *shot_move_to(const Value *args, int count, Value *result) {
    StEffect *e = take_shot(args, count);
    VECTOR to;

    (void)result;
    if (e == NULL) {
        return kNoShot;
    }
    if (!take_place(args, count, 1, &to)) {
        return "that is no place in the area";
    }
    e->position.vx = to.vx;
    e->position.vy = to.vy;
    e->position.vz = to.vz;
    return NULL;
}

static const char *shot_velocity(const Value *args, int count, Value *result) {
    const StEffect *e = take_shot(args, count);

    if (e == NULL) {
        return kNoShot;
    }
    give_place(result, e->velocity.vx * (int)TICKS_A_SECOND, e->velocity.vy * (int)TICKS_A_SECOND, e->velocity.vz * (int)TICKS_A_SECOND);
    return NULL;
}

static const char *shot_set_velocity(const Value *args, int count, Value *result) {
    StEffect *e = take_shot(args, count);
    SVECTOR velocity;

    (void)result;
    if (e == NULL) {
        return kNoShot;
    }
    if (!take_shot_velocity(args, count, &velocity)) {
        return "a shot's velocity is a direction with a length";
    }
    st_shot_set_velocity(e, &velocity);
    return NULL;
}

static const char *shot_size(const Value *args, int count, Value *result) {
    const StEffect *e = take_shot(args, count);

    if (e == NULL) {
        return kNoShot;
    }
    give_int(result, st_shot_size(e));
    return NULL;
}

static const char *shot_set_size(const Value *args, int count, Value *result) {
    StEffect *e = take_shot(args, count);
    PortScriptsInt percent;

    (void)result;
    if (e == NULL) {
        return kNoShot;
    }
    if (!take_int(args, count, 1, 1, MOST_SHOT_SIZE, &percent)) {
        return "a shot's size is over 0 and up to 7";
    }
    st_shot_set_size(e, (int)percent);
    return NULL;
}

static const char *shot_time_left_ms(const Value *args, int count, Value *result) {
    const StEffect *e = take_shot(args, count);

    if (e == NULL) {
        return kNoShot;
    }
    give_int(result, (PortScriptsInt)e->life * MS_A_TICK);
    return NULL;
}

static const char *shot_set_time_left_ms(const Value *args, int count, Value *result) {
    StEffect *e = take_shot(args, count);
    PortScriptsInt ms;

    (void)result;
    if (e == NULL) {
        return kNoShot;
    }
    if (!take_int(args, count, 1, 0, MOST_SHOT_TIME_MS, &ms)) {
        return "a shot's time left is up to 60 seconds";
    }
    e->life = (s16)(ms / MS_A_TICK);
    return NULL;
}

/* -> the new one, 0: no room */
static const char *shot_split(const Value *args, int count, Value *result) {
    const StEffect *e = take_shot(args, count);
    SVECTOR velocity;

    if (e == NULL) {
        return kNoShot;
    }
    if (!take_shot_velocity(args, count, &velocity)) {
        return "split takes the new shot's velocity";
    }
    give_int(result, st_shot_split(e, &velocity));
    return NULL;
}

static const char *shot_end(const Value *args, int count, Value *result) {
    StEffect *e = take_shot(args, count);

    (void)result;
    if (e != NULL) {
        e->flags = ST_EFFECT_FREE;
    }
    return NULL;
}

static const char *hold_for_button(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    give_bool(result, st_mod_menu_ask());
    return NULL;
}

static const char *show_hud(const Value *args, int count, Value *result) {
    (void)result;
    if (count != 1 || args[0].type != PORT_SCRIPTS_BOOL) {
        return "it takes whether the HUD is shown";
    }
    port_hud_show(args[0].number != 0);
    return NULL;
}

static const char *give(const Value *args, int count, Value *result) {
    PortScriptsInt item, many;

    if (!take_item(args, count, 0, &item) || !take_int(args, count, 1, 1, 99, &many)) {
        return "it takes an item and how many, 1 to 99";
    }
    while (many-- > 0) {
        item_add((int)item);
    }
    give_int(result, inventory.counts[item].count);
    return NULL;
}

static const char *take(const Value *args, int count, Value *result) {
    PortScriptsInt item, many;

    if (!take_item(args, count, 0, &item) || !take_int(args, count, 1, 1, 99, &many)) {
        return "it takes an item and how many, 1 to 99";
    }
    if ((PortScriptsInt)inventory.counts[item].count < many) {
        give_bool(result, 0);
        return NULL;
    }
    while (many-- > 0) {
        item_take((int)item);
    }
    give_bool(result, 1);
    return NULL;
}

static const char *count_of(const Value *args, int count, Value *result) {
    PortScriptsInt item;

    if (!take_item(args, count, 0, &item)) {
        return kNoItem;
    }
    give_int(result, inventory.counts[item].count);
    return NULL;
}

static const char kNoMagic[] = "there is no such magic";
static const char kNoHand[] = "a hand is 0, the right, or 1";

/* A number, or the name of a mod's */
static int take_magic(const Value *args, int count, int n, PortScriptsInt *out) {
    if (n < count && args[n].type == PORT_SCRIPTS_TEXT) {
        *out = port_magic_number(args[n].text);
        return *out >= 0;
    }
    return take_int(args, count, n, 0, PORT_MAGIC_ROOM - 1, out) && (*out < PORT_MAGIC_DISC || port_magic_is_new((int)*out));
}

static const char *magic_name(const Value *args, int count, Value *result) {
    PortScriptsInt magic;

    if (!take_magic(args, count, 0, &magic)) {
        return kNoMagic;
    }
    give_text(result, st_names_spell((int)magic));
    return NULL;
}

static const char *magic_number(const Value *args, int count, Value *result) {
    if (count != 1 || args[0].type != PORT_SCRIPTS_TEXT) {
        return "it takes a name";
    }
    give_int(result, port_magic_number(args[0].text));
    return NULL;
}

static const char *magic_key(const Value *args, int count, Value *result) {
    PortScriptsInt magic;

    if (take_int(args, count, 0, -1, -1, &magic)) { /* (an empty hand's or slot's) */
        give_text(result, "");
        return NULL;
    }
    if (!take_magic(args, count, 0, &magic)) {
        return kNoMagic;
    }
    give_text(result, port_magic_is_new((int)magic) ? port_magic_key((int)magic) : "");
    return NULL;
}

/* (magic, place, direction) */
static const char *show_magic(const Value *args, int count, Value *result) {
    const double finely = 1000;
    PortScriptsInt magic;
    VECTOR at, toward;
    int hand;

    if (!take_magic(args, count, 0, &magic)) {
        return kNoMagic;
    }
    if (!take_place(args, count, 1, &at) || !take_vector(args, count, 2, -1000, 1000)) {
        return "it takes a magic, a place in the area and a direction";
    }
    toward.vx = (int)(args[2].vector[0] * finely);
    toward.vy = (int)(-args[2].vector[1] * finely);
    toward.vz = (int)(-args[2].vector[2] * finely);
    for (hand = 0; hand < 2; hand++) {
        if (viewer.magic_ids[hand] != NO_MAGIC && st_magic_in_hand(hand) == (int)magic) {
            give_bool(result, st_magic_show(hand, at, &toward));
            return NULL;
        }
    }
    give_bool(result, 0);
    return NULL;
}

/* 0 the right hand's, 1 the left's; -1 none */
static const char *magic_in_hand(const Value *args, int count, Value *result) {
    PortScriptsInt hand;
    int magic;

    if (!take_int(args, count, 0, 0, 1, &hand)) {
        return kNoHand;
    }
    magic = st_magic_in_hand((int)hand);
    give_int(result, magic == EQUIP_NONE ? -1 : magic);
    return NULL;
}

static const char *item_name(const Value *args, int count, Value *result) {
    PortScriptsInt item;

    if (!take_item(args, count, 0, &item)) {
        return kNoItem;
    }
    give_text(result, st_names_item((int)item));
    return NULL;
}

static const char *item_number(const Value *args, int count, Value *result) {
    if (count != 1 || args[0].type != PORT_SCRIPTS_TEXT) {
        return "it takes a name";
    }
    give_int(result, port_item_number(args[0].text));
    return NULL;
}

static const char *item_key(const Value *args, int count, Value *result) {
    PortScriptsInt item;

    if (take_int(args, count, 0, -1, -1, &item)) { /* (an empty hand's or slot's) */
        give_text(result, "");
        return NULL;
    }
    if (!take_item(args, count, 0, &item)) {
        return kNoItem;
    }
    give_text(result, port_item_is_new((int)item) ? port_item_key((int)item) : "");
    return NULL;
}

static const char *area_name(const Value *args, int count, Value *result) {
    PortScriptsInt area;

    if (!take_area(args, count, 0, &area)) {
        return "there is no such area";
    }
    give_text(result, st_names_area((int)area));
    return NULL;
}

/* "my-mod/sunken_hall", "" of an area that only has a number */
static const char *area_key(const Value *args, int count, Value *result) {
    PortScriptsInt area;

    if (!take_area(args, count, 0, &area)) {
        return "there is no such area";
    }
    give_text(result, port_area_key((int)area));
    return NULL;
}

/* (a name) its number, -1: there is none */
static const char *area_number(const Value *args, int count, Value *result) {
    if (count != 1 || args[0].type != PORT_SCRIPTS_TEXT) {
        return "it takes an area's name";
    }
    give_int(result, port_area_number(args[0].text));
    return NULL;
}

static const char *attribute_name(const Value *args, int count, Value *result) {
    PortScriptsInt which;

    if (!take_int(args, count, 0, 0, ATTRIBUTES - 1, &which)) {
        return kNoAttribute;
    }
    give_text(result, st_names_message(0, MSG_ATTR_STRENGTH + (int)which));
    return NULL;
}

static const char *area(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    give_int(result, area_state.loaded_area);
    return NULL;
}

static const char *play_sound(const Value *args, int count, Value *result) {
    PortScriptsInt sound, volume;

    (void)result;
    if (!take_int(args, count, 0, 0, 0x7fff, &sound) || !take_int(args, count, 1, 0, 128, &volume)) {
        return "it takes a sound and a volume, 0 to 128";
    }
    sound_play((int)sound, (int)volume);
    return NULL;
}

static const char *flag(const Value *args, int count, Value *result) {
    PortScriptsInt number;

    if (!take_int(args, count, 0, 0, EVENT_FLAGS - 1, &number)) {
        return "the game's flags are 0 to 31";
    }
    give_bool(result, (game_progress.event_flags.word >> number & 1) != 0);
    return NULL;
}

/* (kind: a number of the disc's creature book, or "my-mod/stone_maid") the book has its page */
static const char *kind_is_met(const Value *args, int count, Value *result) {
    PortScriptsInt kind;

    if (take_int(args, count, 0, 0, PORT_BOOK_DISC - 1, &kind)) {
        give_bool(result, (game_progress.creature_kind_bits[0][kind / 32] >> (kind % 32) & 1) != 0);
        return NULL;
    }
    if (count != 1 || args[0].type != PORT_SCRIPTS_TEXT || port_thing_number(PORT_THING_PAGE, 0, args[0].text) < 0) {
        return "the creature book has no such page";
    }
    give_bool(result, port_thing_state(PORT_THING_PAGE, 0, port_thing_number(PORT_THING_PAGE, 0, args[0].text)) != 0);
    return NULL;
}

static const char *set_flag(const Value *args, int count, Value *result) {
    PortScriptsInt number;

    (void)result;
    if (!take_int(args, count, 0, 0, EVENT_FLAGS - 1, &number) || count != 2 || args[1].type != PORT_SCRIPTS_BOOL) {
        return "it takes a flag, 0 to 31, and true or false";
    }
    if (args[1].number) {
        game_progress.event_flags.word |= 1u << number;
    } else {
        game_progress.event_flags.word &= ~(1u << number);
    }
    return NULL;
}

/* where one comes into a mod's area, if it says so */
static int take_start(int area, VECTOR *at, PortScriptsInt *heading) {
    const PortAddedArea *added = port_areas_added(area);

    if (added == NULL || !added->has_start) {
        return 0;
    }
    at->vx = added->start[0];
    at->vy = added->start[1];
    at->vz = added->start[2];
    *heading = added->heading;
    return 1;
}

/* (area, where the feet stand, heading), or the area alone, one of the mods' that has a start: done at the next frame, with
 * the game's own fade and load */
static const char *warp_to(const Value *args, int count, Value *result) {
    PortScriptsInt to_area, heading;
    VECTOR at;

    (void)result;
    if (!take_area(args, count, 0, &to_area) || !port_areas_has((int)to_area)) {
        return "there is no such area";
    }
    if (count == 1 ? !take_start((int)to_area, &at, &heading)
                   : !take_place(args, count, 1, &at) || !take_int(args, count, 2, 0, TURN - 1, &heading)) {
        return "it takes an area, a place in it and a heading; an area alone when it has a start of its own";
    }
    at.vy -= EYES;
    if (at.vy < 0) {
        return "that place is above the world";
    }
    warp.area = (u8)to_area;
    warp.x = (u8)(at.vx >> 12);
    warp.y = (u8)(at.vy >> 12);
    warp.z = (u8)(at.vz >> 12);
    warp.dx = (s16)(at.vx & 0xfff);
    warp.dy = (s16)(at.vy & 0xfff);
    warp.dz = (s16)(at.vz & 0xfff);
    warp.yaw = (u16)heading;
    warp_asked = 1;
    return NULL;
}

/* ---- The end ---- */

/* game_loop.c's values of game_exit_request */
#define EXIT_TITLE 2
#define EXIT_ENDING 3

/* ("title" or "ending": where to) */
static const char *leave_game(const Value *args, int count, Value *result) {
    (void)result;
    if (count != 1 || args[0].type != PORT_SCRIPTS_TEXT || (__builtin_strcmp(args[0].text, "title") != 0 && __builtin_strcmp(args[0].text, "ending") != 0)) {
        return "one leaves for the \"title\" or the \"ending\"";
    }
    game_exit_request = __builtin_strcmp(args[0].text, "title") == 0 ? EXIT_TITLE : EXIT_ENDING;
    return NULL;
}

/* ---- A film: the camera where a mod puts it (port/cinematic.h) ---- */

/* argument `n` as a number from `least` to `most` */
static int take_real(const Value *args, int count, int n, double least, double most, double *out) {
    if (n < count && args[n].type == PORT_SCRIPTS_INT) {
        *out = (double)args[n].number;
    } else if (n < count && args[n].type == PORT_SCRIPTS_FLOAT) {
        *out = args[n].real;
    } else {
        return 0;
    }
    return *out >= least && *out <= most; /* (a NaN is not) */
}

static const char *film(const Value *args, int count, Value *result) {
    PortCinematicPose to;
    double heading, down, seconds;
    VECTOR at;

    if (!take_place(args, count, 0, &at) || !take_real(args, count, 1, -360.0, 360.0, &heading) ||
        !take_real(args, count, 2, -90.0, 90.0, &down) || !take_real(args, count, 3, 0.0, LONGEST_SHOT_S, &seconds)) {
        return "it takes a place in the world, a heading, how far down it looks in degrees, and at most 600 seconds";
    }
    to.eye[0] = at.vx;
    to.eye[1] = at.vy;
    to.eye[2] = at.vz;
    to.yaw = heading * TURN / 360.0;
    to.pitch = down * TURN / 360.0;
    port_cinematic_shot(&to, seconds);
    give_bool(result, 1);
    return NULL;
}

static const char *end_film(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    (void)result;
    port_cinematic_film_end();
    return NULL;
}

static const char *is_filming(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    give_bool(result, port_cinematic_filming());
    return NULL;
}

/* ---- The player ---- */

/* numbers by name, for player_get and player_set; `most`: the number it may not pass when set (NULL: only read) */
static const struct {
    const char *name;
    u16 *at;
    const u16 *most;
} player_numbers[] = {
    {"hp", &viewer.hp, &viewer.max_hp},
    {"max_hp", &viewer.max_hp, NULL},
    {"mp", &viewer.mp, &viewer.max_mp},
    {"max_mp", &viewer.max_mp, NULL},
    {"kills", &viewer.creatures_killed, NULL},
    {"items_found", &viewer.items_found, NULL},
};
#define PLAYER_NUMBERS (sizeof player_numbers / sizeof player_numbers[0])

static int player_number(const Value *args, int count) {
    int i;

    for (i = 0; count > 0 && args[0].type == PORT_SCRIPTS_TEXT && i < (int)PLAYER_NUMBERS; i++) {
        if (__builtin_strcmp(args[0].text, player_numbers[i].name) == 0) {
            return i;
        }
    }
    return -1;
}

static const char *player_get(const Value *args, int count, Value *result) {
    int i = player_number(args, count);

    if (i < 0) {
        return "the player has no such number";
    }
    give_int(result, *player_numbers[i].at);
    return NULL;
}

static const char *player_set(const Value *args, int count, Value *result) {
    int i = player_number(args, count);
    PortScriptsInt to;

    (void)result;
    if (i < 0 || player_numbers[i].most == NULL || !take_int(args, count, 1, 0, 0x7fffffff, &to)) {
        return "the player has no such number to set";
    }
    if (player_numbers[i].at == &viewer.hp && to == 0) {
        player_kill(0);
        return NULL;
    }
    *player_numbers[i].at = (u16)(to < *player_numbers[i].most ? to : *player_numbers[i].most);
    viewer.hud_redraw = 2;
    return NULL;
}

static const char *player_hurt(const Value *args, int count, Value *result) {
    PortScriptsInt lost;

    (void)result;
    if (!take_int(args, count, 0, 0, 0x7fff, &lost)) {
        return kNumber;
    }
    player_take_damage((int)lost, 0, NULL);
    return NULL;
}

static const char *player_position(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    give_place(result, viewer.position.vx, viewer.position.vy + EYES, viewer.position.vz);
    return NULL;
}

static const char *player_heading(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    give_int(result, viewer.view_rot.vy & (TURN - 1));
    return NULL;
}

static const char *player_pace(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    give_int(result, port_player_pace());
    return NULL;
}

static const char *player_set_pace(const Value *args, int count, Value *result) {
    PortScriptsInt percent;

    (void)result;
    if (!take_int(args, count, 0, 0, MOST_PACE_ASKED, &percent)) {
        return "the player's pace is a percentage from 0 on";
    }
    port_player_set_pace((int)percent);
    return NULL;
}

static const char *player_push(const Value *args, int count, Value *result) {
    (void)result;
    if (count < 1 || args[0].type != PORT_SCRIPTS_VECTOR) {
        return "push takes a speed";
    }
    port_player_push(speed_a_tick(args[0].vector[0], MOST_PUSH_M_S), speed_a_tick(args[0].vector[1], MOST_PUSH_M_S), speed_a_tick(-args[0].vector[2], MOST_PUSH_M_S));
    return NULL;
}

static const char *player_on_ground(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    give_bool(result, port_player_on_ground());
    return NULL;
}

static const char *player_moves_as_before(const Value *args, int count, Value *result) {
    (void)args;
    (void)count;
    (void)result;
    port_player_moves_as_before();
    return NULL;
}

/* the item in slot 0..20 (game/player/equip_slots.h), -1 none */
static const char *player_equipment(const Value *args, int count, Value *result) {
    PortScriptsInt slot;
    u16 item;

    if (!take_int(args, count, 0, 0, EQUIP_SLOTS - 1, &slot)) {
        return "the slots are 0 to 20";
    }
    item = viewer.equipment[slot];
    give_int(result, item < port_items_limit() ? item : -1);
    return NULL;
}

static const char *const kNoPlace = "it is not worn there";

/* an item, a slot, -1: where it goes -> whether it is on: false when the player has none, or it is broken */
static const char *player_equip(const Value *args, int count, Value *result) {
    PortScriptsInt item, slot;

    if (!take_item(args, count, 0, &item)) {
        return kNoItem;
    }
    if (!take_int(args, count, 1, ST_GEAR_ANY_PLACE, EQUIP_SLOTS - 1, &slot) ||
        (slot != ST_GEAR_ANY_PLACE && !st_gear_fits((int)item, (int)slot))) {
        return kNoPlace;
    }
    give_bool(result, st_gear_put_on((int)item, (int)slot));
    return NULL;
}

static const char *player_take_off(const Value *args, int count, Value *result) {
    PortScriptsInt slot;
    int i;

    (void)result;
    if (!take_int(args, count, 0, 0, EQUIP_SLOTS - 1, &slot)) {
        return kNoPlace;
    }
    for (i = 0; i < ST_GEAR_PLACES; i++) {
        if (st_gear_slot(i) == slot) {
            st_gear_take_off((int)slot);
            return NULL;
        }
    }
    return kNoPlace;
}

/* a hand, 0 the right one, a magic or -1 -> false when it has no ring on */
static const char *player_hold_magic(const Value *args, int count, Value *result) {
    PortScriptsInt hand, magic;

    if (!take_int(args, count, 0, 0, 1, &hand)) {
        return kNoHand;
    }
    if (take_int(args, count, 1, -1, -1, &magic)) {
        magic = EQUIP_NONE;
    } else if (!take_magic(args, count, 1, &magic)) {
        return kNoMagic;
    }
    give_bool(result, st_gear_hold_magic((int)hand, (int)magic));
    return NULL;
}

/* a hand: its magic is let go for no MP -> false when it has none, or its last one is still going out */
static const char *player_launch(const Value *args, int count, Value *result) {
    const u16 before = viewer.mp;
    PortScriptsInt hand;

    if (!take_int(args, count, 0, 0, 1, &hand)) {
        return kNoHand;
    }
    if (viewer.magic_ids[hand] == NO_MAGIC || viewer.shot_magic[hand] != NO_MAGIC) {
        give_bool(result, 0);
        return NULL;
    }
    is_launching = 1;
    viewer.mp = MOST_MP; /* (the game first looks whether there is enough) */
    player_cast_magic(viewer.magic_ids[hand], (u8)hand);
    viewer.mp = before;
    is_launching = 0;
    give_bool(result, viewer.shot_magic[hand] != NO_MAGIC);
    return NULL;
}

static const char *const kNoAilment = "there is no such ailment";

/* an ailment -> its strength, 0 the player does not have it */
static const char *player_ailment(const Value *args, int count, Value *result) {
    PortScriptsInt which;

    if (!take_int(args, count, 0, 0, ST_AILMENTS - 1, &which)) {
        return kNoAilment;
    }
    give_int(result, st_ailment_strength((int)which));
    return NULL;
}

static const char *player_ailment_left_ms(const Value *args, int count, Value *result) {
    PortScriptsInt which;

    if (!take_int(args, count, 0, 0, ST_AILMENTS - 1, &which)) {
        return kNoAilment;
    }
    give_int(result, (PortScriptsInt)st_ailment_ticks_left((int)which) * MS_A_TICK);
    return NULL;
}

static const char *player_afflict(const Value *args, int count, Value *result) {
    PortScriptsInt which, ms, strength;

    (void)result;
    if (!take_int(args, count, 0, 0, ST_AILMENTS - 1, &which)) {
        return kNoAilment;
    }
    if (!take_int(args, count, 1, 1, (PortScriptsInt)ST_AILMENT_LONGEST_TICKS * MS_A_TICK, &ms) || !take_int(args, count, 2, 1, 3, &strength)) {
        return "an ailment lasts up to 3000 seconds, at a strength of 1 to 3";
    }
    st_ailment_give((int)which, (int)strength, (int)ms / MS_A_TICK);
    return NULL;
}

static const char *player_cure(const Value *args, int count, Value *result) {
    PortScriptsInt which;

    (void)result;
    if (!take_int(args, count, 0, 0, ST_AILMENTS - 1, &which)) {
        return kNoAilment;
    }
    st_ailment_cure((int)which);
    return NULL;
}

/* attribute 0..13: its number now, with what is worn */
static const char *player_attribute(const Value *args, int count, Value *result) {
    PortScriptsInt which;

    if (!take_int(args, count, 0, 0, ATTRIBUTES - 1, &which)) {
        return kNoAttribute;
    }
    give_int(result, viewer.attributes[which]);
    return NULL;
}

/* raises (or lowers) it for good, as a kill does */
static const char *player_raise(const Value *args, int count, Value *result) {
    PortScriptsInt which, by;
    int now;

    (void)result;
    if (!take_int(args, count, 0, 0, ATTRIBUTES - 1, &which) || !take_int(args, count, 1, -999, 999, &by)) {
        return "it takes an attribute, 0 to 13, and by how much";
    }
    now = viewer.base_attributes[which] + (int)by;
    viewer.base_attributes[which] = (u16)(now < 0 ? 0 : now > 999 ? 999 : now);
    player_recalc_stats();
    return NULL;
}

/* ---- Creatures ---- */

static const char *creatures(const Value *args, int count, Value *result) {
    static char text[CREATURES * 24];
    int used = 0;
    int i;

    (void)args;
    (void)count;
    text[0] = 0;
    for (i = 0; i < CREATURES; i++) {
        if (places[i].told && used < (int)sizeof text) {
            used += __builtin_snprintf(text + used, sizeof text - used, "%d,", handle_of(i));
        }
    }
    give_text(result, text);
    return NULL;
}

static const char *creature_alive(const Value *args, int count, Value *result) {
    const Creature *e = take_creature(args, count);

    give_bool(result, e != NULL && e->state != CREATURE_STATE_DYING);
    return NULL;
}

typedef PortScriptsInt (*CreatureNumber)(const Creature *e);

static PortScriptsInt number_hp(const Creature *e) { return e->hp; }
static PortScriptsInt number_max_hp(const Creature *e) { return vis_table_a.types[e->type].max_hp; }
static PortScriptsInt number_kind(const Creature *e) {
    return vis_table_a.types[e->type].kind == 0xffff ? -1 : vis_table_a.types[e->type].kind;
}
static PortScriptsInt number_place(const Creature *e) { return place_of(e); }
static PortScriptsInt number_facing(const Creature *e) { return e->rotation.vy & (TURN - 1); }
static PortScriptsInt number_distance(const Creature *e) { return e->player_dist_xz; }
static PortScriptsInt number_action(const Creature *e) {
    return e->script != NULL && (e->script_state == 0 || e->script_state == SCRIPT_KEPT) ? e->command : -1;
}
static PortScriptsInt number_type(const Creature *e) { return e->type; }
static PortScriptsInt number_noticed(const Creature *e) { return e->status.bytes[1] == 1; }

static const struct {
    const char *name;
    CreatureNumber of;
} creature_numbers[] = {
    {"hp", number_hp}, {"max_hp", number_max_hp}, {"kind", number_kind}, {"place", number_place}, {"type", number_type},
    {"facing", number_facing}, {"player_distance", number_distance}, {"action", number_action},
    {"noticed", number_noticed},
};

static const char *creature_get(const Value *args, int count, Value *result) {
    const Creature *e = take_creature(args, count);
    int i;

    if (e == NULL) {
        return kNoCreature;
    }
    for (i = 0; count == 2 && args[1].type == PORT_SCRIPTS_TEXT && i < (int)(sizeof creature_numbers / sizeof creature_numbers[0]); i++) {
        if (__builtin_strcmp(args[1].text, creature_numbers[i].name) == 0) {
            give_int(result, creature_numbers[i].of(e));
            return NULL;
        }
    }
    return "a creature has no such number";
}

static const char *creature_name(const Value *args, int count, Value *result) {
    const Creature *e = take_creature(args, count);
    const char *name;

    if (e == NULL) {
        return kNoCreature;
    }
    name = port_creature_type_name(area_state.loaded_area, e->type);
    give_text(result, *name != 0 ? name : st_names_creature((int)number_kind(e)));
    return NULL;
}

static const char *creature_position(const Value *args, int count, Value *result) {
    const Creature *e = take_creature(args, count);

    if (e == NULL) {
        return kNoCreature;
    }
    give_place(result, e->position.vx, e->position.vy, e->position.vz);
    return NULL;
}

static const char *creature_set_hp(const Value *args, int count, Value *result) {
    Creature *e = take_creature(args, count);
    PortScriptsInt to;

    (void)result;
    if (e == NULL) {
        return kNoCreature;
    }
    if (!take_int(args, count, 1, 1, 0xffff, &to)) {
        return "its hit points are 1 to 65535 (hurt kills it)";
    }
    e->hp = (u16)to;
    return NULL;
}

/* as a hit of the player's, for that many hit points: it flinches, dies, drops and counts as one does. The player's own
 * luck and drains take no part. */
static const char *creature_hurt(const Value *args, int count, Value *result) {
    Creature *e = take_creature(args, count);
    u16 levels[9] = {500};
    PortScriptsInt lost;
    u8 luck = viewer.double_damage_chance, hp_drain = viewer.hp_drain_percent, mp_drain = viewer.mp_drain_percent;

    (void)result;
    if (e == NULL) {
        return kNoCreature;
    }
    if (!take_int(args, count, 1, 0, 0x7fff, &lost)) {
        return kNumber;
    }
    if (lost == 0 || e->state == CREATURE_STATE_DYING) {
        return NULL;
    }
    viewer.double_damage_chance = viewer.hp_drain_percent = viewer.mp_drain_percent = 0;
    forced_damage = (int)lost;
    creature_take_damage(e, 1, 5120, levels, 0);
    forced_damage = -1;
    viewer.double_damage_chance = luck;
    viewer.hp_drain_percent = hp_drain;
    viewer.mp_drain_percent = mp_drain;
    return NULL;
}

/* moves it there at once: the place is taken as given, floor or not */
static const char *creature_move_to(const Value *args, int count, Value *result) {
    Creature *e = take_creature(args, count);
    VECTOR to;

    (void)result;
    if (e == NULL) {
        return kNoCreature;
    }
    if (!take_place(args, count, 1, &to)) {
        return "that is no place in the area";
    }
    e->position.vx = to.vx;
    e->position.vy = to.vy;
    e->position.vz = to.vz;
    e->vertical_speed = 0;
    roam(place_of(e));
    return NULL;
}

/* what it turns to as its actions do; `now`: it faces there at once */
static const char *creature_turn(const Value *args, int count, Value *result) {
    Creature *e = take_creature(args, count);
    PortScriptsInt heading;

    (void)result;
    if (e == NULL) {
        return kNoCreature;
    }
    if (!take_int(args, count, 1, 0, TURN - 1, &heading) || count != 3 || args[2].type != PORT_SCRIPTS_BOOL) {
        return "it takes a heading and whether at once";
    }
    e->target_heading = e->unk5A = (s16)heading;
    places[place_of(e)].turned = 1;
    places[place_of(e)].heading = (s16)heading;
    if (args[2].number) {
        e->rotation.vy = (s16)heading;
    }
    return NULL;
}

/* the actions of its type, by the game's numbers for them, in its list's order: "2,16,32," */
static const char *creature_actions(const Value *args, int count, Value *result) {
    static char text[24 * 5];
    const Creature *e = take_creature(args, count);
    int used = 0;
    int i;

    if (e == NULL) {
        return kNoCreature;
    }
    text[0] = 0;
    for (i = 0; i < 24 && vis_table_a.types[e->type].scripts[i] != NULL; i++) {
        used += __builtin_snprintf(text + used, sizeof text - used, "%d,", vis_table_a.types[e->type].scripts[i]->command);
    }
    give_text(result, text);
    return NULL;
}

/* begins its action `n` of creature_actions (as the areas' creature_start_script does) */
static const char *creature_act(const Value *args, int count, Value *result) {
    Creature *e = take_creature(args, count);
    CreatureScript *const *scripts;
    PortScriptsInt n;
    int i;

    (void)result;
    if (e == NULL) {
        return kNoCreature;
    }
    if (!take_int(args, count, 1, 0, 23, &n)) {
        return "it has no such action";
    }
    scripts = vis_table_a.types[e->type].scripts;
    for (i = 0; i <= n; i++) {
        if (scripts[i] == NULL) {
            return "it has no such action";
        }
    }
    if (e->state == CREATURE_STATE_DYING) {
        return NULL;
    }
    e->prev_command = e->command;
    e->script_index = (u8)n;
    e->script = scripts[n];
    e->command = scripts[n]->command;
    e->anim = scripts[n]->anim;
    e->anim_step = scripts[n]->anim_step;
    e->anim_frame = e->anim_step >= 0 ? 0 : 4096; /* (one that plays backwards ends at 0) */
    e->script_state = SCRIPT_BEGUN;
    return NULL;
}

/* How far an action goes forward in 4096 of its steps a frame, 0 when it does not: by its command, where in its arguments the
 * direction is (creature_run_script_command) */
static int forward_speed(const CreatureScript *s) {
    int turned = s->command == 22 || (s->command >= 16 && s->command <= 18) ? s->arg.s[2]
        : s->command >= 19 && s->command <= 21 ? s->arg.s[3] : TURN / 2;
    int from_front = (turned + TURN / 2) & (TURN - 1);

    if (from_front < TURN * 3 / 8 || from_front > TURN * 5 / 8 || s->arg.s[0] <= 0) {
        return 0;
    }
    return s->arg.s[0] * (s->anim_step < 0 ? -s->anim_step : s->anim_step);
}

typedef enum { ORDER_WALK, ORDER_RUN, ORDER_STAND, ORDER_ATTACK, ORDER_SHOOT, ORDERS } Order;

static int does(const CreatureScript *s, Order order) {
    switch (order) {
    case ORDER_WALK:
    case ORDER_RUN:
        return forward_speed(s) > 0;
    case ORDER_STAND:
        return s->command <= 2;
    case ORDER_ATTACK:
        return s->command == 32;
    default:
        return s->command == 48;
    }
}

/* (creature, "walk", "run", "stand", "attack" or "shoot", which of those it has) -> the action's place for creature_act, -1
 * none. Its slowest way forward is its walk, its fastest its run. */
static const char *creature_find_action(const Value *args, int count, Value *result) {
    static const char *const names[ORDERS] = {"walk", "run", "stand", "attack", "shoot"};
    const Creature *e = take_creature(args, count);
    CreatureScript *const *scripts;
    PortScriptsInt which;
    int order = 0, found = -1, i;

    if (e == NULL) {
        return kNoCreature;
    }
    while (count == 3 && args[1].type == PORT_SCRIPTS_TEXT && order < ORDERS && __builtin_strcmp(args[1].text, names[order]) != 0) {
        order++;
    }
    if (order == ORDERS || !take_int(args, count, 2, 0, 23, &which)) {
        return "it takes walk, run, stand, attack or shoot, and which of them";
    }
    scripts = vis_table_a.types[e->type].scripts;
    for (i = 0; i < 24 && scripts[i] != NULL; i++) {
        if (!does(scripts[i], (Order)order)) {
            continue;
        }
        if (order == ORDER_WALK || order == ORDER_RUN) {
            int faster = found < 0 ? 0 : forward_speed(scripts[i]) - forward_speed(scripts[found]);

            if (found < 0 || (order == ORDER_RUN ? faster > 0 : faster < 0)) {
                found = i;
            }
        } else if (which-- == 0) {
            found = i;
            break;
        }
    }
    give_int(result, found);
    return NULL;
}

/* It may leave the region it lives in, until it is gone */
static const char *creature_roam(const Value *args, int count, Value *result) {
    const Creature *e = take_creature(args, count);

    (void)result;
    if (e == NULL) {
        return kNoCreature;
    }
    roam(place_of(e));
    return NULL;
}

static const char *creature_drop(const Value *args, int count, Value *result) {
    Creature *e = take_creature(args, count);
    PortScriptsInt item;

    (void)result;
    if (e == NULL) {
        return kNoCreature;
    }
    if (!take_item(args, count, 1, &item)) {
        return kNoItem;
    }
    creature_drop_item(e, (int)item);
    return NULL;
}

/* what its mod calls it, "my-mod/guard"; "" for one of the disc's */
static const char *creature_id(const Value *args, int count, Value *result) {
    const Creature *e = take_creature(args, count);

    if (e == NULL) {
        return kNoCreature;
    }
    give_text(result, port_thing_id(PORT_THING_CREATURE, area_state.loaded_area, (int)number_place(e)));
    return NULL;
}

/* the same of its kind, "my-mod/stone_maid" */
static const char *creature_type_key(const Value *args, int count, Value *result) {
    const Creature *e = take_creature(args, count);

    if (e == NULL) {
        return kNoCreature;
    }
    give_text(result, port_creature_type_key(area_state.loaded_area, e->type));
    return NULL;
}

/* a creature of this area: its place, or a mod's by name */
static int take_creature_place(const Value *args, int count, int n, PortScriptsInt *out) {
    if (n < count && args[n].type == PORT_SCRIPTS_TEXT) {
        *out = port_thing_number(PORT_THING_CREATURE, area_state.loaded_area, args[n].text);
        return *out >= 0;
    }
    return take_int(args, count, n, 0, CREATURES - 1, out);
}

/* It faces the player from there. Its next move finds the block it stands on; till then it is in the player's */
static void put_at(Creature *e, const VECTOR *at) {
    roam(place_of(e)); /* (it may be in another region than it belongs to) */
    e->position = *at;
    if (viewer.block >= 0) {
        e->block = (u16)viewer.block;
        e->region = vis_records[e->block].region;
    }
    e->rotation.vy = (short)((ratan2(at->vz - viewer.position.vz, at->vx - viewer.position.vx) - TURN / 4) & (TURN - 1));
    e->target_heading = e->rotation.vy;
}

/* (creature[, place]) the area's creature comes into play now, there or where it belongs, if it is not in play */
static const char *spawn(const Value *args, int count, Value *result) {
    PortScriptsInt place;
    Creature *e;
    VECTOR at;

    if (!take_creature_place(args, count, 0, &place)) {
        return "there is no such creature in this area";
    }
    if (count > 1 && !take_place(args, count, 1, &at)) {
        return "a creature is brought to a place in the area";
    }
    e = &vis_table_a.entries[place];
    if (e->spawn_chance == 0xff || in_play(e)) {
        give_bool(result, 0);
        return NULL;
    }
    vis_table_a.unk612C += vis_table_a.types[e->type].unk12;
    vis_table_a.spawn_cost_total += e->spawn_cost;
    creature_copy_type_stats(e);
    creature_spawn(e, &vis_table_a.types[e->type]);
    if (count > 1) {
        put_at(e, &at);
    }
    e->zone = vis_table_a.zone; /* (so that the game does not take it away as one of another zone) */
    e->unk1B = 255;
    e->aggressive = e->range_bits = 0xffff;
    e->action = 0;
    give_bool(result, 1);
    return NULL;
}

/* ---- Objects ---- */

#define CELL 4096
#define BLOCKS 512
#define NO_CELL 255
#define BLOCK_BELOW 300 /* a floor may be this far over what stands on it */
#define OBJECT_SIZE_ONE 4096.0
#define UNSEEN 2 /* AreaObject.visibility: world_draw_objects leaves it out */
#define MOST_DEGREES 1000000.0

/* The block of the map whose floor is nearest below the place, as port/area_file's Area::block_at finds it; `now` when none is there */
static int block_below(const VECTOR *at, int now) {
    int best = now, best_away = 0x7fffffff;
    int i;

    for (i = 0; i < BLOCKS; i++) {
        const MapBlock *block = &vis_records[i];
        const int up = block->cell_y * CELL + (block->y_offset - 128) * 128 - at->vy; /* (y is down) */
        int away;

        if (block->cell_x == NO_CELL || __builtin_abs(block->cell_x * CELL - at->vx) > CELL / 2 || __builtin_abs(block->cell_z * CELL - at->vz) > CELL / 2) {
            continue;
        }
        away = __builtin_abs(up) + (up < -BLOCK_BELOW ? CELL : 0);
        if (away < best_away) {
            best = i;
            best_away = away;
        }
    }
    return best;
}

static const char *object_here(const Value *args, int count, Value *result) {
    give_bool(result, take_object(args, count) != NULL);
    return NULL;
}

/* what its mod calls it, "my-mod/gate"; "" for one of the disc's */
static const char *object_id(const Value *args, int count, Value *result) {
    PortScriptsInt number;

    if (!take_int(args, count, 0, 0, PORT_AREAS_ROOM * OBJECTS_AN_AREA - 1, &number)) {
        return "it takes an object";
    }
    give_text(result, port_thing_id(PORT_THING_OBJECT, (int)(number / OBJECTS_AN_AREA), (int)(number % OBJECTS_AN_AREA)));
    return NULL;
}

/* (an area, "my-mod/gate") the object's number, -1: there is none */
static const char *object_named(const Value *args, int count, Value *result) {
    PortScriptsInt area;
    int place;

    if (!take_int(args, count, 0, 0, PORT_AREAS_ROOM - 1, &area) || count != 2 || args[1].type != PORT_SCRIPTS_TEXT) {
        return "it takes an area and an object's name";
    }
    place = port_thing_number(PORT_THING_OBJECT, (int)area, args[1].text);
    give_int(result, place < 0 ? -1 : area * OBJECTS_AN_AREA + place);
    return NULL;
}

static const char *object_position(const Value *args, int count, Value *result) {
    const AreaObject *b = take_object(args, count);

    if (b == NULL) {
        return kNoObject;
    }
    give_place(result, b->position.vx, b->position.vy, b->position.vz);
    return NULL;
}

static const char *object_move_to(const Value *args, int count, Value *result) {
    AreaObject *b = take_object(args, count);
    VECTOR to;

    (void)result;
    if (b == NULL) {
        return kNoObject;
    }
    if (!take_place(args, count, 1, &to)) {
        return "that is no place in the area";
    }
    b->position.vx = to.vx;
    b->position.vy = to.vy;
    b->position.vz = to.vz;
    b->block = (u16)block_below(&to, b->block);
    return NULL;
}

/* -180 to 180 */
static double degrees_of(int turn) {
    const int within = ((turn + TURN / 2) & (TURN - 1)) - TURN / 2;

    return within * 360.0 / TURN;
}

/* Degrees, y and z the other way (Verdot's space.gd); the game turns z, x, then y, as Godot does */
static const char *object_rotation(const Value *args, int count, Value *result) {
    const AreaObject *b = take_object(args, count);

    if (b == NULL) {
        return kNoObject;
    }
    give_vector(result, degrees_of(b->rotation.vx), -degrees_of(b->rotation.vy), -degrees_of(b->rotation.vz));
    return NULL;
}

static short turn_of(double degrees) {
    return (short)((int)__builtin_lround(__builtin_remainder(degrees, 360.0) * TURN / 360.0) & (TURN - 1));
}

static const char *object_turn_to(const Value *args, int count, Value *result) {
    AreaObject *b = take_object(args, count);

    (void)result;
    if (b == NULL) {
        return kNoObject;
    }
    if (!take_vector(args, count, 1, -MOST_DEGREES, MOST_DEGREES)) {
        return "a rotation is three numbers of degrees";
    }
    b->rotation.vx = turn_of(args[1].vector[0]);
    b->rotation.vy = turn_of(-args[1].vector[1]);
    b->rotation.vz = turn_of(-args[1].vector[2]);
    return NULL;
}

static const char *object_scale(const Value *args, int count, Value *result) {
    const AreaObject *b = take_object(args, count);

    if (b == NULL) {
        return kNoObject;
    }
    give_vector(result, b->scale.vx / OBJECT_SIZE_ONE, b->scale.vy / OBJECT_SIZE_ONE, b->scale.vz / OBJECT_SIZE_ONE);
    return NULL;
}

static const char *object_shown(const Value *args, int count, Value *result) {
    const AreaObject *b = take_object(args, count);

    if (b == NULL) {
        return kNoObject;
    }
    give_bool(result, b->visibility != UNSEEN);
    return NULL;
}

static const char *object_show(const Value *args, int count, Value *result) {
    AreaObject *b = take_object(args, count);

    (void)result;
    if (b == NULL) {
        return kNoObject;
    }
    if (count != 2 || args[1].type != PORT_SCRIPTS_BOOL) {
        return "it takes whether it is shown";
    }
    if (!args[1].number) {
        b->visibility = UNSEEN;
    } else if (b->visibility == UNSEEN) {
        b->visibility = 0;
    }
    return NULL;
}

/* Its picture alone: how wide it stands in the way is its kind's */
static const char *object_set_scale(const Value *args, int count, Value *result) {
    AreaObject *b = take_object(args, count);

    (void)result;
    if (b == NULL) {
        return kNoObject;
    }
    if (!take_vector(args, count, 1, 0.0099, 7.95)) {
        return "an object's scale is from 0.01 to 7.9";
    }
    b->scale.vx = (short)(args[1].vector[0] * OBJECT_SIZE_ONE);
    b->scale.vy = (short)(args[1].vector[1] * OBJECT_SIZE_ONE);
    b->scale.vz = (short)(args[1].vector[2] * OBJECT_SIZE_ONE);
    return NULL;
}

static const char *object_get(const Value *args, int count, Value *result) {
    const AreaObject *b = take_object(args, count);

    if (b == NULL) {
        return kNoObject;
    }
    if (count == 2 && args[1].type == PORT_SCRIPTS_TEXT) {
        if (__builtin_strcmp(args[1].text, "kind") == 0) {
            give_int(result, b->kind);
            return NULL;
        }
        if (__builtin_strcmp(args[1].text, "state") == 0) {
            give_int(result, b->state);
            return NULL;
        }
        if (__builtin_strcmp(args[1].text, "type") == 0) {
            give_int(result, b->type);
            return NULL;
        }
    }
    return "an object has no such number";
}

static int is_door(const AreaObject *b) {
    return b->kind == OBJECT_KIND_DOOR || b->kind == OBJECT_KIND_MODEL_DOOR || b->kind == OBJECT_KIND_GATE ||
        b->kind == OBJECT_KIND_ITEM_GATE || b->kind == OBJECT_KIND_GROUP_GATE;
}

/* a door or gate: unlocked, and opened if it is shut */
static const char *object_open(const Value *args, int count, Value *result) {
    AreaObject *b = take_object(args, count);

    if (b == NULL) {
        return kNoObject;
    }
    if (!is_door(b)) {
        give_bool(result, 0);
        return NULL;
    }
    b->params.door.lock = DOOR_UNLOCKED;
    if (b->state == DOOR_STATE_SHUT) {
        b->state = DOOR_STATE_OPENING;
        if (b->kind == OBJECT_KIND_GROUP_GATE) {
            b->anim = 0;
        }
    }
    give_bool(result, 1);
    return NULL;
}

static const char *object_locked(const Value *args, int count, Value *result) {
    const AreaObject *b = take_object(args, count);

    if (b == NULL) {
        return kNoObject;
    }
    give_bool(result, is_door(b) && b->params.door.lock != DOOR_UNLOCKED);
    return NULL;
}

/* it is gone from the area, and stays so */
static const char *object_remove(const Value *args, int count, Value *result) {
    AreaObject *b = take_object(args, count);

    (void)result;
    if (b == NULL) {
        return kNoObject;
    }
    if (b->kind == OBJECT_KIND_SOUND && b->kind_data.snd.voice != -1) {
        sound_stop(b->kind_data.snd.voice, b->params.snd.sound + OBJECT_SOUNDS);
        b->kind_data.snd.voice = -1;
    }
    if (b->anim_slot.slot != NULL) {
        anim_slot_free(b->anim_slot.slot); /* (a slot freed forgets its owner's too) */
        if (b->anim_slot.slot != NULL) {
            anim_set_free(b->anim_slot.set);
        }
    }
    b->kind = OBJECT_KIND_NONE;
    b->type = NO_OBJECT;
    return NULL;
}

/* ---- Items lying about: their numbers are as objects' are ---- */

static const char *const kNothingLies = "no item lies there now";

static int lies(const GroundItem *c) {
    return c->area == area_state.loaded_area && c->item < ITEM_ROOM &&
        (c->state == GROUND_ITEM_RESTING || c->state == GROUND_ITEM_FALLING);
}

static GroundItem *take_ground_item(const Value *args, int count) {
    PortScriptsInt number;
    GroundItem *c;

    if (!take_int(args, count, 0, 0, PORT_AREAS_ROOM * OBJECTS_AN_AREA - 1, &number) ||
        number / OBJECTS_AN_AREA != area_state.loaded_area || number % OBJECTS_AN_AREA >= GROUND_ITEM_ROOM) {
        return NULL;
    }
    c = &vis_table_c.entries[number % OBJECTS_AN_AREA];
    return lies(c) ? c : NULL;
}

static const char *ground_items(const Value *args, int count, Value *result) {
    static char all[GROUND_ITEM_ROOM * 8 + 1]; /* ("196607,": the largest number and its comma) */
    int i, at = 0;

    (void)args;
    (void)count;
    for (i = 0; i < GROUND_ITEM_ROOM; i++) {
        if (lies(&vis_table_c.entries[i])) {
            at += __builtin_snprintf(all + at, sizeof all - (u32)at, "%d,", area_state.loaded_area * OBJECTS_AN_AREA + i);
        }
    }
    all[at] = 0;
    give_text(result, all);
    return NULL;
}

static const char *ground_item_here(const Value *args, int count, Value *result) {
    give_bool(result, take_ground_item(args, count) != NULL);
    return NULL;
}

/* "my-mod/coin"; "" for one of the disc's or a dropped one */
static const char *ground_item_id(const Value *args, int count, Value *result) {
    const GroundItem *c = take_ground_item(args, count);

    if (c == NULL) {
        return kNothingLies;
    }
    give_text(result, port_thing_id(PORT_THING_ITEM, area_state.loaded_area, (int)(c - vis_table_c.entries)));
    return NULL;
}

static const char *ground_item_item(const Value *args, int count, Value *result) {
    const GroundItem *c = take_ground_item(args, count);

    if (c == NULL) {
        return kNothingLies;
    }
    give_int(result, c->item);
    return NULL;
}

static const char *ground_item_position(const Value *args, int count, Value *result) {
    const GroundItem *c = take_ground_item(args, count);

    if (c == NULL) {
        return kNothingLies;
    }
    give_place(result, c->position.vx, c->position.vy, c->position.vz);
    return NULL;
}

static const char *ground_item_take_away(const Value *args, int count, Value *result) {
    GroundItem *c = take_ground_item(args, count);

    (void)result;
    if (c == NULL) {
        return kNothingLies;
    }
    ground_item_remove(c);
    return NULL;
}

/* ---- What the player sets of a mod: (its folder's name, the key in its mod.json) ---- */

static const char kNoSetting[] = "the mod has no such setting";
static const char kNoKey[] = "the mod has no such key";

static int names_one(const Value *args, int count) {
    return count >= 2 && args[0].type == PORT_SCRIPTS_TEXT && args[1].type == PORT_SCRIPTS_TEXT;
}

static const char *setting(const Value *args, int count, Value *result) {
    int value;

    if (!names_one(args, count) || !port_mods_setting(args[0].text, args[1].text, &value)) {
        return kNoSetting;
    }
    give_int(result, value);
    return NULL;
}

static const char *set_setting(const Value *args, int count, Value *result) {
    PortScriptsInt value;

    (void)result;
    if (!take_int(args, count, 2, -1000000, 1000000, &value)) {
        return "it takes a whole number, -1000000 to 1000000";
    }
    return names_one(args, count) && port_mods_set_setting(args[0].text, args[1].text, (int)value) ? NULL : kNoSetting;
}

/* the key's action, -1 */
static int take_key(const Value *args, int count) {
    return names_one(args, count) ? port_mods_key_action(args[0].text, args[1].text) : -1;
}

static const char *key_held(const Value *args, int count, Value *result) {
    int action = take_key(args, count);

    if (action < 0) {
        return kNoKey;
    }
    give_bool(result, port_controls_action_held(action));
    return NULL;
}

/* what it is bound to now, for a message: "B" */
static const char *key_bound(const Value *args, int count, Value *result) {
    int action = take_key(args, count);

    if (action < 0) {
        return kNoKey;
    }
    give_text(result, port_controls_first_bound(action));
    return NULL;
}

const PortScriptsEntry st_scripts_functions[] = {
    {"setting", setting}, {"set_setting", set_setting}, {"key_held", key_held}, {"key_bound", key_bound},
    {"notice", notice}, {"ask_page", ask_page}, {"show_text", show_text}, {"show_picture", show_picture}, {"hide_picture", hide_picture}, {"show_hud", show_hud}, {"hold_for_button", hold_for_button}, {"give", give}, {"take", take}, {"count_of", count_of}, {"item_name", item_name}, { "item_number", item_number }, { "item_key", item_key }, {"magic_name", magic_name}, {"magic_number", magic_number}, {"magic_key", magic_key}, {"magic_in_hand", magic_in_hand},
    {"area", area}, {"area_name", area_name}, {"area_key", area_key}, {"area_number", area_number}, {"attribute_name", attribute_name}, {"play_sound", play_sound}, {"flag", flag}, {"set_flag", set_flag},
    {"warp", warp_to}, {"leave_game", leave_game}, {"film", film}, {"end_film", end_film}, {"is_filming", is_filming}, {"spawn", spawn},
    {"player_get", player_get}, {"player_set", player_set}, {"player_hurt", player_hurt},
    {"player_position", player_position}, {"player_heading", player_heading}, {"player_equipment", player_equipment},
    {"player_equip", player_equip}, {"player_take_off", player_take_off}, {"player_hold_magic", player_hold_magic}, {"player_launch", player_launch},
    {"player_ailment", player_ailment}, {"player_ailment_left_ms", player_ailment_left_ms}, {"player_afflict", player_afflict}, {"player_cure", player_cure},
    {"player_attribute", player_attribute}, {"player_raise", player_raise},
    {"player_pace", player_pace}, {"player_set_pace", player_set_pace}, {"player_push", player_push}, {"player_on_ground", player_on_ground},
    {"player_moves_as_before", player_moves_as_before},
    {"shot_is_flying", shot_is_flying}, {"shot_position", shot_position}, {"shot_move_to", shot_move_to}, {"shot_velocity", shot_velocity},
    {"shot_set_velocity", shot_set_velocity}, {"shot_size", shot_size}, {"shot_set_size", shot_set_size},
    {"shot_time_left_ms", shot_time_left_ms}, {"shot_set_time_left_ms", shot_set_time_left_ms}, {"shot_split", shot_split}, {"shot_end", shot_end},
    {"creatures", creatures}, {"creature_alive", creature_alive}, {"creature_get", creature_get},
    {"creature_name", creature_name}, {"creature_id", creature_id}, {"creature_type_key", creature_type_key}, {"kind_is_met", kind_is_met}, {"creature_position", creature_position}, {"creature_set_hp", creature_set_hp},
    {"creature_hurt", creature_hurt}, {"creature_move_to", creature_move_to}, {"creature_turn", creature_turn},
    {"creature_actions", creature_actions}, {"creature_act", creature_act}, {"creature_find_action", creature_find_action},
    {"creature_roam", creature_roam}, {"creature_drop", creature_drop},
    {"object_here", object_here}, {"object_id", object_id}, {"object_named", object_named}, {"object_position", object_position}, {"object_move_to", object_move_to},
    {"show_magic", show_magic},
    {"object_shown", object_shown}, {"object_show", object_show}, {"object_rotation", object_rotation}, {"object_turn_to", object_turn_to}, {"object_scale", object_scale}, {"object_set_scale", object_set_scale},
    {"object_get", object_get}, {"object_open", object_open}, {"object_locked", object_locked},
    {"object_remove", object_remove}, {"ground_items", ground_items}, {"ground_item_here", ground_item_here},
    {"ground_item_id", ground_item_id}, {"ground_item_item", ground_item_item}, {"ground_item_position", ground_item_position},
    {"ground_item_remove", ground_item_take_away},
    {NULL, NULL},
};
