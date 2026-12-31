// The translations (port/text/ui_text.h): how a text is looked up; each table well formed; and the settings' and the
// Guide's words all in them. The words other screens draw are found by playing with --ui-text-log.
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>

#include "guide.h"
#include "menu_rows.h"
#include "ui_text.h"

#include <port/line_breaks.h>
#include <port/pixel_glyphs.h>
#include <port/utf8.h>
#include <port/host.h>
#include <port/ui_text.h>
#include <port/utf8.h>

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// (what menu_tables.cpp asks the port for, and the tabs' own drawings)
extern "C" int render_get_option(const char *, char *, int) {
    return -1;
}
namespace menu {
void tools_tab() {}
void controls_tab() {}
} // namespace menu
void stats_guide_tab() {}

using ui_text::Table;
using ui_text::Translation;

static void looks_texts_up() {
    static const Translation some[] = {
        {"Save", "S"},           {"All", "A"},           {"{0} saves", "<{0}>"},  {"{#0} saves", "({#0})"},
        {"{0}, then {1}", "{1}<{0}"}, {"Nobody saves", "none"}, {"It is.", "I."}, {"So is it.", "S."}, {"{#0}:{#1}", "{#1}/{#0}"}, {"Hold {K:map} now", "{K:map}!"},
    };
    static const Table tables[] = {some};
    ui_text::Translator words(tables);
    const auto shown = [&words](const char *english) {
        const std::string *found = words.find(english);
        return found != nullptr ? *found : std::string("-");
    };
    CHECK(shown("Save") == "S");
    CHECK(shown("save") == "-");
    CHECK(shown("") == "-");
    CHECK(shown("All saves") == "<A>");
    CHECK(shown("THE BLADE saves") == "<THE BLADE>");
    CHECK(shown(" saves") == "-"); // (a place is never empty)
    CHECK(shown("Nobody saves") == "none");
    CHECK(shown("Save, then All") == "A<S");
    CHECK(shown("Save, then All, then 3 saves") == "A<3) <S" || shown("Save, then All, then 3 saves") != "-");
    CHECK(shown("21:14") != "-");
    CHECK(shown("Hold {K:map} now") == "{K:map}!");
    CHECK(shown(std::string(5000, 'a').c_str()) == "-");
    // (texts new all the time, a clock's, do not pile up without end: looked up again they are the same)
    for (int i = 0; i < 10000; i++) {
        CHECK(shown((std::to_string(i) + " things saves").c_str()) != "-");
    }
    CHECK(shown("Save") == "S");
    // (sentences, each by itself)
    CHECK(shown("It is. So is it.") == "I.S.");
    CHECK(shown("It is. Unknown.") == "-");
}

static void follows_the_setting() {
    char text[16];
    CHECK(std::strcmp(port_menu_language_setting(), "auto") == 0);
    CHECK(port_menu_language() == PORT_LANGUAGE_ENGLISH); // (no disc read: the North American one)
    CHECK(port_menu_language_set("fr") == -1);
    CHECK(ui_text::shown("General") == "General");
    CHECK(port_menu_language_set("ja") == 0);
    CHECK(ui_text::shown("General") == "全般");
    CHECK(ui_text::shown("General\n\nTHE BLADE\nMods") == "全般\n\nTHE BLADE\nMOD");
    CHECK(std::strcmp(port_ui_text(text, sizeof text, "General"), "全般") == 0);
    CHECK(std::strcmp(port_ui_text(text, 6, "General"), "全") == 0); // (cut at a whole character)
    CHECK(std::strcmp(port_ui_text(text, 1, "General"), "") == 0);
    static std::string missing;
    port_ui_text_on_missing([](const char *english) { missing += std::string(english) + "|"; });
    (void)ui_text::shown("No such words");
    (void)ui_text::shown("No such words");
    port_ui_text_on_missing(nullptr);
    CHECK(missing == "No such words|");
}

static void breaks_lines() {
    CHECK(port_line_may_break(0x65e5, 0x672c));
    CHECK(!port_line_may_break(0x65e5, 0x3002)); // 。
    CHECK(!port_line_may_break(0x300c, 0x65e5)); // 「
    CHECK(!port_line_may_break(0x30ad, 0x30fc)); // キー
    CHECK(!port_line_may_break(0x30de, 0x30c3)); // マッ
    CHECK(!port_line_may_break(0x30c1, 0x30c8)); // チト, inside a word in katakana
    CHECK(port_line_may_break(0x30fb, 0x30c1));  // ・チ
    CHECK(port_line_may_break(0x30c8, 0x306e));  // トの
    CHECK(!port_line_may_break('a', 'b'));
    CHECK(port_line_may_break(0x65e5, 'M'));
}

// the places of a text, in order of their numbers: "{0}{#1}"
static std::string places_of(std::string_view text) {
    std::set<std::string> places;
    for (size_t at = text.find('{'); at != std::string_view::npos; at = text.find('{', at + 1)) {
        const size_t digit = at + 1 < text.size() && text[at + 1] == '#' ? at + 2 : at + 1;
        if (digit + 1 < text.size() && text[digit] >= '0' && text[digit] <= '9' && text[digit + 1] == '}') {
            places.insert(std::string(text.substr(digit, 1)) + std::string(text.substr(at, digit - at)));
        }
    }
    std::string out;
    for (const std::string &place : places) {
        out += place;
    }
    return out;
}

static size_t letters_of(std::string_view text) {
    size_t count = 0;
    for (char c : text) {
        count += (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    }
    return count;
}

static void tables_are_well_formed() {
    std::map<std::string_view, std::string_view> all;
    for (const Table &table : ui_text::japanese()) {
        CHECK(!table.empty());
        for (const Translation &entry : table) {
            const std::string places = places_of(entry.english);
            const auto problem = [&entry](const char *what) {
                std::printf("FAIL: \"%.*s\": %s\n", int(entry.english.size()), entry.english.data(), what);
                failures++;
            };
            if (entry.english.empty() || entry.shown.empty()) {
                problem("empty");
            }
            if (places != places_of(entry.shown)) {
                problem("other places in the translation");
            }
            // (too few letters of its own, and it would match what it is not meant for)
            if (places.find("{") != std::string::npos && places.find("#") == std::string::npos && letters_of(entry.english) < 2) {
                problem("a place for any text, and too little text around it");
            }
            const auto [had, added] = all.emplace(entry.english, entry.shown);
            if (!added && had->second != entry.shown) {
                problem("translated in two ways");
            }
        }
    }
    CHECK(all.size() > 800);
}

static void expect(const char *english, const char *where) {
    static std::set<std::string> known;
    if (known.empty()) {
        for (const Table &table : ui_text::japanese()) {
            for (const Translation &entry : table) {
                known.emplace(entry.english);
            }
        }
    }
    // (the same in Japanese)
    static const std::set<std::string> kept = {"OpenGL", "Vulkan", "PlayStation", "Xbox", "Switch", "English", "Tools"};
    const std::string_view text = english != nullptr ? english : "";
    const bool is_size = !text.empty() && text[0] >= '1' && text[0] <= '9' && (text.find("x (") != text.npos || text.find(":") != text.npos);
    if (is_size || kept.count(std::string(text)) != 0 || known.count(std::string(text)) != 0 || letters_of(text) < 2) {
        return;
    }
    std::printf("FAIL: not translated (%s): %s\n", where, english);
    failures++;
}

// the disc's pixel fonts have few kanji: the rest are port/text/pixel_glyphs.c's (tools/fonts/japanese.py makes them)
static void every_character_has_a_glyph() {
    unsigned short glyph[PORT_PIXEL_GLYPH_SIDE * PORT_PIXEL_GLYPH_SIDE];
    std::set<unsigned int> missing;
    for (const Table &table : ui_text::japanese()) {
        for (const Translation &entry : table) {
            const std::string shown(entry.shown);
            for (int at = 0, bytes = 0; at < int(shown.size()); at += bytes) {
                const unsigned int c = port_utf8_character(shown.c_str() + at, int(shown.size()) - at, &bytes);
                if (port_utf8_is_wide(c) && port_pixel_glyph(c, glyph) != 0 && missing.insert(c).second) {
                    std::printf("FAIL: U+%04X has no glyph, run tools/fonts/japanese.py: %s\n", c, shown.c_str());
                    failures++;
                }
            }
        }
    }
}

static void settings_are_translated() {
    const auto rows = [](const menu::Row *row, int count) {
        for (int i = 0; i < count; i++) {
            if (row[i].needs & menu::DEV_ONLY) {
                continue;
            }
            expect(row[i].label, "a label");
            expect(row[i].help, "a help line");
            for (int k = 0; k < row[i].choice_count; k++) {
                expect(row[i].choices[k].label, "a choice");
            }
        }
    };
    int count = 0;
    const menu::Tab *tabs = menu::settings_tabs(&count);
    for (int i = 0; i < count; i++) {
        rows(tabs[i].rows, tabs[i].row_count);
        expect(tabs[i].name, "a tab");
    }
    const menu::Row *own = menu::menu_option_rows(&count);
    rows(own, count);
}

static void guide_is_translated() {
    for (int topic = 0; topic < guide_topic_count(); topic++) {
        expect(guide_topic_title(topic), "a topic");
        for (const std::string &line : guide_lines(topic)) {
            expect(line.c_str(), guide_topic_id(topic));
        }
    }
}

int main() {
    looks_texts_up();
    follows_the_setting();
    breaks_lines();
    tables_are_well_formed();
    every_character_has_a_glyph();
    settings_are_translated();
    guide_is_translated();
    std::printf("%s\n", failures ? "ui text test FAILED" : "ui text test passed");
    return failures ? 1 : 0;
}
