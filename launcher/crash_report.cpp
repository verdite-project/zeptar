// The crash report (crash_report.h)
#include "crash_report.h"

#include "process.h"

#include "pc_facts.hpp"
#include "report_bundle.hpp"
#include "report_text.hpp"

#include <charconv>
#include <cstdio>
#include <string_view>

namespace launcher {
namespace {

constexpr std::string_view repository = "verdite-project/zeptar";
constexpr std::size_t link_bytes = 8000; // GitHub refuses a much longer link
constexpr std::size_t log_head_lines = 300;
constexpr std::size_t log_tail_bytes = 3u << 20;
constexpr std::size_t previous_tail_bytes = 512u << 10;
constexpr std::size_t log_lines_in_link = 25; // the log's end in the form: the crash's own lines
constexpr int last_slot = 9999;               // PORT_SAVE_SLOT_MAX (port/platform/save_slots.h)

constexpr const char *readme =
    "A Zeptar crash report (made by the launcher's Report problem, when the game stopped).\n\n"
    "crash.txt          how the game ended, the launcher's version, the game's command line\n"
    "system.txt         the system, the CPU, memory, free disk; the GPU is in the log's first lines\n"
    "environment.txt    the game's command line and the variables that change the game, SDL or the GPU's driver\n"
    "settings.ini       the settings file (keys, mouse, graphics, audio)\n"
    "logs/game.log      the log of the run that stopped\n"
    "logs/previous.log  the previous run's log\n"
    "saves/             the save slot's quick saves and manual saves\n\n"
    "Load a quick save with zeptar --quick-load FILE.\n"
    "The home folder, user and computer names and e-mail addresses are removed from these files.\n";

// The settings file's current_slot, 1 without one (as port/platform/save_slots.c)
int current_slot(std::string_view settings) {
    constexpr std::string_view key = "current_slot";
    while (!settings.empty()) {
        const std::size_t end = settings.find('\n');
        std::string_view line = settings.substr(0, end);
        settings.remove_prefix(end == std::string_view::npos ? settings.size() : end + 1);
        if (!line.starts_with(key))
            continue;
        line.remove_prefix(key.size());
        const std::size_t digit = line.find_first_not_of(" \t=");
        if (digit == 0 || digit == std::string_view::npos)
            continue;
        int slot = 0;
        const auto read = std::from_chars(line.data() + digit, line.data() + line.size(), slot);
        if (read.ec == std::errc() && slot >= 1 && slot <= last_slot)
            return slot;
    }
    return 1;
}

std::filesystem::path slot_folder(const std::filesystem::path &data, int slot) {
    char name[16];
    std::snprintf(name, sizeof name, "slot%02d", slot);
    return data / "saves" / name;
}

} // namespace

std::optional<CrashReport> make_crash_report(const std::filesystem::path &data, const CrashFacts &facts) {
    report::ReportBundle bundle(report::private_words());
    bundle.add_text("README.txt", readme);
    const std::string version = facts.launcher_version.empty() ? "a developer's build" : facts.launcher_version;
    const std::string ended = "The game stopped: " + facts.stopped.how + "\nLauncher: " + version + "\n";
    bundle.add_text("crash.txt", ended + "Game's command line: " + facts.game_command_line + "\n");
    const std::string system =
        report::os_facts() + report::cpu_facts() + report::memory_facts() + report::disk_facts(data);
    bundle.add_text("system.txt", system);
    bundle.add_text("environment.txt", report::environment_facts(facts.game_command_line));
    const std::string settings = report::read_text(data / "settings.ini").value_or("");
    bundle.add_text("settings.ini", settings);
    const std::filesystem::path log = path_of(facts.stopped.log);
    (void)bundle.add_log("logs/game.log", log, log_head_lines, log_tail_bytes); // (none: the zip has none)
    (void)bundle.add_log("logs/previous.log", data / "zeptar.prev.log", 100, previous_tail_bytes);
    bundle.add_save_slot(slot_folder(data, current_slot(settings)));

    const std::optional<std::filesystem::path> zip =
        bundle.write(data / "reports", "zeptar-crash-" + report::report_timestamp());
    if (!zip)
        return std::nullopt;
    std::string details = "Report file: " + utf8(zip->filename()) + "\n\n" + ended + system;
    if (const std::optional<std::string> text = report::read_text(log))
        details += "\nThe log's end:\n" + last_lines(*text, log_lines_in_link) + "\n";
    const std::string title = bundle.redacted("The game stopped: " + facts.stopped.how);
    const std::string shown = bundle.redacted(details);
    return CrashReport{*zip, report::issue_url({repository, title, "", "", shown}, link_bytes)};
}

} // namespace launcher
