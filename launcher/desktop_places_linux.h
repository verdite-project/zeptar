// Where a Linux desktop looks for this user's entries and icons, and how an entry names a program
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

// $XDG_DATA_HOME, or ~/.local/share; empty without a home
std::filesystem::path user_data_folder();
// $XDG_DATA_DIRS, or the usual two
std::vector<std::filesystem::path> system_data_folders();

// The AppImage this launcher runs from, the program an entry starts ("": none, or a path an entry would need to quote)
std::string appimage_for_entry();
// `path` as an entry's Exec has it
std::string exec_word(const std::string &path);

} // namespace launcher
