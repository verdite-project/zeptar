// One run of the launcher (docs/LAUNCHER.md, "What it does"): the disc when the game has none yet, then the
// game. The window opens only when the player has something to do or see. Main thread.
#pragma once

#include <string>
#include <vector>

namespace launcher {

struct LaunchOptions {
    bool show_launcher = false;         // --launcher: the home page instead of going straight in
    std::string disc;                   // --disc PATH, or a path given alone: checked and remembered when the game has no disc yet, else played this once
    std::string mod_link;               // a zeptar:// link: its mod asked about first (mod_page.h)
    std::vector<std::string> game_args; // after "--": passed to the game
    std::vector<std::string> launcher_args; // all of them but the link: for the launcher an update starts
};

// The launcher's exit code: the game's, or 0 when the player closed the window, or 1 on an error.
[[nodiscard]] int run_session(const LaunchOptions &options);

} // namespace launcher
