// The Load, Save and New Game screens' look (docs/SAVE_STATES.md "Save screens"): the game's memory card screen's panel, title,
// boxes and question, in its font, on the HUD's canvas. All of it is in the 4:3 screen's 320 x 240 pixels, so it is whole
// at 240 lines; a wider canvas only has more of the darkened game at its sides. Main thread (the menus').
#ifndef PORT_UI_SAVE_VIEW_H
#define PORT_UI_SAVE_VIEW_H

#include <cstdint>
#include <optional>

#include "game_art.h"
#include "hud_canvas.h"
#include "save_sheet.h"

namespace player_menu {

// What is at a point of the screen
struct SaveSpot {
    enum class Kind { nothing, row, scroll_up, scroll_down, choice, prompt };
    Kind kind = Kind::nothing;
    int index = 0; // the row's number in the whole list, the choice (0 yes, 1 no), the prompt's place in the sheet
};

// x, y on the 320 x 240 screen; under a question only its choices and the prompts are there
SaveSpot save_spot_at(const SaveSheet &sheet, int x, int y);

class SaveView {
public:
    // over all of `canvas`. now_ms: a clock, for the focus's glow and for long words passing by
    void draw(hud::Canvas &canvas, const SaveSheet &sheet, uint64_t now_ms);

private:
    void draw_picture(hud::Canvas &canvas, int left, const SavePicture &picture);
    uint64_t focused_for(const SaveSheet &sheet, uint64_t now_ms);

    SavePicture shown_;               // whose picture is kept
    std::optional<ArtImage> picture_; // at the size it is drawn; nullopt: it could not be read
    std::string focus_;               // what had the focus in the last picture, and since when
    uint64_t focus_since_ms_ = 0;
};

} // namespace player_menu

#endif
