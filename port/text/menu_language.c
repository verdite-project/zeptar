/* The setting menu_language (port/include/port/ui_text.h) */
#include <port/ui_text.h>

#include <stdio.h>
#include <string.h>

typedef enum { FOLLOWS_DISC, ALWAYS_ENGLISH, ALWAYS_JAPANESE, SETTINGS } Setting;

static const char *const names[SETTINGS] = { "auto", "en", "ja" };
static Setting setting = FOLLOWS_DISC;

int port_menu_language_set(const char *value) {
    int i;

    for (i = 0; i < SETTINGS; i++) {
        if (strcmp(value, names[i]) == 0) {
            setting = (Setting)i;
            return 0;
        }
    }
    return -1;
}

const char *port_menu_language_setting(void) {
    return names[setting];
}

void port_menu_language_read(const char *path) {
    char line[512], value[16];
    FILE *f = fopen(path, "rb");

    if (f == NULL) {
        return; /* (none written yet) */
    }
    while (fgets(line, sizeof line, f) != NULL) {
        if (sscanf(line, " menu_language = %15[a-z]", value) == 1) {
            (void)port_menu_language_set(value); /* (an unknown value: as the game takes it, the default) */
        }
    }
    fclose(f);
}

PortLanguage port_menu_language(void) {
    if (setting == FOLLOWS_DISC) {
        return port_disc_release()->language;
    }
    return setting == ALWAYS_JAPANESE ? PORT_LANGUAGE_JAPANESE : PORT_LANGUAGE_ENGLISH;
}
