// What the mods site answers about a mod, and the links to the launcher (launcher/mod_list.cpp). Everything counts as
// signed here: the entry's own checks are what is tried. The first line is the link, the rest the entry.
#include "fuzz_target.h"

#include <cstdlib>
#include <string_view>

#include "../../../launcher/mod_list.h"

namespace launcher {
bool release_signed_by(const ReleaseKey &, std::string_view, std::string_view) {
    return true;
}
std::optional<ReleaseKey> release_key_from_hex(std::string_view) {
    return ReleaseKey{};
}
} // namespace launcher

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char *>(data), size);
    const std::size_t line = text.find('\n');
    if (line == std::string_view::npos) {
        return 0;
    }
    (void)launcher::is_mod_link(text.substr(0, line));
    const auto id = launcher::mod_link_id(text.substr(0, line));
    if (!id) {
        return 0;
    }
    const launcher::ModListSource source{"https://example.invalid/", "https://", {}, launcher::Protocols::https_only};
    const auto found = launcher::listed_mod(source, *id, text.substr(line + 1), "");
    if (found.mod && (found.mod->folder.find_first_of("/\\:") != std::string::npos || found.mod->folder.starts_with('.') ||
                      !found.mod->url.starts_with(source.url_prefix) || found.mod->id != *id)) {
        std::puts("an entry was taken that must not be");
        std::abort();
    }
    return 0;
}
