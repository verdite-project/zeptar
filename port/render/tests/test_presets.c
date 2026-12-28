/* The presets' table (port/render/presets.c, docs/PRESETS.md): what changes how the game plays, or tells more than it
 * did, is off in every preset, but Modern's Seamless Doors; the names of before are known, and are no preset. */
#include <stdio.h>
#include <string.h>

#include <port/presets.h>

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAILED: %s\n", what);
        failures++;
    }
}

/* the setting now: none here (port_preset_matches is not tested) */
int render_get_option(const char *key, char *out, int size) {
    (void)key;
    (void)out;
    (void)size;
    return -1;
}

static const char *value_of(int preset, const char *key) {
    int i;

    for (i = 0; i < port_preset_key_count(); i++) {
        if (strcmp(port_preset_key(i), key) == 0) {
            return port_preset_value(preset, i);
        }
    }
    return "(not set)";
}

int main(void) {
    static const char *const opt_in[] = { "automap",            "stats_overlay", "run_button",    "fix_weapon_element",
                                          "fix_focus_speed",    "versus_2d",     "versus_balance", "shot_leading" };
    static const char *const retired[] = { "classic", "visuals", "remake" };
    int p;
    size_t i;

    for (p = 0; p < PORT_PRESET_COUNT; p++) {
        for (i = 0; i < sizeof opt_in / sizeof opt_in[0]; i++) {
            check(strcmp(value_of(p, opt_in[i]), "0") == 0, opt_in[i]);
        }
        check(port_preset_of(port_preset_id(p)) == p, "a preset's id names it");
        check(!port_preset_retired(port_preset_id(p)), "a preset is not retired");
    }
    for (i = 0; i < sizeof retired / sizeof retired[0]; i++) {
        check(port_preset_retired(retired[i]) && port_preset_of(retired[i]) == -1, retired[i]);
    }
    check(strcmp(value_of(PORT_PRESET_BALANCED, "aspect"), "4:3") == 0, "Balanced is 4:3");
    check(strcmp(value_of(PORT_PRESET_MODERN, "aspect"), "auto") == 0, "Modern is wide");
    check(strcmp(value_of(PORT_PRESET_BALANCED, "seamless_doors"), "0") == 0, "Balanced has the game's doors");
    check(strcmp(value_of(PORT_PRESET_MODERN, "seamless_doors"), "1") == 0, "Modern has Seamless Doors");
    check(strcmp(value_of(PORT_PRESET_BALANCED, "enemy_tracking"), "off") == 0, "Balanced has the game's enemies");
    check(strcmp(value_of(PORT_PRESET_MODERN, "enemy_tracking"), "auto") == 0, "Modern has Enemy Tracking");
    printf("test_presets: %d failures\n", failures);
    return failures != 0;
}
