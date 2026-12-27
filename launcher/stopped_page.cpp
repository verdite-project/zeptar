// "The game stopped" (stopped_page.h)
#include "stopped_page.h"

#include "process.h"
#include "report_bundle.hpp"
#include "report_text.hpp"
#include "window.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <ios>
#include <memory>

namespace launcher {
namespace {

constexpr std::size_t log_lines_shown = 12;
constexpr std::streamoff log_tail_bytes = 64 * 1024;

std::string log_folder(const GameStopped &stopped) {
    return stopped.log.empty() ? std::string() : utf8(path_of(stopped.log).parent_path());
}

std::string read_whole(const std::string &log) {
    std::ifstream file(path_of(log), std::ios::binary);
    return file ? std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()) : std::string();
}

// The log's last lines; "" when there is none
std::string log_end(const std::string &log) {
    if (log.empty())
        return {};
    std::ifstream file(path_of(log), std::ios::binary | std::ios::ate);
    if (!file)
        return {};
    const std::streamoff size = file.tellg();
    const std::streamoff start = std::max<std::streamoff>(0, size - log_tail_bytes);
    file.seekg(start);
    std::string tail(static_cast<std::size_t>(std::max<std::streamoff>(0, size - start)), '\0');
    if (!file.read(tail.data(), static_cast<std::streamsize>(tail.size())))
        return {};
    std::erase(tail, '\r');
    return last_lines(tail, log_lines_shown);
}

void show_pop_up(const GameStopped &stopped) {
    const std::string text = stopped_body(stopped) + "\n\n" + stopped.log;
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, stopped_title(stopped).c_str(), text.c_str(), nullptr))
        std::fprintf(stderr, "[launcher] cannot tell the player the game stopped: %s\n", SDL_GetError());
}

// The report made and the issue form opened, with the folder that holds the zip; what the page says of it
std::string report_problem(const std::filesystem::path &data, const CrashFacts &facts) {
    const std::optional<CrashReport> made = make_crash_report(data, facts);
    if (!made)
        return "The report could not be saved in " + utf8(data / "reports") + ".";
    const std::string name = utf8(made->zip.filename());
    std::fprintf(stderr, "[launcher] report saved: %s\n", name.c_str());
    if (report::keep_link_instead(made->zip, made->url))
        return "Report saved: " + name + ".";
    open_folder(utf8(made->zip.parent_path()));
    if (!SDL_OpenURL(made->url.c_str())) {
        std::fprintf(stderr, "[launcher] cannot open the issue form: %s\n", SDL_GetError());
        return "Report saved: " + name + ". Attach it to a new issue at github.com/verdite-project/zeptar/issues.";
    }
    return "Report saved: " + name + ". Drag it from the open folder into the GitHub form in your browser.";
}

} // namespace

std::string stopped_title(const GameStopped &stopped) {
    return stopped.kind == StopKind::crash ? "The game crashed" : "The game quit with an error";
}

std::string stopped_body(const GameStopped &stopped) {
    const std::string where = stopped.log.empty() ? "" : " The log is in:";
    if (stopped.kind == StopKind::crash)
        return "Zeptar crashed (" + stopped.how +
               "). Choose Report problem to save a report and open a form for it." + where;
    return "Zeptar stopped with an error (" + stopped.how + "). The end of the log shows why." + where;
}

void show_game_stopped(const std::filesystem::path &data, const CrashFacts &facts, const std::string &version_text) {
    const GameStopped &stopped = facts.stopped;
    std::fprintf(stderr, "[launcher] the game stopped: %s\n", stopped.how.c_str());
    std::unique_ptr<Window> window = Window::open("Zeptar");
    if (!window) {
        show_pop_up(stopped);
        return;
    }
    const std::string folder = log_folder(stopped);
    const std::string log = log_end(stopped.log);
    std::string report_note;
    while (window->begin_frame()) {
        window->show_page("stopped.rml");
        window->set_text("title", stopped_title(stopped));
        window->set_text("body", stopped_body(stopped));
        window->set_text("folder", stopped.log);
        window->set_text("log", log);
        window->set_classes("log", log.empty() ? "log hidden" : "log");
        window->set_classes("open-folder", folder.empty() ? "button hidden" : "button");
        window->set_classes("copy-log", log.empty() ? "button hidden" : "button");
        window->set_text("version", version_text);
        if (window->take_action("open-folder"))
            open_folder(folder);
        if (window->take_action("copy-log")) {
            const std::string whole = read_whole(stopped.log);
            if (!SDL_SetClipboardText(whole.c_str()))
                std::fprintf(stderr, "[launcher] cannot copy the log: %s\n", SDL_GetError());
        }
        window->set_text("report-note", report_note);
        window->set_classes("report-note", report_note.empty() ? "hidden" : "");
        if (window->take_action("report"))
            report_note = report_problem(data, facts);
        if (window->take_action("close"))
            return;
        window->end_frame();
    }
}

} // namespace launcher
