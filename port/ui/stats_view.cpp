// The extended stats' panels (port/include/port/stats.h, docs/STATS.md): beside the game's item screens, what the
// game keeps from you about the item in focus.
//
// - Compare: the item in focus against what is worn in its slot, as the figures would be with it on (the model,
//   port/stats/stats_model.c, the game's own formulas: max HP and MP, the three attacks, the element attacks the
//   damage code uses, the defences, the weight against the limit, the attributes that change).
// - Special: what the item does that no screen shows (regeneration, double damage, drain, light, seal, its element
//   and what that element does from this slot, the shield's figures that count only while raised), its durability
//   and repair price; a ring's magics (the spells it lets you equip, with the spell card's figures). Our own
//   words; the game's names (items, attributes, elements) come off the disc at run time (port/include/port/names.h).
//
// - Pick-up card (in play): only what the held item itself gives, its non-zero figures; a consumable the game's own
//   description and its measured duration.
//
// Look: the game's own menu font and window frame, read off the disc and out of VRAM at run time ("the game's look"
// below, docs/STATS.md "The look"); the ImGui look if the font cannot be read.
//
// Placement: in a picture wider than 4:3 the panels sit in the side margins beside the 4:3 page (Compare right,
// Special left; stats_side puts both on one side). In 4:3 the Stats key (I, Controls tab) shows them over the page's
// right part. Read only: the game side (game/st_stats.c) copies what is needed at the vblank.
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h" // (FindWindowByName: one panel under the other)

#include "stats_view.h"

extern "C" {
#include <port/names.h>
#include <port/stats.h>
#include "../stats/stats_model.h"
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
extern unsigned int port_vblank_count;
int port_two_handed_note_enabled(void);
extern unsigned short vram_store[1024 * 512]; // (port/render/vram_store.h: the game's VRAM as it stands)
void render_window_picture(int win_w, int win_h, double *left, double *top, double *width, double *height);
}

namespace {

ImU32 col(int r, int g, int b, float a = 1.0f) {
    return IM_COL32(r, g, b, (int)(a * 255.0f));
}

// the automap's labels' look (port/ui/automap_view.cpp)
const ImVec4 c_text(240 / 255.0f, 230 / 255.0f, 210 / 255.0f, 1.0f);
const ImVec4 c_dim(170 / 255.0f, 160 / 255.0f, 140 / 255.0f, 1.0f);
const ImVec4 c_title(0.95f, 0.8f, 0.45f, 1.0f);
const ImVec4 c_good(0.55f, 0.85f, 0.55f, 1.0f);
const ImVec4 c_bad(0.95f, 0.45f, 0.4f, 1.0f);

// the panels' inks: the text, labels, titles, better and worse
enum Ink { I_TEXT, I_DIM, I_TITLE, I_GOOD, I_BAD, I_COUNT };
const ImVec4 *const ink_colour[I_COUNT] = {&c_text, &c_dim, &c_title, &c_good, &c_bad};

// ---- the game's look: its menu font and window tiles, read at run time (nothing of the game's in the repo) ---------
// The font is STAT.T member 0's picture (port/platform/names.c), drawn the way the game draws text: each texel times
// the tint / 128. The tints are the game's menu text colours (decomp src/game/ui: the font's own colour at 128, the
// neutral grey style 96, the cursor's orange) and a muted green and red for better and worse. The frame is
// ui_draw_window's (decomp src/game/ui/ui_draw.c): 16x16 tiles of the menu page at VRAM 576,256 (v 144), CLUT
// 544,504, half see-through, over a darkening wash.
const int ink_tint[I_COUNT][3] = {
    {128, 128, 128}, // values: the font's own pale colour
    {96, 96, 96},    // labels: the game's neutral grey text style
    {124, 64, 0},    // titles: the menu cursor's orange
    {72, 112, 72},   // better: a muted green
    {120, 58, 52},   // worse: the game's reddish text style, a little brighter
};

struct Look {
    ImGuiContext *context = nullptr; // (the fonts belong to the context's atlas)
    bool tried = false;
    ImFont *font[I_COUNT] = {};
    ImFont *shadow = nullptr; // the font's texels in black (stats_look_font: the minimap's area name's outline)
    ImFontAtlasRectId tiles = ImFontAtlasRectId_Invalid; // 8 tiles (u 80..207) side by side, 128 x 16
    ImTextureData *tiles_texture = nullptr;              // the atlas texture they were written into
    int tiles_texture_id = 0;
    unsigned int tiles_hash = 0;
    bool tiles_ok = false;
    ImU32 body = 0; // the window's body: the middle tile's (u 96) texel, its colour and its alpha (half-transparent)
    bool on = false;        // this frame's panels in the game's look
    bool over_page = false; // they lie over the 4:3 page (no side margins): a darker wash, the page's text under it
    float s = 1.0f;  // screen pixels per game pixel
} look;

int game_char(ImWchar c) {
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : (int)c; // (the font has capitals only, like the game's menus)
}

bool font_glyph(ImWchar c, unsigned short *px, int *w, int *h) {
    return c > ' ' && c < 127 && st_names_font_glyph(0, game_char(c), px, w, h) == 0;
}

bool font_src_init(ImFontAtlas *, ImFontConfig *) {
    return true;
}

void font_src_destroy(ImFontAtlas *, ImFontConfig *) {
}

bool font_contains(ImFontAtlas *, ImFontConfig *, ImWchar c) {
    unsigned short px[12 * 12];
    int w, h;
    return c == ' ' || font_glyph(c, px, &w, &h);
}

// a line is 14 game pixels: the 12-pixel cell and a pixel above and below (wrapped lines get the same gap)
const float line_px = 14.0f;

bool font_baked_init(ImFontAtlas *, ImFontConfig *, ImFontBaked *baked, void *) {
    baked->Ascent = baked->Size;
    baked->Descent = 0.0f;
    return true;
}

// the glyph at its own size in the atlas, its quad scaled: drawn with nearest sampling it stays sharp
bool font_load_glyph(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, void *, ImWchar c, ImFontGlyph *out,
                     float *advance) {
    float k = baked->Size / line_px;
    unsigned short px[12 * 12];
    int w = 6, h = 12;
    if (c != ' ' && !font_glyph(c, px, &w, &h)) {
        return false;
    }
    if (advance != nullptr) {
        *advance = (float)w * k;
        return true;
    }
    out->Codepoint = c;
    out->AdvanceX = (float)w * k;
    if (c == ' ') {
        return true;
    }
    ImFontAtlasRectId id = ImFontAtlasPackAddRect(atlas, w, h);
    if (id == ImFontAtlasRectId_Invalid) {
        return false;
    }
    ImTextureRect *r = ImFontAtlasPackGetRect(atlas, id);
    const int *tint = (const int *)src->FontLoaderData;
    unsigned char rgba[12 * 12 * 4];
    for (int i = 0; i < w * h; i++) {
        unsigned int t = px[i];
        int rgb[3] = {(int)(t & 31) << 3, (int)(t >> 5 & 31) << 3, (int)(t >> 10 & 31) << 3};
        for (int j = 0; j < 3; j++) {
            rgba[i * 4 + j] = (unsigned char)std::min(255, rgb[j] * tint[j] / 128);
        }
        rgba[i * 4 + 3] = t != 0 ? 255 : 0;
    }
    out->X0 = 0.0f;
    out->Y0 = k;
    out->X1 = (float)w * k;
    out->Y1 = (float)(h + 1) * k;
    out->Visible = true;
    out->Colored = true;
    out->PackId = id;
    ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, out, r, rgba, ImTextureFormat_RGBA32, w * 4);
    return true;
}

// the window tiles, copied into the atlas when they are in VRAM and changed (they stay when they are not)
void look_tiles(ImFontAtlas *atlas) {
    ImFontAtlasRect r;
    ImTextureData *tex = atlas->TexData;
    if (look.tiles == ImFontAtlasRectId_Invalid || !atlas->GetCustomRect(look.tiles, &r) || tex == nullptr ||
        tex->Pixels == nullptr || tex->Format != ImTextureFormat_RGBA32) {
        look.tiles_ok = false;
        return;
    }
    const unsigned short *clut = &vram_store[504 * 1024 + 544];
    unsigned int hash = 2166136261u;
    int colours = 0;
    for (int i = 0; i < 16; i++) {
        hash = (hash ^ clut[i]) * 16777619u;
        colours += clut[i] != 0;
    }
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 32; x++) {
            hash = (hash ^ vram_store[(400 + y) * 1024 + 596 + x]) * 16777619u;
        }
    }
    if (hash == look.tiles_hash && tex == look.tiles_texture && tex->UniqueID == look.tiles_texture_id) {
        return;
    }
    // the middle tile (u 96) must be there: no colours or no texels is a page not loaded (keep what was copied)
    int middle = 0;
    for (int y = 0; y < 16; y++) {
        for (int x = 4; x < 8; x++) {
            middle += vram_store[(400 + y) * 1024 + 596 + x] != 0;
        }
    }
    if (colours < 2 || middle == 0) {
        if (tex != look.tiles_texture || tex->UniqueID != look.tiles_texture_id) {
            look.tiles_ok = false; // (a new atlas texture without them)
        }
        return;
    }
    for (int y = 0; y < 16; y++) {
        unsigned char *o = (unsigned char *)tex->GetPixelsAt(r.x, r.y + y);
        for (int x = 0; x < 128; x++) {
            unsigned int word = vram_store[(400 + y) * 1024 + 596 + x / 4];
            unsigned int c = clut[(word >> ((x & 3) * 4)) & 15];
            o[x * 4 + 0] = (unsigned char)((c & 31) << 3);
            o[x * 4 + 1] = (unsigned char)((c >> 5 & 31) << 3);
            o[x * 4 + 2] = (unsigned char)((c >> 10 & 31) << 3);
            o[x * 4 + 3] = c == 0 ? 0 : (c & 0x8000) ? 128 : 255; // (semi-transparent texels: half)
        }
    }
    {
        const unsigned char *m = (const unsigned char *)tex->GetPixelsAt(r.x + 16 + 8, r.y + 8);
        look.body = IM_COL32(m[0], m[1], m[2], m[3]);
    }
    ImFontAtlasTextureBlockQueueUpload(atlas, tex, r.x, r.y, r.w, r.h);
    look.tiles_hash = hash;
    look.tiles_texture = tex;
    look.tiles_texture_id = tex->UniqueID;
    look.tiles_ok = true;
}

// before NewFrame (the atlas is locked in a frame): the fonts once the disc's font is readable, the tiles
void look_setup() {
    ImGuiContext *context = ImGui::GetCurrentContext();
    if (context != look.context) {
        look = Look();
        look.context = context;
    }
    if (context == nullptr) {
        return;
    }
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    if (!look.tried) {
        unsigned short px[12 * 12];
        int w, h;
        if (!font_glyph('A', px, &w, &h)) {
            return; // (the disc's names not read yet)
        }
        look.tried = true;
        static ImFontLoader loader;
        loader.Name = "shadow tower font";
        loader.FontSrcInit = font_src_init;
        loader.FontSrcDestroy = font_src_destroy;
        loader.FontSrcContainsGlyph = font_contains;
        loader.FontBakedInit = font_baked_init;
        loader.FontBakedLoadGlyph = font_load_glyph;
        for (int i = 0; i < I_COUNT; i++) {
            ImFontConfig cfg;
            cfg.FontLoader = &loader;
            cfg.FontLoaderData = (void *)ink_tint[i];
            cfg.SizePixels = line_px;
            std::snprintf(cfg.Name, sizeof cfg.Name, "game font %d", i);
            look.font[i] = atlas->AddFont(&cfg);
        }
        static const int black[3] = {0, 0, 0};
        ImFontConfig cfg;
        cfg.FontLoader = &loader;
        cfg.FontLoaderData = (void *)black;
        cfg.SizePixels = line_px;
        std::snprintf(cfg.Name, sizeof cfg.Name, "game font shadow");
        look.shadow = atlas->AddFont(&cfg);
        look.tiles = atlas->AddCustomRect(128, 16);
    }
    look_tiles(atlas);
}

// the panels' type size in screen pixels
float look_size() {
    const ImGuiStyle &st = ImGui::GetStyle();
    return line_px * look.s / (st.FontScaleMain * st.FontScaleDpi);
}

// ui_draw_panel's box (a blue-grey border at half strength, the inside darkened; the game subtracts, we darken)
void draw_box(ImDrawList *dl, ImVec2 a, ImVec2 size, int inside_alpha) {
    dl->AddRectFilled(a, ImVec2(a.x + size.x, a.y + size.y), IM_COL32(80, 80, 96, 128));
    float b = 2.0f * look.s;
    dl->AddRectFilled(ImVec2(a.x + b, a.y + b * 0.5f), ImVec2(a.x + size.x - b, a.y + size.y - b * 0.5f),
                      IM_COL32(0, 0, 0, inside_alpha));
}

// a window frame at a, size about whole tiles of t pixels (each tile stretched a little to fill it exactly): a black
// wash of `wash` (0: none), then the tiles as ui_draw_window lays them, the middle ones too when `middle`; all at
// `alpha`. `edge_only`: of the outer ring's tiles only their outer quarter (the frame's lines: every texel of the tiles
// is the window's half-transparent body, the lines are the outer 4 of 16), nothing inside it. Also the status timers'
// box's and the minimap's lines (port/ui/status_view.cpp, stats_look_box and stats_look_border)
void draw_frame_tiles(ImDrawList *dl, ImVec2 a, ImVec2 size, float t, float alpha, int wash, bool middle,
                      bool edge_only) {
    int cols = std::max(2, (int)(size.x / t + 0.5f)), rows = std::max(4, (int)(size.y / t + 0.5f));
    if (wash > 0) {
        dl->AddRectFilled(a, ImVec2(a.x + size.x, a.y + size.y), IM_COL32(0, 0, 0, (int)((float)wash * alpha)));
    }
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    ImFontAtlasRect r;
    if (!look.tiles_ok || !atlas->GetCustomRect(look.tiles, &r)) {
        // (no tiles) ui_draw_panel's border at half strength
        dl->AddRect(a, ImVec2(a.x + size.x, a.y + size.y), IM_COL32(80, 80, 96, (int)(200.0f * alpha)), 0.0f, 0,
                    std::max(1.0f, t * 0.125f));
        return;
    }
    float tw = size.x / (float)cols, th = size.y / (float)rows;
    ImU32 tint = IM_COL32(255, 255, 255, (int)(255.0f * alpha));
    // the part sx0..sx1, sy0..sy1 (texels 0..16 of the cell as drawn, after the flips) of tile u in cell cx, cy
    auto part = [&](int u, int cx, int cy, int flip, float sx0, float sy0, float sx1, float sy1) {
        float du = (r.uv1.x - r.uv0.x) / 8.0f, dv = r.uv1.y - r.uv0.y;
        float u0 = r.uv0.x + du * (float)((u - 80) / 16);
        float tx0 = (flip & 1) ? 16.0f - sx0 : sx0, tx1 = (flip & 1) ? 16.0f - sx1 : sx1;
        float ty0 = (flip & 2) ? 16.0f - sy0 : sy0, ty1 = (flip & 2) ? 16.0f - sy1 : sy1;
        ImVec2 p(a.x + (float)cx * tw, a.y + (float)cy * th);
        dl->AddImage(atlas->TexRef, ImVec2(p.x + tw * sx0 / 16.0f, p.y + th * sy0 / 16.0f),
                     ImVec2(p.x + tw * sx1 / 16.0f, p.y + th * sy1 / 16.0f),
                     ImVec2(u0 + du * tx0 / 16.0f, r.uv0.y + dv * ty0 / 16.0f),
                     ImVec2(u0 + du * tx1 / 16.0f, r.uv0.y + dv * ty1 / 16.0f), tint);
    };
    auto tile = [&](int u, int cx, int cy, int flip) {
        if (!edge_only) {
            part(u, cx, cy, flip, 0.0f, 0.0f, 16.0f, 16.0f);
            return;
        }
        // the outer 4 texels on the sides the cell touches; a corner's two strips without overlapping (half-transparent)
        const float E = 4.0f;
        bool top = cy == 0, bottom = cy == rows - 1;
        float y0 = top ? E : 0.0f, y1 = bottom ? 16.0f - E : 16.0f;
        if (top) {
            part(u, cx, cy, flip, 0.0f, 0.0f, 16.0f, E);
        }
        if (bottom) {
            part(u, cx, cy, flip, 0.0f, 16.0f - E, 16.0f, 16.0f);
        }
        if (cx == 0) {
            part(u, cx, cy, flip, 0.0f, y0, E, y1);
        }
        if (cx == cols - 1) {
            part(u, cx, cy, flip, 16.0f - E, y0, 16.0f, y1);
        }
    };
    const int H = 1, V = 2;
    tile(144, 0, 0, 0);
    tile(144, 0, rows - 1, V);
    tile(176, cols - 1, 0, 0);
    tile(176, cols - 1, rows - 1, V);
    tile(112, 0, 1, 0);
    tile(112, 0, rows - 2, V);
    tile(80, cols - 1, 1, 0);
    tile(80, cols - 1, rows - 2, V);
    for (int y = 2; y < rows - 2; y++) {
        tile(192, 0, y, H);
        tile(192, cols - 1, y, 0);
    }
    for (int x = 1; x < cols - 1; x++) {
        tile(160, x, 0, 0);
        tile(160, x, rows - 1, V);
        tile(128, x, 1, 0);
        tile(128, x, rows - 2, V);
        for (int y = 2; y < rows - 2 && middle; y++) {
            tile(96, x, y, 0);
        }
    }
}

// a window frame at a, size in whole tiles (16 game pixels)
void draw_frame(ImDrawList *dl, ImVec2 a, ImVec2 size) {
    float t = 16.0f * look.s;
    if (!look.tiles_ok || (int)(size.x / t + 0.5f) < 2 || (int)(size.y / t + 0.5f) < 4) {
        // the game subtracts 48 from what is behind; the menus draw only blended, so a black film of that strength
        dl->AddRectFilled(a, ImVec2(a.x + size.x, a.y + size.y), IM_COL32(0, 0, 0, look.over_page ? 176 : 72));
        draw_box(dl, a, size, 150); // (no tiles)
        return;
    }
    draw_frame_tiles(dl, a, size, t, 1.0f, look.over_page ? 176 : 72, true, false);
}

// a window's height in whole tiles (at least 4: the frame's corners and bevels)
void tiles_constraint(ImGuiSizeCallbackData *d) {
    float t = *(const float *)d->UserData;
    d->DesiredSize.y = std::max(4.0f, std::ceil(d->DesiredSize.y / t - 0.01f)) * t;
}

void sampler(bool nearest) {
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
    ImDrawCallback cb = nearest ? pio.DrawCallback_SetSamplerNearest : pio.DrawCallback_SetSamplerLinear;
    if (cb != nullptr) {
        ImGui::GetWindowDrawList()->AddCallback(cb, nullptr);
    }
}

// after Begin: the frame under the window's content (the window's size is known by now), the font; a hover note
// gets the game's small box, nearly opaque (it lies over a panel's text)
void look_window_begin(bool note = false) {
    sampler(true);
    if (note) {
        draw_box(ImGui::GetWindowDrawList(), ImGui::GetWindowPos(), ImGui::GetWindowSize(), 230);
    } else {
        draw_frame(ImGui::GetWindowDrawList(), ImGui::GetWindowPos(), ImGui::GetWindowSize());
    }
    ImGui::PushFont(look.font[I_TEXT], look_size());
}

void look_window_end() {
    ImGui::PopFont();
    sampler(false);
}

void push_ink(Ink i) {
    if (look.on) {
        ImGui::PushFont(look.font[i], 0.0f);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, *ink_colour[i]);
    }
}

void pop_ink() {
    if (look.on) {
        ImGui::PopFont();
    } else {
        ImGui::PopStyleColor();
    }
}

void ink_text(Ink i, const char *format, ...) __attribute__((format(printf, 2, 3)));
void ink_text(Ink i, const char *format, ...) {
    char buf[256];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    push_ink(i);
    ImGui::TextUnformatted(buf);
    pop_ink();
}

PortStatsGame game; // (big: kept here, not on the stack)
bool drawn_last;    // stats_view_drawn
StatsItem items[STATS_ITEMS];

// --stats-shot
std::vector<unsigned int> shot_vblanks;
size_t shot_next;
char shot_name[64];

// --stats-log: the panel's lines, logged when they change
std::string logged;
std::vector<std::string> log_lines;

void log_line(const char *format, ...) __attribute__((format(printf, 1, 2)));
void log_line(const char *format, ...) {
    if (!port_stats_logging()) {
        return;
    }
    char buf[256];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    log_lines.push_back(buf);
}

// ---- the game's names (off the disc) and our labels -------------------------------------------------------------
const char *attribute_short(int i) { // STR .. SOL (STAT.T member 1, 202..215)
    const char *s = st_names_message(1, 202 + i);
    static const char *const fallback[14] = {"STR", "SPD", "DEF", "BAL", "SLA", "SMH", "PIR",
                                             "SPR", "FOC", "HAM", "PUR", "PAR", "MEL", "SOL"};
    return s != nullptr && s[0] != 0 ? s : fallback[i];
}

const char *element_name(int e) { // FIRE .. DARK (member 0, 26..31)
    const char *s = st_names_message(0, 26 + e);
    static const char *const fallback[6] = {"Fire", "Cold", "Poison", "Acid", "Holy", "Dark"};
    return s != nullptr && s[0] != 0 ? s : fallback[e];
}

// a spell's name as the equip screen shows it (STAT.T member 0, MSG_MAGIC_NAMES 916 + magic_name_messages[kind])
const char *spell_name(int kind) {
    static const int message[18] = {0, 1, -1, 2, 3, -1, 4, 5, -1, 6, 7, -1, 8, 9, -1, 10, 11, -1};
    const char *s = kind >= 0 && kind < 18 && message[kind] >= 0 ? st_names_message(0, 916 + message[kind]) : nullptr;
    return s != nullptr && s[0] != 0 ? s : "?";
}

const char *item_name(int id) {
    const char *s = id >= 0 && id < STATS_ITEMS ? st_names_item(id) : nullptr;
    return s != nullptr ? s : "?";
}

std::string weight_text(unsigned int w) {
    unsigned int whole, tenths;
    stats_weight_shown(w, &whole, &tenths);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%u.%u", whole, tenths);
    return buf;
}

// Regeneration as points a second: the game gives 1 point on each tick the interval divides (player_update), so
// 20 / interval a second. The interval is 100 / the bonus sum, whole ticks, so past a sum of 50 it stays at 1 tick.
std::string regen_rate(int interval) {
    char buf[64];
    double r = (double)STATS_TICKS_PER_SECOND / interval;
    if (r == (int)r) {
        std::snprintf(buf, sizeof buf, "%d a second", (int)r);
    } else {
        std::snprintf(buf, sizeof buf, "%.1f a second", r);
    }
    if (interval == 1) {
        std::strncat(buf, " (the most)", sizeof buf - std::strlen(buf) - 1);
    }
    return buf;
}

std::string seconds(double ticks) {
    char buf[32];
    double s = ticks / STATS_TICKS_PER_SECOND;
    std::snprintf(buf, sizeof buf, s < 10.0 ? "%.1f s" : "%.0f s", s);
    return buf;
}

// ---- the model's input from the snapshot ------------------------------------------------------------------------
void load_items() {
    for (int i = 0; i < STATS_ITEMS; i++) {
        StatsItem &it = items[i];
        std::memcpy(it.attributes, game.items[i].attributes, 14);
        std::memcpy(it.kind, game.items[i].kind, 3);
        std::memcpy(it.amount, game.items[i].amount, 3);
        it.weight = game.items[i].weight;
        it.category = game.items[i].category;
        it.max_durability = game.items[i].max_durability;
        it.durability = game.items[i].durability;
        it.price = game.items[i].price;
        it.repair_price = game.items[i].repair_price;
    }
}

void input_from(StatsInput &in, const uint16_t *equipment) {
    std::memset(&in, 0, sizeof in);
    in.items = items;
    std::memcpy(in.equipment, equipment, sizeof in.equipment);
    std::memcpy(in.base_attributes, game.base_attributes, sizeof in.base_attributes);
    in.status_flags = game.status_flags;
    std::memcpy(in.spell_element_damage, game.spell_element_damage, sizeof in.spell_element_damage);
    std::memcpy(in.prev_weapon_element_attack, game.weapon_element_attack, sizeof in.prev_weapon_element_attack);
    in.prev_shield_element_defence = game.shield_element_defence;
}

// a swing's element level for element e, as the game means it (each element its own, what fix_weapon_element
// makes it; the owner's call: the panels show the intended effect, the fix switch or not, docs/STATS.md)
int element_attack(const StatsDerived &s, int e) {
    return s.truth.weapon_element_attack[e];
}

bool is_equipment(int category) {
    return stats_slot_for_category(category) >= 0;
}

// the equip screen's slot list rows (menu_equip_draw_slots) -> equipment slots
const int row_slot[15] = {8, 9, 2, 10, 3, 4, 16, 17, 1, 14, 7, 0, 6, 13, 12};

// the quick items' slots in player_update's order (quick item 1 .. 5)
const int quick_slot[5] = {5, 19, 11, 20, 18};

// a slot's name as the equip screen's slot list names it (STAT.T member 0, 900 + row: "R HAND"); the quick items,
// which that list does not show, "QUICK 1" .. "QUICK 5"
std::string slot_name(int s) {
    for (int r = 0; r < 15; r++) {
        if (row_slot[r] == s) {
            const char *m = st_names_message(0, 900 + r);
            if (m != nullptr && m[0] != 0) {
                return m;
            }
            static const char *const fallback[15] = {"HELMET", "ARMOR",  "GLOVES", "BOOTS",  "R HAND",
                                                     "R RESR", "L HAND", "L RESR", "R BRAC", "L BRAC",
                                                     "AMULET", "R RING", "R MAG",  "L RING", "L MAG"};
            return fallback[r];
        }
    }
    for (int q = 0; q < 5; q++) {
        if (quick_slot[q] == s) {
            return "QUICK " + std::to_string(q + 1);
        }
    }
    return "?";
}

// the slots an item is worn in. The slots hold item ids and the inventory a count per id (inventory.counts), so the
// copies of one item are one entry everywhere (one row in a list, one durability in its record): "which copy" does
// not exist in the game's data, only how many of the id are in slots. Not the magic slots (they hold spells) nor
// the gloves' mirror (set with the gloves)
int worn_slots(int item, int out[STATS_SLOTS]) {
    int n = 0;
    for (int s = 0; s < STATS_SLOTS && item >= 0; s++) {
        if (s != STATS_SLOT_RIGHT_MAGIC && s != STATS_SLOT_LEFT_MAGIC && s != STATS_SLOT_GLOVES_MIRROR &&
            game.equipment[s] == (uint16_t)item) {
            out[n++] = s;
        }
    }
    return n;
}

// ---- what is in focus -------------------------------------------------------------------------------------------
struct Focus {
    int item = -1;      // the item the panels are about
    int slot = -1;      // the slot it would go to (compare), -1 none
    bool compare = false;
    bool take_off = false; // the equip list's "none": the slot emptied
    bool status = false;   // the equip info's figure page: the figures it does not show
    bool pick_up = false;  // in play, an item held up to take or put back
    bool shop = false;     // a shop's list or its confirm box (they show no description)
    bool own = false;      // a shop list of the player's own items (TRADE, REPAIR) or its confirm box: worn or not
    int soul_attr = -1;    // the Soul Pod's attribute screen: the attribute selected (0..13)
    int spell = -1;        // the equip screen's magic list, the ring's spell grid: the spell (0..17)
    int spell_slot = -1;   // its magic slot (6 right, 12 left), -1 unknown
    int kind = -1;         // the creature book's entry page: the creature kind
    const char *where = "";
};

Focus focus_now() {
    Focus f;
    const PortStatsGame &g = game;
    switch (g.screen) {
    case PORT_FOCUS_EQUIP_ITEM:
        f.where = "equip";
        f.slot = g.slot;
        f.compare = g.slot >= 0;
        f.item = g.id;
        f.take_off = g.id < 0;
        break;
    case PORT_FOCUS_EQUIP_SLOT:
        f.where = "equip slots";
        if (g.id >= 0 && g.id < 15 && g.id != 12 && g.id != 14) {
            int s = row_slot[g.id];
            f.item = g.equipment[s] != STATS_NONE ? g.equipment[s] : -1;
            f.slot = s;
        }
        break;
    case PORT_FOCUS_EQUIP_MAGIC:
    case PORT_FOCUS_RING_MAGIC:
        f.where = port_stats_focus_name(g.screen);
        if (g.id >= 0 && g.id < 18) {
            f.spell = g.id;
            f.spell_slot = g.slot;
        }
        break;
    case PORT_FOCUS_SOUL_POD:
        f.where = "soul pod";
        f.soul_attr = g.id >= 0 && g.id < 14 ? g.id : 0;
        break;
    case PORT_FOCUS_BOOK_ENTRY:
        f.where = "book";
        f.kind = g.id >= 0 && g.id < 151 ? g.id : -1;
        break;
    case PORT_FOCUS_STATUS:
        f.where = "status";
        f.status = true;
        break;
    case PORT_FOCUS_SHOP_BUY:
    case PORT_FOCUS_SHOP_TRADE:
    case PORT_FOCUS_SHOP_REPAIR:
    case PORT_FOCUS_SHOP_CONFIRM:
        f.shop = true;
        f.own = g.shop_list == PORT_FOCUS_SHOP_TRADE || g.shop_list == PORT_FOCUS_SHOP_REPAIR;
        [[fallthrough]];
    case PORT_FOCUS_ARRANGE:
    case PORT_FOCUS_EQUIP_INFO_ITEM:
        f.where = port_stats_focus_name(g.screen);
        f.item = g.id >= 0 && g.id < STATS_ITEMS ? g.id : -1;
        break;
    default:
        if (g.held_item >= 0) {
            f.where = "pick-up";
            f.item = g.held_item;
            f.pick_up = true;
        }
        break;
    }
    if (f.item >= 0 && f.slot < 0 && g.screen != PORT_FOCUS_EQUIP_SLOT && is_equipment(items[f.item].category)) {
        f.slot = stats_slot_for_category(items[f.item].category);
        f.compare = true;
    }
    return f;
}

bool want_now(Focus *out) {
    if (!port_stats_option("stats_overlay")) {
        return false;
    }
    st_stats_read(&game);
    if (!game.ready) {
        return false;
    }
    load_items();
    Focus f = focus_now();
    if (out != nullptr) {
        *out = f;
    }
    return f.item >= 0 || f.take_off || f.status || f.spell >= 0 || f.soul_attr >= 0 || f.kind >= 0;
}

// ---- drawing ----------------------------------------------------------------------------------------------------
struct Panel {
    float x, y, w;
    const char *id;
};

// the window style both looks share; the game's: no ImGui background or border (the frame is drawn), sizes in
// whole tiles
float look_tile;
void push_window_style(float font_scale) {
    if (look.on) {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        ImGui::PushStyleColor(ImGuiCol_Separator, ImGui::ColorConvertU32ToFloat4(col(80, 80, 96, 0.9f)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * font_scale, 8.0f * font_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * font_scale, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(2.0f * font_scale, 0.0f));
    } else {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(col(20, 17, 12, 0.92f)));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(col(20, 17, 12, 0.92f)));
        ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(col(200, 180, 130, 0.9f)));
        ImGui::PushStyleColor(ImGuiCol_Text, c_text);
        ImGui::PushStyleColor(ImGuiCol_Separator, ImGui::ColorConvertU32ToFloat4(col(120, 105, 80, 0.8f)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * font_scale, 6.0f * font_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * font_scale, 1.0f * font_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, ImGui::GetStyle().WindowBorderSize);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, ImGui::GetStyle().PopupBorderSize);
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImGui::GetStyle().CellPadding);
    }
}

void pop_window_style() {
    ImGui::PopStyleVar(5);
    ImGui::PopStyleColor(5);
}

void begin_panel(const Panel &p, float font_scale) {
    if (look.on) {
        look_tile = 16.0f * look.s;
        float w = std::max(4.0f, std::floor(p.w / look_tile)) * look_tile;
        ImGui::SetNextWindowPos(ImVec2(std::round(p.x), std::round(p.y)));
        ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(w, FLT_MAX), tiles_constraint, &look_tile);
    } else {
        ImGui::SetNextWindowPos(ImVec2(p.x, p.y));
        ImGui::SetNextWindowSizeConstraints(ImVec2(p.w, 0.0f), ImVec2(p.w, FLT_MAX));
    }
    push_window_style(font_scale);
    ImGui::Begin(p.id, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBringToFrontOnFocus);
    if (look.on) {
        look_window_begin();
    } else {
        ImGui::SetWindowFontScale(font_scale);
    }
}

void end_panel() {
    if (look.on) {
        look_window_end();
    }
    ImGui::End();
    pop_window_style();
}

// a dividing line; the game's look: a game pixel thick, with a pixel of air each side
void rule() {
    if (!look.on) {
        ImGui::Separator();
        return;
    }
    ImGui::Dummy(ImVec2(0.0f, look.s));
    ImGui::PushStyleVar(ImGuiStyleVar_SeparatorSize, std::max(1.0f, std::floor(look.s)));
    ImGui::Separator();
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0.0f, look.s));
}

// a hover note in the panels' look
void hover_note(const char *format, ...) __attribute__((format(printf, 1, 2)));
void hover_note(const char *format, ...) {
    char buf[256];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    static std::string last;
    if (port_stats_logging() && last != buf) {
        last = buf;
        port_log("[stats] hover %s\n", buf);
    }
    float fs = look.on ? look.s : ImGui::GetCurrentWindow()->FontWindowScale;
    push_window_style(fs);
    if (look.on) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5.0f * fs, 3.0f * fs));
    }
    if (ImGui::BeginTooltip()) {
        if (look.on) {
            look_window_begin(true);
        } else {
            ImGui::SetWindowFontScale(fs);
        }
        ImGui::TextUnformatted(buf);
        if (look.on) {
            look_window_end();
        }
        ImGui::EndTooltip();
    }
    if (look.on) {
        ImGui::PopStyleVar();
    }
    pop_window_style();
}

void title(const char *text) {
    push_ink(I_TITLE);
    ImGui::TextWrapped("%s", text);
    pop_ink();
}

void note(const char *format, ...) __attribute__((format(printf, 1, 2)));
void note(const char *format, ...) {
    char buf[256];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    push_ink(I_DIM);
    ImGui::TextWrapped("%s", buf);
    pop_ink();
    log_line("%s", buf);
}

void line(const char *format, ...) __attribute__((format(printf, 1, 2)));
void line(const char *format, ...) {
    char buf[256];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    ImGui::TextWrapped("%s", buf);
    log_line("%s", buf);
}

// one compare row: label, the value with the item, and the change (green better, red worse)
void row(const char *label, int now, int then, bool higher_better = true, const char *shown = nullptr) {
    int d = then - now;
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ink_text(I_DIM, "%s", label);
    ImGui::TableSetColumnIndex(1);
    if (shown != nullptr) {
        ImGui::TextUnformatted(shown);
    } else {
        ImGui::Text("%d", then);
    }
    ImGui::TableSetColumnIndex(2);
    if (d != 0) {
        bool better = (d > 0) == higher_better;
        ink_text(better ? I_GOOD : I_BAD, "%+d", d);
    }
    std::string v = shown != nullptr ? shown : std::to_string(then);
    if (d != 0) {
        log_line("%s %s %+d", label, v.c_str(), d);
    } else {
        log_line("%s %s", label, v.c_str());
    }
}

// the shops' lists of your own items (TRADE, REPAIR) and their confirm box: whether the entry is worn, and where
// (the equip screen's slot names). An item's copies are one entry (worn_slots): with more carried than worn, the
// line says how many of them are worn. The TRADE lists leave out every item worn (shop_run skips an id that is in
// any slot, spare copies too), so there it is never worn. 1: it is worn
bool worn_lines(const Focus &f) {
    int s[STATS_SLOTS];
    int n = worn_slots(f.item, s);
    if (n == 0) {
        note(game.shop_list == PORT_FOCUS_SHOP_TRADE ? "Not worn (this list leaves out all you wear)." : "Not worn.");
        return false;
    }
    std::string where;
    for (int i = 0; i < n; i++) {
        where += (i ? ", " : "") + slot_name(s[i]);
    }
    push_ink(I_GOOD);
    ImGui::TextWrapped("Equipped (%s)", where.c_str());
    pop_ink();
    log_line("Equipped (%s)", where.c_str());
    int carried = game.items[f.item].carried;
    if (carried > n) {
        note("%d of the %d you carry; the copies share this row and one durability.", n, carried);
    }
    return true;
}

void compare_panel(const Panel &p, float fs, const Focus &f, const StatsDerived &a, const StatsDerived &b) {
    const StatsRetail &x = a.retail, &y = b.retail;
    begin_panel(p, fs);
    int worn = f.slot >= 0 ? game.equipment[f.slot] : STATS_NONE;
    char head[160];
    if (f.take_off) {
        std::snprintf(head, sizeof head, "Without %s", worn != STATS_NONE ? item_name(worn) : "anything");
    } else {
        std::snprintf(head, sizeof head, "%s", item_name(f.item));
    }
    title(head);
    log_line("%s", head);
    bool said = f.own && worn_lines(f);
    if (!f.take_off) {
        if (worn == f.item) {
            if (!said) {
                note("worn now");
            }
        } else {
            note("against %s", worn != STATS_NONE ? item_name(worn) : "nothing worn");
        }
    }
    if (f.slot == STATS_SLOT_RIGHT_RESERVE || f.slot == STATS_SLOT_LEFT_RESERVE) {
        note("A reserve slot weighs nothing and adds nothing until it is swapped into the hand.");
    }
    rule();
    if (ImGui::BeginTable("cmp", 3, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("l", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("d", ImGuiTableColumnFlags_WidthFixed);
        row("Max HP", x.max_hp, y.max_hp);
        row("Max MP", x.max_mp, y.max_mp);
        for (int i = 0; i < 3; i++) {
            char label[48];
            std::snprintf(label, sizeof label, "%s atk", attribute_short(4 + i));
            row(label, x.weapon_attack[i], y.weapon_attack[i]);
        }
        // the element attacks the damage code adds to a swing
        for (int e = 0; e < 6; e++) {
            int u = element_attack(a, e), v = element_attack(b, e);
            if (u != 0 || v != 0) {
                char label[48];
                std::snprintf(label, sizeof label, "%s atk", element_name(e));
                row(label, u, v);
            }
        }
        row("Defence", x.armour_defence, y.armour_defence);
        row("Magic def", x.magic_defence, y.magic_defence);
        if (x.shield_defence != 0 || y.shield_defence != 0) {
            row("Shield up", x.shield_defence, y.shield_defence);
        }
        for (int e = 0; e < 6; e++) {
            char label[48];
            std::snprintf(label, sizeof label, "%s def", element_name(e));
            row(label, x.element_defence[e], y.element_defence[e]);
        }
        if (b.truth.magic_attack_right != 0 || a.truth.magic_attack_right != 0) {
            row("Magic R", a.truth.magic_attack_right, b.truth.magic_attack_right);
        }
        if (b.truth.magic_attack_left != 0 || a.truth.magic_attack_left != 0) {
            row("Magic L", a.truth.magic_attack_left, b.truth.magic_attack_left);
        }
        ImGui::EndTable();
    }
    // the weight in the game's units (as the equip screen shows it), against the limit
    {
        int tenths = (int)(y.equip_weight * 1000 / 454) - (int)(x.equip_weight * 1000 / 454);
        std::string wt = weight_text(y.equip_weight) + " / " + weight_text(y.equip_weight_limit);
        // (the game's look: the equip screen's own short label, no spaces: the font's cells are wide)
        ink_text(I_DIM, "%s", look.on ? "WGT" : "Weight");
        ImGui::SameLine();
        ImGui::TextUnformatted(
            look.on ? (weight_text(y.equip_weight) + "/" + weight_text(y.equip_weight_limit)).c_str() : wt.c_str());
        if (tenths != 0) {
            ImGui::SameLine();
            ink_text(tenths < 0 ? I_GOOD : I_BAD, "%+.1f", tenths / 10.0);
        }
        log_line("Weight %s %+.1f", wt.c_str(), tenths / 10.0);
    }
    if (y.equip_weight > y.equip_weight_limit) {
        push_ink(I_BAD);
        line("Over the limit: slower walk, HP lost every second.");
        pop_ink();
    }
    // the attributes that change
    bool any = false;
    for (int i = 0; i < 14; i++) {
        if (x.attributes[i] != y.attributes[i]) {
            any = true;
        }
    }
    if (any) {
        rule();
        if (ImGui::BeginTable("attr", 3, ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("l", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("d", ImGuiTableColumnFlags_WidthFixed);
            for (int i = 0; i < 14; i++) {
                if (x.attributes[i] != y.attributes[i]) {
                    row(attribute_short(i), x.attributes[i], y.attributes[i]);
                }
            }
            ImGui::EndTable();
        }
    }
    if (game.max_hp > y.max_hp && game.hp > y.max_hp) {
        push_ink(I_BAD);
        line("HP would drop to %d.", y.max_hp);
        pop_ink();
    }
    end_panel();
}

int spell_shots(int kind);
int spell_level(const StatsRetail &x, int kind);

// what an item does that no screen shows: our words, from its record
void special_panel(const Panel &p, float fs, const Focus &f, const StatsDerived &with, const StatsDerived &without,
                   bool named) {
    const StatsItem &it = items[f.item];
    begin_panel(p, fs);
    if (!named) { // (no compare panel names it)
        title(item_name(f.item));
        log_line("%s", item_name(f.item));
        if (f.own) {
            worn_lines(f);
        }
    }
    title("Special");
    log_line("Special");
    if (game.items[f.item].carried != 0) {
        note("You carry %d.", game.items[f.item].carried);
    }
    int shown = 0;
    int spoilers = port_stats_option("stats_spoilers");
    int cat = it.category;
    bool equipment = is_equipment(cat);
    if (spoilers >= 1 && equipment) {
        for (int j = 0; j < 3; j++) {
            int k = it.kind[j], n = it.amount[j];
            if (k == 0 || (n == 0 && k != STATS_BONUS_SEAL)) {
                continue;
            }
            shown++;
            switch (k) {
            case STATS_BONUS_HP_REGEN:
            case STATS_BONUS_MP_REGEN: {
                int sum = k == STATS_BONUS_HP_REGEN ? with.truth.hp_regen_sum : with.truth.mp_regen_sum;
                int interval = sum ? 100 / sum : 0;
                line("%s regeneration %d: with your gear %s %s while below half.", k == STATS_BONUS_HP_REGEN ? "HP" : "MP",
                     n, k == STATS_BONUS_HP_REGEN ? "HP" : "MP", interval ? regen_rate(interval).c_str() : "none");
                break;
            }
            case STATS_BONUS_DOUBLE_DAMAGE:
                line("Double damage: %d%% a hit (with your gear %d%%).", n * 5, with.retail.double_damage_chance);
                break;
            case STATS_BONUS_LIGHT:
                line(n == 2 ? "Darkens what you see (over any brighter gear)." : "Lights what you see a little.");
                break;
            case STATS_BONUS_AILMENT_SHORTEN:
                line("Ailments shorter: %d (with your gear they last %d%% of their time).", n,
                     with.retail.status_time_scale);
                break;
            case STATS_BONUS_HP_DRAIN:
                line("Drains HP: heals %d%% of the damage you deal.", n);
                break;
            case STATS_BONUS_MP_DRAIN:
                line("Drains MP: %d%% of the damage you deal back as MP.", n);
                break;
            case STATS_BONUS_SEAL:
                line("Seals magic: no spells while worn (while %s works, you can).", item_name(296));
                break;
            default:
                if (j == 2 && k >= 9 && k <= 14) {
                    int e = k - 9;
                    if (cat == STATS_CAT_HELMET || cat == STATS_CAT_ARMOR || cat == STATS_CAT_FULL_PLATE ||
                        cat == STATS_CAT_GLOVES || cat == STATS_CAT_BOOTS || cat == STATS_CAT_BRACELET) {
                        line("%s %d: %s defence %+d.", element_name(e), n, element_name(e),
                             with.retail.element_defence[e] - without.retail.element_defence[e]);
                    } else if (cat == STATS_CAT_SHIELD) {
                        line("%s %d: %s defence +%d while the shield is raised.", element_name(e), n,
                             element_name(e), n / 2);
                    } else if (cat == STATS_CAT_WEAPON || cat == STATS_CAT_TWO_HANDED) {
                        line("%s %d: %s damage on each hit, level %d.", element_name(e), n, element_name(e),
                             with.truth.weapon_element_attack[e]);
                    } else {
                        // rings and the amulet: the game's accessory element bonus (amount / 5)
                        line("%s %d: %s attacks +%d.", element_name(e), n, element_name(e),
                             with.retail.accessory_element_bonus[e] - without.retail.accessory_element_bonus[e]);
                    }
                } else {
                    shown--;
                }
                break;
            }
        }
        if (cat == STATS_CAT_SHIELD && (it.attributes[2] != 0 || it.attributes[9] != 0)) {
            shown++;
            line("Its %s %d and %s %d count only while the shield is raised.", attribute_short(2), it.attributes[2],
                 attribute_short(9), it.attributes[9]);
        }
        int hp = 0, mp = 0;
        for (int i = 0; i < 7; i++) {
            hp += it.attributes[i] * (i == 0 ? 5 : 1);
            mp += it.attributes[7 + i] * (i == 0 ? 5 : 1);
        }
        if (hp != 0 || mp != 0) {
            shown++;
            line("Worn, its attributes add %d max HP and %d max MP.", hp, mp);
        }
        // a ring: the magics it lets you equip (the disc's spell word for the ring, as the equip screen's magic list
        // and EQUIP INFO's ring grid read it), each with what the spell card shows: the game has no description
        int spells = cat == STATS_CAT_RING ? st_names_ring_spells(f.item) : -1;
        if (spells > 0) {
            shown++;
            rule();
            title("Magic");
            log_line("Magic");
            for (int k = 0; k < STATS_SPELLS; k++) {
                if ((spells >> k & 1) == 0 || spell_shots(k) == 0) {
                    continue;
                }
                line("%s", spell_name(k));
                note("%s, %d MP, %d shot%s, level %d", element_name(k / 3), game.spell_mp[k], spell_shots(k),
                     spell_shots(k) == 1 ? "" : "s", spell_level(with.retail, k));
            }
        }
    }
    if (shown == 0) {
        note(equipment ? "Nothing hidden." : "Not something you wear.");
    }
    if (!equipment && it.weight != 0) {
        line("Weight %s (carried, it weighs nothing: only what you wear counts).", weight_text(it.weight).c_str());
    }
    if (it.max_durability != 0) {
        rule();
        line("Durability %d / %d", it.durability, it.max_durability);
        if (it.durability < it.max_durability) {
            line("Repair: %d HP%s", stats_repair_cost(&it), it.durability == 0 ? " (broken: double)" : "");
        }
    } else if (equipment) {
        rule();
        note("Never wears out.");
    }
    end_panel();
}

int item_duration_ticks(int item);
const char *damage_kind_name(int i);

// the game's own description of a consumable (USE ITEM's line, st_names_item_description), NULL where the game has
// none (stats_item_described) or the disc's text is empty
const char *consumable_description(int id) {
    const char *what = stats_item_described(items, id) ? st_names_item_description(id) : nullptr;
    return what != nullptr && what[0] != 0 ? what : nullptr;
}

// the pick-up card: only what the item itself gives (its part of the figures: worn against its slot empty, the rest
// of the gear kept), its non-zero figures, one short line each
void item_card(const Panel &p, float fs, int id, const StatsDerived &with, const StatsDerived &without) {
    const StatsItem &it = items[id];
    begin_panel(p, fs);
    title(item_name(id));
    log_line("%s", item_name(id));
    bool equipment = is_equipment(it.category);
    if (equipment && ImGui::BeginTable("own", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("l", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthFixed);
        auto figure = [](const char *label, const char *value) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ink_text(I_DIM, "%s", label);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(value);
            log_line("%s %s", label, value);
        };
        char v[32];
        const StatsRetail &a = with.retail, &b = without.retail;
        auto part = [&](const char *label, int d) {
            if (d != 0) {
                std::snprintf(v, sizeof v, "%+d", d);
                figure(label, v);
            }
        };
        for (int i = 0; i < 3; i++) {
            part(damage_kind_name(i), a.weapon_attack[i] - b.weapon_attack[i]);
        }
        for (int e = 0; e < 6; e++) {
            part((std::string(element_name(e)) + " atk").c_str(), element_attack(with, e) - element_attack(without, e));
        }
        part("Defence", a.armour_defence - b.armour_defence);
        part("Magic def", a.magic_defence - b.magic_defence);
        part("Shield up", a.shield_defence - b.shield_defence);
        for (int e = 0; e < 6; e++) {
            part((std::string(element_name(e)) + " def").c_str(), a.element_defence[e] - b.element_defence[e]);
        }
        for (int i = 0; i < 14; i++) {
            if (it.attributes[i] != 0) {
                std::snprintf(v, sizeof v, "+%d", it.attributes[i]);
                figure(attribute_short(i), v);
            }
        }
        if (it.kind[2] >= STATS_BONUS_ELEMENT && it.kind[2] < STATS_BONUS_ELEMENT + 6 && it.amount[2] != 0) {
            std::snprintf(v, sizeof v, "%d", it.amount[2]);
            figure(element_name(it.kind[2] - STATS_BONUS_ELEMENT), v);
        }
        figure("Weight", weight_text(it.weight).c_str());
        if (it.max_durability != 0) {
            std::snprintf(v, sizeof v, "%d/%d", it.durability, it.max_durability);
            figure("Durability", v);
        }
        ImGui::EndTable();
    }
    // a consumable: the game's own description (USE ITEM's line; no spoiler, the game shows it), then the measured
    // duration (spoiler level 1), as the shops show them
    if (!equipment) {
        const char *what = consumable_description(id);
        if (what != nullptr) {
            line("%s", what);
        }
        if (item_duration_ticks(id) > 0 && port_stats_option("stats_spoilers") >= 1) {
            line("Lasts %s", seconds(item_duration_ticks(id)).c_str());
        }
    }
    // its hidden effects (spoiler level 1), on their own
    if (equipment && port_stats_option("stats_spoilers") >= 1) {
        for (int j = 0; j < 3; j++) {
            int k = it.kind[j], n = it.amount[j];
            if (k == 0 || (n == 0 && k != STATS_BONUS_SEAL)) {
                continue;
            }
            switch (k) {
            case STATS_BONUS_HP_REGEN:
                line("HP regen %d", n);
                break;
            case STATS_BONUS_MP_REGEN:
                line("MP regen %d", n);
                break;
            case STATS_BONUS_DOUBLE_DAMAGE:
                line("Double damage %d%%", n * 5);
                break;
            case STATS_BONUS_LIGHT:
                line(n == 2 ? "Darkens your sight" : "Lights your sight");
                break;
            case STATS_BONUS_AILMENT_SHORTEN:
                line("Ailments shorter %d", n);
                break;
            case STATS_BONUS_HP_DRAIN:
                line("Drains HP %d%%", n);
                break;
            case STATS_BONUS_MP_DRAIN:
                line("Drains MP %d%%", n);
                break;
            case STATS_BONUS_SEAL:
                line("Seals magic");
                break;
            default:
                break;
            }
        }
    }
    end_panel();
}

// ---- the Soul Pod's attribute screen (menu_attribute_points_run) ----
// what a point in each attribute does (port/stats/stats_model.c, player_hands.c, player_damage.c), our words
const char *const attribute_blurb[14] = {
    "+5 max HP.",                                                         // STR
    "+1 max HP. Swings and bow draws faster (+1% per 16).",               // SPD
    "+1 max HP. Defence +1 per 4.",                                       // DEF
    "+1 max HP. Shorter stagger when hit (+1 impact per 16).",            // BAL
    "+1 max HP. A weapon's slash attack counts only your gear's SLA.",    // SLA
    "+1 max HP. A weapon's smash attack counts only your gear's SMH.",    // SMH
    "+1 max HP. A weapon's pierce attack counts only your gear's PIR.",   // PIR
    "+5 max MP.",                                                         // SPR
    "+1 max MP. Spells recharge faster.",                                 // FOC
    "+1 max MP. Magic defence +1 per 4.",                                 // HAM
    "+1 max MP. Ailments end sooner (+1 recovery per 16).",               // PUR
    "+1 max MP. Fire and cold: spell level +1 per 6, defence +1 per 28.", // PAR
    "+1 max MP. Poison and acid: spell level +1 per 6, defence +1 per 28; resist poison +3% per 80.", // MEL
    ("+1 max MP. Holy and dark: spell level +1 per 6, defence +1 per 28; resist paralysis, darkness, slow "
    "and curse +3% per 80."), // SOL
};

// the figures a point changes, as "Max HP +5, ..." (only those that change)
std::string figure_changes(const StatsDerived &a, const StatsDerived &b) {
    std::string out;
    auto add = [&out](const char *label, int u, int v) {
        if (u != v) {
            char buf[64];
            std::snprintf(buf, sizeof buf, "%s%s %+d", out.empty() ? "" : ", ", label, v - u);
            out += buf;
        }
    };
    const StatsRetail &x = a.retail, &y = b.retail;
    add("Max HP", x.max_hp, y.max_hp);
    add("Max MP", x.max_mp, y.max_mp);
    for (int i = 0; i < 3; i++) {
        char label[32];
        std::snprintf(label, sizeof label, "%s atk", attribute_short(4 + i));
        add(label, x.weapon_attack[i], y.weapon_attack[i]);
    }
    add("Defence", x.armour_defence, y.armour_defence);
    add("Magic def", x.magic_defence, y.magic_defence);
    for (int e = 0; e < 6; e++) {
        char label[32];
        std::snprintf(label, sizeof label, "%s def", element_name(e));
        add(label, x.element_defence[e], y.element_defence[e]);
    }
    add("Magic R", a.truth.magic_attack_right, b.truth.magic_attack_right);
    add("Magic L", a.truth.magic_attack_left, b.truth.magic_attack_left);
    add("Impact", x.impact_resistance, y.impact_resistance);
    add("Recovery", x.status_recovery, y.status_recovery);
    add("Attack speed", x.attack_speed, y.attack_speed);
    add("Magic speed", x.magic_speed, y.magic_speed);
    if (x.equip_weight_limit != y.equip_weight_limit) {
        int tenths = (int)(y.equip_weight_limit * 1000 / 454) - (int)(x.equip_weight_limit * 1000 / 454);
        char buf[64];
        std::snprintf(buf, sizeof buf, "%sweight limit %+.1f", out.empty() ? "" : ", ", tenths / 10.0);
        out += buf;
    }
    return out.empty() ? "nothing shown" : out;
}

void soul_pod_panels(const Panel &left, const Panel &right, float fs, int attr) {
    StatsInput in;
    StatsDerived now, after, next;
    input_from(in, game.equipment);
    stats_derive(&in, &now);
    int placed = 0;
    for (int i = 0; i < 14; i++) {
        in.base_attributes[i] = (uint16_t)(in.base_attributes[i] + game.sp_placed[i]);
        placed += game.sp_placed[i];
    }
    stats_derive(&in, &after);
    in.base_attributes[attr] = (uint16_t)(in.base_attributes[attr] + 1);
    stats_derive(&in, &next);

    begin_panel(left, fs);
    title(attribute_short(attr));
    log_line("%s", attribute_short(attr));
    line("%s", attribute_blurb[attr]);
    if (game.sp_left > 0) {
        rule();
        line("Next point: %s.", figure_changes(after, next).c_str());
    }
    end_panel();

    begin_panel(right, fs);
    char head[64];
    std::snprintf(head, sizeof head, "%d placed, %d left", placed, game.sp_left);
    title(head);
    log_line("%s", head);
    rule();
    if (ImGui::BeginTable("pod", 3, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("l", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("d", ImGuiTableColumnFlags_WidthFixed);
        const StatsRetail &x = now.retail, &y = after.retail;
        row("Max HP", x.max_hp, y.max_hp);
        row("Max MP", x.max_mp, y.max_mp);
        row("Defence", x.armour_defence, y.armour_defence);
        row("Magic def", x.magic_defence, y.magic_defence);
        for (int e = 0; e < 6; e++) {
            char label[32];
            std::snprintf(label, sizeof label, "%s def", element_name(e));
            row(label, x.element_defence[e], y.element_defence[e]);
        }
        if (now.truth.magic_attack_right != 0) {
            row("Magic R", now.truth.magic_attack_right, after.truth.magic_attack_right);
        }
        if (now.truth.magic_attack_left != 0) {
            row("Magic L", now.truth.magic_attack_left, after.truth.magic_attack_left);
        }
        row("Impact", x.impact_resistance, y.impact_resistance);
        row("Recovery", x.status_recovery, y.status_recovery);
        ImGui::EndTable();
    }
    {
        int tenths = (int)(after.retail.equip_weight_limit * 1000 / 454) -
                     (int)(now.retail.equip_weight_limit * 1000 / 454);
        std::string wt = weight_text(after.retail.equip_weight_limit);
        ink_text(I_DIM, "Weight limit");
        ImGui::SameLine();
        ImGui::TextUnformatted(wt.c_str());
        if (tenths != 0) {
            ImGui::SameLine();
            ink_text(I_GOOD, "%+.1f", tenths / 10.0);
        }
        log_line("Weight limit %s %+.1f", wt.c_str(), tenths / 10.0);
    }
    end_panel();
}

// an item's effect time in ticks, as measured (--stats-test V:use:ID), 0 unknown or none
int item_duration_ticks(int item) {
    switch (item) {
    case 268:
        return 6000;
    case 290:
    case 293:
        return 600;
    case 292:
        return 1200;
    default:
        return 0;
    }
}

// the shots a cast fires (player_cast_magic, player_fire_magic_shot), 0: not a spell anyone casts
int spell_shots(int kind) {
    static const int shots[18] = {1, 1, 0, 4, 1, 0, 1, 2, 0, 3, 1, 0, 2, 1, 0, 1, 1, 0};
    return kind >= 0 && kind < 18 ? shots[kind] : 0;
}

// the level a spell's hit carries with figures `x` (effect_emit: magic base + the spell's element power + PARTICLE /
// MELTING / SOUL / 6; the hit then x3), as the spell card shows it
int spell_level(const StatsRetail &x, int kind) {
    int e = kind / 3, attr = 11 + kind / 6;
    int a = x.attributes[attr] < 0 ? 0 : x.attributes[attr] > 999 ? 999 : x.attributes[attr];
    return x.magic_base + game.spell_element_damage[kind][e] + a / 6;
}

// ticks from a cast to the gauge full again (player_start_cast, player_update_cast: both hands' runs each tick,
// a 30-run delay, then (FOC / (FOC + 1000) x 36 + 36) x 2 a run up to 5120: FOCUS's part as meant (what
// fix_focus_speed makes it; the panels show the intended effect, the fix switch or not)
int spell_recast_ticks(int focus) {
    int add = (focus * 36 / (focus + 1000) + 36) * 2;
    int runs = 30 + (5120 + add - 1) / add;
    return (runs + 1) / 2;
}

// a spell: what the game's list does not say (it shows the name and the MP)
void spell_panel(const Panel &p, float fs, const Focus &f, const StatsDerived &now) {
    int k = f.spell, e = k / 3, attr = 11 + k / 6; // element: fire .. dark; PARTICLE, MELTING, SOUL
    const StatsRetail &x = now.retail;
    begin_panel(p, fs);
    title(spell_name(k));
    log_line("%s", spell_name(k));
    if (game.spell_known == 0) {
        note("Not on this ring");
    }
    rule();
    int power = game.spell_element_damage[k][e];
    int a = game.attributes[attr] < 0 ? 0 : game.attributes[attr] > 999 ? 999 : game.attributes[attr];
    int level = x.magic_base + power + a / 6;
    line("%s, %d MP, %d shot%s", element_name(e), game.spell_mp[k], spell_shots(k), spell_shots(k) == 1 ? "" : "s");
    line("Level %d, x3 on a hit", level);
    note("base %d + spell %d + %s %d / 6", x.magic_base, power, attribute_short(attr), a);
    line("+1 level: %s %d or max MP %d", attribute_short(attr), (a / 6 + 1) * 6, (x.max_mp / 80 + 1) * 80);
    int ring = f.spell_slot == 12 ? STATS_SLOT_LEFT_RING : f.spell_slot == 6 ? STATS_SLOT_RIGHT_RING : -1;
    int ring_item = ring >= 0 ? game.equipment[ring] : STATS_NONE;
    if (ring_item != STATS_NONE) {
        line("Ring wear 1 a cast (%d / %d)", game.items[ring_item].durability, game.items[ring_item].max_durability);
    } else {
        line("Ring wear 1 a cast");
    }
    line("Recast %s", seconds(spell_recast_ticks(game.attributes[8])).c_str());
    if (x.blocks_magic) {
        push_ink(I_BAD);
        line("Sealed by your gear");
        pop_ink();
    }
    end_panel();
}

// ---- the creature book ---------------------------------------------------------------------------------------
// The book's entry page shows the kind's type, HP, Soul Points, size, attacks, traits and (second page) what killing
// it adds to each attribute. Not shown: how it takes each kind of damage (creature_calc_damage: a level L against its
// weight R does L * 50000 / (R * (1000 - L)), so damage goes as 1 / R; 50 is the usual weight), the HP it really has
// where you are, how many swings it takes, and what it drops.

const char *damage_kind_name(int i) { // SLASH, SMASH, PIERCE (member 1, MSG_HI_ATTRIBUTES 14 + 4..6), then the elements
    if (i >= 3) {
        return element_name(i - 3);
    }
    const char *s = st_names_message(1, 14 + 4 + i);
    static const char *const fallback[3] = {"Slash", "Smash", "Pierce"};
    return s != nullptr && s[0] != 0 ? s : fallback[i];
}

bool kind_bit(const unsigned int bits[5], int kind) {
    return kind >= 0 && kind < 160 && (bits[kind >> 5] >> (kind & 31) & 1) != 0;
}

// the weight's word: Weak at 40 or less (x1.25 or more against the usual 50), Strong at 63 or more (x0.8 or less),
// Immune from 1000
const char *resist_word(int r) {
    return r >= 1000 ? "Immune" : r <= 40 ? "Weak" : r >= 63 ? "Strong" : nullptr;
}

// one line of damage kinds with the given word; each name shows its weight on hover
void resist_line(const char *word, const unsigned short resist[9]) {
    std::vector<int> kinds;
    for (int i = 0; i < 9; i++) {
        const char *w = resist_word(resist[i]);
        if (w != nullptr && std::strcmp(w, word) == 0) {
            kinds.push_back(i);
        }
    }
    if (kinds.empty()) {
        return;
    }
    ink_text(std::strcmp(word, "Weak") == 0 ? I_GOOD : I_BAD, "%s:", word);
    std::string logged_text;
    for (size_t n = 0; n < kinds.size(); n++) {
        int i = kinds[n];
        std::string text = std::string(damage_kind_name(i)) + (n + 1 < kinds.size() ? "," : "");
        ImGui::SameLine();
        if (ImGui::CalcTextSize(text.c_str()).x > ImGui::GetContentRegionAvail().x) {
            ImGui::NewLine(); // (wraps: the names are separate items, each with its own hover)
        }
        ImGui::TextUnformatted(text.c_str());
        if (ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), false)) {
            hover_note("%s %d: x%.1f damage (50 is usual)", damage_kind_name(i), resist[i],
                       resist[i] ? 50.0 / resist[i] : 50.0);
        }
        char buf[48];
        std::snprintf(buf, sizeof buf, "%s%s %d", n ? ", " : "", damage_kind_name(i), resist[i]);
        logged_text += buf;
    }
    log_line("%s: %s", word, logged_text.c_str());
}

void book_panel(const Panel &p, float fs, int kind, const StatsDerived &now) {
    // the record: this area's if the kind is placed here, else the disc's most common one
    PortStatsCreature c;
    bool here = false;
    for (int t = 0; t < game.type_count; t++) {
        if (game.types[t].kind == kind) {
            c.kind = kind;
            c.max_hp = game.types[t].max_hp;
            std::memcpy(c.resist, game.types[t].resist, sizeof c.resist);
            here = true;
            break;
        }
    }
    if (!here && port_stats_creature(kind, &c) != 0) {
        return;
    }
    const char *name = st_names_creature(kind);
    bool met = kind_bit(game.kind_killed, kind);
    int spoilers = port_stats_option("stats_spoilers");
    bool show = spoilers >= 2 || (spoilers >= 1 && met);
    bool hp_differs = game.book_hp >= 0 && c.max_hp != game.book_hp && c.max_hp != 0xffff;
    if (!show && !hp_differs) {
        return;
    }
    begin_panel(p, fs);
    title(name != nullptr ? name : "?");
    log_line("%s", name != nullptr ? name : "?");
    rule();
    if (hp_differs) {
        line(here ? "HP %d here (book %d)" : "HP %d (book %d)", c.max_hp, game.book_hp);
    }
    if (!show) {
        note("Kill one to see more");
        end_panel();
        return;
    }
    if (c.max_hp == 0xffff) {
        line("Cannot be killed");
    } else {
        resist_line("Weak", c.resist);
        resist_line("Strong", c.resist);
        resist_line("Immune", c.resist);
        // a full swing of what you hold (the swing's 9 levels: the three attacks, then the element attacks)
        stats_u16 levels[9];
        for (int i = 0; i < 3; i++) {
            levels[i] = now.retail.weapon_attack[i];
        }
        for (int i = 0; i < 6; i++) {
            levels[3 + i] = game.weapon_element_attack[i];
        }
        int dmg = stats_damage_to_creature(levels, c.resist, 5120, 0, 0);
        if (dmg > 0) {
            int hits = (c.max_hp + dmg - 1) / dmg, centre = (c.max_hp + dmg * 2 - 1) / (dmg * 2);
            line("Full swing %d: %d hit%s to kill", dmg, hits, hits == 1 ? "" : "s");
            note("dead centre and close: %d", centre);
        } else {
            line("Your swing does no damage");
        }
    }
    // what the placed ones drop here: each roll takes the first item in order whose chance it falls under; one line
    // an item, with the range of its chance over the ones placed
    struct Drop {
        int item, lo, hi;
    };
    std::vector<Drop> drops;
    for (int n = 0; n < game.creature_count; n++) {
        const auto &e = game.creatures[n];
        if (game.types[e.type].kind != kind || !e.alive) {
            continue;
        }
        int below = 0;
        for (int k = 0; k < 3; k++) {
            if (!e.open[k]) {
                continue;
            }
            int chance = e.chance[k] > below ? e.chance[k] - below : 0;
            below = std::max(below, (int)e.chance[k]);
            if (chance == 0) {
                continue;
            }
            auto d = std::find_if(drops.begin(), drops.end(), [&](const Drop &x) { return x.item == e.drop[k]; });
            if (d == drops.end()) {
                drops.push_back(Drop{e.drop[k], chance, chance});
            } else {
                d->lo = std::min(d->lo, chance);
                d->hi = std::max(d->hi, chance);
            }
        }
    }
    if (!drops.empty()) {
        rule();
        for (const auto &d : drops) {
            if (d.lo == d.hi) {
                line("Drops %s %d%%", item_name(d.item), d.lo);
            } else {
                line("Drops %s %d-%d%%", item_name(d.item), d.lo, d.hi);
            }
        }
    }
    end_panel();
}

// the equip info's figure page shows HP, MP, the attack range, the magic attacks, the defences, the speeds and the
// weights: this is the rest of what the game works out for the gear worn
void status_panel(const Panel &p, float fs, const StatsDerived &now) {
    const StatsRetail &x = now.retail;
    begin_panel(p, fs);
    title("More figures");
    log_line("More figures");
    rule();
    if (ImGui::BeginTable("status", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("l", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthFixed);
        auto figure = [](const char *label, int v) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ink_text(I_DIM, "%s", label);
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%d", v);
            log_line("%s %d", label, v);
        };
        char label[48];
        for (int i = 0; i < 3; i++) {
            std::snprintf(label, sizeof label, "%s atk", attribute_short(4 + i));
            figure(label, x.weapon_attack[i]);
        }
        for (int e = 0; e < 6; e++) {
            if (element_attack(now, e) != 0) {
                std::snprintf(label, sizeof label, "%s atk", element_name(e));
                figure(label, element_attack(now, e));
            }
        }
        for (int e = 0; e < 6; e++) {
            std::snprintf(label, sizeof label, "%s def", element_name(e));
            figure(label, x.element_defence[e]);
        }
        if (now.truth.magic_attack_right != 0) {
            figure("Magic R", now.truth.magic_attack_right);
        }
        if (now.truth.magic_attack_left != 0) {
            figure("Magic L", now.truth.magic_attack_left);
        }
        ImGui::EndTable();
    }
    if (now.truth.shield_element >= 0 && now.truth.shield_element_amount / 2 != 0) {
        line("Shield raised: %s def +%d.", element_name(now.truth.shield_element), now.truth.shield_element_amount / 2);
    }
    if (port_stats_option("stats_spoilers") >= 1) {
        bool any = false;
        auto head = [&any]() {
            if (!any) {
                rule();
                any = true;
            }
        };
        if (x.hp_regen_interval != 0) {
            head();
            line("HP: %s back while below half.", regen_rate(x.hp_regen_interval).c_str());
        }
        if (x.mp_regen_interval != 0) {
            head();
            line("MP: %s back while below half.", regen_rate(x.mp_regen_interval).c_str());
        }
        if (x.double_damage_chance != 0) {
            head();
            line("Double damage: %d%% a hit.", x.double_damage_chance);
        }
        if (x.hp_drain_percent != 0) {
            head();
            line("Drains HP: %d%% of the damage you deal.", x.hp_drain_percent);
        }
        if (x.mp_drain_percent != 0) {
            head();
            line("Drains MP: %d%% of the damage you deal.", x.mp_drain_percent);
        }
        if (now.truth.ailment_shorten_sum != 0) {
            head();
            line("Ailments last %d%% of their time.", x.status_time_scale);
        }
        if (x.equipment_light != 0) {
            head();
            line(x.equipment_light < 0 ? "Your gear darkens what you see." : "Your gear lights what you see.");
        }
        if (x.blocks_magic != 0) {
            head();
            line("Magic sealed by your gear.");
        }
    }
    end_panel();
}

// the equip screen's item panel shows a two-handed weapon now (reads the game)
bool two_handed_shown() {
    if (!port_two_handed_note_enabled()) {
        return false;
    }
    st_stats_read(&game);
    if (!game.ready || game.screen != PORT_FOCUS_EQUIP_ITEM || game.id < 0 || game.id >= STATS_ITEMS) {
        return false;
    }
    load_items();
    return items[game.id].category == STATS_CAT_TWO_HANDED;
}

} // namespace

void stats_look_box(ImDrawList *dl, ImVec2 a, ImVec2 size, float tile, float alpha, int wash) {
    ImVec2 b(a.x + size.x, a.y + size.y);
    if (wash > 0) {
        dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, (int)((float)wash * alpha)));
    }
    // the body in one even rectangle (the middle tile is one colour), not tiled: the tiles stretched to the box's
    // size left their bevel rows as bands and their seams as lines inside it (the owner's report, 12-07)
    if (look.tiles_ok) {
        int body_alpha = (int)((float)((look.body >> IM_COL32_A_SHIFT) & 0xFF) * alpha);
        dl->AddRectFilled(a, b, (look.body & ~IM_COL32_A_MASK) | ((ImU32)body_alpha << IM_COL32_A_SHIFT));
    }
    draw_frame_tiles(dl, a, size, tile, alpha, 0, false, true);
}

void stats_look_border(ImDrawList *dl, ImVec2 a, ImVec2 size, float tile, float alpha) {
    draw_frame_tiles(dl, a, size, tile, alpha, 0, false, true);
}

ImVec2 stats_look_border_width(ImVec2 size, float tile) {
    // draw_frame_tiles' cells (each stretched to fill) and the 4 of 16 texels edge_only draws of them
    int cols = std::max(2, (int)(size.x / tile + 0.5f)), rows = std::max(4, (int)(size.y / tile + 0.5f));
    return ImVec2(size.x / (float)cols * 0.25f, size.y / (float)rows * 0.25f);
}

ImFont *stats_look_font(bool shadow) {
    return shadow ? look.shadow : look.font[I_TEXT];
}

bool stats_view_wanted() {
    look_setup();
    bool wanted = want_now(nullptr) || two_handed_shown() || (!shot_vblanks.empty() && shot_next < shot_vblanks.size());
    if (!wanted) {
        drawn_last = false;
    }
    return wanted;
}

bool stats_view_drawn() {
    return drawn_last;
}

// the shops' TRADE and REPAIR lists: "EQUIPPED" on each row drawn whose item is worn, at the right end of the row's
// name line, in the game's font at the game's own scale. shop_draw_*_list draw row i's name at y 48 + 36 i; the
// cursor's box spans x 24 .. 296 (the trades 50 .. 268) of the 320 x 240 screen, which sits in the picture's middle
// at its full height (render_map_point). The rows come from the menu's own list (st_stats_read), so the marks follow
// the scroll exactly. Under the panels (the background list), on the 4:3 page with or without the Stats key
void shop_marks(int w, int h) {
    const PortStatsGame &g = game;
    if ((g.screen != PORT_FOCUS_SHOP_TRADE && g.screen != PORT_FOCUS_SHOP_REPAIR) || g.shop_rows <= 0) {
        return;
    }
    double pl, pt, pw, ph;
    render_window_picture(w, h, &pl, &pt, &pw, &ph);
    float k = (float)ph / 240.0f, x0 = (float)pl + ((float)pw - 320.0f * k) * 0.5f, y0 = (float)pt;
    float right = g.screen == PORT_FOCUS_SHOP_TRADE ? 261.0f : 285.0f; // (the right end of the row's figures)
    const char *mark = "EQUIPPED";
    ImFont *font = look.on ? look.font[I_GOOD] : ImGui::GetFont();
    float size = (look.on ? line_px : 12.0f) * k;
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    std::string logged_rows;
    for (int i = 0; i < g.shop_rows && i < 5; i++) {
        int id = g.shop_row_item[i], s[STATS_SLOTS];
        bool worn = worn_slots(id, s) > 0;
        logged_rows += (i ? " " : "") + std::to_string(id) + (worn ? "*" : "");
        if (!worn) {
            continue;
        }
        float tw = font->CalcTextSizeA(size, FLT_MAX, 0.0f, mark).x;
        // (the game font's glyphs have a pixel of air above: the name's top at y 48)
        ImVec2 at(std::floor(x0 + right * k - tw + 0.5f), std::floor(y0 + (48.0f + 36.0f * (float)i - 1.0f) * k + 0.5f));
        if (look.on) {
            ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
            if (pio.DrawCallback_SetSamplerNearest != nullptr) {
                dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
            }
            dl->AddText(font, size, at, IM_COL32_WHITE, mark);
            if (pio.DrawCallback_SetSamplerLinear != nullptr) {
                dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
            }
        } else {
            dl->AddText(font, size, at, ImGui::ColorConvertFloat4ToU32(c_good), mark);
        }
    }
    static std::string last;
    if (port_stats_logging()) {
        std::string all = std::string(port_stats_focus_name(g.screen)) + ": " + logged_rows + ", cursor " +
                          std::to_string(g.shop_cursor);
        if (all != last) {
            last = all;
            port_log("[stats] marks %s\n", all.c_str());
        }
    }
}

// the equip screen's item panel (menu_equip_draw_item_panel) says nothing of a weapon taking both hands: it is written
// in the panel's empty lower right corner (x 189 .. 294, y 174 .. 214 of the 320 x 240 screen), in the game's font at
// the game's own scale
// the equip screen's item panel says nothing of a weapon taking both hands: it is written in the panel's empty lower
// right corner (x 189 .. 294, y 174 .. 214 of the 320 x 240 screen), in the game's font at the game's own scale
void two_handed_note(int w, int h) {
    if (!two_handed_shown()) {
        return;
    }
    double pl, pt, pw, ph;
    render_window_picture(w, h, &pl, &pt, &pw, &ph);
    float k = (float)ph / 240.0f, x0 = (float)pl + ((float)pw - 320.0f * k) * 0.5f, y0 = (float)pt;
    ImFont *font = look.on ? look.font[I_TEXT] : ImGui::GetFont();
    float size = (look.on ? line_px : 12.0f) * k;
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
    if (look.on && pio.DrawCallback_SetSamplerNearest != nullptr) {
        dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
    }
    const char *lines[] = {"TWO-HANDED", "NO SHIELD"};
    for (int i = 0; i < 2; i++) {
        float tw = font->CalcTextSizeA(size, FLT_MAX, 0.0f, lines[i]).x;
        ImVec2 at(std::floor(x0 + 241.5f * k - tw * 0.5f + 0.5f), std::floor(y0 + (180.0f + 16.0f * (float)i) * k + 0.5f));
        dl->AddText(font, size, at, look.on ? IM_COL32_WHITE : ImGui::ColorConvertFloat4ToU32(c_text), lines[i]);
    }
    if (look.on && pio.DrawCallback_SetSamplerLinear != nullptr) {
        dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
    }
}

void stats_view_draw(int w, int h, float ui_scale) {
    Focus f;
    drawn_last = false;
    look.on = look.font[I_TEXT] != nullptr;
    two_handed_note(w, h); // (its own setting: with the panels off too)
    if (!want_now(&f)) {
        return;
    }
    // the game's look when its font is readable: sizes in game pixels (s screen pixels each, 1 at 720 lines)
    look.on = look.font[I_TEXT] != nullptr;
    shop_marks(w, h);
    log_lines.clear();
    float fs = (float)h / 720.0f * (look.on ? 1.0f : 0.75f) * (float)port_stats_option("stats_scale") / 100.0f;
    (void)ui_scale;
    float page_w = (float)h * 4.0f / 3.0f;
    float margin = ((float)w - page_w) * 0.5f;
    float pad = 6.0f * fs;
    int side = port_stats_option("stats_side");
    std::vector<Panel> places;
    bool wide = margin >= 110.0f * fs;
    if (!wide && !port_stats_toggled()) {
        return;
    }
    drawn_last = true;
    float pw = wide ? margin - pad * 2.0f : page_w * 0.42f;
    // the text shrinks until the compare's widest line fits (the margin is 0.22 of the height in 16:9, and the disc's
    // element and attribute names set the label column)
    {
        if (look.on) {
            look.s = 1.0f;
            ImGui::PushFont(look.font[I_TEXT], look_size());
        }
        float label = ImGui::CalcTextSize("Magic R").x;
        for (int e = 0; e < 6; e++) {
            label = std::max(label, ImGui::CalcTextSize((std::string(element_name(e)) + " def").c_str()).x);
        }
        float table = label + ImGui::CalcTextSize("9999").x + ImGui::CalcTextSize("+9999").x + 8.0f;
        float weight = ImGui::CalcTextSize(look.on ? "WGT 99.9/99.9 +99.9" : "Weight 99.9 / 99.9 +99.9").x + 8.0f;
        float need = std::max(table, weight) + 16.0f; // (scale 1: the item spacing and the window padding)
        if (look.on) {
            ImGui::PopFont();
            // whole game pixels where they fit (the font's 1-pixel strokes stay even; the width rounds down to whole
            // 16-pixel tiles), else smaller
            float s = std::max(1.0f, std::floor(fs + 0.5f));
            while (s > 1.0f && std::floor(pw / (16.0f * s)) * 16.0f < need) {
                s -= 1.0f;
            }
            if (std::floor(pw / 16.0f) * 16.0f < need) {
                s = pw / (need + 16.0f);
            }
            fs = s;
            look.s = fs;
            // as wide as the widest figures need (whole tiles), not the whole margin
            float t = 16.0f * s;
            pw = std::min(pw, std::max(4.0f, std::ceil(need * s / t)) * t);
            look.over_page = !wide;
        } else if (need * fs > pw) {
            fs = pw / need;
        }
    }
    float left_x = wide ? pad : (float)w - pw - pad, right_x = wide ? (float)w - margin + pad : (float)w - pw - pad;
    if (side == 1) {
        right_x = left_x;
    } else if (side == 2) {
        left_x = right_x;
    }
    float top = (float)h * (f.pick_up ? 0.2f : 0.06f); // (in play: below the HUD's HP and MP)

    StatsInput in;
    StatsDerived now, with;
    input_from(in, game.equipment);
    stats_derive(&in, &now);
    uint16_t eq[STATS_SLOTS];
    std::memcpy(eq, game.equipment, sizeof eq);
    if (f.compare) {
        stats_put(items, eq, f.slot, f.take_off ? (uint16_t)STATS_NONE : (uint16_t)f.item);
    }
    input_from(in, eq);
    stats_derive(&in, &with);

    // the item's own part: the figures with it against those with its slot empty
    StatsDerived without = with;
    int own_slot = f.slot >= 0 ? f.slot : f.item >= 0 ? stats_slot_for_category(items[f.item].category) : -1;
    if (own_slot >= 0 && !f.take_off) {
        uint16_t bare[STATS_SLOTS];
        std::memcpy(bare, eq, sizeof bare);
        if (bare[own_slot] == (uint16_t)f.item) {
            bare[own_slot] = STATS_NONE;
        }
        input_from(in, bare);
        stats_derive(&in, &without);
    }

    if (f.soul_attr >= 0) {
        soul_pod_panels(Panel{left_x, top, pw, "##stats_pod_attr"}, Panel{right_x, top, pw, "##stats_pod"}, fs,
                        f.soul_attr);
    }
    if (f.spell >= 0) {
        spell_panel(Panel{right_x, top, pw, "##stats_spell"}, fs, f, now);
    }
    if (f.kind >= 0) {
        book_panel(Panel{right_x, top, pw, "##stats_book"}, fs, f.kind, now);
    }
    if (f.status) {
        status_panel(Panel{right_x, top, pw, "##stats_status"}, fs, now);
    }
    if (f.pick_up) { // (in play: the item's own figures alone)
        if (is_equipment(items[f.item].category) || item_duration_ticks(f.item) > 0 ||
            consumable_description(f.item) != nullptr) {
            item_card(Panel{right_x, top, pw, "##stats_card"}, fs, f.item, with, without);
        }
        f.compare = false; // (no compare, no Special)
    }
    bool compare = f.compare && port_stats_option("stats_compare");
    if (compare) {
        compare_panel(Panel{right_x, top, pw, "##stats_compare"}, fs, f, now, with);
    }
    // what is not worn: USE ITEM shows the game's own description; the shop lists do not, so there the panel shows
    // that same text (no spoiler: the game shows it). An effect's duration, which no screen gives (measured: an
    // item's timer runs twice its peak, docs/STATS.md), gets a line at spoiler level 1
    if (f.pick_up) {
    } else if (f.item >= 0 && !is_equipment(items[f.item].category)) {
        int ticks = item_duration_ticks(f.item);
        const char *what = f.shop ? consumable_description(f.item) : nullptr;
        bool lasts = ticks > 0 && port_stats_option("stats_special") && port_stats_option("stats_spoilers") >= 1;
        if (what != nullptr || lasts) {
            begin_panel(Panel{left_x, top, pw, "##stats_special"}, fs);
            title(item_name(f.item));
            log_line("%s", item_name(f.item));
            if (what != nullptr) {
                line("%s", what);
            }
            if (lasts) {
                line("Lasts %s", seconds(ticks).c_str());
            }
            end_panel();
        }
    } else if (f.item >= 0 && port_stats_option("stats_special")) {
        float y = top;
        if (left_x == right_x && compare) {
            ImGuiWindow *cw = ImGui::FindWindowByName("##stats_compare");
            y = cw != nullptr ? top + cw->Size.y + pad : (float)h * 0.6f;
        }
        special_panel(Panel{left_x, y, pw, "##stats_special"}, fs, f, with, without, compare);
    }
    if (port_stats_logging()) {
        std::string all = std::string(f.where) + " " + std::to_string(f.item) + ": ";
        for (size_t i = 0; i < log_lines.size(); i++) {
            all += (i ? " | " : "") + log_lines[i];
        }
        if (all != logged) {
            logged = all;
            port_log("[stats] panel %s\n", all.c_str());
        }
    }
}

// ---- the F1 Guide tab ---------------------------------------------------------------------------------------------
// How the game works, from the decomp (docs/STATS.md, "The game's formulas"). Our words; {A0}..{A13} are the
// attributes' short names, {E0}..{E5} the elements' and {D0}..{D2} the weapon damage kinds', off the disc.
namespace {

std::string guide_expand(const char *text) {
    std::string out;
    for (const char *p = text; *p != 0; p++) {
        int n = 0, len = 0;
        if (p[0] == '{' && (p[1] == 'A' || p[1] == 'E' || p[1] == 'D') && std::sscanf(p + 2, "%d}%n", &n, &len) == 1 &&
            len > 0) {
            out += p[1] == 'A' ? attribute_short(n % 14) : p[1] == 'E' ? element_name(n % 6) : damage_kind_name(n % 3);
            p += 1 + len;
            continue;
        }
        out += *p;
    }
    return out;
}

struct GuideTopic {
    const char *title;
    const char *const *lines;
    int count;
};

const char *const guide_attributes[] = {
    "Max HP = {A0} x 5 + {A1} + {A2} + {A3} + {A4} + {A5} + {A6}. Max MP = {A7} x 5 + {A8} + {A9} + {A10} + "
    "{A11} + {A12} + {A13}.",
    "Physical base = max HP / 80; magic base = max MP / 80. Both feed most figures below.",
    "{D0} / {D1} / {D2} attack = physical base + the gear's bonus to that attribute / 2. Points you place in "
    "{A4}, {A5}, {A6} add only max HP.",
    "Defence = physical base + ({A2} - the shield's {A2}) / 4. Magic defence = magic base + ({A9} - the shield's "
    "{A9}) / 4. A raised shield adds its own defences.",
    "Element defence = ({A11} for {E0}/{E1}, {A12} for {E2}/{E3}, {A13} for {E4}/{E5}) / 4 + the armour's "
    "element, all / 7.",
    "Impact resistance = {A3} / 16 + 50. Recovery = {A10} / 16 + 50. Attack speed figure = {A1} / 8 + 100; magic "
    "speed figure = {A8} / 8 + 100.",
    "{A1} also makes swings and bow draws faster: +1% per 16.",
};
const char *const guide_damage[] = {
    "Your hit on a creature: for each of the 9 damage kinds ({D0}, {D1}, {D2}, then the elements) with level L "
    "against its weight R: L x 50000 / (R x (1000 - L)), summed.",
    "Then x the swing's gauge / 5120 (full gauge: x1), x3 for a spell, x1.5 with an attack boost, x2 for a "
    "dead-centre close hit, and the double damage roll.",
    "A spell's element level = magic base + the spell's power + its attribute / 6 ({A11} for {E0} and {E1}, "
    "{A12} for {E2} and {E3}, {A13} for {E4} and {E5}).",
    "A hit on you: each of {D0}/{D1}/{D2} with level L against your defence K: L x 32500 / (K x (650 - L)); each "
    "element against magic defence + that element's defence the same way (at least 1, {E2} can be 0).",
    "Wards: {E0} and {E3} damage / 4; {E2} none.",
};
const char *const guide_elements[] = {
    "A creature's weight per damage kind decides what hurts it: damage goes as 1 / weight, 50 is usual. The "
    "creature book's panel lists Weak (40 or less) and Strong (63 or more).",
    "Your element defences: see Attributes. A raised shield of an element adds half its amount to that defence.",
    "A weapon's element: only a {E5} weapon's counts, and it hits as {E0} (magic base + its amount / 2, + 1/4 "
    "of matching gear); other weapon elements add nothing. The Weapon Elements fix makes each count as itself.",
};
const char *const guide_durability[] = {
    "Weapon: each hit adds wear: 3 if it took under 1/4 of the creature's max HP, 2 under 1/2, 1 under all of it. "
    "Every 7 wear costs 1 durability.",
    "Armour: a hit of 1/20 of your max HP or more adds (damage x 10 / max HP + 1) x 2 wear; every 5 costs 1 "
    "durability of a worn piece. With the shield raised the shield takes most of it. Acid doubles it.",
    "Rings: 1 durability a cast; a ring at 0 casts nothing.",
    "Repair (shop): price x 2/3 x the durability missing, paid in HP. Broken (0): twice that.",
};
const char *const guide_weight[] = {
    "Weight limit = max HP / 12 + 120 (the menus show weights x 100 / 454).",
    "Over the limit you walk slower: top speed - the excess / 5, down to standing still.",
};
const char *const guide_regen[] = {
    "HP and MP come back only from gear with regeneration: 1 point every 100 / (the bonus sum) ticks, rounded "
    "down (20 ticks a second), and only while below half. Past a sum of 50 that is every tick, 20 a second: more "
    "regeneration gear adds nothing.",
    "Drain gear returns a share of the damage you deal.",
};
const char *const guide_ailments[] = {
    "Paralysis, darkness, slow and curse: resisted about (physical base / 20 + {A13} x 3 / 80 + {E5} defence x 60 / "
    "255) % of the time. Poison the same with {A12} and {E2} defence.",
    "Lengths (at recovery 53, no gear): paralysis 7.5 s, slow 30 s, darkness 60 s, poison 60 s, curse 10 min. "
    "Each recovery point above 53 takes about 0.85% off (not curse); gear that shortens ailments scales them too.",
    "Slow and curse lower your figures while they last.",
};
const char *const guide_gauges[] = {
    "A swing's power is its gauge: a full gauge (5120) deals full damage; swinging early deals less.",
    "Magic: casting needs a full gauge. After a cast it waits 0.75 s, then refills in 1.8 s: about 2.5 s at "
    "any {A8} (the Focus and Speed Gauges fix lets {A8} shorten it).",
};
const char *const guide_double[] = {
    "Gear with double damage gives 5% a point of its bonus sum; a hit that rolls under it does x2.",
};
const char *const guide_soul[] = {
    "Killing a creature adds its kill bonuses (the book's second page) to your attributes at once.",
    "A Soul Pod gives points to place: each one goes in as soon as you place it, there is no taking it back.",
    "Each point raises max HP or MP by 1 ({A0} and {A7}: 5) and whatever that attribute feeds (Attributes).",
};

const GuideTopic guide_topics[] = {
    {"Attributes", guide_attributes, IM_ARRAYSIZE(guide_attributes)},
    {"Damage", guide_damage, IM_ARRAYSIZE(guide_damage)},
    {"Elements", guide_elements, IM_ARRAYSIZE(guide_elements)},
    {"Durability and repair", guide_durability, IM_ARRAYSIZE(guide_durability)},
    {"Weight", guide_weight, IM_ARRAYSIZE(guide_weight)},
    {"Regeneration", guide_regen, IM_ARRAYSIZE(guide_regen)},
    {"Ailments", guide_ailments, IM_ARRAYSIZE(guide_ailments)},
    {"Gauges and recast", guide_gauges, IM_ARRAYSIZE(guide_gauges)},
    {"Double damage", guide_double, IM_ARRAYSIZE(guide_double)},
    {"Soul Pods and kills", guide_soul, IM_ARRAYSIZE(guide_soul)},
};

} // namespace

std::vector<StatsGuideTopic> stats_guide() {
    std::vector<StatsGuideTopic> out;
    for (const GuideTopic &t : guide_topics) {
        StatsGuideTopic topic{t.title, {}};
        for (int i = 0; i < t.count; i++) {
            topic.lines.push_back(guide_expand(t.lines[i]));
        }
        out.push_back(std::move(topic));
    }
    return out;
}

void stats_guide_tab() {
    for (const GuideTopic &t : guide_topics) {
        if (ImGui::CollapsingHeader(t.title, &t == guide_topics ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
            ImGui::Indent();
            for (int i = 0; i < t.count; i++) {
                ImGui::Bullet();
                ImGui::TextWrapped("%s", guide_expand(t.lines[i]).c_str());
            }
            ImGui::Unindent();
        }
    }
}

int stats_view_parse_option(int argc, char **argv, int *i) {
    if (std::strcmp(argv[*i], "--stats-shot") != 0 || *i + 1 >= argc) {
        return 0;
    }
    char text[1024];
    std::snprintf(text, sizeof text, "%s", argv[++*i]);
    for (char *item = std::strtok(text, ","); item != nullptr; item = std::strtok(nullptr, ",")) {
        shot_vblanks.push_back((unsigned int)std::strtoul(item, nullptr, 10));
    }
    return 1;
}

bool stats_view_has_shots() {
    return !shot_vblanks.empty();
}

const char *stats_view_shot_due() {
    if (shot_next >= shot_vblanks.size() || port_vblank_count < shot_vblanks[shot_next]) {
        return nullptr;
    }
    std::snprintf(shot_name, sizeof shot_name, "stats_%06u", shot_vblanks[shot_next]);
    return shot_name;
}

void stats_view_shot_done() {
    shot_next++;
}
