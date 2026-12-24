/*
 * What the port's own VS.EXE files share (game/units/vs/vs_*.c, compiled into VS.EXE).
 */
#ifndef VS_PORT_H
#define VS_PORT_H

#include <kf/lib/types.h>

/* vs_cpu.c */
void vs_cpu_round_start(void);
/* a creature for an empty slot of the computer's team, not one the team (3 slots, -1 empty) has */
int vs_cpu_pick_creature(const s32 *team);
/* with the 2D controls: which way around the opponent the computer's fighter n walks, 0 neither */
int vs_cpu_side(int n);

/* vs_mouse.c: the setup page's pass, before it reads the buttons; its lines */
void vs_mouse_setup_frame(int rows);

/* vs_rules.c */
void vs_rules_round_start(void);
void vs_rules_vblank(int fighting);
void vs_rules_fight_frame(void);

int vs_rules_estimate(int id, int total); /* a hit's damage by fighter id as the rules leave it, and an attack's most */
int vs_rules_estimate_cap(int id, int total);

/* vs_moves.c: a pass of a menu, before it reads the buttons: the screen (PORT_VERSUS_SCREEN_), its width, the creature
 * it is on (-1 none). 1 while the controls window is up: it has had the buttons. The fight closes it */
int vs_moves_frame(int screen, int width, int creature);
void vs_moves_close(void);

/* vs_pause.c: the pause menu with CONTROLS: a pass, before the game reads the buttons (row: the line pointed at, -1 none;
 * step: lines down): 1 to open the controls window; the line at a y of the 320x240 screen, -1 none; its frame's picture */
int vs_pause_frame(int *choice, int row, int step);
int vs_pause_row(int y);
void vs_pause_draw(void);

/* vs_balance.c: a fighter's hit points (0: the game's), percent of its own damage, and the most one attack takes in
 * percent of the opponent's full hit points (0: no limit) */
typedef struct {
    int hp, damage, cap;
} VsBalance;
#define VS_BALANCE_CAP 40
void vs_balance_set(int n, const VsBalance *b);
void vs_balance_of(VsBalance *b, int creature); /* the table's */
void vs_balance_fight_frame(void);
int vs_balance_damage(int id, int total);
int vs_balance_estimate(int id, int total, int cap); /* that, without counting it; or only the cap on a whole attack */
void vs_balance_count(int id, int total);
extern int vs_attack_most[2];

/* vs_league.c */
void vs_league_run(void);

/* vs_cpu.c: its generator's start */
void vs_cpu_seed(unsigned int seed);

/* vs_2d.c */
void vs_2d_round_start(void);
void vs_2d_fight_frame(void);

/* vs_saves.c: on the setup page, each frame */
void vs_saves_setup_frame(void);

#endif
