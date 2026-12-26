// The game's menu font and window tiles in the menu's ImGui atlas, read at run time (nothing of the game's in the repo):
// port/ui/game_look.h.
//
// The font is STAT.T member 0's picture (port/platform/names.c), drawn the way the game draws text: each texel times
// the tint / 128. The frame is ui_draw_window's (decomp src/game/ui/ui_draw.c): 16x16 tiles of the menu page at VRAM
// 576,256 (v 144), CLUT 544,504, half see-through, over a darkening wash.
#include "game_look.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "imgui.h"
#include "imgui_internal.h"

extern "C" {
#include <port/names.h>
extern unsigned short vram_store[1024 * 512]; // (port/render/vram_store.h: the game's VRAM as it stands)
}

namespace {

enum Ink { I_TEXT, I_DIM, I_TITLE, I_COUNT };
// the tints are the game's menu text colours (decomp src/game/ui)
const int ink_tint[I_COUNT][3] = {
    {128, 128, 128}, // values: the font's own pale colour
    {96, 96, 96},    // labels: the game's neutral grey text style
    {124, 64, 0},    // titles: the menu cursor's orange
};

struct Look {
    ImGuiContext *context = nullptr; // (the fonts belong to the context's atlas: forgotten with it, look_context_lost)
    bool tried = false;
    ImFont *font[I_COUNT] = {};
    ImFont *shadow = nullptr; // the font's texels in black (stats_look_font: the minimap's area name's outline)
    ImFontAtlasRectId tiles = ImFontAtlasRectId_Invalid; // 8 tiles (u 80..207) side by side, 128 x 16
    ImTextureData *tiles_texture = nullptr;              // the atlas texture they were written into
    int tiles_texture_id = 0;
    unsigned int tiles_hash = 0;
    bool tiles_ok = false;
    ImU32 body = 0; // the window's body: the middle tile's (u 96) texel, its colour and its alpha (half-transparent)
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

// the context goes (the Graphics API switches). Its address alone does not tell: the next one may be put at the same
void look_context_lost(ImGuiContext *, ImGuiContextHook *) {
    look = Look();
}

// before NewFrame (the atlas is locked in a frame): the fonts once the disc's font is readable, the tiles
void look_setup() {
    ImGuiContext *context = ImGui::GetCurrentContext();
    if (context != look.context) {
        look = Look();
        look.context = context;
        if (context != nullptr) {
            ImGuiContextHook hook;
            hook.Type = ImGuiContextHookType_Shutdown;
            hook.Callback = look_context_lost;
            ImGui::AddContextHook(context, &hook);
        }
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

// a window frame at a, size about whole tiles of t pixels (each tile stretched a little to fill it exactly): a black
// wash of `wash` (0: none), then the tiles as ui_draw_window lays them, the middle ones too when `middle`; all at
// `alpha`. `edge_only`: of the outer ring's tiles only their outer quarter (the frame's lines: every texel of the tiles
// is the window's half-transparent body, the lines are the outer 4 of 16), nothing inside it. Also the full map's
// window and the minimap's border (port/ui/map_style.cpp, port/ui/status_view.cpp: stats_look_box, stats_look_border)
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

} // namespace

void game_look_ready() {
    look_setup();
}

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

ImFont *stats_look_ink(StatsInk ink) {
    return look.font[ink == STATS_INK_DIM ? I_DIM : ink == STATS_INK_TITLE ? I_TITLE : I_TEXT];
}

