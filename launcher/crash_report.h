// The crash report: "The game stopped" page's Report problem (stopped_page.cpp). The game cannot report its own
// crash, so the launcher, which kept its log, makes the zip the F1 menu's Create Report would (port/report/,
// docs/PROBLEM_REPORTS.md) from what is left: <data>/reports/zeptar-crash-<time>.zip, and the issue form's link, titled
// with how the game ended. Holyland's launcher/crash_report.h in shape. Main thread; no window here
// (tests/launcher_test.cpp).
//
//   README.txt         what is in it
//   crash.txt          how the game ended, the launcher's version, the game's command line
//   system.txt         the PC (port/report/pc_facts.hpp); the GPU is in the log's first lines
//   environment.txt    the game's command line and the variables that change the game or the GPU's driver
//   settings.ini       the settings file
//   logs/game.log      the run that stopped: its first lines and its end
//   logs/previous.log  the run before it
//   saves/quick/, saves/manual/  the current save slot's quick saves and manual saves
#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "game_stopped.h"

namespace launcher {

struct CrashFacts {
    GameStopped stopped;
    std::string game_command_line;
    std::string launcher_version; // "" for a developer's build
};

struct CrashReport {
    std::filesystem::path zip;
    std::string url; // the issue form, filled in
};

// The zip written into the data folder `data`, and the form's link; nullopt when the zip could not be written
[[nodiscard]] std::optional<CrashReport> make_crash_report(const std::filesystem::path &data, const CrashFacts &facts);

} // namespace launcher
