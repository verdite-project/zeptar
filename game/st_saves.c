/*
 * The port's load and save screens in place of the memory card's, the game's side (port/include/port/saves.h,
 * docs/SAVE_STATES.md "Save slots"). Compiled like the game: it calls ST.EXE's own functions.
 *
 * KF_PORT_TAKE_OVER(card_screen, arg) runs this at the top of card_screen_run. When the host takes over
 * (port_saves_open: normal play, not a replay, a test or a run with a memory card), it does what the card screen does
 * to the game, without the card:
 *
 * - save (MenuScratch.mode's high byte set: the save point, the save prompt): save_pack_data with the caller's
 *   save_fresh, as the card screen does before card_save_game; the host writes the image as a manual save
 *   (sNNNN.stsave in the save slot), then viewer.save_point is set as card_save_game sets it after a write (the place
 *   a death sends the player back to), which is the save's only effect on the game besides the card;
 * - load (the title's CONTINUE, the pause menu's LOAD DATA, the game over's load): the chosen save's image through
 *   save_unpack_data, as the card screen does after card_load_game; a quick save's exact state, when this build took
 *   it, is loaded by the save states instead (it replaces the whole machine, this loop with it);
 * - then viewer.card_screen_done and the input cleared, as the card screen's end, and 1; Back is the card screen's 0.
 *
 * Each caller already does its own work after a 1 or a 0 (the area loaded, the equipment reloaded, a new game on the
 * title's 0). While the screen is open a vblank passes at each poll (KF_BUSY_WAIT, as the card screen's waits for a
 * button); with a window the host holds the game still meanwhile (the F1 menu's pause), so no time is counted.
 */
#include <kf/lib/abi.h>
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/area/area.h>
#include <game/input/pad.h>
#include <game/menu/menu.h>
#include <game/player/player.h>
#include <game/save/save.h>
#include <port/saves.h>

static StSaveData image;

static void info_now(PortQuickInfo *info) {
    info->area = area_state.loaded_area;
    info->position[0] = viewer.position.vx;
    info->position[1] = viewer.position.vy;
    info->position[2] = viewer.position.vz;
    info->rotation[0] = viewer.view_rot.vx;
    info->rotation[1] = viewer.view_rot.vy;
    info->rotation[2] = viewer.view_rot.vz;
    info->hp = viewer.hp;
    info->max_hp = viewer.max_hp;
    info->mp = viewer.mp;
    info->max_mp = viewer.max_mp;
    info->play_seconds = viewer.play_seconds;
}

/* card_save_game's last step after a write: where the game resumes after a death */
static void set_save_point(void) {
    viewer.save_point.area = area_state.loaded_area;
    viewer.save_point.x = viewer.position.vx >> 12;
    viewer.save_point.y = viewer.position.vy >> 12;
    viewer.save_point.z = viewer.position.vz >> 12;
    viewer.save_point.dx = viewer.position.vx - (viewer.save_point.x << 12);
    viewer.save_point.dy = viewer.position.vy - (viewer.save_point.y << 12);
    viewer.save_point.dz = viewer.position.vz - (viewer.save_point.z << 12);
    viewer.save_point.yaw = viewer.view_rot.vy + 2048;
}

static int finish(int *result, int value) {
    if (value == 1) {
        viewer.card_screen_done = 1;
    }
    pad_clear_input();
    port_saves_close(value);
    *result = value;
    return 1;
}

int port_take_over_card_screen(int *result, int arg) {
    MenuScratch *sp = MENU_SCRATCH;
    int save = (sp->mode & 0xff00) != 0;
    PortQuickInfo info;

    (void)arg;
    if (save) {
        info_now(&info);
        port_saves_here(&info);
    }
    if (!port_saves_open(save)) {
        return 0; /* the game's own card screen */
    }
    for (;;) {
        switch (port_saves_poll()) {
        case PORT_SAVES_BACK:
            return finish(result, 0);
        case PORT_SAVES_SAVE:
            memset(&image, 0, sizeof(image));
            save_pack_data(&image, sp->save_fresh);
            info_now(&info);
            if (port_saves_write(&image, (int)sizeof(image), &info)) {
                set_save_point();
                return finish(result, 1);
            }
            break;
        case PORT_SAVES_LOAD: {
            const void *src = port_saves_read((int)sizeof(image), &info);

            if (src != NULL) {
                memcpy(&image, src, sizeof(image));
                save_unpack_data(&image);
                return finish(result, 1);
            }
            break;
        }
        default:
            KF_BUSY_WAIT(); /* (PORT_SAVES_WAIT, PORT_SAVES_LOAD_STATE: a vblank passes) */
            break;
        }
    }
}
