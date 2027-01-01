// The settings rows' gates (port/ui/menu_tables.cpp row_blocked, docs/F1_MENU.md): which rows a setting greys out.
// The PS1 look is the picture only (docs/M2_HIGHFPS.md section 10): with it on, Frame Interpolation and the rows that need
// the high frame rate (Frame Cap) stay usable; the picture features
// (NEEDS_MODERN) are off. Frame Interpolation off still greys the high-rate rows. The settings are a stub here.
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include <port/disc_release.h>
#include <port/host.h>

#include "menu_rows.h"

static std::map<std::string, std::string> settings;

extern "C" int render_get_option(const char *key, char *out, int size) {
    auto it = settings.find(key);
    if (it == settings.end()) {
        return -1;
    }
    std::snprintf(out, size_t(size), "%s", it->second.c_str());
    return 0;
}

static PortDiscRelease disc = {};

extern "C" const PortDiscRelease *port_disc_release(void) {
    return &disc;
}

// the tabs' own drawings (not called here)
namespace menu {
void tools_tab() {}
void controls_tab() {}
} // namespace menu
void stats_guide_tab() {}

static int failures;

static const menu::Row *row_of(const char *key) {
    int tabs = 0;
    const menu::Tab *t = menu::settings_tabs(&tabs);
    for (int i = 0; i < tabs; i++) {
        for (int k = 0; k < t[i].row_count; k++) {
            if (t[i].rows[k].key != nullptr && std::strcmp(t[i].rows[k].key, key) == 0) {
                return &t[i].rows[k];
            }
        }
    }
    return nullptr;
}

static void expect(const char *key, bool blocked, const char *when) {
    const menu::Row *r = row_of(key);
    if (r == nullptr) {
        std::printf("FAIL: no row %s\n", key);
        failures++;
        return;
    }
    const char *why = menu::row_blocked(*r, false);
    if ((why != nullptr) != blocked) {
        std::printf("FAIL: %s %s %s (%s)\n", key, blocked ? "should be blocked" : "should be usable", when,
            why != nullptr ? why : "usable");
        failures++;
    }
}

// Every slider the picture shows (PREVIEW) applies while dragged (live): the menu fades out so the change can be
// seen, and a slider that waited for the release would show nothing until then
static void expect_preview_sliders_live() {
    int tabs = 0;
    const menu::Tab *t = menu::settings_tabs(&tabs);
    for (int i = 0; i < tabs; i++) {
        for (int k = 0; k < t[i].row_count; k++) {
            const menu::Row &row = t[i].rows[k];
            if (row.kind == menu::RowKind::slider && (row.needs & menu::PREVIEW) && !row.live) {
                std::printf("FAIL: %s previews but is not live\n", row.key);
                failures++;
            }
        }
    }
}

// Each key once, in its tab (docs/F1_MENU.md's table): what a page holds, and none of the 85 settings left out
static void expect_tabs() {
    static const struct {
        const char *key, *tab;
    } places[] = {{"interpolate", "display"},  {"show_fps", "display"},         {"game_speed", "gameplay"}, {"enemy_tracking", "gameplay"}, {"instant_wasd", "controls"},
                  {"scale", "graphics"},       {"status_display", "interface"}, {"automap", "interface"},
                  {"hud_fade", "interface"},   {"shield_size", "graphics"},     {"fast_menu_loads", "gameplay"}, {"quick_interactions", "gameplay"},
                  {"ui_scale", "menu"}, {"menu_language", "menu"},       {"versus_time", "gameplay"},
                  {"stats_overlay", "interface"}, {"potions_first", "interface"}, {"item_categories", "interface"}, {"merged_equipment", "interface"}, {"texture_deband", "graphics"}};
    std::map<std::string, std::string> tab_of;
    auto add = [&tab_of](const menu::Row *rows, int count, const char *tab) {
        for (int k = 0; k < count; k++) {
            if (rows[k].key != nullptr && !tab_of.emplace(rows[k].key, tab).second) {
                std::printf("FAIL: %s is in two places\n", rows[k].key);
                failures++;
            }
        }
    };
    int tabs = 0, options = 0;
    const menu::Tab *t = menu::settings_tabs(&tabs);
    for (int i = 0; i < tabs; i++) {
        add(t[i].rows, t[i].row_count, t[i].id);
    }
    const menu::Row *own = menu::menu_option_rows(&options); // (General's Menu; the developers' Tools)
    add(own, options, "menu");
    constexpr size_t settings_in_all = 89; // (a new setting: one more)
    if (tab_of.size() != settings_in_all) {
        std::printf("FAIL: %zu settings in the tables, not %zu\n", tab_of.size(), settings_in_all);
        failures++;
    }
    for (const auto &p : places) {
        if (tab_of[p.key] != p.tab) {
            std::printf("FAIL: %s is in \"%s\", not %s\n", p.key, tab_of[p.key].c_str(), p.tab);
            failures++;
        }
    }
}

// Game Speed: a slider in percent, its ends port/host.h's, its presets in order within them, the default among them
static void expect_game_speed() {
    const menu::Row *r = row_of("game_speed");
    bool ok = r != nullptr && r->kind == menu::RowKind::slider && r->min == PORT_GAME_SPEED_MIN &&
              r->max == PORT_GAME_SPEED_MAX && r->step == 1 && r->stop_count == 5 && r->stops[0] == r->min &&
              r->stops[1] == PORT_GAME_SPEED_DEFAULT && r->stops[2] == PORT_GAME_SPEED_PS1 && r->stops[3] == 167 && r->stops[4] == r->max;
    if (!ok) {
        std::printf("FAIL: game_speed is not a slider of 80 to 200 with the stops 80, 100, 133, 167, 200\n");
        failures++;
    }
}

// An option of another (menu::SUB) stands under it: never first in its group, and it needs something the row above it
// does not make up for (a setting it is off with)
static void expect_sub_rows() {
    const unsigned gates = menu::NEEDS_HIGH_RATE | menu::NEEDS_CRT_CUSTOM | menu::NEEDS_TWIN_STICK |
                           menu::NEEDS_TEXELS | menu::NEEDS_RUN | menu::NEEDS_MAP | menu::NEEDS_MINIMAP |
                           menu::NEEDS_STATS;
    int tabs = 0;
    const menu::Tab *t = menu::settings_tabs(&tabs);
    for (int i = 0; i < tabs; i++) {
        for (int k = 0; k < t[i].row_count; k++) {
            const menu::Row &row = t[i].rows[k];
            if ((row.needs & menu::SUB) &&
                (k == 0 || t[i].rows[k - 1].kind == menu::RowKind::heading || !(row.needs & gates))) {
                std::printf("FAIL: %s is set in, but is no option of a row above it\n", row.key);
                failures++;
            }
        }
    }
}

// The Run Button and its Walk Speed are not offered to players: the developers' menu alone has them
static void expect_run_hidden() {
    for (const char *key : {"run_button", "walk_speed"}) {
        const menu::Row *r = row_of(key);
        if (r == nullptr || !(r->needs & menu::DEV_ONLY)) {
            std::printf("FAIL: %s is not the developers' menu's alone\n", key);
            failures++;
        }
    }
}

// an option of another is greyed out with that one off, and usable with it on
static void expect_parents() {
    static const struct {
        const char *key, *parent, *off, *on;
    } options[] = {{"texture_deband", "filter", "bilinear", "nearest"},
                   {"walk_speed", "run_button", "0", "1"},
                   {"automap_pause", "automap", "0", "1"},
                   {"automap_minimap", "automap", "0", "1"},
                   {"automap_cheat_reveal", "automap", "0", "1"},
                   {"automap_minimap_size", "automap", "0", "1"},
                   {"automap_minimap_size", "automap_minimap", "0", "1"},
                   {"stats_special", "stats_overlay", "0", "1"},
                   {"stats_spoilers", "stats_overlay", "0", "1"},
                   {"crt_glow", "crt", "strong", "custom"},
                   {"stick_turn_speed", "stick_controls", "tank", "twin"}};
    const std::map<std::string, std::string> all_on = {
        {"renderer", "native"}, {"ps1_look", "0"}, {"interpolate", "1"}, {"filter", "sharp"}, {"run_button", "1"},
        {"automap", "1"}, {"automap_minimap", "1"}, {"automap_trail", "recent"}, {"stats_overlay", "1"},
        {"crt", "custom"}, {"stick_controls", "twin"}};
    for (const auto &o : options) {
        settings = all_on;
        settings[o.parent] = o.off;
        expect(o.key, true, (std::string("with ") + o.parent + " " + o.off).c_str());
        settings[o.parent] = o.on;
        expect(o.key, false, (std::string("with ") + o.parent + " " + o.on).c_str());
    }
}

// Each language has its flag, and Auto the flag of the disc's
static void expect_flags() {
    int options = 0;
    const menu::Row *own = menu::menu_option_rows(&options);
    const menu::Row *r = nullptr;
    for (int i = 0; i < options; i++) {
        if (own[i].key != nullptr && std::strcmp(own[i].key, "menu_language") == 0) {
            r = &own[i];
        }
    }
    if (r == nullptr) {
        std::printf("FAIL: no row menu_language\n");
        failures++;
        return;
    }
    const auto expect_flag = [&](const char *value, const char *flag) {
        for (int i = 0; i < r->choice_count; i++) {
            const menu::Choice &c = r->choices[i];
            if (std::strcmp(c.value, value) == 0 && c.flag != nullptr && std::strcmp(c.flag(), flag) == 0) {
                return;
            }
        }
        std::printf("FAIL: the language %s should have the flag %s\n", value, flag);
        failures++;
    };
    expect_flag("en", "us");
    expect_flag("ja", "jp");
    disc.language = PORT_LANGUAGE_ENGLISH;
    expect_flag("auto", "us");
    disc.language = PORT_LANGUAGE_JAPANESE;
    expect_flag("auto", "jp");
    disc.language = PORT_LANGUAGE_ENGLISH;
}

int main() {
    expect_flags();
    expect_sub_rows();
    expect_parents();
    expect_run_hidden();
    expect_game_speed();
    expect_preview_sliders_live();
    expect_tabs();
    static const char *high_rate[] = {"frame_cap"};

    settings = {{"renderer", "native"}, {"ps1_look", "1"}, {"interpolate", "1"}};
#ifdef ST_HAVE_VULKAN
    expect("gpu", false, "in a build with Vulkan");
#else
    expect("gpu", true, "in a build without Vulkan");
#endif
    expect("interpolate", false, "in the PS1 look");
    for (const char *k : high_rate) {
        expect(k, false, "in the PS1 look with Frame Interpolation on");
    }
    expect("msaa", true, "in the PS1 look (a picture feature)");

    settings["interpolate"] = "0";
    expect("interpolate", false, "in the PS1 look, off");
    for (const char *k : high_rate) {
        expect(k, true, "with Frame Interpolation off");
    }

    settings = {{"renderer", "native"}, {"ps1_look", "0"}, {"interpolate", "1"}};
    expect("interpolate", false, "without the PS1 look");
    for (const char *k : high_rate) {
        expect(k, false, "without the PS1 look");
    }
    expect("msaa", false, "without the PS1 look");

    settings = {{"renderer", "oracle"}, {"ps1_look", "1"}, {"interpolate", "1"}};
    expect("interpolate", true, "with the oracle renderer");

    if (failures == 0) {
        std::printf("menu rows: all gates as expected\n");
    }
    return failures != 0;
}
