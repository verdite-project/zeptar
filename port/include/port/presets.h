/* The first-start setup's presets (docs/PRESETS.md): Original, Balanced, Modern. A preset is a list of
 * settings-file keys and the value each preset gives it, applied once (by the setup's cards, or --preset NAME); the
 * player can change any of them afterwards. Keys not in the list (the window, the volumes, the bindings, ...) are
 * never touched by a preset. port/render/presets.c. */
#ifndef PORT_PRESETS_H
#define PORT_PRESETS_H

#ifdef __cplusplus
extern "C" {
#endif

/* the setup's version: a settings file whose setup_version is below it shows the setup at the next start. Raise it
 * to show the setup to everyone again */
#define PORT_SETUP_VERSION 1

enum { PORT_PRESET_ORIGINAL, PORT_PRESET_BALANCED, PORT_PRESET_MODERN, PORT_PRESET_COUNT };

/* "original", "balanced", "modern" (the settings file's preset key, --preset); -1 for another name */
int port_preset_of(const char *id);
/* a preset of before Original, Balanced and Modern, which a settings file may still name (classic, visuals, remake):
 * its values were others, so it reads as none */
int port_preset_retired(const char *id);
const char *port_preset_id(int preset);
/* "Original", "Balanced", "Modern" */
const char *port_preset_title(int preset);

/* the keys a preset sets, and the value preset p gives key i */
int port_preset_key_count(void);
const char *port_preset_key(int i);
const char *port_preset_value(int preset, int i);

/* every key the preset sets holds the preset's value now (render_get_option) */
int port_preset_matches(int preset);

#ifdef __cplusplus
}
#endif

#endif
