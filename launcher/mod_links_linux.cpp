// zeptar:// links on Linux (mod_links.h): zeptar-link.desktop in the user's applications folder, apart from the
// AppImage's own entry, and made their handler with xdg-mime
#include "mod_links.h"

#include "desktop_places_linux.h"
#include "file_text.h"
#include "process.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace launcher {
namespace {

namespace fs = std::filesystem;

constexpr const char *entry_name = "zeptar-link.desktop";
constexpr const char *link_type = "x-scheme-handler/zeptar";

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
    const std::string program = appimage_for_entry();
    const fs::path data = user_data_folder();
    if (program.empty() || data.empty())
        return;
    const fs::path applications = data / "applications";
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
    if (read_whole(entry) == text)
        return;
    std::error_code error;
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
