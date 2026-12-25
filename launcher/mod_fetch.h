// A mod from verdite.org put in the mods folder (docs/LAUNCHER.md, "Mods from verdite.org"): its entry fetched and
// checked (mod_list.h), then, once the player agrees, its package downloaded, checked against the entry's SHA-256 and
// left in the folder as <folder>.stmod, which the game installs at its next start (port/mods/mod_package.hpp). No window.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "mod_list.h"

namespace launcher {

// The entry of the mod `id`. Blocks on the network until `progress` says stop. `folder`: where the small files pass through.
[[nodiscard]] ListedModOrWhy fetch_listed_mod(const ModListSource &source, const std::string &id,
                                              const std::filesystem::path &folder, const DownloadProgress &progress);
// The mod's package put in `folder`. Blocks. "" when it is there, else why not, for the player, with nothing left.
[[nodiscard]] std::string fetch_mod_package(const ModListSource &source, const ListedMod &mod,
                                            const std::filesystem::path &folder, const DownloadProgress &progress);

// Both for one link, on a thread of its own; its functions are the main thread's.
class ModFetch {
public:
    enum class State {
        looking,     // for the entry
        asking,      // the entry is there: accept() goes on
        downloading,
        waiting,     // the package is in the folder, for the game's next start
        failed,
    };
    struct View {
        State state = State::looking;
        ListedMod mod; // from asking on
        std::uint64_t done_bytes = 0;
        std::string why; // failed: why, for the player
    };

    ModFetch(ModListSource source, std::string id, std::filesystem::path mods_folder);
    ModFetch(const ModFetch &) = delete;
    ModFetch &operator=(const ModFetch &) = delete;
    ~ModFetch(); // stops the lookup or the download and waits for it

    [[nodiscard]] View view() const;
    // The player agreed: the download starts. Only when asking.
    void accept();

private:
    void start(std::function<void()> work);
    void look();     // the thread's
    void download(); // the thread's

    const ModListSource source_;
    const std::string id_;
    const std::filesystem::path mods_folder_;
    mutable std::mutex mutex_;
    View view_;
    std::atomic<bool> stopping_{false};
    std::thread thread_;
};

} // namespace launcher
