// zeptar:// links on Linux (mod_links.h): zeptar-link.desktop in the user's applications folder, apart from the
// AppImage's own entry, and made their handler with xdg-mime
#include "mod_links.h"

#include "process.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace launcher {
namespace {

namespace fs = std::filesystem;

constexpr const char *entry_name = "zeptar-link.desktop";
constexpr const char *link_type = "x-scheme-handler/zeptar";

std::string env_or_empty(const char *name) {
    const char *value = std::getenv(name);
    return value ? value : "";
}

// The user's applications folder; nothing without a home
fs::path applications_folder() {
    const std::string data = env_or_empty("XDG_DATA_HOME");
    if (data.starts_with('/'))
        return fs::path(data) / "applications";
    const std::string home = env_or_empty("HOME");
    return home.empty() ? fs::path() : fs::path(home) / ".local/share/applications";
}

std::string read_text(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool write_whole(const fs::path &file, const std::string &text) {
    fs::path fresh = file;
    fresh += ".new";
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    std::error_code error;
    if (out)
        fs::rename(fresh, file, error);
    if (!out || error) {
        fs::remove(fresh, error);
        return false;
    }
    return true;
}

// `path` as a desktop entry's Exec has it: quoted only when it must be, as xdg-open without a desktop (a window manager
// alone) takes the quotes for part of the name
std::string exec_word(const std::string &path) {
    const bool plain = std::ranges::all_of(path, [](unsigned char c) {
        return std::isalnum(c) != 0 || c >= 0x80 || std::string_view("/._-+,:@").find(static_cast<char>(c)) != std::string_view::npos;
    });
    return plain ? path : "\"" + path + "\"";
}

// A desktop tool run to its end: what it printed; "" when there is no such tool
std::string output_of(std::vector<std::string> argv) {
    std::string why;
    ProcessSpec spec;
    spec.argv = std::move(argv);
    const std::unique_ptr<Process> process = Process::start(spec, why);
    if (!process)
        return {};
    std::string out;
    for (std::string some = process->read(true); !some.empty(); some = process->read(true))
        out += some;
    (void)process->wait(); // (what the handler is afterwards is what counts)
    return out;
}

} // namespace

void register_mod_links() {
    // (the AppImage itself: the launcher inside it is at another path at each start)
    const std::string program = env_or_empty("APPIMAGE");
    const fs::path applications = applications_folder();
    if (program.empty() || applications.empty())
        return;
    if (program.find_first_of("\"`$%\\\n\r") != std::string::npos) {
        std::fprintf(stderr, "[mods] install links not registered: %s would need quoting\n", program.c_str());
        return;
    }
    const fs::path entry = applications / entry_name;
    const std::string text = "[Desktop Entry]\n"
                             "Type=Application\n"
                             "Name=Zeptar (mod install links)\n"
                             "Comment=Installs a mod from its page on verdite.org\n"
                             "Icon=zeptar\n"
                             "NoDisplay=true\n"
                             "Terminal=false\n"
                             "MimeType=" + std::string(link_type) + ";\n"
                             "Exec=" + exec_word(program) + " %u\n";
    if (read_text(entry) == text)
        return;
    std::error_code error;
    fs::create_directories(applications, error);
    if (!write_whole(entry, text)) {
        std::fprintf(stderr, "[mods] install links not registered: cannot write %s\n", entry.c_str());
        return;
    }
    (void)output_of({"xdg-mime", "default", entry_name, link_type});
    (void)output_of({"update-desktop-database", applications.string()});
    // (xdg-mime can fail and still end with 0: without the entry, the next start tries again)
    if (!output_of({"xdg-mime", "query", "default", link_type}).starts_with(entry_name)) {
        fs::remove(entry, error);
        std::fprintf(stderr, "[mods] install links not registered: xdg-mime did not take them\n");
        return;
    }
    std::fprintf(stderr, "[mods] install links registered: %s\n", entry.c_str());
}

} // namespace launcher
