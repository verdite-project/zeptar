// The figures the game keeps from you about what is in focus on its screen (docs/STATS.md): the item against what is worn
// in its slot, what it does that no screen shows, a spell, an attribute, a creature. Words and numbers only: how they
// look is port/ui/stats_view.cpp's. The game's names are the disc's, the rest our own words.
//
// Read only: the game's side (game/st_stats.c) copies what is needed at the vblank. Main thread.
#ifndef PORT_UI_STATS_SHEET_H
#define PORT_UI_STATS_SHEET_H

#include <string>
#include <vector>

#include "hud_canvas.h"

// Which figure one is, for a layout that puts them on pages of their own
enum class StatsGroup {
    gear,      // attacks and defenses
    element,   // the defenses against the six elements
    health,    // max HP
    magic,     // max MP
    more,      // the rest: the shield raised, the hands' magic, the weight, the durability
    attribute, // STR .. SOL
};

struct StatsFigure {
    StatsGroup group;
    std::string label, value;
    std::string change; // empty: none
    hud::Ink change_ink = hud::Ink::good;
};

using StatsNote = hud::Words;

inline constexpr int held_row_most = 300; // how wide a row over play may be: a 4:3 screen's 320 columns with an edge

struct StatsSheet {
    enum class Layout { none, equip, page, held }; // over the equip screen's figures, a page of its own, an item held up
    Layout layout = Layout::none;
    int screen = 0;            // PORT_FOCUS_*
    std::string title, against; // the item, and what it is compared with ("VS SHORT SWORD")
    std::vector<StatsFigure> figures;
    std::vector<StatsNote> notes;   // about the figures
    std::vector<StatsNote> special; // what it does that no screen shows
    std::vector<hud::Row> held;     // Layout::held: what the item does in a few words, a row for each kind of them

    bool blank() const { return figures.empty() && notes.empty() && special.empty(); }
};

// What is in focus now; Layout::none for nothing, or with the setting off. Logged when it changes (--stats-log)
StatsSheet stats_sheet_now();
// the equip screen shows a weapon that takes both hands, and its note is on (port/include/port/gameplay.h)
bool stats_two_handed_shown();

// The rows a shop's list of the player's own items has on the screen, top first: worn or not
struct StatsShopRows {
    bool trade = false; // TRADE, else REPAIR
    std::vector<bool> worn;
};
StatsShopRows stats_shop_rows();

#endif
