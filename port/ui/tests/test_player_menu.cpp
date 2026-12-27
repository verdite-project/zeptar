// The player menu's parts that need no window: the rows' navigation (port/ui/menu_model.h) and reading the disc's
// art from an image stream (port/ui/game_art.h), on made-up rows and a made-up stream
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "game_art.h"
#include "key_caps.h"
#include "pad_glyphs.h"

#include <SDL3/SDL_gamepad.h>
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
    CHECK(w.picture == "key:16:57" && w.width == 16 && w.height == 16);
    CHECK(key_label("Return") == "ENTER" && key_cap("Return").width == 36);
    CHECK(key_cap("Return").picture == "key:36:454E544552");
    CHECK(key_label("Space") == "SPACE" && key_cap("Space").width == 48);
    CHECK(key_label("Left Ctrl") == "CTRL" && key_cap("Left Ctrl").width >= 24);
    CHECK(key_label("F1") == "F1" && key_cap("F1").width == 16);
    CHECK(key_label("Up").size() == 1 && key_cap("Up").picture == "key:16:18" && key_cap("Left").picture == "key:16:1B");
    CHECK(key_label("`") == "~" && key_label("Keypad 5") == "KP5");
    CHECK(key_label("International 1") != key_label("International 2")); // (their number kept)
    CHECK(key_label("\xc3\x84") == "??");                                // (a letter there is no drawing of)
    CHECK(key_cap("Mouse Left").picture == "mouse:left" && key_cap("Mouse Left").width == 12);
    CHECK(key_cap("Wheel Down").picture == "mouse:wheeldown");
    CHECK(key_cap("").width == 0 && key_cap("").picture.empty() && key_rml("").empty());
    // a controller's button without a glyph: its name on a plate
    CHECK(key_cap("Pad paddle1", PadLook::xbox).picture == "key:32:5041444431"); // (PADD1)
    // in the menu's pages
    CHECK(key_rml("W") == "<kc style=\"width: 16dp; height: 16dp; decorator: image(game-art:key:16:57);\"></kc>");
}

// The controller's pictures (pad_glyphs.h): the look for each setting and controller type, each look's buttons
// where SDL names them (south is Cross, A, or a Switch's B)
void test_pad_glyphs() {
    CHECK(pad_setting_of("auto") == PadSetting::automatic && pad_setting_of("playstation") == PadSetting::playstation);
    CHECK(pad_setting_of("xbox") == PadSetting::xbox && pad_setting_of("switch") == PadSetting::nintendo);
    CHECK(pad_setting_of("game") == PadSetting::playstation); // (an older settings file's word)
    CHECK(!pad_setting_of("nintendo") && !pad_setting_of(""));
    for (PadSetting s : {PadSetting::automatic, PadSetting::playstation, PadSetting::xbox, PadSetting::nintendo}) {
        CHECK(pad_setting_of(pad_setting_value(s)) == s);
    }
    CHECK(std::string(pad_setting_value(PadSetting::playstation)) == "playstation");
    // Auto: a PlayStation's, a Switch's, every other (and none known) the Xbox look
    for (int type : {int(SDL_GAMEPAD_TYPE_PS3), int(SDL_GAMEPAD_TYPE_PS4), int(SDL_GAMEPAD_TYPE_PS5)}) {
        CHECK(pad_look(PadSetting::automatic, type) == PadLook::playstation);
    }
    for (int type : {int(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO), int(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT),
                     int(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT), int(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR)}) {
        CHECK(pad_look(PadSetting::automatic, type) == PadLook::nintendo);
    }
    for (int type : {int(SDL_GAMEPAD_TYPE_XBOX360), int(SDL_GAMEPAD_TYPE_XBOXONE), int(SDL_GAMEPAD_TYPE_STANDARD),
                     int(SDL_GAMEPAD_TYPE_UNKNOWN)}) {
        CHECK(pad_look(PadSetting::automatic, type) == PadLook::xbox);
    }
    // a forced look whatever the controller
    for (int type : {int(SDL_GAMEPAD_TYPE_UNKNOWN), int(SDL_GAMEPAD_TYPE_PS5), int(SDL_GAMEPAD_TYPE_XBOXONE),
                     int(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO)}) {
        CHECK(pad_look(PadSetting::playstation, type) == PadLook::playstation);
        CHECK(pad_look(PadSetting::xbox, type) == PadLook::xbox);
        CHECK(pad_look(PadSetting::nintendo, type) == PadLook::nintendo);
    }
    // Auto shows the keys while the keyboard or mouse is in use; a forced look stays
    CHECK(shows_pad(PadSetting::automatic, true) && !shows_pad(PadSetting::automatic, false));
    for (PadSetting s : {PadSetting::playstation, PadSetting::xbox, PadSetting::nintendo}) {
        CHECK(shows_pad(s, true) && shows_pad(s, false));
    }
    // the face buttons, south east west north, as SDL_GetGamepadButtonLabelForType has each family's
    const struct {
        PadLook look;
        const char *south, *east, *west, *north, *left_shoulder;
    } faces[] = {{PadLook::playstation, "pad-cross", "pad-circle", "pad-square", "pad-triangle", "pad-l1"},
                 {PadLook::xbox, "A", "B", "X", "Y", "L B"},
                 {PadLook::nintendo, "B", "A", "Y", "X", "L"}};
    for (const auto &f : faces) {
        auto mark = [&](const char *button) { return std::string(pad_glyph(f.look, button)->mark); };
        CHECK(mark("a") == f.south && mark("b") == f.east && mark("x") == f.west && mark("y") == f.north);
        CHECK(mark("leftshoulder") == f.left_shoulder);
        CHECK(mark("dpup") == "pad-up"); // (the game's own d-pad on every controller)
        // a button's picture names it and is as wide as its cap
        KeyCap cap = key_cap("Pad leftshoulder", f.look);
        std::optional<PadGlyph> back = pad_glyph_of_picture(cap.picture);
        CHECK(back && std::string(back->mark) == f.left_shoulder && back->width == cap.width);
        // keys are drawn as keys whatever the look
        CHECK(key_cap("Return", f.look).picture == key_cap("Return").picture);
    }
    // the prompts' look: key_cap(name) follows it
    set_pad_look(PadLook::nintendo);
    CHECK(current_pad_look() == PadLook::nintendo && key_cap("Pad a").picture == "pad:switch:a");
    set_pad_look(PadLook::xbox);
    CHECK(key_cap("Pad a").picture == "pad:xbox:a");
    set_pad_look(PadLook::playstation);
    CHECK(key_cap("Pad a").picture == "pad:playstation:a");
    for (const char *none : {"pad-cross", "pad:", "pad:xbox", "pad:xbox:", "pad:sega:a", "pad:xbox:paddle1"}) {
        CHECK(!pad_glyph_of_picture(none));
    }
}

// The drawn pictures (game_art.h): the arrows, each the other's mirror
void test_drawn_art() {
    Vram vram;
    std::optional<ArtImage> left = cut_game_art(vram, "arrow-left"), right = cut_game_art(vram, "arrow-right");
    CHECK(left && right && left->width == 5 && left->height == 9 && right->width == 5 && right->height == 9);
    if (!left || !right) {
        return;
    }
    for (int y = 0; y < 9; y++) {
        for (int x = 0; x < 5; x++) {
            CHECK(left->rgba[size_t(y * 5 + x) * 4 + 3] == right->rgba[size_t(y * 5 + 4 - x) * 4 + 3]);
        }
    }
    CHECK(right->rgba[size_t(4 * 5 + 4) * 4 + 3] == 255 && right->rgba[4 * 4 + 3] == 0); // (the point, a corner)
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

// Left and Right on a number: its stops (Game Speed's presets), from a value between two the next one that way, held at
// the ends; without stops whole steps from its start
void test_number_step() {
    const int stops[] = {60, 75, 100, 125, 150};
    auto next = [&](int now, int delta) { return number_step(60, 150, 1, stops, 5, now, delta); };
    CHECK(next(100, 1) == 125 && next(125, 1) == 150 && next(150, 1) == 150);
    CHECK(next(100, -1) == 75 && next(75, -1) == 60 && next(60, -1) == 60);
    CHECK(next(110, 1) == 125 && next(110, -1) == 100 && next(61, -1) == 60 && next(149, 1) == 150);
    for (int v = 60; v <= 150; v++) { // (the mouse reaches every whole percent)
        CHECK(number_at(60, 150, float(v - 60) / 90.0f) == v);
    }
    CHECK(number_step(0, 100, 5, nullptr, 0, 50, 1) == 55 && number_step(0, 100, 5, nullptr, 0, 50, -1) == 45);
    CHECK(number_step(0, 100, 5, nullptr, 0, 52, 1) == 55 && number_step(0, 100, 5, nullptr, 0, 52, -1) == 50);
    CHECK(number_step(0, 100, 5, nullptr, 0, 100, 1) == 100 && number_step(0, 100, 5, nullptr, 0, 0, -1) == 0);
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
    CHECK(has_carved_letters("Report a Problem") && has_carved_letters("QUIT"));
    CHECK(!has_carved_letters("Key") && !has_carved_letters("") && !has_carved_letters(std::string(33, 'A')));
    std::optional<ArtImage> carved = cut_game_art(vram, "carved:Mods");
    CHECK(carved && carved->height == 16 && carved->rgba.size() == size_t(carved->width) * 16u * 4u);
    CHECK(!cut_game_art(vram, "carved:Key") && !cut_game_art(vram, "carved:"));
    std::optional<ArtImage> frame = cut_game_art(vram, "frame:72x100");
    CHECK(frame && frame->width == 72 && frame->height == 100);
    if (frame) {
        CHECK(frame->rgba[3] == 255 && frame->rgba[(size_t(50) * 72 + 36) * 4 + 3] == 0); // (only around)
    }
    CHECK(!cut_game_art(vram, "frame:8x8"));
    // the stone's TIM, 2 x 1 texels: whole, cut short, another colour depth, no size
    std::vector<uint8_t> tim = {16, 0, 0, 0, 2, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 31, 0, 0, 0x7c};
    std::optional<ArtImage> stone = stone_from_tim(tim);
    CHECK(stone && stone->width == 2 && stone->height == 1 && stone->rgba[0] == 248 && stone->rgba[6] == 248 &&
          stone->rgba[3] == 255);
    CHECK(!stone_from_tim(std::span(tim).first(tim.size() - 1)) && !stone_from_tim(std::span(tim).first(10)));
    tim[4] = 8;
    CHECK(!stone_from_tim(tim));
    tim[4] = 2;
    tim[16] = 0;
    CHECK(!stone_from_tim(tim));
    std::optional<ArtImage> knob = cut_game_art(vram, "knob");
    CHECK(knob && knob->width == 5 && knob->height == 5);
    std::optional<ArtImage> lens = cut_game_art(vram, "row-lit");
    CHECK(lens && lens->width == 126 && lens->height == 10);
}

// the first and the last row that can have the focus, past the headings, notes and dimmed rows (the page's ends)
void test_ends() {
    TestRows rows;
    MenuModel m(rows);
    m.open_at(0);
    CHECK(m.row() == 1 && m.on_first_row() && !m.on_last_row());
    m.press(MenuInput::down);
    CHECK(m.row() == 2 && !m.on_first_row() && !m.on_last_row());
    m.press(MenuInput::down);
    CHECK(m.row() == 4 && !m.on_first_row() && m.on_last_row());
    m.open_at(1);
    CHECK(m.row() == 1 && m.on_first_row() && m.on_last_row());
}

} // namespace

// Quit to Desktop's two presses (PressTwice): a double click is one, a second one too late asks again
void test_press_twice() {
    PressTwice quit;
    CHECK(!quit.waiting(0) && !quit.press(0) && quit.waiting(1));
    CHECK(!quit.press(100));  // (a double click)
    CHECK(quit.press(1000));  // (a moment later: yes)
    CHECK(!quit.waiting(1001) && !quit.press(2000));
    CHECK(!quit.waiting(7000) && !quit.press(7000)); // (too late: it asks again)
    quit.let_go();
    CHECK(!quit.waiting(8000) && !quit.press(8000)); // (the section left and opened again)
}

int main() {
    test_ends();
    test_press_twice();
    test_navigation();
    test_toggle_and_choice();
    test_sections_and_bindings();
    test_four_slots();
    test_key_caps();
    test_pad_glyphs();
    test_drawn_art();
    test_pointer();
    test_number_drag();
    test_number_step();
    test_cues();
    test_sound_finish();
    test_image_stream();
    test_cut();
    if (failures == 0) {
        std::printf("st_player_menu_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
