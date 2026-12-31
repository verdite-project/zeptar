/*
 * Versus mode's setup page, the port's additions (docs/VERSUS.md): compiled into VS.EXE (its symbols are prefixed
 * prg_vs_), called from the decomp's KF_PORT_HOOK sites (kf/lib/port_hook.h).
 *
 * - Either controller works every line and every screen of the setup. The PS1 gives 1P's lines to the first controller
 *   and 2P's to the second. Outside a match vs_pads gives both of the game's pads the buttons of both controllers, so
 *   the game's own checks pass with either.
 * - An eighth line, the opponent: a second player, or the computer at one of three levels (vs_cpu.c). Left, right and
 *   Cross change it; the settings file keeps it.
 * - The computer's team is 2P's, chosen as a player's is. What is left empty of it is drawn by lot when the match
 *   starts and is empty again after it.
 *
 * One save is enough: see vs_saves.c, which lends a loaded save to a player without one.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/core/data.h>
#include <versus/core/pad.h>
#include <versus/menu/menu.h>
#include <versus/menu/menu_local.h>
#include <game/sound/sound.h>
#include <port/versus.h>

#include "vs_port.h"

#define SETUP_ROWS 7 /* the game's lines: START BATTLE .. 2P ITEM SELECT */
#define ROW_OPPONENT SETUP_ROWS /* VsMenuScratch.main_row on the port's line: none of the game's cases */
#define MODE_PAGE 0 /* VsMenuScratch.mode: the page itself */
#define MODE_SETS 1 /* the number of sets, then the match */

#define TEAMS_VBLANKS 75 /* the two teams' picture before a match stays at least this long after the setup page */

static u32 setup_vblank; /* the setup page's last pass */
static int fighting; /* a match is on: the controllers are the two players' */
static u16 held_on; /* the buttons held since a match */
static u8 drawn_by_lot[2][3]; /* the slots cpu_team_fill filled */

/* ---- The controllers --------------------------------------------------------------------------------------------- */

void port_hook_vs_pads(void) {
    /* (active low, as the pads send them; a controller that does not answer holds nothing) */
    u16 first = pad_buffers[0].status == 0 ? pad_buffers[0].buttons : 0xffff;
    u16 second = pad_buffers[1].status == 0 ? pad_buffers[1].buttons : 0xffff;

    vs_rules_vblank(fighting);
    held_on = fighting ? 0xffff : held_on & (u16) ~(first & second);
    if (fighting && !port_versus_cpu(1)) {
        return;
    }
    pad_buffers[0].status = 0;
    /* what is held as a match ends (the button that chose EXIT) is no press on the other pad: nothing until it is let go */
    pad_buffers[0].buttons = (first & second) | (fighting ? 0 : held_on);
    pad_buffers[1].status = 0;
    pad_buffers[1].buttons = fighting ? 0xffff : (first & second) | held_on; /* (the computer's: vs_cpu.c) */
}

/* ---- The computer's team ----------------------------------------------------------------------------------------- */

static void cpu_team_fill(void) {
    int n, i;

    for (n = 0; n < 2; n++) {
        for (i = 0; port_versus_cpu(n) && i < round_count; i++) {
            if (lineups[n].slot[i] == -1) {
                lineups[n].slot[i] = vs_cpu_pick_creature(lineups[n].slot);
                drawn_by_lot[n][i] = 1;
            }
        }
    }
}

static void cpu_team_clear(void) {
    int n, i;

    for (n = 0; n < 2; n++) {
        for (i = 0; i < 3; i++) {
            if (drawn_by_lot[n][i]) {
                lineups[n].slot[i] = -1;
                drawn_by_lot[n][i] = 0;
            }
        }
    }
}

/* ---- The page ---------------------------------------------------------------------------------------------------- */

static void take_buttons(int buttons) {
    PAD(0).pressed &= ~buttons;
    PAD(1).pressed &= ~buttons;
    PAD(0).pressed_repeat &= ~buttons;
    PAD(1).pressed_repeat &= ~buttons;
}

static void move_to_row(int row) {
    play_cursor_sound();
    take_buttons(PAD_BUTTON_UP | PAD_BUTTON_DOWN);
    VS_MENU_SCRATCH->main_row = row;
}

void port_hook_vs_setup_frame(void) {
    VsMenuScratch *sp = VS_MENU_SCRATCH;
    int step;

    fighting = 0;
    setup_vblank = vs_pad_state.vsync_count;
    cpu_team_clear();
    vs_saves_setup_frame();
    vs_mouse_setup_frame(SETUP_ROWS + 1);
    if (sp->mode == MODE_SETS && (PRESSED & PAD_BUTTON_CROSS)) {
        cpu_team_fill(); /* (before the page looks for empty slots) */
        return;
    }
    if (sp->mode != MODE_PAGE) {
        return;
    }
    if (sp->main_row == ROW_OPPONENT) {
        step = PRESSED & (PAD_BUTTON_RIGHT | PAD_BUTTON_CROSS) ? 1 : PRESSED & PAD_BUTTON_LEFT ? PORT_VERSUS_OPPONENTS - 1 : 0;
        if (step != 0) {
            play_confirm_sound();
            port_versus_set_opponent((port_versus_opponent() + step) % PORT_VERSUS_OPPONENTS);
            take_buttons(PAD_BUTTON_RIGHT | PAD_BUTTON_CROSS | PAD_BUTTON_LEFT);
        } else if (REPEAT & PAD_BUTTON_UP) {
            move_to_row(SETUP_ROWS - 1);
        } else if (REPEAT & PAD_BUTTON_DOWN) {
            move_to_row(0);
        }
    } else if ((sp->main_row == 0 && (REPEAT & PAD_BUTTON_UP)) ||
               (sp->main_row == SETUP_ROWS - 1 && (REPEAT & PAD_BUTTON_DOWN))) {
        move_to_row(ROW_OPPONENT);
    }
}

/* text in the 640x240 screens' font (port/platform/names.c has its character order): capitals and spaces. A word at a
 * time: the Japanese disc's font has no blank where the North American one has it */
static void draw_text(const char *text, int x, int y) {
    CVECTOR *style = &VS_MENU_SCRATCH->style[0];
    const int across = (style->cd & 0x7c) >> 2;
    u16 glyphs[32];

    while (*text != 0) {
        int n = 0;

        for (; *text >= 'A' && *text <= 'Z' && n < 31; text++) {
            glyphs[n++] = 23 + (*text - 'A');
        }
        glyphs[n] = 0xffff;
        ui_draw_text(glyphs, x, y, style);
        x += n * across;
        if (*text != 0 && n < 31) { /* a blank */
            text++;
            x += across;
        }
    }
}

/* the opponent's line, as menu_vs_setup_draw_options draws its own seven */
void port_hook_vs_setup_draw(void) {
    static const char *const names[PORT_VERSUS_OPPONENTS] = {
        "VS SECOND PLAYER", "VS EASY COMPUTER", "VS NORMAL COMPUTER", "VS HARD COMPUTER"
    };
    static const int name_x[PORT_VERSUS_OPPONENTS] = { 72, 72, 61, 72 };
    DVECTOR bar[4] = { { 96, 60 }, { 234, 60 }, { 64, 70 }, { 246, 70 } };
    CVECTOR lit[4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 128, 64, 0, 0 }, { 128, 64, 0, 0 } };
    CVECTOR dim[4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 64, 128, 0 }, { 0, 64, 128, 0 } };
    int opponent = port_versus_opponent();
    int i;

    for (i = 0; i < 4; i++) {
        bar[i].vy += SETUP_ROWS * 20;
    }
    draw_text(names[opponent], name_x[opponent], SETUP_ROWS * 20 + 56);
    ui_draw_gouraud_quad(bar, VS_MENU_SCRATCH->main_row == ROW_OPPONENT ? lit : dim, 1);
    ui_add_draw_mode(1, 0, 0);
}

/* ---- The match --------------------------------------------------------------------------------------------------- */

void port_hook_vs_round_start(void) {
    if (port_versus_league()) {
        vs_league_run();
    }
    while (port_versus_instant() && (u32)vs_pad_state.vsync_count - setup_vblank < TEAMS_VBLANKS) {
        KF_BUSY_WAIT(); /* (the PS1's loads took longer) */
    }
    fighting = 1;
    port_versus_menu_done();
    vs_moves_close();
    vs_rules_round_start();
    vs_2d_round_start();
    vs_cpu_round_start();
}
