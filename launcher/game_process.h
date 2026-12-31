// The game, run by the launcher: the zeptar beside it (docs/LAUNCHER.md). Either one of the game's commands for the
// launcher (port/platform/main.c: --data-status, --check-disc, --check-voice-disc), whose report lines (report_lines.h) the window shows
// as they come, or the game itself, played to its end with its output kept in the data folder's zeptar.log. The
// commands' other output goes on to the launcher's own. From Verdite1's launcher/game_process.h. Main thread.
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "process.h"
#include "report_lines.h"

namespace launcher {

// What a command has said so far
class CommandReport {
public:
    void take(ReportLine line);
    // The first value given for `key`, and every one
    [[nodiscard]] std::optional<std::string> first(std::string_view key) const;
    [[nodiscard]] std::vector<std::string> all(std::string_view key) const;
    // The last progress line
    [[nodiscard]] const std::optional<Progress> &progress() const { return progress_; }

private:
    std::vector<ReportLine> lines_;
    std::optional<Progress> progress_;
};

// The game's program: zeptar(.exe) beside the launcher, or ZEPTAR_LAUNCHER_GAME (a test's)
[[nodiscard]] std::filesystem::path game_program();

// A game command running beside the launcher's window
class GameCommand {
public:
    // Starts `zeptar <args>`; nothing, with the reason logged, if it cannot start
    [[nodiscard]] static std::unique_ptr<GameCommand> start(std::span<const std::string> args);
    ~GameCommand(); // stops it if it is still running
    GameCommand(const GameCommand &) = delete;
    GameCommand &operator=(const GameCommand &) = delete;

    // Takes what it printed since the last call, without waiting. True while it runs.
    bool poll();
    [[nodiscard]] const CommandReport &report() const { return report_; }
    // Once it has ended
    [[nodiscard]] std::optional<int> exit_code() const { return exit_code_; }

private:
    explicit GameCommand(std::unique_ptr<Process> process) : process_(std::move(process)) {}
    void take_bytes(const std::string &bytes);
    std::unique_ptr<Process> process_;
    LineSplitter lines_;
    CommandReport report_;
    std::optional<int> exit_code_;
};

// A command run to its end, blocking: what it said, and its exit code (nothing when it could not start)
struct FinishedCommand {
    CommandReport report;
    std::optional<int> exit_code;
};
[[nodiscard]] FinishedCommand run_game_command(std::span<const std::string> args);

// The game with `args` played to its end; its output on the launcher's and in `log` (the run before kept beside it
// as zeptar.prev.log). `offered_tag`: the release the launcher has just offered the player, which the game's title does
// not offer again ("" none; port/include/port/update_offer.h). Its exit code (process.h), or 1 when it could not start.
[[nodiscard]] int play_game(std::span<const std::string> args, const std::filesystem::path &log,
                            const std::string &offered_tag = {});

// What the game says of its data (--data-status)
struct DataStatus {
    std::string user_folder; // settings, saves, the logs
    std::string disc;        // the remembered disc, "" when none was chosen yet
    bool disc_ok = false;    // it is still the game's disc
    std::string disc_error;  // why not, when it is not
    std::string disc_language;    // of its text: "en" or "ja", "" while it is not ok
    std::string voice_disc;       // the remembered voice disc, "" none (docs/DISCS.md)
    std::string voice_disc_error; // why its voices cannot be heard, "" when they can
    std::string menu_language;    // "en" or "ja"; "" when neither a setting nor a disc says it
    [[nodiscard]] bool ready() const { return !disc.empty() && disc_ok; }
    [[nodiscard]] std::filesystem::path log() const;           // zeptar.log in the user folder
    [[nodiscard]] std::filesystem::path update_request() const; // update-request.json in it
    [[nodiscard]] std::filesystem::path update_state() const;   // update.json in it
};
[[nodiscard]] std::optional<DataStatus> read_data_status();
// The status in a finished --data-status's report; nothing when it did not end with @done
[[nodiscard]] std::optional<DataStatus> data_status_from(const FinishedCommand &finished);

} // namespace launcher
