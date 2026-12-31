// The words of Zeptar's own screens in another language (docs/F1_MENU.md, "Languages"). The screens' code is English and stays
// so: what draws a text asks shown() for it, and a text no table has (an item's name, a path) is shown as it is.
//
// A table is a list of English and the same in the other language. English put together while running is one entry with
// places in it:
//   {0} .. {9}    any text, translated itself where a table has it
//   {#0} .. {#9}  a number ("12", "-3", "1.5", "21:14")
// "Drops {0}" is "Drops THE BLADE", and "{0} saves" would be "All saves" too: {#0} where only a number is meant.
// A text no entry has is its lines, each looked up by itself, and a line its sentences, where every one has an entry.
// An entry without places comes before one with, and of those the one with the most letters of its own.
//
// To add a text: one line in the table of its screen (japanese_*.cpp). To add a language: its tables, and its line in
// ui_text.cpp's `tables_of`.
#ifndef PORT_TEXT_UI_TEXT_H
#define PORT_TEXT_UI_TEXT_H

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ui_text {

struct Translation {
    std::string_view english, shown;
};
using Table = std::span<const Translation>;

// Looks texts up in a language's tables. Any thread, each its own
class Translator {
public:
    explicit Translator(std::span<const Table> tables);

    // nullptr: no table has it. Good until the next call
    const std::string *find(std::string_view english);

private:
    struct Pattern {
        const Translation *entry;
        size_t letters; // of its own, without its places
    };
    std::string filled(std::string_view shown, const std::map<char, std::string> &values, int depth) const;
    bool translate(std::string_view english, std::string &out, int depth) const;
    bool translate_sentences(std::string_view english, std::string &out) const;

    std::unordered_map<std::string_view, std::string_view> whole_;
    std::vector<Pattern> patterns_; // the most letters first
    std::unordered_map<std::string, std::string> found_; // what was asked for, so a screen drawn again costs a look-up
    std::unordered_set<std::string> missing_;
};

// `english` in the menus' language (port_menu_language). Main thread
std::string shown(std::string_view english);

// The Japanese, a table a screen
std::span<const Table> japanese();
extern const Table japanese_menu, japanese_settings, japanese_controls, japanese_setup, japanese_guide, japanese_saves,
    japanese_map, japanese_stats, japanese_versus, japanese_messages, japanese_launcher;

} // namespace ui_text

#endif
