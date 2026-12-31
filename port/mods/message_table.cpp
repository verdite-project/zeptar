#include "message_table.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <utility>

#include <port/disc_release.h>
#include <port/names.h>

namespace port::mods {

namespace {

constexpr std::size_t kMessages = 1536;
constexpr std::size_t kSizeBytes = 4;                 // before the messages: how many bytes they are
constexpr std::size_t kOffsetsBytes = kMessages * 2; // (from the first text)
constexpr unsigned kEnd = 0xFFFF;
using Codes = std::vector<std::uint16_t>;

constexpr NameTable kTables[] = {
    {"items", 3, 0, 314, 28},        {"items", 4, 0, 314, 28},    {"descriptions", 3, 374, 314, 40},
    {"descriptions", 4, 374, 314, 40}, {"creatures", 2, 0, 151, 24}, {"areas", 0, 700, 48, 24}, {"magic", 0, 916, 18, 24},
    {"magic", 4, 512, 18, 24},
};

// Characters in the order of their codes, from `first` on (port/platform/names.c, low_runs and high_runs)
struct Run {
    std::uint16_t first = 0;
    std::string_view characters;
};
using Runs = std::array<Run, 7>;
constexpr std::string_view kCapitals = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr Runs kLowRuns{{{2, "0123456789+-*/.,?!#&'()"}, {26, "|:;<>\""}, {32, " "}, {33, kCapitals}, {59, "[]"}, {62, "=~"}, {}}};
constexpr Runs kHighRuns{{{4, "0123456789/~+-."}, {23, kCapitals}, {49, " "}, {50, "'()"}, {}, {}, {}}};
// The Japanese release's fonts have the same signs in front, their Latin letters elsewhere, and kana and kanji after
// them; the 640x240 screens' has a blank cell before its figures and no "'()"
constexpr Runs kJapaneseLowRuns{
    {{2, "0123456789+-*/.,?!#"}, {22, "'()"}, {26, "|:;<>\""}, {32, " "}, {81, kCapitals}, {59, "[]"}, {62, "="}}};
constexpr Runs kJapaneseHighRuns{{{4, "0123456789/~+-."}, {23, kCapitals}, {2, " "}, {}, {}, {}, {}}};
constexpr std::string_view kNotInJapaneseHigh = "'()"; // left out, rather than refusing a whole name for one

const Runs &runs_of(bool japanese, bool low_font) {
    if (japanese) {
        return low_font ? kJapaneseLowRuns : kJapaneseHighRuns;
    }
    return low_font ? kLowRuns : kHighRuns;
}

unsigned half_at(const std::vector<std::uint8_t> &in, std::size_t at) { return in[at] | static_cast<unsigned>(in[at + 1]) << 8; }

void put_half(std::vector<std::uint8_t> &out, std::size_t at, std::size_t value) {
    out[at] = static_cast<std::uint8_t>(value);
    out[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

// nullopt with `wrong`: the character the font does not have
std::optional<Codes> codes_of(const std::string &text, bool low_font, char &wrong) {
    const bool japanese = port_disc_release()->language == PORT_LANGUAGE_JAPANESE;
    const Runs &runs = runs_of(japanese, low_font);
    Codes out;
    for (const char given : text) {
        if (given == '\n') {
            out.insert(out.end(), {0, 1}); // (a line's end, and a code the game passes over)
            continue;
        }
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(given)));
        const auto run = std::ranges::find_if(runs, [c](const Run &one) { return one.characters.find(c) != std::string_view::npos; });
        if (run == runs.end()) {
            if (japanese && !low_font && kNotInJapaneseHigh.find(c) != std::string_view::npos) {
                continue;
            }
            wrong = given;
            return std::nullopt;
        }
        out.push_back(static_cast<std::uint16_t>(run->first + run->characters.find(c)));
    }
    return out;
}

std::size_t longest_line(std::string_view text) {
    std::size_t longest = 0;
    while (true) {
        const std::size_t end = text.find('\n');
        longest = std::max(longest, std::min(end, text.size()));
        if (end == std::string_view::npos) {
            return longest;
        }
        text.remove_prefix(end + 1);
    }
}

// A message without the line ends after its last letter, which draw nothing
Codes message_at(const std::vector<std::uint8_t> &member, std::size_t at, std::size_t end) {
    Codes out;
    for (; at + 2 <= end && half_at(member, at) != kEnd; at += 2) {
        out.push_back(static_cast<std::uint16_t>(half_at(member, at)));
    }
    while (out.size() >= 2 && out[out.size() - 2] == 0 && out.back() == 1) {
        out.resize(out.size() - 2);
    }
    return out;
}

} // namespace

std::vector<NameTable> name_tables(std::string_view kind) {
    std::vector<NameTable> out;
    std::ranges::copy_if(kTables, std::back_inserter(out), [kind](const NameTable &table) { return table.kind == kind; });
    return out;
}

std::string for_info_page(std::string_view text) {
    constexpr std::size_t kLetters = 25; // (the other half has the attributes)
    constexpr std::string_view kMissing = ",;:!?*=#&|<>\"[]";
    std::string out;
    std::size_t line = 0;
    while (!text.empty()) {
        const std::size_t end = text.find_first_of(" \n");
        std::string word(text.substr(0, end));
        std::erase_if(word, [&](char c) { return kMissing.find(c) != std::string_view::npos; });
        if (line > 0 && line + 1 + word.size() > kLetters) {
            out += '\n';
            line = 0;
        }
        out += (line > 0 && !word.empty() ? " " : "") + word;
        line += (line > 0 ? 1 : 0) + word.size();
        const bool ends_line = end != std::string_view::npos && text[end] == '\n';
        if (ends_line) {
            out += '\n';
            line = 0;
        }
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    }
    return out;
}

std::vector<std::uint16_t> text_codes(const NameTable &table, const std::string &text, std::string &problem) {
    if (longest_line(text) > table.longest) {
        problem = "a line has over " + std::to_string(table.longest) + " letters";
        return {};
    }
    char wrong = 0;
    const bool low_font = table.member == 0 || table.member == 3;
    auto codes = codes_of(text, low_font, wrong);
    if (!codes) {
        problem = std::string("the game's font has no \"") + wrong + "\"";
        return {};
    }
    codes->push_back(kEnd);
    return std::move(*codes);
}

std::string put_names(std::vector<std::uint8_t> &member, const NameTable &table, const std::map<int, std::string> &texts) {
    constexpr std::size_t kTextAt = kSizeBytes + kOffsetsBytes;
    const std::size_t bytes = member.size() < kTextAt ? 0 : half_at(member, 0) | static_cast<std::size_t>(half_at(member, 2)) << 16;
    if (bytes < kOffsetsBytes || bytes > member.size() - kSizeBytes) {
        return "the disc's table of names is not as expected";
    }
    const std::size_t end = kSizeBytes + bytes;
    std::vector<Codes> messages;
    messages.reserve(kMessages);
    for (std::size_t i = 0; i < kMessages; i++) {
        messages.push_back(message_at(member, kTextAt + half_at(member, kSizeBytes + i * 2), end));
    }
    for (const auto &[number, text] : texts) {
        const std::string which = std::string(table.kind) + " " + std::to_string(number) + ": ";
        if (number < 0 || number >= table.count) {
            return which + "there is no such number";
        }
        const int message = table.kind == "magic" && table.member == 0 ? st_names_spell_message(number) : table.first + number;
        if (message < 0) {
            return which + "it has no name in the game";
        }
        std::string problem;
        Codes codes = text_codes(table, text, problem);
        if (!problem.empty()) {
            return which + problem;
        }
        codes.pop_back(); // (the end is written after each text)
        messages[static_cast<std::size_t>(message)] = std::move(codes);
    }
    // (each text once, however many messages have it: that is where the room for new ones is)
    std::map<Codes, std::size_t> places;
    std::vector<std::uint8_t> out(member.begin(), member.begin() + static_cast<std::ptrdiff_t>(kTextAt));
    for (std::size_t i = 0; i < kMessages; i++) {
        const auto [place, fresh] = places.try_emplace(messages[i], out.size() - kTextAt);
        if (fresh) {
            for (const unsigned code : messages[i]) {
                out.push_back(static_cast<std::uint8_t>(code));
                out.push_back(static_cast<std::uint8_t>(code >> 8));
            }
            out.insert(out.end(), {0xFF, 0xFF});
        }
        if (out.size() > end) {
            return "there is no room for so many letters";
        }
        put_half(out, kSizeBytes + i * 2, place->second);
    }
    std::ranges::copy(out, member.begin());
    std::fill(member.begin() + static_cast<std::ptrdiff_t>(out.size()), member.begin() + static_cast<std::ptrdiff_t>(end), 0xFF);
    return "";
}

// (the member is three parts, each after how many bytes it has: the messages, a picture, a word for each ring)
std::string put_ring_spells(std::vector<std::uint8_t> &member, const std::map<int, unsigned> &rings) {
    constexpr std::size_t kWordBytes = 4;
    std::size_t at = 0;
    for (int part = 0; part < 2 && at + kSizeBytes <= member.size(); part++) {
        at += kSizeBytes + (half_at(member, at) | static_cast<std::size_t>(half_at(member, at + 2)) << 16);
    }
    if (at + kSizeBytes + ST_NAMES_RINGS * kWordBytes > member.size()) {
        return "the disc's table of rings is not as expected";
    }
    for (const auto &[item, spells] : rings) {
        if (item < ST_NAMES_FIRST_RING || item >= ST_NAMES_FIRST_RING + ST_NAMES_RINGS) {
            return std::to_string(item) + " is not a ring";
        }
        const std::size_t word = at + kSizeBytes + static_cast<std::size_t>(item - ST_NAMES_FIRST_RING) * kWordBytes;
        put_half(member, word, spells & 0xFFFFU);
        put_half(member, word + 2, spells >> 16);
    }
    return "";
}

} // namespace port::mods
