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

/* Pages the Japanese program lays out in its own way (game/st_release_pages.c): 1 where the page is drawn, 0: the
 * disc is another, the program's own page is to be drawn. The equip info has its figures and its attributes beside one
 * another; the area list (menu_area_info_draw) and a creature's page (menu_creature_book_draw) are one page of two */
int st_release_draw_equip_info(void);
/* whether those pages are one, with nothing to turn */
int st_release_has_single_pages(void);

/* What of a page is being drawn, for what the program draws at the same place on two (game/st_release.c, moves):
 * numbers clear of PORT_MENU_* */
enum { ST_RELEASE_WHOLE = 0, ST_RELEASE_FIGURES = 1000, ST_RELEASE_ATTRIBUTES };
void st_release_draw_part(int which);

#endif
