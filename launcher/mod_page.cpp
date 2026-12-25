// The pages for a link from verdite.org (mod_page.h)
#include "mod_page.h"

#include "mod_fetch.h"
#include "window.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <optional>
#include <system_error>

namespace launcher {
namespace {

namespace fs = std::filesystem;

std::string megabytes(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return text;
}

// "Version 1.1 by Someone, 0.4 MB"
std::string about(const ListedMod &mod) {
    return (mod.version.empty() ? "By " : "Version " + mod.version + " by ") + mod.author + ", " +
           megabytes(mod.size_bytes);
}

std::string needs(const ListedMod &mod) {
    std::string names;
    for (const std::string &name : mod.needs)
        names += (names.empty() ? "" : ", ") + name;
    return names.empty() ? "" : "It also needs: " + names + ".";
}

std::string bar_rml(const ModFetch::View &view) {
    const std::uint64_t whole = std::max<std::uint64_t>(1, view.mod.size_bytes);
    return "<div style=\"width: " + std::to_string(std::min<std::uint64_t>(100, view.done_bytes * 100 / whole)) +
           "%\"></div>";
}

// What res/mod.rml shows: a line left "" is empty, a button not named is hidden
struct Shown {
    std::string title;
    std::string line;
    std::string more;
    std::string note;
    std::string bar; // RML
    std::string main_action;
    std::string main_label;
    bool site_page = false;
    std::string close_label = "Cancel";
};

Shown shown_for(const ModFetch::View &view) {
    Shown page;
    switch (view.state) {
    case ModFetch::State::looking:
        page.title = "Looking up the mod";
        page.line = "Asking verdite.org...";
        break;
    case ModFetch::State::asking:
        page.title = view.mod.name;
        page.line = about(view.mod);
        page.more = view.mod.summary;
        page.note = view.mod.has_code ? "This mod has scripts, so it stays off until you turn it on: F1 > Mods." : "";
        page.note += (page.note.empty() ? "" : " ") + needs(view.mod);
        page.main_action = "install";
        page.main_label = "Install";
        break;
    case ModFetch::State::downloading:
        page.title = view.mod.name;
        page.line = "Downloading: " + megabytes(view.done_bytes) + " of " + megabytes(view.mod.size_bytes);
        page.bar = bar_rml(view);
        break;
    case ModFetch::State::waiting:
        page.title = view.mod.name + " is ready";
        page.line = "Zeptar installs it the next time it starts. If the game is open, close it first.";
        page.note = view.mod.has_code ? "Then turn it on in F1 > Mods and restart Zeptar." : "";
        page.main_action = "play";
        page.main_label = "Play";
        page.close_label = "Close";
        break;
    case ModFetch::State::failed:
        page.title = "The mod was not installed";
        page.line = view.why;
        page.main_action = "try-again";
        page.main_label = "Try again";
        page.site_page = true;
        page.close_label = "Close";
        break;
    }
    return page;
}

void draw(Window &window, const Shown &page) {
    window.show_page("mod.rml");
    window.set_text("title", page.title);
    window.set_text("line", page.line);
    window.set_text("more", page.more);
    window.set_text("note", page.note);
    window.set_rml("bar", page.bar);
    window.set_classes("bar", page.bar.empty() ? "bar hidden" : "bar");
    for (const char *action : {"install", "play", "try-again"}) {
        const bool here = page.main_action == action;
        window.set_text(action, here ? page.main_label : "");
        window.set_classes(action, here ? "button main" : "button hidden");
    }
    window.set_classes("site-page", page.site_page ? "button" : "button hidden");
    window.set_text("close", page.close_label);
}

ModFetch::View not_a_mod() {
    ModFetch::View view;
    view.state = ModFetch::State::failed;
    view.why = "The link does not name a mod.";
    return view;
}

} // namespace

ModPageEnd run_mod_page(const std::string &link, const fs::path &mods_folder, const std::string &version_text) {
    std::error_code error; // (one that cannot be made: the download says so)
    fs::create_directories(mods_folder, error);
    std::unique_ptr<Window> window = Window::open("Zeptar");
    if (!window) {
        std::fprintf(stderr, "[mods] no window to ask in: %s is not installed\n", link.c_str());
        return ModPageEnd::closed;
    }
    const ModListSource source = mod_list_source();
    const std::optional<std::string> id = mod_link_id(link);
    std::unique_ptr<ModFetch> fetch = id ? std::make_unique<ModFetch>(source, *id, mods_folder) : nullptr;
    while (window->begin_frame()) {
        draw(*window, shown_for(fetch ? fetch->view() : not_a_mod()));
        window->set_text("version", version_text);
        if (fetch && window->take_action("install"))
            fetch->accept();
        if (id && window->take_action("try-again"))
            fetch = std::make_unique<ModFetch>(source, *id, mods_folder);
        if (window->take_action("site-page") && !SDL_OpenURL((source.site + (id ? *id + "/" : "")).c_str()))
            std::fprintf(stderr, "[mods] cannot open the mod's page: %s\n", SDL_GetError());
        if (window->take_action("play"))
            return ModPageEnd::play;
        if (window->take_action("close"))
            return ModPageEnd::closed;
        window->end_frame();
    }
    return ModPageEnd::closed;
}

} // namespace launcher
