// Small files read and replaced whole
#pragma once

#include <filesystem>
#include <string>

namespace launcher {

// The file's bytes; "" when there is none
std::string read_whole(const std::filesystem::path &file);
// The file replaced at once (written beside it, then renamed), its folder made; false when it could not be
bool write_whole(const std::filesystem::path &file, const std::string &bytes);

} // namespace launcher
