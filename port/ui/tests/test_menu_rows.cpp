// The settings rows' gates (port/ui/menu_tables.cpp row_blocked, docs/F1_MENU.md): which rows a setting greys out.
// The PS1 look is the picture only (docs/M2_HIGHFPS.md section 10): with it on, Interpolate and the rows that need
// the high frame rate (Frame Cap, Extrapolate Camera, Smooth Texture Animation) stay usable; the picture features
// (NEEDS_MODERN) are off. Interpolate off still greys the high-rate rows. The settings are a stub here.
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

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

// Each key once, in its tab (docs/F1_MENU.md's table): the map and the extended stats in Interface, the frame rate in
// Display
static void expect_tabs() {
    static const struct {
        const char *key, *tab;
    } places[] = {{"interpolate", "display"},  {"show_fps", "display"},         {"game_speed", "gameplay"},
                  {"ui_scale", "interface"},   {"status_display", "interface"}, {"automap", "interface"},
                  {"hud_fade", "interface"},
                  {"stats_overlay", "interface"}, {"potions_first", "interface"}, {"message_dim", "graphics"}};
    std::map<std::string, std::string> tab_of;
    int tabs = 0;
    const menu::Tab *t = menu::settings_tabs(&tabs);
    for (int i = 0; i < tabs; i++) {
        for (int k = 0; k < t[i].row_count; k++) {
            const char *key = t[i].rows[k].key;
            if (key != nullptr && !tab_of.emplace(key, t[i].id).second) {
                std::printf("FAIL: %s is in two places\n", key);
                failures++;
            }
        }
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
              r->stops[1] == 75 && r->stops[2] == 100 && r->stops[3] == 125 && r->stops[4] == r->max;
    if (!ok) {
        std::printf("FAIL: game_speed is not a slider of 60 to 150 with the stops 60, 75, 100, 125, 150\n");
        failures++;
    }
}

int main() {
    expect_game_speed();
    expect_preview_sliders_live();
    expect_tabs();
    static const char *high_rate[] = {"frame_cap", "extrapolate_camera", "smooth_texture_anim"};

    settings = {{"renderer", "native"}, {"ps1_look", "1"}, {"interpolate", "1"}};
#ifdef ST_HAVE_VULKAN
    expect("gpu", false, "in a build with Vulkan");
#else
    expect("gpu", true, "in a build without Vulkan");
#endif
    expect("interpolate", false, "in the PS1 look");
    for (const char *k : high_rate) {
        expect(k, false, "in the PS1 look with Interpolate on");
    }
    expect("msaa", true, "in the PS1 look (a picture feature)");

    settings["interpolate"] = "0";
    expect("interpolate", false, "in the PS1 look, off");
    for (const char *k : high_rate) {
        expect(k, true, "with Interpolate off");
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
