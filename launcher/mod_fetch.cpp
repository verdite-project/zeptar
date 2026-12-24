// A mod from verdite.org put in the mods folder (mod_fetch.h)
#include "mod_fetch.h"

#include "process.h"
#include "sha256.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>

namespace launcher {
namespace {

namespace fs = std::filesystem;

constexpr std::uint64_t entry_most_bytes = std::uint64_t{64} * 1024;

void remove_quietly(const fs::path &file) {
    std::error_code error;
    fs::remove(file, error);
}

// A small file of the site, through `through`
std::optional<std::string> fetch_small(const ModListSource &source, const std::string &url, const fs::path &through,
                                       const DownloadProgress &progress) {
    const std::string why = curl_download({url, through, entry_most_bytes, source.protocols}, progress);
    if (!why.empty()) {
        std::fprintf(stderr, "[mods] %s: %s\n", url.c_str(), why.c_str());
        return std::nullopt;
    }
    std::ifstream in(through, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const bool read = in.is_open() && !in.bad();
    in.close();
    remove_quietly(through);
    return read ? std::optional(std::move(text)) : std::nullopt;
}

// (hidden, so a start of the game meanwhile passes over it)
fs::path partial_file(const fs::path &folder, const std::string &id) { return folder / path_of(".download-" + id); }

} // namespace

ListedModOrWhy fetch_listed_mod(const ModListSource &source, const std::string &id, const fs::path &folder,
                                const DownloadProgress &progress) {
    const fs::path through = partial_file(folder, id);
    const std::string entry_url = source.site + id + "/entry.json";
    const auto entry = fetch_small(source, entry_url, through, progress);
    if (!entry)
        return {std::nullopt, "verdite.org could not be reached, or it does not list this mod."};
    const auto signature = fetch_small(source, entry_url + ".sig", through, progress);
    // (none: listed_mod refuses it as unsigned)
    return listed_mod(source, id, *entry, signature.value_or(""));
}

std::string fetch_mod_package(const ModListSource &source, const ListedMod &mod, const fs::path &folder,
                              const DownloadProgress &progress) {
    const fs::path partial = partial_file(folder, mod.id);
    const std::string why = curl_download({mod.url, partial, mod.size_bytes, source.protocols}, progress);
    if (!why.empty())
        return "The download stopped: " + why + ".";
    if (file_sha256(partial).value_or("") != mod.sha256) {
        remove_quietly(partial);
        return "The download is not the file verdite.org checked. Nothing was installed.";
    }
    std::error_code error;
    fs::rename(partial, folder / path_of(mod.folder + ".stmod"), error);
    if (error) {
        remove_quietly(partial);
        return "The mods folder cannot be written.";
    }
    return {};
}

ModFetch::ModFetch(ModListSource source, std::string id, fs::path mods_folder)
    : source_(std::move(source)), id_(std::move(id)), mods_folder_(std::move(mods_folder)) {
    start([this] { look(); });
}

ModFetch::~ModFetch() {
    stopping_ = true;
    if (thread_.joinable())
        thread_.join();
}

ModFetch::View ModFetch::view() const {
    const std::lock_guard lock(mutex_);
    return view_;
}

void ModFetch::accept() {
    {
        const std::lock_guard lock(mutex_);
        if (view_.state != State::asking)
            return;
        view_.state = State::downloading;
    }
    start([this] { download(); });
}

void ModFetch::start(std::function<void()> work) {
    if (thread_.joinable())
        thread_.join();
    thread_ = std::thread(std::move(work));
}

void ModFetch::look() {
    ListedModOrWhy found = fetch_listed_mod(source_, id_, mods_folder_, [this](std::uint64_t) { return !stopping_; });
    const std::lock_guard lock(mutex_);
    view_.state = found.mod ? State::asking : State::failed;
    view_.why = std::move(found.why);
    if (found.mod)
        view_.mod = std::move(*found.mod);
}

void ModFetch::download() {
    const ListedMod mod = view().mod;
    std::string why = fetch_mod_package(source_, mod, mods_folder_, [this](std::uint64_t done_bytes) {
        const std::lock_guard lock(mutex_);
        view_.done_bytes = done_bytes;
        return !stopping_;
    });
    const std::lock_guard lock(mutex_);
    view_.state = why.empty() ? State::waiting : State::failed;
    view_.why = std::move(why);
}

} // namespace launcher
