// The words of Zeptar's own screens (ui_text.h, port/include/port/ui_text.h)
#include "ui_text.h"

#include <algorithm>
#include <optional>

#include <port/ui_text.h>
#include <port/utf8.h>

namespace ui_text {

namespace {

constexpr int most_depth = 3;       // a text in a text in a text
constexpr size_t most_kept = 4096;  // texts remembered: a clock's are new every second
constexpr size_t most_length = 1024; // longer is no text of a screen's

bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

bool is_number(std::string_view text) {
    if (!text.empty() && (text[0] == '+' || text[0] == '-')) {
        text.remove_prefix(1);
    }
    return !text.empty() && is_digit(text.front()) && is_digit(text.back()) &&
           std::all_of(text.begin(), text.end(), [](char c) { return is_digit(c) || c == '.' || c == ':' || c == ','; });
}

// A place in a pattern: "{0}" or "{#0}"
struct Place {
    char name;
    bool is_number;
    size_t length;
};

std::optional<Place> place_at(std::string_view text, size_t at) {
    const std::string_view rest = text.substr(at);
    if (rest.size() >= 3 && rest[0] == '{' && is_digit(rest[1]) && rest[2] == '}') {
        return Place{rest[1], false, 3};
    }
    if (rest.size() >= 4 && rest[0] == '{' && rest[1] == '#' && is_digit(rest[2]) && rest[3] == '}') {
        return Place{rest[2], true, 4};
    }
    return std::nullopt;
}

// where the next place begins, or the end
size_t next_place(std::string_view text) {
    for (size_t at = text.find('{'); at != std::string_view::npos; at = text.find('{', at + 1)) {
        if (place_at(text, at)) {
            return at;
        }
    }
    return text.size();
}

using Values = std::map<char, std::string>;

// `text` against `pattern`, its places' texts into `values`; each place takes as little as lets the rest fit
bool matches(std::string_view pattern, std::string_view text, Values &values) {
    const size_t own = next_place(pattern);
    if (text.substr(0, own) != pattern.substr(0, own)) {
        return false;
    }
    pattern.remove_prefix(own);
    text.remove_prefix(own);
    if (pattern.empty()) {
        return text.empty();
    }
    const auto place = place_at(pattern, 0);
    if (!place) {
        return false;
    }
    pattern.remove_prefix(place->length);
    const std::string_view after = pattern.substr(0, next_place(pattern));
    for (size_t end = after.empty() ? text.size() : text.find(after, 1); end != std::string_view::npos && end > 0;
         end = after.empty() ? std::string_view::npos : text.find(after, end + 1)) {
        const std::string_view value = text.substr(0, end);
        if ((!place->is_number || is_number(value)) && matches(pattern, text.substr(end), values)) {
            values[place->name] = value;
            return true;
        }
    }
    return false;
}

size_t letters_of(std::string_view pattern) {
    size_t count = 0;
    for (size_t at = 0; at < pattern.size();) {
        if (const auto place = place_at(pattern, at)) {
            at += place->length;
            continue;
        }
        count++;
        at++;
    }
    return count;
}

std::span<const Table> tables_of(PortLanguage language) {
    return language == PORT_LANGUAGE_JAPANESE ? japanese() : std::span<const Table>();
}

void (*tell_missing)(const char *english) = nullptr;

// Once a text; not one without a word in it, or in the other language already
void note_missing(std::string_view english) {
    static std::unordered_set<std::string> noted;
    const auto is_letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    const bool has_word = std::count_if(english.begin(), english.end(), is_letter) > 1;
    const bool is_ascii = std::all_of(english.begin(), english.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
    if (has_word && is_ascii && noted.size() < most_kept && noted.emplace(english).second) {
        tell_missing(std::string(english).c_str());
    }
}

} // namespace

Translator::Translator(std::span<const Table> tables) {
    for (const Table &table : tables) {
        for (const Translation &entry : table) {
            if (next_place(entry.english) == entry.english.size()) {
                whole_.emplace(entry.english, entry.shown);
            } else {
                patterns_.push_back({&entry, letters_of(entry.english)});
            }
        }
    }
    std::stable_sort(patterns_.begin(), patterns_.end(),
                     [](const Pattern &a, const Pattern &b) { return a.letters > b.letters; });
}

std::string Translator::filled(std::string_view shown, const Values &values, int depth) const {
    std::string out;
    for (size_t at = 0; at < shown.size();) {
        const auto place = place_at(shown, at);
        const auto value = place ? values.find(place->name) : values.end();
        if (!place || value == values.end()) {
            out += shown[at++];
            continue;
        }
        std::string translated;
        out += !place->is_number && translate(value->second, translated, depth + 1) ? translated : value->second;
        at += place->length;
    }
    return out;
}

bool Translator::translate(std::string_view english, std::string &out, int depth) const {
    if (const auto whole = whole_.find(english); whole != whole_.end()) {
        out = whole->second;
        return true;
    }
    if (depth >= most_depth) {
        return false;
    }
    for (const Pattern &pattern : patterns_) {
        Values values;
        if (pattern.letters < english.size() && matches(pattern.entry->english, english, values)) {
            out = filled(pattern.entry->shown, values, depth);
            return true;
        }
    }
    return false;
}

// false: it is one sentence, or one of them has no translation
bool Translator::translate_sentences(std::string_view english, std::string &out) const {
    std::string all;
    size_t count = 0;
    while (!english.empty()) {
        const size_t stop = english.find(". "), length = stop == std::string_view::npos ? english.size() : stop + 1;
        std::string sentence;
        if (!translate(english.substr(0, length), sentence, 0)) {
            return false;
        }
        all += sentence;
        count++;
        english.remove_prefix(std::min(length + 1, english.size()));
    }
    if (count < 2) {
        return false;
    }
    out = std::move(all);
    return true;
}

const std::string *Translator::find(std::string_view english) {
    if (english.empty() || english.size() > most_length) {
        return nullptr;
    }
    const std::string key(english);
    if (const auto kept = found_.find(key); kept != found_.end()) {
        return &kept->second;
    }
    if (missing_.contains(key)) {
        return nullptr;
    }
    if (found_.size() + missing_.size() >= most_kept) {
        found_.clear();
        missing_.clear();
    }
    std::string out;
    if (!translate(english, out, 0) && !translate_sentences(english, out)) {
        missing_.insert(key);
        return nullptr;
    }
    return &found_.emplace(key, std::move(out)).first->second;
}

std::string shown(std::string_view english) {
    const PortLanguage language = port_menu_language();
    if (language == PORT_LANGUAGE_ENGLISH) {
        return std::string(english);
    }
    static Translator japanese_words(tables_of(PORT_LANGUAGE_JAPANESE));
    if (const std::string *found = japanese_words.find(english)) {
        return *found;
    }
    if (const size_t end = english.find('\n'); end != std::string_view::npos) {
        return shown(english.substr(0, end)) + "\n" + shown(english.substr(end + 1));
    }
    if (tell_missing != nullptr) {
        note_missing(english);
    }
    return std::string(english);
}

} // namespace ui_text

extern "C" const char *port_ui_text(char *out, unsigned int size, const char *english) {
    const std::string text = ui_text::shown(english);
    size_t length = 0;
    while (length < text.size()) {
        int bytes = 1;
        (void)port_utf8_character(text.data() + length, unsigned(text.size() - length), &bytes);
        if (length + size_t(bytes) >= size) {
            break;
        }
        length += size_t(bytes);
    }
    text.copy(out, length);
    out[length] = 0;
    return out;
}

extern "C" void port_ui_text_on_missing(void (*tell)(const char *english)) {
    ui_text::tell_missing = tell;
}
