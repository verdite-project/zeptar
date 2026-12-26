// What a Load, Save or New Game screen shows, as words (docs/SAVE_STATES.md "Save screens"): port/ui/save_screen.h fills one
// in for each picture, port/ui/save_view.h draws it. Words are in any case: the game's font has capitals only.
#ifndef PORT_UI_SAVE_SHEET_H
#define PORT_UI_SAVE_SHEET_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "hud_canvas.h"

namespace player_menu {

enum class SaveTitle { load, save, new_game };

// What a prompt does when it is clicked
enum class SaveAction { none, choose, back, remove, rename, new_game_plus, next_slot };

// Words at the left and at the right of one line
struct SaveLine {
    std::string left, right;
    hud::Ink left_ink = hud::Ink::dim, right_ink = hud::Ink::dim;
};

struct SaveRow {
    std::array<SaveLine, 3> lines;
};

struct SavePicture {
    enum class From {
        nowhere, // no box for one
        missing, // the save has none
        file,    // its .stthumb
        play,    // where the player stands (save_file.h save_thumb_kept)
    };
    From from = From::nowhere;
    std::string path;
    int64_t version = 0; // another number: another picture, though the path is the same (a save written over)
};

// A question over the screen: yes or no, or a name being typed
struct SaveQuestion {
    std::string ask;
    std::vector<hud::Words> lines;
    int choice = 1; // 0 yes, 1 no
    std::optional<std::string> typed;
};

struct SavePrompt {
    std::vector<std::string> buttons; // bindings' names ("Return", "Pad a")
    std::string words;
    SaveAction action = SaveAction::none;
};

struct SaveSheet {
    static constexpr int rows_shown = 4;

    SaveTitle title = SaveTitle::load;
    std::string where, count;  // at the right of the title: the slot, and which of its saves
    std::vector<SaveRow> rows; // those in view, rows_shown at most
    int first = 0;             // the number of rows[0] in the whole list
    int focus = 0;             // the focused row's number
    bool more_below = false;   // (more above: first > 0)
    SavePicture picture;
    std::vector<SaveLine> facts; // under the picture
    hud::Words help;             // a line along the bottom
    std::optional<SaveQuestion> question;
    std::vector<SavePrompt> prompts;
};

} // namespace player_menu

#endif
