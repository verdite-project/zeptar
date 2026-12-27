// "The game stopped" (docs/LAUNCHER.md): what happened, where the log is, and the log's end, in a window of its own
// once the game has ended; in the system's pop-up where the window cannot open. From Zeptar's
// launcher/stopped_page.h. Main thread.
#pragma once

#include <filesystem>
#include <string>

#include "crash_report.h"
#include "game_stopped.h"

namespace launcher {

// Shown until the player closes it. Its Report problem makes a crash report from `facts` in the data folder `data`
// and opens the issue form (crash_report.h)
void show_game_stopped(const std::filesystem::path &data, const CrashFacts &facts, const std::string &version_text);

// The page's words after its title, for `stopped` (tested: tests/launcher_test.cpp)
std::string stopped_title(const GameStopped &stopped);
std::string stopped_body(const GameStopped &stopped);

} // namespace launcher
