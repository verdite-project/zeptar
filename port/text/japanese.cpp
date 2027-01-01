// The Japanese tables together (ui_text.h)
#include "ui_text.h"

namespace ui_text {

std::span<const Table> japanese() {
    // (made at the first use: a table of another file may not be made yet when this file's are)
    static const Table all[] = {japanese_menu,  japanese_settings, japanese_controls, japanese_setup,    japanese_guide,   japanese_saves,
                                japanese_map,   japanese_stats,    japanese_versus,   japanese_messages, japanese_launcher};
    return all;
}

} // namespace ui_text
