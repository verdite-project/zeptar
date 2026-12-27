#ifndef ZEPTAR_LAUNCHER_RELEASE_UPDATE_H
#define ZEPTAR_LAUNCHER_RELEASE_UPDATE_H
// What a launcher needs to trust a release before it puts it in place of itself: the release's
// file for this way of installing, picked from GitHub's answer about the release; the checksum
// its SHA256SUMS gives that file; and SHA256SUMS's Ed25519 signature by the project's release key
// (SHA256SUMS.sig, 128 hex digits). Everything here comes from the network and is checked here.
//
// And the request the game leaves its launcher when the player chooses Update: the release's tag,
// in a small file the launcher reads once the game has quit.
//
// Game-agnostic: the caller names the files, the key and where URLs must point.
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "update_request.h" // (release_tag_is_plain, update_request_write, update_request_take)

namespace launcher {

using ReleaseKey = std::array<std::uint8_t, 32>; // an Ed25519 public key

inline constexpr std::string_view release_sums_name = "SHA256SUMS";
inline constexpr std::string_view release_signature_name = "SHA256SUMS.sig";

struct ReleaseAsset {
    std::string name;            // a plain file name, never a path
    std::string url;
    std::uint64_t size_bytes = 0; // as GitHub gives it; 0 when it does not
};

// From GitHub's answer about one release (/releases/tags/<tag>): the one file whose name is
// `name`, or, for a `name` starting with '-', ends in it ("-x86_64.AppImage"). Nothing when the
// answer is not about `tag`, no file or more than one matches, or its URL does not start with
// `url_prefix` ("https://github.com/").
[[nodiscard]] std::optional<ReleaseAsset> release_asset(std::string_view release_json, std::string_view tag,
                                                        std::string_view name, std::string_view url_prefix);

// The SHA-256 (lower-case hex) that SHA256SUMS's text gives `file_name`, from sha256sum's lines
// ("<64 hex>  <name>", or "<64 hex> *<name>").
[[nodiscard]] std::optional<std::string> release_sums_digest(std::string_view sums, std::string_view file_name);

// Whether `signature_hex` (128 hex digits, white space around them allowed) is `text`'s Ed25519
// signature by `key`.
[[nodiscard]] bool release_signed_by(const ReleaseKey &key, std::string_view text, std::string_view signature_hex);

// Where a release comes from, and who must have signed it.
struct ReleaseSource {
    std::string release_url; // the answer about the one release (GitHub's .../releases/tags/<tag>)
    std::string url_prefix;  // what every file's URL in it must start with ("https://github.com/")
    std::vector<ReleaseKey> keys; // any one of these must have signed SHA256SUMS; none trusts nothing
};

// A small file at `url`, at most `most_bytes` of it; nothing when it cannot be had. Called on release_trusted_asset's
// thread.
using ReleaseFetch = std::function<std::optional<std::string>(const std::string &url, std::uint64_t most_bytes)>;

struct TrustedAsset {
    ReleaseAsset asset;
    std::string sha256; // lower-case hex, from the signed SHA256SUMS: what the downloaded file must hash to
};

struct TrustedAssetOrWhy {
    std::optional<TrustedAsset> trusted;
    std::string why; // without `trusted`: why not, for the player
};

// The release `tag`'s file `name` (as release_asset picks it), with the digest SHA256SUMS gives it, once
// SHA256SUMS.sig shows SHA256SUMS signed by one of `source.keys`. Fetches the release's answer, SHA256SUMS and its .sig
// through `fetch`; the file itself is the caller's to download and hash.
[[nodiscard]] TrustedAssetOrWhy release_trusted_asset(const ReleaseSource &source, std::string_view tag,
                                                      std::string_view name, const ReleaseFetch &fetch);

// 64 hex digits as a key (a test's key, given in the environment).
[[nodiscard]] std::optional<ReleaseKey> release_key_from_hex(std::string_view hex);

// The keys in "<64 hex>,<64 hex>"; none at all when any part of it is not a key.
[[nodiscard]] std::vector<ReleaseKey> release_keys_from_hex(std::string_view list);

} // namespace launcher

#endif // ZEPTAR_LAUNCHER_RELEASE_UPDATE_H
