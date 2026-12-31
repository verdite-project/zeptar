// The game, run by the launcher (game_process.h)
#include "game_process.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <thread>

namespace launcher {
namespace {

namespace fs = std::filesystem;

constexpr std::chrono::milliseconds command_poll{5};

// A line a command printed: a report line kept, any other passed on to the launcher's own output
void take_line(CommandReport &report, const std::string &line) {
    if (std::optional<ReportLine> fact = parse_report_line(line)) {
        report.take(std::move(*fact));
        return;
    }
    std::printf("[game] %s\n", line.c_str());
}

std::vector<std::string> command_line(std::span<const std::string> args) {
    std::vector<std::string> line = {utf8(game_program())};
    line.insert(line.end(), args.begin(), args.end());
    return line;
}

} // namespace

void CommandReport::take(ReportLine line) {
    if (line.key == "progress") {
        if (std::optional<Progress> progress = parse_progress(line.value))
            progress_ = std::move(progress);
        return;
    }
    lines_.push_back(std::move(line));
}

std::optional<std::string> CommandReport::first(std::string_view key) const {
    for (const ReportLine &line : lines_) {
        if (line.key == key)
            return line.value;
    }
    return std::nullopt;
}

std::vector<std::string> CommandReport::all(std::string_view key) const {
    std::vector<std::string> values;
    for (const ReportLine &line : lines_) {
        if (line.key == key)
            values.push_back(line.value);
    }
    return values;
}

fs::path game_program() {
    if (const char *test = std::getenv("ZEPTAR_LAUNCHER_GAME"); test != nullptr && *test != 0)
        return path_of(test);
#ifdef _WIN32
    return program_folder() / "zeptar.exe";
#else
    return program_folder() / "zeptar";
#endif
}

std::unique_ptr<GameCommand> GameCommand::start(std::span<const std::string> args) {
    ProcessSpec spec;
    spec.argv = command_line(args);
    std::string why;
    std::unique_ptr<Process> process = Process::start(spec, why);
    if (!process) {
        std::fprintf(stderr, "[launcher] cannot start %s: %s\n", spec.argv[0].c_str(), why.c_str());
        return nullptr;
    }
    return std::unique_ptr<GameCommand>(new GameCommand(std::move(process)));
}

GameCommand::~GameCommand() {
    if (!exit_code_)
        process_->kill();
}

void GameCommand::take_bytes(const std::string &bytes) {
    for (const std::string &line : lines_.feed(bytes))
        take_line(report_, line);
}

bool GameCommand::poll() {
    if (exit_code_)
        return false;
    for (std::string bytes; !(bytes = process_->read(false)).empty();)
        take_bytes(bytes);
    const std::optional<int> code = process_->exit_code();
    if (!code)
        return true;
    // (ended: what it printed last is still in the pipe)
    for (std::string bytes; !(bytes = process_->read(true)).empty();)
        take_bytes(bytes);
    if (std::optional<std::string> rest = lines_.finish())
        take_line(report_, *rest);
    exit_code_ = code;
    return false;
}

FinishedCommand run_game_command(std::span<const std::string> args) {
    std::unique_ptr<GameCommand> command = GameCommand::start(args);
    if (!command)
        return {};
    while (command->poll())
        std::this_thread::sleep_for(command_poll);
    return {command->report(), command->exit_code()};
}

int play_game(std::span<const std::string> args, const fs::path &log, const std::string &offered_tag) {
    ProcessSpec spec;
    spec.argv = command_line(args);
    spec.env.emplace_back("ZEPTAR_LAUNCHER", "1");
    spec.env.emplace_back("ZEPTAR_UPDATE_OFFERED", offered_tag);
    std::error_code error;
    if (!log.empty()) {
        fs::path previous = log;
        previous.replace_filename("zeptar.prev.log");
        fs::rename(log, previous, error);
    }
    std::string why;
    std::unique_ptr<Process> game = Process::start(spec, why);
    if (!game) {
        std::fprintf(stderr, "[launcher] cannot start %s: %s\n", spec.argv[0].c_str(), why.c_str());
        return 1;
    }
    // the game's messages: on the launcher's output, and in zeptar.log for the stopped page and a bug report
    std::ofstream file;
    if (!log.empty())
        file.open(log, std::ios::binary | std::ios::trunc);
    for (std::string bytes; !(bytes = game->read(true)).empty();) {
        std::fwrite(bytes.data(), 1, bytes.size(), stdout);
        std::fflush(stdout);
        if (file)
            file << bytes << std::flush;
    }
    const int code = game->wait();
    if (file && code != 0)
        file << "[launcher] the game ended with exit code " << code << '\n';
    return code;
}

fs::path DataStatus::log() const {
    return user_folder.empty() ? fs::path() : path_of(user_folder) / "zeptar.log";
}

fs::path DataStatus::update_request() const {
    return user_folder.empty() ? fs::path() : path_of(user_folder) / "update-request.json";
}

fs::path DataStatus::update_state() const {
    return user_folder.empty() ? fs::path() : path_of(user_folder) / "update.json";
}

std::optional<DataStatus> data_status_from(const FinishedCommand &finished) {
    if (finished.exit_code != 0 || !finished.report.first("done"))
        return std::nullopt;
    DataStatus status;
    status.user_folder = finished.report.first("user-folder").value_or("");
    status.disc = finished.report.first("disc").value_or("");
    status.disc_ok = finished.report.first("disc-ok").has_value();
    status.disc_error = finished.report.first("disc-error").value_or("");
    status.disc_language = finished.report.first("disc-language").value_or("");
    status.voice_disc = finished.report.first("voice-disc").value_or("");
    status.voice_disc_error = finished.report.first("voice-disc-error").value_or("");
    status.menu_language = finished.report.first("menu-language").value_or("");
    return status;
}

std::optional<DataStatus> read_data_status() {
    const std::string args[] = {"--data-status"};
    std::optional<DataStatus> status = data_status_from(run_game_command(args));
    if (!status)
        std::fprintf(stderr, "[launcher] the game did not say what it has (zeptar --data-status)\n");
    return status;
}

} // namespace launcher
