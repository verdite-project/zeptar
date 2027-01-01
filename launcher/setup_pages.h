// The setup's pages (setup_flow.h). A new page is a new make_ function here and a line in the session's list of
// pages (session.cpp, first_start_pages). A page runs the game's commands (game_process.h) for its work and shows
// their progress, keeps `status` up to date, and answers next at once when it has nothing to ask. From Zeptar's
// launcher/setup_pages.h. Main thread.
#pragma once

#include <memory>
#include <string>

#include "game_process.h"
#include "setup_flow.h"

namespace launcher {

// The disc: dropped on the window, chosen by clicking the drop area (the system's own file chooser), or a path typed
// in; then checked and remembered by the game (zeptar --check-disc). `first_disc`, if given (--disc), is checked as
// the page opens. Answers next once the game has a disc it can play.
std::unique_ptr<SetupPage> make_disc_page(DataStatus &status, std::string first_disc);
// Another disc in place of the one the game has. Cancel answers next with `status` as it was.
std::unique_ptr<SetupPage> make_change_disc_page(DataStatus &status);
// Undub: the other release's disc, for its voices (docs/DISCS.md; undub.h; zeptar --check-voice-disc). Cancel answers
// next with `status` as it was.
std::unique_ptr<SetupPage> make_voice_disc_page(DataStatus &status);

} // namespace launcher
