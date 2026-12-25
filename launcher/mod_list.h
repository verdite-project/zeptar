// The mods site's list (docs/LAUNCHER.md, "Mods from verdite.org"). A mod's page there links to zeptar://install/<id>,
// which the system gives the launcher. The site has an entry for each mod (<site><id>/entry.json: verdite.org's
// src/data/mod-entry.ts) and its Ed25519 signature by the list's key (entry.json.sig, 128 hex digits). Everything here
// came from outside and is checked here; nothing is fetched (mod_fetch.h does). No window. Any thread.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "curl_download.h"
#include "release_update.h"

namespace launcher {

// Whether a word of the command line is a link to the launcher (zeptar:...), good or not.
[[nodiscard]] bool is_mod_link(std::string_view word);
// The mod's id in zeptar://install/<id> (a '/' after it is allowed), by the site's rule: 2 to 40 lower-case letters,
// digits and '-', the first no '-'. Nothing for any other link.
[[nodiscard]] std::optional<std::string> mod_link_id(std::string_view link);

struct ModListSource {
    std::string site;       // ends in '/': <site><id>/ is a mod's page, and its entry is in it
    std::string url_prefix; // what a mod's download must start with
    ReleaseKey key{};       // what the entries must be signed with; all zeros trusts nothing
    Protocols protocols = Protocols::https_only;
};
// verdite.org, or a test's (ZEPTAR_MODS_URL with ZEPTAR_MODS_KEY, 64 hex digits; its downloads are file:// too).
[[nodiscard]] ModListSource mod_list_source();

struct ListedMod {
    std::string id;
    std::string name;
    std::string author;
    std::string version;
    std::string summary;
    std::vector<std::string> needs; // folder names of the mods it needs
    bool has_code = false;
    std::string folder; // its name in the mods folder: a plain file name
    std::string url;
    std::string sha256; // lower-case hex
    std::uint64_t size_bytes = 0;
};

struct ListedModOrWhy {
    std::optional<ListedMod> mod;
    std::string why; // without `mod`: why not, for the player
};
// The entry for `id` in `text`, once `signature` shows it signed by `source.key` over exactly those bytes.
[[nodiscard]] ListedModOrWhy listed_mod(const ModListSource &source, std::string_view id, std::string_view text,
                                        std::string_view signature);

} // namespace launcher
