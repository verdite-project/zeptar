// How the player menu draws a key or button (port/ui/key_caps.h)
#include "key_caps.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "button_letters.h"

namespace player_menu {

namespace {

bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

struct Named {
    const char *name;  // SDL's key name
    const char *label; // on the key
    int width;         // dp; 0: by its label
};

// (the keys whose label or width is not simply their name's)
const Named named_keys[] = {
    {"Return", "ENTER", 36},     {"Keypad Enter", "ENTER", 24}, {"Escape", "ESC", 0},
    {"Backspace", "BKSP", 32},   {"Tab", "TAB", 24},            {"Space", "SPACE", 48},
    {"CapsLock", "CAPS", 28},    {"Left Shift", "SHIFT", 36},   {"Right Shift", "SHIFT", 36},
    {"Left Ctrl", "CTRL", 24},   {"Right Ctrl", "CTRL", 24},    {"Left Alt", "ALT", 20},
    {"Right Alt", "ALT", 20},    {"Left GUI", "WIN", 20},       {"Right GUI", "WIN", 20},
    {"PageUp", "PGUP", 0},       {"PageDown", "PGDN", 0},       {"Delete", "DEL", 0},
    {"Insert", "INS", 0},        {"PrintScreen", "PRT", 0},     {"ScrollLock", "SCRL", 0},
    {"Numlock", "NUM", 0},       {"Pause", "PAUSE", 0},         {"Menu", "MENU", 0},
    {"`", "~", 0},
    {"Up", "\x18", 0},           {"Down", "\x19", 0},          {"Right", "\x1a", 0}, // (button_letters.h's arrows)
    {"Left", "\x1b", 0},
    {"Application", "MENU", 0},  {"NonUSBackslash", "<>", 0},
    {"Mute", "MUTE", 0},         {"VolumeUp", "VOL+", 0},       {"VolumeDown", "VOL-", 0},
    {"MediaPlay", "PLAY", 0},    {"MediaPause", "PAUSE", 0},    {"MediaPlayPause", "PLAY", 0},
    {"MediaStop", "STOP", 0},    {"MediaNextTrack", "NEXT", 0}, {"MediaPreviousTrack", "PREV", 0},
};

const struct {
    const char *name, *picture;
} mouse_buttons[] = {{"Mouse Left", "mouse:left"}, {"Mouse Right", "mouse:right"}, {"Mouse Middle", "mouse:middle"},
                     {"Mouse X1", "mouse:x1"},     {"Mouse X2", "mouse:x2"},       {"Wheel Up", "mouse:wheelup"},
                     {"Wheel Down", "mouse:wheeldown"}};
constexpr int mouse_width = 12;

constexpr std::string_view pad_prefix = "Pad ";
constexpr int most_letters = 6;

std::string upper(std::string_view text) {
    std::string out(text);
    for (char &c : out) {
        c = char(std::toupper((unsigned char)c));
    }
    return out;
}

// A key's width on a keyboard, in dp (16 a key): Return 36, Space 48, Backspace 32, ...; at least wide enough for the
// label with the plate's edges round it
int key_width(std::string_view name, std::string_view label) {
    int width = 16;
    for (const Named &k : named_keys) {
        if (same(name, k.name) && k.width > 0) {
            width = k.width;
        }
    }
    constexpr int edges = 8;
    int fits = label.size() <= 1 ? 16 : button_letters_width(label) + edges;
    return std::max(width, (fits + 3) / 4 * 4);
}

// A plate with that label on it
KeyCap labelled(std::string_view name, std::string_view label) {
    KeyCap cap;
    cap.width = key_width(name, label);
    cap.picture = "key:" + std::to_string(cap.width) + ":";
    for (char c : label) {
        char hex[3];
        std::snprintf(hex, sizeof hex, "%02X", unsigned((unsigned char)c));
        cap.picture += hex;
    }
    return cap;
}

// A label no longer than a key has room for, of characters the letters have
std::string fitted(std::string label) {
    if (label.size() > most_letters) {
        // ("International 1", "Language 2": their number tells them apart)
        char last = label.back();
        label = std::isdigit((unsigned char)last) ? label.substr(0, 4) + last : label.substr(0, most_letters);
    }
    for (char &c : label) {
        if (!button_letters_have(std::string_view(&c, 1))) {
            c = '?';
        }
    }
    return label;
}

KeyCap pad_cap(std::string_view button, PadLook look) {
    std::optional<PadGlyph> glyph = pad_glyph(look, button);
    if (!glyph) { // (a paddle, a touchpad: its name on a plate)
        return labelled("", fitted(upper(button)));
    }
    KeyCap cap;
    cap.picture = pad_glyph_picture(look, button);
    cap.width = glyph->width;
    return cap;
}

} // namespace

std::string key_label(std::string_view name) {
    for (const Named &k : named_keys) {
        if (same(name, k.name)) {
            return k.label;
        }
    }
    std::string label = upper(name);
    if (label.starts_with("KEYPAD ")) {
        label = "KP" + label.substr(7); // ("Keypad 5": KP5)
    }
    return fitted(label);
}

KeyCap key_cap(std::string_view name) {
    return key_cap(name, current_pad_look());
}

KeyCap key_cap(std::string_view name, PadLook look) {
    if (name.empty()) {
        return {};
    }
    for (const auto &button : mouse_buttons) {
        if (same(name, button.name)) {
            return {button.picture, mouse_width};
        }
    }
    if (name.size() > pad_prefix.size() && same(name.substr(0, pad_prefix.size()), pad_prefix)) {
        return pad_cap(name.substr(pad_prefix.size()), look);
    }
    return labelled(name, key_label(name));
}

std::string key_rml(std::string_view name) {
    KeyCap cap = key_cap(name);
    if (cap.width <= 0) {
        return "";
    }
    return "<kc style=\"width: " + std::to_string(cap.width) + "dp; height: " + std::to_string(cap.height) +
           "dp; decorator: image(game-art:" + cap.picture + ");\"></kc>";
}

} // namespace player_menu
