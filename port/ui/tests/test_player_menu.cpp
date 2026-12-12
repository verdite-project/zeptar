// The player menu's parts that need no window: the rows' navigation (port/ui/menu_model.h) and reading the disc's
// art from an image stream (port/ui/game_art.h), on made-up rows and a made-up stream
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "game_art.h"
#include "key_caps.h"
#include "menu_model.h"

#include <port/menu_sounds.h>

extern "C" void port_log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
}

namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
    if (!ok) {
        std::fprintf(stderr, "test_player_menu.cpp:%d: %s\n", line, what);
        failures++;
    }
}
#define CHECK(x) check((x), #x, __LINE__)

using namespace player_menu;

// Two sections: 0 = heading, toggle, choice (3), dim number, action; 1 = note, binding (2 slots)
class TestRows final : public MenuRows {
public:
    int toggle = 0, choice = 0, number = 0, activated = 0, listened_row = -1, listened_slot = -1, cleared_slot = -1;
    bool number_enabled = false;
    int binding_slots = 2;

    int section_count() const override {
        return 2;
    }
    int row_count(int section) const override {
        return section == 0 ? 5 : 2;
    }
    RowShape shape(int section, int row) const override {
        RowShape s;
        if (section == 1) {
            s.kind = row == 0 ? RowKind::note : RowKind::binding;
            s.enabled = row == 1;
            s.choice_count = binding_slots;
            return s;
        }
        switch (row) {
        case 0:
            s.kind = RowKind::heading;
            break;
        case 1:
            s = RowShape{RowKind::toggle, true, 0, toggle};
            break;
        case 2:
            s = RowShape{RowKind::choice, true, 3, choice};
            break;
        case 3:
            s = RowShape{RowKind::number, number_enabled, 0, -1};
            break;
        default:
            s = RowShape{RowKind::action, true, 0, -1};
        }
        return s;
    }
    void choose(int section, int row, int c) override {
        if (section == 0 && row == 1) {
            toggle = c;
        } else if (section == 0 && row == 2) {
            choice = c;
        }
    }
    void step(int, int, int delta) override {
        number += delta;
    }
    void activate(int, int) override {
        activated++;
    }
    void listen(int, int row, int slot) override {
        listened_row = row;
        listened_slot = slot;
    }
    void clear(int, int, int slot) override {
        cleared_slot = slot;
    }
    // the number on a 0..100 bar held by the mouse: shown at once, kept on release (counted: one save each)
    int dragged = -1, saves = 0;
    bool drag(int, int, float fraction) override {
        int next = number_at(0, 100, fraction);
        bool changed = next != (dragged >= 0 ? dragged : number);
        dragged = next;
        return changed;
    }
    void drag_end(int, int) override {
        if (dragged >= 0 && dragged != number) {
            number = dragged;
            saves++;
        }
        dragged = -1;
    }
};

void test_navigation() {
    TestRows rows;
    MenuModel model(rows);
    model.open_at(0);
    CHECK(model.section() == 0 && model.row() == 1); // (the heading never has the focus)
    model.press(MenuInput::up);
    CHECK(model.row() == 1); // (not past the top)
    model.press(MenuInput::down);
    model.press(MenuInput::down);
    CHECK(model.row() == 4); // (the dim number skipped)
    model.press(MenuInput::down);
    CHECK(model.row() == 4); // (not past the end)
    model.press(MenuInput::confirm);
    CHECK(rows.activated == 1);

    rows.number_enabled = true;
    model.press(MenuInput::up);
    CHECK(model.row() == 3);
    model.press(MenuInput::right);
    model.press(MenuInput::right);
    model.press(MenuInput::left);
    CHECK(rows.number == 1);

    // a row that goes dim under the focus: the focus moves to one that can be used
    rows.number_enabled = false;
    model.rows_changed();
    CHECK(model.row() != 3 && model.row() >= 1);
}

void test_toggle_and_choice() {
    TestRows rows;
    MenuModel model(rows);
    model.open_at(0);
    model.press(MenuInput::confirm);
    CHECK(rows.toggle == 1);
    model.press(MenuInput::left);
    CHECK(rows.toggle == 0);

    model.press(MenuInput::down);
    model.press(MenuInput::right);
    CHECK(rows.choice == 1);
    model.press(MenuInput::confirm);
    CHECK(model.list_open() && model.list_choice() == 1);
    model.press(MenuInput::down);
    model.press(MenuInput::down);
    CHECK(model.list_choice() == 2); // (not past the end)
    model.press(MenuInput::confirm);
    CHECK(!model.list_open() && rows.choice == 2);

    model.press(MenuInput::confirm);
    CHECK(model.press(MenuInput::back) == MenuResult::stay && !model.list_open()); // (Back closes the list first)
    CHECK(model.press(MenuInput::back) == MenuResult::close);
}

void test_sections_and_bindings() {
    TestRows rows;
    MenuModel model(rows);
    model.open_at(0);
    model.press(MenuInput::next_section);
    CHECK(model.section() == 1 && model.row() == 1);
    model.press(MenuInput::right);
    CHECK(model.slot() == 1);
    model.press(MenuInput::confirm);
    CHECK(rows.listened_row == 1 && rows.listened_slot == 1);
    model.press(MenuInput::clear);
    CHECK(rows.cleared_slot == 1);
    model.press(MenuInput::next_section);
    CHECK(model.section() == 0); // (round)
    model.press(MenuInput::previous_section);
    CHECK(model.section() == 1);
}

// Key Bindings' four slots (two keys, two controller buttons): Left / Right across them, not past the ends
void test_four_slots() {
    TestRows rows;
    rows.binding_slots = 4;
    MenuModel model(rows);
    model.open_at(1);
    for (int i = 0; i < 5; i++) {
        model.press(MenuInput::right);
    }
    CHECK(model.slot() == 3);
    model.press(MenuInput::confirm);
    CHECK(rows.listened_slot == 3);
    CHECK(model.take_cue() == MenuCue::confirm);
    model.press(MenuInput::left);
    model.press(MenuInput::clear);
    CHECK(rows.cleared_slot == 2);
    model.click_slot(1, 0);
    CHECK(model.slot() == 0 && rows.listened_slot == 0);
}

// How a binding is drawn (key_caps.h)
void test_key_caps() {
    KeyCap w = key_cap("W");
    CHECK(w.picture == "keycap:16" && w.label == "W" && w.width == 16 && !w.small_label);
    KeyCap enter = key_cap("Return");
    CHECK(enter.label == "ENTER" && enter.width == 36 && enter.picture == "keycap:36" && enter.small_label);
    KeyCap space = key_cap("Space");
    CHECK(space.label == "SPACE" && space.width == 48);
    KeyCap ctrl = key_cap("Left Ctrl");
    CHECK(ctrl.label == "CTRL" && ctrl.width >= 24);
    CHECK(key_cap("F1").label == "F1" && !key_cap("F1").small_label && key_cap("F1").width == 16);
    CHECK(key_cap("Up").picture == "keycap-arrow:up" && key_cap("Up").label.empty());
    CHECK(key_cap("Mouse Left").picture == "mouse:left" && key_cap("Mouse Left").width == 12);
    CHECK(key_cap("Wheel Down").picture == "mouse:wheeldown");
    CHECK(key_cap("Pad a").picture == "pad-cross" && key_cap("Pad b").picture == "pad-circle");
    CHECK(key_cap("Pad x").picture == "pad-square" && key_cap("Pad y").picture == "pad-triangle");
    CHECK(key_cap("Pad leftshoulder").picture == "pad-l1" && key_cap("Pad leftshoulder").width == 32);
    CHECK(key_cap("Pad leftstick").picture == "stick" && key_cap("Pad leftstick").label == "L3");
    CHECK(key_cap("Pad dpleft").picture == "dpad:left");
    KeyCap start = key_cap("Pad start");
    CHECK(start.label == "START" && start.picture == "keycap:" + std::to_string(start.width));
    CHECK(key_cap("Keypad 5").label == "KP5");
    CHECK(key_cap("").width == 0);
    // every key picture a name asks for is one the art draws
    Vram vram;
    for (const char *name : {"W", "Return", "Space", "Left Shift", "Up", "Down", "Left", "Right", "Mouse Left",
                             "Mouse Right", "Mouse Middle", "Mouse X1", "Mouse X2", "Wheel Up", "Wheel Down",
                             "Pad leftstick", "Pad dpup", "Pad start", "PrintScreen"}) {
        KeyCap cap = key_cap(name);
        std::optional<ArtImage> art = cut_game_art(vram, cap.picture);
        CHECK(art && art->width == cap.width && art->height == cap.height);
    }
}

// The drawn pictures (game_art.h): a key's corners see-through, its arrow lit, the glow fading to the right
void test_drawn_art() {
    Vram vram;
    std::optional<ArtImage> key = cut_game_art(vram, "keycap:24");
    CHECK(key && key->width == 24 && key->height == 16);
    if (key) {
        CHECK(key->rgba[3] == 0);                       // (a rounded corner)
        CHECK(key->rgba[(5 * 24 + 5) * 4 + 3] == 255); // (the face)
    }
    CHECK(!cut_game_art(vram, "keycap:4") && !cut_game_art(vram, "keycap:2x") && !cut_game_art(vram, "mouse:x9"));
    std::optional<ArtImage> up = cut_game_art(vram, "keycap-arrow:up");
    std::optional<ArtImage> right = cut_game_art(vram, "keycap-arrow:right");
    if (up && right) {
        auto bright = [](const ArtImage &image, int x, int y) {
            return image.rgba[(size_t(y) * size_t(image.width) + size_t(x)) * 4] > 200;
        };
        CHECK(bright(*up, 7, 3) && !bright(*up, 4, 3));        // (its point at the top middle)
        CHECK(bright(*right, 11, 7) && !bright(*right, 4, 4)); // (its point at the right)
    } else {
        CHECK(false);
    }
    std::optional<ArtImage> glow = cut_game_art(vram, "row-glow");
    CHECK(glow && glow->height == 16);
    if (glow) {
        size_t row = size_t(glow->height - 1) * size_t(glow->width) * 4;
        CHECK(glow->rgba[row + 3] > glow->rgba[row + size_t(glow->width / 2) * 4 + 3]);
        CHECK(glow->rgba[row + size_t(glow->width - 1) * 4 + 3] == 0);
    }
}

void test_pointer() {
    TestRows rows;
    MenuModel model(rows);
    model.open_at(0);
    model.point_at_row(0);
    CHECK(model.row() == 1); // (a heading takes no focus)
    model.click_row(2);
    CHECK(model.row() == 2 && model.list_open());
    model.click_choice(2);
    CHECK(rows.choice == 2 && !model.list_open());
    model.click_step(1, 1);
    CHECK(rows.toggle == 1);
    model.click_section(1);
    CHECK(model.section() == 1);
    model.click_slot(1, 0);
    CHECK(rows.listened_slot == 0);
    model.click_section(7); // (none such: nothing happens)
    CHECK(model.section() == 1);
}

// A number's bar and the mouse: number_at's steps; a press sets it, the drag follows, the release keeps it once
void test_number_drag() {
    CHECK(number_at(0, 100, 0.0f) == 0 && number_at(0, 100, 1.0f) == 100 && number_at(0, 100, 0.314f) == 31);
    CHECK(number_at(0, 100, -0.5f) == 0 && number_at(0, 100, 7.0f) == 100); // (off the bar: its ends)
    CHECK(number_at(40, 110, 0.5f) == 75);                                    // (whole degrees: finer than 1%)
    CHECK(number_at(5, 500, 0.5f) == 253 && number_at(5, 500, 0.01f) == 10); // (hundredths of a 495 range)
    CHECK(number_at(1, 6, 0.33f) == 3);
    TestRows rows;
    MenuModel model(rows);
    model.open_at(0);
    model.press_number(3, 0.5f); // (the number is dim)
    CHECK(!model.dragging() && rows.dragged == -1);
    rows.number_enabled = true;
    model.press_number(3, 0.5f);
    CHECK(model.dragging() && model.row() == 3 && rows.dragged == 50 && model.take_cue() == MenuCue::move);
    model.drag_number(0.8f);
    model.drag_number(1.4f);
    CHECK(rows.dragged == 100 && rows.number == 0 && model.take_cue() == MenuCue::none); // (silent while held)
    model.point_at_row(1); // (the view ignores the pointer's rows while a bar is held; the model keeps the focus)
    model.drag_number(0.25f);
    model.release_number();
    CHECK(!model.dragging() && rows.number == 25 && rows.saves == 1);
    model.release_number(); // (nothing held: nothing)
    CHECK(rows.saves == 1);
    model.press_number(3, 0.6f);
    model.click_section(1); // (another section lets go, the value kept)
    CHECK(!model.dragging() && rows.number == 60 && rows.saves == 2);
}

// Each input's sound: the game's menus' cursor, confirm, cancel and refuse sounds
void test_cues() {
    TestRows rows;
    MenuModel model(rows);
    model.open_at(0);
    CHECK(model.take_cue() == MenuCue::none);
    model.press(MenuInput::up); // (already the first usable row: nothing moved, no sound)
    CHECK(model.take_cue() == MenuCue::none);
    model.press(MenuInput::down);
    CHECK(model.take_cue() == MenuCue::move);
    CHECK(model.take_cue() == MenuCue::none); // (taken once)
    model.press(MenuInput::confirm); // the choice's list opens
    CHECK(model.take_cue() == MenuCue::confirm);
    model.press(MenuInput::back);
    CHECK(model.take_cue() == MenuCue::back && !model.list_open());
    model.press(MenuInput::left); // the choice at its first already: nothing changes
    CHECK(model.take_cue() == MenuCue::none);
    model.press(MenuInput::right);
    CHECK(model.take_cue() == MenuCue::move && rows.choice == 1);

    rows.number_enabled = true;
    model.press(MenuInput::down); // the number
    model.take_cue();
    model.press(MenuInput::confirm); // (Confirm on a number does nothing)
    CHECK(model.take_cue() == MenuCue::refused);
    model.click_row(0); // (a heading: no sound)
    CHECK(model.take_cue() == MenuCue::none);
    rows.number_enabled = false;
    model.click_row(3); // (a dim row)
    CHECK(model.take_cue() == MenuCue::refused);

    model.press(MenuInput::next_section);
    CHECK(model.take_cue() == MenuCue::move);
    model.press(MenuInput::clear); // a binding's slot emptied
    CHECK(model.take_cue() == MenuCue::back);
    CHECK(model.press(MenuInput::back) == MenuResult::close && model.take_cue() == MenuCue::back);
}

// The rendered sound cut to its end and faded out
void test_sound_finish() {
    std::vector<short> frames(2 * 10, 0);
    for (int i = 0; i < 6; i++) {
        frames[size_t(i) * 2] = 1000;
        frames[size_t(i) * 2 + 1] = -1000;
    }
    int kept = menu_sound_finish(frames.data(), 10, 2);
    CHECK(kept == 6); // (the four silent samples after it cut off)
    CHECK(frames[0] == 1000 && frames[7] == -1000);  // (untouched before the fade)
    CHECK(frames[8] == 1000 && frames[10] == 500);   // the fade: 2/2, then 1/2
    CHECK(frames[11] == -500);
    std::vector<short> silent(2 * 4, 0);
    CHECK(menu_sound_finish(silent.data(), 4, 2) == 0);
    std::vector<short> one = {300, 300};
    CHECK(menu_sound_finish(one.data(), 1, 5) == 1 && one[0] == 300); // (a fade longer than the sound)
}

// ---- The image stream -------------------------------------------------------------------------------------------
void put16(std::vector<uint8_t> &out, uint16_t v) {
    out.push_back(uint8_t(v));
    out.push_back(uint8_t(v >> 8));
}

void put_header(std::vector<uint8_t> &out, uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    for (int twice = 0; twice < 2; twice++) {
        put16(out, x);
        put16(out, y);
        put16(out, w);
        put16(out, h);
    }
}

void test_image_stream() {
    std::vector<uint8_t> s;
    put_header(s, 10, 20, 2, 3);
    for (uint16_t v : {1, 2, 3, 4, 5, 6}) {
        put16(s, v);
    }
    // a block that runs on into the next 32 KiB buffer: what is left of the first (32724 bytes) is 101 of its rows
    // of 324 bytes
    const int w = 162;
    size_t left = 0x8000 - s.size() - 16;
    CHECK(left % (w * 2) == 0);
    size_t rows_here = left / (w * 2);
    put_header(s, 100, 0, w, uint16_t(rows_here + 3));
    for (size_t i = 0; i < (rows_here + 3) * w; i++) {
        put16(s, uint16_t(i));
    }
    put16(s, 0xffff);
    s.resize(s.size() + 14);

    std::optional<Vram> vram = vram_from_image_stream(s);
    CHECK(vram.has_value());
    if (vram) {
        CHECK(vram->at(10, 20) == 1 && vram->at(11, 20) == 2 && vram->at(10, 22) == 5 && vram->at(11, 22) == 6);
        CHECK(vram->at(100, 0) == 0 && vram->at(103, 0) == 3);
        int last = int(rows_here + 2);
        CHECK(vram->at(100 + w - 1, last) == uint16_t(last * w + w - 1)); // (the rows past the buffer's end)
    }

    // no end header, a header not repeated, cut short: none
    std::vector<uint8_t> cut(s.begin(), s.begin() + 40);
    CHECK(!vram_from_image_stream(cut));
    std::vector<uint8_t> bad;
    put_header(bad, 1, 2, 3, 4);
    bad[8] = 9;
    put16(bad, 0xffff);
    CHECK(!vram_from_image_stream(bad));
    CHECK(!vram_from_image_stream({}));
}

void test_cut() {
    Vram vram;
    // the window's CLUT (544,504): entry 1 a half see-through white; the tiles' texels all entry 1
    vram.words[504 * Vram::width + 545] = 0x7fff | 0x8000;
    for (int y = 256; y < 512; y++) {
        for (int x = 576; x < 640; x++) {
            vram.words[size_t(y) * Vram::width + size_t(x)] = 0x1111;
        }
    }
    std::optional<ArtImage> window = cut_game_art(vram, "window:72x100");
    CHECK(window && window->width == 72 && window->height == 100 && window->rgba.size() == 72u * 100u * 4u);
    if (window) {
        bool all_covered = true;
        for (size_t i = 3; i < window->rgba.size(); i += 4) {
            all_covered = all_covered && window->rgba[i] == 128; // (every pixel a tile's, even off the 16 grid)
        }
        CHECK(all_covered);
    }
    CHECK(!cut_game_art(vram, "window:8x8"));     // (too small)
    CHECK(!cut_game_art(vram, "window:72x"));     // (no height)
    CHECK(!cut_game_art(vram, "window:72x100z")); // (junk after)
    CHECK(!cut_game_art(vram, "nothing"));
    std::optional<ArtImage> knob = cut_game_art(vram, "knob");
    CHECK(knob && knob->width == 5 && knob->height == 5);
    std::optional<ArtImage> lens = cut_game_art(vram, "row-lit");
    CHECK(lens && lens->width == 126 && lens->height == 10);
}

} // namespace

int main() {
    test_navigation();
    test_toggle_and_choice();
    test_sections_and_bindings();
    test_four_slots();
    test_key_caps();
    test_drawn_art();
    test_pointer();
    test_number_drag();
    test_cues();
    test_sound_finish();
    test_image_stream();
    test_cut();
    if (failures == 0) {
        std::printf("st_player_menu_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
