/*
 * The save slots' saves and the load and save screens, the host's side (port/include/port/saves.h,
 * docs/SAVE_STATES.md "Save slots"). The game's side is game/st_saves.c, the screens port/ui/save_screen.cpp.
 *
 * Files, in <data>/saves/slotNN/ (port/platform/save_slots.c):
 *   quick/q0..q2.stquick  the quick-save ring (F2, port/platform/quicksave.c), with .ststate, .stamap, .stthumb
 *   saves/sNNNN.stsave    the manual saves (a save point, the save prompt), numbered up from s0001, no limit: the
 *                         quick-save format (save_file.h) marked manual, with the fog (.stamap) and the picture
 *                         (.stthumb) beside it, no exact state (it loads as the card did, in any build)
 *
 * The take-over (port_saves_open) runs only in normal play: not with an input replay, a timing replay or the state
 * output (the comparisons), not with --card or --card2 (the card tests and a developer's cards), and headless only
 * with --saves or --saves-pick (the tests of these screens). Otherwise the game's own card screen runs as before.
 *
 * The title's CONTINUE and NEW GAME open the slot picker in TITLE.EXE (game/st_title.c, port_saves_title_open): back
 * there is the title's menu; CONTINUE's save chosen is kept (pending) and loaded at once by ST.EXE's first take-over;
 * NEW GAME's slot chosen is cleared if asked and made current before the game starts.
 *
 * While a screen is open the game waits in game/st_saves.c's loop, a vblank at each poll; with a window the menu's
 * pause holds it (no time counted). The screen's choice is taken at the next poll: a save is written, an image
 * loaded, or a quick save's exact state handed to the save states (which replace the machine at the vblank's end).
 */
#include "saves.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/areas.h>
#include <port/automap.h>
#include <port/host.h>
#include <port/scripts.h>
#include <port/saves.h>
#include <port/savestate.h>

#include "data_dir.h"
#include "mods_part.h"
#include "quicksave.h"
#include "save_slots.h"
#include "../render/render.h"

uint64_t port_build_id(void); /* port/platform/savestate.c */

#define MAX_PICKS 16
#define RING 3

typedef struct {
    unsigned int vblank;
    char what[32]; /* new, back, quick, qN, sN, newest */
} Pick;

static Pick picks[MAX_PICKS];
static int pick_count, pick_next;
static int saves_option; /* --saves */
static int cards_given;

static int screen;           /* PORT_SAVES_SCREEN_ (0: closed) */
static int choice;           /* PORT_SAVES_ the screen chose (PORT_SAVES_WAIT: none yet) */
static PortSaveEntry chosen; /* the save chosen to load or write over */
static int chosen_new;       /* (a save) save as new */
static int target_slot;      /* (save as new) the slot it goes to: the current one, or one chosen on the screen */
static int state_handed;     /* an exact state was handed to the save states for this screen */
static char message[160];
static PortQuickInfo player; /* port_saves_here */
static int title_screen;           /* the screen is the title's (CONTINUE, NEW GAME): no game waits in card_screen_run */
static int pending;                /* the title's CONTINUE chose pending_entry: ST.EXE's take-over loads it at once */
static PortSaveEntry pending_entry;
static int plus_pending;            /* a New Game+ was chosen: the new game about to start takes plus_image */
static int plus_size;
static uint8_t plus_image[SAVE_FILE_IMAGE_MAX];
static int start_slot, start_clear; /* (NEW GAME) the slot chosen, and whether its saves go first */
static uint8_t image_buf[SAVE_FILE_IMAGE_MAX];

/* Versus mode (game/units/vs/vs_saves.c): the screen is open for a player of VS.EXE (vs_player 0 or 1, -1: not). Its
 * load takes the image alone (no exact state, no slot made current, no fog), and the save each player loaded is
 * remembered, so the match's results are written back to it. */
static int vs_player = -1;
static PortSaveEntry vs_loaded[2];
static int vs_has[2];

int port_saves_active(void) {
    if (port_options.input != NULL || port_options.timing != NULL || port_options.state_out != NULL || cards_given) {
        return 0;
    }
    return !port_options.headless || saves_option || pick_count > 0;
}

void port_saves_cards_given(int given) {
    cards_given = given;
}

int port_saves_screen(void) {
    return screen;
}

int port_saves_waiting(void) {
    return screen != 0 && choice == PORT_SAVES_WAIT;
}

int port_saves_wants_menu(void) {
    return saves_option && port_saves_active();
}

void port_saves_here(const PortQuickInfo *info) {
    player = *info;
}

const PortQuickInfo *port_saves_player(void) {
    return &player;
}

const char *port_saves_message(void) {
    return message;
}

/* ---- The list ------------------------------------------------------------------------------------------------- */
static int entry_read(PortSaveEntry *e, int slot, int kind, int number, const char *path) {
    SaveFileHeader h;
    char thumb[1100];
    FILE *f;

    if (!save_file_read(path, &h, image_buf, sizeof image_buf)) {
        return 0;
    }
    memset(e, 0, sizeof *e);
    e->slot = slot;
    e->kind = kind;
    e->number = number;
    snprintf(e->path, sizeof e->path, "%s", path);
    save_file_sidecar(thumb, sizeof thumb, path, "stthumb");
    if ((f = fopen(thumb, "rb")) != NULL) {
        fclose(f);
        snprintf(e->thumb, sizeof e->thumb, "%s", thumb);
    }
    e->time = h.time;
    save_file_facts(image_buf, h.image_size, &e->facts);
    if (e->facts.area >= PORT_AREAS_FIRST) { /* (its number was given out at the start it was saved in) */
        char *of_mods = mods_part_read(path);

        e->facts.area = port_area_in_text(of_mods, e->facts.area);
        free(of_mods);
    }
    e->max_hp = h.info.max_hp;
    e->max_mp = h.info.max_mp;
    if (kind == SAVE_KIND_QUICK) {
        e->exact = !port_quick_image_only() && port_quick_exact_check(path, NULL, 0);
    }
    return 1;
}

static int newer_first(const void *a, const void *b) {
    const PortSaveEntry *x = a, *y = b;

    if (x->time != y->time) {
        return x->time > y->time ? -1 : 1;
    }
    return x->number > y->number ? -1 : x->number < y->number;
}

/* sNNNN.stsave: N (0: not a manual save's name) */
static int manual_number(const char *name) {
    char *end;
    long n;

    if (name[0] != 's' || name[1] < '0' || name[1] > '9') {
        return 0;
    }
    n = strtol(name + 1, &end, 10);
    return strcmp(end, ".stsave") == 0 && n > 0 && n < 1000000 ? (int)n : 0;
}

int port_saves_list(int slot, int quick, int manual, PortSaveEntry *out, int max) {
    char folder[1000], path[1100];
    int count = 0, first_manual, i;

    if (quick) {
        port_save_slot_folder_of(slot, folder, sizeof folder, "quick", 0);
        for (i = 0; i < RING && count < max; i++) {
            snprintf(path, sizeof path, "%s/q%d.stquick", folder, i);
            count += entry_read(&out[count], slot, SAVE_KIND_QUICK, i, path);
        }
        qsort(out, (size_t)count, sizeof out[0], newer_first);
    }
    first_manual = count;
    if (manual) {
        PortDirList list;

        port_save_slot_folder_of(slot, folder, sizeof folder, "saves", 0);
        if (port_dir_open(&list, folder)) {
            const char *name;

            while ((name = port_dir_next(&list)) != NULL && count < max) {
                int n = manual_number(name);

                if (n > 0) {
                    snprintf(path, sizeof path, "%s/%s", folder, name);
                    count += entry_read(&out[count], slot, SAVE_KIND_MANUAL, n, path);
                }
            }
            port_dir_close(&list);
        }
        qsort(out + first_manual, (size_t)(count - first_manual), sizeof out[0], newer_first);
    }
    return count;
}

/* the next manual save's number in a slot: one past the highest there */
static int next_manual_number(int slot) {
    char folder[1000];
    PortDirList list;
    int top = 0;

    port_save_slot_folder_of(slot, folder, sizeof folder, "saves", 0);
    if (port_dir_open(&list, folder)) {
        const char *name;

        while ((name = port_dir_next(&list)) != NULL) {
            int n = manual_number(name);

            top = n > top ? n : top;
        }
        port_dir_close(&list);
    }
    return top + 1;
}

int port_saves_delete(const PortSaveEntry *e) {
    static const char *const sidecars[] = { "ststate", "stamap", "stthumb" };
    char path[1100];
    size_t i;
    int ok = remove(e->path) == 0;

    for (i = 0; i < sizeof sidecars / sizeof sidecars[0]; i++) {
        save_file_sidecar(path, sizeof path, e->path, sidecars[i]);
        remove(path);
    }
    port_log("[saves] deleted%s: %s\n", ok ? "" : " (it was not there)", e->path);
    return ok ? 0 : -1;
}

int port_saves_any(void) {
    static int slots[PORT_SAVE_SLOT_MAX];
    PortSaveEntry one;
    int n = port_save_slot_list(slots, PORT_SAVE_SLOT_MAX), i;

    for (i = 0; i < n; i++) {
        if (port_saves_list(slots[i], 1, 1, &one, 1) > 0) {
            return 1;
        }
    }
    return 0;
}

int port_saves_from_title(void) {
    return title_screen;
}

/* ---- The screens' choices ----------------------------------------------------------------------------------- */
void port_saves_choose(const PortSaveEntry *entry) {
    if (screen == 0 || screen == PORT_SAVES_SCREEN_NEW_GAME) {
        return;
    }
    message[0] = 0;
    chosen_new = entry == NULL;
    target_slot = port_save_slot();
    if (entry != NULL) {
        chosen = *entry;
    } else {
        memset(&chosen, 0, sizeof chosen);
    }
    choice = screen == PORT_SAVES_SCREEN_SAVE ? PORT_SAVES_SAVE : PORT_SAVES_LOAD;
    if (screen == PORT_SAVES_SCREEN_LOAD && title_screen) {
        /* (the title's CONTINUE: ST.EXE starts, and its card screen's take-over loads this at once) */
        pending = entry != NULL;
        pending_entry = chosen;
        port_log("[saves] load (the title's CONTINUE): %s\n", chosen.path);
    } else if (screen == PORT_SAVES_SCREEN_LOAD) {
        port_log("[saves] load: %s\n", chosen.path);
    } else {
        port_log("[saves] save %s\n", chosen_new ? "as new" : chosen.path);
    }
}

void port_saves_choose_new_in(int slot) {
    port_saves_choose(NULL);
    if (screen == PORT_SAVES_SCREEN_SAVE && slot >= 1 && slot <= PORT_SAVE_SLOT_MAX) {
        target_slot = slot;
        port_log("[saves] (in slot %d)\n", slot);
    }
}

void port_saves_choose_slot(int slot, int clear) {
    if (screen != PORT_SAVES_SCREEN_NEW_GAME) {
        return;
    }
    start_slot = slot;
    start_clear = clear;
    choice = PORT_SAVES_GO;
    port_log("[saves] new game: slot %d%s\n", slot, clear ? " (its saves deleted first)" : "");
}

int port_saves_choose_new_game_plus(const PortSaveEntry *entry) {
    SaveFileHeader h;

    if (screen != PORT_SAVES_SCREEN_LOAD || !title_screen || !entry->facts.cleared) {
        return 0;
    }
    if (!save_file_read(entry->path, &h, plus_image, sizeof plus_image)) {
        snprintf(message, sizeof message, "That save cannot be read");
        return 0;
    }
    message[0] = 0;
    plus_size = (int)h.image_size;
    plus_pending = 1;
    start_slot = port_save_slot_first_empty();
    choice = PORT_SAVES_GO;
    port_log("[saves] New Game+ in slot %d from %s\n", start_slot, entry->path);
    return 1;
}

void port_saves_back(void) {
    if (screen != 0) {
        choice = PORT_SAVES_BACK;
        port_log("[saves] back\n");
    }
}

/* --saves-pick's due now, as a choice on the open screen */
static void take_pick(void) {
    PortSaveEntry list[64];
    const char *what;
    int n, i;

    if (pick_next >= pick_count || picks[pick_next].vblank > port_vblank_count || choice != PORT_SAVES_WAIT) {
        return;
    }
    what = picks[pick_next++].what;
    port_log("[saves] --saves-pick %s at vblank %u\n", what, port_vblank_count);
    if (strcmp(what, "back") == 0) {
        port_saves_back();
        return;
    }
    if (strcmp(what, "new") == 0) {
        port_saves_choose(NULL);
        return;
    }
    n = port_saves_list(port_save_slot(), 1, 1, list, 64);
    for (i = 0; i < n; i++) {
        char name[16];

        snprintf(name, sizeof name, list[i].kind == SAVE_KIND_QUICK ? "q%d" : "s%d", list[i].number);
        if (strcmp(what, name) == 0 || (strcmp(what, "quick") == 0 && list[i].kind == SAVE_KIND_QUICK) ||
            (strcmp(what, "newest") == 0 && list[i].kind == SAVE_KIND_MANUAL)) {
            port_saves_choose(&list[i]);
            return;
        }
    }
    port_log("[saves] --saves-pick %s: no such save in slot %d\n", what, port_save_slot());
}

/* ---- The game's calls (game/st_saves.c), on the host's stack -------------------------------------------------- */
static int open_now(int save) {
    if (!port_saves_active()) {
        port_log("[saves] the game's card screen (%s)\n", save ? "save" : "load");
        return 0;
    }
    if (pending && !save) {
        /* the title's CONTINUE chose this save in its picker: loaded at once, no screen */
        screen = PORT_SAVES_SCREEN_LOAD;
        choice = PORT_SAVES_LOAD;
        chosen = pending_entry;
        chosen_new = 0;
        state_handed = 0;
        message[0] = 0;
        pending = 0;
        port_log("[saves] the title's choice is loaded (vblank %u): %s\n", port_vblank_count, chosen.path);
        return 1;
    }
    pending = 0;
    screen = save ? PORT_SAVES_SCREEN_SAVE : PORT_SAVES_SCREEN_LOAD;
    choice = PORT_SAVES_WAIT;
    chosen_new = 0;
    state_handed = 0;
    message[0] = 0;
    if (save) {
        save_thumb_capture(); /* (the last picture presented: the play frame the save point was examined in) */
    }
    if (!menu_saves_open(screen) && pick_count == 0) {
        port_log("[saves] the screen cannot show: the game's card screen\n");
        screen = 0;
        return 0;
    }
    port_log("[saves] the %s screen opens (vblank %u, slot %d)\n", save ? "Save" : "Load", port_vblank_count,
        port_save_slot());
    return 1;
}

static int poll_now(void) {
    take_pick();
    if (choice == PORT_SAVES_LOAD && vs_player < 0 && chosen.kind == SAVE_KIND_QUICK && !state_handed && chosen.exact &&
        port_quick_exact_check(chosen.path, NULL, 0)) {
        char exact[1100];

        /* this build's exact state of that quick save: the save states load it (F4's rule) */
        menu_saves_close();
        port_save_slot_make_current(chosen.slot);
        save_file_sidecar(exact, sizeof exact, chosen.path, "ststate");
        port_scripts_game_loaded(chosen.path);
        port_automap_quick_loaded(chosen.path); /* (the state's own fog, if it has one, comes after it) */
        port_state_request_quick_load(exact, "");
        state_handed = 1;
        port_log("[saves] loading the exact state %s\n", exact);
        return PORT_SAVES_LOAD_STATE;
    }
    if (state_handed && choice == PORT_SAVES_LOAD) {
        return port_state_pending() ? PORT_SAVES_LOAD_STATE : PORT_SAVES_LOAD; /* (not taken: the image) */
    }
    if (choice != PORT_SAVES_WAIT) {
        menu_saves_close();
    }
    return choice;
}

static int write_now(const void *image, int size, const PortQuickInfo *info) {
    char folder[1000], path[1100], side[1100];
    SaveFileHeader h;
    char *mods;
    int ok;

    int slot = chosen_new ? target_slot : chosen.slot;

    if (chosen_new) {
        port_save_slot_folder_of(slot, folder, sizeof folder, "saves", 1);
        snprintf(path, sizeof path, "%s/s%04d.stsave", folder, next_manual_number(slot));
    } else {
        snprintf(path, sizeof path, "%s", chosen.path);
    }
    save_file_header(&h, SAVE_KIND_MANUAL, size, info, port_build_id());
    mods = port_scripts_save();
    ok = save_file_write(path, &h, image, mods);
    free(mods);
    if (!ok) {
        snprintf(message, sizeof message, "Cannot write %s", path);
        port_state_notify("Save: cannot write %s", path);
        choice = PORT_SAVES_WAIT;
        menu_saves_open(screen); /* (the screen again, with the message) */
        return 0;
    }
    port_automap_quick_saved(path); /* the fog beside it: sNNNN.stamap (port/automap/automap.c) */
    save_file_sidecar(side, sizeof side, path, "stthumb");
    save_thumb_write(side);
    save_thumb_forget();
    port_save_slot_make_current(slot);      /* (a save in another slot: that playthrough is the one played now) */
    port_save_slot_played(); /* (slot.ini: last_played) */
    port_log("[saves] saved: %s (area %d)\n", path, info->area);
    port_state_notify("Saved");
    return 1;
}

static const void *read_now(int size, PortQuickInfo *info) {
    SaveFileHeader h;

    if (!save_file_read(chosen.path, &h, image_buf, sizeof image_buf) || (int)h.image_size != size) {
        snprintf(message, sizeof message, "That save cannot be read");
        port_state_notify("Load: %s cannot be read", chosen.path);
        choice = PORT_SAVES_WAIT;
        state_handed = 0;
        menu_saves_open(screen);
        return NULL;
    }
    port_save_slot_make_current(chosen.slot);
    *info = h.info;
    port_scripts_game_loaded(chosen.path);
    port_automap_quick_loaded(chosen.path); /* the fog beside it, if there is one */
    port_save_slot_played();
    port_log("[saves] loaded: %s (area %d, written by build %016llx)\n", chosen.path, h.info.area,
        (unsigned long long)h.build_id);
    port_state_notify("Loaded");
    return image_buf;
}

static void close_now(int result) {
    port_log("[saves] the screen is done: %d (vblank %u)\n", result, port_vblank_count);
    vs_player = -1;
    menu_saves_close();
    save_thumb_forget();
    screen = 0;
    choice = PORT_SAVES_WAIT;
    state_handed = 0;
}

void port_saves_exact_failed(const char *why) {
    if (state_handed) {
        port_log("[saves] the exact state was not loaded (%s): the quick save's image\n", why);
    }
}

void port_saves_state_loaded(void) {
    if (screen != 0) {
        port_log("[saves] a save state was loaded: the screen is done\n");
        if (state_handed) {
            port_save_slot_played();
        }
        menu_saves_close();
        save_thumb_forget();
        screen = 0;
        choice = PORT_SAVES_WAIT;
        state_handed = 0;
    }
}

/* ---- The title's NEW GAME and CONTINUE (game/st_title.c) ------------------------------------------------------ */
static int title_open_now(int which) {
    if (!port_saves_active()) {
        return 0;
    }
    pending = 0;
    plus_pending = 0;
    if (which == PORT_TITLE_NEW_GAME && !port_saves_any()) {
        port_save_slot_make_current(PORT_SAVE_SLOT_DEFAULT); /* (a new player: slot 1, no question) */
        port_log("[saves] new game: slot %d (nothing is saved yet)\n", port_save_slot());
        return 0;
    }
    screen = which == PORT_TITLE_NEW_GAME ? PORT_SAVES_SCREEN_NEW_GAME : PORT_SAVES_SCREEN_LOAD;
    title_screen = 1;
    choice = PORT_SAVES_WAIT;
    chosen_new = 0;
    state_handed = 0;
    message[0] = 0;
    if (!menu_saves_open(screen)) {
        screen = 0;
        title_screen = 0;
        if (which == PORT_TITLE_NEW_GAME) {
            port_save_slot_make_current(port_save_slot_first_empty()); /* (no picker can show: a slot of its own, nothing lost) */
            port_log("[saves] new game: slot %d (the picker cannot show)\n", port_save_slot());
        }
        return 0;
    }
    port_log("[saves] the title's %s: the slot picker opens (vblank %u)\n",
        which == PORT_TITLE_NEW_GAME ? "NEW GAME" : "CONTINUE", port_vblank_count);
    return 1;
}

static int title_poll_now(void) {
    int was = choice;

    if (screen == 0 || !title_screen) {
        return PORT_SAVES_BACK;
    }
    if (was == PORT_SAVES_WAIT) {
        return PORT_SAVES_WAIT;
    }
    menu_saves_close();
    if (screen == PORT_SAVES_SCREEN_NEW_GAME && was == PORT_SAVES_GO) {
        if (start_clear) {
            int r = port_save_slot_delete(start_slot);

            port_log("[saves] slot %d cleared for the new game%s\n", start_slot, r == 0 ? "" : " (not all of it went)");
        }
        port_save_slot_make_current(start_slot);
        port_log("[saves] new game: slot %d is the current slot\n", port_save_slot());
    }
    if (plus_pending) {
        port_save_slot_make_current(start_slot);
    }
    port_log("[saves] the title's picker is done: %s (vblank %u)\n", was == PORT_SAVES_BACK ? "back" : "go",
        port_vblank_count);
    screen = 0;
    title_screen = 0;
    choice = PORT_SAVES_WAIT;
    return was == PORT_SAVES_BACK ? PORT_SAVES_BACK : PORT_SAVES_GO;
}

/* ---- Versus mode (game/units/vs/vs_saves.c) ------------------------------------------------------------------- */
static int vs_open_now(int player) {
    if (!port_saves_active()) {
        return 0;
    }
    pending = 0;
    screen = PORT_SAVES_SCREEN_LOAD;
    choice = PORT_SAVES_WAIT;
    chosen_new = 0;
    state_handed = 0;
    message[0] = 0;
    vs_player = player;
    if (!menu_saves_open(screen) && pick_count == 0) {
        screen = 0;
        vs_player = -1;
        return 0;
    }
    port_state_notify("Player %d: choose a save", player + 1);
    port_log("[saves] versus: player %d's Load screen opens (vblank %u, slot %d)\n", player + 1, port_vblank_count,
        port_save_slot());
    return 1;
}

static const void *vs_read_now(int player, int size) {
    SaveFileHeader h;

    if (player < 0 || player > 1 || !save_file_read(chosen.path, &h, image_buf, sizeof image_buf) ||
        (int)h.image_size != size) {
        snprintf(message, sizeof message, "That save cannot be read");
        choice = PORT_SAVES_WAIT;
        menu_saves_open(screen);
        return NULL;
    }
    vs_loaded[player] = chosen;
    vs_has[player] = 1;
    port_log("[saves] versus: player %d loaded %s\n", player + 1, chosen.path);
    return image_buf;
}

static int vs_ready_now(int player) {
    SaveFileHeader h;

    return player >= 0 && player <= 1 && vs_has[player] &&
           save_file_read(vs_loaded[player].path, &h, NULL, SAVE_FILE_IMAGE_MAX);
}

/* a save's sidecar file (its fog, its picture) copied beside another save, when it has one */
static void copy_sidecar(const char *from, const char *to, const char *ext) {
    char a[1100], b[1100], buf[4096];
    FILE *in, *out;
    size_t n;

    save_file_sidecar(a, sizeof a, from, ext);
    save_file_sidecar(b, sizeof b, to, ext);
    in = fopen(a, "rb");
    if (in == NULL) {
        return;
    }
    out = fopen(b, "wb");
    if (out != NULL) {
        while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
            fwrite(buf, 1, n, out);
        }
        fclose(out);
    }
    fclose(in);
}

static int vs_write_now(int player, const void *image, int size) {
    char folder[1000], path[1100];
    SaveFileHeader was, h;
    PortSaveEntry *e;
    char *mods;
    int number, ok;

    if (!vs_ready_now(player)) {
        port_state_notify("Save: player %d's save is not there any more", player + 1);
        return 0;
    }
    e = &vs_loaded[player];
    number = e->number;
    save_file_read(e->path, &was, NULL, SAVE_FILE_IMAGE_MAX);
    if (e->kind == SAVE_KIND_QUICK) {
        /* a quick save keeps its exact state beside it, which would not have what changed here: it goes to a new
         * manual save in its slot instead, which this player then goes on with */
        port_save_slot_folder_of(e->slot, folder, sizeof folder, "saves", 1);
        number = next_manual_number(e->slot);
        snprintf(path, sizeof path, "%s/s%04d.stsave", folder, number);
    } else {
        snprintf(path, sizeof path, "%s", e->path);
    }
    save_file_header(&h, SAVE_KIND_MANUAL, size, &was.info, port_build_id());
    mods = mods_part_read(e->path); /* (what the mods keep in the save stays as it was) */
    ok = save_file_write(path, &h, image, mods);
    free(mods);
    if (!ok) {
        port_state_notify("Save: cannot write %s", path);
        return 0;
    }
    if (e->kind == SAVE_KIND_QUICK) {
        copy_sidecar(e->path, path, "stamap");
        copy_sidecar(e->path, path, "stthumb");
        e->kind = SAVE_KIND_MANUAL;
        e->number = number;
        e->exact = 0;
        snprintf(e->path, sizeof e->path, "%s", path);
    }
    port_log("[saves] versus: player %d's save written: %s\n", player + 1, path);
    port_state_notify("Player %d's save written", player + 1);
    return 1;
}

int port_saves_vs_loaded(int player) {
    return player >= 0 && player <= 1 && vs_has[player];
}

typedef struct {
    int kind;
    int save;
    const void *image;
    int size;
    const PortQuickInfo *info;
    PortQuickInfo *out;
    const void *pointer;
    int result;
} HostCall;

enum { CALL_OPEN, CALL_POLL, CALL_WRITE, CALL_READ, CALL_CLOSE, CALL_TITLE_OPEN, CALL_TITLE_POLL, CALL_VS_OPEN, CALL_VS_READ,
    CALL_VS_READY, CALL_VS_WRITE };

static void host_call(void *arg) {
    HostCall *c = arg;

    switch (c->kind) {
    case CALL_OPEN:
        c->result = open_now(c->save);
        break;
    case CALL_POLL:
        c->result = poll_now();
        break;
    case CALL_WRITE:
        c->result = write_now(c->image, c->size, c->info);
        break;
    case CALL_READ:
        c->pointer = read_now(c->size, c->out);
        break;
    case CALL_CLOSE:
        close_now(c->save);
        break;
    case CALL_TITLE_OPEN:
        c->result = title_open_now(c->save);
        break;
    case CALL_TITLE_POLL:
        c->result = title_poll_now();
        break;
    case CALL_VS_OPEN:
        c->result = vs_open_now(c->save);
        break;
    case CALL_VS_READ:
        c->pointer = vs_read_now(c->save, c->size);
        break;
    case CALL_VS_READY:
        c->result = vs_ready_now(c->save);
        break;
    case CALL_VS_WRITE:
        c->result = vs_write_now(c->save, c->image, c->size);
        break;
    }
}

static HostCall *call(HostCall *c) {
    port_fiber_call_host(host_call, c);
    return c;
}

int port_saves_open(int save) {
    HostCall c = { CALL_OPEN, save, NULL, 0, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

int port_saves_poll(void) {
    HostCall c = { CALL_POLL, 0, NULL, 0, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

int port_saves_write(const void *image, int size, const PortQuickInfo *info) {
    HostCall c = { CALL_WRITE, 0, image, size, info, NULL, NULL, 0 };

    return call(&c)->result;
}

const void *port_saves_read(int size, PortQuickInfo *info) {
    HostCall c = { CALL_READ, 0, NULL, size, NULL, info, NULL, 0 };

    return call(&c)->pointer;
}

void port_saves_close(int result) {
    HostCall c = { CALL_CLOSE, result, NULL, 0, NULL, NULL, NULL, 0 };

    call(&c);
}

int port_saves_vs_open(int player) {
    HostCall c = { CALL_VS_OPEN, player, NULL, 0, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

const void *port_saves_vs_read(int player, int size) {
    HostCall c = { CALL_VS_READ, player, NULL, size, NULL, NULL, NULL, 0 };

    return call(&c)->pointer;
}

int port_saves_vs_ready(int player) {
    HostCall c = { CALL_VS_READY, player, NULL, 0, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

int port_saves_vs_write(int player, const void *image, int size) {
    HostCall c = { CALL_VS_WRITE, player, image, size, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

int port_saves_title_open(int which) {
    HostCall c = { CALL_TITLE_OPEN, which, NULL, 0, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

int port_saves_title_poll(void) {
    HostCall c = { CALL_TITLE_POLL, 0, NULL, 0, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

int port_saves_title_is_new_game(void) {
    return plus_pending;
}

const void *port_saves_new_game_plus(int size) {
    if (!plus_pending) {
        return NULL;
    }
    plus_pending = 0;
    return plus_size == size ? plus_image : NULL;
}

/* ---- The command line ------------------------------------------------------------------------------------------ */
int port_saves_parse_option(int argc, char **argv, int *i) {
    char text[1024], *item;

    if (strcmp(argv[*i], "--saves") == 0) {
        saves_option = 1;
        return 1;
    }
    if (strcmp(argv[*i], "--saves-pick") != 0 || *i + 1 >= argc) {
        return 0;
    }
    snprintf(text, sizeof text, "%s", argv[++*i]);
    for (item = strtok(text, ","); item != NULL; item = strtok(NULL, ",")) {
        char *end;
        unsigned long vblank = strtoul(item, &end, 10);

        if (end == item || *end != ':' || pick_count == MAX_PICKS || strlen(end + 1) >= sizeof picks[0].what) {
            fprintf(stderr, "--saves-pick wants VBLANK:WHAT[,...] (at most %d), not %s\n", MAX_PICKS, item);
            exit(1);
        }
        picks[pick_count].vblank = (unsigned int)vblank;
        snprintf(picks[pick_count].what, sizeof picks[0].what, "%s", end + 1);
        pick_count++;
    }
    return 1;
}

const char *port_saves_usage(void) {
    return "the load and save screens (docs/SAVE_STATES.md, \"Save slots\"; with a window always, unless --card):\n"
           "  --saves           headless too (the screens drawn: --ui-shot saves@VBLANK, --kbm-events)\n"
           "  --saves-pick VBLANK:WHAT[,...]  (implies --saves, without drawing) the choice on the screen open at or\n"
           "                    after that vblank, in turn: new (save as new), back, quick (the slot's newest quick\n"
           "                    save), newest (its newest manual save), qN (ring member N), sN (manual save N)\n";
}
