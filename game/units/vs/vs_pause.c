/*
 * The pause menu's third line, CONTROLS, between CONTINUE and EXIT (docs/VERSUS.md "The controls window"): compiled into
 * VS.EXE (its symbols are prefixed prg_vs_).
 *
 * The game's banners are whole words of one picture (hud_draw_banner, texture page 63), and CONTROLS is not among them. It
 * is put together from their letters: C, O, N and T are CONTINUE's, S is PAUSE's, R is PAUSE's P with a leg of EXIT's X,
 * L is CONTINUE's E without its upper arms.
 *
 * round_draw_frame draws CONTINUE and EXIT; before the frame goes to the GPU (KF_PORT_HOOK(vs_frame_draw)) their quads
 * are moved apart and given this menu's levels, and the letters are linked in beside them. The game's loop knows two
 * choices: vs_pause_frame (from KF_PORT_HOOK(vs_choice_frame)) keeps the three and leaves it 0 or 1.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/core/buffer.h>
#include <versus/core/data.h>
#include <versus/core/main.h>
#include <versus/core/pad.h>

#include <port/disc_release.h>

#include "vs_port.h"

extern u32 screen_start_frame;
extern s32 fight_banner;

#define PHASE_FIGHT 1 /* round_phase, and the pause menu's banner (src/versus/core/main.c) */
#define PHASE_PAUSE 2
#define BANNER_PAUSE 12
#define FADE 16

#define ROWS 3
#define ROW_TOP 119
#define ROW_STEP 21
#define ROW_HEIGHT 16
#define WORD_LEFT 107

#define BANNER_PAGE 63 /* hud_draw_banner's kinds from 9 on */
#define CONTINUE_V 199
#define JAPANESE_CONTINUE_V 200 /* (vs_release_hud.c) */
#define EXIT_V 218
#define DIM 6 /* a line's level (of 16) without the cursor, and how far it rises with it */
#define RISE 10

static int at; /* the line the cursor is on */
static int lit[ROWS] = { RISE, 0, 0 };
static u32 since; /* the pause this is about */

/* a letter, or a part of one: where in the word, how large, from where in the page. PAUSE is elsewhere in the Japanese
 * disc's page */
#define LETTERS 10
#define P_OF_R 4
#define LAST_S 9
typedef struct {
    u8 x, y, w, h, u, v, uw, vh;
} Letter;
static const Letter letters[LETTERS] = {
    { 0, 0, 15, 17, 0, 199, 15, 17 }, /* C */
    { 15, 0, 14, 17, 15, 199, 14, 17 }, /* O */
    { 29, 0, 13, 17, 29, 199, 13, 17 }, /* N */
    { 43, 0, 12, 17, 42, 199, 12, 17 }, /* T */
    { 57, 1, 12, 16, 110, 199, 12, 14 }, /* R: P */
    { 62, 9, 7, 8, 44, 226, 7, 8 }, /* ... and its leg */
    { 70, 0, 14, 17, 15, 199, 14, 17 }, /* O */
    { 84, 1, 4, 13, 88, 203, 4, 10 }, /* L: E's stem */
    { 84, 14, 13, 3, 88, 213, 13, 3 }, /* ... and its foot */
    { 97, 1, 11, 16, 157, 199, 11, 14 }, /* S */
};

static const Letter japanese_p = { 57, 1, 12, 16, 180, 1, 12, 14 };
static const Letter japanese_s = { 97, 1, 11, 16, 225, 1, 11, 14 };

static const Letter *letter(int i) {
    if (port_disc_release()->language != PORT_LANGUAGE_JAPANESE) {
        return &letters[i];
    }
    return i == P_OF_R ? &japanese_p : i == LAST_S ? &japanese_s : &letters[i];
}

int vs_pause_row(int y) {
    int row = y < ROW_TOP - 2 ? -1 : (y - (ROW_TOP - 2)) / ROW_STEP;

    return row < ROWS ? row : -1;
}

static void take(int buttons) {
    int n;

    for (n = 0; n < 2; n++) {
        vs_pad_state.pads[n].pressed &= ~buttons;
    }
}

int vs_pause_frame(int *choice, int row, int step) {
    int pressed = vs_pad_state.pads[0].pressed | vs_pad_state.pads[1].pressed;

    if (since != screen_start_frame) {
        since = screen_start_frame;
        at = 0;
        lit[0] = RISE;
        lit[1] = lit[2] = 0;
    }
    if (row >= 0) {
        at = row;
    }
    at += step + ((pressed & PAD_BUTTON_DOWN) != 0) - ((pressed & PAD_BUTTON_UP) != 0);
    at = at < 0 ? 0 : at >= ROWS ? ROWS - 1 : at;
    take(PAD_BUTTON_UP | PAD_BUTTON_DOWN);
    *choice = at == ROWS - 1;
    if (at == 1 && (pressed & PAD_BUTTON_CROSS)) {
        take(PAD_BUTTON_CROSS);
        return 1;
    }
    return 0;
}

static void place(POLY_FT4 *p, int row, int level) {
    int top = ROW_TOP + row * ROW_STEP;

    p->y0 = p->y1 = top;
    p->y2 = p->y3 = top + ROW_HEIGHT;
    setRGB0(p, level * 8, level * 8, level * 8);
}

void vs_pause_draw(void) {
    int elapsed = (int)(vs_pad_state.vsync_count - screen_start_frame), fade, i;
    int leaves = round_phase == PHASE_FIGHT && fight_banner == BANNER_PAUSE && elapsed < FADE;
    int level[ROWS];
    POLY_FT4 *p = (POLY_FT4 *)vs_gfx_state.packet->start, *end = (POLY_FT4 *)vs_gfx_state.packet->cur, *beside = 0;

    if (round_phase != PHASE_PAUSE && !leaves) {
        return;
    }
    fade = elapsed > FADE ? FADE : elapsed;
    fade = leaves ? FADE - fade : fade;
    for (i = 0; i < ROWS; i++) {
        lit[i] += round_phase != PHASE_PAUSE ? 0 : i == at && lit[i] < RISE ? 1 : i != at && lit[i] > 0 ? -1 : 0;
        level[i] = (DIM + lit[i]) * fade / FADE;
        level[i] = level[i] > 15 ? 15 : level[i]; /* (hud_draw_banner's brightest) */
    }
    /* the frame's first packets are the names' letters and the banners, all of one kind */
    for (; p + 1 <= end && getlen(p) == 9 && getcode(p) == 46; p++) {
        if (p->tpage == BANNER_PAGE && (p->v0 == CONTINUE_V || p->v0 == JAPANESE_CONTINUE_V || p->v0 == EXIT_V) && p->u0 == 0) {
            place(p, p->v0 == EXIT_V ? ROWS - 1 : 0, level[p->v0 == EXIT_V ? ROWS - 1 : 0]);
            beside = p;
        }
    }
    if (beside == 0) {
        return;
    }
    for (i = 0; i < LETTERS; i++) {
        const Letter *l = letter(i);
        int x = WORD_LEFT + l->x, y = ROW_TOP + ROW_STEP + l->y;

        p = (POLY_FT4 *)vs_gfx_state.packet->cur;
        vs_gfx_state.packet->cur = (u_long *)(p + 1);
        setlen(p, 9);
        setcode(p, 46);
        setXY4(p, x, y, x + l->w, y, x, y + l->h, x + l->w, y + l->h);
        setUV4(p, l->u, l->v, l->u + l->uw, l->v, l->u, l->v + l->vh, l->u + l->uw, l->v + l->vh);
        setRGB0(p, level[1] * 8, level[1] * 8, level[1] * 8);
        p->clut = beside->clut;
        p->tpage = beside->tpage;
        addPrim(beside, p); /* (linked after it: over the box, which the game adds last) */
    }
}
