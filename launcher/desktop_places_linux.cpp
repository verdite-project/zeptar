// The desktop's folders and entries' programs (desktop_places_linux.h)
#include "desktop_places_linux.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string_view>

namespace launcher {
namespace {

namespace fs = std::filesystem;

std::string env_or_empty(const char *name) {
    const char *value = std::getenv(name);
    return value ? value : "";
}

} // namespace

fs::path user_data_folder() {
    const std::string data = env_or_empty("XDG_DATA_HOME");
    if (data.starts_with('/'))
        return data;
    const std::string home = env_or_empty("HOME");
    return home.empty() ? fs::path() : fs::path(home) / ".local/share";
}

std::vector<fs::path> system_data_folders() {
    std::string folders = env_or_empty("XDG_DATA_DIRS");
    if (folders.empty())
        folders = "/usr/local/share:/usr/share";
    std::vector<fs::path> out;
    std::istringstream in(folders);
    for (std::string folder; std::getline(in, folder, ':');)
        if (folder.starts_with('/'))
            out.emplace_back(folder);
    return out;
}

std::string appimage_for_entry() {
    std::string program = env_or_empty("APPIMAGE");
    if (program.find_first_of("\"`$%\\\n\r") == std::string::npos)
        return program;
    std::fprintf(stderr, "[launcher] no desktop entry: %s would need quoting\n", program.c_str());
    return "";
}

// (quoted only when it must be, as xdg-open without a desktop, a window manager alone, takes the quotes for part of the
// name)
std::string exec_word(const std::string &path) {
    const bool plain = std::ranges::all_of(path, [](unsigned char c) {
        return std::isalnum(c) != 0 || c >= 0x80 || std::string_view("/._-+,:@").find(static_cast<char>(c)) != std::string_view::npos;
    });
    return plain ? path : "\"" + path + "\"";
}

} // namespace launcher
