// The minimap's place among the game's HUD, for automap_view.cpp: port/automap/status_hud.c keeps it in edge
// coordinates (port/include/port/status_hud.h, docs/AUTOMAP.md "The minimap and the status icons"); here it becomes the
// window's. And its border: a game window's frame lines, the tiles out of VRAM (port/ui/stats_view.cpp
// stats_look_border). The status icons themselves are the renderer's (port/render/render_status_row.c).
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "imgui.h"

#include "stats_view.h"
#include "status_view.h"

extern "C" {
#include <port/automap.h>
#include <port/hud_fade.h>
#include <port/status_hud.h>
extern unsigned int port_vblank_count;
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

// ---- the quick item row: the minimap fades while it would be under it -------------------------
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
            block_rect(p, L.right, L.map_x, L.map_y, L.side, L.side, lo, hi);
            under |= overlaps(lo, hi, qlo, qhi);
        }
    }
    quick_fade = under ? std::max(0.0f, quick_fade - 0.2f * (float)steps) : std::min(1.0f, quick_fade + 0.1f * (float)steps);
}

const float FRAME_TILE = 8.0f; // the frame's tiles, logical pixels: half the game's 16, a thin frame for a small box

} // namespace

void status_view_minimap_square(float w, float h, ImVec2 &lo, ImVec2 &hi, float &alpha) {
    Pic p = picture(w, h);
    quick_step(p);
    const PortStatusLayout &L = port_status_layout;
    block_rect(p, L.right, L.map_x, L.map_y, L.side, L.side, lo, hi);
    alpha = quick_fade * port_hud_fade_alpha();
}

bool status_view_minimap_name(float w, float h, float &k) {
    const PortStatusLayout &L = port_status_layout;
    if (!L.minimap || !L.name) {
        return false;
    }
    k = picture(w, h).k;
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
