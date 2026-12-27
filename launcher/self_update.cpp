// Updating Zeptar in place (self_update.h)
#include "self_update.h"

#include "curl_download.h"

#include "release_update.h"
#include "sha256.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <fstream>
#include <optional>
#include <system_error>

namespace launcher {
namespace {

namespace fs = std::filesystem;

constexpr const char *repository = "verdite-project/zeptar";
constexpr std::uint64_t update_most_bytes = std::uint64_t{512} * 1024 * 1024; // the packages are ~14 MB

// Where an update comes from: GitHub's release, or a test's (ZEPTAR_UPDATE_URL with ZEPTAR_UPDATE_KEY).
struct UpdateSource {
    launcher::ReleaseSource release;
    Protocols protocols = Protocols::https_only;
};

UpdateSource update_source(std::string_view tag) {
    const char *test_url = SDL_getenv("ZEPTAR_UPDATE_URL");
    if (test_url && *test_url) {
        const char *test_key = SDL_getenv("ZEPTAR_UPDATE_KEY");
        // (no key: nothing is trusted, so nothing is put in place)
        return {{test_url, "file://", launcher::release_keys_from_hex(test_key ? test_key : "")},
                Protocols::https_and_file};
    }
    // (keys that do not read are none: nothing is installed)
    return {{"https://api.github.com/repos/" + std::string(repository) + "/releases/tags/" + std::string(tag),
             "https://github.com/", launcher::release_keys_from_hex(ZEPTAR_RELEASE_KEY_HEX)},
            Protocols::https_only};
}

std::optional<std::string> read_text(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return std::nullopt;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad())
        return std::nullopt;
    return text;
}

void remove_quietly(const fs::path &file) {
    std::error_code error;
    fs::remove(file, error);
}

// A small file of the release (its answer, SHA256SUMS and its .sig), through `through` beside the download.
std::optional<std::string> fetch_small(const UpdateSource &source, const std::string &url, const fs::path &through,
                                       std::uint64_t most_bytes) {
    const std::string why = curl_download({url, through, most_bytes, source.protocols}, nullptr);
    if (!why.empty()) {
        std::fprintf(stderr, "[update] %s: %s\n", url.c_str(), why.c_str());
        return std::nullopt;
    }
    std::optional<std::string> text = read_text(through);
    remove_quietly(through);
    return text;
}

// The release's file for `installation`, with the digest its signed SHA256SUMS gives it.
launcher::TrustedAssetOrWhy check_release(const UpdateSource &source, const Installation &installation,
                                         std::string_view tag) {
    fs::path small = installation.download_path();
    small += ".small";
    const launcher::ReleaseFetch fetch = [&source, &small](const std::string &url, std::uint64_t most_bytes) {
        return fetch_small(source, url, small, most_bytes);
    };
    return launcher::release_trusted_asset(source.release, tag, installation.asset_suffix(), fetch);
}

} // namespace

std::string release_page_url(std::string_view tag) {
    return "https://github.com/" + std::string(repository) + "/releases/tag/" + std::string(tag);
}

UpdateRun::UpdateRun(const Installation &installation, std::string tag) : installation_(installation) {
    thread_ = std::thread([this, tag = std::move(tag)] { run(tag); });
}

UpdateRun::~UpdateRun() {
    stopping_ = true;
    if (thread_.joinable())
        thread_.join();
}

// On the update's own thread.
void UpdateRun::run(const std::string &tag) {
    auto finish = [this](fs::path update, std::string why) {
        std::lock_guard lock(mutex_);
        view_.state = update.empty() ? State::failed : State::ready;
        view_.why = std::move(why);
        update_ = std::move(update);
    };
    const UpdateSource source = update_source(tag);
    stage("Checking the release " + tag);
    const launcher::TrustedAssetOrWhy release = check_release(source, installation_, tag);
    if (!release.trusted) {
        finish({}, release.why);
        return;
    }
    const launcher::TrustedAsset &checked = *release.trusted;
    const fs::path to = installation_.download_path();
    stage("Downloading " + checked.asset.name);
    const std::uint64_t total = checked.asset.size_bytes;
    const std::string why = curl_download({checked.asset.url, to, update_most_bytes, source.protocols},
                                          [this, total](std::uint64_t done) { return bytes(done, total); });
    if (!why.empty()) {
        finish({}, "The download stopped: " + why + ".");
        return;
    }
    stage("Checking the download");
    if (launcher::file_sha256(to).value_or("") != checked.sha256) {
        remove_quietly(to);
        finish({}, "The download's checksum does not match. Nothing was changed.");
        return;
    }
    finish(to, {});
}

UpdateRun::View UpdateRun::view() const {
    std::lock_guard lock(mutex_);
    return view_;
}

std::string UpdateRun::install(std::span<const std::string> args) {
    if (view().state != State::ready)
        return "the update is not ready";
    if (thread_.joinable())
        thread_.join();
    std::string why = installation_.replace_and_start(update_, args);
    if (!why.empty())
        remove_quietly(update_);
    return why;
}

void UpdateRun::stage(std::string_view what) {
    std::lock_guard lock(mutex_);
    view_.stage = what;
    view_.done_bytes = view_.total_bytes = 0;
}

bool UpdateRun::bytes(std::uint64_t done_bytes, std::uint64_t total_bytes) {
    std::lock_guard lock(mutex_);
    view_.done_bytes = done_bytes;
    view_.total_bytes = total_bytes;
    return !stopping_;
}

} // namespace launcher
