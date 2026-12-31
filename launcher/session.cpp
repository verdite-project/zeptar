// One run of the launcher (session.h). Verdite1's launcher/session.cpp in shape: the game's data asked for, the first
// start's pages when it has none, else straight into the game; the stopped page and the update after it.
#include "session.h"

#include "desktop_icon.h"
#include "game_process.h"
#include "game_stopped.h"
#include "installation.h"
#include "mod_links.h"
#include "mod_page.h"
#include "release_update.h"
#include "self_update.h"
#include "setup_flow.h"
#include "setup_pages.h"
#include "stopped_page.h"
#include "update_check_thread.h"
#include "update_offer.h"
#include "update_page.h"
#include "window.h"

#include <port/card_icon.h>
#include <port/disc.h>
#include <port/disc_release.h>

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>

#ifndef ZEPTAR_VERSION
#define ZEPTAR_VERSION ""
#endif

namespace launcher {
namespace {

enum class Closing { play, closed };

std::string version_text() {
    const std::string version = ZEPTAR_VERSION;
    return version.empty() ? "Zeptar (developer build)" : "Zeptar " + version;
}

// The setup's pages, in order: a new page is a line here (setup_pages.h). The game's own SETUP (presets, controls,
// display) comes after them, in the game.
std::vector<std::unique_ptr<SetupPage>> first_start_pages(DataStatus &status, const std::string &disc) {
    std::vector<std::unique_ptr<SetupPage>> pages;
    pages.push_back(make_disc_page(status, disc));
    return pages;
}

std::string dots_rml(const SetupFlow &flow) {
    std::string rml;
    for (std::size_t i = 0; i < flow.page_count(); ++i)
        rml += i == flow.page_number() ? R"(<span class="dot here"></span>)" : R"(<span class="dot"></span>)";
    return rml;
}

// The pages in setup.rml until each has answered: play, or closed when the player closed the window
Closing run_setup(Window &window, std::vector<std::unique_ptr<SetupPage>> pages) {
    SetupFlow flow(std::move(pages));
    while (!flow.finished()) {
        if (!window.begin_frame())
            return Closing::closed;
        window.show_page("setup.rml");
        window.set_text("version", version_text());
        // (a page with nothing to ask answers at once: the next one is drawn in the same frame)
        PageAnswer answer = PageAnswer::next;
        while (!flow.finished() && (answer = flow.page().draw(window)) == PageAnswer::next)
            flow.answer(answer);
        window.set_rml("dots", flow.page_count() > 1 ? dots_rml(flow) : "");
        window.end_frame();
    }
    return Closing::play;
}

// home.rml (--launcher): Play, Change disc, the data folder, and Update when a newer release is known
struct HomeEnd {
    Closing closing = Closing::closed;
    std::optional<std::string> update; // the release the player chose to update to
};

HomeEnd run_home(Window &window, DataStatus &status) {
    const std::optional<UpdateRelease> newer = known_newer_release(status.update_state(), ZEPTAR_VERSION);
    for (;;) {
        if (!window.begin_frame())
            return {};
        window.show_page("home.rml");
        window.set_text("disc", status.disc);
        window.set_text("update", newer ? "Update to " + newer->tag : "");
        window.set_classes("update", newer ? "button main" : "button hidden");
        window.set_text("version", version_text());
        if (window.take_action("play"))
            return {Closing::play, std::nullopt};
        if (newer && window.take_action("update"))
            return {Closing::closed, newer->tag};
        if (window.take_action("open-folder"))
            open_folder(status.user_folder);
        if (window.take_action("change-disc")) {
            DataStatus asking = status;
            asking.disc_ok = false; // (the page asks even though there is one)
            asking.disc_error.clear();
            if (run_setup(window, first_start_pages(asking, "")) == Closing::closed)
                return {};
            status = asking;
            continue;
        }
        window.end_frame();
    }
}

// The game's command line, for a crash report
std::string command_line(std::span<const std::string> args) {
    std::string line = utf8(game_program());
    for (const std::string &arg : args)
        line += " " + arg;
    return line;
}

// The game played once while the update check runs beside it; then, when it stopped by a crash or an error, the
// stopped page
int play_once(const DataStatus &status, std::span<const std::string> args, const std::string &offered_tag) {
    int code;
    {
        const UpdateCheckThread check(status.update_state(), ZEPTAR_VERSION);
        code = play_game(args, status.log(), offered_tag);
    }
    if (std::optional<GameStopped> stopped = game_stopped(code, utf8(status.log())))
        show_game_stopped(path_of(status.user_folder), {*stopped, command_line(args), ZEPTAR_VERSION}, version_text());
    return code;
}

// The update to `tag`: true when the player plays this version after all
bool update_then_play(const LaunchOptions &options, const FoundInstallation &found, const std::string &tag) {
    if (!found.installation) {
        std::fprintf(stderr, "[launcher] cannot update to %s: %s; opening its page\n", tag.c_str(),
                     found.why_not.c_str());
        if (!SDL_OpenURL(release_page_url(tag).c_str()))
            std::fprintf(stderr, "[launcher] cannot open the release's page: %s\n", SDL_GetError());
        return true;
    }
    return run_update(*found.installation, tag, options.launcher_args, version_text()) == UpdateEnd::play;
}

// The game played; when the player chose Update in the game (update-request.json: the title's offer, F1 > General), the
// update, and the game again if the player plays this version after all. `offered_tag`: the release the launcher offered
// already ("" none), which the title does not offer again
int play(const LaunchOptions &options, const FoundInstallation &found, const DataStatus &status,
         std::span<const std::string> args, std::string offered_tag) {
    for (;;) {
        const int code = play_once(status, args, offered_tag);
        const std::optional<std::string> tag =
            status.user_folder.empty() ? std::nullopt : update_request_take(status.update_request());
        if (!tag)
            return code;
        if (!update_then_play(options, found, *tag))
            return 0;
        offered_tag = *tag;
    }
}

struct BeforeGame {
    bool play = false;       // the game is to be played now
    std::string offered_tag; // the release offered, "" none
};

// A newer release known from an earlier start, offered before the game
BeforeGame offer_known_release(const LaunchOptions &options, const FoundInstallation &found, const DataStatus &status) {
    const std::optional<UpdateRelease> newer = known_newer_release(status.update_state(), ZEPTAR_VERSION);
    if (!newer)
        return {true, {}};
    switch (offer_update(*newer, status.update_state(), version_text())) {
    case OfferAnswer::update:
        return {update_then_play(options, found, newer->tag), newer->tag};
    case OfferAnswer::skip:
    case OfferAnswer::later:
        return {true, newer->tag};
    case OfferAnswer::closed:
        return {};
    }
    return {true, newer->tag};
}

// This copy's way of updating itself, its last update's leftovers removed
FoundInstallation prepare_updates() {
    FoundInstallation found = this_installation();
    if (found.installation)
        found.installation->remove_leftovers();
    return found;
}

// The remembered disc opened: the launcher's windows have the game's save icon then (window.cpp), and a release puts it
// on the desktop. Nothing without a disc; asked again once the first one is chosen
void show_game_icon(const DataStatus &status) {
    PortCardIcon icon;
    if (!status.ready() || port_disc_open(status.disc.c_str()) != 0)
        return;
    port_disc_release_read(); // (the pictures are at other places on another release's disc)
    if (port_card_icon_read(&icon) != 0)
        return;
    if (ZEPTAR_VERSION[0] != '\0') // (a developer's build leaves the desktop to the release the player has)
        put_icon_on_desktop(icon, path_of(status.user_folder));
}

} // namespace

int run_session(const LaunchOptions &options) {
    const FoundInstallation updates = prepare_updates();
    if (ZEPTAR_VERSION[0] != '\0') // (a developer's build leaves the links to the release the player has)
        register_mod_links();
    std::optional<DataStatus> status = read_data_status();
    if (!status) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Zeptar",
                                 "The game could not be started. Reinstall Zeptar.", nullptr);
        return 1;
    }
    show_game_icon(*status);
    if (!options.mod_link.empty() &&
        run_mod_page(options.mod_link, path_of(status->user_folder) / "mods", version_text()) == ModPageEnd::closed)
        return 0;
    std::vector<std::string> game_args = options.game_args;
    // (a disc given to the launcher once the game has one: played this once, the remembered one kept)
    if (status->ready() && !options.disc.empty())
        game_args.insert(game_args.begin(), {"--disc", options.disc});
    if (status->ready() && !options.show_launcher) {
        const BeforeGame before = offer_known_release(options, updates, *status);
        return before.play ? play(options, updates, *status, game_args, before.offered_tag) : 0;
    }
    Closing closing = Closing::play;
    std::optional<std::string> update;
    {
        std::unique_ptr<Window> window = Window::open("Zeptar");
        if (!window) {
            // (no window: the game starts as it is, and says itself what it lacks)
            std::fprintf(stderr, "[launcher] no window of its own: the game starts as it is\n");
            if (!status->ready() && !options.disc.empty())
                game_args.insert(game_args.begin(), {"--disc", options.disc});
            return play(options, updates, *status, game_args, {});
        }
        if (status->ready()) {
            HomeEnd end = run_home(*window, *status);
            closing = end.closing;
            update = std::move(end.update);
        } else {
            closing = run_setup(*window, first_start_pages(*status, options.disc));
            show_game_icon(*status);
        }
    }
    if (update) {
        if (!update_then_play(options, updates, *update))
            return 0;
        closing = Closing::play;
    }
    if (closing == Closing::closed)
        return 0;
    return play(options, updates, *status, game_args, update.value_or(""));
}

} // namespace launcher
