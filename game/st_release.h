/*
 * What ST.EXE and the front-end programs do otherwise with a disc of another release than North America's
 * (docs/DISCS.md); with that one, nothing. The menus' letters are game/release_text.h's. Main thread.
 */
#ifndef ST_RELEASE_H
#define ST_RELEASE_H

/* ST.EXE's data has just started over (game/st_programs.c): the lengths of the release's own voices */
void st_release_start(void);
/* A front-end program's data has, and it is about to run: STR.EXE plays no demo and END.EXE's staff roll has no pages
 * where the release lacks them */
void st_release_boot_movies(void);
void st_release_ending(void);

#endif
