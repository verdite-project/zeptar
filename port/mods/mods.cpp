// Mods applied to the game at start (port/include/port/mods.h). Main thread.
#include <port/mods.h>

#include <port/areas.h>
#include <port/book.h>
#include <port/controls.h>
#include <port/disc_files.h>
#include <port/host.h>
#include <port/mod_settings.h>
#include <port/mod_title.h>
#include <port/names.h>
#include <port/script_hooks.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <picture.hpp>
#include <title_file.hpp>

#include "../area_file/area_changes.hpp"
#include "../area_file/area_images.hpp"
#include "../area_file/area_map.hpp"
#include "../area_file/new_area.hpp"
#include "../platform/data_dir.h"
#include "../render/vram_store.h"
#include "area_light.hpp"
#include "added_textures.hpp"
#include "held_weapon.hpp"
#include "archive.hpp"
#include "book_pages.hpp"
#include "delta.hpp"
#include "message_table.hpp"
#include "mod_list.hpp"
#include "mod_package.hpp"
#include "kept_things.hpp"
#include "keys.hpp"
#include "new_areas.hpp"
#include "new_creatures.hpp"
#include "new_game.hpp"
#include "new_items.hpp"
#include "new_magic.hpp"
#include "shot_model.hpp"
#include "tim_colours.hpp"
#include "used_mods.hpp"

namespace {

namespace fs = std::filesystem;
using namespace port::mods;

// A mod's own mesh for a weapon or shield in the hand (held/0070.bin and .tim)
struct Weapon {
    std::size_t mod;
    std::vector<std::uint8_t> model, picture;
};

struct KeyInUse {
    std::string mod, key;
    int action; // port/controls.h's
};

struct Loaded {
    std::string given;  // --mods, "" none
    std::string folder; // "" no mods
    fs::path choices_file;
    Choices choices;
    std::vector<Mod> mods;
    std::vector<KeyInUse> keys;
    std::vector<std::string> problems;    // by mod, as the Mods page shows them
    std::vector<std::string> replaced_by; // by mod
    std::vector<ScriptedRecord> scripted;
    std::map<int, int> held; // item -> the number of its weapon or shield in the hand, where a mod changed the item's model
    std::map<int, Weapon> weapons; // by item
    bool maps_changed = false; // what lies or lives in an area is not as on the disc
    std::map<int, std::vector<std::uint8_t>> slot_pictures; // by new item: in its slot on the equip info page
    int icons_given = 0; // to new items
    std::vector<std::uint16_t> textures; // vram_added
    NewCreatures creatures;
    // By area and name: the number of a new kind of creature there, and where on the disc what it is a copy of is
    struct CreatureThere {
        std::string key;
        int area, number;
        int from_area, from;
    };
    std::vector<CreatureThere> creatures_there;
    // Of the creature book, by its number (port/include/port/book.h)
    struct BookPlace {
        std::string key; // of the kind of creature
        std::vector<std::uint16_t> name, text;
        PortBookPage told{}; // (points into the others)
    };
    std::vector<BookPlace> pages;
    // The areas whose blocks the mods change: as they were, and which are of other maps, with the mod whose they are
    struct Reshaped {
        std::vector<std::uint8_t> before;
        std::vector<std::pair<std::size_t, port::area::Brought>> brought;
    };
    std::map<int, Reshaped> reshaped;
    std::map<int, AreaLight> lights; // by area: the last mod's that says one
    std::optional<NewGame> new_game; // the last mod's that has one
    struct Title {
        std::string mod, music;
        std::vector<std::uint16_t> picture;
        PortModTitle told{}; // (points into the others)
    } title; // the last mod's that has one
    std::uint64_t fingerprint = 0;
    std::string taken;          // what was said of the package given last
    bool package_waits = false; // one was taken: the next start installs it
};

Loaded &loaded() {
    static Loaded state;
    return state;
}

fs::path data_folder() {
    std::array<char, 1100> path{};
    port_data_folder(path.data(), path.size(), nullptr, 1);
    return fs::path(path.data());
}

struct Freed {
    void operator()(unsigned char *bytes) const { std::free(bytes); }
};

// What the file puts in the archive; empty with `problem` when it cannot be used
std::vector<std::uint8_t> contents(const MemberFile &file, std::string &problem) {
    auto bytes = read_file(file.path, kMostMemberBytes);
    if (!bytes || bytes->empty()) {
        problem = "it cannot be read";
        return {};
    }
    if (file.path.extension() != ".delta") {
        return std::move(*bytes);
    }
    std::size_t size = 0;
    const std::unique_ptr<unsigned char, Freed> now(port_disc_read_original(file.archive.c_str(), file.member, &size));
    return apply_delta({now.get(), size}, *bytes, problem).value_or(std::vector<std::uint8_t>());
}

void say(std::size_t mod, const std::string &problem) {
    port_log("[mods]   %s\n", problem.c_str());
    std::string &all = loaded().problems[mod];
    all += (all.empty() ? "" : "\n") + problem;
}

// Something the game goes by that is not in the disc's files: an exact state is of a game that had it
void mix_in(const std::string &what) {
    std::uint64_t &all = loaded().fingerprint;
    all = hash_of({reinterpret_cast<const std::uint8_t *>(what.data()), what.size()}, all);
}

// Puts it on the disc; what is wrong, "" nothing. A member that is added has a checksum when `checksum_added`.
std::string put_on_disc(const std::string &archive, int member, std::span<const std::uint8_t> data, bool checksum_added) {
    std::array<char, 200> why{};
    port_disc_put_member(archive.c_str(), member, data.data(), data.size(), checksum_added ? 1 : 0, why.data(), why.size());
    if (why[0] == 0) {
        const std::string what = archive + " " + std::to_string(member);
        std::uint64_t &all = loaded().fingerprint;
        all = hash_of(data, hash_of({reinterpret_cast<const std::uint8_t *>(what.data()), what.size()}, all));
    }
    return why.data();
}

// Makes the archive's numbers go up to the one before `member`, with empty ones
std::string make_room(const std::string &archive, int member) {
    std::string problem;
    for (int count = port_disc_member_count(archive.c_str()); count >= 0 && count < member && problem.empty(); count++) {
        problem = put_on_disc(archive, count, {}, false);
    }
    return problem;
}

// A member of an archive that a mod's file is used for
struct Owner {
    std::string archive;
    int member;
    std::size_t mod;
};
using Owners = std::vector<Owner>;

Owners::iterator owner_of(Owners &owners, const std::string &archive, int member) {
    return std::ranges::find_if(owners, [&](const Owner &owner) { return owner.archive == archive && owner.member == member; });
}

// ---- Changes to the areas' lists (maps/017.json) and the shared ones (shared.json) ----------------------------------

constexpr const char *kAreaArchive = "COM/FDAT.T";

using ReadMember = unsigned char *(*)(const char *archive, int member, size_t *size);

// The area's files by `read`: as they are now, or as the disc has them. `number`: the area, -1 the shared lists.
std::optional<port::area::Area> open_area(ReadMember read, int number) {
    using port::area::File;
    const auto bytes_of = [read, number](File file) -> std::vector<std::uint8_t> {
        std::size_t size = 0;
        const std::unique_ptr<unsigned char, Freed> bytes(read(kAreaArchive, port::area::member_of(file, number), &size));
        return {bytes.get(), bytes.get() + size};
    };
    if (number < 0) {
        return port::area::Area::open({}, {}, bytes_of(File::shared));
    }
    auto tables = bytes_of(File::tables);
    return tables.empty() ? std::nullopt : port::area::Area::open(bytes_of(File::blocks), std::move(tables), {});
}

void keep_behaviours(std::size_t mod, int area, const std::vector<port::area::Behaviour> &behaviours) {
    auto &all = loaded().scripted;
    for (const auto &[list, number, script] : behaviours) {
        if (!is_script_path(script)) {
            say(mod, "\"" + script + "\" is not a script of the mod's");
            continue;
        }
        std::erase_if(all, [&, &list = list, number = number](const ScriptedRecord &record) {
            return record.list == list && record.area == area && record.number == number;
        });
        all.push_back({loaded().mods[mod].id, list, area, number, script});
    }
}

// Area 17 -> "CHR1/M17.T"
std::string creature_archive(int area) {
    std::array<char, PORT_AREA_ARCHIVE_BYTES> name{};
    port_area_archive(area, name.data());
    std::ranges::replace(name, '\\', '/');
    return name.data();
}

// The five files of a kind of creature (model, textures, sounds, a second model) put with this area's, but where a mod
// has a file of its own
void borrow_creature(std::size_t mod, int area, const port::area::Borrowed &one, Owners &owners) {
    constexpr int kFilesEach = 5;
    const std::string from = creature_archive(one.area < 0 ? area : one.area);
    const std::string to = creature_archive(area);
    for (int file = 0; file < kFilesEach; file++) {
        std::size_t size = 0;
        const std::unique_ptr<unsigned char, Freed> bytes(port_disc_read_original(from.c_str(), one.from * kFilesEach + file, &size));
        const std::span<const std::uint8_t> data(bytes.get(), size);
        const int member = one.type * kFilesEach + file;
        if (owner_of(owners, to, member) != owners.end()) {
            continue;
        }
        std::string problem = make_room(to, member);
        if (problem.empty() && (size > 0 || member < port_disc_member_count(to.c_str()))) {
            problem = put_on_disc(to, member, data, has_valid_checksum(data));
        }
        if (!problem.empty()) {
            say(mod, "creature_types " + std::to_string(one.type) + ": its model is left out: " + problem);
            return;
        }
    }
}

void apply_names(std::size_t mod, const std::vector<port::area::Text> &texts) {
    constexpr const char *kNames = "COM/STAT.T";
    std::map<std::string, std::map<int, std::string>> kinds;
    for (const auto &[kind, number, text] : texts) {
        if ((kind == "magic" || kind == "magic_descriptions") && new_magic().find(number) != nullptr) {
            const std::string problem = new_magic().set_text(number, kind == "magic" ? PORT_ITEM_NAME : PORT_ITEM_DESCRIPTION, text);
            if (!problem.empty()) {
                say(mod, std::string(port_magic_key(number)).append(": ").append(problem));
            }
            continue;
        }
        if ((kind == "items" || kind == "descriptions") && new_items().find(number) != nullptr) {
            const std::string problem = new_items().set_text(number, kind == "items" ? PORT_ITEM_NAME : PORT_ITEM_DESCRIPTION, text);
            if (!problem.empty()) {
                say(mod, std::string(port_item_key(number)).append(": ").append(problem));
            }
            continue;
        }
        kinds[kind][number] = text;
    }
    for (const auto &[kind, given] : kinds) {
        const std::vector<NameTable> tables = name_tables(kind);
        if (tables.empty()) {
            say(mod, "names: there are none for " + kind);
        }
        for (const NameTable &table : tables) {
            std::size_t size = 0;
            const std::unique_ptr<unsigned char, Freed> bytes(port_disc_read_member(kNames, table.member, &size));
            std::vector<std::uint8_t> member(bytes.get(), bytes.get() + size);
            std::string problem = put_names(member, table, given);
            if (problem.empty()) {
                problem = put_on_disc(kNames, table.member, member, true);
            }
            if (!problem.empty()) {
                say(mod, "names: " + problem);
                break; // (the same for its other font)
            }
        }
    }
}

void apply_rings(std::size_t mod, const std::vector<port::area::RingSpells> &given) {
    constexpr const char *kNames = "COM/STAT.T";
    if (given.empty()) {
        return;
    }
    std::map<int, unsigned> rings;
    for (const auto &[item, spells, added] : given) {
        new_magic().teach(item, added);
        for (const int magic : added) {
            mix_in("spell " + std::to_string(item) + " " + port_magic_key(magic));
        }
        if (NewItem *made = new_items().find(item)) {
            made->spells = spells;
            mix_in("spells " + made->key + " " + std::to_string(spells));
        } else {
            rings[item] = spells;
        }
    }
    if (rings.empty()) {
        return;
    }
    std::size_t size = 0;
    const std::unique_ptr<unsigned char, Freed> bytes(port_disc_read_member(kNames, kRingsMember, &size));
    std::vector<std::uint8_t> member(bytes.get(), bytes.get() + size);
    std::string problem = put_ring_spells(member, rings);
    if (problem.empty()) {
        problem = put_on_disc(kNames, kRingsMember, member, true);
    }
    if (!problem.empty()) {
        say(mod, "spells: " + problem);
    }
}

// ---- New items (shared.json's "new", items/moon_blade/) --------------------------------------------------------------

constexpr int kDiscItemModels = 128; // (an ItemType's byte for it goes no further than the disc's)
constexpr const char *kItemModels = "COM/ITEM.T", *kItemPictures = "COM/ICON.T", *kMenuPictures = "COM/EQUIP.T";
constexpr std::string_view kItemTypes = "item_types", kCreatureTypes = "creature_types", kMagic = "magic";

// Before any of the lists is changed, so that a mod can name the items and magic of another
void give_item_numbers(std::size_t mod) {
    const Mod &from = loaded().mods[mod];
    const auto json = read_file(from.folder / "shared.json", kMostMemberBytes);
    if (!json) {
        return;
    }
    for (const auto &kind : port::area::new_kinds({reinterpret_cast<const char *>(json->data()), json->size()}, kItemTypes)) {
        const std::string problem = new_items().add(from.id, kind.key, kind.copy_of);
        if (!problem.empty()) {
            say(mod, std::string("the new item ").append(kind.key).append(" is left out: ").append(problem));
        }
    }
    for (const auto &kind : port::area::new_kinds({reinterpret_cast<const char *>(json->data()), json->size()}, kMagic)) {
        const std::string problem = new_magic().add(from.id, kind.key, kind.copy_of);
        if (!problem.empty()) {
            say(mod, std::string("the new magic ").append(kind.key).append(" is left out: ").append(problem));
        }
    }
}

// Records for them in the shared lists
void make_item_records() {
    if (new_items().all().empty() && new_magic().all().empty()) {
        return;
    }
    for (const NewItem &item : new_items().all()) {
        mix_in("item " + item.key);
    }
    for (const NewMagic &magic : new_magic().all()) {
        mix_in("magic " + magic.key);
    }
    auto shared = open_area(port_disc_read_member, -1);
    if (!shared) {
        port_log("[mods] the disc's list of items is not as expected: there are no new ones, nor magic\n");
        new_items().forget();
        new_magic().forget();
        return;
    }
    if (!new_items().all().empty()) {
        shared->grow(*port::area::find_list(kItemTypes), new_items().limit());
    }
    if (!new_magic().all().empty()) {
        shared->grow(*port::area::find_list(kMagic), new_magic().limit());
    }
    const std::string problem = put_on_disc(kAreaArchive, port::area::member_of(port::area::File::shared, -1),
                                            shared->bytes(port::area::File::shared), true);
    if (!problem.empty()) {
        port_log("[mods] there are no new items: %s\n", problem.c_str());
        new_items().forget();
    }
}

// Their number in this area, -1: it has none of them yet
int creature_number(int area, const std::string &key) {
    const auto &all = loaded().creatures_there;
    const auto found = std::ranges::find_if(all, [&](const Loaded::CreatureThere &one) { return one.area == area && one.key == key; });
    return found != all.end() ? found->number : -1;
}

// (of the mods before too, which may have made it another)
int object_kind(int type) {
    const auto &types = *port::area::find_list("object_types");
    const auto shared = open_area(port_disc_read_member, -1);
    return shared && type < shared->count(types) ? static_cast<int>(shared->get(types, type, *port::area::find_field(types, "kind"))) : -1;
}

std::optional<port::area::Entrance> entrance_of(int area) {
    if (area < 0 || port_areas_has(area) == 0) {
        return std::nullopt;
    }
    port::area::Entrance out{area, std::nullopt};
    if (const PortAddedArea *added = port_areas_added(area); added != nullptr && added->has_start != 0) {
        out.start = {{added->start[0], added->start[1], added->start[2]}, added->heading};
    }
    return out;
}

port::area::NewKinds new_kinds_for(std::size_t mod, int area) {
    const std::string &id = loaded().mods[mod].id;
    return {[&id, area](std::string_view list, std::string_view name) {
                if (list == kCreatureTypes) {
                    const NewCreature *kind = loaded().creatures.find(id, name);
                    return kind != nullptr ? creature_number(area, kind->key) : -1;
                }
                return list == kItemTypes ? new_items().number_of(id, name) : list == kMagic ? new_magic().number_of(id, name) : -1;
            },
            port_item_like,
            [&id](std::string_view name) {
                const NewCreature *kind = loaded().creatures.find(id, name);
                return kind != nullptr ? std::optional(port::area::NewType{kind->key, kind->record}) : std::nullopt;
            },
            [&id](std::string_view name) { return entrance_of(new_areas().number_of(id, name)); },
            object_kind};
}

// ---- New kinds of creature (shared.json's "new", creatures/stone_maid/) ----------------------------------------------

void take_new_creatures(std::size_t mod) {
    const Mod &from = loaded().mods[mod];
    const auto json = read_file(from.folder / "shared.json", kMostMemberBytes);
    if (!json) {
        return;
    }
    for (const auto &kind : port::area::new_kinds({reinterpret_cast<const char *>(json->data()), json->size()}, kCreatureTypes)) {
        const std::string problem = loaded().creatures.add(from.id, kind, from.folder);
        if (!problem.empty()) {
            say(mod, std::string("the new creature ").append(kind.key).append(" is left out: ").append(problem));
        }
    }
}

// Its files get their places in place_new_creatures
void keep_new_creatures(std::size_t mod, int area, const std::vector<port::area::MadeType> &made) {
    for (const auto &[key, number, from_area, from, script] : made) {
        loaded().creatures_there.push_back({key, area, number, from_area, from});
        mix_in("creature " + key + " " + std::to_string(area) + " " + std::to_string(number));
        if (!script.empty()) { // (a script of the mod that has the kind, which may be another)
            const std::string owner = key.substr(0, key.find('/'));
            const auto of = std::ranges::find(loaded().mods, owner, &Mod::id);
            keep_behaviours(of != loaded().mods.end() ? static_cast<std::size_t>(of - loaded().mods.begin()) : mod, area,
                            {{std::string(kCreatureTypes), number, script}});
        }
    }
}

void name_things(std::size_t mod, int area, const std::vector<port::area::Placed> &placed) {
    constexpr std::array<std::pair<std::string_view, PortThingKind>, PORT_THING_KINDS> kPlaced = {
        {{"creatures", PORT_THING_CREATURE}, {"objects", PORT_THING_OBJECT}, {"items", PORT_THING_ITEM}}};
    for (const auto &[list, number, id] : placed) {
        const auto *kind = std::ranges::find(kPlaced, list, &std::pair<std::string_view, PortThingKind>::first);
        if (kind != kPlaced.end()) {
            name_thing(kind->second, area, number, loaded().mods[mod].id, id);
        }
    }
}

void apply_new_items(std::size_t mod, const port::area::Changed &changed) {
    for (const auto &[list, from, to] : changed.copied) {
        if (list != kItemTypes) {
            continue;
        }
        new_items().copy(from, to);
        if (const auto *magics = new_magic().given_by(from)) {
            new_magic().teach(to, *magics);
        }
        if (const auto held = loaded().held.find(from); held != loaded().held.end()) {
            loaded().held[to] = held->second;
        }
        if (const auto weapon = loaded().weapons.find(from); weapon != loaded().weapons.end()) {
            loaded().weapons.try_emplace(to, weapon->second);
        }
    }
    for (const auto &[item, is_icon, number] : changed.picked) {
        const int most = is_icon ? port_disc_member_count(kItemPictures) - 1 : PORT_ITEMS_ROOM - 1;
        if (NewItem *made = new_items().find(item); made != nullptr && number <= most) {
            (is_icon ? made->icon : made->model) = number;
            mix_in((is_icon ? "icon " : "model ") + made->key + " " + std::to_string(number));
        } else {
            say(mod, std::string(port_item_key(item)) + ": there is no " + (is_icon ? "icon " : "model ") + std::to_string(number));
        }
    }
}

void apply_new_magic(std::size_t mod, const port::area::Changed &changed) {
    for (const auto &[magic, colour] : changed.tinted) {
        NewMagic *made = new_magic().find(magic);
        const auto tint = colour_from(colour);
        if (made != nullptr && tint) {
            made->tint = tint;
        } else {
            say(mod, std::string("magic: \"tint\" is a colour as \"#40c0ff\", not ").append(colour));
        }
    }
    for (const auto &[magic, glows] : changed.glowing) {
        if (NewMagic *made = new_magic().find(magic); made != nullptr) {
            made->glows = glows;
        }
    }
    for (const auto &[list, from, to] : changed.copied) {
        if (list == kMagic) {
            new_magic().copy(from, to);
        }
    }
}

void take_light(std::size_t mod, int area, const std::string &start, std::string_view json) {
    auto [light, problems] = read_area_light(json);
    for (const std::string &problem : problems) {
        say(mod, start + problem);
    }
    if (light) {
        loaded().lights.insert_or_assign(area, std::move(*light));
    }
}

// A map of a mod's to be put in an area: a folder in the mod with the files of one
constexpr std::array<const char *, 4> kPieceFiles = {"blocks.bin", "drawn.bin", "walked.bin", "pictures.bin"};
constexpr std::array<int, 4> kMapParts = {1, 4, 5, 6}; // the same as an area's files: area*10 and so many

std::optional<fs::path> piece_folder(std::size_t mod, std::string_view piece) {
    const fs::path path(piece);
    const bool is_inside = !piece.empty() && path.is_relative() && std::ranges::none_of(path, [](const fs::path &part) { return part == ".."; });
    return is_inside ? std::optional(loaded().mods[mod].folder / path) : std::nullopt;
}

std::optional<port::area::Area> open_piece(std::size_t mod, std::string_view piece) {
    const auto folder = piece_folder(mod, piece);
    auto blocks = folder ? read_file(*folder / kPieceFiles[0], kMostMemberBytes) : std::nullopt;
    return blocks ? port::area::Area::open(std::move(*blocks), port::area::empty_tables(), {}) : std::nullopt;
}

// `number`: the area, -1 the shared lists
void apply_list_changes(std::size_t mod, const fs::path &path, int number, Owners &owners) {
    using port::area::File;
    constexpr std::uintmax_t kMostBytes = 16u << 20;
    const NamedArea *named = new_areas().find(number);
    const std::string name = named != nullptr ? named->key : path.filename().string();
    const auto json = read_file(path, kMostBytes);
    auto area = open_area(port_disc_read_member, number);
    auto disc = open_area(port_disc_read_original, number);
    if (!disc) {
        disc = area; // (an area of the mods' own: as it was made)
    }
    if (!json || !area) {
        say(mod, name + " is left out: " + (json ? "there is no such area" : "it cannot be read"));
        return;
    }
    const auto before = *area;
    const auto changed = port::area::apply_changes(
        *area, {*disc, [](int other) { return open_area(port_disc_read_original, other); }, [mod](std::string_view piece) { return open_piece(mod, piece); }},
        new_kinds_for(mod, number),
        {reinterpret_cast<const char *>(json->data()), json->size()});
    if (!changed.read) {
        say(mod, name + ": it is not a file of changes");
    }
    const std::string start = name + ": ";
    for (const std::string &problem : changed.problems) {
        say(mod, start + problem);
    }
    if (area->bytes(File::blocks) != before.bytes(File::blocks)) {
        auto &reshaped = loaded().reshaped.try_emplace(number, before.bytes(File::blocks), std::vector<std::pair<std::size_t, port::area::Brought>>()).first->second;
        for (const port::area::Brought &one : changed.brought) {
            reshaped.brought.emplace_back(mod, one);
        }
    }
    port_areas_switch_off(number, changed.events_off);
    if (changed.events_off != 0) { // (an exact state is of a game that ran without them)
        mix_in("events_off " + std::to_string(number) + " " + std::to_string(changed.events_off));
    }
    if (number >= 0) {
        take_light(mod, number, start, {reinterpret_cast<const char *>(json->data()), json->size()});
    }
    keep_behaviours(mod, number, changed.behaviours);
    keep_new_creatures(mod, number, changed.made_types);
    name_things(mod, number, changed.placed);
    for (const auto &one : changed.borrowed) {
        borrow_creature(mod, number, one, owners);
    }
    apply_new_items(mod, changed); // (before what gives them texts of their own)
    apply_new_magic(mod, changed);
    apply_names(mod, changed.texts);
    apply_rings(mod, changed.rings);
    for (const auto &[item, model] : changed.held) {
        loaded().held[item] = model;
    }
    for (const File file : {File::blocks, File::tables, File::shared}) {
        if (area->bytes(file) != before.bytes(file)) {
            const std::string problem = put_on_disc(kAreaArchive, port::area::member_of(file, number), area->bytes(file), true);
            loaded().maps_changed |= file == File::tables;
            if (!problem.empty()) {
                say(mod, std::string(start).append("it is left out: ").append(problem));
            }
        }
    }
}

// ---- Areas the disc does not have -----------------------------------------------------------------------------------

std::vector<std::uint8_t> read_bytes(ReadMember read, int member) {
    std::size_t size = 0;
    const std::unique_ptr<unsigned char, Freed> bytes(read(kAreaArchive, member, &size));
    return {bytes.get(), bytes.get() + size};
}

// Areas with a name, before any list is changed, so that a mod can name those of another
void give_area_numbers(std::size_t mod) {
    for (const fs::path &folder : area_folders(loaded().mods[mod])) {
        const std::string name = folder.filename().string();
        const std::string problem = new_areas().add(loaded().mods[mod].id, name);
        if (!problem.empty()) {
            say(mod, std::string("areas/").append(name).append(" is left out: ").append(problem));
        }
    }
}

// The number of the area in areas/sunken_hall/, -1: it has none
int area_in(std::size_t mod, const fs::path &folder) {
    const std::string name = folder.filename().string();
    return is_key(name) ? new_areas().number_of(loaded().mods[mod].id, name) : -1;
}

// What may be in areas/sunken_hall/, by what is added to area*10 for its place in the archive
struct AreaFile {
    const char *name;
    int part;
    bool has_checksum;
};
constexpr std::array<AreaFile, 7> kAreaFiles = {{{"title.bin", 0, false}, {"blocks.bin", 1, true}, {"drawn.bin", 4, true},
                                                 {"walked.bin", 5, true}, {"pictures.bin", 6, true}, {"sounds.bin", 7, true},
                                                 {"music.bin", 8, true}}};

// For an area whose map is all blocks and pieces its area.json puts there
void put_empty_map(std::size_t mod, int number, Owners &owners) {
    const auto files = port::area::empty_map();
    for (std::size_t i = 0; i < files.size(); i++) {
        const int member = number * 10 + kMapParts[i];
        std::string problem = make_room(kAreaArchive, member);
        if (problem.empty()) {
            problem = put_on_disc(kAreaArchive, member, files[i], true);
        }
        if (!problem.empty()) {
            say(mod, new_areas().find(number)->key + " has no map: " + problem);
            return;
        }
        owners.push_back({kAreaArchive, member, mod});
    }
}

void put_area_files(std::size_t mod, Owners &owners) {
    for (const fs::path &folder : area_folders(loaded().mods[mod])) {
        const int number = area_in(mod, folder);
        std::error_code error;
        if (number >= 0 && std::ranges::none_of(kPieceFiles, [&](const char *file) { return fs::exists(folder / file, error); })) {
            put_empty_map(mod, number, owners);
        }
        for (const auto &[name, part, has_checksum] : kAreaFiles) {
            if (number < 0 || !fs::exists(folder / name, error)) {
                continue;
            }
            const int member = number * 10 + part;
            const auto bytes = read_file(folder / name, kMostMemberBytes);
            std::string problem = bytes ? make_room(kAreaArchive, member) : "it cannot be read";
            if (bytes && problem.empty()) {
                problem = put_on_disc(kAreaArchive, member, *bytes, has_checksum);
            }
            if (problem.empty()) {
                owners.push_back({kAreaArchive, member, mod});
            } else {
                say(mod, new_areas().find(number)->key + ": " + name + " is left out: " + problem);
            }
        }
    }
}

fs::path list_changes_of(const Mod &mod, int area) {
    if (const NamedArea *named = new_areas().find(area)) {
        return mod.folder / "areas" / named->key.substr(named->key.find('/') + 1) / "area.json";
    }
    std::array<char, 16> name{};
    std::snprintf(name.data(), name.size(), "%03d.json", area);
    return mod.folder / "maps" / name.data();
}

// Everything an area has besides the map the mod brings, but what the mod has files of its own for. What is wrong, "" nothing.
std::string complete_area(int area, const port::area::NewArea &wanted) {
    using namespace port::area;
    // An area whose code only moves its creatures: a new one runs it, and has scripts for what happens in it
    constexpr int kPlainArea = 5;
    constexpr int kTitle = 0, kCode = 2, kLists = 3, kSounds = 7, kMusic = 8;
    const std::pair<int, std::vector<std::uint8_t>> parts[] = {
        {kTitle, empty_title()},
        {kCode, read_bytes(port_disc_read_original, kPlainArea * 10 + kCode)},
        {kLists, empty_tables()},
        {kSounds, read_bytes(port_disc_read_original, wanted.sounds * 10 + kSounds)},
        {kMusic, read_bytes(port_disc_read_original, wanted.music * 10 + kMusic)},
    };
    for (const auto &[part, bytes] : parts) {
        const int member = area * 10 + part;
        if (part != kCode && !read_bytes(port_disc_read_member, member).empty()) {
            continue;
        }
        if (bytes.empty()) {
            return "there is no area whose sounds or music it asks for";
        }
        if (std::string problem = put_on_disc(kAreaArchive, member, bytes, part != kTitle); !problem.empty()) {
            return problem;
        }
    }
    return "";
}

void add_area(std::size_t mod, int number) {
    using namespace port::area;
    constexpr int kBlocks = 1, kDrawn = 4, kWalked = 5, kPictures = 6;
    const auto part = [number](int file) { return read_bytes(port_disc_read_member, number * 10 + file); };
    const std::vector<std::uint8_t> blocks = part(kBlocks), drawn = part(kDrawn), walked = part(kWalked);
    const bool is_named = new_areas().find(number) != nullptr;
    const std::string start = "area " + area_in_words(number) + " is left out: ";
    std::string problem = number > kMostNewArea && !is_named ? "a new area's number is " + std::to_string(kMostNewArea) + " at most"
                          : part(kPictures).empty() ? "it has no pictures"
                                                    : map_problem({blocks, drawn, walked});
    if (!problem.empty()) {
        say(mod, start + problem);
        return;
    }
    const auto json = read_file(list_changes_of(loaded().mods[mod], number), kMostMemberBytes);
    std::vector<std::string> problems;
    const NewArea wanted = read_new_area(
        json ? std::string_view(reinterpret_cast<const char *>(json->data()), json->size()) : std::string_view(), problems);
    for (const std::string &one : problems) {
        say(mod, one);
    }
    if (!wanted.name.empty() && is_named) {
        if (problem = new_areas().set_title(number, wanted.name); !problem.empty()) {
            say(mod, "new_area: \"name\": " + problem);
        }
    }
    if (is_named) {
        st_names_add_area(number, new_areas().find(number)->title.c_str());
        mix_in("area " + new_areas().find(number)->key);
        port_disc_make_archive(creature_archive(number).c_str());
    }
    problem = complete_area(number, wanted);
    if (!problem.empty()) {
        say(mod, start + problem);
        return;
    }
    PortAddedArea added{number, wanted.light, wanted.start ? 1 : 0, {}, wanted.start ? wanted.start->heading : 0};
    if (wanted.start) {
        std::ranges::copy(wanted.start->feet, std::begin(added.start));
    }
    port_areas_add(&added);
    port_log("[mods]   area %d is new%s%s\n", number, is_named ? ": " : "", port_area_key(number));
}

// Those with a map of a mod's where the disc has none
void add_areas(const Owners &owners) {
    constexpr int kDrawn = 4, kFilesEach = 10;
    for (const auto &[archive, member, mod] : owners) {
        if (archive == kAreaArchive && member % kFilesEach == kDrawn && member / kFilesEach < PORT_AREAS_ROOM &&
            read_bytes(port_disc_read_original, member).empty()) {
            add_area(mod, member / kFilesEach);
        }
    }
}

void take_new_game(std::size_t mod) {
    constexpr std::uintmax_t kMostBytes = 1u << 20;
    const Mod &from = loaded().mods[mod];
    const fs::path path = from.folder / "new_game.json";
    std::error_code error;
    if (!fs::exists(path, error)) {
        return;
    }
    const auto json = read_file(path, kMostBytes);
    const std::string &id = from.id;
    auto [game, problems] = read_new_game(json ? std::string_view(reinterpret_cast<const char *>(json->data()), json->size()) : "",
                                          {[&id](std::string_view name) {
                                               const int area = new_areas().number_of(id, name);
                                               return area >= 0 && port_areas_has(area) != 0 ? area : -1;
                                           },
                                           [&id](std::string_view name) { return new_items().number_of(id, name); },
                                           [&id](std::string_view name) { return new_magic().number_of(id, name); },
                                           [](int area) -> std::optional<StartPlace> {
                                               const PortAddedArea *added = port_areas_added(area);
                                               if (added == nullptr || added->has_start == 0) {
                                                   return std::nullopt;
                                               }
                                               return StartPlace{{added->start[0], added->start[1], added->start[2]}, added->heading};
                                           }});
    for (const std::string &problem : problems) {
        say(mod, "new_game.json: " + problem);
    }
    if (!game) {
        return;
    }
    if (loaded().new_game) {
        port_log("[mods] the game begins as %s has it, not as a mod before it does\n", id.c_str());
    }
    loaded().new_game = std::move(game);
    loaded().new_game->told.items = loaded().new_game->items.data();
}

// The title's picture as the PlayStation has it; empty when the file is none
std::vector<std::uint16_t> title_picture(std::size_t mod, const std::string &name) {
    const auto file = port::mods::is_path_within(name) ? read_file(loaded().mods[mod].folder / fs::path(std::u8string(name.begin(), name.end())), verdot::kMostPictureBytes)
                                                       : std::nullopt;
    std::string problem = "there is no such file";
    const auto picture = file ? verdot::read_png(std::as_bytes(std::span(*file)), problem) : std::nullopt;
    if (!picture) {
        say(mod, "title.json: " + name + ": " + problem);
        return {};
    }
    return verdot::in_15_bits(verdot::for_screen(*picture, PORT_TITLE_WIDTH, PORT_TITLE_HEIGHT));
}

void take_title(std::size_t mod) {
    constexpr std::uintmax_t kMostBytes = 1u << 20;
    const Mod &from = loaded().mods[mod];
    std::error_code error;
    if (!fs::exists(from.folder / "title.json", error)) {
        return;
    }
    const auto json = read_file(from.folder / "title.json", kMostBytes);
    const auto [read, problems] = verdot::read_title(json ? std::string_view(reinterpret_cast<const char *>(json->data()), json->size()) : "");
    for (const std::string &problem : problems) {
        say(mod, "title.json: " + problem);
    }
    if (!read) {
        return;
    }
    auto &title = loaded().title;
    if (!title.mod.empty()) {
        port_log("[mods] the title is as %s has it, not as %s does\n", from.id.c_str(), title.mod.c_str());
    }
    title = {from.id, read->music.empty() ? "" : from.id + "/" + read->music, {}, {}};
    if (!read->picture.empty()) {
        title.picture = title_picture(mod, read->picture);
    }
    title.told = {title.picture.empty() ? nullptr : title.picture.data(), title.music.empty() ? nullptr : title.music.c_str(), read->loudness,
                  read->skips_logos ? 1 : 0, read->skips_opening ? 1 : 0, read->skips_ending ? 1 : 0};
}

// Several mods' changes to one area are all made: the later mod's where they are of the same field
void apply_lists(std::size_t mod, Owners &owners) {
    const fs::path &folder = loaded().mods[mod].folder;
    std::error_code error;
    if (fs::exists(folder / "shared.json", error)) {
        apply_list_changes(mod, folder / "shared.json", -1, owners);
    }
    for (int number = 0; number < port::area::kAreas; number++) {
        if (const fs::path path = list_changes_of(loaded().mods[mod], number); fs::exists(path, error)) {
            apply_list_changes(mod, path, number, owners);
        }
    }
    for (const fs::path &area : area_folders(loaded().mods[mod])) {
        if (const int number = area_in(mod, area); port_areas_has(number) != 0 && fs::exists(area / "area.json", error)) {
            apply_list_changes(mod, area / "area.json", number, owners);
        }
    }
}

void apply_file(std::size_t mod, const MemberFile &file, Owners &owners) {
    const std::string what = file.archive + " " + std::to_string(file.member);
    std::string problem;
    const std::vector<std::uint8_t> data = contents(file, problem);
    if (problem.empty()) {
        problem = make_room(file.archive, file.member);
    }
    if (problem.empty()) {
        problem = put_on_disc(file.archive, file.member, data, true);
    }
    if (!problem.empty()) {
        say(mod, what + " is left out: " + problem);
        return;
    }
    const auto before = owner_of(owners, file.archive, file.member);
    if (before == owners.end()) {
        owners.push_back({file.archive, file.member, mod});
        return;
    }
    port_log("[mods]   %s is used, not the one from %s\n", what.c_str(), loaded().mods[before->mod].id.c_str());
    loaded().replaced_by[before->mod] = loaded().mods[mod].name;
    before->mod = mod;
}

// The files of a mod, over those of the mods before it
void apply_files(std::size_t mod, Owners &owners) {
    std::vector<std::string> problems;
    const std::vector<MemberFile> files = member_files(loaded().mods[mod], problems);
    for (const std::string &problem : problems) {
        say(mod, problem);
    }
    for (const MemberFile &file : files) {
        apply_file(mod, file, owners);
    }
}

void keep_weapons(std::size_t mod) {
    std::error_code error;
    for (const auto &entry : fs::directory_iterator(loaded().mods[mod].folder / "held", error)) {
        const fs::path &path = entry.path();
        const std::string item = path.stem().string();
        int number = 0;
        const auto [end, wrong] = std::from_chars(item.data(), item.data() + item.size(), number);
        if (path.extension() != ".bin" || wrong != std::errc() || end != item.data() + item.size()) {
            continue;
        }
        auto model = read_file(path, kMostMemberBytes);
        auto picture = read_file(fs::path(path).replace_extension(".tim"), kMostMemberBytes);
        if (!model || !picture) {
            say(mod, "held/" + item + " is left out: its .bin or .tim cannot be read");
            continue;
        }
        loaded().weapons.insert_or_assign(number, Weapon{mod, std::move(*model), std::move(*picture)});
    }
}

// A model with its picture, as numbers after the disc's; what is wrong, "" nothing
std::string add_item_model(std::size_t mod, NewItem &item, const fs::path &folder, Owners &owners) {
    constexpr int kFilesEach = 2;
    const auto model = read_file(folder / "model.bin", kMostMemberBytes);
    const auto picture = read_file(folder / "model.tim", kMostMemberBytes);
    if (!model || !picture) {
        return "it needs both model.bin and model.tim";
    }
    const int number = std::max(kDiscItemModels, (port_disc_member_count(kItemModels) + 1) / kFilesEach);
    if (number >= PORT_ITEMS_ROOM) {
        return "there is no room for another model";
    }
    std::string problem = make_room(kItemModels, number * kFilesEach);
    if (problem.empty()) {
        problem = put_on_disc(kItemModels, number * kFilesEach, *model, true);
    }
    if (problem.empty()) {
        problem = put_on_disc(kItemModels, number * kFilesEach + 1, *picture, true);
    }
    if (problem.empty()) {
        owners.push_back({kItemModels, number * kFilesEach, mod});
        owners.push_back({kItemModels, number * kFilesEach + 1, mod});
        item.model = number;
    }
    return problem;
}

// Which of the menus shows it, by how much is added to an item's number in the archive
struct Icon {
    const char *file;
    int added;
};
constexpr std::array<Icon, 4> kIcons = {{{"icon.tim", 0}, {"icon_wide.tim", 200}, {"icon_small.tim", 400}, {"icon_large.tim", 600}}};

// Those it has no file for are its like's; what is wrong, "" nothing
std::string add_item_icons(NewItem &item, int number, const fs::path &folder) {
    // The game adds 200, 400 and 600 to a number. The disc has 0 to 810, so numbers of 800 each follow.
    constexpr int kFirst = 811, kTogether = 200, kApart = 800;
    const int given = loaded().icons_given++;
    const int icon = kFirst + given / kTogether * kApart + given % kTogether;
    std::size_t size = 0;
    const auto shared = open_area(port_disc_read_member, -1);
    const auto &types = *port::area::find_list(kItemTypes);
    const int own = shared ? static_cast<int>(shared->get(types, item.like, *port::area::find_field(types, "icon"))) : 0;
    for (const auto &[file, added] : kIcons) {
        auto picture = read_file(folder / file, kMostMemberBytes);
        if (picture && added == 400) {
            new_items().set_use_picture(number, *picture);
        }
        if (!picture) {
            const std::unique_ptr<unsigned char, Freed> bytes(port_disc_read_member(kItemPictures, own + added, &size));
            picture.emplace(bytes.get(), bytes.get() + size);
        }
        std::string problem = make_room(kItemPictures, icon + added);
        if (problem.empty()) {
            problem = put_on_disc(kItemPictures, icon + added, *picture, true);
        }
        if (!problem.empty()) {
            return problem;
        }
    }
    item.icon = icon;
    return "";
}

// items/moon_blade/: its model, its pictures in the menus and what the hand holds, each only if it is there
void add_item_files(std::size_t mod, Owners &owners) {
    std::error_code error;
    for (const auto &entry : fs::directory_iterator(loaded().mods[mod].folder / "items", error)) {
        const std::string key = entry.path().filename().string();
        const int number = new_items().number_of(loaded().mods[mod].id, key);
        NewItem *item = new_items().find(number);
        const auto has = [&entry, &error](const char *file) { return fs::exists(entry.path() / file, error); };
        if (item == nullptr) {
            say(mod, "items/" + key + " is left out: shared.json has no new item of that name");
            continue;
        }
        std::string problem;
        if (has("model.bin")) {
            problem = add_item_model(mod, *item, entry.path(), owners);
        }
        if (problem.empty() && std::ranges::any_of(kIcons, [&has](const Icon &icon) { return has(icon.file); })) {
            problem = add_item_icons(*item, number, entry.path());
        }
        if (problem.empty() && has("held.bin")) {
            auto model = read_file(entry.path() / "held.bin", kMostMemberBytes);
            auto picture = read_file(entry.path() / "held.tim", kMostMemberBytes);
            if (model && picture) {
                loaded().weapons.insert_or_assign(number, Weapon{mod, std::move(*model), std::move(*picture)});
            } else {
                problem = "it needs both held.bin and held.tim";
            }
        }
        if (auto picture = has("slot.tim") ? read_file(entry.path() / "slot.tim", kMostMemberBytes) : std::nullopt) {
            loaded().slot_pictures[number] = std::move(*picture);
        }
        if (!problem.empty()) {
            say(mod, std::string("items/").append(key).append(": ").append(problem));
        }
    }
}

// What flies, of the mod's own: two files, a model and its picture
void take_shot(std::size_t mod, const fs::path &folder, NewMagic &magic) {
    std::error_code error;
    if (!fs::exists(folder / "shot.bin", error)) {
        return;
    }
    auto model = read_file(folder / "shot.bin", kMostMemberBytes), picture = read_file(folder / "shot.tim", kMostMemberBytes);
    if (model && picture) {
        magic.shot = {std::move(*model), std::move(*picture)};
    } else {
        say(mod, magic.key + ": shot.bin is left out: it or shot.tim cannot be read");
    }
}

// magic/frost/: each file only if it is there. They get their places in place_magic.
void add_magic_files(std::size_t mod) {
    constexpr std::array<std::pair<const char *, PortMagicFile>, 5> kFiles = {{{"model.bin", PORT_MAGIC_MODEL},
                                                                               {"model.tim", PORT_MAGIC_PICTURES},
                                                                               {"sounds.bin", PORT_MAGIC_SOUNDS},
                                                                               {"words.tim", PORT_MAGIC_WORDS},
                                                                               {"icon.tim", PORT_MAGIC_ICON}}};
    std::error_code error;
    for (const auto &entry : fs::directory_iterator(loaded().mods[mod].folder / "magic", error)) {
        const std::string key = entry.path().filename().string();
        const int number = new_magic().number_of(loaded().mods[mod].id, key);
        if (new_magic().find(number) == nullptr) {
            say(mod, "magic/" + key + " is left out: shared.json has no new magic of that name");
            continue;
        }
        take_shot(mod, entry.path(), *new_magic().find(number));
        for (const auto &[name, file] : kFiles) {
            if (!fs::exists(entry.path() / name, error)) {
                continue;
            }
            auto bytes = read_file(entry.path() / name, kMostMemberBytes);
            const std::string problem = bytes ? new_magic().set_file(number, file, std::move(*bytes)) : "it cannot be read";
            if (!problem.empty()) {
                say(mod, std::string("magic/").append(key).append("/").append(name).append(" is left out: ").append(problem));
            }
        }
    }
}

// The page's words are a picture on the disc. All its colours made the see-through one, for a text to be drawn there
void clear_picture(std::vector<std::uint8_t> &tim) {
    constexpr std::size_t kColoursAt = 20, kColoursBytes = 32; // (4 bits a pixel)
    if (tim.size() >= kColoursAt + kColoursBytes) {
        std::fill_n(tim.begin() + kColoursAt, kColoursBytes, std::uint8_t{0});
    }
}

// The words and pictures of the equip info page, for an item that has any of its own; what is wrong, "" nothing
std::string add_equip_pictures(NewItem &item, int number, int category) {
    constexpr const char *kArchive = kMenuPictures;
    constexpr int kFilesEach = 3, kWide = 200;
    // What the game adds to an item's number, by its category (menu_equip_info_run, equip_load_slot_picture)
    constexpr std::array<int, 11> kFirsts = {2, 3, 4, 5, 7, 9, 1, 6, 8, 1, 3};
    constexpr int kUsable = 10;
    const auto slot = loaded().slot_pictures.find(number);
    const bool has_words = !item.codes[PORT_ITEM_DESCRIPTION][PORT_ITEM_FONT_WIDE].empty();
    if (!has_words && !item.icon && slot == loaded().slot_pictures.end()) {
        return "";
    }
    const auto read = [](const char *archive, int member) {
        std::size_t size = 0;
        const std::unique_ptr<unsigned char, Freed> bytes(port_disc_read_member(archive, member, &size));
        return std::vector<std::uint8_t>(bytes.get(), bytes.get() + size);
    };
    const int first = category >= 0 && category < static_cast<int>(kFirsts.size()) ? kFirsts[static_cast<std::size_t>(category)] : kUsable;
    const int from = (item.like + first) * kFilesEach;
    std::array<std::vector<std::uint8_t>, kFilesEach> files = {read(kArchive, from), read(kArchive, from + 1), read(kArchive, from + 2)};
    if (has_words) {
        clear_picture(files[0]);
    }
    if (item.icon) {
        files[1] = read(kItemPictures, *item.icon + kWide);
    }
    if (slot != loaded().slot_pictures.end()) {
        files[2] = slot->second;
    }
    const int at = (port_disc_member_count(kArchive) + kFilesEach - 1) / kFilesEach;
    std::string problem = make_room(kArchive, at * kFilesEach);
    for (int file = 0; file < kFilesEach && problem.empty(); file++) {
        problem = put_on_disc(kArchive, at * kFilesEach + file, files[static_cast<std::size_t>(file)], true);
    }
    if (problem.empty()) {
        item.equip_picture = at;
    }
    return problem;
}

// Once every mod has had its say
void finish_items() {
    if (new_items().all().empty()) {
        return;
    }
    const auto shared = open_area(port_disc_read_member, -1);
    const auto &types = *port::area::find_list(kItemTypes);
    for (int number = PORT_ITEMS_FIRST; number < new_items().limit(); number++) {
        NewItem &item = *new_items().find(number);
        port_log("[mods] item %d is %s\n", number, item.key.c_str());
        st_names_add_item(item.like, item.texts[PORT_ITEM_NAME].c_str(), item.texts[PORT_ITEM_DESCRIPTION].c_str(),
                          item.spells ? static_cast<int>(*item.spells) : -1);
        if (shared && number < shared->count(types)) {
            item.durability = static_cast<int>(shared->get(types, number, *port::area::find_field(types, "durability")));
            const int category = static_cast<int>(shared->get(types, number, *port::area::find_field(types, "category")));
            if (const std::string problem = add_equip_pictures(item, number, category); !problem.empty()) {
                port_log("[mods]   %s has its like's pictures on the equip info page: %s\n", item.key.c_str(), problem.c_str());
            }
        }
    }
}

std::vector<std::uint8_t> read_member(std::string_view archive, int member) {
    std::size_t size = 0;
    const std::unique_ptr<unsigned char, Freed> bytes(port_disc_read_member(std::string(archive).c_str(), member, &size));
    return {bytes.get(), bytes.get() + size};
}

// The file one of them has of its own: a mod's, its like's in another colour, or a picture without the words the text stands
// for; empty: it is its like's
std::vector<std::uint8_t> magic_file(const NewMagic &magic, PortMagicFile file) {
    const bool is_words = file == PORT_MAGIC_WORDS;
    const bool has_words = is_words && !magic.codes[PORT_ITEM_DESCRIPTION][PORT_ITEM_FONT_WIDE].empty();
    const bool is_tinted = magic.tint && (file == PORT_MAGIC_PICTURES || file == PORT_MAGIC_ICON);
    std::vector<std::uint8_t> bytes = magic.files[file];
    if (bytes.empty() && (has_words || is_tinted)) {
        bytes = read_member(is_words || file == PORT_MAGIC_ICON ? kMenuPictures : kAreaArchive, port_magic_file(magic.like, file));
        if (has_words) {
            clear_picture(bytes);
        }
    }
    if (is_tinted) {
        tint_pictures(bytes, *magic.tint);
    }
    return bytes;
}

// Its models with the changes the mod asks for; empty: they are its like's
std::vector<std::uint8_t> magic_models(const NewMagic &magic, AddedTextures &textures) {
    std::vector<std::uint8_t> models = magic.files[PORT_MAGIC_MODEL];
    const bool glows = magic.glows.value_or(true);
    if (magic.shot.model.empty() && glows) {
        return models;
    }
    if (models.empty()) {
        models = read_member(kAreaArchive, port_magic_file(magic.like, PORT_MAGIC_MODEL));
    }
    if (!glows) {
        models = without_glow(models, magic.like);
    }
    if (magic.shot.model.empty()) {
        return models;
    }
    std::vector<std::uint8_t> shot = magic.shot.model;
    std::string problem = textures.add(shot, magic.shot.picture);
    std::vector<std::uint8_t> with = problem.empty() ? with_shot(models, magic.like, shot) : std::vector<std::uint8_t>();
    if (problem.empty() && with.empty()) {
        problem = "it is not a model";
    }
    if (with.size() > kMagicRoom) {
        problem = "with the magic's other models it takes " + std::to_string(with.size()) + " bytes, and there is room for " + std::to_string(kMagicRoom);
    }
    if (!problem.empty()) {
        port_log("[mods]   shot.bin is left out: %s\n", problem.c_str());
        return models;
    }
    return with;
}

// Once every mod has had its say: their files, after all others of the archives
void place_magic(AddedTextures &textures) {
    constexpr int kFirst = PORT_AREAS_ROOM * 10; // (an area's are at ten times its number)
    for (int number = PORT_MAGIC_FIRST; number < new_magic().limit(); number++) {
        NewMagic &magic = *new_magic().find(number);
        port_log("[mods] magic %d is %s\n", number, magic.key.c_str());
        st_names_add_spell(magic.like, magic.texts[PORT_ITEM_NAME].c_str());
        for (int which = 0; which < PORT_MAGIC_FILES; which++) {
            const auto file = static_cast<PortMagicFile>(which);
            const std::vector<std::uint8_t> bytes = file == PORT_MAGIC_MODEL ? magic_models(magic, textures) : magic_file(magic, file);
            if (bytes.empty()) {
                continue;
            }
            const char *archive = file == PORT_MAGIC_WORDS || file == PORT_MAGIC_ICON ? kMenuPictures : kAreaArchive;
            const int at = std::max(port_disc_member_count(archive), archive == kAreaArchive ? kFirst : 0);
            std::string problem = make_room(archive, at);
            if (problem.empty()) {
                problem = put_on_disc(archive, at, bytes, true);
            }
            if (problem.empty()) {
                magic.members[static_cast<std::size_t>(which)] = at;
            } else {
                port_log("[mods]   it has its like's: %s\n", problem.c_str());
            }
        }
    }
}

// Those whose picture cannot be placed are left out
void place_weapons(AddedTextures &textures) {
    auto &weapons = loaded().weapons;
    for (auto one = weapons.begin(); one != weapons.end();) {
        auto &[item, weapon] = *one;
        const std::string problem = textures.add(weapon.model, weapon.picture);
        if (!problem.empty()) {
            say(weapon.mod, "held/" + std::to_string(item) + " is left out: " + problem);
            one = weapons.erase(one);
            continue;
        }
        std::uint64_t &all = loaded().fingerprint;
        all = hash_of(weapon.model, hash_of(weapon.picture, all + static_cast<std::uint64_t>(item)));
        ++one;
    }
}

// Which member after a model its picture is in, by how many files its archive has for each model
struct ModelFiles {
    std::string_view archive; // how its name begins
    int each, picture;
};
// (an object has no picture of its own on the disc; the game does not read its third file)
constexpr std::array<ModelFiles, 3> kModelFiles = {{{"COM/ITEM.T", 2, 1}, {"COM/MO.T", 3, 2}, {"CHR", 5, 1}}};

// Puts a model's `picture` in memory of the port's, with the model pointed at it. What is wrong, "" nothing
std::string place_picture(AddedTextures &textures, const std::string &archive, const ModelFiles &files, int number,
                          std::span<const std::uint8_t> picture) {
    const int member = number * files.each;
    std::vector<std::uint8_t> model = read_member(archive, member);
    std::string problem = textures.add(model, picture);
    if (problem.empty()) {
        problem = put_on_disc(archive, member, model, true);
    }
    if (problem.empty()) {
        const std::array<std::uint8_t, 4> none{}; // (a picture file of no pictures: the game reads one for every item)
        problem = put_on_disc(archive, member + files.picture, none, true);
    }
    if (problem.empty() && archive == kItemModels) {
        new_items().keep_picture(number);
    }
    return problem;
}

// An area has places for the pictures of 16 kinds of item, and some areas of the disc's have that many. Where a mod
// changes a map, the disc's items get what room is left in the port's memory, so that any of them can be put anywhere.
void place_disc_items(AddedTextures &textures, const Owners &owners) {
    if (!loaded().maps_changed && std::ranges::none_of(owners, [](const Owner &one) { return one.archive == kAreaArchive; })) {
        return;
    }
    for (int number = 0; number < kDiscItemModels; number++) {
        std::vector<std::uint8_t> picture = read_member(kItemModels, number * kModelFiles[0].each + kModelFiles[0].picture);
        if (!new_items().is_picture_kept(number) && AddedTextures::make_ask(picture)) {
            static_cast<void>(place_picture(textures, kItemModels, kModelFiles[0], number, picture)); // (no room: as on the disc)
        }
    }
}

// The five files of each kind of creature in each area that has it: the mod's own, else those of what it is a copy of, with
// their pictures in the port's memory, as an area's own have no room to spare
void place_new_creatures(AddedTextures &textures) {
    constexpr int kModel = 0, kPictures = 1, kSounds = 2, kSecondModel = 4;
    constexpr std::array<const char *, 5> kNames = {"model.bin", "model.tim", "sounds.bin", nullptr, nullptr};
    using Files = std::array<std::vector<std::uint8_t>, kNames.size()>;
    std::map<std::string, Files> made; // by name: the same in every area
    for (const auto &[key, area, number, from_area, from] : loaded().creatures_there) {
        auto files = made.find(key);
        std::string problem;
        if (files == made.end()) {
            files = made.emplace(key, Files{}).first;
            Files &all = files->second;
            bool has_model = false;
            for (std::size_t file = 0; file < all.size(); file++) {
                const std::string archive = creature_archive(from_area);
                std::size_t size = 0;
                const std::unique_ptr<unsigned char, Freed> bytes(
                    port_disc_read_original(archive.c_str(), from * static_cast<int>(all.size()) + static_cast<int>(file), &size));
                all[file].assign(bytes.get(), bytes.get() + size);
                for (const fs::path &folder : loaded().creatures.find("", key)->folders) {
                    auto own = kNames[file] != nullptr ? read_file(folder / kNames[file], kMostMemberBytes) : std::nullopt;
                    if (own) {
                        all[file] = std::move(*own);
                        has_model |= file == kModel;
                        break;
                    }
                }
            }
            if (has_model) {
                all[kSecondModel].clear(); // (the disc's, of the same bones as its first)
            }
            const std::vector<std::uint8_t> pictures = all[kPictures];
            if (AddedTextures::asks(pictures)) {
                problem = textures.add(all[kModel], pictures);
            } else {
                std::array<std::span<std::uint8_t>, 2> models = {all[kModel], all[kSecondModel]};
                problem = textures.add_creature(models, pictures);
            }
            all[kPictures].assign(4, 0); // (a picture file of no pictures)
            if (!problem.empty()) {
                port_log("[mods]   the creature %s has no picture: %s\n", key.c_str(), problem.c_str());
            }
        }
        const std::string to = creature_archive(area);
        for (std::size_t file = 0; file < files->second.size(); file++) {
            const int member = number * static_cast<int>(kNames.size()) + static_cast<int>(file);
            const std::vector<std::uint8_t> &data = files->second[file];
            problem = data.empty() ? "" : make_room(to, member);
            if (problem.empty() && !data.empty()) {
                problem = put_on_disc(to, member, data, file != kSounds || has_valid_checksum(data));
            }
            if (!problem.empty()) {
                port_log("[mods]   the creature %s is not in area %d: %s\n", key.c_str(), area, problem.c_str());
                break;
            }
        }
    }
}

// ---- Their pages in the creature book ---------------------------------------------------------------------------------

constexpr const char *kBookArchive = "COM/CRT.T";
constexpr int kBookFigures = 400, kBookPageAfter = 200; // (its members: the figures of all; a page's, after that of its cell)

std::vector<std::uint8_t> book_member(int member) {
    std::size_t size = 0;
    const std::unique_ptr<unsigned char, Freed> bytes(port_disc_read_member(kBookArchive, member, &size));
    return {bytes.get(), bytes.get() + size};
}

// The disc's page that a kind of an area has, -1 none
int book_kind_of(int area, int type) {
    const auto &types = *port::area::find_list(kCreatureTypes);
    const auto from = open_area(port_disc_read_original, area);
    const auto kind = from ? from->get(types, type, *port::area::find_field(types, "kind")) : PORT_BOOK_NO_KIND;
    return kind >= 0 && kind < PORT_BOOK_DISC ? static_cast<int>(kind) : -1;
}

BookFigures book_figures(int kind) {
    BookFigures out{};
    const auto all = book_member(kBookFigures);
    const std::size_t at = static_cast<std::size_t>(std::max(kind, 0)) * sizeof(out);
    if (kind >= 0 && at + sizeof(out) <= all.size()) {
        std::memcpy(out.data(), all.data() + at, sizeof(out));
    }
    return out;
}

// book.png of the kind's folder, or of the one it is a copy of; none: `problem`, "" there is no such file
std::optional<verdot::Picture> book_picture(const NewCreature &kind, std::string &problem) {
    for (const fs::path &folder : kind.folders) {
        if (const auto file = read_file(folder / "book.png", verdot::kMostPictureBytes)) {
            return verdot::read_png(std::as_bytes(std::span(*file)), problem);
        }
    }
    return std::nullopt;
}

// Its two members, the one after the other; what is wrong, "" nothing
std::string put_book_pictures(const NewCreature &kind, int like, bool has_text, PortBookPage &out) {
    std::string problem;
    const auto picture = book_picture(kind, problem);
    if (!problem.empty()) {
        return "book.png: " + problem;
    }
    std::vector<std::uint8_t> cell, page;
    if (picture || like < 0) {
        const verdot::Picture shown = picture.value_or(verdot::Picture{1, 1, {0, 0, 0, 0xff}});
        cell = book_cell(verdot::in_15_bits(verdot::resized(shown, kBookCellWidth, kBookCellHeight)));
        page = book_pictures(verdot::in_15_bits(verdot::resized(shown, kBookPictureWidth, kBookPictureHeight)));
    } else {
        cell = book_member(like);
        page = book_member(like + kBookPageAfter);
        page = has_text ? without_text(std::move(page)) : page;
    }
    out.cell = std::max(port_disc_member_count(kBookArchive), kBookFigures + 1);
    out.page = out.cell + 1;
    problem = make_room(kBookArchive, out.cell);
    problem = problem.empty() ? put_on_disc(kBookArchive, out.cell, cell, true) : problem;
    return problem.empty() ? put_on_disc(kBookArchive, out.page, page, true) : problem;
}

// A text in the font of the book; empty: none, or it cannot be shown, which is said
std::vector<std::uint16_t> book_text(const std::string &key, std::size_t longest, const std::string &text) {
    std::string problem;
    NameTable font = name_tables("creatures").front();
    font.longest = longest;
    auto codes = text.empty() ? std::vector<std::uint16_t>() : text_codes(font, text, problem);
    if (!problem.empty()) {
        port_log("[mods]   the creature book has not all of %s: %s\n", key.c_str(), problem.c_str());
    }
    return codes;
}

void add_book_page(const NewCreature &kind, int from_area, int from) {
    constexpr std::size_t kLongestName = 24, kLongestLine = 25, kMostLines = 6;
    const int like = book_kind_of(from_area, from);
    const auto [read, problems] = read_book_page(kind.record, book_figures(like));
    for (const std::string &problem : problems) {
        port_log("[mods]   the creature %s: %s\n", kind.key.c_str(), problem.c_str());
    }
    if (!read || loaded().pages.size() >= PORT_BOOK_ROOM) {
        return;
    }
    if (std::ranges::count(read->text, '\n') >= static_cast<std::ptrdiff_t>(kMostLines)) {
        port_log("[mods]   the creature %s: a page of the book has room for %zu lines\n", kind.key.c_str(), kMostLines);
    }
    Loaded::BookPlace page{kind.key, book_text(kind.key, kLongestName, kind.name), book_text(kind.key, kLongestLine, read->text), {}};
    if (page.name.empty()) {
        page.name = book_text(kind.key, kLongestName, "UNKNOWN");
    }
    std::ranges::copy(read->figures, page.told.figures);
    const std::string problem = put_book_pictures(kind, like, !page.text.empty(), page.told);
    if (!problem.empty()) {
        port_log("[mods]   the creature %s has no page in the book: %s\n", kind.key.c_str(), problem.c_str());
        return;
    }
    const auto slash = kind.key.find('/');
    name_thing(PORT_THING_PAGE, 0, static_cast<int>(loaded().pages.size()), kind.key.substr(0, slash), kind.key.substr(slash + 1));
    loaded().pages.push_back(std::move(page));
}

// Of the kinds that some area has
void make_book_pages() {
    std::set<std::string> done;
    for (const auto &[key, area, number, from_area, from] : loaded().creatures_there) {
        const NewCreature *kind = loaded().creatures.find("", key);
        if (kind != nullptr && done.insert(key).second) {
            add_book_page(*kind, from_area, from);
        }
    }
    for (Loaded::BookPlace &page : loaded().pages) { // (they stay where they are from here on)
        page.told.name = page.name.data();
        page.told.text = page.text.empty() ? nullptr : page.text.data();
    }
}

// ---- Areas whose map is changed -------------------------------------------------------------------------------------

// A map parts are taken from
struct MapSource {
    std::string name; // of the mods' and the disc's together
    port::area::AreaMap map;
    port::area::VideoMemory video;
};

std::optional<MapSource> open_source(std::size_t mod, const port::area::Brought &one) {
    std::array<std::vector<std::uint8_t>, 4> files;
    const auto folder = one.area < 0 ? piece_folder(mod, one.piece) : std::nullopt;
    for (std::size_t i = 0; i < files.size(); i++) {
        files[i] = one.area >= 0 ? read_bytes(port_disc_read_original, one.area * 10 + kMapParts[i])
                   : folder      ? read_file(*folder / kPieceFiles[i], kMostMemberBytes).value_or(std::vector<std::uint8_t>())
                                 : std::vector<std::uint8_t>();
    }
    auto map = port::area::AreaMap::open({files[0], files[1], files[2]});
    if (!map) {
        return std::nullopt;
    }
    MapSource out{one.area >= 0 ? std::to_string(one.area) : loaded().mods[mod].id + "/" + one.piece, std::move(*map), {}};
    out.video.load_images(files[3]);
    return out;
}

// Gives an area the parts of other maps its blocks are of. What is wrong with each that stays out is said once.
void bring_parts(int number, const Loaded::Reshaped &reshaped, port::area::AreaMap &map, port::area::Area &area, AddedTextures &textures) {
    std::map<std::string, std::optional<MapSource>> sources;
    std::map<std::pair<std::string, int>, int> parts; // of a source -> here, -1: it cannot be
    const auto &blocks = *port::area::find_list("blocks");
    for (const auto &[mod, one] : reshaped.brought) {
        const std::string from = one.area >= 0 ? std::to_string(one.area) : std::to_string(mod) + "/" + one.piece;
        const auto [source, is_new] = sources.try_emplace(from);
        if (is_new) {
            source->second = open_source(mod, one);
        }
        const auto [part, is_new_part] = parts.try_emplace({from, one.part}, -1);
        if (is_new_part) {
            std::string problem = "its map cannot be read";
            if (auto &theirs = source->second) {
                problem = textures.add_map(theirs->name, theirs->map.drawn(), theirs->map.drawn_faces(one.part), theirs->video.words());
                part->second = problem.empty() ? map.add_part(theirs->map, one.part) : -1;
                problem = problem.empty() && part->second < 0 ? "the area has no room for more shapes" : problem;
            }
            if (!problem.empty()) {
                say(mod, "area " + area_in_words(number) + ": part " + std::to_string(one.part) + " of " + (one.area >= 0 ? "area " : "") +
                             (one.area >= 0 ? std::to_string(one.area) : one.piece) + " is left out: " + problem);
            }
        }
        if (part->second < 0) {
            area.remove(blocks, one.block);
        } else {
            area.set(blocks, one.block, *port::area::find_field(blocks, "part"), 0, part->second);
        }
    }
}

void reshape(int number, const Loaded::Reshaped &reshaped, AddedTextures &textures) {
    using namespace port::area;
    constexpr int kBlocks = 1, kLists = 3, kDrawn = 4, kWalked = 5;
    const auto file = [number](int part) { return read_bytes(port_disc_read_member, number * 10 + part); };
    auto area = open_area(port_disc_read_member, number);
    const auto files = std::array{file(kDrawn), file(kWalked)};
    // (as the blocks were: those added are of parts it does not have yet)
    auto map = AreaMap::open({reshaped.before, files[0], files[1]});
    if (!area || !map) {
        port_log("[mods] area %s keeps its shape: its map is damaged\n", area_in_words(number).c_str());
        return;
    }
    const Area before = *area;
    bring_parts(number, reshaped, *map, *area, textures);
    map->put_blocks(area->bytes(File::blocks));
    for (const int block : map->connect(reshaped.before)) {
        port_log("[mods] area %s: block %d is left out: there is too much to walk on round it\n", area_in_words(number).c_str(), block);
    }
    area->put_blocks(map->files().blocks);
    for (const int creature : settle(*area, before)) {
        port_log("[mods] area %s: creature %d is taken away: nothing is left under it\n", area_in_words(number).c_str(), creature);
    }
    for (const auto &[part, bytes] : {std::pair{kBlocks, map->files().blocks}, {kDrawn, map->files().drawn}, {kWalked, map->files().walked},
                                      {kLists, std::span<const std::uint8_t>(area->bytes(File::tables))}}) {
        if (const std::string problem = put_on_disc(kAreaArchive, number * 10 + part, bytes, true); !problem.empty()) {
            port_log("[mods] area %s: its map is not all changed: %s\n", area_in_words(number).c_str(), problem.c_str());
        }
    }
}

// Pictures of the mods' own models that ask for it, and those of new items, are put in the port's memory
void place_pictures(const Owners &owners) {
    AddedTextures textures;
    for (const auto &[number, reshaped] : loaded().reshaped) {
        reshape(number, reshaped, textures);
    }
    for (const auto &[archive, member, mod] : owners) {
        const auto files = std::ranges::find_if(kModelFiles, [&archive = archive](const ModelFiles &one) { return archive.starts_with(one.archive); });
        if (files == kModelFiles.end() || member % files->each != files->picture) {
            continue;
        }
        std::vector<std::uint8_t> picture = read_member(archive, member);
        const int number = member / files->each;
        const bool is_new_item = archive == kItemModels && number >= kDiscItemModels;
        const bool asks = AddedTextures::asks(picture);
        if (!asks && !(is_new_item && AddedTextures::make_ask(picture))) {
            continue;
        }
        const std::string problem = place_picture(textures, archive, *files, number, picture);
        if (!problem.empty() && asks) { // (one like the disc's works as they do: in one of the places an area has)
            say(mod, std::string(archive).append(" ").append(std::to_string(number * files->each)).append(": ").append(problem));
        }
    }
    place_weapons(textures);
    place_magic(textures);
    place_new_creatures(textures);
    make_book_pages();
    place_disc_items(textures, owners);
    if (std::ranges::any_of(textures.memory(), [](std::uint16_t pixel) { return pixel != 0; })) {
        loaded().textures.assign(textures.memory().begin(), textures.memory().end());
        vram_added = loaded().textures.data();
    }
}

std::string why_not_used(const Mod &mod) {
    switch (mod.standing) {
    case Standing::other_game:
        return "This mod is for another game.";
    case Standing::unreadable:
        return "The mod.json file is missing or unreadable.";
    case Standing::needs_other:
        return "Requires " + mod.missing + ", which is off or not installed.";
    case Standing::used:
    case Standing::off:
        break;
    }
    return "";
}

void install_packages(const fs::path &folder) {
    for (const Installed &one : install_waiting(folder)) {
        port_log("[mods] %s: %s%s\n", one.file.c_str(), one.id.empty() ? "not installed. " : ("installed as " + one.id + ". ").c_str(),
                 one.problem.c_str());
    }
}

bool chosen_on(const Mod &mod) {
    return is_on(mod, loaded().choices);
}

// ---- What the player sets (port/include/port/mod_settings.h) ----

const Mod *used_mod(const char *id) {
    const auto &mods = loaded().mods;
    const auto found = std::ranges::find_if(mods, [id](const Mod &mod) { return mod.id == id && mod.standing == Standing::used; });
    return found != mods.end() ? &*found : nullptr;
}

const Setting *setting_named(const Mod *mod, const char *key) {
    if (mod == nullptr) {
        return nullptr;
    }
    const auto found = std::ranges::find(mod->settings, key, &Setting::key);
    return found != mod->settings.end() ? &*found : nullptr;
}

int value_of(const Mod &mod, const Setting &setting) {
    const auto choice = loaded().choices.find(mod.id);
    if (choice == loaded().choices.end()) {
        return setting.otherwise;
    }
    const auto value = choice->second.settings.find(setting.key);
    return value != choice->second.settings.end() ? allowed(setting, value->second) : setting.otherwise;
}

// The mod's keys as actions of the controls, which are read from settings.ini after this
void add_keys(const Mod &mod) {
    for (const Key &key : mod.keys) {
        const int action = port_controls_add_action(("mod." + mod.id + "." + key.key).c_str(), key.label.c_str(), key.bound.c_str());
        if (action < 0) {
            port_log("[mods] %s: the key \"%s\" is left out: all mods together have %d at most, and a mod's folder no = or #\n",
                     mod.id.c_str(), key.key.c_str(), PORT_CONTROLS_MOST_ADDED);
            continue;
        }
        loaded().keys.push_back({mod.id, key.key, action});
    }
}

bool can_use(const Mod &mod) { return mod.standing != Standing::other_game && mod.standing != Standing::unreadable; }

} // namespace

std::vector<Mod> port::mods::used_mods() {
    std::vector<Mod> out;
    std::ranges::copy_if(loaded().mods, std::back_inserter(out), [](const Mod &mod) { return mod.standing == Standing::used; });
    return out;
}

const std::vector<ScriptedRecord> &port::mods::scripted_records() { return loaded().scripted; }

extern "C" int port_mods_parse_option(int argc, char **argv, int *i) {
    if (std::strcmp(argv[*i], "--mods") != 0 || *i + 1 >= argc) {
        return 0;
    }
    loaded().given = argv[++*i];
    return 1;
}

extern "C" const char *port_mods_usage(void) {
    return "mods (docs/MODS.md):\n"
           "  --mods DIR|none   the mods folder (default with a window: mods in the data folder; headless: none)\n"
           "  --watch-scripts   load a mod's scripts again when they change on disk\n"
           "  --mod-changes ARCHIVE:MEMBER:FILE:OUT  write FILE as its differences from the disc's, then exit\n";
}

extern "C" int port_area_lit(int area, const int position[3], PortLit *out) {
    const auto light = loaded().lights.find(area);
    *out = light != loaded().lights.end() ? lit_at(light->second, {position[0], position[1], position[2]}) : port::mods::kAsItIs;
    return light != loaded().lights.end() ? 1 : 0;
}

extern "C" const PortModTitle *port_mod_title(void) { return &loaded().title.told; }

extern "C" const PortNewGame *port_new_game(void) { return loaded().new_game ? &loaded().new_game->told : nullptr; }

extern "C" void port_mods_open(int headless) {
    Loaded &state = loaded();
    if (state.given == "none" || (state.given.empty() && headless)) {
        return;
    }
    state.choices_file = data_folder() / "mods.json";
    state.choices = read_choices(state.choices_file);
    state.folder = state.given.empty() ? (data_folder() / "mods").string() : state.given;
    if (state.given.empty()) {
        std::error_code error; // (one that cannot be made has no mods)
        fs::create_directories(state.folder, error);
    }
    install_packages(state.folder);
    state.mods = read_mods(state.folder, state.choices);
    state.problems.resize(state.mods.size());
    state.replaced_by.resize(state.mods.size());
    Owners owners;
    for (std::size_t i = 0; i < state.mods.size(); i++) {
        const Mod &mod = state.mods[i];
        if (mod.standing != Standing::used) {
            state.problems[i] = why_not_used(mod);
            port_log("[mods] %s: %s\n", mod.id.c_str(), mod.standing == Standing::off ? "off" : state.problems[i].c_str());
            continue;
        }
        port_log("[mods] %s %s\n", mod.id.c_str(), mod.version.c_str());
        for (const std::string &problem : mod.problems) {
            port_log("[mods]   %s\n", problem.c_str());
        }
        add_keys(mod);
        apply_files(i, owners);
        give_area_numbers(i);
        put_area_files(i, owners);
    }
    add_areas(owners);
    for (std::size_t i = 0; i < state.mods.size(); i++) {
        if (state.mods[i].standing == Standing::used) {
            give_item_numbers(i);
            take_new_creatures(i);
        }
    }
    make_item_records();
    for (std::size_t i = 0; i < state.mods.size(); i++) { // (over the files, whichever mod has those)
        if (state.mods[i].standing == Standing::used) {
            keep_weapons(i);
            add_item_files(i, owners);
            add_magic_files(i);
            apply_lists(i, owners); // (after the files, which items that are copies take as well)
        }
    }
    finish_items();
    for (std::size_t i = 0; i < state.mods.size(); i++) {
        if (state.mods[i].standing == Standing::used) {
            take_new_game(i);
            take_title(i);
        }
    }
    place_pictures(owners);
    // A plugin is somewhere else in memory at each start, and an exact state has what it hooked: only this start's own load
    if (std::ranges::any_of(state.mods, [](const Mod &mod) { return mod.standing == Standing::used && !mod.plugins.empty(); })) {
        std::random_device random;
        const std::array<std::uint8_t, 4> this_start = {static_cast<std::uint8_t>(random()), static_cast<std::uint8_t>(random()),
                                                        static_cast<std::uint8_t>(random()), static_cast<std::uint8_t>(random())};
        state.fingerprint = hash_of(this_start, state.fingerprint);
    }
}

extern "C" int port_mods_make_changes(const char *what) {
    const std::string text = what;
    const std::size_t archive_end = text.find(':');
    const std::size_t member_end = archive_end == std::string::npos ? archive_end : text.find(':', archive_end + 1);
    const std::size_t file_end = text.rfind(':'); // (a Windows path of FILE has a ":" of its own; OUT may not)
    if (member_end == std::string::npos || file_end <= member_end) {
        port_log("[mods] --mod-changes ARCHIVE:MEMBER:FILE:OUT\n");
        return -1;
    }
    const std::string archive = text.substr(0, archive_end);
    const std::string number = text.substr(archive_end + 1, member_end - archive_end - 1);
    const auto made = read_file(text.substr(member_end + 1, file_end - member_end - 1), kMostMemberBytes);
    std::size_t size = 0;
    const std::unique_ptr<unsigned char, Freed> original(
        port_disc_read_original(archive.c_str(), static_cast<int>(std::strtol(number.c_str(), nullptr, 10)), &size));
    if (!made || original == nullptr) {
        port_log("[mods] %s\n", made ? "the disc has no such member" : "the file cannot be read");
        return -1;
    }
    const std::vector<std::uint8_t> changes = make_delta({original.get(), size}, *made);
    std::ofstream out(text.substr(file_end + 1), std::ios::binary);
    out.write(reinterpret_cast<const char *>(changes.data()), static_cast<std::streamsize>(changes.size()));
    out.close();
    port_log("[mods] %s %s: %zu bytes, %zu of them changes\n", archive.c_str(), number.c_str(), made->size(), changes.size());
    return out ? 0 : -1;
}

extern "C" int port_mods_held_model(int item, int model) {
    const auto found = loaded().held.find(item);
    return found != loaded().held.end() ? found->second : model;
}

extern "C" void port_mods_hold(int item, unsigned char *hand, int room) {
    const auto found = loaded().weapons.find(item);
    if (found == loaded().weapons.end()) {
        return;
    }
    const auto made = with_weapon({hand, static_cast<std::size_t>(room)}, found->second.model);
    if (made.empty() || made.size() > static_cast<std::size_t>(room)) {
        port_log("[mods] the weapon of item %d is not used: %s\n", item, made.empty() ? "no hand can hold it" : "it is too large");
        return;
    }
    std::ranges::copy(made, hand);
}

extern "C" const char *port_creature_type_key(int area, int type) {
    const auto &all = loaded().creatures_there;
    const auto found = std::ranges::find_if(all, [&](const Loaded::CreatureThere &one) { return one.area == area && one.number == type; });
    return found != all.end() ? found->key.c_str() : "";
}

extern "C" int port_book_pages(void) { return static_cast<int>(loaded().pages.size()); }

extern "C" const PortBookPage *port_book_page(int page) {
    return page >= 0 && page < port_book_pages() ? &loaded().pages[static_cast<std::size_t>(page)].told : nullptr;
}

extern "C" int port_book_page_of(int area, int type) {
    const auto &all = loaded().pages;
    const char *key = all.empty() ? "" : port_creature_type_key(area, type);
    const auto found = key[0] != 0 ? std::ranges::find(all, key, &Loaded::BookPlace::key) : all.end();
    return found != all.end() ? static_cast<int>(found - all.begin()) : -1;
}

extern "C" const char *port_creature_type_name(int area, int type) {
    const NewCreature *kind = loaded().creatures.find("", port_creature_type_key(area, type));
    return kind != nullptr ? kind->name.c_str() : "";
}

extern "C" unsigned long long port_mods_fingerprint(void) { return loaded().fingerprint; }

extern "C" const char *port_mods_folder(void) { return loaded().folder.c_str(); }

extern "C" int port_mods_count(void) { return static_cast<int>(loaded().mods.size()); }

extern "C" PortMod port_mods_get(int index) {
    const auto at = static_cast<std::size_t>(index);
    const Mod &mod = loaded().mods.at(at);
    return {mod.id.c_str(), mod.name.c_str(), mod.version.c_str(), mod.author.c_str(), mod.description.c_str(),
            can_use(mod) && chosen_on(mod) ? 1 : 0, mod.standing == Standing::used ? 1 : 0, can_use(mod) ? 1 : 0,
            loaded().problems[at].c_str(), loaded().replaced_by[at].c_str()};
}

extern "C" int port_mods_set_on(int index, int on) {
    Loaded &state = loaded();
    state.choices[state.mods.at(static_cast<std::size_t>(index)).id].on = on != 0;
    return write_choices(state.choices_file, state.choices) ? 0 : -1;
}

extern "C" int port_mods_is_package(const char *path) {
    std::string end = fs::path(path).extension().string();
    std::ranges::transform(end, end.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return end == kPackageExtension ? 1 : 0;
}

extern "C" const char *port_mods_take_package(const char *path) {
    Loaded &state = loaded();
    const std::string_view text = path;
    const fs::path file(std::u8string(text.begin(), text.end()));
    if (state.folder.empty()) {
        return "Not installed: mods are off (--mods none).";
    }
    std::string problem;
    const auto package = read_package(file, problem);
    if (!package) {
        state.taken = "Not installed. " + problem;
        return state.taken.c_str();
    }
    std::error_code error;
    const fs::path to = fs::path(state.folder) / file.filename();
    if (!fs::equivalent(file, to, error)) { // (one that lies there already is as good as taken)
        fs::copy_file(file, to, fs::copy_options::overwrite_existing, error);
        if (error) {
            return "Not installed: the mods folder cannot be written.";
        }
    }
    state.package_waits = true;
    state.taken = package->name + " will be installed when Zeptar starts again.";
    return state.taken.c_str();
}

extern "C" int port_mods_restart_needed(void) {
    if (loaded().package_waits) {
        return 1;
    }
    const auto &mods = loaded().mods;
    return std::any_of(mods.begin(), mods.end(), [](const Mod &mod) {
        return can_use(mod) && chosen_on(mod) == (mod.standing == Standing::off);
    }) ? 1 : 0;
}

extern "C" int port_mods_setting(const char *mod, const char *key, int *value) {
    const Mod *found = used_mod(mod);
    const Setting *setting = setting_named(found, key);
    if (setting == nullptr) {
        return 0;
    }
    *value = value_of(*found, *setting);
    return 1;
}

extern "C" int port_mods_set_setting(const char *mod, const char *key, int value) {
    Loaded &state = loaded();
    const Mod *found = used_mod(mod);
    const Setting *setting = setting_named(found, key);
    if (setting == nullptr) {
        return 0;
    }
    value = allowed(*setting, value);
    if (value == value_of(*found, *setting)) {
        return 1; // (nothing to write)
    }
    state.choices[found->id].settings[setting->key] = value;
    if (!write_choices(state.choices_file, state.choices)) {
        port_log("[mods] %s: mods.json could not be written\n", found->id.c_str());
    }
    return 1;
}

extern "C" int port_mods_key_count(void) { return static_cast<int>(loaded().keys.size()); }

extern "C" PortModKey port_mods_key(int number) {
    const KeyInUse &key = loaded().keys.at(static_cast<std::size_t>(number));
    return {key.mod.c_str(), key.key.c_str(), key.action};
}

extern "C" int port_mods_key_action(const char *mod, const char *key) {
    const auto &keys = loaded().keys;
    const auto found = std::ranges::find_if(keys, [mod, key](const KeyInUse &one) { return one.mod == mod && one.key == key; });
    return found != keys.end() ? found->action : -1;
}

extern "C" int port_mods_setting_count(int mod) {
    const Mod &one = loaded().mods.at(static_cast<std::size_t>(mod));
    return one.standing == Standing::used ? static_cast<int>(one.settings.size()) : 0;
}

extern "C" PortModSetting port_mods_setting_get(int mod, int setting) {
    const Mod &one = loaded().mods.at(static_cast<std::size_t>(mod));
    const Setting &its = one.settings.at(static_cast<std::size_t>(setting));
    return {its.key.c_str(), its.label.c_str(), its.help.c_str(), static_cast<PortModSettingKind>(its.kind),
            its.least, its.most, its.step, value_of(one, its)};
}

extern "C" const char *port_mods_setting_choice(int mod, int setting, int choice) {
    const Setting &its = loaded().mods.at(static_cast<std::size_t>(mod)).settings.at(static_cast<std::size_t>(setting));
    return its.choices.at(static_cast<std::size_t>(choice)).c_str();
}

static_assert(static_cast<int>(SettingKind::toggle) == PORT_MOD_TOGGLE && static_cast<int>(SettingKind::choice) == PORT_MOD_CHOICE &&
              static_cast<int>(SettingKind::number) == PORT_MOD_NUMBER);
