// The icon on Linux (desktop_icon.h). A desktop finds a window's icon by its app id, "zeptar" (window.cpp): the entry of
// that name, then its Icon in the icon theme. The user's theme comes before the system's and the AppImage's own.
#include "desktop_icon.h"

#include "desktop_places_linux.h"
#include "file_text.h"
#include "icon_files.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace launcher {
namespace {

namespace fs = std::filesystem;

constexpr const char *entry_name = "zeptar.desktop";
constexpr std::string_view our_mark = "X-Zeptar-Written=true\n"; // in the entry written here, and in no other

// True when a file was written
bool write_when_new(const fs::path &file, const std::string &bytes) {
    if (read_whole(file) == bytes)
        return false;
    if (write_whole(file, bytes))
        return true;
    std::fprintf(stderr, "[icon] cannot write %s\n", file.c_str());
    return false;
}

std::string entry_for(const std::string &program) {
    return "[Desktop Entry]\n"
           "Type=Application\n"
           "Name=Zeptar\n"
           "Comment=Shadow Tower (PS1) as a native PC game\n"
           "Icon=zeptar\n"
           "Terminal=false\n"
           "Categories=Game;RolePlaying;\n"
           "StartupWMClass=zeptar\n" +
           std::string(our_mark) + "Exec=" + exec_word(program) + "\n";
}

// The entry is a packager's or the player's when there is one that is not ours
bool another_has_the_entry(const fs::path &ours) {
    const std::string there = read_whole(ours);
    if (!there.empty())
        return there.find(our_mark) == std::string::npos;
    return std::ranges::any_of(system_data_folders(), [](const fs::path &folder) {
        std::error_code error;
        return fs::exists(folder / "applications" / entry_name, error);
    });
}

} // namespace

void put_icon_on_desktop(const PortCardIcon &icon, const fs::path & /*data_folder*/) {
    const char *asked = std::getenv("ZEPTAR_ICON_INSTALL");
    const std::string program = appimage_for_entry();
    const fs::path data = user_data_folder();
    if ((asked != nullptr && std::string_view(asked) == "0") || program.empty() || data.empty())
        return;
    int written = 0;
    for (const int times : {1, 2, 3, 4, 8, 16}) {
        const std::string side = std::to_string(PORT_CARD_ICON_SIDE * times);
        const fs::path file = data / "icons/hicolor" / (side + "x" + side) / "apps/zeptar.png";
        written += write_when_new(file, icon_png(icon, times)) ? 1 : 0;
    }
    const fs::path entry = data / "applications" / entry_name;
    if (!another_has_the_entry(entry))
        written += write_when_new(entry, entry_for(program)) ? 1 : 0;
    if (written > 0)
        std::fprintf(stderr, "[icon] the game's save icon is Zeptar's now (%d files; a desktop may show it after a new login)\n", written);
}

} // namespace launcher
