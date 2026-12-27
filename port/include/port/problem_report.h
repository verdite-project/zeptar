/*
 * The problem report (port/report/problem_report.cpp; docs/PROBLEM_REPORTS.md), as Holyland's: the F1 menu's Report a
 * Problem > Create Report saves <data folder>/reports/zeptar-report-<time>.zip and opens the repository's issue form
 * (verdite-project/zeptar, .github/ISSUE_TEMPLATE/report.yml) in the browser, filled in, with the folder that holds the
 * zip. GitHub cannot attach a file from a link, so the player drags the zip into the form. The game sends nothing. When
 * the game crashes, the launcher makes one (launcher/crash_report.h).
 *
 * The zip:
 *   README.txt        what is in it
 *   system.txt        the build, the system, the CPU, memory, the GPU, SDL, the displays, the window, free disk
 *   game.txt          where in the game, the run (vblanks, disc file's name, save slot, launcher), what was left out
 *   settings.ini      the settings file as it is (keys, mouse, picture, sound)
 *   environment.txt   the command line and the variables that change the game, SDL or the GPU's driver
 *   logs/game.log     this run's log: its first lines (the build, the GPU) and its last
 *   logs/previous.log the run before's, under the launcher (its zeptar.prev.log)
 *   screenshot.png    the game's last picture, without the menu
 *   saves/quick-now.stquick  a quick save where the player stood, taken for the report, and its map
 *   saves/quick/, saves/manual/  the current slot's quick saves and manual saves
 * Texts are redacted: the home folder, the user's and the computer's names and e-mail addresses are taken out.
 *
 * The log: the file the game's output goes to when it is a file (a shell's or a .bat's redirect, found from the output
 * itself); else the launcher's zeptar.log; else the port's own lines kept in memory (port_vlog: the run's first and
 * last).
 *
 * ZEPTAR_REPORT_NO_OPEN=1 or headless: no browser or folder opened, the link goes to <zip>.url.txt (tests).
 * --report-at VBLANK makes one at that vblank. Main thread; the zip is made there too (a few MB, seldom more).
 */
#ifndef PORT_PROBLEM_REPORT_H
#define PORT_PROBLEM_REPORT_H

#ifdef __cplusplus
extern "C" {
#endif

/* Begins a report: takes the picture and the place and asks for the quick save, which the game takes in play, so the
 * menu must close. port_report_vblank then makes the zip and opens the form and its folder. */
void port_report_start(void);
/* What the last report did, for the menu: "" before the first */
const char *port_report_message(void);

/* each vblank: a --report-at due; a report begun made once the game has taken its quick save, or cannot */
void port_report_vblank(void);
/* --report-at VBLANK: 1 when taken */
int port_report_parse_option(int argc, char **argv, int *i);
const char *port_report_usage(void);

/* ---- port/report/report_host.c: what the report reads of the port's C side ---- */
/* 1: open no browser or folder (headless, or ZEPTAR_REPORT_NO_OPEN=1) */
int port_report_no_open(void);
/* the settings file read and written (settings.ini), or NULL (a headless run without --render-settings) */
const char *port_report_settings_file(void);
/* "OpenGL 4.6 (NVIDIA GeForce ...)" / "Vulkan: <device> (Vulkan 1.3.x, driver ...)": the GPU drawing, into out */
void port_report_gpu(char *out, int size);
/* the game's last picture, without the menu, into the PNG file `path` (at most 960 x 540); 0 written, -1 there is none */
int port_report_picture(const char *path);
/* the disc image's path as given ("" none), the vblanks so far, headless */
const char *port_report_disc(void);
unsigned int port_report_vblanks(void);
int port_report_headless(void);

/* ---- The port's own lines kept in memory (port/platform/host.c, port_vlog) ---- */
/* the first lines of the run (up to 64) and the last (up to 1024), one text; how many lines were left out between */
int port_log_kept(char *out, int size);

#ifdef __cplusplus
}
#endif

#endif
