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
#include "ui_text.h"
#include "undub.h"
#include "update_page.h"
#include "window.h"

#include <port/card_icon.h>
#include <port/disc.h>
#include <port/disc_release.h>
#include <port/ui_text.h>

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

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

std::vector<std::unique_ptr<SetupPage>> one_page(std::unique_ptr<SetupPage> page) {
    std::vector<std::unique_ptr<SetupPage>> pages;
    pages.push_back(std::move(page));
    return pages;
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
        if (!flow.finished()) {
            window.set_text("step", flow.page().name());
            window.set_text("step-heading", flow.page().name());
            window.set_classes("later-steps", flow.page().before_game_setup() ? "" : "hidden");
        }
        window.set_rml("dots", flow.page_count() > 1 ? dots_rml(flow) : "");
        window.end_frame();
    }
    return Closing::play;
}

// home.rml (--launcher): Play, the discs, the data folder, and Update when a newer release is known
struct HomeEnd {
    Closing closing = Closing::closed;
    std::optional<std::string> update; // the release the player chose to update to
};

void show_home(Window &window, const DataStatus &status, const std::optional<UpdateRelease> &newer) {
    window.show_page("home.rml");
    window.set_text("disc", status.disc);
    const UndubWords &undub = undub_words(status.disc_language);
    window.set_text("undub-title", undub.title);
    window.set_text("choose-voice-disc", undub.choose);
    window.set_text("undub-hint", undub.hint);
    window.set_text("voice-disc", status.voice_disc.empty() ? "Off" : status.voice_disc);
    window.set_text("voice-disc-error", status.voice_disc_error);
    window.set_classes("remove-voice-disc", status.voice_disc.empty() ? "button hidden" : "button");
    window.set_classes("undub-hint", status.voice_disc.empty() ? "dim" : "hidden");
    window.set_text("update", newer ? "Update to " + newer->tag : "");
    window.set_classes("update", newer ? "button main" : "button hidden");
    window.set_text("version", version_text());
}

// What the player pressed about the discs, done. False once the player closed the window on a disc's page
bool change_discs(Window &window, DataStatus &status) {
    if (window.take_action("change-disc"))
        return run_setup(window, one_page(make_change_disc_page(status))) != Closing::closed;
    if (window.take_action("choose-voice-disc"))
        return run_setup(window, one_page(make_voice_disc_page(status))) != Closing::closed;
    if (window.take_action("remove-voice-disc")) {
        const std::string args[] = {"--forget-voice-disc"};
        if (run_game_command(args).exit_code != 0)
            std::fprintf(stderr, "[launcher] the voice disc could not be forgotten\n");
        if (std::optional<DataStatus> now = read_data_status())
            status = std::move(*now);
    }
    return true;
}

HomeEnd run_home(Window &window, DataStatus &status) {
    const std::optional<UpdateRelease> newer = known_newer_release(status.update_state(), ZEPTAR_VERSION);
    for (;;) {
        if (!window.begin_frame())
            return {};
        show_home(window, status, newer);
        if (window.take_action("play"))
            return {Closing::play, std::nullopt};
        if (newer && window.take_action("update"))
            return {Closing::closed, newer->tag};
        if (window.take_action("open-folder"))
            open_folder(status.user_folder);
        if (!change_discs(window, status))
            return {};
        show_home(window, status, newer);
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

// The system's first language is Japanese
bool is_system_japanese() {
    int count = 0;
    SDL_Locale **locales = SDL_GetPreferredLocales(&count);
    const bool japanese = locales != nullptr && count > 0 && std::string_view(locales[0]->language) == "ja";
    SDL_free(static_cast<void *>(locales));
    return japanese;
}

// The launcher's pages are in the language of the game's menus, or the system's while nothing says which that is
void set_menu_language(const std::string &of_game) {
    const std::string language = !of_game.empty() ? of_game : is_system_japanese() ? "ja" : "en";
    if (port_menu_language_set(language.c_str()) != 0)
        std::fprintf(stderr, "[launcher] no menus in %s\n", language.c_str());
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
    set_menu_language(status ? status->menu_language : "");
    if (!status) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Zeptar",
                                 ui_text::shown("The game could not be started. Reinstall Zeptar.").c_str(), nullptr);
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
