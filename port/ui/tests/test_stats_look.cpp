// The game's font in the ImGui atlas (port/ui/stats_view.cpp stats_look_font): when the Graphics API switches, the menu's
// ImGui context goes and a new one comes, and the font must be the new atlas's even where the allocator puts the new
// context at the old one's address. (The minimap's area name was drawn with the old atlas's font: a crash.)
#include <cstdio>
#include <cstdlib>

#include "imgui.h"
#include "stats_view.h"

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// the next allocation, a context's, is at this one place
alignas(16) static unsigned char context_place[256 * 1024];
static bool place_next;

static void *allocate(size_t size, void *) {
    if (place_next && size <= sizeof context_place) {
        place_next = false;
        return context_place;
    }
    return std::malloc(size);
}

static void release(void *p, void *) {
    if (p != context_place) {
        std::free(p);
    }
}

static bool in_atlas(ImFont *font) {
    for (ImFont *f : ImGui::GetIO().Fonts->Fonts) {
        if (f == font) {
            return true;
        }
    }
    return false;
}

int main() {
    ImGui::SetAllocatorFunctions(allocate, release);
    for (int i = 0; i < 3; i++) {
        place_next = true;
        ImGui::CreateContext();
        CHECK((void *)ImGui::GetCurrentContext() == (void *)context_place);
        stats_view_wanted();
        CHECK(stats_look_font(false) != nullptr && in_atlas(stats_look_font(false)));
        CHECK(stats_look_font(true) != nullptr && in_atlas(stats_look_font(true)));
        CHECK(in_atlas(stats_look_ink(STATS_INK_TITLE)));
        ImGui::DestroyContext();
        CHECK(stats_look_font(false) == nullptr);
    }
    std::printf("%s\n", failures ? "stats look test FAILED" : "stats look test passed");
    return failures ? 1 : 0;
}
