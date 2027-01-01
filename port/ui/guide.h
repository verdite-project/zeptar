// The Guide (docs/F1_MENU.md "The Guide"): how the game works, with the true numbers, from the decomp (docs/STATS.md,
// "The game's formulas"). One place for its words: the player menu's Guide section (port/ui/player_menu.cpp, a topic
// list and the chosen topic's page) and the developers' menu's Guide tab (port/ui/stats_view.cpp, stats_guide_tab).
//
// Each topic is written as lines of a small markup:
//   "= ..."      the topic's one-line summary (its first line)
//   "# ..."      a subheading
//   "- ..."      a bullet
//   "|! a | b"   a table's header row; "| a | b" a table's row (consecutive rows make one table)
//   anything else, a short paragraph
// and inside a line:
//   {A0}..{A13}  an attribute's short name (STR .. SOL), {E0}..{E5} an element's (Fire .. Dark), {D0}..{D2} a weapon
//                damage kind's (Slash, Smash, Pierce): off the disc where the names are read (guide_set_names)
//   {K:id}       an action's key or button (controls.h's ids: "stats", "right_hand"), as its picture in the player
//                menu (the binds and the controller in use), its binding's name elsewhere
//   *...*        a term or number to stand out (sparingly)
// C++17, no exceptions (stats_view.cpp's options).
#ifndef PORT_UI_GUIDE_H
#define PORT_UI_GUIDE_H

#include <string>
#include <vector>

// the names {A}, {E} and {D} stand for (stats_view.cpp sets the disc's; until then the English short forms)
struct GuideNames {
    const char *(*attribute)(int i);   // 0..13
    const char *(*element)(int i);     // 0..5
    const char *(*damage_kind)(int i); // 0..2
};
void guide_set_names(const GuideNames &names);

enum class GuideBlockKind { summary, heading, text, bullet, table };

// a block of a topic, names put in ({A}, {E}, {D}); keys ({K:id}) and marks (*...*) left in for the drawing
struct GuideBlock {
    GuideBlockKind kind;
    std::string text;                           // all but a table
    std::vector<std::vector<std::string>> rows; // a table's rows, each its cells
    bool header = false;                        // a table: its first row is a header
};

int guide_topic_count();
// the topic's title ("Attributes") and id ("attributes": --ui-shot guide:attributes)
const char *guide_topic_title(int topic);
const char *guide_topic_id(int topic);
// the topic of that id, or -1
int guide_topic_of(const char *id);
std::vector<GuideBlock> guide_blocks(int topic);
// its lines as written, in English (the translations' test, port/text/tests/)
std::vector<std::string> guide_lines(int topic);

// a key's picture for an action (PORT_ACT_*): the player menu's key_rml of its binding; empty for none
typedef std::string (*GuideKeyRml)(int action);
// the topic's page in the menus' language (port/include/port/ui_text.h) as RML for the player menu (menu.rcss "The Guide"): its title, summary, subheadings, bullets and
// tables, keys as pictures (key)
std::string guide_topic_rml(int topic, GuideKeyRml key);
// a line as plain text: marks dropped, a key as its first binding's name in brackets ("[F6]") through `binding`
// (port_controls_binding(action, 0); nullptr: the action's id)
typedef const char *(*GuideBinding)(int action);
std::string guide_plain(const std::string &text, GuideBinding binding);

// what is wrong with the topics' markup in the menus' language (a table's rows of different lengths, a topic without its summary first, an
// unknown name or key, a mark left open), one problem a line; empty when every topic is well formed (the unit test)
std::string guide_check();

#endif
