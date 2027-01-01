/*
 * The words of Zeptar's own screens in the player's language (docs/F1_MENU.md, "Languages"): the F1 menu, the setup, the save
 * screens, the map, the item stats and the messages are written in English, and what draws them asks here for the
 * words to show. port/text/ui_text.h is the same for C++, with how the tables work. Safe to include from game code. Main thread.
 */
#ifndef PORT_UI_TEXT_H
#define PORT_UI_TEXT_H

#include "disc_release.h"

#ifdef __cplusplus
extern "C" {
#endif

/* the settings key `menu_language`: "auto" (the disc's language), "en" or "ja". 0 taken, -1 no such value */
int port_menu_language_set(const char *value);
const char *port_menu_language_setting(void);
/* the setting as the settings file at `path` has it (the launcher asks before a game has read its settings) */
void port_menu_language_read(const char *path);
/* the language the menus are in now */
PortLanguage port_menu_language(void);

/* `english` as it is shown, into `out` (cut at a whole character when it is longer than `size`, at least 1); returns `out`.
 * Words no table has are shown as they are */
const char *port_ui_text(char *out, unsigned int size, const char *english);

/* `tell` is called once for each text shown without a translation (--ui-text-log); NULL: nobody is told */
void port_ui_text_on_missing(void (*tell)(const char *english));

#ifdef __cplusplus
}
#endif

#endif
