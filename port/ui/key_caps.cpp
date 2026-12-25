// How the player menu draws a key or button (port/ui/key_caps.h)
#include "key_caps.h"

#include <algorithm>
#include <cctype>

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
    {"`", "TILDE", 0}, // (the game's font has neither ` nor ~)
    {"Application", "MENU", 0},  {"NonUSBackslash", "<>", 0},
    {"Mute", "MUTE", 0},         {"VolumeUp", "VOL+", 0},       {"VolumeDown", "VOL-", 0},
    {"MediaPlay", "PLAY", 0},    {"MediaPause", "PAUSE", 0},    {"MediaPlayPause", "PLAY", 0},
    {"MediaStop", "STOP", 0},    {"MediaNextTrack", "NEXT", 0}, {"MediaPreviousTrack", "PREV", 0},
};

struct Pad {
    const char *name; // after "Pad "
    const char *picture;
    const char *label;
    int width;
};

const Pad pad_buttons[] = {
    // (SDL names the face buttons by place: a is the bottom one, a PlayStation pad's Cross)
    {"a", "pad-cross", "", 16},
    {"b", "pad-circle", "", 16},
    {"x", "pad-square", "", 16},
    {"y", "pad-triangle", "", 16},
    {"leftshoulder", "pad-l1", "", 32},
    {"rightshoulder", "pad-r1", "", 32},
    {"leftstick", "stick", "L3", 16},
    {"rightstick", "stick", "R3", 16},
    {"dpup", "dpad:up", "", 16},
    {"dpdown", "dpad:down", "", 16},
    {"dpleft", "dpad:left", "", 16},
    {"dpright", "dpad:right", "", 16},
    {"dpupdown", "dpad:up", "", 16},      // (the d-pad's two axes, as the prompts name them)
    {"dpleftright", "dpad:right", "", 16},
    {"lefttrigger", "pad-l2", "", 32},
    {"righttrigger", "pad-r2", "", 32},
    {"back", "", "SELECT", 0},
    {"start", "", "START", 0},
    {"guide", "", "HOME", 0},
    {"misc1", "", "MUTE", 0}, // (a PlayStation pad's mute button, an Xbox pad's share button)
};

std::string upper(std::string_view text) {
    std::string out(text);
    for (char &c : out) {
        c = char(std::toupper((unsigned char)c));
    }
    return out;
}

} // namespace

int key_width(std::string_view name, size_t letters) {
    int width = 16;
    for (const Named &k : named_keys) {
        if (same(name, k.name) && k.width > 0) {
            width = k.width;
        }
    }
    // (a small letter is about 5 dp at the sizes the menu is drawn at; a little air either side)
    int fits = letters <= 1 ? 16 : int(letters) * 5 + 6;
    return std::max(width, (fits + 3) / 4 * 4);
}

KeyCap key_cap(std::string_view name) {
    return key_cap(name, current_pad_look());
}

KeyCap key_cap(std::string_view name, PadLook look) {
    KeyCap cap;
    if (name.empty()) {
        cap.width = 0;
        return cap;
    }
    // the mouse
    const struct {
        const char *name, *picture;
    } mouse[] = {{"Mouse Left", "mouse:left"},     {"Mouse Right", "mouse:right"}, {"Mouse Middle", "mouse:middle"},
                 {"Mouse X1", "mouse:x1"},         {"Mouse X2", "mouse:x2"},       {"Wheel Up", "mouse:wheelup"},
                 {"Wheel Down", "mouse:wheeldown"}};
    for (const auto &m : mouse) {
        if (same(name, m.name)) {
            cap.picture = m.picture;
            cap.width = 12;
            return cap;
        }
    }
    // a controller's button
    if (name.size() > 4 && same(name.substr(0, 4), "Pad ")) {
        std::string_view button = name.substr(4);
        if (std::optional<PadGlyph> glyph = pad_glyph(look, button)) {
            cap.pad_class = glyph->css_class;
            cap.pad_codepoint = glyph->codepoint;
            cap.picture = pad_glyph_picture(*glyph); // (a key's 16 x 16 box, the picture centred in it)
            return cap;
        }
        for (const Pad &p : pad_buttons) {
            if (same(button, p.name)) {
                cap.label = p.label;
                cap.small_label = cap.label.size() > 2;
                if (p.picture[0] != 0) {
                    cap.picture = p.picture;
                    cap.width = p.width;
                } else {
                    cap.width = key_width("", cap.label.size());
                    cap.picture = "keycap:" + std::to_string(cap.width);
                }
                return cap;
            }
        }
        cap.label = upper(button);
        cap.small_label = true;
        cap.width = key_width("", cap.label.size());
        cap.picture = "keycap:" + std::to_string(cap.width);
        return cap;
    }
    // the arrows: a key with an arrow on it
    const struct {
        const char *name, *picture;
    } arrows[] = {{"Up", "keycap-arrow:up"},
                  {"Down", "keycap-arrow:down"},
                  {"Left", "keycap-arrow:left"},
                  {"Right", "keycap-arrow:right"}};
    for (const auto &a : arrows) {
        if (same(name, a.name)) {
            cap.picture = a.picture;
            return cap;
        }
    }
    // a key
    cap.label = upper(name);
    for (const Named &k : named_keys) {
        if (same(name, k.name)) {
            cap.label = k.label;
        }
    }
    if (cap.label.size() > 1 && cap.label.rfind("KEYPAD ", 0) == 0) {
        cap.label = "KP" + cap.label.substr(7); // ("Keypad 5": KP5)
    }
    if (cap.label.size() > 6) {
        // ("International 1", "Language 2": their number tells them apart)
        char last = cap.label.back();
        cap.label = std::isdigit((unsigned char)last) ? cap.label.substr(0, 4) + last : cap.label.substr(0, 6);
    }
    cap.small_label = cap.label.size() > 2;
    cap.width = key_width(name, cap.label.size());
    cap.picture = "keycap:" + std::to_string(cap.width);
    return cap;
}

} // namespace player_menu
