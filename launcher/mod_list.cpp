// The mods site's list (mod_list.h)
#include "mod_list.h"

#include "cJSON.h"
#include "mod_list_key.h"

#include <algorithm>
#include <cstdlib>
#include <memory>

namespace launcher {
namespace {

constexpr std::string_view scheme = "zeptar:";
constexpr std::string_view install_link = "zeptar://install/";
constexpr std::string_view game = "zeptar"; // the site's name for this port (its src/data/mod-games.ts)
constexpr std::size_t shortest_id = 2;
constexpr std::size_t longest_id = 40;
constexpr std::size_t longest_folder = 60; // the game's (port/mods/mod_package.cpp)
constexpr std::size_t digest_digits = 64;
constexpr double most_package_bytes = 256.0 * 1024 * 1024; // the game's

struct DocumentFree {
    void operator()(cJSON *document) const { cJSON_Delete(document); }
};

bool lower_or_digit(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

bool is_id(std::string_view text) {
    return text.size() >= shortest_id && text.size() <= longest_id && text.front() != '-' &&
           std::ranges::all_of(text, [](char c) { return lower_or_digit(c) || c == '-'; });
}

// A name the package can have in the mods folder and the game would keep: it passes over ".x" and "_x"
bool is_folder(std::string_view text) {
    return !text.empty() && text.size() <= longest_folder && text.front() != '.' && text.front() != '_' &&
           text.back() != '.' && std::ranges::all_of(text, [](char c) {
               return lower_or_digit(c) || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.';
           });
}

bool is_digest(std::string_view text) {
    return text.size() == digest_digits &&
           std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string text_of(const cJSON *object, const char *key) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(item) && item->valuestring ? item->valuestring : "";
}

std::vector<std::string> texts_of(const cJSON *object, const char *key) {
    std::vector<std::string> out;
    const cJSON *item = nullptr;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(object, key)) {
        if (cJSON_IsString(item) && item->valuestring)
            out.emplace_back(item->valuestring);
    }
    return out;
}

ListedModOrWhy refused(std::string why) { return {std::nullopt, std::move(why)}; }

} // namespace

bool is_mod_link(std::string_view word) { return word.starts_with(scheme); }

std::optional<std::string> mod_link_id(std::string_view link) {
    if (!link.starts_with(install_link))
        return std::nullopt;
    link.remove_prefix(install_link.size());
    if (link.ends_with('/'))
        link.remove_suffix(1);
    return is_id(link) ? std::optional(std::string(link)) : std::nullopt;
}

ModListSource mod_list_source() {
    const char *test_url = std::getenv("ZEPTAR_MODS_URL");
    if (test_url && *test_url) {
        const char *test_key = std::getenv("ZEPTAR_MODS_KEY");
        std::string site = test_url;
        if (!site.ends_with('/'))
            site += '/';
        // (no key: all zeros, which trusts nothing)
        return {site, "file://", release_key_from_hex(test_key ? test_key : "").value_or(ReleaseKey{}),
                Protocols::https_and_file};
    }
    return {"https://verdite.org/mods/zeptar/", "https://github.com/",
            release_key_from_hex(mod_list_key_hex).value_or(ReleaseKey{}), Protocols::https_only};
}

ListedModOrWhy listed_mod(const ModListSource &source, std::string_view id, std::string_view text,
                          std::string_view signature) {
    if (!release_signed_by(source.key, text, signature))
        return refused("The mod's entry is not signed by verdite.org, so it is not trusted. A new or updated mod is "
                       "signed within half an hour: try again then.");
    const std::unique_ptr<cJSON, DocumentFree> entry(cJSON_ParseWithLength(text.data(), text.size()));
    const cJSON *download = cJSON_GetObjectItemCaseSensitive(entry.get(), "download");
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(download, "size_bytes");
    ListedMod mod;
    mod.id = text_of(entry.get(), "id");
    mod.name = text_of(entry.get(), "name");
    mod.author = text_of(entry.get(), "author");
    mod.version = text_of(entry.get(), "version");
    mod.summary = text_of(entry.get(), "summary");
    mod.needs = texts_of(entry.get(), "requires");
    // (left out or not a boolean: said to have code, the careful way)
    mod.has_code = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(entry.get(), "has_code"));
    mod.folder = text_of(download, "folder");
    mod.url = text_of(download, "url");
    mod.sha256 = text_of(download, "sha256");
    if (text_of(entry.get(), "game") != game)
        return refused("This mod is for another game, not Zeptar.");
    if (mod.id != id)
        return refused("verdite.org answered with another mod's entry.");
    if (!mod.url.starts_with(source.url_prefix))
        return refused("The mod's download is not at an address Zeptar takes.");
    if (!is_folder(mod.folder) || !is_digest(mod.sha256))
        return refused("The mod's entry is incomplete.");
    if (!cJSON_IsNumber(size) || !(size->valuedouble >= 1 && size->valuedouble <= most_package_bytes))
        return refused("The mod is larger than Zeptar takes, or its size is missing.");
    mod.size_bytes = static_cast<std::uint64_t>(size->valuedouble);
    if (mod.name.empty())
        mod.name = mod.id;
    return {std::move(mod), {}};
}

} // namespace launcher
