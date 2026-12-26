/*
 * Versus mode's additions (docs/VERSUS.md): the computer opponent, and the setup page run by either controller from one
 * save. The game's side is game/units/vs/vs_cpu.c and vs_menu.c (compiled into VS.EXE), the host's
 * port/platform/versus.c.
 *
 * Safe to include from game code: no host headers, no `long`.
 */
#ifndef PORT_VERSUS_H
#define PORT_VERSUS_H

#ifdef __cplusplus
extern "C" {
#endif

/* who player 1 fights: render_settings.versus_opponent */
#define PORT_VERSUS_2P 0 /* a second player, as on the PS1 */
#define PORT_VERSUS_CPU_EASY 1
#define PORT_VERSUS_CPU_NORMAL 2
#define PORT_VERSUS_CPU_HARD 3
#define PORT_VERSUS_OPPONENTS 4

int port_versus_opponent(void);
/* chosen on the setup page: set and remembered in the settings file */
void port_versus_set_opponent(int opponent);
/* the level the computer plays fighter n (0, 1) at, 0 when a player does (--versus-demo gives it fighter 0 too) */
int port_versus_cpu(int n);

/* Versus mode's menus (docs/CONTROLS.md "Versus mode"): one is up, `width` (320 or 640) by 240, for this pass. The
 * pointer is free from here on (port_versus_menu_done: a fight takes it away again). What the mouse did since the
 * last pass; 0 when there is no mouse (off in the settings, no pointer yet, the F1 menu open) */
typedef struct {
    int x, y;
    int moved, pressed, released, right, middle; /* 1: since the last pass (the left button's press and release) */
    int wheel; /* notches, + up */
} PortVersusMouse;
int port_versus_menu(int width, PortVersusMouse *mouse);
void port_versus_menu_done(void);
/* that pass's picture is a vblank long, not the PS1's three; 0 in a replay, which keeps those */
int port_versus_menu_frame(void);
/* a frame of the fight is being drawn: two vblanks long, the PS1's (port/sdk/etc.c) */
void port_versus_fight_frame(void);
/* the items' picture asked for is there at once (Instant Menus) */
int port_versus_instant(void);
void port_cd_deliver_due(void); /* (port/sdk/cd.c) */
void port_cd_read_done(void);   /* (port/sdk/cd.c) the drive as after a read of the game's own */

/* the controls window and the menus' button prompts (game/units/vs/vs_moves.c, port/ui/versus_view.cpp): the screen that
 * is up, the window's page over it (0: it is closed; PORT_VERSUS_PAGE_*), and the moves it lists */
enum {
    PORT_VERSUS_SCREEN_NONE,
    PORT_VERSUS_SCREEN_SETUP,
    PORT_VERSUS_SCREEN_ANSWER, /* a question with a way back */
    PORT_VERSUS_SCREEN_NOTICE,
    PORT_VERSUS_SCREEN_CREATURES,
    PORT_VERSUS_SCREEN_HOLDING, /* a creature of the team is being moved */
    PORT_VERSUS_SCREEN_ENTRY,
    PORT_VERSUS_SCREEN_ITEMS,
    PORT_VERSUS_SCREEN_PAUSE,
    PORT_VERSUS_SCREEN_QUESTION /* the match's end: no way back */
};
enum { PORT_VERSUS_PAGE_CONTROLS = 1, PORT_VERSUS_PAGE_MOVES };
#define PORT_VERSUS_MOVES 6 /* TRIANGLE, then CIRCLE or CROSS; SQUARE, then CIRCLE or CROSS */
typedef struct {
    int creature;
    int gauge; /* full, in vblanks of filling */
    int has[PORT_VERSUS_MOVES];
    int damage[PORT_VERSUS_MOVES]; /* percent of the opponent's full hit points, -1 without an opponent */
    int cost[PORT_VERSUS_MOVES]; /* of the gauge */
} PortVersusMoves;
void port_versus_screen(int screen, int page, const PortVersusMoves *moves, int count);
/* (the host's) the screen now, NONE when none has been up for a while */
int port_versus_screen_now(int *page, const PortVersusMoves **moves, int *count);
/* the settings name ("W", "Pad y") of what gives this button of the pad (one of LIBPAD's bits): in a menu, or in a
 * fight for player 0 or 1; a controller's or a key's. "" for none (port/platform/controls.c) */
const char *port_controls_versus_name(int player, unsigned int pad, int menu, int controller);
/* (from KF_PORT_HOOK(vs_fight_frame)) the fighters are about to move: the keys are the fight's */
void port_controls_versus_fight(void);

/* --versus-idle: the computer's fighters stand still */
int port_versus_idle(void);

/* the rules of a match (the F1 menu's Gameplay > Versus Mode, docs/VERSUS.md "Rules"): the round's seconds (0: no
 * limit), the damage fighter n does in percent, and the 2D controls */
#define PORT_VERSUS_TIME 30
int port_versus_time(void);
int port_versus_damage(int n);
int port_versus_2d(void);
/* the creatures' hit points and damage evened out (game/units/vs/vs_balance.c) */
int port_versus_balance(void);

/* --versus-league FILE: the fights to play (game/units/vs/vs_league.c), and what came of each; the program ends with
 * the list */
typedef struct {
    int creature[2], hp[2], damage[2]; /* hit points (0: the game's), percent of the game's damage (0: both the table's, and
                                        * its cap) */
    int cap, seed;
} PortVersusFight;
int port_versus_league(void);
int port_versus_league_next(PortVersusFight *fight);
void port_versus_league_result(const PortVersusFight *fight, int winner, int how, int vblanks, int left_1p, int left_2p,
    int most_1p, int most_2p);

/* the fight's music (port/music/versus_music.c), told at every vblank of a match: whether it loops (a round longer than
 * it), and the count of XA sectors played (port_xa_sectors_played) when it began */
void port_versus_music(int loop, unsigned int began);
unsigned int port_xa_sectors_played(void);
/* the drive's next sector (port/sdk/cd.c), back at the file's start before its end while the music loops */
unsigned int port_versus_music_wrap(unsigned int lba);
/* a decoded sector (stereo, 37,800 Hz; the `played`th of the program): the loop's frames in its place */
void port_versus_music_frames(int channel, unsigned int played, short *pcm, int frames);

/* a round's end, for the log: round_phase as the fight ended (5 the time is up, 6 and 7 a
 * ring out) and as it was decided (8 1P wins, 9 2P does, 4 neither), and each side's creature and hit points left */
void port_versus_round_over(int ended, int decided, int creature_1p, int hp_1p, int creature_2p, int hp_2p);

/* ---- The decomp's KF_PORT_HOOK sites in VS.EXE (kf/lib/port_hook.h) ------------------------------------------- */
/* pad_update_buttons's end: outside the fight each controller has both controllers' buttons */
void port_hook_vs_pads(void);
/* menu_vs_setup_run, each frame before it reads the buttons */
void port_hook_vs_setup_frame(void);
/* menu_vs_setup_draw, before the page's rows */
void port_hook_vs_setup_draw(void);
/* round_play as a round starts, and before the two fighters are updated */
void port_hook_vs_round_start(void);
void port_hook_vs_fight_frame(void);
/* the match's rules (game/units/vs/vs_rules.c, vs_2d.c) */
void port_hook_vs_round_time(void *timer);
void port_hook_vs_clock_value(int *value);
void port_hook_vs_clock_digit(void *p, int i, int still);
void port_hook_vs_damage(int id, int *total);
void port_hook_vs_fighters_loaded(void); /* (vs_balance.c) */
void port_hook_vs_fight_frame_end(void);
void port_hook_vs_fighter_draw(int i);
void port_hook_vs_fighter_drawn(int i);

/* the menus' passes, for the mouse and their speed (game/units/vs/vs_mouse.c) */
void port_hook_vs_creature_frame(int player, int holding);
void port_hook_vs_item_frame(int player);
void port_hook_vs_item_picture(void);
void port_hook_vs_card_port_frame(int port);
void port_hook_vs_choice_frame(int *choice);
/* cd_read_member without the drive's waits, with Instant Menus (port/platform/versus.c) */
int port_take_over_vs_cd_read_member(int *result, const void *pos, int start, int sectors, void *buf);

/* the fight's drawing, for the native renderer (game/units/vs/vs_render.c): observe only */
void port_hook_vs_frame_begin(void);
void port_hook_vs_frame_draw(void);
void port_hook_vs_prims_begin(void);
void port_hook_vs_prims_end(void);
void port_hook_vs_model_node(int i);
void port_hook_vs_effect_part(const void *pos);
void port_hook_vs_mesh_begin(void);
void port_hook_vs_mesh_draw_part(int part);
void port_hook_vs_ground_quad(int n, int r, const void *q, int key);
void port_hook_vs_ring(int n, int r, int open, int semi, const void *screen, const void *greys, const unsigned char *fade);
void port_hook_vs_guard_flash(int n, const void *colours);
void port_hook_vs_sparks(void);

/* ---- The host's side ------------------------------------------------------------------------------------------- */
int port_versus_parse_option(int argc, char **argv, int *i);
const char *port_versus_usage(void);

#ifdef __cplusplus
}
#endif

#endif
