// Mods' files on the game's disc (port/include/port/disc_files.h). Main thread.
#include <port/disc_files.h>

#include <port/disc.h>
#include <port/item_hooks.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "archive.hpp"

namespace {

using port::mods::Archive;
using port::mods::kSectorBytes;

constexpr unsigned kDataAt = 12;            // port_disc_read_raw's header and subheader before the data
constexpr unsigned kDiscEnd = 99 * 60 * 75; // the first sector a disc's minutes, seconds and frames cannot name
constexpr unsigned kLeadIn = 150;

// An archive with changes, and where the game is told it is
struct Changed {
    std::string name; // as archive_name has it
    Archive archive;
    unsigned disc_lba; // the disc's own
    unsigned lba;
};

std::vector<Changed> &changed() {
    static std::vector<Changed> archives;
    return archives;
}

// "\ST\CHR1\M17.T;1", "chr1/m17.t" -> "CHR1/M17.T"
std::string archive_name(std::string_view path) {
    std::string name(path.substr(0, path.find(';')));
    for (char &c : name) {
        c = c == '\\' ? '/' : c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    }
    name.erase(0, name.find_first_not_of('/') == std::string::npos ? name.size() : name.find_first_not_of('/'));
    return name.starts_with("ST/") ? name.substr(3) : name;
}

std::optional<std::vector<std::uint8_t>> read_sectors(unsigned lba, unsigned count) {
    std::vector<std::uint8_t> out(std::size_t{count} * kSectorBytes);
    std::array<unsigned char, 2340> raw;
    for (unsigned n = 0; n < count; n++) {
        if (port_disc_read_raw(lba + n, raw.data()) != 0) {
            return std::nullopt;
        }
        std::memcpy(out.data() + std::size_t{n} * kSectorBytes, raw.data() + kDataAt, kSectorBytes);
    }
    return out;
}

Changed *find_changed(const std::string &name) {
    const auto found = std::find_if(changed().begin(), changed().end(), [&](const Changed &c) { return c.name == name; });
    return found == changed().end() ? nullptr : &*found;
}

// The disc's own archive; nullopt when it has none of that name
std::optional<Changed> open_archive(const std::string &name) {
    unsigned lba = 0, size = 0;
    if (port_disc_find(("\\ST\\" + name).c_str(), &lba, &size) != 0) {
        return std::nullopt;
    }
    const auto table = read_sectors(lba, 1);
    if (!table) {
        return std::nullopt;
    }
    auto archive = Archive::read(*table, (size + kSectorBytes - 1) / kSectorBytes);
    if (!archive) {
        return std::nullopt;
    }
    return Changed{name, std::move(*archive), lba, 0};
}

std::optional<std::vector<std::uint8_t>> disc_member(const Changed &from, int member) {
    const Archive::Extent extent = from.archive.on_disc(member);
    return read_sectors(from.disc_lba + extent.first, extent.count);
}

// Each changed archive after the disc's end, one after another
void place_all() {
    unsigned at = port_disc_end();
    for (Changed &c : changed()) {
        c.lba = at;
        at += c.archive.sectors();
    }
}

// Whether a disc's numbers reach `more` sectors past everything there is now
bool room_for(std::size_t more) {
    std::size_t all = std::size_t{port_disc_end()} + kLeadIn + more;
    for (const Changed &c : changed()) {
        all += c.archive.sectors();
    }
    return all <= kDiscEnd;
}

int over_find(const char *path, unsigned *lba, unsigned *size) {
    const Changed *c = find_changed(archive_name(path));
    if (c == nullptr) {
        return 0;
    }
    *lba = c->lba;
    *size = c->archive.sectors() * static_cast<unsigned>(kSectorBytes);
    return 1;
}

int over_sector(unsigned lba, const unsigned char **data, unsigned *disc_lba) {
    for (const Changed &c : changed()) {
        if (lba < c.lba || lba - c.lba >= c.archive.sectors()) {
            continue;
        }
        const Archive::Place place = c.archive.place(lba - c.lba);
        *data = place.bytes.empty() ? nullptr : place.bytes.data();
        *disc_lba = c.disc_lba + place.disc_sector;
        return 1;
    }
    return 0;
}

constexpr PortDiscOver kOver{over_find, over_sector};

std::string put_member(const std::string &name, int member, std::vector<std::uint8_t> data, bool checksum_added) {
    std::optional<Changed> opened;
    Changed *archive = find_changed(name);
    if (archive == nullptr) {
        opened = open_archive(name);
        if (!opened) {
            return "the disc has no archive " + name;
        }
        archive = &*opened;
    }
    bool checked = checksum_added;
    if (archive->archive.on_disc(member).count != 0) {
        const auto original = disc_member(*archive, member);
        if (!original) {
            return "the disc cannot be read";
        }
        checked = port::mods::has_valid_checksum(*original);
    }
    // (the member's own sectors, one for a checksum, and the archive's if it is not there yet)
    if (!room_for(data.size() / kSectorBytes + 2 + (opened ? archive->archive.sectors() : 0))) {
        return "the mods' files are more than a disc can hold";
    }
    if (std::string problem = archive->archive.put(member, std::move(data), checked); !problem.empty()) {
        return problem;
    }
    if (opened) {
        changed().push_back(std::move(*opened));
    }
    place_all();
    port_disc_put_over(&kOver);
    return "";
}

// `member` of an archive that has been changed, as it is now
std::vector<std::uint8_t> changed_member(const Changed &from, int member) {
    const std::span<const std::uint32_t> starts = from.archive.starts();
    std::vector<std::uint8_t> out;
    for (std::uint32_t at = starts[static_cast<std::size_t>(member)]; at < starts[static_cast<std::size_t>(member) + 1]; at++) {
        const Archive::Place place = from.archive.place(at);
        if (!place.bytes.empty()) {
            out.insert(out.end(), place.bytes.begin(), place.bytes.end());
            continue;
        }
        const auto sector = read_sectors(from.disc_lba + place.disc_sector, 1);
        if (!sector) {
            return {};
        }
        out.insert(out.end(), sector->begin(), sector->end());
    }
    return out;
}

// For C: malloc'd, NULL when there is nothing
unsigned char *handed_out(const std::optional<std::vector<std::uint8_t>> &data, std::size_t *size) {
    if (!data || data->empty()) {
        return nullptr;
    }
    auto *out = static_cast<unsigned char *>(std::malloc(data->size()));
    if (out != nullptr) {
        std::memcpy(out, data->data(), data->size());
        *size = data->size();
    }
    return out;
}

} // namespace

extern "C" int port_disc_put_member(const char *archive, int member, const void *data, size_t size, int checksum_added,
                                    char *why, size_t why_size) {
    const auto *bytes = static_cast<const std::uint8_t *>(data);
    const std::string problem = put_member(archive_name(archive), member, {bytes, bytes + size}, checksum_added != 0);
    if (why_size > 0) {
        std::snprintf(why, why_size, "%s", problem.c_str());
    }
    return problem.empty() ? 0 : -1;
}

extern "C" void port_disc_make_archive(const char *archive) {
    const std::string name = archive_name(archive);
    if (find_changed(name) != nullptr || open_archive(name)) {
        return;
    }
    const std::vector<std::uint8_t> no_members(kSectorBytes, 0);
    if (auto made = Archive::read(no_members, 1)) {
        changed().push_back({name, std::move(*made), 0, 0});
        place_all();
        port_disc_put_over(&kOver);
    }
}

extern "C" int port_disc_member_count(const char *archive) {
    const std::string name = archive_name(archive);
    if (const Changed *c = find_changed(name)) {
        return c->archive.members();
    }
    const auto on_disc = open_archive(name);
    return on_disc ? on_disc->archive.members() : -1;
}

extern "C" int port_disc_long_table(const char *archive, unsigned short *starts, int room) {
    const Changed *c = find_changed(archive_name(archive));
    if (c == nullptr || c->archive.starts().size() <= port::mods::kMostEntries ||
        c->archive.starts().size() > static_cast<std::size_t>(room)) {
        return 0;
    }
    std::ranges::transform(c->archive.starts(), starts, [](std::uint32_t start) { return static_cast<unsigned short>(start); });
    return static_cast<int>(c->archive.starts().size());
}

extern "C" unsigned char *port_disc_read_member(const char *archive, int member, size_t *size) {
    *size = 0;
    unsigned lba = 0, bytes = 0;
    if (member < 0 || member >= port_disc_member_count(archive) ||
        port_disc_find(("\\ST\\" + archive_name(archive)).c_str(), &lba, &bytes) != 0) {
        return nullptr;
    }
    if (const Changed *c = find_changed(archive_name(archive))) {
        return handed_out(changed_member(*c, member), size);
    }
    const auto table = read_sectors(lba, 1);
    if (!table) {
        return nullptr;
    }
    const auto start = [&table](int entry) {
        const auto at = 2 + static_cast<std::size_t>(entry) * 2;
        return static_cast<unsigned>((*table)[at]) | static_cast<unsigned>((*table)[at + 1]) << 8;
    };
    return handed_out(read_sectors(lba + start(member), start(member + 1) - start(member)), size);
}

extern "C" unsigned char *port_disc_read_original(const char *archive, int member, size_t *size) {
    *size = 0;
    const std::string name = archive_name(archive);
    if (const Changed *c = find_changed(name)) {
        return handed_out(disc_member(*c, member), size);
    }
    const auto on_disc = open_archive(name);
    return on_disc ? handed_out(disc_member(*on_disc, member), size) : nullptr;
}

extern "C" void port_disc_files_forget(void) {
    port_disc_put_over(nullptr);
    changed().clear();
}
