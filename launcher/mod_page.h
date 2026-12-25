// The pages for a link from verdite.org, in a window of their own: what the mod is, with Install or Cancel; its
// download; then Play, or why it failed (res/mod.rml). Main thread.
#pragma once

#include <filesystem>
#include <string>

namespace launcher {

enum class ModPageEnd { play, closed };

// `link` as the system gave it; `mods_folder` is made if it is not there.
[[nodiscard]] ModPageEnd run_mod_page(const std::string &link, const std::filesystem::path &mods_folder,
                                      const std::string &version_text);

} // namespace launcher
