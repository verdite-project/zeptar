/*
 * The update notice in the game (port/report/update_notice.cpp; docs/LAUNCHER.md, "Updates"), after Verdite1's: when a
 * newer release of verdite-project/zeptar is known, the F1 menu's General > Updates says so (and the sidebar under
 * the version), with Update and Skip This Version; and once a run the title offers it (port/include/port/update_offer.h),
 * or, when it did not, a line on the screen says so when play starts.
 *
 * The game asks no one itself: what it knows is the launcher's release check (update.json in the data folder, written by the
 * launcher at most once an hour while the game runs), read again every few seconds. So a game started without the
 * launcher still hears of a release the launcher found before, and of nothing else.
 *
 * Update: started by the launcher (ZEPTAR_LAUNCHER=1), the game writes update-request.json ({"tag": "v0.2.0"}) in the
 * data folder and quits as closing the window does; the launcher then updates (or, where this copy cannot update
 * itself, opens the release's page). Without the launcher, Update opens the release's page in the browser, and the
 * section says to start Zeptar from its launcher to update in one step. Skip This Version stops the notice for that
 * release; a later one is announced again.
 *
 * Check for Updates asks the launcher to check now: the game writes update-check.json in the data folder, and the
 * launcher, which runs beside it, asks GitHub and answers in update-checked.json (launcher/update_request.h). Not
 * without the launcher, in a developer's build or with ZEPTAR_UPDATE_CHECK=0; at most once a minute. A release the
 * player skipped shows again after it.
 *
 * A developer's build (no ZEPTAR_VERSION) shows no notice. ZEPTAR_UPDATE_TEST_VERSION=0.1.0 (a test only) has the
 * game take itself for that version. ZEPTAR_REPORT_NO_OPEN=1, or headless: no browser is opened (tests).
 * Host code, main thread.
 */
#ifndef PORT_UPDATE_NOTICE_H
#define PORT_UPDATE_NOTICE_H

#ifdef __cplusplus
extern "C" {
#endif

/* the version this game is ("0.1.0"), "" in a developer's build */
const char *port_update_version(void);
/* the newer release known and not skipped ("v0.2.0"), else "" (update.json read again at most every few seconds) */
const char *port_update_newer(void);
/* the line the menu shows: up to date, a newer release, checking, how the last check failed */
const char *port_update_status(void);
/* Check for Updates: the launcher asked to check now; nothing while port_update_check_blocked says why not */
void port_update_check_start(void);
/* why Check for Updates cannot be used now ("Requires the launcher. ..."), "" when it can */
const char *port_update_check_blocked(void);
/* 1 while the launcher's answer is awaited */
int port_update_checking(void);
/* update.json read now, at the next port_update_newer (tests) */
void port_update_reload(void);
/* 1 when the launcher started the game (Update hands over to it) */
int port_update_by_launcher(void);
/* Update: under the launcher the request written and the game quits at the next vblank; else the release's page */
void port_update_start(void);
/* Skip This Version: the newer release is no longer announced */
void port_update_skip(void);
/* what Update or Skip last did, for the menu ("" before) */
const char *port_update_message(void);
/* 1 once Update asked the game to quit */
int port_update_quit_wanted(void);
/* each vblank (port/platform/platform_sdl.c): the title's offer; the quit Update asked for; the line on the screen once play starts */
void port_update_vblank(void);

#ifdef __cplusplus
}
#endif

#endif
