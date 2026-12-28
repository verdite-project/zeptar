/*
 * What has happened in the story of the game being played (port/include/port/story.h), read only.
 *
 * Rurufon: story flag 14. Area 27's coffin scene sets it as she leaves (decomp
 * src/maps/272_poisonous_cavern/map.c, map_step_creature: kind 4, entry 48), and only with it does she stand in the
 * Screeching Area and the Undead Layer (172 and 262 map.c, map_restore_progress). It is in the save, and stays set
 * when she dies later (flag 29).
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/menu/menu.h>
#include <port/story.h>

extern int port_program_current; /* game/st_overlay.c: 3 is ST.EXE (game/st_programs.c) */

int st_story_rurufon_freed(void) {
    return port_program_current == 3 && game_progress.event_flags.bit.f14;
}
