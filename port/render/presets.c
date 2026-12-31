/* The presets (port/include/port/presets.h, docs/PRESETS.md). One line per key: its value in Original,
 * Balanced and Modern. docs/PRESETS.md has the reasons, and the keys no preset touches. */
#include <string.h>

#include <port/presets.h>

int render_get_option(const char *key, char *out, int size);

static const struct {
    const char *key;
    const char *value[PORT_PRESET_COUNT]; /* original, balanced, modern */
} values[] = {
    /* the picture: every upgrade in Balanced and Modern, widescreen in Modern alone; Original is the PS1's (the PS1 look, and the rows
     * under it at the PS1's values, so turning the PS1 look off later changes little) */
    { "renderer", { "native", "native", "native" } },
    { "ps1_look", { "1", "0", "0" } },
    { "aspect", { "4:3", "4:3", "auto" } },
    { "scale", { "1", "0", "0" } },
    { "msaa", { "0", "4", "4" } },
    { "filter", { "nearest", "sharp", "sharp" } },
    { "texture_aa", { "1", "4", "4" } },
    { "smooth_shading", { "0", "1", "1" } },
    { "texture_deband", { "0", "1", "1" } },
    { "interpolate", { "0", "1", "1" } },
    /* kept at the PS1's in every preset (docs/PRESETS.md, "Borderline"): the retail fog and range, the PS1's field
     * of view, the stylistic effects, the shield */
    { "draw_distance", { "1", "1", "1" } },
    { "fov", { "56", "56", "56" } },
    { "ssao", { "0", "0", "0" } },
    { "darkness", { "0", "0", "0" } },
    { "fog_shape", { "planar", "planar", "planar" } },
    { "vignette", { "0", "0", "0" } },
    { "film_grain", { "0", "0", "0" } },
    { "crt", { "off", "off", "off" } }, /* (the CRT filter: a style; its custom values are the player's) */
    { "shield_size", { "100", "100", "100" } },
    { "shield_ghost", { "0", "0", "0" } },
    /* a controller: the PS1's buttons and sticks (analog), Balanced keeps the buttons with twin sticks, Modern has its own */
    { "controller_layout", { "classic", "classic", "souls" } },
    { "stick_controls", { "tank", "twin", "twin" } },
    /* loading screens, black and long transitions gone, play the same: Balanced and Modern */
    { "skip_area_blackout", { "0", "1", "1" } },
    { "fast_menu_loads", { "0", "1", "1" } },
    { "quick_interactions", { "0", "1", "1" } },
    /* conveniences, and the doors without loading screens and Enemy Tracking (the two changes to play a preset makes): Modern only */
    { "seamless_doors", { "0", "0", "1" } },
    { "enemy_tracking", { "off", "off", "auto" } }, /* (against Modern's own fast turning) */
    { "status_display", { "0", "0", "1" } },
    { "geometry_fixes", { "0", "0", "1" } },
    { "auto_key", { "0", "0", "1" } },
    { "potions_first", { "0", "0", "1" } },
    /* what else changes how the game plays, or tells more than it did: off in every preset, the player opts in */
    { "automap", { "0", "0", "0" } },
    { "automap_minimap", { "1", "1", "1" } }, /* (shown once the automap is on) */
    { "item_categories", { "0", "0", "0" } },
    { "merged_equipment", { "0", "0", "0" } },
    { "stats_overlay", { "0", "0", "0" } },
    { "stats_special", { "1", "1", "1" } }, /* (what the pages show once they are on) */
    { "shot_leading", { "0", "0", "0" } },
    { "run_button", { "0", "0", "0" } },
    { "fix_weapon_element", { "0", "0", "0" } },
    { "fix_focus_speed", { "0", "0", "0" } },
    { "hud_fade", { "off", "off", "off" } },
    { "versus_time", { "30", "30", "30" } },
    { "versus_2d", { "0", "0", "0" } },
    { "versus_balance", { "0", "0", "0" } },
};

#define KEY_COUNT ((int)(sizeof values / sizeof values[0]))

static const char *const ids[PORT_PRESET_COUNT] = { "original", "balanced", "modern" };
static const char *const titles[PORT_PRESET_COUNT] = { "Original", "Balanced", "Modern" };

int port_preset_of(const char *id) {
    int p;

    for (p = 0; id != NULL && p < PORT_PRESET_COUNT; p++) {
        if (strcmp(ids[p], id) == 0) {
            return p;
        }
    }
    return -1;
}

int port_preset_retired(const char *id) {
    return strcmp(id, "classic") == 0 || strcmp(id, "visuals") == 0 || strcmp(id, "remake") == 0;
}

const char *port_preset_id(int preset) {
    return preset >= 0 && preset < PORT_PRESET_COUNT ? ids[preset] : "none";
}

const char *port_preset_title(int preset) {
    return preset >= 0 && preset < PORT_PRESET_COUNT ? titles[preset] : "";
}

int port_preset_key_count(void) {
    return KEY_COUNT;
}

const char *port_preset_key(int i) {
    return i >= 0 && i < KEY_COUNT ? values[i].key : NULL;
}

const char *port_preset_value(int preset, int i) {
    return i >= 0 && i < KEY_COUNT && preset >= 0 && preset < PORT_PRESET_COUNT ? values[i].value[preset] : NULL;
}

int port_preset_matches(int preset) {
    char now[64];
    int i;

    if (preset < 0 || preset >= PORT_PRESET_COUNT) {
        return 0;
    }
    for (i = 0; i < KEY_COUNT; i++) {
        if (render_get_option(values[i].key, now, sizeof now) != 0 || strcmp(now, values[i].value[preset]) != 0) {
            return 0;
        }
    }
    return 1;
}
