// The game's look for the automap (port/ui/map_style.h)
#include "map_style.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>

#include "imgui_internal.h" // (RegisterUserTexture)

#include "game_art.h"
#include "key_pictures.h"
#include "pad_glyph_fonts.h"
#include "stats_view.h"
#include "ui_files.h"

extern "C" {
#include <port/names.h>
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace map_style {

namespace {

using player_menu::ArtImage;

// ---- Textures ----------------------------------------------------------------------------------------------------
struct Texture {
    ImTextureData data;
    int width = 0, height = 0; // of the art, in its own pixels (the texture may be `grown` times that)
};
std::map<std::string, std::unique_ptr<Texture>> textures; // by name; a null one: there is no such picture
std::vector<std::unique_ptr<Texture>> dying;              // let go, until the backend has destroyed them
std::string window_name;                                  // the window's picture kept (one size at a time)

const int GROWN = 4; // the copies' size, for a size that is not whole

std::unique_ptr<Texture> texture_of(const ArtImage &image, int by) {
    auto t = std::make_unique<Texture>();
    t->width = image.width;
    t->height = image.height;
    t->data.Create(ImTextureFormat_RGBA32, image.width * by, image.height * by);
    for (int y = 0; y < image.height * by; y++) {
        unsigned char *row = (unsigned char *)t->data.GetPixelsAt(0, y);
        for (int x = 0; x < image.width * by; x++) {
            std::memcpy(row + x * 4, &image.rgba[(size_t(y / by) * size_t(image.width) + size_t(x / by)) * 4], 4);
        }
    }
    t->data.UseColors = true;
    ImGui::RegisterUserTexture(&t->data);
    return t;
}

void free_dead() {
    for (size_t i = 0; i < dying.size();) {
        if (dying[i]->data.Status == ImTextureStatus_Destroyed) {
            ImGui::UnregisterUserTexture(&dying[i]->data);
            dying.erase(dying.begin() + (long)i);
        } else {
            i++;
        }
    }
}

// the disc's (or the drawn) picture of that name, nullptr when there is none
Texture *art(const std::string &name, int by) {
    auto found = textures.find(name);
    if (found == textures.end()) {
        std::unique_ptr<Texture> made;
        std::optional<ArtImage> image = player_menu::key_picture(name);
        if (!image) {
            image = player_menu::game_art(name);
        }
        if (image) {
            made = texture_of(*image, by);
        }
        found = textures.emplace(name, std::move(made)).first;
    }
    return found->second.get();
}

// ---- The icons ---------------------------------------------------------------------------------------------------
// each a drawing 11 or so pixels wide and one of 7 or so. '#' the icon's colour, '+' lighter, '-' darker, 'w' white,
// 'o' a dark hole; a dark outline goes round it all
struct Drawing {
    unsigned char colour[3];
    std::vector<const char *> big, small;
};

const Drawing &drawing(int which) {
    static const Drawing all[ICON_COUNT] = {
        // a way out: a pale diamond with a dark way through it
        {{200, 210, 224},
         {".....w.....", "....ww#....", "...www##...", "..wwww###..", ".wwwooo###.", "wwwwooo####", ".wwwooo##-.",
          "..www###-..", "...w###-...", "....##-....", ".....-....."},
         {"...w...", "..ww#..", ".www##.", "wwwo###", ".w###-.", "..##-..", "...-..."}},
        // a save point: a crystal standing on a foot
        {{64, 200, 220},
         {"...w...", "..w+#..", ".w++##.", ".w++##.", ".w++##.", ".w++##.", ".++#--.", "..+#-..", "...-...", ".+###-.",
          "+####--"},
         {"..w..", ".w+#.", ".w+#.", ".w+#.", ".+#-.", "..-..", "+###-"}},
        // a healing point: a cross
        {{72, 200, 88},
         {"...+++...", "...+##...", "...+##...", "+++###+++", "+#######-", "+##------", "...##-...", "...##-...",
          "...---..."},
         {"..++#..", "..+##..", "+++##++", "+#####-", "+-##---", "..##-..", "..---.."}},
        // a message stone: a tablet with writing on it
        {{150, 156, 166},
         {".+++++.", "+#####-", "+#ooo#-", "+#####-", "+#ooo#-", "+#####-", "+#oo##-", "+#####-", "-------"},
         {".+++.", "+###-", "+ooo-", "+###-", "+ooo-", "-----"}},
        // an item: a tied pouch
        {{240, 192, 48}, {"..#+#..", "...-...", "..+##..", ".+w###.", "+w####-", "+#####-", ".-----."},
         {".#+#.", "..-..", ".w##.", "w###-", ".---."}},
        // a person: a head and shoulders, white round them
        {{248, 72, 168},
         {"...www...", "..w+++w..", "..w+##w..", "..w###w..", "...www...", ".wwwwwww.", "ww+###-ww", "w+####--w",
          "w+####--w"},
         {"..www..", ".w+##w.", ".w##-w.", "..www..", "ww###ww", "w+##--w"}},
        // a creature: a horned skull
        {{232, 48, 40},
         {"+.......#", "+#.+##.##", ".+#####-.", ".+######.", ".#oo#oo#.", ".#oo#oo-.", ".###o##-.", "..####-..",
          "..#o#o-.."},
         {"+.....#", "+#+####", ".+###-.", ".#o#o-.", ".####-.", "..#o-.."}},
        // the map changes here: a cracked course of bricks
        {{176, 88, 232},
         {"++++o++++++", "###oo##o###", "ooooooooooo", "#o####o##oo", "-o---oo----"},
         {"+++o+++++", "##oo##o##", "---o--o--"}},
        // a deadly floor: a warning triangle
        {{248, 200, 40},
         {".....+.....", "....+##....", "....+##....", "...+#o##...", "...+#o##...", "..+##o###..", "..+##o###..",
          ".+#######-.", ".+###o###-.", "+----------"},
         {"...+...", "..+##..", "..+o#..", ".+#o##.", ".+####-", "+##o#--"}},
        // a key slot: a plate with a keyhole
        {{216, 60, 48},
         {"+++++++", "+#####-", "+#ooo#-", "+#ooo#-", "+##o##-", "+##o##-", "+#ooo#-", "+#####-", "-------"},
         {"+++++", "+ooo-", "+ooo-", "+#o#-", "+ooo-", "-----"}},
        // a mechanism: a cog
        {{204, 124, 44},
         {"...+++...", ".+.+##.#.", "..+####..", "+++ooo###", "+##ooo##-", "###ooo#--", "..####-..", ".#.##-.-.",
          "...---..."},
         {"..+.#..", ".++##..", "++ooo##", ".#ooo#.", "##ooo--", "..##-..", "..#.-.."}},
        // a chest (or a switch): a banded box with a clasp
        {{204, 124, 44},
         {".+++++++.", "+#o###o#-", "+#o###o#-", "ooooooooo", "+#owwwo#-", "+#o#w#o#-", "+#o###o#-", "---------"},
         {".+++++.", "+o###o-", "ooowooo", "+o#w#o-", "+o###o-", "-------"}},
        // the same, locked
        {{216, 60, 48},
         {".+++++++.", "+#o###o#-", "+#o###o#-", "ooooooooo", "+#owwwo#-", "+#owowo#-", "+#owwwo#-", "---------"},
         {".+++++.", "+o###o-", "ooowooo", "+owwwo-", "+o#w#o-", "-------"}},
        // a hint: a question mark
        {{48, 128, 232},
         {".#####.", "##www##", "#w###w#", "####ww#", "###w###", "#######", "###w###", ".-----."},
         {"#www#", "###w#", "##w##", "#####", "--w--"}},
    };
    return all[which];
}

const int ICON_CELL = 16;

// an icon's drawing into image at (x0, y0), centred in its cell
void draw_icon(ArtImage &image, int x0, int y0, const Drawing &d, bool small, bool hollow) {
    const std::vector<const char *> &rows = small ? d.small : d.big;
    int w = (int)std::strlen(rows[0]), h = (int)rows.size();
    int ox = (ICON_CELL - w) / 2, oy = (ICON_CELL - h) / 2;
    auto at = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < w && y < h && rows[(size_t)y][x] != 0 ? rows[(size_t)y][x] : '.';
    };
    auto body = [&](int x, int y) { return at(x, y) != '.' && at(x, y) != ' '; };
    for (int y = -1; y <= h; y++) {
        for (int x = -1; x <= w; x++) {
            uint8_t *out = &image.rgba[(size_t(y0 + oy + y) * size_t(image.width) + size_t(x0 + ox + x)) * 4];
            char c = at(x, y);
            if (!body(x, y)) {
                bool beside = false;
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        beside |= body(x + dx, y + dy);
                    }
                }
                if (beside) {
                    out[0] = 4, out[1] = 5, out[2] = 9, out[3] = 230; // (the outline)
                }
                continue;
            }
            float r = d.colour[0], g = d.colour[1], b = d.colour[2];
            auto mix = [&](float to, float by) {
                r += (to - r) * by, g += (to - g) * by, b += (to - b) * by;
            };
            if (hollow) {
                bool rim = !body(x - 1, y) || !body(x + 1, y) || !body(x, y - 1) || !body(x, y + 1);
                if (!rim && c != 'o') {
                    r = 10, g = 12, b = 18;
                }
            } else if (c == 'o') {
                r = 12, g = 12, b = 20;
            } else if (c == '+') {
                mix(255.0f, 0.4f);
            } else if (c == 'w') {
                r = g = b = 250;
            } else if (c == '-') {
                mix(0.0f, 0.38f);
            }
            out[0] = (uint8_t)r, out[1] = (uint8_t)g, out[2] = (uint8_t)b, out[3] = 255;
        }
    }
}

// ---- The sheet: the font's glyphs and the icons in one texture -----------------------------------------------------
const int CELL = 14, COLUMNS = 16, FIRST = 32, CHARS = 96; // (a glyph's 12 and air)
const int ICONS_Y = CELL * (CHARS / COLUMNS), SHEET_W = 256, SHEET_H = ICONS_Y + ICON_CELL * 4 + 2;
int advance[CHARS];  // each character's width in the font's pixels, 0: not in the font
bool font_read;

int cell_of(int which, bool small, bool hollow) { // (56 cells: four rows of 16)
    return which * 4 + (small ? 1 : 0) + (hollow ? 2 : 0);
}

Texture *sheet() {
    auto found = textures.find("sheet");
    if (found != textures.end()) {
        return found->second.get();
    }
    ArtImage image;
    image.width = SHEET_W;
    image.height = SHEET_H;
    image.rgba.assign(size_t(SHEET_W) * SHEET_H * 4, 0);
    font_read = false;
    for (int i = 0; i < CHARS; i++) {
        unsigned short px[12 * 12];
        int w = 0, h = 0;
        advance[i] = 0;
        if (st_names_font_glyph(0, FIRST + i, px, &w, &h) != 0 || w <= 0 || w > 12 || h > 12) {
            continue;
        }
        advance[i] = w;
        font_read = true;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                unsigned int c = px[y * w + x];
                uint8_t *out = &image.rgba[(size_t(i / COLUMNS * CELL + 1 + y) * SHEET_W + size_t(i % COLUMNS * CELL + 1 + x)) * 4];
                if (c != 0) {
                    out[0] = (uint8_t)((c & 31) << 3), out[1] = (uint8_t)((c >> 5 & 31) << 3);
                    out[2] = (uint8_t)((c >> 10 & 31) << 3), out[3] = 255;
                }
            }
        }
    }
    advance[0] = 6; // (a space: a half-width cell)
    for (int i = 0; i < ICON_COUNT; i++) {
        for (int k = 0; k < 4; k++) {
            int cell = cell_of(i, (k & 1) != 0, (k & 2) != 0);
            draw_icon(image, cell % 16 * ICON_CELL, ICONS_Y + 1 + cell / 16 * ICON_CELL, drawing(i), (k & 1) != 0,
                      (k & 2) != 0);
        }
    }
    return textures.emplace("sheet", texture_of(image, GROWN)).first->second.get();
}

// ---- What is drawn into ---------------------------------------------------------------------------------------------
ImDrawList *dl;
bool smooth;    // the sampler now
ImFont *cabin;

void sampler(bool linear) {
    if (linear == smooth) {
        return;
    }
    smooth = linear;
    ImGuiPlatformIO &io = ImGui::GetPlatformIO();
    ImDrawCallback cb = linear ? io.DrawCallback_SetSamplerLinear : io.DrawCallback_SetSamplerNearest;
    if (cb != nullptr) {
        dl->AddCallback(cb, nullptr);
    }
}

bool whole(float scale) {
    return std::fabs(scale - std::floor(scale + 0.5f)) < 0.001f;
}

void image(Texture *t, ImVec2 lo, ImVec2 hi, float u0, float v0, float u1, float v1, ImU32 tint) {
    dl->AddImage(t->data.GetTexRef(), lo, hi, ImVec2(u0 / (float)t->width, v0 / (float)t->height),
                 ImVec2(u1 / (float)t->width, v1 / (float)t->height), tint);
}

// the character drawn for c: a capital for a small letter, and for one the font does not have the nearest it has
int drawn_char(unsigned char c) {
    int n = c >= 'a' && c <= 'z' ? c - 32 : c;
    auto has = [](int k) { return k >= FIRST && k < FIRST + CHARS && advance[k - FIRST] > 0; };
    if (has(n)) {
        return n;
    }
    const char *instead = n == ';' ? ",." : n == '[' ? "(" : n == ']' ? ")" : n == '_' ? "-" : "";
    for (; *instead != 0; instead++) {
        if (has(*instead)) {
            return *instead;
        }
    }
    return has('?') ? '?' : ' ';
}

} // namespace

// ---- Set up ------------------------------------------------------------------------------------------------------
void load_fonts() {
    cabin = nullptr;
    for (int i = 0; i < ui_file_count; i++) {
        if (std::strcmp(ui_files[i].name, "Cabin-Regular.ttf") == 0) {
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false; // (the program's own bytes)
            std::strncpy(config.Name, "Cabin", sizeof config.Name - 1);
            cabin = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(ui_files[i].data),
                                                               (int)ui_files[i].size, 18.0f, &config);
        }
    }
    if (cabin == nullptr) {
        port_log("[automap] Cabin did not load: the map's sentences are in the menu's font\n");
    }
}

void context_lost() {
    // (the backend has destroyed what it made of them)
    for (auto &[name, t] : textures) {
        if (t != nullptr && t->data.RefCount > 0) {
            ImGui::UnregisterUserTexture(&t->data);
        }
    }
    for (auto &t : dying) {
        if (t->data.RefCount > 0) {
            ImGui::UnregisterUserTexture(&t->data);
        }
    }
    textures.clear();
    dying.clear();
    window_name.clear();
    cabin = nullptr;
}

void begin(ImDrawList *list, float scale) {
    dl = list;
    free_dead();
    sheet();
    smooth = true; // (ImGui's own)
    sampler(!whole(scale));
}

void end() {
    sampler(true);
    dl = nullptr;
}

ImU32 faded(ImU32 c, float alpha) {
    alpha = alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
    return (c & ~IM_COL32_A_MASK) | ((ImU32)((float)(c >> IM_COL32_A_SHIFT) * alpha + 0.5f) << IM_COL32_A_SHIFT);
}

// ---- Text --------------------------------------------------------------------------------------------------------
float text_width(const char *s, float scale) {
    sheet();
    float w = 0.0f;
    for (; *s != 0; s++) {
        w += (float)advance[drawn_char((unsigned char)*s) - FIRST];
    }
    return w * scale;
}

void text(float x, float y, float scale, ImU32 colour, const char *s, Edge edge) {
    Texture *t = sheet();
    if (!font_read) { // (no disc's font: there is no map either)
        note(x, y, 12.0f * scale, colour, s);
        return;
    }
    x = std::floor(x + 0.5f);
    y = std::floor(y + 0.5f);
    sampler(!whole(scale));
    dl->PushTexture(t->data.GetTexRef());
    auto line = [&](float dx, float dy, ImU32 c) {
        float at = x + dx;
        for (const char *p = s; *p != 0; p++) {
            int i = drawn_char((unsigned char)*p) - FIRST;
            if (i != 0) {
                float u = (float)(i % COLUMNS * CELL + 1), v = (float)(i / COLUMNS * CELL + 1), w = (float)advance[i];
                dl->PrimReserve(6, 4);
                dl->PrimRectUV(ImVec2(at, y + dy), ImVec2(at + w * scale, y + dy + 12.0f * scale),
                               ImVec2(u / SHEET_W, v / SHEET_H), ImVec2((u + w) / SHEET_W, (v + 12.0f) / SHEET_H), c);
            }
            at += (float)advance[i] * scale;
        }
    };
    float o = std::max(1.0f, std::floor(scale + 0.5f));
    ImU32 black = faded(IM_COL32(0, 2, 6, 225), (float)(colour >> IM_COL32_A_SHIFT) / 255.0f);
    if (edge == EDGE_OUTLINE) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (dx != 0 || dy != 0) {
                    line((float)dx * o, (float)dy * o, black);
                }
            }
        }
    } else if (edge == EDGE_SHADOW) {
        line(o, o, black);
    }
    line(0.0f, 0.0f, colour);
    dl->PopTexture();
}

std::vector<std::string> wrapped(const char *s, float scale, float width) {
    std::vector<std::string> out;
    std::string line, word;
    auto put_word = [&]() {
        if (word.empty()) {
            return;
        }
        std::string longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && text_width(longer.c_str(), scale) > width) {
            out.push_back(line);
            line = word;
        } else {
            line = longer;
        }
        word.clear();
    };
    for (; *s != 0; s++) {
        if (*s == ' ') {
            put_word();
        } else if (*s == '\n') {
            put_word();
            out.push_back(line);
            line.clear();
        } else {
            word += *s;
        }
    }
    put_word();
    out.push_back(line);
    return out;
}

// ---- Sentences ---------------------------------------------------------------------------------------------------
ImVec2 note_size(const char *s, float size, float wrap) {
    ImFont *font = cabin != nullptr ? cabin : ImGui::GetFont();
    return font->CalcTextSizeA(size, FLT_MAX, wrap, s);
}

void note(float x, float y, float size, ImU32 colour, const char *s, float wrap) {
    ImFont *font = cabin != nullptr ? cabin : ImGui::GetFont();
    bool was = smooth;
    sampler(true);
    ImVec2 at(std::floor(x + 0.5f), std::floor(y + 0.5f));
    dl->AddText(font, size, ImVec2(at.x + 1, at.y + 1), faded(IM_COL32(0, 0, 0, 230), (float)(colour >> 24) / 255.0f), s,
                nullptr, wrap);
    dl->AddText(font, size, at, colour, s, nullptr, wrap);
    sampler(was);
}

// ---- Pieces ------------------------------------------------------------------------------------------------------
void window(ImVec2 lo, ImVec2 hi, float scale) {
    // the art in its own pixels: a window that size, but no wider than it is made (640): a wider one's middle repeats
    int w = std::max(48, (int)((hi.x - lo.x) / scale + 0.5f)), h = std::min(480, std::max(64, (int)((hi.y - lo.y) / scale + 0.5f)));
    int made = std::min(w, 640);
    std::string name = "window:" + std::to_string(made) + "x" + std::to_string(h);
    if (name != window_name) {
        auto old = textures.find(window_name);
        if (old != textures.end()) {
            if (old->second != nullptr) {
                old->second->data.WantDestroyNextFrame = true;
                dying.push_back(std::move(old->second));
            }
            textures.erase(old);
        }
        window_name = name;
    }
    Texture *t = art(name, 1);
    if (t == nullptr) {
        stats_look_box(dl, lo, ImVec2(hi.x - lo.x, hi.y - lo.y), 16.0f * scale, 1.0f, 0);
        return;
    }
    bool was = smooth;
    sampler(false);
    float sx = (hi.x - lo.x) / (float)w; // (within half a pixel of `scale`)
    auto strip = [&](int at, int from, int n) {
        image(t, ImVec2(lo.x + (float)at * sx, lo.y), ImVec2(lo.x + (float)(at + n) * sx, hi.y), (float)from, 0.0f,
              (float)(from + n), (float)h, IM_COL32_WHITE);
    };
    if (w == made) {
        strip(0, 0, w);
    } else {
        const int end = 160; // (whole tiles of 16)
        strip(0, 0, end);
        for (int x = end; x < w - end; x += 320) {
            strip(x, end, std::min(320, w - end - x));
        }
        strip(w - end, made - end, end);
    }
    sampler(was);
}

void panel(ImVec2 lo, ImVec2 hi, float scale) {
    // the window's body, dark at its top and bottom as the game's bevel has it, and its border's two lines
    ImU32 mid = IM_COL32(17, 21, 28, 244), edge = IM_COL32(5, 8, 14, 248);
    float y = (lo.y + hi.y) * 0.5f;
    dl->AddRectFilledMultiColor(lo, ImVec2(hi.x, y), edge, edge, mid, mid);
    dl->AddRectFilledMultiColor(ImVec2(lo.x, y), hi, mid, mid, edge, edge);
    auto frame = [&](float in, ImU32 light, ImU32 dark) {
        ImVec2 a(lo.x + in, lo.y + in), b(hi.x - in, hi.y - in);
        dl->AddRectFilled(a, ImVec2(b.x, a.y + scale), light);
        dl->AddRectFilled(ImVec2(a.x, a.y + scale), ImVec2(a.x + scale, b.y), light);
        dl->AddRectFilled(ImVec2(a.x + scale, b.y - scale), b, dark);
        dl->AddRectFilled(ImVec2(b.x - scale, a.y + scale), ImVec2(b.x, b.y - scale), dark);
    };
    frame(0.0f, IM_COL32(56, 62, 72, 255), IM_COL32(40, 44, 54, 255));
    frame(scale, IM_COL32(12, 14, 20, 255), IM_COL32(12, 14, 20, 255));
    frame(scale * 2.0f, IM_COL32(96, 104, 116, 255), IM_COL32(72, 78, 90, 255));
}

float heading(float x, float y, float scale, float width, const char *s) {
    text(x, y, scale, INK_TITLE, s);
    float ry = std::floor(y + 13.0f * scale + 0.5f), thick = std::max(1.0f, std::floor(scale * 0.5f + 0.5f));
    dl->AddRectFilled(ImVec2(std::floor(x), ry), ImVec2(std::floor(x + width), ry + thick), RULE);
    return 13.0f * scale + thick;
}

void lens(ImVec2 lo, ImVec2 hi, ImU32 colour, float inset, float pixel) {
    ImVec2 uv = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    ImU32 clear = colour & ~IM_COL32_A_MASK, low = faded(colour, 0.85f);
    dl->PrimReserve(6, 4);
    ImDrawIdx i = (ImDrawIdx)dl->_VtxCurrentIdx;
    for (int k : {0, 1, 2, 0, 2, 3}) {
        dl->PrimWriteIdx((ImDrawIdx)(i + k));
    }
    dl->PrimWriteVtx(ImVec2(lo.x + inset, lo.y), uv, clear);
    dl->PrimWriteVtx(ImVec2(hi.x - inset, lo.y), uv, clear);
    dl->PrimWriteVtx(ImVec2(hi.x, hi.y - pixel), uv, low);
    dl->PrimWriteVtx(ImVec2(lo.x, hi.y - pixel), uv, low);
    // its bottom edge, the brightest
    auto brighter = [&](int shift) { return std::min(255u, ((colour >> shift) & 0xFF) * 5 / 4); };
    dl->AddRectFilled(ImVec2(lo.x, hi.y - pixel), hi, IM_COL32(brighter(0), brighter(8), brighter(16), colour >> 24));
}

float key(float x, float y, float scale, const char *name, bool draw) {
    player_menu::PadLook look = player_menu::current_pad_look();
    player_menu::KeyCap cap = player_menu::key_cap(name, look);
    if (cap.width <= 0) {
        return 0.0f;
    }
    x = std::floor(x + 0.5f);
    y = std::floor(y + 0.5f);
    if (cap.pad_class != nullptr) { // (a controller's in a Kenney look: smooth, from its font)
        bool was = smooth;
        if (draw) {
            sampler(true);
        }
        // (draw_pad_prompt writes at a text line's top: a line whose capitals' middle is the key's)
        ImVec2 at(draw ? x + scale : -10000.0f, y + 1.5f * scale);
        float w = player_menu::draw_pad_prompt(dl, at, 12.0f * scale, IM_COL32(224, 224, 224, 255), look, {name}, "");
        if (draw) {
            sampler(was);
        }
        return w + scale;
    }
    // a key's label is written at the text's own size, so the key is as wide as it needs
    float label_w = cap.label.empty() ? 0.0f : text_width(cap.label.c_str(), 1.0f);
    bool keyboard = cap.picture.rfind("keycap:", 0) == 0;
    if (keyboard) {
        cap.width = std::min(96, std::max(cap.width, ((int)label_w + 7 + 3) / 4 * 4));
        cap.picture = "keycap:" + std::to_string(cap.width);
    }
    float w = (float)cap.width * scale;
    if (!draw) {
        return w;
    }
    sampler(!whole(scale));
    if (Texture *t = art(cap.picture, GROWN)) {
        image(t, ImVec2(x, y), ImVec2(x + w, y + (float)cap.height * scale), 0.0f, 0.0f, (float)t->width, (float)t->height,
              IM_COL32_WHITE);
    }
    if (!cap.label.empty()) {
        // (its last letter ends in a pixel of air)
        text(x + std::floor((w - (label_w - 1.0f) * scale) * 0.5f), y + (keyboard ? 0.0f : 1.0f) * scale, scale,
             IM_COL32(255, 255, 255, 255), cap.label.c_str(), EDGE_NONE);
    }
    return w;
}

float key_picture(ImDrawList *list, float x, float y, float height, const char *name) {
    player_menu::KeyCap cap = player_menu::key_cap(name);
    std::string picture = player_menu::key_picture_name(cap, (int)(height + 0.5f));
    if (picture.empty()) {
        return 0.0f;
    }
    begin(list, 0.5f); // (smooth: its letters are)
    Texture *t = art(picture, 1);
    float w = t != nullptr ? (float)t->width : 0.0f;
    if (t != nullptr) {
        x = std::floor(x + 0.5f);
        y = std::floor(y + 0.5f);
        image(t, ImVec2(x, y), ImVec2(x + w, y + (float)t->height), 0.0f, 0.0f, w, (float)t->height, IM_COL32_WHITE);
    }
    end();
    return w;
}

// ---- Icons -------------------------------------------------------------------------------------------------------
void icon(Icon which, ImVec2 c, float width, bool hollow, float alpha, bool small) {
    Texture *t = sheet();
    float q_small = std::max(1.0f, std::floor(width / 9.0f + 0.5f)), q_big = std::max(1.0f, std::floor(width / 13.0f + 0.5f));
    if (!small) {
        small = std::fabs(q_small * 9.0f - width) < std::fabs(q_big * 13.0f - width) - 0.5f;
    }
    float q = small ? q_small : q_big, half = q * (float)ICON_CELL * 0.5f;
    int cell = cell_of(which, small, hollow);
    // (an icon of an odd width has its middle pixel half a pixel left of its cell's middle)
    ImVec2 lo(std::floor(c.x - half + q * 0.5f + 0.5f), std::floor(c.y - half + q * 0.5f + 0.5f));
    float u = (float)(cell % 16 * ICON_CELL), v = (float)(ICONS_Y + 1 + cell / 16 * ICON_CELL);
    image(t, lo, ImVec2(lo.x + half * 2.0f, lo.y + half * 2.0f), u, v, u + ICON_CELL, v + ICON_CELL,
          IM_COL32(255, 255, 255, (int)(alpha * 255.0f + 0.5f)));
}

} // namespace map_style
