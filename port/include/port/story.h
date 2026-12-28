/*
 * What has happened in the story of the game being played, for the port's own menus (game/st_story.c). Read only.
 * Main thread. Safe to include from game code.
 */
#ifndef PORT_STORY_H
#define PORT_STORY_H

#ifdef __cplusplus
extern "C" {
#endif

/* Rurufon (the creature book's Auriel) has been let out of the crystal coffin in the Poisonous Cavern: 1. 0 before,
 * and while no game is played (the title screen) */
int st_story_rurufon_freed(void);

#ifdef __cplusplus
}
#endif

#endif
