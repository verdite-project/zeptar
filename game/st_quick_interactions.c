/*
 * Quick Interactions, the game's side (port/include/port/quick_interactions.h; docs/GAMEPLAY.md).
 *
 * The loops that hold the player (the decomp's names): creature_talk and talk_show_message (src/game/ui/talk.c, and the
 * shops' map_run_shop_visit), known by world_state.talk_overlay_state; ground_item_pick_up (src/game/item/ground_item.c),
 * which slides the item to the eye and away again in 16 ticks each, known by the item's moving; fade_run_frames
 * (src/game/object/object.c), a warp's 17 ticks out and in, known by the call of world_render_frame it makes (CMakeLists.txt
 * sends that one to st_fade_render_frame).
 *
 * A talk goes on with the speaker's next line in creature_talk's own loop, whose frames are st_talk_run_frame's
 * (CMakeLists.txt). No area event runs within a talk, so the area finds the count of lines as after as many talks.
 *
 * Its variables are no part of a save state: what is out of date after a load is checked against the game's own state.
 */
#include <kf/lib/countof.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBSND.H>
#include <game/cd/cd.h>
#include <game/core/data.h>
#include <game/gfx/gfx.h>
#include <game/input/pad.h>
#include <game/input/pad_buttons.h>
#include <game/menu/menu.h>
#include <game/player/player_ids.h>
#include <game/sound/xa.h>
#include <game/ui/talk.h>
#include <game/ui/text.h>
#include <game/world/vis.h>
#include <game/world/world.h>
#include <game/world/world_ids.h>

#include <port/host.h>
#include <port/quick_interactions.h>

#define SPEECH_MODE 0         /* world_state.talk_overlay_mode: creature_talk's, but for the player's death */
#define SIGN_MODE 2           /* world_state.talk_overlay_mode: talk_show_message's */
#define PICTURES_A_VOICE 6    /* TALKMSG.T's */
#define LONGEST_LINE_TICKS 3600 /* xa_stream_finished: a line begun longer ago is over */

static int is_fading; /* the picture being made is fade_run_frames'; until its wait */
static int last_talk_state;

static const GroundItem *held; /* NULL: none */
static int is_held_newly;      /* no tick has passed since */
static VECTOR held_position;   /* as of the last tick */
static SVECTOR held_rotation;

void st_fade_render_frame(VECTOR *position, SVECTOR *rotation) {
    is_fading = game_exit_request == 0; /* (the game's end keeps its slow one) */
    world_render_frame(position, rotation);
}

void st_quick_interactions_item_held(const void *ground_item) {
    held = (const GroundItem *)ground_item;
    is_held_newly = 1;
}

void st_quick_interactions_item_released(void) {
    held = NULL;
}

/* the item is on its way to the eye or from it, and not held there to be looked at */
static int item_is_moving(void) {
    int moved;

    if (held == NULL || viewer.state != VIEWER_STATE_PICK_UP) {
        return 0;
    }
    moved = is_held_newly || held->position.vx != held_position.vx || held->position.vy != held_position.vy ||
        held->position.vz != held_position.vz || held->rotation.vx != held_rotation.vx ||
        held->rotation.vy != held_rotation.vy || held->rotation.vz != held_rotation.vz;
    is_held_newly = 0;
    held_position = held->position;
    held_rotation = held->rotation;
    return moved;
}

static int talk_is_hurrying(void) {
    int state = world_state.talk_overlay_state, is_sign = world_state.talk_overlay_mode == SIGN_MODE;
    int skip = pad_state.buttons[PAD_ACTION_EVENT] | pad_state.buttons[PAD_ACTION_MAGIC_MENU];
    PortTalkPace pace;

    if (!is_sign && state == PORT_TALK_CARD_IN && last_talk_state != state) {
        pad_state.pressed &= ~skip; /* (pressed before the line began: not to skip it) */
    }
    last_talk_state = state;
    pace = port_quick_talk_pace(state, is_sign, (pad_state.pressed & skip) != 0);
    if (pace == PORT_TALK_CUT) {
        /* as if it had played out: the talk's own loop stops the voice and takes the words away */
        viewer.xa_start_tick = cd_state.vsync_count - (LONGEST_LINE_TICKS + 1);
        pad_state.pressed &= ~skip;
        port_log("[interact] a spoken line skipped at vblank %u\n", port_vblank_count);
    }
    return pace == PORT_TALK_HURRIES;
}

/* The next line, as creature_talk begins one: its loop, which would end with the last line's words gone, plays this one */
static void begin_line(int voice) {
    const int line = (int)game_progress.talk_counts[voice];

    if (game_settings.subtitles == 1) {
        talk_load_image(voice * PICTURES_A_VOICE + line, 0);
    }
    xa_start_stream((u8)voice, line);
    game_progress.talk_counts[voice]++;
    SsSetSerialVol(0, 64, 64);
    world_state.talk_overlay_state = PORT_TALK_CARD_IN;
    world_state.talk_frame = 0;
    port_log("[interact] the talk goes on with line %d of voice %d at vblank %u\n", line, voice, port_vblank_count);
}

int st_talk_run_frame(VECTOR *position, SVECTOR *rotation, int arg) {
    const int result = world_run_frame(position, rotation, arg);

    if (world_state.talk_overlay_state == PORT_TALK_CARD_DONE && world_state.talk_overlay_mode == SPEECH_MODE &&
        port_quick_interactions() && talk_stream_file < ARRAY_COUNT(game_progress.talk_counts) &&
        port_quick_talk_goes_on(talk_stream_file, (int)game_progress.talk_counts[talk_stream_file])) {
        begin_line(talk_stream_file);
    }
    return result;
}

int st_quick_interactions_tick(void) {
    int is_quick = is_fading;

    is_fading = 0;
    if (!port_quick_interactions()) {
        return 0;
    }
    is_quick |= item_is_moving();
    is_quick |= talk_is_hurrying();
    return is_quick;
}

/* The game opens no menu and saves nothing until the area's title has come and gone, 6 seconds; the area itself is all
 * there once nothing loads */
static void end_area_title(void) {
    if (area_state.loading == 0 && area_state.entry_fade_start != -1) {
        area_state.entry_fade_start = -1;
        port_log("[interact] the area's title ended at vblank %u\n", port_vblank_count);
    }
}

void st_quick_interactions_frame(void) {
    int is_menu_asked = (pad_state.pressed & (PAD_BUTTON_SELECT | PAD_BUTTON_START)) || pad_state.combo == PAD_COMBO_MENU;

    if (is_menu_asked && port_quick_interactions()) {
        end_area_title(); /* (the press is kept: player_update finds it on the next tick) */
    }
}

void st_quick_interactions_examined(const void *object) {
    if (((const AreaObject *)object)->kind == OBJECT_KIND_SAVE_POINT && port_quick_interactions()) {
        end_area_title();
    }
}
