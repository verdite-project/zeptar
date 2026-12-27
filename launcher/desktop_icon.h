// The game's save picture as Zeptar's icon on the player's desktop (docs/LAUNCHER.md, "The icon"), for this user alone.
// desktop_icon_linux.cpp: the icon theme, and a menu entry when there is none. desktop_icon_windows.cpp: an icon.ico in the
// data folder, which the shortcuts to this launcher are pointed at. CMake compiles the one for the system.
#pragma once

#include <port/card_icon.h>

#include <filesystem>

namespace launcher {

// At each start of a release, main thread; writes only what is not so already. ZEPTAR_ICON_INSTALL=0: nothing. A failure
// is logged.
void put_icon_on_desktop(const PortCardIcon &icon, const std::filesystem::path &data_folder);

} // namespace launcher
