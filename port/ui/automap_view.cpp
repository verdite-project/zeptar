// The automap's drawing (port/include/port/automap.h, docs/AUTOMAP.md): a corner minimap in play and the full map on
// the Map key (M), drawn with Dear ImGui over the game's picture, inside the F1 menu's ImGui frame (port/ui/menu.cpp)
// and under its windows.
//
// Ported from KF4 holyland's automap view (port/overlay/automap_view.cpp, Voicedrew11/holyland, as of its PR #319),
// itself in the look of the KF3 port's automap: walkable floors filled and shaded by their height against the
// player's (lower is darker), a light band where they meet walls, hazards in their colours; the level shown drawn in
// full, the others greyed, with a shadow where the level's edge meets them; PgUp / PgDn for the levels above and
// below; markers with icons and a label for the marker under the mouse (M4: doors and gates, locked or not, ways
// out named by the area they lead to, save and healing points, message stones, items, people, and creatures with the
// cheat). Shadow Tower's units are KF4's times about eight (a block is 4096, the eye 1600 over the floor). The KF4
// marker kinds Shadow Tower has none of (chests, remains, levers, ladders...) are left out.
//
// The map browser (M5, holyland's browse_buttons / browse_way / test_browse_step): a click on a way out shows the area
// it leads to, read off the disc under the fog the player has of it (port_automap_browse); Back (Backspace) and Home
// (Home) buttons. New for Shadow Tower, the Tower view (Tab): every area by world as the game's Triangle page lists
// them, how they connect, how much of each is explored and the game's own kill percent; a click opens an area's map.
//
// The full map holds the game while it is open (the F1 menu's pause: menu_paused) and takes the keyboard, mouse and
// controller: the wheel zooms toward the cursor, a left drag moves, a right click fits the map again, PgUp / PgDn
// (or L1 / R1, or Shift with the wheel) change the level and Home goes back to the player's; the Map key, Escape or
// the controller's B close it. Everything runs on the host's stack at the vblank.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "imgui.h"

extern "C" {
extern unsigned int port_vblank_count;
#include <port/ui_text.h>
#include <port/automap.h>
#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/names.h>
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

#include "automap_view.h"
#include "map_style.h"
#include "pad_glyphs.h"
#include "player_menu.h"
#include "game_look.h"
#include "status_view.h"
#include "../automap/automap_label.h"
#include "../automap/automap_markers.h"
#include "../automap/automap_plan.h"
#include "../automap/automap_tower.h"

namespace {

// ---- Looks ---------------------------------------------------------------------------------------------------
// (docs/AUTOMAP.md "The look": the game's window, font, lens and colours, port/ui/map_style.h)
using namespace map_style;

ImU32 col(int r, int g, int b, float a = 1.0f) {
    a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
    return IM_COL32(r, g, b, (int)(a * 255.0f + 0.5f));
}

ImU32 fade(ImU32 c, float alpha) {
    if (alpha >= 0.999f) {
        return c;
    }
    return (c & 0x00FFFFFFu) | ((ImU32)((float)(c >> 24) * alpha) << 24);
}

struct Palette {
    // the plan: slate floors (floor_colour), walls of the window border's steel; the liquids strong enough to stand off
    // the slate, each with flecks of its own (fleck_at), so none is told by its colour alone
    ImU32 wall = col(164, 174, 190), water = col(24, 88, 176), fire = col(208, 72, 16);
    ImU32 poison = col(64, 124, 40), hurt = col(140, 48, 144);
    ImU32 death = col(20, 21, 30), hatch = col(98, 102, 120);
    // the markers with no icon of their own drawing (the rest: map_style.cpp's)
    ImU32 door = col(216, 132, 48), locked = col(224, 52, 40), outline = col(4, 5, 9, 0.9f);
    ImU32 secret = col(176, 88, 232);
    ImU32 back = col(5, 7, 12); // behind the map
};
const Palette palette;

// Screen up is the world's +z and screen right +x: seen from above (y grows downward), not mirrored
// (docs/AUTOMAP.md, "The player and the axes")
const float ZSIGN = -1.0f;
const float CELL = PORT_AUTOMAP_CELL;
const int NO_Y = PORT_AUTOMAP_NO_Y;

// ---- Heights (world units) --------------------------------------------------------------------------------------
const int CLIMB = 400;       // the most the floor rises or falls from cell to cell within a level (stairs, ramps)
const int SLICE_BAND = 2400; // and at most this far from the level's height (a block's levels are 4096 apart)
const int ABOVE = 1800;      // a floor more than this over the player's is above his head (not his level)
const int SHADE_STEP = 1024; // the floor darkens a step each this far below the player's
const int LEVEL_CELLS = 24;  // a level step needs a slice of at least this many new cells (not a scrap)
const float AMAP_LEGEND_DOOR = 1536.0f; // a door's width in the legend's view (its icon spans the box)

// ---- State ------------------------------------------------------------------------------------------------------
bool full_was_open;
float zoom = 1.0f;        // the full map's zoom (1 fits the area)
float centre_x, centre_z; // its centre, in world units
bool centred;             // moved by the player from the fitted centre
int view_level;           // the full map's level: 0 the player's, n levels above (+) or below (-)
int view_level_y;         // its height, worked out when view_level changes
long long view_level_seed;
bool view_level_set;
bool view_level_last;     // no level further that way (the top or the bottom)
int view_level_end;       // which: 1 the top, -1 the bottom, 0 neither (the player's own level too)
int test_level;           // --automap-level
// --automap-hover: the mouse put on a world point, or on the n-th marker of a kind (tests and pictures)
bool test_hover;
float test_hover_x, test_hover_z;
int test_hover_kind = -1, test_hover_nth;
std::string hover_logged; // the label last written to the log
// the map browser and the Tower view (M5)
bool tower_shown;         // the full map shows the Tower view (Tab)
bool from_tower;          // the area browsed was opened from the Tower view: Back returns to it
int shown_browsed = -1;   // the area the full map showed last (port_automap_browsing), to fit it again when it changes
std::vector<std::string> test_browse; // --automap-browse: the steps of each test picture of the full map
int test_tower_point = -1;
std::string tower_logged; // --automap-browse point:N: the Tower view's mouse on area N's row
size_t test_browse_next;

// the markers drawn (port_automap_markers)
const PortAutomapMarker *shown_list;
int shown_count;

// a line along a run of cells: from cell i, j, n cells along (to the right, or up the picture for an upright one)
struct Strip {
    enum What : uint8_t {
        JOINT, JOINT_UP,        // between the floor's slabs, faint
        FLECK,                  // a liquid's
        SHADE_R, SHADE_L, SHADE_T, SHADE_B, // the shadow a level's edge casts on the levels beside it, off that side
        TOP, BOTTOM, LEFT, RIGHT, // a wall's bevel, inside that side of its cells
        EDGE, EDGE_UP,          // the floor's edge with no wall: under the cells, on their left
    } what;
    short i, j, n;
    ImU32 c;
};

// the colours of the cells, kept while nothing they depend on changes
struct Cache {
    const PortAutomapPlan *plan = nullptr;
    unsigned version = ~0u;
    int area = -1;
    int band = 0x7FFFFFFF;
    int reveal = -1;
    long long seed = -2;
    std::vector<ImU32> colours; // 0: nothing drawn
    std::vector<uint8_t> chasm;
    std::vector<uint8_t> open;  // drawn as floor (for the edges)
    std::vector<uint8_t> fog;   // a floor not seen yet: the fog's frontier, no edge (M3)
    std::vector<uint8_t> level; // what the cell shows is of the slice
    std::vector<int> shown_y;   // the height of what the cell shows (NO_Y: nothing)
    int x0, z0, x1, z1;         // what is drawn, in cells (x1 < x0: nothing)
    int py = 0;
    int trail = -1;             // automap_trail it was made for
    // the trail (docs/AUTOMAP.md "The trail"): each cell's colour unwalked and walked (0: a cell the trail never
    // tints: not a plain floor), the layer it shows (-1 none); the Recent trail's cells tinted now and how much
    std::vector<ImU32> base, walked;
    std::vector<int8_t> shown_layer;
    std::vector<float> recent;
    std::vector<size_t> recent_cells;
    // the plan's lines, made with the colours and only placed each picture (build_strips)
    std::vector<uint8_t> wall;  // the cell is drawn as wall
    std::vector<uint8_t> flecks; // its liquid's kind (PORT_AUTOMAP_WATER ...), 0 none
    std::vector<Strip> strips;
} cache;

// ---- The cells --------------------------------------------------------------------------------------------------
const PortAutomapLayer *layers_of(const PortAutomapPlan *p, size_t cell) {
    return &p->layers[cell * PORT_AUTOMAP_LAYERS];
}

int chosen_layer(const PortAutomapPlan *p, size_t cell, int py) {
    const PortAutomapLayer *l = layers_of(p, cell);
    int last = -1;
    for (int n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != NO_Y; n++) {
        if (l[n].flags & PORT_AUTOMAP_FAR) {
            continue;
        }
        if (l[n].y >= py - ABOVE) {
            return n;
        }
        last = n;
    }
    return last;
}

bool layer_visible(const PortAutomapPlan *p, size_t cell, int n) {
    return port_automap.reveal || (p->seen[cell] & (1u << n));
}

// (cool slate, a step lighter or darker every SHADE_STEP over or under the player)
ImU32 floor_colour(int y, int py) {
    int d = y - py; // positive is lower
    int step = (int)std::lround((double)d / SHADE_STEP);
    step = step < -4 ? -4 : step > 4 ? 4 : step;
    float k = 1.0f - 0.13f * (float)step;
    return col((int)(56.0f * k), (int)(66.0f * k), (int)(84.0f * k));
}

// a walked floor: the floor's colour warmed, as the pause menu's orange lens lights it
ImU32 walked_colour(ImU32 c) {
    float r = (float)(c & 0xFF), g = (float)((c >> 8) & 0xFF), b = (float)((c >> 16) & 0xFF);
    return col((int)(r * 1.8f + 44.0f), (int)(g * 1.2f + 14.0f), (int)(b * 0.5f));
}

// a liquid's fleck on cell i, j, 0 none: waves on water, sparks on fire, bubbles in poison, streaks in acid
ImU32 fleck_at(int kind, int i, int j) {
    switch (kind) {
    case PORT_AUTOMAP_WATER: return j % 4 == 1 && (i + j / 4 % 2 * 5) % 10 < 4 ? col(120, 184, 240, 0.6f) : 0;
    case PORT_AUTOMAP_FIRE: return (i * 7 + j * 5) % 13 == 0 ? col(255, 200, 72, 0.8f) : 0;
    case PORT_AUTOMAP_POISON: return j % 3 == 0 && (i + j / 3 % 2 * 3) % 6 == 0 ? col(160, 220, 96, 0.65f) : 0;
    case PORT_AUTOMAP_HURT: return (i + j) % 6 == 0 && j % 4 < 3 ? col(224, 136, 224, 0.5f) : 0;
    default: return 0;
    }
}

// another level's colour: greyed and darkened, the more the further it is; a hazard keeps more of its colour
ImU32 other_level(ImU32 c, int dy, bool hazard) {
    float k = dy < 3000 ? 0.56f : dy < 6000 ? 0.48f : 0.41f, keep = hazard ? 0.75f : 0.5f;
    if (hazard) {
        k = k + (1.0f - k) * 0.35f;
    }
    float r = (float)(c & 0xFF), g = (float)((c >> 8) & 0xFF), b = (float)((c >> 16) & 0xFF);
    float grey = (r + g + b) / 3.0f;
    r = (grey + (r - grey) * keep) * k;
    g = (grey + (g - grey) * keep) * k;
    b = (grey + (b - grey) * keep) * k;
    if (!hazard) { // (never as dark as the window behind it, or a chasm)
        r += 8.0f;
        g += 9.0f;
        b += 12.0f;
    }
    return IM_COL32((int)r, (int)g, (int)b, (int)(c >> 24));
}

bool passable(const PortAutomapLayer &l) {
    return !(l.flags & PORT_AUTOMAP_WALL) && l.kind != PORT_AUTOMAP_DEATH;
}

// the slice grown from the layers in (todo: their indices) without climbing more than CLIMB from cell to cell or
// leaving lo .. hi; a wall is reached, not crossed, a shut door's doorway not reached (amap_plan_shut: the plan has
// every door open, so the room behind a shut one keeps its shape and is drawn as another level's, greyed)
void slice_grow(const PortAutomapPlan *p, std::vector<uint8_t> &in, std::vector<uint32_t> &todo, int lo, int hi) {
    const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
    while (!todo.empty()) {
        uint32_t node = todo.back();
        todo.pop_back();
        const PortAutomapLayer &l = p->layers[node];
        if (!passable(l)) {
            continue;
        }
        size_t cell = node / PORT_AUTOMAP_LAYERS;
        int i = (int)(cell % p->width), j = (int)(cell / p->width);
        for (int k = 0; k < 4; k++) {
            int ii = i + di[k], jj = j + dj[k];
            if (ii < 0 || jj < 0 || ii >= p->width || jj >= p->height) {
                continue;
            }
            size_t o = (size_t)jj * p->width + ii;
            const PortAutomapLayer *m = layers_of(p, o);
            for (int n = 0; n < PORT_AUTOMAP_LAYERS && m[n].y != NO_Y; n++) {
                size_t to = o * PORT_AUTOMAP_LAYERS + n;
                if (in[to] || (m[n].flags & PORT_AUTOMAP_FAR) || std::abs(m[n].y - l.y) > CLIMB || m[n].y < lo ||
                    m[n].y > hi || amap_plan_shut(p, (long)o, n)) {
                    continue;
                }
                in[to] = 1;
                todo.push_back((uint32_t)to);
            }
        }
    }
}

// the slice at height y: the layers connected to the seeds (those within CLIMB of y in the seed cell and the cells
// around it; with no seed, every such layer of the area) without climbing more than CLIMB from cell to cell or
// leaving SLICE_BAND of y; a wall is reached, not crossed
std::vector<uint8_t> slice_of(const PortAutomapPlan *p, long long seed_cell, int y) {
    size_t cells = (size_t)p->width * p->height;
    std::vector<uint8_t> in(cells * PORT_AUTOMAP_LAYERS, 0);
    std::vector<uint32_t> todo;
    auto seed = [&](size_t cell) {
        const PortAutomapLayer *l = layers_of(p, cell);
        for (int n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != NO_Y; n++) {
            if (!(l[n].flags & PORT_AUTOMAP_FAR) && passable(l[n]) && std::abs(l[n].y - y) <= CLIMB &&
                !amap_plan_shut(p, (long)cell, n)) {
                in[cell * PORT_AUTOMAP_LAYERS + n] = 1;
                todo.push_back((uint32_t)(cell * PORT_AUTOMAP_LAYERS + n));
            }
        }
    };
    if (seed_cell >= 0) {
        int si = (int)(seed_cell % p->width), sj = (int)(seed_cell / p->width);
        for (int dj = -2; dj <= 2; dj++) {
            for (int di = -2; di <= 2; di++) {
                if (si + di >= 0 && sj + dj >= 0 && si + di < p->width && sj + dj < p->height) {
                    seed((size_t)(sj + dj) * p->width + si + di);
                }
            }
        }
    }
    if (todo.empty()) {
        for (size_t cell = 0; cell < cells; cell++) {
            seed(cell);
        }
    }
    slice_grow(p, in, todo, y - SLICE_BAND, y + SLICE_BAND);
    return in;
}

// the level the player stands on, lit (docs/AUTOMAP.md "The level shown on stairs"): his slice, or on a stair or a
// ramp (amap_stair_span) the slice grown from all of it within SLICE_BAND of its heights: the stair and the floors
// at its top and bottom, as each shows lit standing there. On a flat floor his slice as before
std::vector<uint8_t> lit_of(const PortAutomapPlan *p, long long seed_cell, int y) {
    if (seed_cell >= 0) {
        std::vector<uint8_t> in((size_t)p->width * p->height * PORT_AUTOMAP_LAYERS, 0);
        int lo, hi;
        if (amap_stair_span(p, (long)seed_cell, y, port_automap.reveal, in.data(), &lo, &hi) > 0) {
            std::vector<uint32_t> todo;
            for (size_t k = 0; k < in.size(); k++) {
                if (in[k]) {
                    todo.push_back((uint32_t)k);
                }
            }
            slice_grow(p, in, todo, lo - SLICE_BAND, hi + SLICE_BAND);
            return in;
        }
    }
    return slice_of(p, seed_cell, y);
}

// a cell with no floor shown but wall spans: rock beside a floor at height y (rising from it to head height)
bool rock_over(const PortAutomapPlan *p, size_t cell, int y) {
    const int *t = &p->solid_top[cell * PORT_AUTOMAP_SOLIDS], *b = &p->solid_bottom[cell * PORT_AUTOMAP_SOLIDS];
    for (int k = 0; k < PORT_AUTOMAP_SOLIDS && t[k] != NO_Y; k++) {
        if (t[k] < y - 600 && b[k] > y - 2000) {
            return true;
        }
    }
    return false;
}

// the layer a cell shows for its layer n: a hazard covered by the floor just over it (amap_cover_hazards: a bridge
// over lava, at most AMAP_COVER_GAP over it, so on the same level) shows that floor, its kind and its walls (a
// railing). Seen with the cell, it is what is there to see from above; where the hazard is exposed it shows as before
// (docs/AUTOMAP.md "Bridges over hazards")
int uncovered(const PortAutomapPlan *p, size_t cell, int n) {
    const PortAutomapLayer *l = layers_of(p, cell);
    while (n > 0 && (l[n].flags & PORT_AUTOMAP_COVERED) && !(l[n - 1].flags & PORT_AUTOMAP_FAR)) {
        n--;
    }
    return n;
}

void build_strips(const PortAutomapPlan *p);

void rebuild_cache(const PortAutomapPlan *p, int py, long long seed_cell) {
    size_t cells = (size_t)p->width * p->height;
    cache.colours.assign(cells, 0);
    cache.chasm.assign(cells, 0);
    cache.open.assign(cells, 0);
    cache.fog.assign(cells, 0);
    cache.level.assign(cells, 0);
    cache.shown_y.assign(cells, NO_Y);
    cache.base.assign(cells, 0);
    cache.walked.assign(cells, 0);
    cache.shown_layer.assign(cells, -1);
    cache.recent.assign(cells, 0.0f);
    cache.recent_cells.clear();
    cache.wall.assign(cells, 0);
    cache.flecks.assign(cells, 0);
    cache.x0 = p->width;
    cache.z0 = p->height;
    cache.x1 = cache.z1 = -1;
    cache.py = py;
    std::vector<uint8_t> slice = lit_of(p, seed_cell, py);
    std::vector<int8_t> shown(cells, -1);
    for (size_t cell = 0; cell < cells; cell++) {
        const PortAutomapLayer *l = layers_of(p, cell);
        // the cell's layer of the slice, if one has been seen
        int n = -1, best_d = 0x7FFFFFFF;
        for (int m = 0; m < PORT_AUTOMAP_LAYERS && l[m].y != NO_Y; m++) {
            if (slice[cell * PORT_AUTOMAP_LAYERS + m] && layer_visible(p, cell, m) && std::abs(l[m].y - py) < best_d) {
                n = m;
                best_d = std::abs(l[m].y - py);
            }
        }
        if (n >= 0) {
            shown[cell] = (int8_t)uncovered(p, cell, n);
            cache.level[cell] = 1;
            continue;
        }
        n = chosen_layer(p, cell, py);
        if (n < 0) {
            continue;
        }
        if (!layer_visible(p, cell, n)) {
            int best = -1;
            for (int m = 0; m < PORT_AUTOMAP_LAYERS && l[m].y != NO_Y; m++) {
                if ((l[m].flags & PORT_AUTOMAP_FAR) || !layer_visible(p, cell, m)) {
                    continue;
                }
                int d = std::abs(l[m].y - py);
                if (d < best_d) {
                    best = m;
                    best_d = d;
                }
            }
            n = best;
        }
        if (n >= 0) {
            shown[cell] = (int8_t)uncovered(p, cell, n);
        }
    }
    for (int j = 0; j < p->height; j++) {
        for (int i = 0; i < p->width; i++) {
            size_t cell = (size_t)j * p->width + i;
            ImU32 c = 0, cw = 0; // cw: the colour walked (a plain floor only)
            int ly = NO_Y;
            bool hazard = false, walked = false;
            if (shown[cell] >= 0) {
                const PortAutomapLayer &l = p->layers[cell * PORT_AUTOMAP_LAYERS + shown[cell]];
                ly = l.y;
                hazard = l.kind != PORT_AUTOMAP_FLOOR && l.kind != PORT_AUTOMAP_DEATH && !(l.flags & PORT_AUTOMAP_WALL);
                switch (l.kind) {
                case PORT_AUTOMAP_WATER: c = palette.water; break;
                case PORT_AUTOMAP_POISON: c = palette.poison; break;
                case PORT_AUTOMAP_FIRE: c = palette.fire; break;
                case PORT_AUTOMAP_HURT: c = palette.hurt; break;
                case PORT_AUTOMAP_DEATH: c = palette.death; cache.chasm[cell] = 1; break;
                default: c = floor_colour(l.y, py); break;
                }
                if (l.kind == PORT_AUTOMAP_FLOOR && !(l.flags & PORT_AUTOMAP_WALL)) {
                    cw = walked_colour(c); // (where the player has stood: a warmer, lighter floor)
                    walked = (l.flags & PORT_AUTOMAP_WALKED) != 0;
                }
                if ((l.flags & PORT_AUTOMAP_WALL) && l.kind != PORT_AUTOMAP_DEATH) {
                    c = palette.wall;
                    cache.wall[cell] = 1;
                } else {
                    cache.open[cell] = 1;
                    cache.flecks[cell] = hazard ? (uint8_t)l.kind : 0;
                }
                cache.shown_layer[cell] = shown[cell];
            } else if (p->solid_top[cell * PORT_AUTOMAP_SOLIDS] != NO_Y) {
                // rock with no floor: a wall beside a floor that is shown (of the slice, when one is)
                bool near = false, near_slice = false;
                for (int dj = -1; dj <= 1; dj++) {
                    for (int di = -1; di <= 1; di++) {
                        int ii = i + di, jj = j + dj;
                        if (ii < 0 || jj < 0 || ii >= p->width || jj >= p->height) {
                            continue;
                        }
                        size_t o = (size_t)jj * p->width + ii;
                        if (shown[o] < 0) {
                            continue;
                        }
                        const PortAutomapLayer &l = p->layers[o * PORT_AUTOMAP_LAYERS + shown[o]];
                        if (l.kind != PORT_AUTOMAP_DEATH && rock_over(p, cell, l.y)) {
                            near = true;
                            if (cache.level[o] && !near_slice) {
                                near_slice = true;
                                ly = l.y;
                            } else if (!near_slice) {
                                ly = l.y;
                            }
                        }
                    }
                }
                if (near) {
                    c = palette.wall;
                    cache.wall[cell] = 1;
                    cache.level[cell] = near_slice ? 1 : 0;
                }
            }
            if (c == 0) {
                const PortAutomapLayer *l = layers_of(p, cell);
                for (int n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != NO_Y; n++) {
                    if (!(l[n].flags & PORT_AUTOMAP_FAR) && !layer_visible(p, cell, n)) {
                        cache.fog[cell] = 1;
                        break;
                    }
                }
            }
            if (c != 0 && !cache.level[cell]) {
                c = other_level(c, ly == NO_Y ? 4000 : std::abs(ly - py), hazard);
                if (cw != 0) {
                    cw = other_level(cw, ly == NO_Y ? 4000 : std::abs(ly - py), hazard);
                }
            }
            cache.base[cell] = c;
            cache.walked[cell] = cw;
            if (walked && port_automap.trail == PORT_AUTOMAP_TRAIL_FULL) {
                c = cw; // (the full trail: every floor walked; recent: tint_recent; off: none)
            }
            cache.colours[cell] = c;
            cache.shown_y[cell] = ly;
            if (c != 0) {
                cache.x0 = i < cache.x0 ? i : cache.x0;
                cache.x1 = i > cache.x1 ? i : cache.x1;
                cache.z0 = j < cache.z0 ? j : cache.z0;
                cache.z1 = j > cache.z1 ? j : cache.z1;
            }
        }
    }
    build_strips(p);
}

ImU32 brighter(ImU32 c, float by) {
    auto one = [&](int shift) { return (ImU32)std::fmin(255.0f, (float)((c >> shift) & 0xFF) * by) << shift; };
    return one(0) | one(8) | one(16) | (c & IM_COL32_A_MASK);
}

// the plan's lines from the colours just made: the walls' bevel (lit from the top left, as the window's border), the
// floor's edges, the slabs' joints, the liquids' flecks and the level's shadow, each as runs of cells
void build_strips(const PortAutomapPlan *p) {
    const int SLAB = 8; // a floor slab's side in cells: half a block
    int w = p->width, h = p->height;
    cache.strips.clear();
    auto inside = [&](int i, int j) { return i >= 0 && j >= 0 && i < w && j < h; };
    auto cell = [&](int i, int j) { return (size_t)j * w + i; };
    auto drawn = [&](int i, int j) { return inside(i, j) && cache.colours[cell(i, j)] != 0; };
    auto wall = [&](int i, int j) { return inside(i, j) && cache.wall[cell(i, j)] != 0; };
    auto open = [&](int i, int j) { return inside(i, j) && cache.open[cell(i, j)]; };
    auto in_slice = [&](int i, int j) { return drawn(i, j) && cache.level[cell(i, j)]; };
    auto step = [&](int ai, int aj, int bi, int bj) {
        int ya = cache.shown_y[cell(ai, aj)], yb = cache.shown_y[cell(bi, bj)];
        return ya == NO_Y || yb == NO_Y || std::abs(ya - yb) > CLIMB;
    };
    // the lines of each kind at a cell, 0 none. All are made in one pass over the box of what is drawn (the cache is
    // rebuilt as the player walks), each kind's run kept open along the row, or up its column
    auto slab = [&](int i, int j) { return open(i, j) && !cache.flecks[cell(i, j)] && !cache.chasm[cell(i, j)]; };
    ImU32 joint = col(0, 2, 8, 0.2f);
    auto fleck = [&](int i, int j) {
        ImU32 c = open(i, j) ? fleck_at(cache.flecks[cell(i, j)], i, j) : 0;
        return c != 0 && !cache.level[cell(i, j)] ? fade(c, 0.5f) : c;
    };
    // the slice's edge against another level's floor or wall
    auto shaded = [&](int i, int j, int di, int dj) {
        return in_slice(i, j) && drawn(i + di, j + dj) && !in_slice(i + di, j + dj) && step(i, j, i + di, j + dj)
                   ? col(0, 0, 0, 0.85f) : 0u;
    };
    // the bevel, where the wall ends
    auto bevel = [&](int i, int j, int di, int dj, float by) {
        return wall(i, j) && !wall(i + di, j + dj) ? brighter(cache.colours[cell(i, j)], by) : 0u;
    };
    const float LIGHT = 1.34f, DARK = 0.5f;
    // the edges of the floor against nothing (no floor, no wall), and of the slice's floor against another level's; not
    // against the fog (the floor just stops there: more to explore)
    auto nothing = [&](int i, int j) { return !drawn(i, j) && !(inside(i, j) && cache.fog[cell(i, j)]); };
    ImU32 lit = palette.wall, dim = other_level(palette.wall, 4000, false);
    auto edge = [&](int ai, int aj, int bi, int bj) {
        bool one = (open(ai, aj) && nothing(bi, bj)) || (open(bi, bj) && nothing(ai, aj)) ||
                   (open(ai, aj) && in_slice(ai, aj) && drawn(bi, bj) && !in_slice(bi, bj) && step(ai, aj, bi, bj)) ||
                   (open(bi, bj) && in_slice(bi, bj) && drawn(ai, aj) && !in_slice(ai, aj) && step(ai, aj, bi, bj));
        return !one ? 0u : in_slice(ai, aj) || in_slice(bi, bj) ? lit : dim;
    };
    struct Run {
        ImU32 c;
        int from;
    };
    const Strip::What kinds[] = {Strip::JOINT, Strip::JOINT_UP, Strip::FLECK, Strip::SHADE_R, Strip::SHADE_L,
                                 Strip::SHADE_T, Strip::SHADE_B, Strip::BOTTOM, Strip::RIGHT, Strip::TOP,
                                 Strip::LEFT, Strip::EDGE, Strip::EDGE_UP}; // (in the order they are drawn)
    const bool upright[] = {false, true, false, true, true, false, false, false, true, false, true, false, true};
    const int KINDS = (int)(sizeof kinds / sizeof kinds[0]);
    int x0 = cache.x0, x1 = cache.x1 + 2, z0 = cache.z0, z1 = cache.z1 + 2; // (one past: the far sides' edges, the ends)
    if (x1 <= x0 + 1 || z1 <= z0 + 1) {
        return;
    }
    static std::vector<Strip> made[KINDS];
    static std::vector<Run> columns;
    columns.assign((size_t)(x1 - x0 + 1) * KINDS, Run{0, 0});
    for (std::vector<Strip> &m : made) {
        m.clear();
    }
    for (int j = z0; j <= z1; j++) {
        Run rows[KINDS] = {};
        for (int i = x0; i <= x1; i++) {
            ImU32 now[KINDS] = {0};
            bool here = drawn(i, j);
            // (within a floor: the cells around it drawn, and of its level: no edge, no shadow)
            bool within = false;
            if (here && i > 0 && j > 0 && i < w - 1 && j < h - 1) {
                size_t c = cell(i, j);
                const ImU32 *of = &cache.colours[c];
                const auto *on = &cache.level[c];
                within = of[-1] != 0 && of[1] != 0 && of[-w] != 0 && of[w] != 0 && on[-1] == on[0] &&
                         on[1] == on[0] && on[-w] == on[0] && on[w] == on[0];
            }
            if (here && cache.wall[cell(i, j)]) {
                now[7] = bevel(i, j, 0, -1, DARK);
                now[8] = bevel(i, j, 1, 0, DARK);
                now[9] = bevel(i, j, 0, 1, LIGHT);
                now[10] = bevel(i, j, -1, 0, LIGHT);
            } else if (here) {
                now[0] = j % SLAB == 0 && slab(i, j) && slab(i, j - 1) ? joint : 0u;
                now[1] = (i + j / SLAB % 2 * (SLAB / 2)) % SLAB == 0 && slab(i, j) && slab(i - 1, j) ? joint : 0u;
                now[2] = cache.flecks[cell(i, j)] ? fleck(i, j) : 0u;
            }
            if (here && !within && cache.level[cell(i, j)]) {
                now[3] = shaded(i, j, 1, 0);
                now[4] = shaded(i, j, -1, 0);
                now[5] = shaded(i, j, 0, 1);
                now[6] = shaded(i, j, 0, -1);
            }
            if (!within && (here || drawn(i, j - 1))) {
                now[11] = edge(i, j, i, j - 1);
            }
            if (!within && (here || drawn(i - 1, j))) {
                now[12] = edge(i, j, i - 1, j);
            }
            Run *column = &columns[(size_t)(i - x0) * KINDS];
            for (int k = 0; k < KINDS; k++) {
                Run &run = upright[k] ? column[k] : rows[k];
                if (now[k] == run.c) {
                    continue;
                }
                int at = upright[k] ? j : i;
                if (run.c != 0) {
                    made[k].push_back(Strip{kinds[k], (short)(upright[k] ? i : run.from), (short)(upright[k] ? run.from : j),
                                            (short)(at - run.from), run.c});
                }
                run = Run{now[k], at};
            }
        }
    }
    for (const std::vector<Strip> &m : made) {
        cache.strips.insert(cache.strips.end(), m.begin(), m.end());
    }
}

// the tower's stairwell (areas 0, 40 and 41, M7): one tall shaft, a stair winding up its wall past landings and
// bridges at the heights of its doors, so a slice grown along the stair runs on through every height. Its levels are
// its landings instead: the heights where much of the seen floor lies flat (LANDING_CELLS cells or more whose four
// neighbours are within LANDING_FLAT of them), from the top
bool stairwell(int area) {
    return area == 0 || area == 40 || area == 41;
}

const int LANDING_FLAT = 64, LANDING_MERGE = 1024, LANDING_CELLS = 48;

std::vector<int> landings(const PortAutomapPlan *p) {
    std::vector<std::pair<int, int>> flat; // (height, cells) per 256 band
    std::vector<int> out;
    for (int j = 1; j + 1 < p->height; j++) {
        for (int i = 1; i + 1 < p->width; i++) {
            size_t cell = (size_t)j * p->width + i;
            const PortAutomapLayer *l = layers_of(p, cell);
            for (int n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != NO_Y; n++) {
                if ((l[n].flags & (PORT_AUTOMAP_WALL | PORT_AUTOMAP_FAR)) || l[n].kind == PORT_AUTOMAP_DEATH ||
                    !layer_visible(p, cell, n)) {
                    continue;
                }
                int around = 0;
                const size_t near[4] = {cell - 1, cell + 1, cell - p->width, cell + p->width};
                for (size_t o : near) {
                    const PortAutomapLayer *m = layers_of(p, o);
                    for (int k = 0; k < PORT_AUTOMAP_LAYERS && m[k].y != NO_Y; k++) {
                        if (std::abs(m[k].y - l[n].y) <= LANDING_FLAT) {
                            around++;
                            break;
                        }
                    }
                }
                if (around == 4) {
                    flat.push_back(std::make_pair(l[n].y, 1));
                }
            }
        }
    }
    std::sort(flat.begin(), flat.end());
    // heights of flat floor within LANDING_FLAT of each other: a landing where LANDING_CELLS cells or more (the stair's
    // own steps are flat too, a few cells each), at its most common height; landings within LANDING_MERGE one
    for (size_t a = 0; a < flat.size();) {
        size_t b = a;
        while (b + 1 < flat.size() && flat[b + 1].first - flat[b].first <= LANDING_FLAT) {
            b++;
        }
        if (b - a + 1 >= (size_t)LANDING_CELLS) {
            int best = flat[a].first, best_n = 0;
            for (size_t k = a; k <= b;) {
                size_t e = k;
                while (e + 1 <= b && flat[e + 1].first == flat[k].first) {
                    e++;
                }
                if ((int)(e - k + 1) > best_n) {
                    best_n = (int)(e - k + 1);
                    best = flat[k].first;
                }
                k = e + 1;
            }
            if (out.empty() || best - out.back() > LANDING_MERGE) {
                out.push_back(best);
            }
        }
        a = b + 1;
    }
    return out; // (from the top: the smallest y first)
}

// the level n steps up (n > 0) or down (n < 0) from the slice at y grown from seed_cell: each step the nearest floor
// seen in that direction, not of the slice before, whose own slice has at least LEVEL_CELLS new layers; where there
// is none, as far as it got (*made: the steps made). In the stairwell, its landings (landings)
int level_height(const PortAutomapPlan *p, int y, long long &seed_cell, int n, int *made) {
    size_t cells = (size_t)p->width * p->height;
    int asked = n;
    *made = 0;
    if (stairwell(p->area)) {
        std::vector<int> ys = landings(p);
        if (ys.empty()) {
            return y;
        }
        int at = 0;
        for (int k = 1; k < (int)ys.size(); k++) {
            at = std::abs(ys[k] - y) < std::abs(ys[at] - y) ? k : at;
        }
        int to = at - n; // (up: a smaller y, an earlier landing)
        to = to < 0 ? 0 : to >= (int)ys.size() ? (int)ys.size() - 1 : to;
        *made = at - to;
        seed_cell = -1; // (every floor at the landing's height)
        return ys[to];
    }
    while (n != 0) {
        std::vector<uint8_t> shown = slice_of(p, seed_cell, y);
        std::vector<std::pair<int, uint32_t>> candidates;
        for (size_t cell = 0; cell < cells; cell++) {
            const PortAutomapLayer *l = layers_of(p, cell);
            for (int m = 0; m < PORT_AUTOMAP_LAYERS && l[m].y != NO_Y; m++) {
                if ((l[m].flags & (PORT_AUTOMAP_FAR | PORT_AUTOMAP_WALL)) || l[m].kind == PORT_AUTOMAP_DEATH ||
                    shown[cell * PORT_AUTOMAP_LAYERS + m] || !layer_visible(p, cell, m)) {
                    continue;
                }
                int d = n > 0 ? y - l[m].y : l[m].y - y; // up is a smaller y
                if (d > CLIMB) {
                    candidates.push_back(std::make_pair(d, (uint32_t)(cell * PORT_AUTOMAP_LAYERS + m)));
                }
            }
        }
        std::sort(candidates.begin(), candidates.end());
        std::vector<uint8_t> tried(shown.size(), 0);
        bool found = false;
        for (const auto &c : candidates) {
            if (tried[c.second]) {
                continue;
            }
            long long cell = c.second / PORT_AUTOMAP_LAYERS;
            int cy = p->layers[c.second].y;
            std::vector<uint8_t> next = slice_of(p, cell, cy);
            int fresh = 0;
            for (size_t k = 0; k < next.size(); k++) {
                if (next[k]) {
                    tried[k] = 1;
                    fresh += !shown[k];
                }
            }
            if (fresh >= LEVEL_CELLS) {
                y = cy;
                seed_cell = cell;
                found = true;
                break;
            }
        }
        if (!found) {
            break;
        }
        n += n > 0 ? -1 : 1;
    }
    *made = asked - n;
    return y;
}

// the Recent trail (automap_trail = recent; docs/AUTOMAP.md "The trail"): the cells of the last steps tinted as walked,
// fading to the floor's own colour toward the trail's end. Only on the live plan (a browsed area shows none)
void tint_recent(const PortAutomapPlan *p) {
    for (size_t cell : cache.recent_cells) {
        cache.colours[cell] = cache.base[cell];
        cache.recent[cell] = 0.0f;
    }
    cache.recent_cells.clear();
    const PortAutomapTrailCell *list;
    int n = port_automap_trail(&list);
    if (p != port_automap_plan() || n == 0) {
        return;
    }
    size_t cells = cache.colours.size();
    for (int k = 0; k < n; k++) {
        size_t cell = (size_t)list[k].cell;
        if (cell >= cells || cache.walked[cell] == 0 || cache.shown_layer[cell] < 0 ||
            !(list[k].layers & (1u << cache.shown_layer[cell])) || list[k].strength <= cache.recent[cell]) {
            continue;
        }
        if (cache.recent[cell] == 0.0f) {
            cache.recent_cells.push_back(cell);
        }
        cache.recent[cell] = list[k].strength;
        ImU32 a = cache.base[cell], b = cache.walked[cell];
        float s = list[k].strength;
        auto mix = [&](int shift) {
            float v = (float)((a >> shift) & 0xFF) + ((float)((b >> shift) & 0xFF) - (float)((a >> shift) & 0xFF)) * s;
            return (ImU32)std::lround(v) << shift;
        };
        cache.colours[cell] = mix(0) | mix(8) | mix(16) | mix(24);
    }
}

// the player's cell in the plan (the slice's seed), -1 outside
long long amap_seed(const PortAutomapPlan *p, const PortAutomapPlayer &player) {
    int i = (int)std::floor((player.x - p->x0) / CELL), j = (int)std::floor((player.z - p->z0) / CELL);
    if (i < 0 || j < 0 || i >= p->width || j >= p->height) {
        return -1;
    }
    return (long long)j * p->width + i;
}

// the plan, with the cells' colours made again when what they depend on changed: the minimap always shows the
// player's level, the full map the level picked (view_level)
const PortAutomapPlan *current_plan(const PortAutomapPlan *p, const PortAutomapPlayer &player, bool full) {
    if (p == nullptr) {
        return nullptr;
    }
    int py = (int)player.y;
    long long seed = amap_seed(p, player);
    if (full && view_level != 0) {
        if (!view_level_set) {
            int made, more;
            int sign = view_level > 0 ? 1 : -1;
            long long further = seed;
            view_level_seed = seed;
            view_level_y = level_height(p, py, view_level_seed, view_level, &made);
            view_level = made; // (no more levels that way: the last one, and its title says so)
            level_height(p, py, further, made + sign, &more);
            view_level_last = more == made;
            view_level_end = view_level_last ? sign : 0;
            view_level_set = true;
            port_log("[automap] level %d: height %d%s\n", made, view_level_y,
                     !view_level_last ? "" : sign > 0 ? " (the top)" : " (the bottom)");
        }
        if (view_level != 0) {
            py = view_level_y;
            seed = view_level_seed;
        }
    } else if (full && !view_level_set) {
        view_level_end = 0;
        view_level_set = true;
    }
    int band = (int)std::floor((float)py / 256.0f);
    // a move to another cell of the slice shown, at about the same height, keeps the slice
    bool same_slice = cache.seed == seed ||
                      (seed >= 0 && cache.seed >= 0 && (size_t)seed < cache.level.size() && cache.level[seed]);
    if (cache.plan != p || cache.version != p->version || cache.area != p->area || cache.band != band ||
        cache.reveal != port_automap.reveal || cache.trail != port_automap.trail || !same_slice) {
        rebuild_cache(p, py, seed);
        cache.plan = p;
        cache.version = p->version;
        cache.area = p->area;
        cache.band = band;
        cache.reveal = port_automap.reveal;
        cache.trail = port_automap.trail;
        cache.seed = seed;
    }
    tint_recent(p);
    return p;
}

// a world point on the screen: cx, cz at o, s pixels a world unit
struct View {
    ImVec2 o;
    float cx, cz, s;
    ImVec2 at(float x, float z) const { return ImVec2(o.x + (x - cx) * s, o.y + (z - cz) * s * ZSIGN); }
    float world_x(float sx) const { return cx + (sx - o.x) / s; }
    float world_z(float sy) const { return cz + (sy - o.y) / (s * ZSIGN); }
};

ImVec2 cell_corner(const View &v, const PortAutomapPlan *p, int i, int j) {
    return v.at(p->x0 + (float)i * CELL, p->z0 + (float)j * CELL);
}

// shadow: how far (pixels) the slice's edges darken the other levels beside them
void draw_cells(ImDrawList *dl, const PortAutomapPlan *p, const View &v, ImVec2 c0, ImVec2 c1, float alpha,
                float shadow) {
    float wx0 = v.world_x(c0.x), wx1 = v.world_x(c1.x);
    float wz0 = v.world_z(c0.y), wz1 = v.world_z(c1.y);
    if (wx0 > wx1) {
        std::swap(wx0, wx1);
    }
    if (wz0 > wz1) {
        std::swap(wz0, wz1);
    }
    int i0 = (int)std::floor((wx0 - p->x0) / CELL) - 1, i1 = (int)std::ceil((wx1 - p->x0) / CELL) + 1;
    int j0 = (int)std::floor((wz0 - p->z0) / CELL) - 1, j1 = (int)std::ceil((wz1 - p->z0) / CELL) + 1;
    i0 = i0 < 0 ? 0 : i0;
    j0 = j0 < 0 ? 0 : j0;
    i1 = i1 >= p->width ? p->width - 1 : i1;
    j1 = j1 >= p->height ? p->height - 1 : j1;
    float px = v.s * CELL; // a cell's side in pixels
    for (int j = j0; j <= j1; j++) {
        size_t row = (size_t)j * p->width;
        int run = -1;
        ImU32 run_col = 0;
        for (int i = i0; i <= i1 + 1; i++) {
            ImU32 c = i <= i1 ? cache.colours[row + i] : 0;
            if (c != run_col || i > i1) {
                if (run_col != 0 && run >= 0) {
                    ImVec2 a = cell_corner(v, p, run, j), b = cell_corner(v, p, i, j + 1);
                    dl->AddRectFilled(ImVec2(std::fmin(a.x, b.x), std::fmin(a.y, b.y)),
                                      ImVec2(std::fmax(a.x, b.x), std::fmax(a.y, b.y)), fade(run_col, alpha));
                }
                run = i;
                run_col = c;
            }
        }
        if (px >= 4.0f) {
            for (int i = i0; i <= i1; i++) {
                if (cache.chasm[row + i] && ((i + j) & 3) == 0) {
                    ImVec2 a = cell_corner(v, p, i, j), b = cell_corner(v, p, i + 1, j + 1);
                    dl->AddLine(a, b, fade(palette.hatch, alpha * (cache.level[row + i] ? 1.0f : 0.45f)),
                                std::fmax(1.0f, px * 0.25f));
                }
            }
        }
    }
    // the lines (build_strips), placed: whole pixels thick
    auto thick = [&](float share) { return std::fmax(1.0f, std::floor(px * share + 0.5f)); };
    float bevel = thick(0.4f), edge = thick(0.3f), joint = thick(0.12f), fleck = thick(0.5f);
    ImU32 clear = col(0, 0, 0, 0.0f);
    for (const Strip &s : cache.strips) {
        bool up = s.what == Strip::JOINT_UP || s.what == Strip::SHADE_R || s.what == Strip::SHADE_L ||
                  s.what == Strip::LEFT || s.what == Strip::RIGHT || s.what == Strip::EDGE_UP;
        int ie = up ? s.i : s.i + s.n - 1, je = up ? s.j + s.n - 1 : s.j;
        if (s.i > i1 + 1 || s.j > j1 + 1 || ie < i0 || je < j0) {
            continue;
        }
        if ((px < 2.4f && s.what <= Strip::FLECK) || (px < 1.6f && s.what >= Strip::TOP && s.what <= Strip::RIGHT)) {
            continue; // (too small to show: the colours alone)
        }
        ImVec2 lb = cell_corner(v, p, s.i, s.j), rt = cell_corner(v, p, ie + 1, je + 1);
        ImVec2 lo(std::floor(lb.x + 0.5f), std::floor(rt.y + 0.5f)), hi(std::floor(rt.x + 0.5f), std::floor(lb.y + 0.5f));
        ImU32 c = fade(s.c, alpha);
        float mid;
        switch (s.what) {
        case Strip::JOINT: dl->AddRectFilled(ImVec2(lo.x, hi.y - joint), hi, c); break;
        case Strip::JOINT_UP: dl->AddRectFilled(lo, ImVec2(lo.x + joint, hi.y), c); break;
        case Strip::FLECK:
            mid = std::floor((lo.y + hi.y - fleck) * 0.5f);
            dl->AddRectFilled(ImVec2(lo.x, mid), ImVec2(std::fmax(hi.x, lo.x + 1.0f), mid + fleck), c);
            break;
        case Strip::SHADE_R:
            if (shadow > 0.0f) {
                dl->AddRectFilledMultiColor(ImVec2(hi.x, lo.y), ImVec2(hi.x + shadow, hi.y), c, clear, clear, c);
            }
            break;
        case Strip::SHADE_L:
            if (shadow > 0.0f) {
                dl->AddRectFilledMultiColor(ImVec2(lo.x - shadow, lo.y), ImVec2(lo.x, hi.y), clear, c, c, clear);
            }
            break;
        case Strip::SHADE_T:
            if (shadow > 0.0f) {
                dl->AddRectFilledMultiColor(ImVec2(lo.x, lo.y - shadow), ImVec2(hi.x, lo.y), clear, clear, c, c);
            }
            break;
        case Strip::SHADE_B:
            if (shadow > 0.0f) {
                dl->AddRectFilledMultiColor(ImVec2(lo.x, hi.y), ImVec2(hi.x, hi.y + shadow), c, c, clear, clear);
            }
            break;
        case Strip::TOP: dl->AddRectFilled(lo, ImVec2(hi.x, lo.y + bevel), c); break;
        case Strip::BOTTOM: dl->AddRectFilled(ImVec2(lo.x, hi.y - bevel), hi, c); break;
        case Strip::LEFT: dl->AddRectFilled(lo, ImVec2(lo.x + bevel, hi.y), c); break;
        case Strip::RIGHT: dl->AddRectFilled(ImVec2(hi.x - bevel, lo.y), hi, c); break;
        case Strip::EDGE:
            mid = hi.y - std::floor(edge * 0.5f);
            dl->AddRectFilled(ImVec2(lo.x, mid), ImVec2(hi.x, mid + edge), c);
            break;
        case Strip::EDGE_UP:
            mid = lo.x - std::floor(edge * 0.5f);
            dl->AddRectFilled(ImVec2(mid, lo.y), ImVec2(mid + edge, hi.y), c);
            break;
        }
    }
}

// ---- Text, the player, the legend ---------------------------------------------------------------------------
// the sizes of everything on the full map and the Tower view, for a picture w x h (docs/AUTOMAP.md "The look")
struct Sizes {
    float t; // screen pixels a pixel of the text, the keys and the lenses: a whole number, or a half between two
    float T; // of the titles and the window, whole
    float note; // the sentences' size
};

Sizes sizes_for(float w, float h) {
    Sizes s;
    float k = h / 540.0f, n = std::fmax(1.0f, std::floor(k + 0.5f));
    s.t = std::fabs(k - n) <= 0.13f * n ? n : std::fmax(1.0f, std::floor(k * 2.0f + 0.5f) * 0.5f);
    while (s.t > 1.0f && w / s.t < 560.0f) {
        s.t -= 0.5f;
    }
    s.T = std::fmax(2.0f, std::floor(h / 360.0f + 0.5f));
    while (s.T > 1.0f && w / s.T < 300.0f) {
        s.T -= 1.0f;
    }
    s.note = std::fmax(14.0f, h / 56.0f);
    return s;
}

// the game's window over the whole picture, what is behind it dark enough that the game's gauges do not show through
// the text (the window itself is half see-through); lo, hi: the room inside its border
void draw_window(ImDrawList *dl, const Sizes &s, ImVec2 g0, ImVec2 g1, ImVec2 &lo, ImVec2 &hi) {
    float opacity = (float)port_automap.full_opacity / 100.0f, margin = std::floor((g1.y - g0.y) * 0.012f);
    dl->AddRectFilled(g0, g1, col(3, 4, 8, opacity + (1.0f - opacity) * 0.65f));
    lo = ImVec2(g0.x + margin, g0.y + margin);
    hi = ImVec2(g1.x - margin, g1.y - margin);
    window(lo, hi, s.T);
    float edge = 5.0f * s.T, in = 9.0f * s.T;
    dl->AddRectFilled(ImVec2(lo.x + edge, lo.y + edge), ImVec2(hi.x - edge, hi.y - edge), col(4, 6, 11, 0.5f * opacity));
    lo = ImVec2(lo.x + in, lo.y + in);
    hi = ImVec2(hi.x - in, hi.y - in);
}

// The player's arrow: the creature book's orange-gold, a side lit and a side in shade, as pixels of `q` with a dark rim,
// at any heading. Drawn last and the only gold of its size, so it is what the eye finds first
void draw_player(ImDrawList *dl, const View &v, const PortAutomapPlayer &player, float size) {
    ImVec2 p = v.at(player.x, player.z);
    size *= 1.12f;
    float q = std::fmax(1.0f, std::floor(size / 9.0f + 0.5f)); // (a pixel of the arrow)
    // forward is (x, z) = (-sin h, cos h); on the screen y runs against z
    ImVec2 fwd(-std::sin(player.heading), std::cos(player.heading) * ZSIGN);
    int n = (int)std::ceil(size / q) + 2;
    // 0 outside, 1 the lit side, 2 the shaded one: the pixel's middle in the arrow's own axes
    auto side_of = [&](int x, int y) {
        float dx = (float)x * q / size, dy = (float)y * q / size;
        float f = dx * fwd.x + dy * fwd.y, r = -dx * fwd.y + dy * fwd.x; // (r: to the arrow's right)
        // from the tip (1, 0) back to its corners (-0.7, +-0.66), notched to (-0.4, 0)
        float half = (1.0f - f) * 0.66f / 1.7f, a = std::fabs(r);
        bool in = f <= 1.0f && a <= half && f >= -0.4f - a * (0.3f / 0.66f);
        return !in ? 0 : r < 0.0f ? 1 : 2;
    };
    ImVec2 o(std::floor(p.x - q * 0.5f + 0.5f), std::floor(p.y - q * 0.5f + 0.5f));
    for (int y = -n; y <= n; y++) {
        int start = -n;
        ImU32 run = 0;
        for (int x = -n; x <= n + 1; x++) {
            ImU32 c = 0;
            if (x <= n) {
                int side = side_of(x, y);
                if (side != 0) {
                    float f = ((float)x * fwd.x + (float)y * fwd.y) * q / size; // (paler toward the tip)
                    c = side == 1 ? (f > 0.1f ? col(255, 236, 160) : col(255, 208, 88))
                                  : (f > 0.1f ? col(248, 164, 40) : col(216, 116, 16));
                } else {
                    bool beside = false;
                    for (int d = 0; d < 9 && !beside; d++) {
                        beside = side_of(x + d % 3 - 1, y + d / 3 - 1) != 0;
                    }
                    c = beside ? col(16, 6, 2) : 0;
                }
            }
            if (c != run) {
                if (run != 0) {
                    dl->AddRectFilled(ImVec2(o.x + (float)start * q, o.y + (float)y * q),
                                      ImVec2(o.x + (float)x * q, o.y + (float)(y + 1) * q), run);
                }
                start = x;
                run = c;
            }
        }
    }
}

// ---- Markers (ported from holyland's automap_view.cpp: draw_icon, draw_markers, pick_marker, draw_hover) ----------
// the first line of a marker's label
std::string first_line(const char *s) {
    const char *nl = std::strchr(s, '\n');
    return nl ? std::string(s, nl) : std::string(s);
}

// a door's two ends: it spans `length` along `angle` (0 along +x, toward +z), its position the middle
void door_ends(const PortAutomapMarker &m, float &ax, float &az, float &bx, float &bz) {
    float h = m.length * 0.5f, c = std::cos(m.angle), s = std::sin(m.angle);
    ax = m.x - c * h;
    az = m.z - s * h;
    bx = m.x + c * h;
    bz = m.z + s * h;
}

// a bar from a to b, w thick, dark round it and lit along its upper (or left) side: a door
void draw_bar(ImDrawList *dl, ImVec2 a, ImVec2 b, float w, ImU32 c) {
    float rim = std::fmax(1.0f, std::floor(w * 0.25f + 0.5f)), lit = std::fmax(1.0f, std::floor(w * 0.3f + 0.5f));
    ImU32 light = brighter(c, 1.35f);
    bool flat = std::fabs(a.y - b.y) < 1.5f, upright = std::fabs(a.x - b.x) < 1.5f;
    if (!flat && !upright) {
        dl->AddLine(a, b, palette.outline, w + 2.0f * rim);
        dl->AddLine(a, b, c, w);
        return;
    }
    w = std::floor(w + 0.5f);
    ImVec2 lo(std::fmin(a.x, b.x), std::fmin(a.y, b.y)), hi(std::fmax(a.x, b.x), std::fmax(a.y, b.y));
    if (flat) {
        lo.y = hi.y = (a.y + b.y) * 0.5f;
        lo = ImVec2(std::floor(lo.x + 0.5f), std::floor(lo.y - w * 0.5f + 0.5f));
        hi = ImVec2(std::floor(hi.x + 0.5f), lo.y + w);
    } else {
        lo.x = hi.x = (a.x + b.x) * 0.5f;
        lo = ImVec2(std::floor(lo.x - w * 0.5f + 0.5f), std::floor(lo.y + 0.5f));
        hi = ImVec2(lo.x + w, std::floor(hi.y + 0.5f));
    }
    dl->AddRectFilled(ImVec2(lo.x - rim, lo.y - rim), ImVec2(hi.x + rim, hi.y + rim), palette.outline);
    dl->AddRectFilled(lo, hi, c);
    dl->AddRectFilled(lo, flat ? ImVec2(hi.x, lo.y + lit) : ImVec2(lo.x + lit, hi.y), light);
}

// small: the minimap's
void draw_icon(ImDrawList *dl, const View &v, const PortAutomapMarker &m, float r, bool small = false) {
    ImVec2 p = v.at(m.x, m.z);
    float width = small ? r * 1.6f : r * 2.0f;
    bool done = (m.flags & PORT_AUTOMAP_MARK_DONE) != 0, faint = (m.flags & PORT_AUTOMAP_MARK_FAINT) != 0;
    switch (m.kind) {
    case PORT_AUTOMAP_MARK_DOOR:
    case PORT_AUTOMAP_MARK_LOCKED_DOOR: {
        bool locked = m.kind == PORT_AUTOMAP_MARK_LOCKED_DOOR;
        if (m.length <= 0.0f) {
            icon(locked ? ICON_CHEST_LOCKED : ICON_CHEST, p, width, done, 1.0f, small); // (hollow once open)
            break;
        }
        ImU32 c = locked ? palette.locked : palette.door;
        float ax, az, bx, bz;
        door_ends(m, ax, az, bx, bz);
        ImVec2 a = v.at(ax, az), b = v.at(bx, bz);
        float w = std::fmax(std::fmax(3.0f, r * 0.45f), v.s * 400.0f);
        w = w > r * 0.8f ? r * 0.8f : w;
        if (done) {
            // standing open: two short stubs at its ends
            draw_bar(dl, a, ImVec2(a.x + (b.x - a.x) * 0.25f, a.y + (b.y - a.y) * 0.25f), w, c);
            draw_bar(dl, b, ImVec2(b.x + (a.x - b.x) * 0.25f, b.y + (a.y - b.y) * 0.25f), w, c);
            break;
        }
        draw_bar(dl, a, b, w, c);
        if (locked) {
            // its lock: a pale plate in the middle, a keyhole in it where there is room
            ImVec2 mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
            float k = std::fmax(3.0f, std::floor(w + 0.5f));
            ImVec2 lo(std::floor(mid.x - k * 0.5f + 0.5f), std::floor(mid.y - k * 0.5f + 0.5f)), hi(lo.x + k, lo.y + k);
            dl->AddRectFilled(ImVec2(lo.x - 1.0f, lo.y - 1.0f), ImVec2(hi.x + 1.0f, hi.y + 1.0f), palette.outline);
            dl->AddRectFilled(lo, hi, col(255, 224, 184));
            if (k >= 5.0f) {
                float e = std::floor(k * 0.33f);
                dl->AddRectFilled(ImVec2(lo.x + e, lo.y + e), ImVec2(hi.x - e, hi.y - e), palette.outline);
            }
        }
        break;
    }
    case PORT_AUTOMAP_MARK_EXIT: icon(ICON_EXIT, p, width, false, 1.0f, small); break;
    case PORT_AUTOMAP_MARK_SAVE: icon(ICON_SAVE, p, width, false, 1.0f, small); break;
    case PORT_AUTOMAP_MARK_HEALING: icon(ICON_HEALING, p, width, false, 1.0f, small); break;
    case PORT_AUTOMAP_MARK_MESSAGE: icon(ICON_MESSAGE, p, width, false, 1.0f, small); break;
    // (faint: only its outline: an item hidden until its gate opens, someone not here now, a creature waiting to spawn)
    case PORT_AUTOMAP_MARK_ITEM: icon(ICON_ITEM, p, width, faint, faint ? 0.8f : 1.0f, small); break;
    case PORT_AUTOMAP_MARK_PERSON: icon(ICON_PERSON, p, width, faint, faint ? 0.8f : 1.0f, small); break;
    case PORT_AUTOMAP_MARK_ENEMY: icon(ICON_CREATURE, p, width, faint, faint ? 0.8f : 1.0f, small); break;
    case PORT_AUTOMAP_MARK_SECRET: icon(ICON_SECRET, p, width, false, 1.0f, small); break;
    case PORT_AUTOMAP_MARK_HAZARD: icon(ICON_HAZARD, p, width, false, 1.0f, small); break;
    case PORT_AUTOMAP_MARK_KEY_SLOT: icon(ICON_KEY_SLOT, p, width, done, 1.0f, small); break;
    case PORT_AUTOMAP_MARK_MECHANISM: icon(ICON_MECHANISM, p, width, done, 1.0f, small); break;
    default: break;
    }
    // the hints cheat: a small "?" where the guide has a hint (holyland's)
    if (port_automap.hints && (m.flags & PORT_AUTOMAP_MARK_HINT)) {
        icon(ICON_HINT, ImVec2(p.x + r * 0.95f, p.y - r * 0.95f), small ? 7.0f : r * 1.2f, false, 1.0f, true);
    }
}

// the secrets cheat: a dashed line from each group gate to the doors and gates of its group (and from a key slot to
// what it opens)
void draw_links(ImDrawList *dl, const View &v, float r) {
    for (int i = 0; i < shown_count; i++) {
        const PortAutomapMarker &g = shown_list[i];
        if (!(g.flags & PORT_AUTOMAP_MARK_OPENER) || g.group < 0) {
            continue;
        }
        ImVec2 a = v.at(g.x, g.z);
        for (int k = 0; k < shown_count; k++) {
            const PortAutomapMarker &d = shown_list[k];
            if (k == i || d.group != g.group || (d.flags & PORT_AUTOMAP_MARK_OPENER)) {
                continue;
            }
            ImVec2 b = v.at(d.x, d.z);
            float len = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
            float dash = std::fmax(4.0f, r * 0.55f), stud = std::fmax(1.0f, std::floor(r * 0.13f + 0.5f));
            int n = (int)(len / dash);
            for (int s = 0; s < n && s < 400; s += 2) {
                // (a square stud, dark round it)
                float at = (float)(s + 1) / (float)n;
                ImVec2 c(std::floor(a.x + (b.x - a.x) * at), std::floor(a.y + (b.y - a.y) * at));
                dl->AddRectFilled(ImVec2(c.x - stud - 1, c.y - stud - 1), ImVec2(c.x + stud + 1, c.y + stud + 1), palette.outline);
                dl->AddRectFilled(ImVec2(c.x - stud, c.y - stud), ImVec2(c.x + stud, c.y + stud), palette.secret);
            }
        }
    }
}

// whether a marker is on the level shown: its cell or one beside it shows the slice, at about the marker's height
// (a shut door's own cells are wall)
bool on_level_shown(const PortAutomapPlan *p, const PortAutomapMarker &m) {
    int i = (int)std::floor((m.x - p->x0) / CELL), j = (int)std::floor((m.z - p->z0) / CELL);
    bool drawn = false;
    for (int dj = -1; dj <= 1; dj++) {
        for (int di = -1; di <= 1; di++) {
            int ii = i + di, jj = j + dj;
            if (ii < 0 || jj < 0 || ii >= p->width || jj >= p->height) {
                continue;
            }
            size_t cell = (size_t)jj * p->width + ii;
            if (cache.colours[cell] == 0) {
                continue;
            }
            drawn = true;
            if (cache.level[cell] && std::abs(cache.shown_y[cell] - (int)m.y) <= 600) {
                return true;
            }
        }
    }
    return !drawn; // (nothing drawn there: no level to tell)
}

// full: the ways out labelled with the area they lead to, kept off each other, off the other markers' icons and off
// the player's arrow (avoid, avoid_r: its place and size on the screen; avoid_r 0 none)
void draw_markers(ImDrawList *dl, const PortAutomapPlan *p, const View &v, ImVec2 c0, ImVec2 c1, bool full, float r,
                  float t, ImVec2 avoid = ImVec2(0, 0), float avoid_r = 0.0f) {
    const PortAutomapMarker *list = shown_list;
    int count = shown_count;
    if (port_automap.secrets) {
        draw_links(dl, v, r);
    }
    for (int pass = 0; pass < 3; pass++) {
        for (int i = 0; i < count; i++) {
            const PortAutomapMarker &m = list[i];
            // doors under the rest, people and creatures over it
            bool is_door = m.kind == PORT_AUTOMAP_MARK_DOOR || m.kind == PORT_AUTOMAP_MARK_LOCKED_DOOR;
            bool top = m.kind == PORT_AUTOMAP_MARK_PERSON || m.kind == PORT_AUTOMAP_MARK_ENEMY ||
                       m.kind == PORT_AUTOMAP_MARK_HAZARD;
            if ((pass == 0) != is_door || (pass == 2) != top) {
                continue;
            }
            ImVec2 q = v.at(m.x, m.z);
            float pad = 4.0f * r + m.length * v.s;
            if (q.x < c0.x - pad || q.y < c0.y - pad || q.x > c1.x + pad || q.y > c1.y + pad) {
                continue;
            }
            int start = dl->VtxBuffer.Size;
            draw_icon(dl, v, m, r, !full);
            // on another level, or an object a script has taken out for now (the secrets cheat): faint
            bool taken_out = (m.flags & PORT_AUTOMAP_MARK_FAINT) && m.kind != PORT_AUTOMAP_MARK_ITEM &&
                             m.kind != PORT_AUTOMAP_MARK_ENEMY && m.kind != PORT_AUTOMAP_MARK_PERSON;
            // (a deadly floor stays plain on another level: a drop the player may fall into from above)
            float dim = (on_level_shown(p, m) ? 1.0f : m.kind == PORT_AUTOMAP_MARK_HAZARD ? 0.8f : 0.4f) *
                        (taken_out ? 0.45f : 1.0f);
            if (dim < 1.0f) {
                // (darker, not see-through: a way out drawn on its door would show the door)
                float by = 0.22f + 0.78f * dim;
                for (int k = start; k < dl->VtxBuffer.Size; k++) {
                    dl->VtxBuffer[k].col = brighter(dl->VtxBuffer[k].col, by);
                }
            }
        }
    }
    if (!full) {
        return;
    }
    std::vector<ImVec4> placed; // the labels written: x0, y0, x1, y1
    std::vector<ImVec4> icons;  // what a label should not cover: the point markers' icons and the player's arrow
    for (int i = 0; i < count; i++) {
        const PortAutomapMarker &m = list[i];
        if ((m.kind == PORT_AUTOMAP_MARK_DOOR || m.kind == PORT_AUTOMAP_MARK_LOCKED_DOOR) && m.length > 0.0f) {
            continue;
        }
        ImVec2 q = v.at(m.x, m.z);
        icons.push_back(ImVec4(q.x - r * 0.8f, q.y - r * 0.8f, q.x + r * 0.8f, q.y + r * 0.8f));
    }
    if (avoid_r > 0.0f) {
        icons.push_back(ImVec4(avoid.x - avoid_r, avoid.y - avoid_r, avoid.x + avoid_r, avoid.y + avoid_r));
    }
    auto overlaps = [](const std::vector<ImVec4> &list, ImVec2 a, ImVec2 ext, const ImVec4 *skip) {
        for (const ImVec4 &o : list) {
            if (skip != nullptr && o.x == skip->x && o.y == skip->y && o.z == skip->z && o.w == skip->w) {
                continue;
            }
            if (a.x < o.z && a.x + ext.x > o.x && a.y < o.w && a.y + ext.y > o.y) {
                return true;
            }
        }
        return false;
    };
    for (int i = 0; i < count; i++) {
        const PortAutomapMarker &m = list[i];
        if (m.kind != PORT_AUTOMAP_MARK_EXIT || std::strncmp(m.text, "To ", 3) != 0) {
            continue; // (a passage within the area: its label on hover only)
        }
        // one label for the ways to the same area that lie close together
        bool labelled = false;
        for (int k = 0; k < i && !labelled; k++) {
            labelled = list[k].kind == PORT_AUTOMAP_MARK_EXIT && list[k].area == m.area &&
                       std::fabs(list[k].x - m.x) < 12000.0f && std::fabs(list[k].z - m.z) < 12000.0f;
        }
        if (labelled) {
            continue;
        }
        // "To FIRE WORLD - BURNING CAVERN" on two lines, as the title has it: "To FIRE WORLD" / "BURNING CAVERN", the
        // second lined up with the first's name, after its "To "
        std::string label = first_line(m.text), second;
        size_t dash = label.find(" - ");
        if (dash != std::string::npos) {
            second = label.substr(dash + 3);
            label.resize(dash);
        }
        float indent = text_width("To ", t);
        if (port_menu_language() == PORT_LANGUAGE_JAPANESE && !second.empty()) {
            label.erase(0, 3); // ("FIRE WORLD" / "to BURNING CAVERN": the word for "to" comes last)
            second.insert(0, "To ");
            indent = 0.0f;
        }
        float line_h = 12.0f * t;
        ImVec2 ext(text_width(label.c_str(), t), line_h);
        if (!second.empty()) {
            ext.x = std::fmax(ext.x, indent + text_width(second.c_str(), t));
            ext.y += line_h;
        }
        ImVec2 q = v.at(m.x, m.z);
        // its own icon is not in the way
        ImVec4 own(q.x - r * 0.8f, q.y - r * 0.8f, q.x + r * 0.8f, q.y + r * 0.8f);
        auto inside_area = [&](ImVec2 a) {
            return ImVec2(std::fmax(c0.x, std::fmin(a.x, c1.x - ext.x)), std::fmax(c0.y, std::fmin(a.y, c1.y - ext.y)));
        };
        // beside it on the right, on the left, above, below, then those a line further down or up: the first clear
        // of the labels written, the other markers and the player (a nudge; else the first place that clears the
        // labels, as before)
        ImVec2 tries_at[4] = {ImVec2(q.x + r * 1.3f, q.y - ext.y * 0.5f), ImVec2(q.x - r * 1.3f - ext.x, q.y - ext.y * 0.5f),
                              ImVec2(q.x - ext.x * 0.5f, q.y - r * 1.2f - ext.y), ImVec2(q.x - ext.x * 0.5f, q.y + r * 1.2f)};
        ImVec2 at = inside_area(tries_at[0].x + ext.x > c1.x ? tries_at[1] : tries_at[0]);
        bool found = false;
        for (int shift = 0; shift < 3 && !found; shift++) {
            for (int k = 0; k < 4 && !found; k++) {
                float dy = (shift == 0 ? 0.0f : shift == 1 ? 1.0f : -1.0f) * ext.y;
                ImVec2 want(tries_at[k].x, tries_at[k].y + dy);
                ImVec2 a = inside_area(want);
                // a place the map's edge pushed back is not that place: it may lie over its own icon (which the test
                // leaves out), so the next is tried (by the right edge: the left side)
                bool pushed = std::fabs(a.x - want.x) > 0.5f || std::fabs(a.y - want.y) > 0.5f;
                if (!pushed && !overlaps(placed, a, ext, nullptr) && !overlaps(icons, a, ext, &own)) {
                    at = a;
                    found = true;
                }
            }
        }
        // else: not over a label already written, moved down a line until it is clear
        for (int tries = 0; tries < 8 && !found; tries++) {
            if (!overlaps(placed, at, ext, nullptr)) {
                break;
            }
            at.y += ext.y;
        }
        placed.push_back(ImVec4(at.x, at.y, at.x + ext.x, at.y + ext.y));
        ImU32 c = on_level_shown(p, m) ? INK : fade(INK, 0.7f);
        // (the plan behind it held back, so no wall runs through the letters)
        dl->AddRectFilled(ImVec2(at.x - t, at.y), ImVec2(at.x + ext.x + t, at.y + ext.y + t), col(5, 7, 12, 0.7f));
        text(at.x, at.y, t, c, label.c_str(), EDGE_OUTLINE);
        if (!second.empty()) {
            text(at.x + indent, at.y + line_h, t, c, second.c_str(), EDGE_OUTLINE);
        }
    }
}

// the marker under the mouse: of those within reach (pixels; a door anywhere along it), a way out first (drawn on its
// door), then in reverse draw order, the nearest (amap_markers_pick); -1 none
int pick_marker(const View &v, ImVec2 mouse, float reach) {
    std::vector<float> d2((size_t)(shown_count > 0 ? shown_count : 0));
    for (int i = 0; i < shown_count; i++) {
        const PortAutomapMarker &m = shown_list[i];
        ImVec2 p = v.at(m.x, m.z);
        float d = (p.x - mouse.x) * (p.x - mouse.x) + (p.y - mouse.y) * (p.y - mouse.y);
        if ((m.kind == PORT_AUTOMAP_MARK_DOOR || m.kind == PORT_AUTOMAP_MARK_LOCKED_DOOR) && m.length > 0.0f) {
            float ax, az, bx, bz;
            door_ends(m, ax, az, bx, bz);
            ImVec2 a = v.at(ax, az), b = v.at(bx, bz);
            float ex = b.x - a.x, ey = b.y - a.y, len = ex * ex + ey * ey;
            float t = len > 0.0f ? ((mouse.x - a.x) * ex + (mouse.y - a.y) * ey) / len : 0.0f;
            t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
            float qx = a.x + ex * t - mouse.x, qy = a.y + ey * t - mouse.y;
            d = qx * qx + qy * qy;
        }
        d2[(size_t)i] = d;
    }
    return amap_markers_pick(shown_list, d2.data(), shown_count, reach * reach);
}

// the marker under the mouse, labelled beside it in a small window of the game's: its name in the game's font, then what
// there is to say about it in sentences
void draw_hover(ImDrawList *dl, const View &v, const PortAutomapPlan *p, ImVec2 mouse, ImVec2 g0, ImVec2 g1,
                const Sizes &s, float reach) {
    int bi = pick_marker(v, mouse, reach);
    if (bi < 0 && p != nullptr) {
        // over a deadly floor drawn (seen, on any level): its block's hazard marker's label, the nearest
        long cell = amap_plan_cell(p, v.world_x(mouse.x), v.world_z(mouse.y));
        if (cell >= 0 && (size_t)cell < cache.chasm.size() && cache.chasm[cell] && cache.colours[cell] != 0) {
            float best = 1e30f;
            for (int i = 0; i < shown_count; i++) {
                const PortAutomapMarker &m = shown_list[i];
                float dx = m.x - v.world_x(mouse.x), dz = m.z - v.world_z(mouse.y);
                if (m.kind == PORT_AUTOMAP_MARK_HAZARD && dx * dx + dz * dz < best) {
                    best = dx * dx + dz * dz;
                    bi = i;
                }
            }
        }
    }
    if (bi < 0) {
        return;
    }
    const char *label = shown_list[bi].text;
    if (test_hover && hover_logged != label) {
        hover_logged = label;
        std::string line = label;
        for (char &c : line) {
            c = c == '\n' ? '|' : c;
        }
        port_log("[automap] hover: %s\n", line.c_str());
    }
    std::string name = first_line(label);
    const char *rest = std::strchr(label, '\n');
    rest = rest != nullptr ? rest + 1 : "";
    float t = s.t, wrap = std::fmin(t * 190.0f, (g1.x - g0.x) * 0.6f), pad = 7.0f * t, line_h = 13.0f * t;
    std::vector<std::string> names = wrapped(name.c_str(), t, wrap);
    ImVec2 ext(0.0f, line_h * (float)names.size());
    for (const std::string &n : names) {
        ext.x = std::fmax(ext.x, text_width(n.c_str(), t));
    }
    if (rest[0] != 0) {
        ImVec2 more = note_size(rest, s.note, wrap);
        ext.x = std::fmax(ext.x, more.x);
        ext.y += more.y + 2.0f * t;
    }
    ImVec2 at(mouse.x + 16.0f * t, mouse.y + 12.0f * t); // (its text's place)
    if (at.x + ext.x + pad > g1.x) {
        at.x = mouse.x - 14.0f * t - ext.x;
    }
    if (at.y + ext.y + pad > g1.y) {
        at.y = mouse.y - 10.0f * t - ext.y;
    }
    at.x = std::floor(std::fmax(at.x, g0.x + pad));
    at.y = std::floor(std::fmax(at.y, g0.y + pad));
    panel(ImVec2(at.x - pad, at.y - pad + t), ImVec2(std::ceil(at.x + ext.x + pad), std::ceil(at.y + ext.y + pad)),
          std::fmax(1.0f, std::floor(t * 0.5f + 0.5f)));
    float y = at.y;
    for (const std::string &n : names) {
        text(at.x, y, t, INK_TITLE, n.c_str());
        y += line_h;
    }
    if (rest[0] != 0) {
        note(at.x, y + 2.0f * t, s.note, col(206, 212, 214), rest, wrap);
    }
}

// line: a door's (1, drawn as a line) or a gate's (0, an icon); -1 either
bool any_marker(int kind, int flags = 0, int line = -1) {
    for (int i = 0; i < shown_count; i++) {
        if (shown_list[i].kind == kind && (shown_list[i].flags & flags) == flags &&
            (line < 0 || (shown_list[i].length > 0.0f) == (line == 1))) {
            return true;
        }
    }
    return false;
}

bool any_layer(const PortAutomapPlan *p, int kind) {
    size_t n = (size_t)p->width * p->height * PORT_AUTOMAP_LAYERS;
    for (size_t k = 0; k < n; k++) {
        if (p->layers[k].y != NO_Y && p->layers[k].kind == kind && !(p->layers[k].flags & PORT_AUTOMAP_WALL)) {
            return true;
        }
    }
    return false;
}

// ---- The keys along the bottom --------------------------------------------------------------------------------------
// as the F1 menu's: each key or button as a picture (key_caps.h), then what it does, in lines centred over lo.x .. hi.x
struct Prompt {
    std::vector<std::string> keys;
    const char *words;
};

const float PROMPT_ROW = 19.0f; // a line of them, in the text's pixels

float prompt_draw(const Prompt &p, float x, float y, float t, bool draw) {
    float at = x;
    for (const std::string &k : p.keys) {
        at += key(at, y, t, k.c_str(), draw) + t;
    }
    at += 2.0f * t;
    if (draw) {
        text(at, y + 1.0f * t, t, INK_DIM, p.words);
    }
    return at + text_width(p.words, t) - x;
}

// the keys' box: its top, drawn from there to hi.y with a rule over it
float draw_prompts(ImDrawList *dl, const std::vector<Prompt> &prompts, ImVec2 lo, ImVec2 hi, float t) {
    const float gap = 11.0f * t;
    std::vector<std::vector<size_t>> lines(1);
    std::vector<float> widths(1, 0.0f);
    float all = 0.0f;
    for (const Prompt &p : prompts) {
        all += prompt_draw(p, 0.0f, 0.0f, t, false) + gap;
    }
    // (more than a line: as even as they come, not one key left over)
    float room = hi.x - lo.x, rows = std::ceil((all - gap) / room), want = rows <= 1.0f ? room : std::fmin(room, all / rows * 1.12f);
    for (size_t i = 0; i < prompts.size(); i++) {
        float w = prompt_draw(prompts[i], 0.0f, 0.0f, t, false);
        if (!lines.back().empty() && widths.back() + gap + w > want) {
            lines.emplace_back();
            widths.push_back(0.0f);
        }
        widths.back() += (lines.back().empty() ? 0.0f : gap) + w;
        lines.back().push_back(i);
    }
    float top = hi.y - (float)lines.size() * PROMPT_ROW * t - 2.0f * t;
    dl->AddRectFilled(ImVec2(lo.x, std::floor(top)), ImVec2(hi.x, std::floor(top) + std::fmax(1.0f, std::floor(t * 0.5f))), STEEL);
    float y = top + 4.0f * t;
    for (size_t l = 0; l < lines.size(); l++) {
        float x = std::floor((lo.x + hi.x - widths[l]) * 0.5f);
        for (size_t i : lines[l]) {
            x += prompt_draw(prompts[i], x, y, t, true) + gap;
        }
        y += PROMPT_ROW * t;
    }
    return top;
}

// the keys that close the full map: the Map key as bound now (Key Bindings), and Escape, which always does
Prompt close_prompt(bool on_pad) {
    if (on_pad) {
        return Prompt{{port_controls_back_button()}, "Close"};
    }
    const char *map_key = port_controls_first_key(PORT_ACT_MAP);
    if (map_key[0] == 0 || std::strcmp(map_key, "Escape") == 0) {
        return Prompt{{"Escape"}, "Close"};
    }
    return Prompt{{map_key, "Escape"}, "Close"};
}

// the keys' lines' look, logged when it changes (the tests): the controller's in a look (pad_glyphs.h), or the keys
void log_prompts(bool on_pad, player_menu::PadLook look) {
    static int last = -1;
    int now = on_pad ? 1 + (int)look : 0;
    if (now != last) {
        last = now;
        port_log("[automap] prompts: %s\n", on_pad ? player_menu::pad_look_name(look) : "keys");
    }
}

// a small picture of a kind of floor for the legend, `side` across: its cells as the map draws them
void draw_swatch(ImDrawList *dl, int kind, ImU32 c, ImVec2 at, float side) {
    ImVec2 lo(std::floor(at.x), std::floor(at.y)), hi(lo.x + std::floor(side), lo.y + std::floor(side));
    float k = std::fmax(1.0f, std::floor(side / 8.0f + 0.5f));
    dl->AddRectFilled(ImVec2(lo.x - 1.0f, lo.y - 1.0f), ImVec2(hi.x + 1.0f, hi.y + 1.0f), palette.outline);
    dl->AddRectFilled(lo, hi, c);
    if (kind == PORT_AUTOMAP_FLOOR) {
        // three heights, the lowest darkest
        float third = std::floor(side / 3.0f);
        dl->AddRectFilled(lo, ImVec2(lo.x + third, hi.y), floor_colour(-2 * SHADE_STEP, 0));
        dl->AddRectFilled(ImVec2(hi.x - third, lo.y), hi, floor_colour(3 * SHADE_STEP, 0));
    } else if (kind == PORT_AUTOMAP_NONE) {
        dl->AddRectFilled(ImVec2(lo.x, hi.y - k), hi, brighter(c, 0.5f));
        dl->AddRectFilled(ImVec2(hi.x - k, lo.y), hi, brighter(c, 0.5f));
        dl->AddRectFilled(lo, ImVec2(hi.x, lo.y + k), brighter(c, 1.34f));
        dl->AddRectFilled(lo, ImVec2(lo.x + k, hi.y), brighter(c, 1.34f));
    } else {
        int n = (int)(side / k);
        for (int j = 0; j < n; j++) {
            for (int i = 0; i < n; i++) {
                if (ImU32 f = fleck_at(kind, i, j)) {
                    ImVec2 a(lo.x + (float)i * k, hi.y - (float)(j + 1) * k);
                    dl->AddRectFilled(a, ImVec2(std::fmin(a.x + k, hi.x), std::fmax(a.y, lo.y) + k), f);
                }
            }
        }
    }
}

// the legend in a column from lo to hi: a heading, a line for each kind of floor and marker the area has (a long one
// wraps), and what the mouse does. Its lines close up, and then its text gets smaller, when the column is too short
void draw_legend(ImDrawList *dl, const PortAutomapPlan *p, ImVec2 lo, ImVec2 hi, const Sizes &s) {
    struct Line {
        std::string label;
        int floor = -1;      // a kind of floor (PORT_AUTOMAP_NONE: the wall), else
        ImU32 c = 0;
        int kind = -1, flags = 0, line = -1; // a marker, else
        int other = 0;       // 1 the links, 2 a hint
    };
    std::vector<Line> lines;
    struct Item {
        int kind;
        ImU32 c;
        const char *label;
    } items[] = {
        {PORT_AUTOMAP_FLOOR, floor_colour(0, 0), "Floor (darker is lower)"},
        {PORT_AUTOMAP_NONE, palette.wall, "Wall"},
        {PORT_AUTOMAP_WATER, palette.water, "Water"},
        {PORT_AUTOMAP_FIRE, palette.fire, "Fire"},
        {PORT_AUTOMAP_POISON, palette.poison, "Poison"},
        {PORT_AUTOMAP_HURT, palette.hurt, "Acid"},
    };
    for (const Item &it : items) {
        if (it.kind > PORT_AUTOMAP_FLOOR && (p == nullptr || !any_layer(p, it.kind))) {
            continue;
        }
        Line l;
        l.label = it.label;
        l.floor = it.kind;
        l.c = it.c;
        lines.push_back(l);
    }
    // the markers this area has (and the ones the cheats would show), each with its icon. Switches have the chests' one,
    // and only a cheat shows them (amap_markers_shown)
    bool switches = port_automap.mechanisms || port_automap.secrets || port_automap.hints;
    struct Mark {
        int kind, flags;
        const char *label;
        bool always;
        int line; // a door's (1) or a gate's (0) icon; -1 the rest
    } marks[] = {
        {PORT_AUTOMAP_MARK_DOOR, 0, "Door", true, 1},
        {PORT_AUTOMAP_MARK_DOOR, PORT_AUTOMAP_MARK_DONE, "Door (open)", false, 1},
        {PORT_AUTOMAP_MARK_LOCKED_DOOR, 0, "Locked door", true, 1},
        {PORT_AUTOMAP_MARK_DOOR, 0, switches ? "Chest or switch" : "Chest", false, 0},
        {PORT_AUTOMAP_MARK_LOCKED_DOOR, 0, switches ? "Locked chest or switch" : "Locked chest", false, 0},
        {PORT_AUTOMAP_MARK_KEY_SLOT, 0, "Key slot", false, -1},
        {PORT_AUTOMAP_MARK_MECHANISM, 0, "Mechanism", false, -1},
        {PORT_AUTOMAP_MARK_EXIT, 0, "Exit", false, -1},
        {PORT_AUTOMAP_MARK_SAVE, 0, "Save point", false, -1},
        {PORT_AUTOMAP_MARK_HEALING, 0, "Healing point", false, -1},
        {PORT_AUTOMAP_MARK_MESSAGE, 0, "Message stone", false, -1},
        {PORT_AUTOMAP_MARK_ITEM, 0, "Item", false, -1},
        {PORT_AUTOMAP_MARK_ITEM, PORT_AUTOMAP_MARK_FAINT, "Hidden item (cheat)", false, -1},
        {PORT_AUTOMAP_MARK_PERSON, 0, "Person", false, -1},
        {PORT_AUTOMAP_MARK_ENEMY, 0, "Creature (cheat)", false, -1},
        {PORT_AUTOMAP_MARK_ENEMY, PORT_AUTOMAP_MARK_FAINT, "Creature, may appear (cheat)", false, -1},
        {PORT_AUTOMAP_MARK_SECRET, 0, "Map change (cheat)", false, -1},
        {PORT_AUTOMAP_MARK_HAZARD, 0, "Deadly drop", false, -1},
        {PORT_AUTOMAP_MARK_DOOR, PORT_AUTOMAP_MARK_HIDDEN | PORT_AUTOMAP_MARK_FAINT, "Secret door (cheat)", false,
         -1},
    };
    for (const Mark &mk : marks) {
        if (!mk.always && !any_marker(mk.kind, mk.flags, mk.line) &&
            !(mk.kind == PORT_AUTOMAP_MARK_ENEMY && mk.flags == 0 && port_automap.creatures)) {
            continue;
        }
        Line l;
        l.label = mk.label;
        l.kind = mk.kind;
        l.flags = mk.flags;
        l.line = mk.line;
        lines.push_back(l);
    }
    bool slot_links = any_marker(PORT_AUTOMAP_MARK_KEY_SLOT, PORT_AUTOMAP_MARK_OPENER);
    bool gates = any_marker(PORT_AUTOMAP_MARK_DOOR, PORT_AUTOMAP_MARK_OPENER) ||
                 any_marker(PORT_AUTOMAP_MARK_LOCKED_DOOR, PORT_AUTOMAP_MARK_OPENER);
    if (port_automap.secrets && (gates || slot_links)) {
        Line l;
        l.label = gates && slot_links ? "Opened by a group gate or key slot (cheat)"
                  : gates             ? "Opened by a group gate (cheat)"
                                      : "Opened by a key slot (cheat)";
        l.other = 1;
        lines.push_back(l);
    }
    if (port_automap.hints) {
        Line l;
        l.label = "Hint (hover to read)";
        l.other = 2;
        lines.push_back(l);
    }
    const char *mouse = player_menu::prompts_on_pad()
                            ? "Point at a marker for details."
                            : "Point at a marker for details. Click an exit to see its area's map.";
    // the whole column at a text size and a line's height; where it ends
    auto column = [&](float t, float row, float note, bool draw) {
        float box = 13.0f * t, width = hi.x - lo.x, tx = lo.x + 19.0f * t;
        float y = lo.y + (draw ? heading(lo.x, lo.y, s.T, width, "Legend") : 13.0f * s.T + s.T) + 5.0f * t;
        for (const Line &l : lines) {
            std::vector<std::string> words = wrapped(l.label.c_str(), t, hi.x - tx);
            if (draw) {
                // (the icon's middle on the first line's capitals')
                ImVec2 mid(lo.x + box * 0.5f, y + 6.5f * t);
                if (l.floor >= 0) {
                    float side = 10.0f * t;
                    draw_swatch(dl, l.floor, l.c, ImVec2(mid.x - side * 0.5f, mid.y - side * 0.5f), side);
                } else if (l.kind >= 0) {
                    PortAutomapMarker m;
                    std::memset(&m, 0, sizeof m);
                    m.kind = l.kind;
                    m.flags = l.flags;
                    m.length = l.line == 0 ? 0.0f : AMAP_LEGEND_DOOR;
                    View v;
                    v.o = mid;
                    v.cx = v.cz = 0.0f;
                    v.s = box * 0.92f / AMAP_LEGEND_DOOR;
                    int start = dl->VtxBuffer.Size;
                    draw_icon(dl, v, m, box * 0.5f);
                    if (l.flags & PORT_AUTOMAP_MARK_HIDDEN) { // (as faint as the map has it)
                        for (int k = start; k < dl->VtxBuffer.Size; k++) {
                            dl->VtxBuffer[k].col = fade(dl->VtxBuffer[k].col, 0.5f);
                        }
                    }
                } else if (l.other == 1) {
                    float k = std::fmax(1.0f, std::floor(t + 0.5f));
                    for (int d = 0; d < 3; d++) {
                        ImVec2 a(std::floor(lo.x + (1.0f + 4.5f * (float)d) * t), std::floor(mid.y - k));
                        dl->AddRectFilled(ImVec2(a.x - 1, a.y - 1), ImVec2(a.x + 2 * k + 1, a.y + 2 * k + 1), palette.outline);
                        dl->AddRectFilled(a, ImVec2(a.x + 2 * k, a.y + 2 * k), palette.secret);
                    }
                } else {
                    icon(ICON_HINT, mid, box * 0.8f);
                }
            }
            for (size_t k = 0; k < words.size(); k++) {
                if (draw) {
                    text(tx, y, t, INK, words[k].c_str());
                }
                y += (k + 1 < words.size() ? 11.5f : row) * t;
            }
        }
        y += 3.0f * t;
        if (draw) {
            map_style::note(lo.x, y, note, col(150, 156, 160), mouse, width);
        }
        return y + note_size(mouse, note, width).y;
    };
    float t = s.t, row = 17.0f, note = s.note;
    while (row > 13.0f && column(t, row, note, false) > hi.y) {
        row -= 0.5f;
    }
    while (t > 0.75f && column(t, row, note, false) > hi.y) {
        t *= 0.96f;
        note = std::fmax(12.0f, note * 0.96f);
    }
    column(t, row, note, true);
}

// ---- The area's name over the minimap -------------------------------------------------------------------------
// (docs/AUTOMAP.md "The area's name over the minimap") inside its frame, its world's in the top left corner and the
// area's in the bottom right one (an area in no world: its name top left), in the game's own menu font (stats_look_font: STAT.T member 0's glyphs, the ones its
// pages draw the area names with) with a black outline of the same glyphs; at most AMAP_LABEL_SCALE of the game's text size, shortened to the minimap's width
// (automap_label.c). Hidden while the area's entry runs (its blackout and title card), faded in after it.
float name_alpha;
unsigned int name_vblank;

float label_measure(const char *text, void *ctx) {
    ImFont *font = (ImFont *)ctx;
    return font->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, text).x; // (14: a texel a pixel, stats_look_font)
}

void draw_minimap_name(const PortAutomapPlayer &player, ImVec2 lo, ImVec2 hi, float w, float h, float fade) {
    static AmapLabel label, world;
    static std::string label_of, world_of;
    static float label_avail = -1.0f, label_k = -1.0f;
    static std::string logged;
    float k;
    if (port_vblank_count != name_vblank) { // (stepped a vblank at a time: headless pictures are the same every run)
        unsigned int steps = std::min(port_vblank_count - name_vblank, 30u);
        name_vblank = port_vblank_count;
        name_alpha = player.entering ? 0.0f : std::min(1.0f, name_alpha + (float)steps / 12.0f);
    }
    ImFont *font = stats_look_font(false), *shadow = stats_look_font(true);
    if (!status_view_minimap_name(w, h, k) || font == nullptr || shadow == nullptr) {
        return;
    }
    // the gap in from the frame's sides (the lines sit in its corners)
    float avail = (hi.x - lo.x) - 2.0f * k * AMAP_LABEL_GAP;
    if (label_of != player.title || world_of != player.world || label_avail != avail || label_k != k) {
        label_of = player.title;
        world_of = player.world;
        label_avail = avail;
        label_k = k;
        amap_label_fit(player.title, avail, AMAP_LABEL_SCALE * k, AMAP_LABEL_READABLE * k, AMAP_LABEL_MIN * k,
                       label_measure, font, &label);
        world = AmapLabel{};
        if (player.world[0] != 0) {
            amap_label_fit(player.world, avail, AMAP_LABEL_SCALE * k, AMAP_LABEL_READABLE * k, AMAP_LABEL_MIN * k,
                           label_measure, font, &world);
            // both are drawn at the smaller size: the other fitted again at it (a name shortened to stay readable at
            // its own size may fit whole at the shared one)
            float shared = std::min(label.t, world.t);
            float readable = std::min(AMAP_LABEL_READABLE * k, shared);
            if (label.t > shared) {
                amap_label_fit(player.title, avail, shared, readable, AMAP_LABEL_MIN * k, label_measure, font, &label);
            }
            if (world.t > shared) {
                amap_label_fit(player.world, avail, shared, readable, AMAP_LABEL_MIN * k, label_measure, font, &world);
            }
        }
    }
    float a = fade * name_alpha;
    if (label.text[0] == 0 || a <= 0.01f) {
        return;
    }
    // the world's name in the minimap's top left corner, the area's in its bottom right one ("FIRE WORLD" / the map /
    // "BURNING CAVERN"), at one size: the smaller of the two fits (either still fits at it). An area in
    // no world (the stairwell, VOID, the shops): its name on top, nothing under
    float t = world.text[0] != 0 ? std::min(label.t, world.t) : label.t;
    float tw = label_measure(label.text, font) * t;
    // every line's ink the same gap in from the frame's inside, on all four sides: the cells' air above and under the
    // capitals and after the last letter taken off (AMAP_LABEL_INK_*)
    float g = std::floor(AMAP_LABEL_GAP * k + 0.5f); // (whole pixels: the four sides round alike)
    float top_y = std::floor(lo.y + g - AMAP_LABEL_INK_TOP * t + 0.5f);
    float bottom_y = std::floor(hi.y - g - AMAP_LABEL_INK_BOTTOM * t + 0.5f);
    // the top line in the top left corner, the bottom one in the bottom right, each the gap in from the frame's side
    bool on_top = world.text[0] == 0;
    float left_x = std::floor(lo.x + g + 0.5f);
    float x = on_top ? left_x : std::floor(hi.x - g - (tw - AMAP_LABEL_INK_RIGHT * t) + 0.5f);
    float y = on_top ? top_y : bottom_y;
    float wx = left_x;
    float wy = top_y;
    float o = std::max(1.0f, std::floor(t * 0.5f + 0.5f)); // the outline: half a texel, a pixel at least
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
    bool whole = t == std::floor(t);
    if (whole && pio.DrawCallback_SetSamplerNearest != nullptr) {
        dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr); // (whole texels: crisp, as the game draws)
    }
    ImU32 sc = IM_COL32(255, 255, 255, (int)(150.0f * a)), fc = IM_COL32(255, 255, 255, (int)(255.0f * a));
    auto line_at = [&](float lx, float ly, const char *s) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (dx != 0 || dy != 0) {
                    dl->AddText(shadow, 14.0f * t, ImVec2(lx + (float)dx * o, ly + (float)dy * o), sc, s);
                }
            }
        }
        dl->AddText(shadow, 14.0f * t, ImVec2(lx + o, ly + 2.0f * o), sc, s); // (a drop shadow under the outline)
        dl->AddText(font, 14.0f * t, ImVec2(lx, ly), fc, s);
    };
    if (world.text[0] != 0) {
        line_at(wx, wy, world.text);
    }
    line_at(x, y, label.text);
    if (whole && pio.DrawCallback_SetSamplerLinear != nullptr) {
        dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
    }
    char line[384];
    std::snprintf(line, sizeof line,
                  "\"%s\" for \"%s\" (%s), %.2f px a texel, %.0f of %.0f px wide, at %.0f,%.0f in %.0fx%.0f; world "
                  "\"%s\" at %.0f,%.0f",
                  label.text, player.title, label.shortened == 0 ? "whole" : label.shortened == 1 ? "short" : "cut",
                  (double)t, (double)tw, (double)(hi.x - lo.x), (double)x, (double)y, (double)w, (double)h, world.text,
                  (double)wx, (double)wy);
    if (logged != line) {
        logged = line;
        port_log("[automap] minimap name: %s\n", line);
    }
}

// ---- The minimap ------------------------------------------------------------------------------------------------
// its square in the window g0-g1, from the settings: a corner of the picture, the top ones under the game's HP and MP
// gauges, moved inward clear of the status icons the game draws at its height (port/automap/status_hud.c,
// port/ui/status_view.cpp); faded while the quick item row would be under it
void draw_minimap(const PortAutomapPlayer &player, ImVec2 g0, ImVec2 g1) {
    const PortAutomapPlan *p = current_plan(port_automap_plan(), player, false);
    if (p == nullptr) {
        return;
    }
    ImVec2 lo, hi;
    float fade;
    status_view_minimap_square(g1.x - g0.x, g1.y - g0.y, lo, hi, fade);
    if (fade <= 0.01f) {
        return;
    }
    float side = hi.x - lo.x;
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    float alpha = (float)port_automap.opacity / 100.0f;
    int first = dl->VtxBuffer.Size;
    // the contents inside the border and clipped to it; the border over them, opaque, all at the opacity together
    ImVec2 in_lo, in_hi;
    status_view_frame_inner(g1.x - g0.x, g1.y - g0.y, lo, hi, in_lo, in_hi);
    dl->AddRectFilled(in_lo, in_hi, faded(palette.back, 0.8f * alpha / 0.85f));
    dl->PushClipRect(in_lo, in_hi, true);
    begin(dl, 1.0f);
    View v;
    v.o = ImVec2((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f);
    v.cx = player.x;
    v.cz = player.z;
    v.s = side / (2.0f * (float)port_automap.minimap_zoom * 4096.0f);
    draw_cells(dl, p, v, lo, hi, alpha, std::fmax(4.0f, side * 0.03f));
    shown_count = port_automap_markers(&shown_list);
    draw_markers(dl, p, v, lo, hi, false, std::fmax(4.0f, side * 0.022f), 0.0f);
    draw_player(dl, v, player, std::fmax(5.0f, side * 0.045f));
    end();
    dl->PopClipRect();
    status_view_frame(g1.x - g0.x, g1.y - g0.y, lo, hi, alpha, palette.back);
    draw_minimap_name(player, in_lo, in_hi, g1.x - g0.x, g1.y - g0.y, 1.0f);
    for (int i = first; fade < 1.0f && i < dl->VtxBuffer.Size; i++) { // (everything on it fades alike)
        ImU32 &c = dl->VtxBuffer[i].col;
        c = faded(c, fade);
    }
}

// ---- The depth line's range (automap_area_depth) --------------------------------------------------------------------
// whether a depth range's last floor has been discovered, by what the map has seen of the area (its fog; all with the
// reveal cheat): a stairwell section's last landing among its seen ones (landings: the stair's levels), another
// area's anything of it seen (as "Not explored yet" says). Counted again only when the plan's fog changes
bool depth_end_seen(const PortAutomapPlan *p, int area, int lo, int hi) {
    static const PortAutomapPlan *of = nullptr;
    static unsigned int of_version;
    static int of_area = -1, of_lo, of_hi;
    static bool seen;
    if (p == nullptr) {
        return false;
    }
    if (p == of && p->version == of_version && area == of_area && lo == of_lo && hi == of_hi) {
        return seen;
    }
    of = p;
    of_version = p->version;
    of_area = area;
    of_lo = lo;
    of_hi = hi;
    seen = false;
    if (stairwell(area)) {
        // the section's landings lie from y 265216, 4096 apart, its first at depth lo (automap.c)
        int y = 265216 + (hi - lo) * 4096;
        for (int ly : landings(p)) {
            seen = seen || std::abs(ly - y) <= 2048;
        }
    } else {
        size_t n = (size_t)p->width * p->height;
        for (size_t cell = 0; cell < n && !seen; cell++) {
            const PortAutomapLayer *l = layers_of(p, cell);
            for (int k = 0; k < PORT_AUTOMAP_LAYERS && l[k].y != NO_Y && !seen; k++) {
                seen = !(l[k].flags & PORT_AUTOMAP_FAR) && layer_visible(p, cell, k);
            }
        }
    }
    return seen;
}

// ---- The map browser's buttons (holyland's browse_buttons) -------------------------------------------------------
// a plate to click: the pause menu's lens under its key and words, orange under the mouse (or when it is the one shown)
const float PLATE_H = 19.0f;

float plate_width(const char *key_name, const char *words, float t) {
    return (key_name[0] != 0 ? key(0.0f, 0.0f, t, key_name, false) + 4.0f * t : 0.0f) + text_width(words, t) + 22.0f * t;
}

// whether the mouse is on it
bool draw_plate(ImDrawList *dl, ImVec2 at, const char *key_name, const char *words, float t, ImVec2 mouse, bool lit) {
    (void)dl;
    ImVec2 hi(at.x + plate_width(key_name, words, t), at.y + PLATE_H * t);
    bool over = mouse.x >= at.x && mouse.x < hi.x && mouse.y >= at.y && mouse.y < hi.y;
    lens(ImVec2(at.x, at.y + 6.0f * t), hi, lit || over ? LENS_ORANGE : LENS_BLUE, 12.0f * t, t);
    float x = at.x + 11.0f * t;
    if (key_name[0] != 0) {
        x += key(x, at.y, t, key_name) + 4.0f * t;
    }
    text(x, at.y + 2.0f * t, t, lit || over ? INK_LIT : INK, words);
    return over;
}

// Back and Home at the right end of the map's column, over the map, while another area is browsed; the one under a
// click, -1 none
int browse_buttons(ImDrawList *dl, float right, float y, float t, ImVec2 mouse, bool click) {
    const char *keys[2] = {"Backspace", "Home"}, *words[2] = {"Back", "Your map"};
    int hit = -1;
    float x = right;
    for (int k = 1; k >= 0; k--) {
        x -= plate_width(keys[k], words[k], t);
        if (draw_plate(dl, ImVec2(std::floor(x), y), keys[k], words[k], t, mouse, false) && click) {
            hit = k;
        }
        x -= 4.0f * t;
    }
    return hit;
}

// the area the full map shows now: the player's, or the one browsed
int shown_area() {
    int browsing = port_automap_browsing();
    if (browsing >= 0) {
        return browsing;
    }
    PortAutomapPlayer player;
    port_automap_player(&player);
    return player.area;
}

// a way out clicked (or named by --automap-browse): the area it leads to is shown, when it can be
void browse_way(const PortAutomapMarker &m) {
    if (m.kind != PORT_AUTOMAP_MARK_EXIT || !(m.flags & PORT_AUTOMAP_MARK_BROWSE)) {
        return;
    }
    int from = shown_area();
    if (!port_automap_browse(m.area, from)) {
        port_log("[automap] area %d cannot be shown\n", m.area);
    }
}

void go_back() {
    if (tower_shown) {
        tower_shown = false;
    } else if (port_automap_browsing() >= 0 && from_tower) {
        // (the first area opened from the Tower view: back to it)
        port_automap_browse_back();
        if (port_automap_browsing() < 0) {
            tower_shown = true;
            from_tower = false;
        }
    } else {
        port_automap_browse_back();
    }
}

void go_home() {
    tower_shown = false;
    from_tower = false;
    port_automap_browse_home();
    view_level = 0;
    view_level_set = false;
}

// ---- The stairwell's sections (M7) -------------------------------------------------------------------------------
// areas 0, 40 and 41 are the one stairwell, cut in three, and no way joins them (each way out leads into a world
// area): their maps show a tab per section, and a click on one shows that section's map (the player's own: home)
void open_section(int area) {
    PortAutomapPlayer player;
    port_automap_player(&player);
    if (area == player.area) {
        go_home();
    } else if (area != shown_area() && !port_automap_browse(area, shown_area())) {
        port_log("[automap] area %d cannot be shown\n", area);
    }
}

// the tabs under the title, the one shown lit; the section under a click, -1 none
int section_tabs(ImDrawList *dl, ImVec2 at, float t, int shown, ImVec2 mouse, bool click) {
    // the shaft's three sections from the top (their doors' heights stack them: 0 over 40 over 41)
    static const int sections[3] = {0, 40, 41};
    static const char *const names[3] = {"Top", "Middle", "Bottom"};
    float x = at.x;
    int hit = -1;
    text(x, at.y + 2.0f * t, t, INK_DIM, "Stairwell");
    x += text_width("Stairwell", t) + 6.0f * t;
    for (int i = 0; i < 3; i++) {
        bool lit = sections[i] == shown;
        if (draw_plate(dl, ImVec2(std::floor(x), at.y), "", names[i], t, mouse, lit) && click && !lit) {
            hit = sections[i];
        }
        x += plate_width("", names[i], t) + 2.0f * t;
    }
    return hit;
}

// the Tower view's row of an area clicked (or named by --automap-browse): its map
void open_from_tower(int area) {
    PortAutomapPlayer player;
    port_automap_player(&player);
    if (area == player.area) {
        go_home();
        return;
    }
    port_automap_browse_home();
    if (port_automap_browse(area, player.area)) {
        tower_shown = false;
        from_tower = true;
    }
}

// whether the Tower view names an area and lets it be opened: visited, or the reveal cheat
bool tower_known(const PortAutomapTowerArea &t) {
    return t.visited || t.here || port_automap.reveal;
}

// --automap-browse: the steps for the test picture of the full map opening now ('/' between them): an area's number
// clicks the way into it on the map shown (in the Tower view, its row), "back" and "home" the buttons, "tower" opens
// the Tower view, "self" builds the player's own area as a browsed one and compares it with the live plan
void test_browse_steps() {
    if (test_browse_next >= test_browse.size()) {
        return;
    }
    std::string steps = test_browse[test_browse_next++];
    size_t at = 0;
    while (at <= steps.size()) {
        size_t end = steps.find('/', at);
        std::string step = steps.substr(at, end == std::string::npos ? std::string::npos : end - at);
        at = end == std::string::npos ? steps.size() + 1 : end + 1;
        if (step == "back") {
            go_back();
        } else if (step == "home") {
            go_home();
        } else if (step == "tower") {
            tower_shown = true;
        } else if (step.compare(0, 6, "point:") == 0) {
            test_tower_point = std::atoi(step.c_str() + 6);
        } else if (step == "self") {
            port_automap_browse_self_test();
        } else if (!step.empty()) {
            int area = std::atoi(step.c_str());
            if (tower_shown) {
                open_from_tower(area);
                continue;
            }
            const PortAutomapMarker *list;
            int count = port_automap_browsing() >= 0 ? port_automap_browse_markers(&list) : port_automap_markers(&list);
            bool done = false;
            for (int i = 0; i < count && !done; i++) {
                if (list[i].kind == PORT_AUTOMAP_MARK_EXIT && list[i].area == area) {
                    if (!(list[i].flags & PORT_AUTOMAP_MARK_BROWSE)) {
                        port_log("[automap] --automap-browse: the way into area %d is not clickable\n", area);
                    }
                    browse_way(list[i]);
                    done = true;
                }
            }
            if (!done && stairwell(area) && stairwell(shown_area())) {
                port_log("[automap] --automap-browse: area %d by the stairwell's tab\n", area);
                open_section(area);
                done = true;
            }
            if (!done) {
                port_log("[automap] --automap-browse: no way into area %d on the map shown\n", area);
            }
        }
    }
}

// ---- The Tower view ---------------------------------------------------------------------------------------------
// every area by world (the Triangle page's groups), two rows of four groups; a row per area: its name ("???" until
// visited, as the game's page, unless the reveal cheat), the explored part and the kill percent. The ways between
// areas are drawn faint behind (those of the area under the mouse bright); a click opens an area's map
void draw_tower(ImVec2 g0, ImVec2 g1, bool click) {
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    Sizes s = sizes_for(g1.x - g0.x, g1.y - g0.y);
    ImVec2 lo, hi;
    begin(dl, s.t);
    draw_window(dl, s, g0, g1, lo, hi);
    const char *tower_name = automap_area_name(0);
    text(lo.x, lo.y, s.T, INK_TITLE, tower_name);
    const char *about = "Every area: explored / kills (the game's %)";
    note(lo.x + text_width(tower_name, s.T) + 10.0f * s.t, lo.y + 6.0f * s.T - s.note * 0.55f, s.note, col(150, 156, 160), about);
    // the keys, and over them a line about the area under the mouse
    bool on_pad = player_menu::prompts_on_pad();
    player_menu::pad_look_now(); // (its pictures in the setting's look)
    std::vector<Prompt> prompts = {{{"Mouse Left"}, "Open"}, {{"Tab"}, "Map"}};
    if (!on_pad) {
        prompts.push_back(Prompt{{"Backspace"}, "Back"});
    }
    prompts.push_back(close_prompt(on_pad));
    float keys_top = draw_prompts(dl, prompts, lo, hi, s.t);

    const PortAutomapTowerArea *list;
    int count = port_automap_tower(&list);
    if (count == 0) {
        text(lo.x, lo.y + 20.0f * s.T, s.t, INK_DIM, "No game loaded.");
        end();
        return;
    }
    int visited[48] = {0};
    for (int i = 0; i < count; i++) {
        visited[list[i].area] = list[i].visited || list[i].here;
    }
    const char *unknown_area = st_names_message(0, 618); // MSG_AREA_UNKNOWN, the page's "???"
    const char *unknown_world = st_names_world(7);       // MSG_WORLD_UNKNOWN
    unknown_area = unknown_area != nullptr && unknown_area[0] ? unknown_area : "???";
    unknown_world = unknown_world != nullptr && unknown_world[0] ? unknown_world : "???";

    // the layout: two rows of four groups, the text as large as the longest name and the two numbers fit in a column;
    // in a small picture, where that would be under a pixel a pixel, two columns of four groups
    float top = lo.y + 20.0f * s.T, bottom = keys_top - s.note * 1.6f;
    float colw = (hi.x - lo.x) / 4.0f, half = (bottom - top) / 2.0f;
    float names_w = 0.0f;
    for (int i = 0; i < count; i++) {
        names_w = std::fmax(names_w, text_width(automap_area_name(list[i].area), 1.0f));
    }
    // (in the text's pixels: the explored number's and the kills' right edges, from the row's)
    const float num_w = text_width("100%", 1.0f), kills_r = 6.0f, explored_r = kills_r + text_width("Kills", 1.0f) + 9.0f;
    const float name_x = 14.0f, need = name_x + names_w + 5.0f + num_w + explored_r;
    bool two_columns = need > colw * 0.93f;
    colw = two_columns ? (hi.x - lo.x) / 2.0f : colw;
    float gap = std::fmin(26.0f * s.t, colw * 0.07f), t = s.t;
    if (need * t > colw - gap) {
        t = (colw - gap) / need;
    }
    // (eight rows and a heading in half the height; more room between them where there is)
    float rowh = std::floor(std::fmin(16.5f * t, (half - 24.0f * t) / 8.0f));
    float group_x[8], group_y[8];
    for (int g = 0; g < 8; g++) {
        group_x[g] = std::floor(lo.x + (float)(g % 4) * colw + gap * 0.5f);
        group_y[g] = std::floor(top + (float)(g / 4) * half);
    }
    if (two_columns) {
        int rows[8] = {0}, most = 0;
        for (int i = 0; i < count; i++) {
            rows[list[i].group]++;
        }
        for (int c = 0; c < 2; c++) {
            most = std::max(most, rows[c * 4] + rows[c * 4 + 1] + rows[c * 4 + 2] + rows[c * 4 + 3]);
        }
        rowh = std::floor(std::fmin(16.5f * t, (bottom - top - 4.0f * 24.0f * t) / (float)std::max(most, 1)));
        for (int g = 0; g < 8; g++) {
            group_x[g] = std::floor(lo.x + (float)(g / 4) * colw + gap * 0.5f);
            group_y[g] = g % 4 == 0 ? std::floor(top) : group_y[g - 1] + std::floor(24.0f * t) + (float)rows[g - 1] * rowh;
        }
    }
    std::vector<ImVec4> boxes(48, ImVec4(0, 0, 0, 0)); // each area's row: x0, y0, x1, y1
    int under = -1;
    ImVec2 mouse = ImGui::GetIO().MousePos;
    if (test_tower_point >= 0) {
        mouse = ImVec2(-1.0f, -1.0f); // (--automap-browse point:N: the area under the mouse, below)
    }
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < count; i++) {
            const PortAutomapTowerArea &a = list[i];
            int g = a.group, slot = 0;
            for (int k = 0; k < i; k++) {
                slot += list[k].group == g;
            }
            float x0 = group_x[g], y0 = group_y[g];
            float bx0 = x0, bx1 = std::floor(x0 + colw - gap);
            float by0 = y0 + std::floor(18.0f * t) + (float)slot * rowh, by1 = by0 + rowh;
            if (pass == 0) {
                boxes[a.area] = ImVec4(bx0, by0, bx1, by1);
                if ((mouse.x >= bx0 && mouse.x < bx1 && mouse.y >= by0 && mouse.y < by1) || test_tower_point == a.area) {
                    under = a.area;
                }
                if (slot == 0) {
                    // the group's heading: its world's name ("???" until one of its areas is visited), then the columns
                    bool known = port_automap.reveal || amap_tower_group_known(g, visited);
                    int world = amap_tower_groups[g].world;
                    const char *name = world < 0 ? tower_name : known ? st_names_world(world) : unknown_world;
                    heading(bx0, y0, t, bx1 - bx0, name != nullptr ? name : unknown_world);
                    text(bx1 - kills_r * t - text_width("Kills", t), y0, t, INK_DIM, "Kills");
                    text(bx1 - explored_r * t - text_width("Explored", t), y0, t, INK_DIM, "Explored");
                }
            }
        }
        if (pass == 0) {
            // the ways between areas, behind the rows: a curve from side to side; those of the area under the mouse
            // bright. Shown once either end has been visited (or with the reveal cheat)
            std::vector<uint8_t> drawn_pair(48 * 48, 0);
            for (int i = 0; i < count; i++) {
                const PortAutomapTowerArea &a = list[i];
                for (int k = 0; k < a.link_count; k++) {
                    int to = a.links[k];
                    if (to < 0 || to >= 48 || boxes[to].z == 0.0f) {
                        continue;
                    }
                    int one = std::min(a.area, to), two = std::max(a.area, to);
                    if (drawn_pair[one * 48 + two]) {
                        continue; // (each way once, whichever end lists it)
                    }
                    drawn_pair[one * 48 + two] = 1;
                    bool lit = under == a.area || under == to;
                    bool seen = port_automap.reveal || visited[a.area] || visited[to];
                    // (the ways to the tower's own group, its stairwell and shops, are many: shown for the area under
                    // the mouse only)
                    bool tower_way = amap_tower_groups[list[i].group].world < 0 ||
                                     amap_tower_groups[amap_tower_group_of(to)].world < 0;
                    if (!seen || (tower_way && !lit)) {
                        continue;
                    }
                    const ImVec4 &from = boxes[a.area], &b = boxes[to];
                    bool right = (b.x + b.z) * 0.5f >= (from.x + from.z) * 0.5f;
                    float ay = (from.y + from.w) * 0.5f, by = (b.y + b.w) * 0.5f;
                    ImVec2 pa(right ? from.z : from.x, ay), pb(right ? b.x : b.z, by);
                    if (std::fabs(from.x - b.x) < 1.0f) { // (the same column: a loop out on the right)
                        pa = ImVec2(from.z, ay);
                        pb = ImVec2(b.z, by);
                    }
                    float bend = std::fabs(from.x - b.x) < 1.0f ? 9.0f * t : std::fmax(26.0f * t, std::fabs(pb.x - pa.x) * 0.4f);
                    ImVec2 ca(pa.x + (right || std::fabs(from.x - b.x) < 1.0f ? bend : -bend), pa.y);
                    ImVec2 cb(pb.x + (std::fabs(from.x - b.x) < 1.0f ? bend : right ? -bend : bend), pb.y);
                    ImU32 c = lit ? col(255, 160, 48, 0.95f) : col(112, 140, 184, visited[a.area] && visited[to] ? 0.6f : 0.4f);
                    dl->AddBezierCubic(pa, ca, cb, pb, c, lit ? std::fmax(2.0f, 1.3f * t) : std::fmax(1.0f, 0.7f * t));
                }
            }
        }
    }
    // the rows
    for (int i = 0; i < count; i++) {
        const PortAutomapTowerArea &a = list[i];
        const ImVec4 &bx = boxes[a.area];
        bool known = tower_known(a);
        bool lit = under == a.area;
        bool linked = false;
        if (under >= 0) {
            for (int j = 0; j < count; j++) {
                if (list[j].area == under) {
                    for (int k = 0; k < list[j].link_count; k++) {
                        linked |= list[j].links[k] == a.area;
                    }
                }
            }
            for (int k = 0; k < a.link_count; k++) {
                linked |= a.links[k] == under;
            }
        }
        // the pause menu's lens: blue, orange for the player's own area and the one under the mouse; those it leads to
        // with an orange foot. A dark strip under the rows keeps the ways between them off the words
        dl->AddRectFilled(ImVec2(bx.x, bx.y + t), ImVec2(bx.z, bx.w), col(9, 13, 20, 0.88f));
        lens(ImVec2(bx.x, bx.y + rowh * 0.2f), ImVec2(bx.z, bx.w - std::fmax(1.0f, std::floor(t * 0.5f))),
             lit || a.here ? LENS_ORANGE : known ? LENS_BLUE : col(36, 44, 58), 10.0f * t, std::fmax(1.0f, std::floor(t * 0.5f + 0.5f)));
        if (linked) {
            float foot = std::fmax(1.0f, std::floor(t + 0.5f));
            dl->AddRectFilled(ImVec2(bx.x, bx.w - foot - 1.0f), ImVec2(bx.z, bx.w - 1.0f), col(255, 160, 48));
        }
        float ty = std::floor(bx.y + (rowh - 13.0f * t) * 0.5f);
        if (a.here) {
            // the player's arrow, pointing at his area
            PortAutomapPlayer here;
            std::memset(&here, 0, sizeof here);
            here.heading = -1.5707963f;
            View v;
            v.o = ImVec2(bx.x + 6.0f * t, ty + 6.5f * t);
            v.cx = v.cz = 0.0f;
            v.s = 1.0f;
            draw_player(dl, v, here, 5.0f * t);
        }
        const char *name = known ? automap_area_name(a.area) : unknown_area;
        char named[128];
        bool twin = false; // (the stairwell's three sections share one name: their numbers tell them apart)
        for (int j = 0; j < count && known; j++) {
            twin |= list[j].area != a.area && tower_known(list[j]) &&
                    std::strcmp(automap_area_name(list[j].area), name) == 0;
        }
        if (twin) {
            std::snprintf(named, sizeof named, "%s (%d)", name, a.area);
            name = named;
        }
        text(bx.x + name_x * t, ty, t, known ? INK : INK_DIM, name, lit || a.here ? EDGE_OUTLINE : EDGE_SHADOW);
        char pct[16];
        if (known && a.explored_pct >= 0) {
            std::snprintf(pct, sizeof pct, "%d%%", a.explored_pct);
        } else {
            std::snprintf(pct, sizeof pct, "%s", a.has_map ? "-" : "");
        }
        text(bx.z - explored_r * t - text_width(pct, t), ty, t, col(136, 208, 255), pct);
        if (known && a.kill_pct >= 0) {
            std::snprintf(pct, sizeof pct, "%d%%", a.kill_pct);
        } else {
            std::snprintf(pct, sizeof pct, "%s", a.kill_pct >= 0 ? "-" : "");
        }
        text(bx.z - kills_r * t - text_width(pct, t), ty, t, col(255, 136, 112), pct);
    }
    // the line at the bottom: the area under the mouse, where its ways lead; a click opens its map
    std::string line = "Point at an area to see its exits; click it to open its map.";
    if (under >= 0) {
        for (int i = 0; i < count; i++) {
            const PortAutomapTowerArea &a = list[i];
            if (a.area != under) {
                continue;
            }
            if (!tower_known(a)) {
                line = std::string(unknown_area) + ": not visited yet.";
                break;
            }
            line = std::string(automap_area_name(a.area)) + (a.has_map ? "" : " (no map)") + ": ";
            if (a.link_count == 0) {
                line += "no exits to other areas";
            }
            for (int k = 0; k < a.link_count; k++) {
                const PortAutomapTowerArea *to = nullptr;
                for (int j = 0; j < count; j++) {
                    to = list[j].area == a.links[k] ? &list[j] : to;
                }
                line += k == 0 ? "to " : ", ";
                line += to != nullptr && tower_known(*to) ? automap_area_name(a.links[k]) : unknown_area;
            }
            if (test_tower_point >= 0 && line != tower_logged) {
                tower_logged = line;
                port_log("[automap] tower: %s\n", line.c_str());
            }
            if (click) {
                open_from_tower(a.area);
                end();
                return;
            }
        }
    }
    // (many ways: on two lines, the rows' foot a little over them)
    float line_w = hi.x - lo.x, line_h = note_size(line.c_str(), s.note, line_w).y;
    note(lo.x, keys_top - line_h - s.note * 0.3f, s.note, under >= 0 ? col(222, 226, 226) : col(150, 156, 160), line.c_str(), line_w);
    end();
}

// ---- The full map -----------------------------------------------------------------------------------------------
void draw_full(const PortAutomapPlayer &own, ImVec2 g0, ImVec2 g1) {
    float gh = g1.y - g0.y;
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    ImGuiIO &io = ImGui::GetIO();
    // a click: the left button let go without dragging the map (holyland's)
    bool click = !test_hover && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[0] < 36.0f;
    if (tower_shown) {
        draw_tower(g0, g1, click);
        return;
    }
    // the area shown: the player's own, or the one browsed (seen from its way back)
    int browsing = port_automap_browsing();
    PortAutomapPlayer player = own;
    const PortAutomapPlan *shown = port_automap_plan();
    if (browsing >= 0) {
        port_automap_browse_focus(&player);
        shown = port_automap_browse_plan();
        shown_count = port_automap_browse_markers(&shown_list);
    } else {
        shown_count = port_automap_markers(&shown_list);
    }
    if (browsing != shown_browsed) {
        // another area: fitted again, at the level it is seen from
        shown_browsed = browsing;
        zoom = 1.0f;
        centred = false;
        view_level = browsing >= 0 ? 0 : test_level;
        view_level_set = false;
    }
    Sizes s = sizes_for(g1.x - g0.x, gh);
    ImVec2 lo, hi; // the room inside the window's border
    begin(dl, s.t);
    draw_window(dl, s, g0, g1, lo, hi);
    const PortAutomapPlan *p = player.has_map ? current_plan(shown, player, true) : nullptr;
    // the keys along the bottom, the legend's column on the right (its rule the F1 menu's), the map in the rest
    bool on_pad = player_menu::prompts_on_pad();
    log_prompts(on_pad, player_menu::pad_look_now());
    std::vector<Prompt> prompts;
    if (p != nullptr) {
        prompts.push_back(Prompt{{"Mouse Middle"}, "Zoom"});
        prompts.push_back(Prompt{{"Mouse Left"}, "Drag"});
        prompts.push_back(Prompt{{"Mouse Right"}, "Fit"});
        if (on_pad) {
            prompts.push_back(Prompt{{"Pad leftshoulder", "Pad rightshoulder"}, "Levels"});
        } else {
            prompts.push_back(Prompt{{"PageUp", "PageDown"}, "Levels"});
            prompts.push_back(Prompt{{"Home"}, "Yours"});
        }
    } else if (!on_pad && browsing >= 0) {
        prompts.push_back(Prompt{{"Home"}, "Your map"});
    }
    if (!on_pad) {
        if (p != nullptr || browsing >= 0) {
            prompts.push_back(Prompt{{"Backspace"}, "Back"});
        }
        prompts.push_back(Prompt{{"Tab"}, "The Tower"});
    }
    prompts.push_back(close_prompt(on_pad));
    float bottom = draw_prompts(dl, prompts, lo, hi, s.t) - 5.0f * s.t;
    float legend_w = std::floor(std::fmin(148.0f * s.t, (hi.x - lo.x) * 0.3f));
    float right = p != nullptr ? hi.x - legend_w - 12.0f * s.t : hi.x;
    if (p != nullptr) {
        float rule = std::floor(right + 5.0f * s.t);
        dl->AddRectFilled(ImVec2(rule, lo.y), ImVec2(rule + std::fmax(1.0f, std::floor(s.t * 0.5f)), bottom), STEEL);
    }
    // the title: the area's world as a heading, then its name under it ("FIRE WORLD" / "BURNING CAVERN"); the stairwell,
    // VOID and the shops are in no world: their name alone, as the heading. What sits under the title moves down
    float y = lo.y;
    if (player.world[0] != 0) {
        y += heading(lo.x, y, s.T, std::fmax(text_width(player.world, s.T), text_width(player.title, s.T)) + 8.0f * s.T,
                     player.world) + 1.0f * s.T;
        text(lo.x, y, s.T, INK, player.title);
        y += 13.0f * s.T;
    } else {
        y += heading(lo.x, y, s.T, text_width(player.title, s.T) + 8.0f * s.T, player.title) + 2.0f * s.T;
    }
    // under it, how deep the area lies in the tower (automap_area_depth): in the stairwell the player's own landing, a
    // browsed section its range; none for the shops
    int depth_lo, depth_hi;
    char depth[32] = "";
    if (automap_area_depth(player.area, browsing >= 0 ? NAN : player.y, &depth_lo, &depth_hi)) {
        if (depth_lo == depth_hi) {
            std::snprintf(depth, sizeof depth, "DEPTH %d", depth_lo);
        } else if (!depth_end_seen(p, player.area, depth_lo, depth_hi)) {
            std::snprintf(depth, sizeof depth, "DEPTH %d-?", depth_lo); // (its last floor not discovered yet)
        } else {
            std::snprintf(depth, sizeof depth, "DEPTH %d-%d", depth_lo, depth_hi);
        }
        text(lo.x, y, s.t, INK_DIM, depth);
    }
    // beside it: the level shown when it is not his own, or his own when it is the top or the bottom (no area
    // number: the title names the area, Back and Home say it is browsed)
    char level[96] = "";
    if (view_level != 0) {
        std::snprintf(level, sizeof level, "%d level%s %s %s%s (Home: yours)", std::abs(view_level),
                      std::abs(view_level) == 1 ? "" : "s", view_level > 0 ? "above" : "below",
                      browsing >= 0 ? "the way in" : "yours",
                      !view_level_last ? "" : view_level > 0 ? ", the top" : ", the bottom");
    } else if (view_level_end != 0) {
        std::snprintf(level, sizeof level, "yours is the %s level", view_level_end > 0 ? "top" : "bottom");
    }
    text(lo.x + (depth[0] != 0 ? text_width(depth, s.t) + 12.0f * s.t : 0.0f), y, s.t, INK_LIT, level);
    if (depth[0] != 0 || level[0] != 0) {
        y += 14.0f * s.t;
    }
    // the map browser: Back and Home
    if (browsing >= 0) {
        int hit = browse_buttons(dl, right, lo.y, s.t, io.MousePos, click);
        if (hit >= 0) {
            hit == 0 ? go_back() : go_home();
            end();
            return;
        }
    }
    // the stairwell's sections
    if (player.has_map && stairwell(player.area)) {
        int to = section_tabs(dl, ImVec2(lo.x, std::floor(y + 2.0f * s.t)), s.t, player.area, io.MousePos, click);
        if (to >= 0) {
            open_section(to);
            end();
            return;
        }
        y += (PLATE_H + 3.0f) * s.t;
    }
    if (p == nullptr) {
        text(lo.x, y + 12.0f * s.t, s.t, INK, player.has_map ? "No map of this area yet." : "No map in shops.");
        end();
        return;
    }

    // what has been drawn, with a little room, and the player (or the point a browsed area is shown from)
    float x0 = player.x, x1 = player.x, z0 = player.z, z1 = player.z;
    if (cache.x1 >= cache.x0 && browsing >= 0) { // (a browsed area: what has been seen of it, its focus may not be)
        x0 = x1 = p->x0 + cache.x0 * CELL;
        z0 = z1 = p->z0 + cache.z0 * CELL;
    }
    if (cache.x1 >= cache.x0) {
        x0 = std::fmin(x0, p->x0 + cache.x0 * CELL);
        x1 = std::fmax(x1, p->x0 + (cache.x1 + 1) * CELL);
        z0 = std::fmin(z0, p->z0 + cache.z0 * CELL);
        z1 = std::fmax(z1, p->z0 + (cache.z1 + 1) * CELL);
    }
    x0 -= 2048.0f;
    z0 -= 2048.0f;
    x1 += 2048.0f;
    z1 += 2048.0f;
    float area_x = lo.x, area_y = y + 2.0f * s.t, area_w = right - lo.x, area_h = bottom - area_y;
    // fitted, but no closer than a few corridors across
    float fit = std::fmin(std::fmin(area_w / (x1 - x0), area_h / (z1 - z0)), gh / 20000.0f);
    if (!centred) {
        centre_x = (x0 + x1) * 0.5f;
        centre_z = (z0 + z1) * 0.5f;
    }
    View v;
    v.o = ImVec2(area_x + area_w * 0.5f, area_y + area_h * 0.5f);
    v.cx = centre_x;
    v.cz = centre_z;
    v.s = fit * zoom;

    ImVec2 mouse = io.MousePos;
    bool inside = mouse.x >= area_x && mouse.x < area_x + area_w && mouse.y >= area_y && mouse.y < area_y + area_h;
    float wheel = io.MouseWheel;
    if (wheel != 0.0f && io.KeyShift) {
        view_level += wheel > 0.0f ? 1 : -1;
        view_level_set = false;
        wheel = 0.0f;
    }
    if (wheel != 0.0f) {
        ImVec2 zp = inside ? mouse : v.o;
        float wx = v.world_x(zp.x), wz = v.world_z(zp.y);
        wheel = wheel < -4.0f ? -4.0f : wheel > 4.0f ? 4.0f : wheel;
        zoom = zoom * std::pow(1.25f, wheel);
        zoom = zoom < 1.0f ? 1.0f : zoom > 40.0f ? 40.0f : zoom;
        v.s = fit * zoom;
        centre_x = wx - (zp.x - v.o.x) / v.s;
        centre_z = wz - (zp.y - v.o.y) / (v.s * ZSIGN);
        centred = true;
    }
    if (inside && ImGui::IsMouseDown(ImGuiMouseButton_Left) && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
        centre_x -= io.MouseDelta.x / v.s;
        centre_z -= io.MouseDelta.y / (v.s * ZSIGN);
        centred = true;
    }
    if (inside && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        zoom = 1.0f;
        centred = false;
        centre_x = (x0 + x1) * 0.5f;
        centre_z = (z0 + z1) * 0.5f;
        v.s = fit;
    }
    centre_x = centre_x < x0 ? x0 : centre_x > x1 ? x1 : centre_x;
    centre_z = centre_z < z0 ? z0 : centre_z > z1 ? z1 : centre_z;
    v.cx = centre_x;
    v.cz = centre_z;

    // the player's arrow: on his own area only
    bool arrow = browsing < 0;
    float arrow_size = std::fmax(std::fmax(9.0f, gh / 72.0f), std::fmin(gh / 45.0f, v.s * 1300.0f));
    ImVec2 c0(area_x, area_y), c1(area_x + area_w, area_y + area_h);
    dl->PushClipRect(c0, c1, true);
    draw_cells(dl, p, v, c0, c1, 1.0f, std::fmax(10.0f, std::fmin(20.0f, v.s * CELL * 0.8f)));
    float r = std::fmax(8.0f, v.s * 900.0f);
    r = r > gh / 40.0f ? gh / 40.0f : r;
    float reach = std::fmax(12.0f, r * 1.4f);
    r = std::fmax(r, gh / 135.0f); // (8 at 1080 lines: no smaller in a larger picture, as the text)
    draw_markers(dl, p, v, c0, c1, true, r, s.t, v.at(player.x, player.z), arrow ? arrow_size : 0.0f);
    if (arrow) {
        draw_player(dl, v, player, arrow_size);
    }
    dl->PopClipRect();
    if (cache.x1 < cache.x0) {
        // a browsed area the player has not seen anything of yet (the fog: all of it with the reveal cheat)
        text(area_x, area_y + 6.0f * s.t, s.t, INK, "Not explored yet.");
    }
    draw_legend(dl, p, ImVec2(hi.x - legend_w, lo.y), ImVec2(hi.x, bottom), s);
    if (test_hover) {
        // the mouse on the point, or on the marker asked for
        if (test_hover_kind >= 0) {
            int nth = test_hover_nth;
            for (int i = 0; i < shown_count; i++) {
                if (shown_list[i].kind == test_hover_kind && nth-- == 0) {
                    mouse = v.at(shown_list[i].x, shown_list[i].z);
                    inside = true;
                    break;
                }
            }
        } else {
            mouse = v.at(test_hover_x, test_hover_z);
            inside = true;
        }
    }
    if (inside) {
        draw_hover(dl, v, p, mouse, ImVec2(lo.x, lo.y), ImVec2(hi.x, hi.y), s, reach);
    }
    end();
    if (click && inside) {
        int bi = pick_marker(v, mouse, reach);
        if (bi >= 0) {
            browse_way(shown_list[bi]);
        }
    }
}

} // namespace

// ---- For menu.cpp -----------------------------------------------------------------------------------------------
bool automap_view_visible() {
    if (!port_automap.enabled) {
        return false;
    }
    if (port_automap_full_open()) {
        return true;
    }
    PortAutomapPlayer player;
    port_automap_player(&player);
    return port_automap.minimap && !port_cheat_hud_hidden() && player.in_play && player.has_map &&
           port_automap_plan() != nullptr;
}

void automap_view_set_test_level(int level) {
    test_level = level;
}

bool automap_view_set_test_hover(const char *what) {
    static const char *kinds[PORT_AUTOMAP_MARK_KINDS] = {"door", "locked", "exit", "save", "healing", "message", "item",
                                                         "person", "creature", "secret", "hazard", "keyslot",
                                                         "mechanism"};
    char name[32];
    int nth = 0;
    if (std::sscanf(what, "%f,%f", &test_hover_x, &test_hover_z) == 2) {
        test_hover = true;
        test_hover_kind = -1;
        return true;
    }
    std::snprintf(name, sizeof name, "%s", what);
    if (char *colon = std::strchr(name, ':')) {
        *colon = 0;
        nth = std::atoi(colon + 1);
    }
    for (int k = 0; k < PORT_AUTOMAP_MARK_KINDS; k++) {
        if (std::strcmp(name, kinds[k]) == 0) {
            test_hover = true;
            test_hover_kind = k;
            test_hover_nth = nth;
            return true;
        }
    }
    return false;
}

bool automap_view_event(const SDL_Event *e) {
    if (!port_automap_full_open()) {
        return false;
    }
    // the save, load and teleport keys: the map closes, then they act (the owner's call)
    for (int action : {PORT_ACT_SAVE, PORT_ACT_LOAD, PORT_ACT_TELEPORT_NEXT, PORT_ACT_TELEPORT}) {
        if (port_controls_event_is(e, action)) {
            port_automap_set_full_open(0);
            return false;
        }
    }
    if (port_controls_event_is(e, PORT_ACT_FULLSCREEN)) {
        return false; // (port/platform/controls.c's)
    }
    if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) {
        switch (e->key.scancode) {
        case SDL_SCANCODE_PAGEUP:
        case SDL_SCANCODE_PAGEDOWN:
            view_level += e->key.scancode == SDL_SCANCODE_PAGEUP ? 1 : -1;
            view_level_set = false;
            return true;
        case SDL_SCANCODE_HOME: // the player's own map, at his own level
            go_home();
            return true;
        case SDL_SCANCODE_BACKSPACE: // the map browser: the area shown before; from the player's own map, out
            if (tower_shown || port_automap_browsing() >= 0) {
                go_back();
            } else {
                port_automap_set_full_open(0);
            }
            return true;
        case SDL_SCANCODE_TAB: // the Tower view
            tower_shown = !tower_shown;
            return true;
        default:
            break;
        }
    }
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
        (e->gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || e->gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) {
        view_level += e->gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER ? 1 : -1;
        view_level_set = false;
        return true;
    }
    if (port_controls_event_is(e, PORT_ACT_MAP) || port_controls_event_is(e, PORT_ACT_CANCEL) ||
        (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.scancode == SDL_SCANCODE_ESCAPE) ||
        (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && port_controls_menu_button(e->gbutton.button) == SDL_GAMEPAD_BUTTON_EAST)) {
        port_automap_set_full_open(0);
        return true;
    }
    switch (e->type) {
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return false; // (the controls see it let go; ImGui has it too, from menu_event)
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return true;
    default:
        return false;
    }
}

// the full map opens: fitted, at the player's level (or --automap-level's), on his own area
static void full_opened() {
    zoom = 1.0f;
    centred = false;
    view_level = test_level;
    view_level_set = false;
    tower_shown = false;
    from_tower = false;
    shown_browsed = -1;
    port_automap_browse_home();
    full_was_open = true;
}

void automap_view_shot_opened(bool tower) {
    full_opened();
    tower_shown = tower;
    test_browse_steps();
}

void automap_view_shot_log() {
    int lit = 0, greyed = 0;
    for (size_t cell = 0; cell < cache.colours.size(); cell++) {
        if (cache.colours[cell] != 0) {
            (cache.level[cell] ? lit : greyed)++;
        }
    }
    port_log("[automap] view: %d cells drawn, %d lit, %d greyed (area %d)\n", lit + greyed, lit, greyed, cache.area);
}

bool automap_view_set_test_browse(const char *steps) {
    std::string spec = steps;
    size_t at = 0;
    test_browse.clear();
    while (at <= spec.size()) {
        size_t end = spec.find(',', at);
        test_browse.push_back(spec.substr(at, end == std::string::npos ? std::string::npos : end - at));
        if (end == std::string::npos) {
            break;
        }
        at = end + 1;
    }
    return !test_browse.empty();
}

void automap_view_draw(float w, float h) {
    bool full = port_automap_full_open();
    if (full != full_was_open) {
        if (full) {
            full_opened();
        }
        full_was_open = full;
    }
    if (!port_automap.enabled) {
        return;
    }
    PortAutomapPlayer player;
    port_automap_player(&player);
    ImVec2 g0(0.0f, 0.0f), g1(w, h);
    if (full) {
        draw_full(player, g0, g1);
    } else if (port_automap.minimap && player.in_play && player.has_map && !port_cinematic_flying()) {
        draw_minimap(player, g0, g1);
    }
}
