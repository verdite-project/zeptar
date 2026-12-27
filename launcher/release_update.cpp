// (from Verdite1's libverdite, verdite-project/verdite1)
#include "release_update.h"

#include "cJSON.h"
#include "monocypher-ed25519.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>
#include <span>
#include <system_error>

namespace launcher {
namespace {
constexpr std::size_t digest_digits = 64;
constexpr std::size_t signature_bytes = 64;
constexpr std::uint64_t answer_most_bytes = std::uint64_t{1024} * 1024;
constexpr std::uint64_t sums_most_bytes = std::uint64_t{64} * 1024;

struct DocumentFree {
    void operator()(cJSON *document) const { cJSON_Delete(document); }
};
using Document = std::unique_ptr<cJSON, DocumentFree>;

Document parse(std::string_view json) { return Document(cJSON_ParseWithLength(json.data(), json.size())); }

std::string_view text_of(const cJSON *object, const char *key) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(item) && item->valuestring ? std::string_view(item->valuestring) : std::string_view();
}

std::uint64_t size_of(const cJSON *object) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, "size");
    return cJSON_IsNumber(item) && item->valuedouble > 0 ? static_cast<std::uint64_t>(item->valuedouble) : 0;
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

std::string_view trimmed(std::string_view text) {
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!text.empty() && space(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && space(text.back()))
        text.remove_suffix(1);
    return text;
}

// Exactly bytes.size() bytes in hex, nothing else.
bool hex_bytes(std::string_view hex, std::span<std::uint8_t> bytes) {
    if (hex.size() != bytes.size() * 2)
        return false;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const int high = hex_digit(hex[i * 2]);
        const int low = hex_digit(hex[i * 2 + 1]);
        if (high < 0 || low < 0)
            return false;
        bytes[i] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

bool name_matches(std::string_view asset_name, std::string_view name) {
    return name.starts_with('-') ? asset_name.ends_with(name) && asset_name.size() > name.size() : asset_name == name;
}

bool plain_file_name(std::string_view name) {
    return !name.empty() && name.find_first_of("/\\") == std::string_view::npos && name != "." && name != "..";
}
} // namespace

std::optional<ReleaseAsset> release_asset(std::string_view release_json, std::string_view tag, std::string_view name,
                                          std::string_view url_prefix) {
    if (name.empty() || url_prefix.empty())
        return std::nullopt;
    const Document document = parse(release_json);
    if (!document || text_of(document.get(), "tag_name") != tag)
        return std::nullopt;
    const cJSON *assets = cJSON_GetObjectItemCaseSensitive(document.get(), "assets");
    if (!cJSON_IsArray(assets))
        return std::nullopt;
    std::optional<ReleaseAsset> found;
    const cJSON *asset = nullptr;
    cJSON_ArrayForEach(asset, assets) {
        const std::string_view asset_name = text_of(asset, "name");
        const std::string_view url = text_of(asset, "browser_download_url");
        if (url.empty() || !name_matches(asset_name, name))
            continue;
        if (found)
            return std::nullopt; // two that match: neither is taken
        found = ReleaseAsset{std::string(asset_name), std::string(url), size_of(asset)};
    }
    // (a name with a path in it, or a URL elsewhere, is never taken: the answer could come from anywhere on the way)
    if (!found || !plain_file_name(found->name) || !found->url.starts_with(url_prefix))
        return std::nullopt;
    return found;
}

std::optional<std::string> release_sums_digest(std::string_view sums, std::string_view file_name) {
    if (file_name.empty())
        return std::nullopt;
    while (!sums.empty()) {
        const std::size_t end = sums.find('\n');
        std::string_view line = sums.substr(0, end);
        sums = end == std::string_view::npos ? std::string_view() : sums.substr(end + 1);
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        const bool shaped = line.size() > digest_digits + 2 && line[digest_digits] == ' ' &&
                            (line[digest_digits + 1] == ' ' || line[digest_digits + 1] == '*');
        if (!shaped || line.substr(digest_digits + 2) != file_name)
            continue;
        std::string digest(line.substr(0, digest_digits));
        if (!std::all_of(digest.begin(), digest.end(), [](char c) { return hex_digit(c) >= 0; }))
            return std::nullopt;
        std::transform(digest.begin(), digest.end(), digest.begin(),
                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        return digest;
    }
    return std::nullopt;
}

bool release_signed_by(const ReleaseKey &key, std::string_view text, std::string_view signature_hex) {
    // The all-zero key (a build without deploy/release-key.pub) trusts nothing. It must be refused here: it is a point
    // of small order, so an all-zero signature passes Ed25519's check for about one text in four.
    if (std::all_of(key.begin(), key.end(), [](std::uint8_t b) { return b == 0; }))
        return false;
    std::array<std::uint8_t, signature_bytes> signature{};
    if (!hex_bytes(trimmed(signature_hex), signature))
        return false;
    return crypto_ed25519_check(signature.data(), key.data(), reinterpret_cast<const std::uint8_t *>(text.data()),
                                text.size()) == 0;
}

TrustedAssetOrWhy release_trusted_asset(const ReleaseSource &source, std::string_view tag, std::string_view name,
                                        const ReleaseFetch &fetch) {
    const std::string release_tag(tag);
    const auto release = fetch(source.release_url, answer_most_bytes);
    if (!release)
        return {std::nullopt, "The release could not be reached (no network?)."};
    const auto asset = release_asset(*release, tag, name, source.url_prefix);
    const auto sums_asset = release_asset(*release, tag, release_sums_name, source.url_prefix);
    const auto signature_asset = release_asset(*release, tag, release_signature_name, source.url_prefix);
    if (!asset)
        return {std::nullopt, "The release " + release_tag + " has no file for this device (" + std::string(name) + ")."};
    if (!sums_asset || !signature_asset)
        return {std::nullopt,
                "The release " + release_tag + " is not signed, so it cannot be installed automatically."};
    const auto sums = fetch(sums_asset->url, sums_most_bytes);
    const auto signature = fetch(signature_asset->url, sums_most_bytes);
    if (!sums || !signature)
        return {std::nullopt, "The release's list of checksums could not be downloaded."};
    if (std::none_of(source.keys.begin(), source.keys.end(),
                     [&](const ReleaseKey &key) { return release_signed_by(key, *sums, *signature); }))
        return {std::nullopt, "The release's signature is invalid. Nothing was changed."};
    auto digest = release_sums_digest(*sums, asset->name);
    if (!digest)
        return {std::nullopt, "The release's checksums do not list " + asset->name + "."};
    return {TrustedAsset{*asset, std::move(*digest)}, {}};
}

std::optional<ReleaseKey> release_key_from_hex(std::string_view hex) {
    ReleaseKey key{};
    if (!hex_bytes(trimmed(hex), key))
        return std::nullopt;
    return key;
}

std::vector<ReleaseKey> release_keys_from_hex(std::string_view list) {
    std::vector<ReleaseKey> keys;
    while (!list.empty()) {
        const std::size_t end = std::min(list.find(','), list.size());
        const std::optional<ReleaseKey> key = release_key_from_hex(list.substr(0, end));
        if (!key)
            return {};
        keys.push_back(*key);
        list.remove_prefix(std::min(end + 1, list.size()));
    }
    return keys;
}

} // namespace launcher
