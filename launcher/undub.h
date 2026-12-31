// Undub: the voices of the other release's disc with the text of the game's own (docs/DISCS.md, "Undub"). What it is
// called and which disc it asks for depend on the game's disc: Japanese voices for the North American one, English
// voices for the Japanese one. Pure. Any thread.
#pragma once

#include <string_view>

namespace launcher {

struct UndubWords {
    // the home page
    const char *title;
    const char *choose; // the button
    const char *hint;
    // the page that takes the disc
    const char *page_name;
    const char *drop;
    const char *requires_text;
};

// For a game's disc whose text is in `disc_language` ("en" or "ja", DataStatus::disc_language)
[[nodiscard]] const UndubWords &undub_words(std::string_view disc_language);

} // namespace launcher
