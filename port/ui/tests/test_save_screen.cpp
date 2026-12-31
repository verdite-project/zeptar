// The Load, Save and New Game screens without a game: what they say (port/ui/save_screen.h) from made-up saves, that all of it
// is on the 320 x 240 screen, what is under the pointer and how it draws (port/ui/save_view.h). The font is made up: every
// letter 6 x 12, as most of the disc's are.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "hud_art.h"
#include "save_screen.h"
#include "save_text.h"
#include "save_view.h"

extern "C" {
#include "../../platform/save_file.h"
#include "../../platform/save_slots.h"
#include <port/controls.h>
#include <port/saves.h>
}

namespace {

int failures;
#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// ---- The host the screens ask, made up ------------------------------------------------------------------------------

struct Host {
    std::vector<PortSaveEntry> saves;
    std::vector<std::pair<int, std::string>> slots;
    int current = 1;
    bool from_title = false;
    std::string message;
    std::string chosen; // the last choice handed over
    PortQuickInfo player{};
};
Host host;

PortSaveEntry entry(int slot, int kind, int number) {
    PortSaveEntry e{};
    e.slot = slot;
    e.kind = kind;
    e.number = number;
    e.time = int64_t(std::time(nullptr)) - 400LL * 86400; // (another year: a date without a time)
    e.exact = 1;
    e.facts.area = 1;
    e.facts.hp = 612;
    e.max_hp = 752;
    e.facts.play_seconds = 3 * 3600 + 12 * 60 + 40;
    std::snprintf(e.path, sizeof e.path, "%d/%d/%d", slot, kind, number);
    return e;
}

} // namespace

extern "C" {
void port_log(const char *, ...) {}
int st_names_font_glyph(int, int, unsigned short *out, int *w, int *h) {
    *w = 6;
    *h = 12;
    std::fill(out, out + 72, static_cast<unsigned short>(0x7fff));
    return 0;
}
const char *automap_area_name(int area) { return area == 1 ? "WATERY LABYRINTH AREA" : "SHOP"; }
const char *automap_area_world(int area) { return area == 1 ? "WATER WORLD" : nullptr; }
const char *port_controls_first_key(int) { return ""; }
const char *port_controls_confirm_button(void) { return "Pad a"; }
const char *port_controls_back_button(void) { return "Pad b"; }

int port_save_slot(void) { return host.current; }
int port_save_slot_list(int *out, int max) {
    int n = 0;
    for (const auto &slot : host.slots) {
        if (n < max) {
            out[n++] = slot.first;
        }
    }
    return n;
}
int port_save_slot_used(int) { return 1; }
int port_save_slot_first_empty(void) { return int(host.slots.size()) + 1; }
void port_save_slot_name(int slot, char *out, size_t size) {
    std::snprintf(out, size, "Slot %d", slot);
    for (const auto &known : host.slots) {
        if (known.first == slot && !known.second.empty()) {
            std::snprintf(out, size, "%s", known.second.c_str());
        }
    }
}
void port_save_slot_last_played(int, char *out, size_t size) { std::snprintf(out, size, "2020-02-03 04:05:06"); }
int port_save_slot_rename(int, const char *name) {
    host.chosen = std::string("rename ") + name;
    return 0;
}
int port_save_slot_delete(int) { return 0; }

int port_saves_list(int slot, int quick, int manual, PortSaveEntry *out, int max) {
    int n = 0;
    for (const PortSaveEntry &e : host.saves) {
        if (e.slot == slot && (e.kind == SAVE_KIND_QUICK ? quick : manual) && n < max) {
            out[n++] = e;
        }
    }
    return n;
}
int port_saves_from_title(void) { return host.from_title; }
const char *port_saves_message(void) { return host.message.c_str(); }
const PortQuickInfo *port_saves_player(void) { return &host.player; }
void port_saves_choose(const PortSaveEntry *e) { host.chosen = e->path; }
void port_saves_choose_new_in(int slot) { host.chosen = "new in " + std::to_string(slot); }
void port_saves_choose_slot(int slot, int clear) {
    host.chosen = "start in " + std::to_string(slot) + (clear ? " cleared" : "");
}
int port_saves_choose_new_game_plus(const PortSaveEntry *e) {
    host.chosen = std::string("plus ") + e->path;
    return 1;
}
void port_saves_back(void) { host.chosen = "back"; }
int port_saves_delete(const PortSaveEntry *) { return 0; }

unsigned char *save_thumb_read(const char *, int *w, int *h) { // 256 x 144, all of one colour
    *w = THUMB_W;
    *h = THUMB_H;
    auto *pixels = static_cast<unsigned char *>(std::malloc(THUMB_W * THUMB_H * 4));
    if (pixels != nullptr) {
        std::memset(pixels, 200, THUMB_W * THUMB_H * 4);
    }
    return pixels;
}
const unsigned char *save_thumb_kept(int *, int *) { return nullptr; }
}

// (the disc's art: a button is 16 wide here, or as wide as the longest key)
namespace hud {
int button_width(std::string_view binding, int) { return binding.starts_with("Pad ") ? 16 : 6 * int(binding.size()) + 6; }
int button(Canvas &, int, int, std::string_view binding, int across) { return button_width(binding, across); }
bool art_at(Canvas &, int, int, std::string_view) { return true; }
} // namespace hud

namespace {

using namespace player_menu;
using Kind = SaveSpot::Kind;

void made_up_host() {
    host = Host{};
    host.slots = {{1, ""}, {2, "The Longest Name a Slot Can Have, Forty."}, {3, ""}};
    for (int i = 0; i < 3; i++) {
        host.saves.push_back(entry(1, SAVE_KIND_QUICK, i));
    }
    for (int i = 9; i > 0; i--) {
        host.saves.push_back(entry(1, SAVE_KIND_MANUAL, i));
    }
    host.saves.push_back(entry(2, SAVE_KIND_MANUAL, 1));
    host.saves.back().facts.cleared = 1;
    host.saves.back().facts.plus = 1;
}

// The first spot of that kind and index on the screen; false: nowhere
bool find(const SaveSheet &sheet, Kind kind, int index, int &x, int &y) {
    for (y = 0; y < 240; y += 2) { // (each is wider and taller than that)
        for (x = 0; x < 320; x += 2) {
            const SaveSpot spot = save_spot_at(sheet, x, y);
            if (spot.kind == kind && spot.index == index) {
                return true;
            }
        }
    }
    return false;
}

bool on_screen(const SaveSheet &sheet, Kind kind, int index) {
    int x = 0, y = 0;
    return find(sheet, kind, index, x, y);
}

const SavePrompt *prompt_for(const SaveSheet &sheet, SaveAction action) {
    for (const SavePrompt &prompt : sheet.prompts) {
        if (prompt.action == action) {
            return &prompt;
        }
    }
    return nullptr;
}

// Everything the sheet has a place for is there, and nothing under the facts runs into the help
void check_sheet(const SaveSheet &sheet) {
    CHECK(sheet.rows.size() <= size_t(SaveSheet::rows_shown));
    for (size_t i = 0; i < sheet.prompts.size(); i++) {
        CHECK(on_screen(sheet, Kind::prompt, int(i)));
    }
    CHECK(sheet.facts.size() <= 6);
    CHECK(sheet.focus >= sheet.first && sheet.focus < sheet.first + int(sheet.rows.size()));
    for (const SaveRow &row : sheet.rows) {
        for (const SaveLine &line : row.lines) {
            CHECK(hud::text_width(hud::Font::page, line.right) <= 144);
        }
    }
}

void test_load() {
    made_up_host();
    SaveScreen screen;
    screen.open(PORT_SAVES_SCREEN_LOAD);
    SaveSheet sheet = screen.sheet(false);
    check_sheet(sheet);
    CHECK(sheet.title == SaveTitle::load && sheet.where == "3 slots" && sheet.rows.size() == 3);
    CHECK(sheet.rows[0].lines[0].left == "Slot 1" && sheet.rows[0].lines[0].right == "Active");
    CHECK(sheet.rows[0].lines[1].left == "WATER WORLD" && sheet.rows[0].lines[2].left == "WATERY LABYRINTH AREA");
    CHECK(sheet.rows[1].lines[1].right == "NG+ Cleared");
    CHECK(sheet.rows[2].lines[1].left == "Nothing saved yet");
    CHECK(prompt_for(sheet, SaveAction::rename) != nullptr);

    screen.press(MenuInput::confirm); // slot 1's 12 saves
    sheet = screen.sheet(false);
    check_sheet(sheet);
    CHECK(sheet.count == "1/12" && sheet.first == 0 && sheet.more_below);
    CHECK(sheet.rows[0].lines[0].left == "Quick" && sheet.rows[3].lines[0].left == "Save 9");
    CHECK(sheet.facts.size() == 6 && sheet.facts[0].right == "612/752" && sheet.facts[3].right == "3:12:40");
    CHECK(!on_screen(sheet, Kind::scroll_up, 0) && on_screen(sheet, Kind::scroll_down, 0));
    for (int i = 0; i < 20; i++) {
        screen.press(MenuInput::down);
        check_sheet(screen.sheet(true));
    }
    sheet = screen.sheet(false);
    CHECK(sheet.focus == 11 && sheet.first == 8 && !sheet.more_below);
    CHECK(on_screen(sheet, Kind::scroll_up, 0) && !on_screen(sheet, Kind::scroll_down, 0));
    CHECK(on_screen(sheet, Kind::row, 8) && on_screen(sheet, Kind::row, 11) && !on_screen(sheet, Kind::row, 7));
    screen.press(MenuInput::up); // (in view already: nothing scrolls)
    CHECK(screen.sheet(false).first == 8);

    screen.press(MenuInput::clear);
    sheet = screen.sheet(false);
    check_sheet(sheet);
    CHECK(sheet.question && sheet.question->ask == "Delete this save?" && sheet.question->choice == 1);
    CHECK(on_screen(sheet, Kind::choice, 0) && on_screen(sheet, Kind::choice, 1) && !on_screen(sheet, Kind::row, 10));
    screen.point_at_choice(0);
    CHECK(screen.sheet(false).question->choice == 0);
    screen.click_choice(1);
    CHECK(!screen.sheet(false).question);
    screen.click_row(10);
    CHECK(host.chosen == "1/1/2" && screen.chosen());
}

void test_notes() {
    made_up_host();
    host.saves[0].exact = 0;
    SaveScreen screen;
    screen.open(PORT_SAVES_SCREEN_LOAD);
    screen.press(MenuInput::confirm);
    CHECK(screen.sheet(false).help.text == "From another build: loads like a normal save.");
    screen.press(MenuInput::down);
    CHECK(screen.sheet(false).help.text == "The exact moment, creatures included.");
    host.message = "That save cannot be read";
    CHECK(screen.sheet(false).help.text == host.message && screen.sheet(false).help.ink == hud::Ink::bad);
}

void test_new_game_plus() {
    for (const bool title : {false, true}) {
        made_up_host();
        host.from_title = title;
        SaveScreen screen;
        screen.open(PORT_SAVES_SCREEN_LOAD);
        screen.press(MenuInput::down);
        screen.press(MenuInput::confirm);
        SaveSheet sheet = screen.sheet(true);
        check_sheet(sheet);
        CHECK((prompt_for(sheet, SaveAction::new_game_plus) != nullptr) == title);
        if (!title) {
            continue;
        }
        CHECK(prompt_for(sheet, SaveAction::new_game_plus)->words == "NG+2");
        screen.click_action(SaveAction::new_game_plus);
        sheet = screen.sheet(true);
        check_sheet(sheet);
        CHECK(sheet.question && sheet.question->ask == "Start New Game+2?");
        CHECK(on_screen(sheet, Kind::choice, 0));
        screen.click_choice(0);
        CHECK(host.chosen == "plus 2/1/1");
    }
}

void test_save() {
    made_up_host();
    host.player.area = 1;
    host.player.hp = 5;
    host.player.max_hp = 9;
    SaveScreen screen;
    screen.open(PORT_SAVES_SCREEN_SAVE);
    SaveSheet sheet = screen.sheet(false);
    check_sheet(sheet);
    CHECK(sheet.title == SaveTitle::save && sheet.rows[0].lines[0].left == "New Save" && sheet.count == "1/10");
    CHECK(sheet.picture.from == SavePicture::From::play && sheet.facts[2].right == "5/9");
    CHECK(prompt_for(sheet, SaveAction::remove) == nullptr);
    screen.press(MenuInput::down);
    screen.press(MenuInput::confirm);
    CHECK(screen.sheet(false).question->ask == "Overwrite this save?" && host.chosen.empty());
    screen.press(MenuInput::back);
    for (int i = 0; i < 3; i++) {
        screen.press(MenuInput::next_section);
    }
    sheet = screen.sheet(false);
    check_sheet(sheet);
    CHECK(sheet.where == "Slot 4 (new)" && sheet.rows.size() == 1 && sheet.count.empty());
    screen.press(MenuInput::confirm);
    CHECK(host.chosen == "new in 4");
}

void test_new_game() {
    made_up_host();
    SaveScreen screen;
    screen.open(PORT_SAVES_SCREEN_NEW_GAME);
    SaveSheet sheet = screen.sheet(false);
    check_sheet(sheet);
    CHECK(sheet.title == SaveTitle::new_game && sheet.rows.size() == 4 && sheet.rows[0].lines[0].left == "New Slot");
    CHECK(sheet.picture.from == SavePicture::From::nowhere);
    screen.click_row(1); // slot 1, which has saves
    sheet = screen.sheet(false);
    check_sheet(sheet);
    CHECK(sheet.question && sheet.question->ask == "Delete these saves and start?" && host.chosen.empty());
    screen.click_choice(0);
    CHECK(host.chosen == "start in 1 cleared");
}

void test_rename() {
    made_up_host();
    SaveScreen screen;
    screen.open(PORT_SAVES_SCREEN_LOAD);
    screen.press(MenuInput::down);
    screen.rename_start();
    SaveSheet sheet = screen.sheet(true);
    check_sheet(sheet);
    CHECK(sheet.question && sheet.question->typed && sheet.question->typed->size() == 40);
    CHECK(!on_screen(sheet, Kind::choice, 0) && sheet.prompts[0].buttons[0] == "Return");
    screen.press(MenuInput::confirm);
    CHECK(host.chosen.starts_with("rename The Longest"));
}

void test_places_of_mods() {
    CHECK(save_place_lines(7).first == "SHOP" && save_place_lines(7).second.empty());
    CHECK(!save_place_lines(-1).first.empty());
}

void test_when() {
    struct tm day {};
    day.tm_year = 126;
    day.tm_mon = 0;
    day.tm_mday = 1;
    day.tm_hour = 12;
    day.tm_isdst = -1;
    const int64_t noon = int64_t(std::mktime(&day)), one_day = 86400;
    CHECK(save_when_short(noon, noon) == "Today 12:00");
    CHECK(save_when_short(noon - one_day, noon) == "Yesterday 12:00"); // (over the new year)
    CHECK(save_when_short(noon - 2 * one_day, noon) == "2025-12-30");
    CHECK(save_when_short(noon, noon + 3 * one_day) == "01-01 12:00");
}

void test_drawing() {
    made_up_host();
    std::snprintf(host.saves[0].thumb, sizeof host.saves[0].thumb, "a.stthumb");
    SaveScreen screen;
    screen.open(PORT_SAVES_SCREEN_LOAD);
    screen.press(MenuInput::confirm);
    SaveView view;
    hud::Canvas canvas;
    for (const int columns : {320, 427, 760}) {
        canvas.reset(columns);
        view.draw(canvas, screen.sheet(false), 0);
        const auto at = [&](int x, int y) { return canvas.rgba()[(size_t(y) * size_t(columns) + size_t((columns - 320) / 2 + x)) * 4]; };
        CHECK(at(241, 74) == 200); // the picture's middle
        CHECK(at(241, 36) == 0);   // over a wide one the box is black
        CHECK(at(100, 32) >= 200); // the focused row's box
        CHECK(at(100, 72) == 64);  // the next one's
    }
    for (int i = 0; i < 12; i++) { // (each question and row, at the smallest canvas there can be: nothing outside it)
        screen.press(i % 3 == 0 ? MenuInput::clear : i % 3 == 1 ? MenuInput::back : MenuInput::down);
        canvas.reset(320);
        view.draw(canvas, screen.sheet(i % 2 == 0), uint64_t(i) * 700);
    }
}

} // namespace

int main() {
    test_load();
    test_notes();
    test_new_game_plus();
    test_save();
    test_new_game();
    test_rename();
    test_places_of_mods();
    test_when();
    test_drawing();
    std::printf("%s\n", failures == 0 ? "save screens: all passed" : "save screens: FAILED");
    return failures == 0 ? 0 : 1;
}
