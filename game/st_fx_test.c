/*
 * --fx-test (port/include/port/fx_test.h): the game's effects on demand, for tools/fx-compare (the oracle against the
 * native renderer, effect by effect; docs/FX_COMPARE.md) and for looking at one effect by hand.
 *
 * The creatures' spells are effect kinds 48..169 (effects.defs): an attack script (command 48,
 * creature_run_script_command in src/maps/common/creature_commands.c) calls creature_spawn_attack_hits at its hit
 * frames, which spawns arg.hit.effect from the hit's vertex through effect_spawn_attack. The effect's models are the
 * creature's own (its model slot + 16), so only an area whose creatures attack with a kind can show it. `cast` makes
 * a live creature of that type run that script, put in front of the viewer and within the script's reach: the
 * game's own code then does the rest (the animation, the hit frames, the spawn, the effect's flight). `spawn` calls
 * effect_spawn_attack itself, for a look at the effect alone.
 *
 * The player's magics are kinds 0..17: `magic` loads one into the right hand's magic (player_load_magic, as the
 * equip screen does) and casts it (player_cast_magic, as a full gauge's cast does).
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/area/area.h>
#include <game/world/vis.h>
#include <game/effect/effect.h>
#include <game/player/player.h>
#include <game/creature/creature.h>
#include <game/area/hooks.h>
#include <game/world/world_ids.h>
#include <port/fx_test.h>
#include <port/host.h>
#include <port/names.h>

#define ATTACK_COMMAND 48

static int heal, still, trace_left;
static VECTOR still_pos[64];
static SVECTOR still_rot[64];
static int still_caster = -1;

/* the script index of type t's attack script spawning effect `kind`, or -1 */
static int attack_script(const CreatureType *t, int kind) {
    int i;

    for (i = 0; i < 24 && t->scripts[i] != NULL; i++) {
        const CreatureScript *s = t->scripts[i];

        if (s->command == ATTACK_COMMAND && s->arg.hit.effect == kind) {
            return i;
        }
    }
    return -1;
}

static int type_live(int t) {
    const Creature *e = vis_table_a.entries;
    int i, n = 0;

    for (i = 0; i < 64; i++, e++) {
        n += e->spawn_chance != 0xff && e->type == t;
    }
    return n;
}

static void list(void) {
    int t, i;

    port_log("[fx] list: vblank %u area %d viewer %d %d %d yaw %d\n", port_vblank_count, area_state.loaded_area,
        (int)viewer.position.vx, (int)viewer.position.vy, (int)viewer.position.vz, viewer.view_rot.vy & 0xfff);
    for (t = 0; t < 16; t++) {
        const CreatureType *r = &vis_table_a.types[t];
        char kinds[256];
        int n = 0, seen[256] = { 0 };

        if (r->unk00 == 0xff) {
            break;
        }
        kinds[0] = 0;
        for (i = 0; i < 24 && r->scripts[i] != NULL; i++) {
            const CreatureScript *s = r->scripts[i];
            int k = s->arg.hit.effect;

            if (s->command == ATTACK_COMMAND && k > 0 && k < 256 && !seen[k] && n < (int)sizeof kinds - 8) {
                seen[k] = 1;
                n += __builtin_snprintf(kinds + n, sizeof kinds - (unsigned)n, " %d", k); /* (no stdio.h: -Dlong=int) */
            }
        }
        {
            const char *name = r->kind != 0xffff ? st_names_creature(r->kind) : NULL;

            port_log("[fx] type %d kind %d \"%s\" live %d effects%s\n", t, r->kind == 0xffff ? -1 : (int)r->kind,
                name != NULL ? name : "", type_live(t), kinds[0] ? kinds : " none");
        }
    }
}

/* the viewer's facing along the ground (4096 long), as player_get_launch_vector turns (0, 0, 4096) */
static void forward(long *fx, long *fz) {
    SVECTOR v = { 0, 0, 4096, 0 }, o;

    ApplyMatrixSV(&viewer.camera_matrix, &v, &o);
    {
        long l = SquareRoot0((long)o.vx * o.vx + (long)o.vz * o.vz);

        if (l == 0) {
            *fx = 0;
            *fz = 4096;
            return;
        }
        *fx = (long)o.vx * 4096 / l;
        *fz = (long)o.vz * 4096 / l;
    }
}

/* the live entry nearest the viewer whose type attacks with `kind` (its script in *script), or NULL */
static Creature *caster(int kind, int *script) {
    Creature *e = vis_table_a.entries, *best = NULL;
    long best_d = 0;
    int i;

    for (i = 0; i < 64; i++, e++) {
        int s;
        long dx, dz, d;

        if (e->spawn_chance == 0xff || e->type >= 16 || (s = attack_script(&vis_table_a.types[e->type], kind)) < 0) {
            continue;
        }
        dx = (e->position.vx - viewer.position.vx) >> 4;
        dz = (e->position.vz - viewer.position.vz) >> 4;
        d = dx * dx + dz * dz;
        if (best == NULL || d < best_d) {
            best = e;
            best_d = d;
            *script = s;
        }
    }
    return best;
}

/* puts e `dist` in front of the viewer on his floor, facing him */
static void place(Creature *e, long dist) {
    long fx, fz;
    int h;

    forward(&fx, &fz);
    e->position.vx = viewer.position.vx + fx * dist / 4096;
    e->position.vz = viewer.position.vz + fz * dist / 4096;
    e->position.vy = viewer.position.vy;
    h = (ratan2(e->position.vz - viewer.position.vz, e->position.vx - viewer.position.vx) - 1024) & 0xfff;
    /* facing the viewer: player_heading is the heading creatures turn to when they face him */
    e->rotation.vy = (short)h;
    e->target_heading = (short)h;
    /* in the viewer's block and region: drawn as the blocks he sees are (the creature's own movement then finds its
     * block on the floor it stands on, and keeps it in that region) */
    if (viewer.block >= 0) {
        e->block = (u16)viewer.block;
        e->region = vis_records[viewer.block].region;
    }
}

/* a cast spawns its creature first when it is waiting (creature_update_spawn's spawn, made here: the game spawns
 * only as the viewer enters the creature's zone), then puts it in front of the viewer and starts the script */
static struct {
    int kind, dist, entry, script, frames, phase;
    long y;
} pending = { -1, 0, -1, -1, 0, 0, 0 };

static void cast(const PortFxStep *s) {
    int script = -1;
    Creature *e = caster(s->arg[0], &script);

    if (e == NULL) {
        port_log("[fx] cast %d: no live creature here attacks with it\n", s->arg[0]);
        return;
    }
    pending.kind = s->arg[0];
    pending.dist = s->n_args >= 2 ? s->arg[1] : 0;
    pending.entry = (int)(e - vis_table_a.entries);
    pending.script = script;
    pending.frames = 0;
    pending.phase = 0;
    still_caster = pending.entry;
}

static void cast_pending(void) {
    Creature *e;
    const CreatureScript *sc;
    long dist;

    if (pending.entry < 0) {
        return;
    }
    e = &vis_table_a.entries[pending.entry];
    sc = vis_table_a.types[e->type].scripts[pending.script];
    /* within reach: creature_run_script_command spawns while player_dist_xz < radius + reach + 512 */
    dist = (long)e->radius + sc->arg.hit.reach + 256;
    if (pending.dist > 0 && pending.dist < dist) {
        dist = pending.dist;
    }
    if (dist > 6000) {
        dist = 6000;
    }
    /* not drawn after 40 frames (beyond a wall, or no floor there): nearer, 70% each time, to 1000 */
    {
        int i;

        for (i = 0; i < pending.frames / 40; i++) {
            dist = dist * 7 / 10;
        }
        dist = dist < 1000 ? 1000 : dist;
        if (pending.frames > 0 && pending.frames % 40 == 0) {
            pending.phase = 0;
        }
    }
    if (++pending.frames > 300) {
        port_log("[fx] cast %d: entry %d not ready (state %d, drawn %d)\n", pending.kind, pending.entry, e->state,
            e->draw_state);
        pending.entry = -1;
        return;
    }
    if (e->state != 1 && e->state != 2) {
        /* spawned as creature_update_spawn spawns a waiting entry (which it does only as the viewer enters its
         * zone): kept while within 28672 of him (zone 255) */
        Creature *cur = vis_table_a.current;
        CreatureType *r = &vis_table_a.types[e->type];
        s32 index = vis_table_a.current_index;

        creature_set_current(e);
        vis_table_a.current_index = pending.entry;
        vis_table_a.unk612C += r->unk12;
        vis_table_a.spawn_cost_total += e->spawn_cost;
        creature_spawn(e, r);
        e->unk1B = 255;
        e->aggressive = e->range_bits = 0xffff;
        e->action = (r->actions & CREATURE_ACTION_DORMANT) ? CREATURE_ACTION_DORMANT : 0;
        area_state.hooks->creature_pick_move();
        e->zone = 255;
        vis_table_a.current_index = index;
        creature_set_current(cur);
        port_log("[fx] cast %d: entry %d spawned (state %d)\n", pending.kind, pending.entry, e->state);
    }
    /* put in front of the viewer until it is drawn (its block found, its model loaded) and stands on the floor */
    if (pending.phase == 0) {
        place(e, dist);
        e->position.vy = viewer.position.vy;
        pending.phase = 1;
        pending.y = 0x7fffffff;
        return;
    }
    if (e->draw_state != 1 || e->position.vy != pending.y) {
        pending.y = e->position.vy;
        place(e, dist);
        e->position.vy = pending.y;
        return;
    }
    place(e, dist);
    e->position.vy = pending.y;
    e->script_index = (u8)pending.script;
    e->script = vis_table_a.types[e->type].scripts[pending.script];
    e->command = e->script->command;
    e->anim = e->script->anim;
    e->anim_step = e->script->anim_step;
    e->script_state = 0;
    e->anim_frame = 0;
    port_log("[fx] cast %d: script reach %d bearing %d frames %d %d %d vertex %d %d %d offset %d %d %d anim_step %d\n",
        pending.kind, sc->arg.hit.reach, sc->arg.hit.bearing_limit, sc->arg.hit.frame[0], sc->arg.hit.frame[1],
        sc->arg.hit.frame[2], sc->arg.hit.vertex[0], sc->arg.hit.vertex[1], sc->arg.hit.vertex[2],
        sc->arg.hit.offset[0], sc->arg.hit.offset[1], sc->arg.hit.offset[2], sc->anim_step);
    port_log("[fx] cast %d: vblank %u entry %d type %d (kind %d \"%s\") script %d at %d %d %d, %d in front, reach %d, "
             "ready after %d frames\n",
        pending.kind, port_vblank_count, pending.entry, e->type, (int)vis_table_a.types[e->type].kind,
        st_names_creature(vis_table_a.types[e->type].kind) ? st_names_creature(vis_table_a.types[e->type].kind) : "",
        pending.script, (int)e->position.vx, (int)e->position.vy, (int)e->position.vz, (int)dist, (int)sc->arg.hit.reach,
        pending.frames);
    pending.entry = -1;
}

static void spawn(const PortFxStep *s) {
    int script = -1;
    Creature *e = caster(s->arg[0], &script);
    long fx, fz, dist = s->n_args >= 2 ? s->arg[1] : 2048;
    VECTOR p;

    if (e == NULL) {
        port_log("[fx] spawn %d: no live creature here attacks with it\n", s->arg[0]);
        return;
    }
    forward(&fx, &fz);
    p.vx = viewer.position.vx + fx * dist / 4096;
    p.vz = viewer.position.vz + fz * dist / 4096;
    p.vy = viewer.position.vy + (s->n_args >= 3 ? s->arg[2] : -600);
    p.pad = 0;
    effect_spawn_attack(e, s->arg[0], &p);
    port_log("[fx] spawn %d: from entry %d at %d %d %d\n", s->arg[0], (int)(e - vis_table_a.entries), (int)p.vx,
        (int)p.vy, (int)p.vz);
}

static void magic(const PortFxStep *s) {
    int kind = s->arg[0];

    if (kind < 0 || kind > 17) {
        port_log("[fx] magic %d: not a magic (0..17)\n", kind);
        return;
    }
    if (viewer.magic_ids[0] != kind) {
        player_load_magic((u16)kind, 0); /* (a V:magic:K step earlier, with a vblank 0 .. : loaded then, cast now) */
    }
    if (s->n_args >= 2 && s->arg[1] == 0) {
        port_log("[fx] magic %d: loaded\n", kind);
        return;
    }
    viewer.mp = viewer.max_mp > 999 ? viewer.max_mp : 999;
    viewer.shot_magic[0] = 255;
    player_cast_magic((u8)kind, 0);
    port_log("[fx] magic %d: shots %d every %d\n", kind, viewer.shots_left[0], viewer.shot_interval[0]);
}

static void trace(void) {
    const StEffect *e = effects.slots;
    int i;

    if (still_caster >= 0) {
        const Creature *c = &vis_table_a.entries[still_caster];

        port_log("[fx] trace: vblank %u caster %d state %d vis %d draw %d command %d script %d anim %d frame %d step %d "
                 "miss %d dist %d bearing %d at %d %d %d\n",
            port_vblank_count, still_caster, c->state, c->visibility, c->draw_state, c->command, c->script_index, c->anim,
            (short)c->anim_frame, c->anim_step, c->attack_miss, (int)c->player_dist_xz, c->player_bearing,
            (int)c->position.vx, (int)c->position.vy, (int)c->position.vz);
    }

    for (i = 0; i < ST_EFFECT_SLOTS; i++, e++) {
        if (e->flags != ST_EFFECT_FREE) {
            port_log("[fx] trace: vblank %u slot %d kind %d mode %d flags 0x%x model %d part %d life %d at %d %d %d\n",
                port_vblank_count, i, e->kind, e->draw_mode, e->flags, e->model, e->part, e->life, (int)e->position.vx,
                (int)e->position.vy, (int)e->position.vz);
        }
    }
}

void st_fx_test_frame(void) {
    PortFxStep s;
    int i;

    if (heal) {
        /* (a creature's spell can take more than a new character's HP in one hit) */
        viewer.max_hp = viewer.hp = 9999;
        viewer.mp = viewer.max_mp;
    }
    if (still) {
        Creature *e = vis_table_a.entries;

        for (i = 0; i < 64; i++, e++) {
            if (i != still_caster && e->spawn_chance != 0xff) {
                e->position = still_pos[i];
                e->rotation = still_rot[i];
            }
        }
    }
    cast_pending();
    if (trace_left > 0) {
        trace_left--;
        trace();
    }
    while (port_fx_test_take(port_vblank_count, &s)) {
        switch (s.op) {
        case PORT_FX_LIST:
            list();
            break;
        case PORT_FX_CAST:
            cast(&s);
            break;
        case PORT_FX_SPAWN:
            spawn(&s);
            break;
        case PORT_FX_MAGIC:
            magic(&s);
            break;
        case PORT_FX_HEAL:
            heal = 1;
            break;
        case PORT_FX_STILL:
            still = 1;
            for (i = 0; i < 64; i++) {
                still_pos[i] = vis_table_a.entries[i].position;
                still_rot[i] = vis_table_a.entries[i].rotation;
            }
            break;
        case PORT_FX_TRACE:
            trace_left = s.arg[0];
            break;
        }
    }
}
