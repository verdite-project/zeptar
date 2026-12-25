/*
 * Seamless doors: what hits through the doorway (docs/SEAMLESS.md, "Fighting through a door").
 *
 * The two areas are two games (st_seam.c), and each knows only its own creatures. The player stands in both: in the
 * other area's game at the place he has beyond the doorway, so its creatures see him, come and strike at him. What
 * crosses from one game to the other is kept here, in neither one's memory:
 * - the other area's creatures after each of its ticks. In the player's game those in reach through the doorway are in
 *   its table A (in slots nobody uses) while his hands and his steps are worked out, and only then: the game's own code
 *   hits them and bumps into them. A hit on one is worked out with the game's own function in the player's game, whose
 *   are the gain, the kill and what is dropped, all under the creature's own area; the creature's game is told;
 * - his shots (arrows, spells) go over to the other game once they are past the plane;
 * - the creatures' hits on the stand-in, which are the player's;
 * - the creatures' shots stay in their own game all the way, seen on this side too, and are stopped by this area's
 *   walls. His own shots' hits there are sent back, to be worked out as above.
 * The creatures themselves never pass: the dead end is where the game has it while they move. (They keep to the part of
 * the area they belong to, MapBlock.region, in the game too, and the doorways are in nobody's part but for a few.)
 *
 * The decomp is not changed: the linker sends other objects' calls to these functions here (--wrap, CMakeLists.txt),
 * and the player's unit is compiled with port/include/port/seam_player.h.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/collision/collision.h>
#include <game/core/data.h>
#include <game/area/area.h>
#include <game/creature/creature.h>
#include <game/effect/effect.h>
#include <game/player/player.h>
#include <game/save/save.h>
#include <game/ui/hud.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <port/gameplay.h>
#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/host.h>
#include <port/seam.h>
#include "st_magic.h"
#include "st_seam.h"

void st_seam_hand_action(int hand); /* (port/include/port/seam_player.h) */
void st_seam_walk(void);
void st_seam_motion(void);

#define CREATURES CREATURE_ROOM /* table A's; the doors' leaves are passed over */
#define TYPES CREATURE_TYPE_ROOM
#define QUEUE 32
#define GHOSTS 8
#define NEAR 6144       /* a creature this near may be struck or bumped into */
#define SHOT_REACH 4096 /* the dead end is this far out while shots fly */
#define SHOT_HALF 1024  /* and drawn whole from this near to it on */
#define SHOT_FAR 8192   /* a shot past the plane is followed this far */

typedef struct {
    s32 kind, power, crit;
    u16 levels[12];
    u8 index;
} Strike;

static struct {
    int area; /* the creatures' (-1: none known) */
    Creature creatures[CREATURES];
    CreatureType types[TYPES];

    /* to the other area's game */
    struct {
        u8 index, hurt, heavy, died;
        u16 hp;
    } hits[QUEUE];
    StEffect sent[QUEUE];
    u8 sent_slot[QUEUE];
    u16 sent_magic[QUEUE]; /* st_magic_came_of */
    struct {
        u8 slot, kind;
    } stopped[QUEUE];
    int hits_n, sent_n, stopped_n;

    /* to the player's */
    struct {
        u16 damage[9], scale, effect;
        VECTOR from;
    } blows[QUEUE];
    Strike strikes[QUEUE];
    struct {
        VECTOR position;
        SVECTOR velocity;
        u_long height;
        u16 reach;
        u8 slot, kind;
    } shots[QUEUE];
    int blows_n, strikes_n, shots_n;
    int hp, mp, push_x, push_z;
} fight;

/* the other area's game's own: its creatures' shots that came through the doorway, by effect slot */
static u8 guest[ST_EFFECT_SLOTS], guest_kind[ST_EFFECT_SLOTS];
static u8 guest_mode[ST_EFFECT_SLOTS]; /* its draw_mode, while it is drawn whatever the camera sees (0: as it was) */
static int shots_run;            /* effects_run is running there */
static const Creature *attacker; /* effect_spawn_attack's, there */

void __real_creatures_update(void);
void __real_effects_run(void);
void __real_effect_spawn_attack(Creature *e, int kind, VECTOR *pos);
int __real_creature_take_damage(Creature *e, int kind, int power, u16 *levels, int crit);
void __wrap_creatures_update(void);
void __wrap_effects_run(void);
void __wrap_effect_spawn_attack(Creature *e, int kind, VECTOR *pos);
int __wrap_creature_take_damage(Creature *e, int kind, int power, u16 *levels, int crit);

/* from a to b through the doorway: the line passes the plane in its width */
static int through_door(const VECTOR *a, const VECTOR *b, int margin) {
    const SeamDoor *d = st_seam_door();
    int past_a, off_a, past_b, off_b, off, dy = a->vy - b->vy;

    st_seam_measure(d, a, &past_a, &off_a);
    st_seam_measure(d, b, &past_b, &off_b);
    if ((past_a > 0) == (past_b > 0) || past_a - past_b > 16384 || past_b - past_a > 16384 || dy > 8192 || dy < -8192 ||
        off_a - off_b > 16384 || off_b - off_a > 16384) {
        return 0;
    }
    off = off_a + (off_b - off_a) * past_a / (past_a - past_b);
    return off > -HALF_WIDTH - margin && off < HALF_WIDTH + margin;
}

/* ---- the other area's creatures, struck from the player's game ------------------------------------ */

static void no_scripts(CreatureType *t) {
    int i;

    for (i = 0; i < (int)(sizeof t->scripts / sizeof t->scripts[0]); i++) {
        t->scripts[i] = NULL; /* (in the other game's memory) */
    }
}

/* the game's creature_take_damage on creature `i` of the other area, put in its own place in table A for it */
static int strike_other(int i, int kind, int power, u16 *levels, int crit) {
    static Creature was;
    static CreatureType type_was;
    Creature *g = &fight.creatures[i], *e = &vis_table_a.entries[i];
    CreatureType *t;
    int area = area_state.area, dealt, hp = g->hp;

    if (fight.area < 0 || g->state != CREATURE_STATE_ACTIVE || g->hp == 0 || g->type >= TYPES || fight.hits_n == QUEUE) {
        return 0;
    }
    t = &vis_table_a.types[g->type];
    was = *e;
    type_was = *t;
    *e = *g;
    *t = fight.types[g->type];
    no_scripts(t);
    area_state.area = (u8)fight.area;
    dealt = __real_creature_take_damage(e, kind, power, levels, crit);
    area_state.area = (u8)area;
    *g = *e;
    *e = was;
    *t = type_was;
    fight.hits[fight.hits_n].index = (u8)i;
    fight.hits[fight.hits_n].hurt = dealt > 0;
    fight.hits[fight.hits_n].heavy = dealt >= g->hp * 15 / 100;
    fight.hits[fight.hits_n].died = g->state == CREATURE_STATE_DYING;
    fight.hits[fight.hits_n].hp = g->hp;
    fight.hits_n++;
    port_log("[seam] the other area's creature %d is hit: %d of %d%s\n", i, dealt, hp,
        g->state == CREATURE_STATE_DYING ? ", dead" : "");
    if (g->state == CREATURE_STATE_DYING) {
        /* (as area_save_snapshot keeps it: the door may shut before anyone goes there) */
        game_progress.creatures_gone[fight.area][i / 32] |= 1 << (i % 32);
    }
    return dealt;
}

/* what creature_take_damage does to the creature itself, in its own game */
static void take_hit(int index, int hurt, int heavy, int died, int hp) {
    Creature *e = &vis_table_a.entries[index];
    CreatureType *t = &vis_table_a.types[e->type];
    int command = died ? 'P' : heavy ? '@' : -1, i;

    if (e->state != CREATURE_STATE_ACTIVE) {
        return;
    }
    e->hit = 1;
    if (!hurt) {
        return;
    }
    e->status.bytes[2] &= 0xca;
    e->status.bytes[2] |= died ? 0x15 : 0x20;
    e->hp = (u16)hp;
    if (died) {
        e->state = CREATURE_STATE_DYING;
    }
    for (i = 0; i < 24 && t->scripts[i] != NULL; i++) {
        if (t->scripts[i]->command == command) {
            e->script_index = (u8)i;
            e->script = t->scripts[i];
            e->command = e->script->command;
            e->script_state = 0;
            e->anim_frame = 0;
            e->anim_step = e->script->anim_step;
            break;
        }
    }
    e->hurt_timer = 0xfff;
}

/* those in reach through the doorway, in table A for as long as the player's hands or steps are worked out */
static struct {
    int on, n, types_n;
    struct {
        u8 slot, index;
        Creature was;
    } e[GHOSTS];
    struct {
        u8 type, from;
        CreatureType was;
    } t[GHOSTS];
} ghosts;

static int type_used(int type) {
    int i;

    for (i = 0; i < CREATURE_ROOM; i++) {
        const Creature *e = &vis_table_a.entries[i];

        if (e->spawn_chance != 255 && e->type == type &&
            (e->state == CREATURE_STATE_ACTIVE || e->state == CREATURE_STATE_DYING)) {
            return 1;
        }
    }
    for (i = 0; i < ghosts.types_n; i++) {
        if (ghosts.t[i].type == type) {
            return 1;
        }
    }
    return 0;
}

/* a type of this area's that none of those about has gives way to the other area's `from`; none: any that can be hit
 * (the wear of the weapon is then reckoned by it) */
static int ghost_type(int from) {
    int i, any = -1;

    for (i = 0; i < ghosts.types_n; i++) {
        if (ghosts.t[i].from == from) {
            return ghosts.t[i].type;
        }
    }
    for (i = 0; i < TYPES; i++) {
        if (!type_used(i) && ghosts.types_n < GHOSTS) {
            ghosts.t[ghosts.types_n].type = (u8)i;
            ghosts.t[ghosts.types_n].from = (u8)from;
            ghosts.t[ghosts.types_n].was = vis_table_a.types[i];
            ghosts.types_n++;
            vis_table_a.types[i] = fight.types[from];
            no_scripts(&vis_table_a.types[i]);
            return i;
        }
        if (vis_table_a.types[i].radius != 0) {
            any = i;
        }
    }
    return any;
}

static void ghosts_in(void) {
    int i, slot = 0;


    if (ghosts.on || !st_seam_open() || fight.area < 0) {
        return;
    }
    ghosts.on = 1;
    ghosts.n = ghosts.types_n = 0;
    for (i = 0; i < CREATURES && ghosts.n < GHOSTS; i++) {
        const Creature *g = &fight.creatures[i];
        VECTOR at;
        Creature *e;
        int dx, dz, type;
        u16 heading;

        if (g->state != CREATURE_STATE_ACTIVE || g->hp == 0 || g->type >= TYPES || fight.types[g->type].radius == 0) {
            continue;
        }
        at = g->position;
        st_seam_through(&at, 1);
        dx = at.vx - viewer.position.vx;
        dz = at.vz - viewer.position.vz;
        if (dx > NEAR || dx < -NEAR || dz > NEAR || dz < -NEAR ||
            !through_door((VECTOR *)&viewer.position, &at, g->radius / 2)) {
            continue;
        }
        /* a slot nobody is in (the dead ones' are kept: what the area remembers of them is there) */
        while (slot < CREATURE_ROOM && !(vis_table_a.entries[slot].spawn_chance == 255 ||
                                vis_table_a.entries[slot].state == CREATURE_STATE_WAITING)) {
            slot++;
        }
        if (slot == CREATURE_ROOM || (type = ghost_type(g->type)) < 0) {
            break;
        }
        e = &vis_table_a.entries[slot];
        ghosts.e[ghosts.n].slot = (u8)slot++;
        ghosts.e[ghosts.n].index = (u8)i;
        ghosts.e[ghosts.n].was = *e;
        ghosts.n++;
        *e = *g;
        e->type = (u8)type;
        e->flags &= ~0x400010u; /* (led by another entry, held by a vertex of its model: where it is will do) */
        e->spawn_chance = 1;
        e->position = at;
        e->rotation.vy = (e->rotation.vy + st_seam_turn(1) * 1024) & 0xfff;
        /* as creatures_update measures them */
        e->player_dist_sq = (u32)(dx * dx + (at.vy - viewer.position.vy) * (at.vy - viewer.position.vy) + dz * dz);
        e->player_dist_xz = SquareRoot0(dx * dx + dz * dz);
        heading = (u16)((ratan2(dz, dx) - 1024) & 0xfff);
        e->player_heading = heading;
        heading = (u16)(((u16)e->rotation.vy - heading) & 0xfff);
        e->player_bearing = heading > 2048 ? 4096 - heading : heading;
    }
}

static void ghosts_out(void) {
    if (!ghosts.on) {
        return;
    }
    while (ghosts.n > 0) {
        ghosts.n--;
        vis_table_a.entries[ghosts.e[ghosts.n].slot] = ghosts.e[ghosts.n].was;
    }
    while (ghosts.types_n > 0) {
        ghosts.types_n--;
        vis_table_a.types[ghosts.t[ghosts.types_n].type] = ghosts.t[ghosts.types_n].was;
    }
    ghosts.on = 0;
}

void st_seam_hand_action(int hand) {
    ghosts_in();
    player_update_hand_action(hand);
    ghosts_out();
}

void st_seam_walk(void) {
    ghosts_in();
    st_run_walk(); /* (player_update_walk, a run's step in two: game/st_run.c) */
    ghosts_out();
}

static s16 yaw_speed, pitch_speed; /* the last tick's */

void st_seam_motion(void) {
    ghosts_in();
    player_update_motion();
    ghosts_out();
    yaw_speed = viewer.yaw_speed;
    pitch_speed = viewer.pitch_speed;
}

void st_seam_motion_back(void) {
    viewer.yaw_speed = yaw_speed;
    viewer.pitch_speed = pitch_speed;
    viewer.motion_stopped = 0; /* (the walk's speed is worked out anew each tick) */
}

int __wrap_creature_take_damage(Creature *e, int kind, int power, u16 *levels, int crit) {
    int index = (int)(e - vis_table_a.entries), i;

    if (st_seam_behind()) { /* the player's shot, gone over: the player's game works it out */
        Strike *s = &fight.strikes[fight.strikes_n];

        if (fight.strikes_n < QUEUE && index < CREATURES) {
            s->index = (u8)index;
            s->kind = kind;
            s->power = power;
            s->crit = crit;
            for (i = 0; i < 9; i++) {
                s->levels[i] = levels[i];
            }
            fight.strikes_n++;
        }
        return 0;
    }
    for (i = 0; i < ghosts.n; i++) {
        if (ghosts.e[i].slot == index) {
            return strike_other(ghosts.e[i].index, kind, power, levels, crit);
        }
    }
    return __real_creature_take_damage(e, kind, power, levels, crit);
}

/* ---- the creatures' hits on the player ----------------------------------------------------------- */

void __wrap_effect_spawn_attack(Creature *e, int kind, VECTOR *pos) {
    if (st_seam_behind()) {
        /* (those that drain him from wherever he is) */
        if ((kind == 0x9a || (kind >= 0xf0 && kind <= 0xf5)) &&
            !through_door(&e->position, (VECTOR *)&viewer.position, 0)) {
            return;
        }
        attacker = e;
        __real_effect_spawn_attack(e, kind, pos);
        attacker = NULL;
        return;
    }
    __real_effect_spawn_attack(e, kind, pos);
}

int st_seam_blow(u16 *damage, u16 scale, u16 effect, const VECTOR *from) {
    int i;

    if (!st_seam_behind()) {
        return 0;
    }
    if (attacker != NULL) {
        from = &attacker->position;
    }
    if (fight.blows_n == QUEUE ||
        !((shots_run && guest[effects.index]) || through_door(from, (VECTOR *)&viewer.position, 256))) {
        return 1; /* (the wall is between them) */
    }
    for (i = 0; i < 9; i++) {
        fight.blows[fight.blows_n].damage[i] = damage[i];
    }
    fight.blows[fight.blows_n].scale = scale;
    fight.blows[fight.blows_n].effect = effect;
    fight.blows[fight.blows_n].from = *from;
    fight.blows_n++;
    return 1;
}

/* ---- shots --------------------------------------------------------------------------------------- */

/* the effects that hold on to the one they came with (StEffect.parent) */
static int follows(const StEffect *e) {
    switch (e->kind) {
    case 0x2b:
    case 0xaa:
    case 0xab:
    case 0xaf:
    case 0xb0:
        return e->parent != NULL;
    }
    return 0;
}

static int past_door(const StEffect *e, int width) {
    const SeamDoor *d = st_seam_door();
    int past, off, dy = e->position.vy - d->y;

    st_seam_measure(d, &e->position, &past, &off);
    return past > 0 && past < SHOT_FAR && off > -width && off < width && dy < 2048 && dy > -2048 - d->height;
}

static int players(const StEffect *e) {
    return e->flags != ST_EFFECT_FREE && (e->flags & 7) == 2;
}

/* the player's shots past the plane go over to the other area's game */
static void shots_send(void) {
    static u8 goes[ST_EFFECT_SLOTS];
    int i, turn = st_seam_turn(0);

    for (i = 0; i < ST_EFFECT_SLOTS; i++) {
        const StEffect *e = &effects.slots[i];

        goes[i] = players(e) && !follows(e) && past_door(e, HALF_WIDTH);
    }
    for (i = 0; i < ST_EFFECT_SLOTS; i++) {
        StEffect *e = &effects.slots[i], *to = &fight.sent[fight.sent_n];

        if (!(goes[i] || (players(e) && follows(e) && goes[e->parent - effects.slots])) || fight.sent_n == QUEUE) {
            continue;
        }
        *to = *e;
        st_seam_through(&to->position, 0);
        st_seam_quarter_turns(&to->velocity.vx, &to->velocity.vz, turn);
        to->rotation.vy = (to->rotation.vy + turn * 1024) & 0xfff;
        to->anim_slot.slot = NULL; /* (found again when it is drawn) */
        to->hit_target = NULL;
        fight.sent_magic[fight.sent_n] = (u16)st_magic_came_of(e);
        fight.sent_slot[fight.sent_n++] = (u8)i;
    }
    for (i = 0; i < fight.sent_n; i++) {
        effects.slots[fight.sent_slot[i]].flags = ST_EFFECT_FREE;
    }
}

static void shots_take(void) {
    StEffect *now[QUEUE];
    int i, k;

    for (i = 0; i < fight.sent_n; i++) {
        now[i] = effect_alloc();
        if (now[i] != NULL) {
            *now[i] = fight.sent[i];
            st_magic_set_came_of(now[i], fight.sent_magic[i]);
        }
    }
    for (i = 0; i < fight.sent_n; i++) {
        if (now[i] == NULL || !follows(now[i])) {
            continue;
        }
        for (k = 0; k < fight.sent_n && &effects.slots[fight.sent_slot[k]] != fight.sent[i].parent; k++) {
        }
        if (k < fight.sent_n && now[k] != NULL) {
            now[i]->parent = now[k];
        } else {
            now[i]->flags = ST_EFFECT_FREE;
        }
    }
    fight.sent_n = 0;
}

/* those of the creatures' that the game moves with effect_fire, which no wall stops (effect_update's cases) */
static int no_wall_stops(int kind) {
    static const u8 kinds[] = { 0x31, 0x32, 0x33, 0x34, 0x36, 0x37, 0x39, 0x3c, 0x3f, 0x42, 0x43, 0x45, 0x47, 0x49, 0x4a,
        0x4b, 0x4d, 0x4f, 0x51, 0x55, 0x59, 0x60, 0x6a, 0x6b, 0x6d, 0x6e, 0x6f, 0x72, 0x73, 0x7b, 0x7f, 0x85, 0x87, 0x8f,
        0x90, 0x92, 0x94, 0x97, 0x98, 0x99, 0x9b, 0x9d, 0x9f, 0xa3, 0xa5, 0xd5, 0xd7 };
    int i;

    for (i = 0; i < (int)sizeof kinds && kinds[i] != kind; i++) {
    }
    return i < (int)sizeof kinds;
}

/* (the other area's game) its creatures' shots past the plane: those that flew through the doorway, and what comes of
 * them there */
static void shots_follow(void) {
    const SeamDoor *d = st_seam_door();
    u32 seen[ST_EFFECT_SLOTS / 32] = { 0 };
    int i, k;

    fight.shots_n = 0;
    for (i = 0; i < ST_EFFECT_SLOTS; i++) {
        const StEffect *e = &effects.slots[i];
        int was = guest[i] && guest_kind[i] == e->kind, past, off;

        guest[i] = 0;
        if (e->flags == ST_EFFECT_FREE || (e->flags & 7) != 1 || !past_door(e, was ? SHOT_FAR : HALF_WIDTH)) {
            continue;
        }
        st_seam_measure(d, &e->position, &past, &off);
        if (!was && past - (e->velocity.vx * d->ax + e->velocity.vz * d->az) > 0) {
            /* (it did not come by the doorway in this tick: a piece of one that did?) */
            for (k = 0; k < ST_EFFECT_SLOTS; k++) {
                const StEffect *o = &effects.slots[k];
                int dx = o->position.vx - e->position.vx, dz = o->position.vz - e->position.vz;

                if (k != i && guest[k] && dx < 1024 && dx > -1024 && dz < 1024 && dz > -1024) {
                    break;
                }
            }
            if (k == ST_EFFECT_SLOTS) {
                continue;
            }
        }
        guest[i] = 1;
        guest_kind[i] = e->kind;
        seen[i / 32] |= 1u << (i % 32);
        if (fight.shots_n < QUEUE && !no_wall_stops(e->kind)) {
            int turn = st_seam_turn(0);

            fight.shots[fight.shots_n].position = e->position;
            st_seam_through(&fight.shots[fight.shots_n].position, 0);
            fight.shots[fight.shots_n].velocity = e->velocity;
            st_seam_quarter_turns(
                &fight.shots[fight.shots_n].velocity.vx, &fight.shots[fight.shots_n].velocity.vz, turn);
            fight.shots[fight.shots_n].height = e->attack_height;
            fight.shots[fight.shots_n].reach = e->reach;
            fight.shots[fight.shots_n].slot = (u8)i;
            fight.shots[fight.shots_n].kind = e->kind;
            fight.shots_n++;
        }
    }
    /* those about to come through, and the player's just gone over, stand out of the doorway on this side too */
    for (i = 0; i < ST_EFFECT_SLOTS; i++) {
        const StEffect *e = &effects.slots[i];
        int past, off;

        if (e->flags != ST_EFFECT_FREE && (e->flags & 7) != 0) {
            st_seam_measure(d, &e->position, &past, &off);
            if (past > -SHOT_HALF && past <= 0 && off > -HALF_WIDTH && off < HALF_WIDTH) {
                seen[i / 32] |= 1u << (i % 32);
            }
        }
    }
    /* the game leaves out what its camera has behind it: there that is this side of the doorway */
    for (i = 0; i < ST_EFFECT_SLOTS; i++) {
        StEffect *e = &effects.slots[i];

        if ((seen[i / 32] >> (i % 32) & 1) != 0 && (e->draw_mode & 3) != 0) {
            guest_mode[i] = e->draw_mode;
            e->draw_mode = (e->draw_mode & ~3) | 2;
        }
    }
    port_seam_guests(seen);
}

/* (the player's game) the other area's shots on this side of the doorway meet this area's walls and things */
static void shots_meet(void) {
    static __typeof__(vis_lists) was;
    int i;

    if (fight.shots_n == 0) {
        return;
    }
    was = vis_lists;
    for (i = 0; i < fight.shots_n; i++) {
        CollisionState *req = &vis_lists;

        /* (as effect_attack asks) */
        req->position = fight.shots[i].position;
        req->position.vy -= fight.shots[i].height & 0x0fffffff;
        req->radius = fight.shots[i].reach;
        req->height = fight.shots[i].height;
        req->velocity = fight.shots[i].velocity;
        req->speed = SquareRoot0(req->velocity.vx * req->velocity.vx + req->velocity.vz * req->velocity.vz);
        req->heading = ratan2(req->velocity.vz, req->velocity.vx);
        req->tests = 2 | 0x20;
        if (collision_query(req) != 0 && fight.stopped_n < QUEUE) {
            fight.stopped[fight.stopped_n].slot = fight.shots[i].slot;
            fight.stopped[fight.stopped_n].kind = fight.shots[i].kind;
            fight.stopped_n++;
        }
    }
    vis_lists = was;
    fight.shots_n = 0;
}

void __wrap_effects_run(void) {
    int reach, hp = viewer.hp, mp = viewer.mp, i;

    if (st_cheats_world_held()) {
        return; /* (Freeze World: game/st_cheats.c) */
    }
    if (st_seam_behind()) {
        reach = st_seam_dead_end(SHOT_REACH);
        shots_run = 1;
        __real_effects_run();
        shots_run = 0;
        st_seam_dead_end(reach);
        fight.hp += (s16)viewer.hp - (s16)hp;
        fight.mp += (s16)viewer.mp - (s16)mp;
        return;
    }
    if (!st_seam_open()) {
        __real_effects_run();
        return;
    }
    for (i = 0; i < ST_EFFECT_SLOTS && !players(&effects.slots[i]); i++) {
    }
    if (i == ST_EFFECT_SLOTS) {
        __real_effects_run();
        return;
    }
    reach = st_seam_dead_end(SHOT_REACH);
    __real_effects_run();
    st_seam_dead_end(reach);
    shots_send();
}

/* The creatures move with the doorway as the area has it: shut off. As the player comes into another of the area's zones
 * the game lets go of all the creatures' models and reads again what it needs. A doorway is in no zone, so the first is
 * a few steps past the door, and the open leaf (a creature) was gone until it was read. Its files are kept */
void __wrap_creatures_update(void) {
    int reach = st_seam_open() ? st_seam_dead_end(0) : 0, i;
    const SeamDoor *d = st_seam_door();
    const MapBlock *r = viewer.block_record;
    struct StAnimFile **at[2] = { NULL, NULL }, *kept[2] = { NULL, NULL };

    if (st_cheats_world_held()) {
        vis_table_a.push_x = vis_table_a.push_y = vis_table_a.push_z = 0; /* (a blow's push would go on for ever) */
        if (reach != 0) {
            st_seam_dead_end(reach);
        }
        return;
    }
    if (st_seam_active() && d->area == area_state.area && r != NULL && r->zone != 0xff &&
            r->zone != vis_table_a.zone) {
        int slot = vis_table_a.entries[d->leaf].model_slot;

        at[0] = &world_state.model_files[slot + MODEL_SLOT_CREATURES];
        at[1] = &world_state.model_files[CREATURE_SECOND_SLOT(slot + MODEL_SLOT_CREATURES)];
        for (i = 0; i < 2; i++) {
            kept[i] = *at[i];
            *at[i] = NULL;
        }
    }
    __real_creatures_update();
    for (i = 0; i < 2; i++) {
        if (kept[i] != NULL && *at[i] == NULL) { /* (else the heap has moved it, and says where) */
            *at[i] = kept[i];
        }
    }
    if (reach != 0) {
        st_seam_dead_end(reach);
    }
}

/* ---- between the games --------------------------------------------------------------------------- */

static void known_none(void) {
    int i;

    fight.area = -1;
    for (i = 0; i < ST_EFFECT_SLOTS; i++) {
        guest[i] = guest_mode[i] = 0;
    }
    port_seam_guests(NULL);
}

void st_seam_fight_reset(void) {
    fight.hits_n = fight.sent_n = fight.stopped_n = fight.blows_n = fight.strikes_n = fight.shots_n = 0;
    fight.hp = fight.mp = fight.push_x = fight.push_z = 0;
    shots_run = 0;
    attacker = NULL;
    ghosts.on = ghosts.n = ghosts.types_n = 0;
    known_none();
}

/* what the other area's game has for the player; `here`: he has just come into that game, its places are this one's */
static void receive(int here) {
    int i, dealt;

    for (i = 0; i < fight.strikes_n; i++) {
        Strike *s = &fight.strikes[i];

        if (here) {
            Creature *e = &vis_table_a.entries[s->index];

            if (e->state != CREATURE_STATE_ACTIVE || e->hp == 0) {
                continue;
            }
            dealt = __real_creature_take_damage(e, s->kind, s->power, s->levels, s->crit);
        } else {
            dealt = strike_other(s->index, s->kind, s->power, s->levels, s->crit);
        }
        hud_queue_damage_number((s16)dealt);
    }
    fight.strikes_n = 0;
    if (port_cinematic_flying()) { /* (nothing harms him then: game/st_cinematic.c) */
        fight.blows_n = 0;
        fight.hp = fight.mp = fight.push_x = fight.push_z = 0;
    }
    for (i = 0; i < fight.blows_n; i++) {
        if (!here) {
            st_seam_through(&fight.blows[i].from, 1);
        }
        player_hit(fight.blows[i].damage, fight.blows[i].scale, fight.blows[i].effect, (long *)&fight.blows[i].from);
    }
    fight.blows_n = 0;
    if ((fight.hp < 0 || fight.mp < 0) && viewer.state != VIEWER_STATE_DYING) {
        viewer.mp = (s16)viewer.mp + fight.mp < 0 ? 0 : viewer.mp + fight.mp;
        if (port_cheat_invincible()) {
            fight.hp = 0;
        } else if ((s16)viewer.hp + fight.hp <= 0) {
            player_kill(0);
        } else {
            viewer.hp += fight.hp;
        }
    }
    if (fight.push_x != 0 || fight.push_z != 0) {
        s16 x = (s16)fight.push_x, z = (s16)fight.push_z;

        if (!here) {
            st_seam_quarter_turns(&x, &z, st_seam_turn(1));
        }
        vis_table_a.push_x += x;
        vis_table_a.push_z += z;
    }
    fight.hp = fight.mp = fight.push_x = fight.push_z = 0;
}

void st_seam_fight_frame(void) {
    if (!st_seam_open()) {
        return;
    }
    receive(0);
    shots_meet();
}

void st_seam_fight_enter(void) {
    int i;

    for (i = 0; i < fight.hits_n; i++) {
        take_hit(fight.hits[i].index, fight.hits[i].hurt, fight.hits[i].heavy, fight.hits[i].died, fight.hits[i].hp);
    }
    fight.hits_n = 0;
    for (i = 0; i < ST_EFFECT_SLOTS; i++) {
        if (guest_mode[i] != 0) {
            effects.slots[i].draw_mode = guest_mode[i];
            guest_mode[i] = 0;
        }
    }
    shots_take();
    for (i = 0; i < fight.stopped_n; i++) {
        StEffect *e = &effects.slots[fight.stopped[i].slot];

        if (guest[fight.stopped[i].slot] && e->kind == fight.stopped[i].kind) {
            e->flags = ST_EFFECT_FREE;
            guest[fight.stopped[i].slot] = 0;
        }
    }
    fight.stopped_n = 0;
}

void st_seam_fight_behind(void) {
    int i;

    for (i = 0; i < CREATURES; i++) {
        const int is_door_leaf = i >= 56 && i < PORT_CREATURES_DISC;

        fight.creatures[i] = vis_table_a.entries[i];
        if (fight.creatures[i].spawn_chance == 255 || is_door_leaf) {
            fight.creatures[i].state = CREATURE_STATE_WAITING;
        }
    }
    for (i = 0; i < TYPES; i++) {
        fight.types[i] = vis_table_a.types[i];
    }
    fight.area = area_state.area;
    if (fight.blows_n > 0) { /* (a body that struck him pushes too) */
        fight.push_x += vis_table_a.push_x;
        fight.push_z += vis_table_a.push_z;
    }
    vis_table_a.push_x = vis_table_a.push_z = 0;
    shots_follow();
}

void st_seam_fight_crossed(void) {
    receive(1);
    fight.shots_n = 0;
    known_none();
}
