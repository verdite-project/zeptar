// The status timers (port/include/port/status_hud.h, docs/AUTOMAP.md "The minimap and the status icons"): with the
// switch status_display on (the native renderer, modern), the game's status icons leave their places at the
// screen's edges (render_2d.c status_icon) and show instead as a short list by the minimap: each one's icon, the
// seconds left and a bar of the time left (an effect with no timer: its icon alone). The list sits above the
// minimap in a bottom corner and under it in a top one, lined up with its outer edge and as wide as it; with the
// minimap not shown it takes the minimap's place in the corner. It fades in at once and out over half a second as
// the last one ends. The behaviour of KF4 holyland's timers by the minimap (port/overlay/stats_timers.cpp there),
// with the game's icons in place of names.
//
// The look is the game's own, read out of VRAM at run time (nothing of the game's in the repo): the icons are the
// HUD records' textures, the digits the damage numbers' (hud_sprites 32-35: u 96 + 8 * digit, v 176, 8 x 16), drawn
// with the HUD's tints (hud_draw_records: 96 grey; poison's yellow and red), texel by texel (runs of one colour as one
// rectangle) so they stay as crisp as the HUD drawn with the nearest filter. The box is a game window as the
// extended stats draw it (port/ui/stats_view.cpp stats_look_box: the tiles out of VRAM; an even body and the frame's
// lines, at any number of rows), and the minimap's border is the same lines (status_view_frame, stats_look_border),
// so the two match.
//
// Also the minimap's square for automap_view.cpp: port/automap/status_hud.c keeps its place in edge coordinates;
// here it becomes the window's.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "imgui.h"

#include "stats_view.h"
#include "status_view.h"

extern "C" {
#include <port/automap.h>
#include <port/status_hud.h>
extern unsigned int port_vblank_count;
extern unsigned short vram_store[1024 * 512]; // (port/render/vram_store.h: the game's VRAM as it stands)
void render_window_picture(int win_w, int win_h, double *left, double *top, double *width, double *height);
}

namespace {

// ---- the picture -------------------------------------------------------------------------------------------------
struct Pic {
    float left, top, width, height, k; // the picture in the window; k: window pixels a logical pixel
};

Pic picture(float w, float h) {
    double l, t, pw, ph;
    render_window_picture((int)w, (int)h, &l, &t, &pw, &ph);
    return Pic{(float)l, (float)t, (float)pw, (float)ph, (float)ph / (float)PORT_STATUS_SCREEN_H};
}

// an edge distance on the layout's side as a window x
float edge_x(const Pic &p, bool right, float ex) {
    return right ? p.left + p.width - ex * p.k : p.left + ex * p.k;
}

// a block of the layout (edge distance ex, y, w x h) as a window rectangle
void block_rect(const Pic &p, bool right, float ex, float y, float w, float h, ImVec2 &lo, ImVec2 &hi) {
    float a = edge_x(p, right, ex), b = edge_x(p, right, ex + w);
    lo = ImVec2(std::floor(std::min(a, b) + 0.5f), std::floor(p.top + y * p.k + 0.5f));
    hi = ImVec2(std::floor(std::max(a, b) + 0.5f), std::floor(p.top + (y + h) * p.k + 0.5f));
}

// ---- the quick item row: the minimap and the timers fade while it would be under them -------------------------
float quick_fade = 1.0f;
unsigned int quick_vblank;

bool overlaps(ImVec2 alo, ImVec2 ahi, ImVec2 blo, ImVec2 bhi) {
    return alo.x < bhi.x && blo.x < ahi.x && alo.y < bhi.y && blo.y < ahi.y;
}

void quick_step(const Pic &p) {
    if (port_vblank_count == quick_vblank) {
        return;
    }
    unsigned int steps = std::min(port_vblank_count - quick_vblank, 30u);
    quick_vblank = port_vblank_count;
    const PortStatusLayout &L = port_status_layout;
    bool under = false;
    if (port_status_hud.ready && port_status_hud.hud && port_status_hud.quick_item) {
        // records 26-30 (x 27 .. 283, y 192 .. 216) and the selection's outline round them, centred with the 3D
        float box = p.left + (p.width - (float)PORT_STATUS_SCREEN_W * p.k) * 0.5f;
        ImVec2 qlo(box + (26.0f - PORT_STATUS_GAP) * p.k, p.top + (191.0f - PORT_STATUS_GAP) * p.k);
        ImVec2 qhi(box + (284.0f + PORT_STATUS_GAP) * p.k, p.top + (217.0f + PORT_STATUS_GAP) * p.k);
        ImVec2 lo, hi;
        if (L.minimap) {
            block_rect(p, L.right, L.map_x, L.name_y, L.side, L.side + L.name_h, lo, hi); // (with the name's band)
            under |= overlaps(lo, hi, qlo, qhi);
        }
        if (L.timers > 0) {
            block_rect(p, L.right, L.list_x, L.list_y, L.list_w, L.list_h, lo, hi);
            under |= overlaps(lo, hi, qlo, qhi);
        }
    }
    quick_fade = under ? std::max(0.0f, quick_fade - 0.2f * (float)steps) : std::min(1.0f, quick_fade + 0.1f * (float)steps);
}

// ---- the game's textures, out of VRAM ------------------------------------------------------------------------------
// a texel as the GPU reads it: tpage (x 64 * (bits 0-3), y 256 * bit 4, depth bits 7-8), CLUT (x 16 * (bits 0-5),
// y bits 6-14); 15-bit colour, bit 15 the semi-transparency bit, 0x0000 transparent
unsigned short texel(int tpage, int clut, int u, int v) {
    int tx = (tpage & 15) * 64, ty = ((tpage >> 4) & 1) * 256, depth = (tpage >> 7) & 3;
    int y = (ty + v) & 511;
    const unsigned short *cl = &vram_store[((clut >> 6) & 511) * 1024 + (clut & 63) * 16];
    if (depth == 0) {
        unsigned int w = vram_store[y * 1024 + ((tx + u / 4) & 1023)];
        return cl[(w >> ((u & 3) * 4)) & 15];
    }
    if (depth == 1) {
        unsigned int w = vram_store[y * 1024 + ((tx + u / 2) & 1023)];
        return cl[(w >> ((u & 1) * 8)) & 255];
    }
    return vram_store[y * 1024 + ((tx + u) & 1023)];
}

// draws w x h texels from (u, v) into the window rectangle at..at + size, times the HUD tint (128: the texel's own
// colour), texel by texel; flip: 1 mirrored left to right, 2 upside down; half: semi-transparent texels at half
void blit(ImDrawList *dl, int tpage, int clut, int u, int v, int w, int h, ImVec2 at, ImVec2 size, const int tint[3],
          float alpha, int flip = 0, bool half = false) {
    float sx = size.x / (float)w, sy = size.y / (float)h;
    for (int y = 0; y < h; y++) {
        float y0 = std::floor(at.y + (float)y * sy + 0.5f), y1 = std::floor(at.y + (float)(y + 1) * sy + 0.5f);
        if (y1 <= y0) {
            continue;
        }
        int ty = (flip & 2) ? h - 1 - y : y;
        int x = 0;
        while (x < w) {
            unsigned short c = texel(tpage, clut, u + ((flip & 1) ? w - 1 - x : x), v + ty);
            int end = x + 1;
            while (end < w && texel(tpage, clut, u + ((flip & 1) ? w - 1 - end : end), v + ty) == c) {
                end++;
            }
            if (c != 0) {
                int r = std::min(255, ((c & 31) << 3) * tint[0] / 128);
                int g = std::min(255, ((c >> 5 & 31) << 3) * tint[1] / 128);
                int b = std::min(255, ((c >> 10 & 31) << 3) * tint[2] / 128);
                float a = alpha * ((half && (c & 0x8000)) ? 0.5f : 1.0f);
                float x0 = std::floor(at.x + (float)x * sx + 0.5f), x1 = std::floor(at.x + (float)end * sx + 0.5f);
                if (x1 > x0) {
                    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(r, g, b, (int)(a * 255.0f)));
                }
            }
            x = end;
        }
    }
}

// the HUD's page (hud_sprites 0-35: tpage 0x19, CLUT 0x7fe2) holds the digits
const int HUD_TPAGE = 0x19, HUD_CLUT = 0x7fe2;
const int GREY[3] = {96, 96, 96};
const float FRAME_TILE = 8.0f; // the frame's tiles, logical pixels: half the game's 16, a thin frame for a small box

// the digits are there: a page that is not loaded (a scene, a load) draws nothing rather than noise
bool page_ok(int clut, int u, int v, int w, int h) {
    int colours = 0, ink = 0;
    const unsigned short *cl = &vram_store[((clut >> 6) & 511) * 1024 + (clut & 63) * 16];
    for (int i = 0; i < 16; i++) {
        colours += cl[i] != 0;
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            ink += texel(HUD_TPAGE, clut, u + x, v + y) != 0;
        }
    }
    return colours >= 2 && ink > 0;
}

// a digit (hud_set_number's glyphs for the damage numbers)
void digit(ImDrawList *dl, int d, ImVec2 at, float k, float alpha) {
    blit(dl, HUD_TPAGE, HUD_CLUT, 96 + 8 * d, 176, 8, 16, at, ImVec2(8.0f * k, 16.0f * k), GREY, alpha);
}

// each ailment's bar in the colour of what it does (holyland's): poison green, paralysis amber, darkness grey-blue,
// slow white, curse purple; the timed effects in the minimap frame's gold
ImU32 bar_colour(const PortStatusIcon &ic, float a) {
    int c[3] = {220, 190, 118};
    switch (ic.record) {
    case 4: c[0] = 143, c[1] = 219, c[2] = 117; break;
    case 7: c[0] = 245, c[1] = 168, c[2] = 92; break;
    case 9: c[0] = 163, c[1] = 163, c[2] = 194; break;
    case 11: c[0] = 230, c[1] = 230, c[2] = 219; break;
    case 12: c[0] = 204, c[1] = 143, c[2] = 235; break;
    default: break;
    }
    return IM_COL32(c[0], c[1], c[2], (int)(0.9f * 255.0f * a));
}

// one row: the icon (16 x 16), the seconds right-aligned, the bar under them
void row(ImDrawList *dl, const PortStatusRow &r, float x0, float y0, float w, float k, float a, bool digits_ok) {
    const PortStatusIcon &ic = r.icon;
    int tint[3] = {96, 96, 96};
    if (ic.flags & 4) {
        tint[2] = 0; // (hud_draw_records: yellow)
    } else if (ic.flags & 8) {
        tint[1] = tint[2] = 0; // (red)
    }
    float icon = 16.0f * k;
    blit(dl, ic.tpage, ic.clut, ic.u, ic.v, ic.w, ic.h, ImVec2(std::floor(x0 + 0.5f), std::floor(y0 + k + 0.5f)),
         ImVec2(icon, icon), tint, a);
    if (r.seconds < 0) {
        return;
    }
    float left = x0 + 20.0f * k, right = x0 + w;
    if (digits_ok) {
        char text[8];
        int n = std::snprintf(text, sizeof text, "%d", std::min(r.seconds, 9999));
        float x = right - (float)n * 8.0f * k;
        for (int i = 0; i < n; i++) {
            digit(dl, text[i] - '0', ImVec2(std::floor(x + 0.5f), std::floor(y0 + 0.5f)), k, a);
            x += 8.0f * k;
        }
    }
    float by0 = std::floor(y0 + 16.0f * k + 0.5f), by1 = std::max(by0 + 1.0f, std::floor(y0 + 18.0f * k + 0.5f));
    float f = std::min(1.0f, std::max(0.0f, r.fraction));
    dl->AddRectFilled(ImVec2(std::floor(left), by0), ImVec2(std::floor(right), by1), IM_COL32(0, 0, 0, (int)(160.0f * a)));
    dl->AddRectFilled(ImVec2(std::floor(left), by0), ImVec2(std::floor(left + (right - left) * f), by1), bar_colour(ic, a));
}

} // namespace

bool status_view_wanted() {
    return port_status_layout.timers > 0 && port_status_layout.timers_alpha > 0.0f && port_status_display_on();
}

void status_view_minimap_square(float w, float h, ImVec2 &lo, ImVec2 &hi, float &alpha) {
    Pic p = picture(w, h);
    quick_step(p);
    const PortStatusLayout &L = port_status_layout;
    block_rect(p, L.right, L.map_x, L.map_y, L.side, L.side, lo, hi);
    alpha = quick_fade;
}

bool status_view_minimap_name(float w, float h, ImVec2 &lo, ImVec2 &hi, float &k) {
    const PortStatusLayout &L = port_status_layout;
    if (!L.minimap || !L.name) {
        return false;
    }
    Pic p = picture(w, h);
    block_rect(p, L.right, L.map_x, L.name_y, L.side, L.name_h, lo, hi);
    k = p.k;
    return true;
}

void status_view_frame_inner(float w, float h, ImVec2 lo, ImVec2 hi, ImVec2 &in_lo, ImVec2 &in_hi) {
    Pic p = picture(w, h);
    ImVec2 b = stats_look_border_width(ImVec2(hi.x - lo.x, hi.y - lo.y), FRAME_TILE * p.k);
    // (rounded outward: the backing covers the lines' last part-pixel, the contents stop where it starts)
    in_lo = ImVec2(std::ceil(lo.x + b.x), std::ceil(lo.y + b.y));
    in_hi = ImVec2(std::floor(hi.x - b.x), std::floor(hi.y - b.y));
}

void status_view_frame(float w, float h, ImVec2 lo, ImVec2 hi, float alpha, ImU32 backing) {
    Pic p = picture(w, h);
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    ImVec2 il, ih;
    status_view_frame_inner(w, h, lo, hi, il, ih);
    // the band under the lines, opaque (the tiles' texels are half-transparent): four strips, none over another
    ImU32 c = (backing & ~IM_COL32_A_MASK) | ((ImU32)(255.0f * alpha + 0.5f) << IM_COL32_A_SHIFT);
    dl->AddRectFilled(lo, ImVec2(hi.x, il.y), c);
    dl->AddRectFilled(ImVec2(lo.x, ih.y), hi, c);
    dl->AddRectFilled(ImVec2(lo.x, il.y), ImVec2(il.x, ih.y), c);
    dl->AddRectFilled(ImVec2(ih.x, il.y), ImVec2(hi.x, ih.y), c);
    // only the frame's lines: the window body in its tiles would wash the map over (the owner's report, 12-06)
    stats_look_border(dl, lo, ImVec2(hi.x - lo.x, hi.y - lo.y), FRAME_TILE * p.k, alpha);
}

void status_view_draw(float w, float h) {
    if (!status_view_wanted()) {
        return;
    }
    Pic p = picture(w, h);
    quick_step(p);
    const PortStatusLayout &L = port_status_layout;
    float a = L.timers_alpha * quick_fade;
    if (a <= 0.01f) {
        return;
    }
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    ImVec2 lo, hi;
    block_rect(p, L.right, L.list_x, L.list_y, L.list_w, L.list_h, lo, hi);
    stats_look_box(dl, lo, ImVec2(hi.x - lo.x, hi.y - lo.y), FRAME_TILE * p.k, a, 130);
    bool digits_ok = page_ok(HUD_CLUT, 96, 176, 80, 16);
    int cols = (L.timers + L.list_rows - 1) / L.list_rows;
    float cell = (L.list_w - 2.0f * PORT_STATUS_PAD - (float)(cols - 1) * 4.0f) / (float)cols;
    for (int i = 0; i < L.timers && i < port_status_row_count; i++) {
        int c = i / L.list_rows, j = i % L.list_rows;
        // columns from the outer edge inward; in each, the icon on the left and the digits on the right
        float ex = L.list_x + PORT_STATUS_PAD + (float)c * (cell + 4.0f);
        float xa = edge_x(p, L.right, ex), xb = edge_x(p, L.right, ex + cell);
        float y = p.top + (L.list_y + PORT_STATUS_PAD + (float)j * (PORT_STATUS_ROW + PORT_STATUS_ROW_GAP)) * p.k;
        row(dl, port_status_rows[i], std::min(xa, xb), y, std::fabs(xb - xa), p.k * PORT_STATUS_SCALE, a, digits_ok);
    }
}
