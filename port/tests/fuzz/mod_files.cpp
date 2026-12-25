// A mod's files, by anyone (port/mods). The first byte says what the rest is:
//   0  a package to install, NAME.stmod
//   1  a mod's mod.json, read out of a mods folder with the player's mods.json beside it
//   2  a .delta over an original the target makes up
//   3  the first sector of a disc archive, then the members put in its place
//   4  mods.json, the player's choices
#include "fuzz_target.h"

#include <cstdlib>
#include <vector>

#include "../../mods/archive.hpp"
#include "../../mods/delta.hpp"
#include "../../mods/mod_list.hpp"
#include "../../mods/mod_package.hpp"

using namespace port::mods;

namespace {

void package(std::span<const std::uint8_t> bytes) {
    static const FuzzFolder folder;
    std::string problem;
    const auto package = read_package(folder.write("a mod.stmod", bytes), problem);
    if (!package) {
        return;
    }
    // (nothing of it may lead out of the mod's folder)
    for (const ZipEntry &file : package->files) {
        if (!is_path_within(file.path)) {
            std::printf("a package's file leads out of its folder: %s\n", file.path.c_str());
            std::abort();
        }
    }
    const std::filesystem::path mods = folder.path() / "mods";
    install_package(*package, mods);
    read_mods(mods, {});
    std::error_code ignored;
    std::filesystem::remove_all(mods, ignored);
}

void manifest(std::span<const std::uint8_t> bytes) {
    static const FuzzFolder folder;
    std::filesystem::create_directories(folder.path() / "a_mod");
    folder.write("a_mod/mod.json", bytes);
    for (const Mod &mod : read_mods(folder.path(), {})) {
        std::vector<std::string> problems;
        member_files(mod, problems);
        area_folders(mod);
    }
}

void delta(std::span<const std::uint8_t> bytes) {
    std::vector<std::uint8_t> original(5000);
    for (std::size_t i = 0; i < original.size(); i++) {
        original[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
    }
    std::string problem;
    if (const auto result = apply_delta(original, bytes, problem)) {
        fuzz_use(result->data(), result->size());
    }
}

void archive(std::span<const std::uint8_t> bytes) {
    std::vector<std::uint8_t> first(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(std::min(bytes.size(), kSectorBytes)));
    first.resize(kSectorBytes);
    auto read = Archive::read(first, 4096);
    if (!read) {
        return;
    }
    for (std::size_t at = kSectorBytes; at + 4 <= bytes.size(); at += 4) {
        read->put(bytes[at] | bytes[at + 1] << 8, std::vector<std::uint8_t>(bytes[at + 2] * 40u), (bytes[at + 3] & 1) != 0);
    }
    for (int member = 0; member < read->members(); member++) {
        read->on_disc(member);
    }
    for (std::uint32_t sector = 0; sector < std::min(read->sectors(), 8192u); sector++) {
        const Archive::Place place = read->place(sector);
        fuzz_use(place.bytes.data(), place.bytes.size());
    }
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const std::span<const std::uint8_t> rest(data + 1, size - 1);
    switch (data[0] % 5) {
    case 0:
        package(rest);
        break;
    case 1:
        manifest(rest);
        break;
    case 2:
        delta(rest);
        break;
    case 3:
        archive(rest);
        break;
    default: {
        static const FuzzFolder folder;
        const Choices choices = read_choices(folder.write("mods.json", rest));
        write_choices(folder.path() / "written.json", choices);
        break;
    }
    }
    return 0;
}
