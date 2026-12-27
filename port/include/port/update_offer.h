/*
 * The update's offer at the title (port/report/update_offer.cpp; docs/LAUNCHER.md, "Updates"), as Holyland's: once a run,
 * when a newer release is known (port/include/port/update_notice.h) as TITLE.EXE shows, a small box asks "Zeptar
 * v0.2.0 is available" with Update, Skip This Version and Later, the game held still behind it. It is asked as a mod's
 * page is (port/include/port/mod_pages.h), so keys, mouse and controller all answer it; Escape is Later.
 *
 * Not asked: for the release the launcher offered before this run (ZEPTAR_UPDATE_OFFERED names its tag), or where no
 * menu can show it (headless). A release found after the title has gone is the notice's line on the screen instead.
 */
#ifndef PORT_UPDATE_OFFER_H
#define PORT_UPDATE_OFFER_H

#ifdef __cplusplus
extern "C" {
#endif

/* the title's picture is up and waits for the player at this vblank (game/st_title.c). The game's thread, any stack */
void port_update_offer_title(void);
/* each vblank, before the notice looks for the quit Update asks for (port/report/report_host.c): the offer made when it
 * is due, its answer done. Main thread, the host's stack */
void port_update_offer_vblank(void);
/* 1 once the offer was made in this run */
int port_update_offer_made(void);

#ifdef __cplusplus
}
#endif

#endif
