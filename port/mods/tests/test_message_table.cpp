// port/mods/message_table.hpp with a made-up table: names put in and read back by the game's rules, the others kept,
// more letters than there is room for, and damaged tables.
#include "../message_table.hpp"

#include <algorithm>
#include <cstdio>

#include <port/disc_release.h>

namespace {

using namespace port::mods;
using Bytes = std::vector<std::uint8_t>;

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                           \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

constexpr std::size_t kMessages = 1536, kTextAt = 4 + kMessages * 2, kTextBytes = 600, kAfter = 100;

void put16(Bytes &to, std::size_t at, unsigned value) {
    to[at] = static_cast<std::uint8_t>(value);
    to[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

// Message 0 is "AB" (33, 34) with two line ends, every other one "C" (35); then the font's picture (0xEE)
Bytes made() {
    Bytes out(kTextAt + kTextBytes, 0);
    put16(out, 0, kMessages * 2 + kTextBytes);
    std::size_t at = kTextAt;
    for (const unsigned code : {33, 34, 0, 1, 0, 1, 0xFFFF, 35, 0, 1, 0xFFFF}) {
        put16(out, at, code);
        at += 2;
    }
    for (std::size_t i = 1; i < kMessages; i++) {
        put16(out, 4 + i * 2, 14);
    }
    out.insert(out.end(), kAfter, 0xEE);
    return out;
}

std::vector<unsigned> read(const Bytes &in, std::size_t message) {
    std::vector<unsigned> out;
    for (std::size_t at = kTextAt + in[4 + message * 2] + in[5 + message * 2] * std::size_t{256}; at + 1 < in.size(); at += 2) {
        const unsigned code = in[at] + in[at + 1] * 256U;
        if (code == 0xFFFF) {
            break;
        }
        out.push_back(code);
    }
    return out;
}

using Codes = std::vector<unsigned>;

void names() {
    const auto items = name_tables("items");
    CHECK(items.size() == 2 && name_tables("creatures").size() == 1 && name_tables("swords").empty());
    Bytes low = made();
    CHECK(put_names(low, items[0], {{3, "ab 9"}, {5, "A\nB"}}).empty());
    CHECK(low.size() == made().size() && low.back() == 0xEE && low[kTextAt + kTextBytes] == 0xEE);
    CHECK(read(low, 0) == Codes({33, 34}) && read(low, 1) == Codes({35}) && read(low, 1535) == Codes({35}));
    CHECK(read(low, 3) == Codes({33, 34, 32, 11}) && read(low, 5) == Codes({33, 0, 1, 34}));
    Bytes high = made();
    CHECK(put_names(high, items[1], {{3, "ab 9"}}).empty() && read(high, 3) == Codes({23, 24, 49, 13}));
    Bytes described = made();
    CHECK(put_names(described, name_tables("descriptions")[0], {{2, "A"}}).empty() && read(described, 376) == Codes({33}));
}

void magic() {
    const NameTable table = name_tables("magic").at(0);
    Bytes member = made();
    CHECK(put_names(member, table, {{4, "A"}, {16, "BB"}}).empty() && read(member, 919) == Codes({33}) && read(member, 927) == Codes({34, 34}));
    CHECK(!put_names(member, table, {{5, "A"}}).empty() && !put_names(member, table, {{18, "A"}}).empty());
    Bytes wide = made(); // (the status screen's, one after another)
    CHECK(put_names(wide, name_tables("magic").at(1), {{4, "A"}}).empty() && read(wide, 516) == Codes({23}));
}

void rings() {
    constexpr std::size_t kRings = 36;
    Bytes member{2, 0, 0, 0, 7, 7, 3, 0, 0, 0, 7, 7, 7, 144, 0, 0, 0};
    const std::size_t first = member.size();
    member.resize(first + kRings * 4 + 5, 7);
    Bytes wanted = member;
    const Bytes last{0x21, 0x43, 1, 0};
    std::ranges::copy(last, wanted.begin() + static_cast<std::ptrdiff_t>(first + (kRings - 1) * 4));
    CHECK(put_ring_spells(member, {{231, 0x14321}}).empty() && member == wanted);
    CHECK(!put_ring_spells(member, {{195, 1}}).empty() && !put_ring_spells(member, {{232, 1}}).empty() && member == wanted);
    for (std::size_t size = 0; size < first + kRings * 4; size++) {
        Bytes cut(member.begin(), member.begin() + static_cast<std::ptrdiff_t>(size));
        CHECK(!put_ring_spells(cut, {{196, 1}}).empty());
    }
    Bytes wild(200, 0xFF);
    CHECK(!put_ring_spells(wild, {{196, 1}}).empty());
}

void refused() {
    const NameTable table = name_tables("items")[0];
    const Bytes before = made();
    Bytes member = before;
    CHECK(!put_names(member, table, {{314, "A"}}).empty() && !put_names(member, table, {{-1, "A"}}).empty());
    CHECK(!put_names(member, table, {{1, "a_b"}}).empty() && !put_names(member, table, {{1, "\xC3\xA9"}}).empty());
    CHECK(!put_names(member, table, {{1, std::string(29, 'A')}}).empty());
    std::map<int, std::string> many;
    for (int i = 0; i < 100; i++) {
        many[i] = "NAME " + std::to_string(i);
    }
    CHECK(!put_names(member, table, many).empty() && member == before);
    for (std::size_t size = 0; size < kTextAt + kTextBytes; size += 13) {
        Bytes cut(before.begin(), before.begin() + static_cast<std::ptrdiff_t>(size));
        CHECK(!put_names(cut, table, {{1, "A"}}).empty());
    }
    Bytes wild = before; // (messages that begin past the end are empty ones)
    put16(wild, 4 + 2, 0xFFF0);
    CHECK(put_names(wild, table, {}).empty() && read(wild, 1).empty());
}

// The Japanese disc's fonts: capitals and spaces elsewhere, the wide one without "'()"
void japanese() {
    port_disc_release_use(port_disc_release_by_boot("SLPS_014.20"));
    const auto items = name_tables("items");
    std::string problem;
    CHECK(text_codes(items[0], "Ab 9'(", problem) == std::vector<std::uint16_t>({81, 82, 32, 11, 22, 23, 0xFFFF}) && problem.empty());
    CHECK(text_codes(items[1], "Ab '9", problem) == std::vector<std::uint16_t>({23, 24, 2, 13, 0xFFFF}) && problem.empty());
    CHECK(text_codes(items[0], "_", problem).empty() && !problem.empty());
    port_disc_release_use(port_disc_release_at(0));
}

} // namespace

int main() {
    names();
    magic();
    rings();
    refused();
    japanese();
    std::printf(failures == 0 ? "ok\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
