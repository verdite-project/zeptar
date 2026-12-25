/*
 * The HUD's fade when idle (docs/ON_SCREEN.md; the setting hud_fade, off by default), after KF4
 * holyland's: the game's HUD (the HP and MP numbers, the weapon and magic gauges, the status icons), the status
 * timers and the minimap fade together after a few seconds in which nothing they show happened, and come back when
 * something does. Walking and running, looking about and talking do not bring them back.
 *
 * Display only: the game draws its HUD as ever and nothing of its memory is written; the native renderer's modern
 * picture draws the HUD's records see-through. The PS1 look and the oracle show the HUD as the PS1 does.
 *
 * Parts:
 * - game/st_hud_fade.c (game side, read only): whether something the HUD shows happened since the last vblank, or
 *   must stay in view;
 * - port/platform/hud_fade.c (host): the timing, stepped by the vblank count, so headless pictures are the same
 *   every run;
 * - port/render/render_2d.c (the HUD's records), port/ui/status_view.cpp (the timers, the minimap): the drawing.
 *
 * Not faded: the damage numbers (they show on a hit), the quick item row, the game's messages, the FPS counter, the
 * port's own messages, versus mode's HUD. Safe to include from game-side code.
 */
#ifndef PORT_HUD_FADE_H
#define PORT_HUD_FADE_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PORT_HUD_FADE_OFF,  /* always shown (the default, the PS1's) */
    PORT_HUD_FADE_DIM,  /* down to a quarter */
    PORT_HUD_FADE_HIDE, /* down to nothing */
    PORT_HUD_FADE_COUNT
};

/* the setting as it applies now: off in the PS1 look and the oracle (port/render/render.c) */
int port_hud_fade_mode(void);

/* (game side, every vblank) 1: something the HUD shows happened, or must stay in view: a swing, a guard or a bow drawn, a
 * spell, an item (the quick item row open, a timed effect begun or over), HP or MP moving by more than a point (a
 * hit, healing), a damage number; the gauges filling again after a swing or a spell; HP at a quarter or less, an
 * ailment; play not running (a menu, a load) */
int st_hud_fade_woken(void);

/* the poll (port/platform/savestate.c host_vblank), before the status timers' */
void port_hud_fade_vblank(void);
/* how much of the HUD is seen now: 1 all of it, down to 0.25 (Dim) or 0 (Hide) */
float port_hud_fade_alpha(void);

#ifdef __cplusplus
}
#endif

#endif
