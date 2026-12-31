/*
 * Quick Interactions (settings key quick_interactions, docs/GAMEPLAY.md): the moments in which the game takes the
 * controls away only to show a transition pass quickly, a spoken line can be cut short, and a person says all they have
 * to say in one talk.
 *
 * The game does everything it did, tick for tick: in such a moment a tick lasts one vertical blank instead of the game
 * speed's 2 to 5. The rules for talks are here (port/platform/quick_interactions.c: no state, no game headers); what the
 * game is doing is read in game/st_quick_interactions.c. All of it runs on the game's thread.
 */
#ifndef PORT_QUICK_INTERACTIONS_H
#define PORT_QUICK_INTERACTIONS_H

#ifdef __cplusplus
extern "C" {
#endif

/* render_settings.quick_interactions (port/render/render.c) */
int port_quick_interactions(void);

/* world_state.talk_overlay_state, as talk_draw_overlay goes through it (src/game/ui/ui_draw.c) */
enum {
    PORT_TALK_NONE,
    PORT_TALK_FADE_IN,  /* the screen darkens, the speaker's first gesture */
    PORT_TALK_CARD_IN,  /* the words fade in; a spoken line has begun */
    PORT_TALK_CARD,     /* the words are up until the line ends, or a sign is closed */
    PORT_TALK_CARD_OUT,
    PORT_TALK_CARD_DONE,
    PORT_TALK_FADE_OUT
};

typedef enum {
    PORT_TALK_PLAYS,  /* at the game's speed */
    PORT_TALK_HURRIES, /* a transition: this tick is a short one */
    PORT_TALK_CUT     /* the spoken line ends now */
} PortTalkPace;

/* `state`: a PORT_TALK_*; `is_sign`: words to read, which the game closes itself on a button; `skip_pressed`: the player
 * asked for the line's end */
PortTalkPace port_quick_talk_pace(int state, int is_sign, int skip_pressed);

/* Whether the talk goes on by itself: `voice`, the speaker's (CreatureType.talk_id), has a conversation the game spreads over
 * several talks, and `lines_spoken` of it (game_progress.talk_counts) leave some. 0 for the voices whose lines answer to
 * events: a boss's, a guard's, a shopkeeper's. */
int port_quick_talk_goes_on(int voice, int lines_spoken);

/* game/st_quick_interactions.c */

/* From VSync (port/sdk/etc.c), once for each of play's ticks, its picture made: 1 when the tick is a short one */
int st_quick_interactions_tick(void);
/* From the area's frame hook (game/st_overlay.c): a menu asked for while the area's title is up ends the title, for
 * which the game would keep the menu waiting */
void st_quick_interactions_frame(void);
/* The player examines table B's entry `object` (an AreaObject): a save point does not wait for the title either */
void st_quick_interactions_examined(const void *object);
/* ground_item_pick_up holds `ground_item` (a GroundItem), and lets go of it */
void st_quick_interactions_item_held(const void *ground_item);
void st_quick_interactions_item_released(void);

#ifdef __cplusplus
}
#endif

#endif
