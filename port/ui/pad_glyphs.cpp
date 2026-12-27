// A controller's buttons as pictures in each family's look (port/ui/pad_glyphs.h)
#include "pad_glyphs.h"

#include <SDL3/SDL_gamepad.h> // (the types' numbers only: nothing of SDL is called)

#include <cctype>

namespace player_menu {

namespace {

PadLook look_now = PadLook::playstation;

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

// A button in each look, by SDL's name (after "Pad ")
struct Button {
    const char *name;
    PadGlyph playstation, xbox, nintendo;
};

constexpr int round_width = 16, shoulder_width = 25; // (the game's own round button's cell and its plate)

constexpr PadGlyph game(const char *piece, int width = round_width) {
    return {PadBody::game_piece, piece, PadInk::engraved, width};
}
constexpr PadGlyph round(const char *mark, PadInk ink = PadInk::engraved) {
    return {PadBody::round, mark, ink, round_width};
}
constexpr PadGlyph plate(const char *letters, int width = shoulder_width) {
    return {PadBody::plate, letters, PadInk::engraved, width};
}
// (the d-pad is the game's on every controller: its four keys)
constexpr PadGlyph direction_up = game("pad-up"), direction_down = game("pad-down"), direction_left = game("pad-left"),
                   direction_right = game("pad-right"),
                   up_and_down = {PadBody::two_pieces, "pad-up pad-down", PadInk::engraved, 30},
                   left_and_right = {PadBody::two_pieces, "pad-left pad-right", PadInk::engraved, 30};

// An Xbox's letters in its own colours; a Nintendo's in the Super Famicom's, the console's of the game's time (a
// Switch's own are plain), and with its places: B at SDL's south, A at east, Y at west, X at north
constexpr Button buttons[] = {
    {"a", game("pad-cross"), round("A", PadInk::green), round("B", PadInk::yellow)},
    {"b", game("pad-circle"), round("B", PadInk::red), round("A", PadInk::red)},
    {"x", game("pad-square"), round("X", PadInk::blue), round("Y", PadInk::green)},
    {"y", game("pad-triangle"), round("Y", PadInk::yellow), round("X", PadInk::blue)},
    {"back", plate("SELECT", 40), round("view"), round("minus")},
    {"start", plate("START", 36), round("menu"), round("plus")},
    {"leftstick", round("L3", PadInk::pale), round("LS", PadInk::pale), round("LS", PadInk::pale)},
    {"rightstick", round("R3", PadInk::pale), round("RS", PadInk::pale), round("RS", PadInk::pale)},
    {"leftshoulder", game("pad-l1", shoulder_width), plate("L B"), plate("L")},
    {"rightshoulder", game("pad-r1", shoulder_width), plate("R B"), plate("R")},
    {"lefttrigger", game("pad-l2", shoulder_width), plate("L T"), plate("Z L")},
    {"righttrigger", game("pad-r2", shoulder_width), plate("R T"), plate("Z R")},
    {"dpup", direction_up, direction_up, direction_up},
    {"dpdown", direction_down, direction_down, direction_down},
    {"dpleft", direction_left, direction_left, direction_left},
    {"dpright", direction_right, direction_right, direction_right},
    {"dpupdown", up_and_down, up_and_down, up_and_down},
    {"dpleftright", left_and_right, left_and_right, left_and_right},
    {"guide", plate("HOME", 32), plate("HOME", 32), plate("HOME", 32)},
    {"misc1", plate("MUTE", 32), plate("SHARE", 36), plate("SHARE", 36)}, // (the button by itself in the middle)
};

const Button *button_named(std::string_view name) {
    for (const Button &button : buttons) {
        if (same(name, button.name)) {
            return &button;
        }
    }
    return nullptr;
}

constexpr PadLook looks[] = {PadLook::playstation, PadLook::xbox, PadLook::nintendo};
constexpr std::string_view picture_prefix = "pad:";

const struct {
    PadSetting setting;
    const char *value;
} setting_values[] = {{PadSetting::automatic, "auto"},
                      {PadSetting::playstation, "playstation"},
                      {PadSetting::xbox, "xbox"},
                      {PadSetting::nintendo, "switch"},
                      {PadSetting::playstation, "game"}}; // (the older word: read, never written)

} // namespace

std::optional<PadSetting> pad_setting_of(std::string_view value) {
    for (const auto &s : setting_values) {
        if (same(value, s.value)) {
            return s.setting;
        }
    }
    return std::nullopt;
}

const char *pad_setting_value(PadSetting setting) {
    for (const auto &s : setting_values) {
        if (s.setting == setting) {
            return s.value;
        }
    }
    return "auto";
}

const char *pad_look_name(PadLook look) {
    switch (look) {
    case PadLook::playstation:
        return "playstation";
    case PadLook::xbox:
        return "xbox";
    case PadLook::nintendo:
        return "switch";
    }
    return "playstation";
}

PadLook pad_look(PadSetting setting, int sdl_gamepad_type) {
    switch (setting) {
    case PadSetting::playstation:
        return PadLook::playstation;
    case PadSetting::xbox:
        return PadLook::xbox;
    case PadSetting::nintendo:
        return PadLook::nintendo;
    case PadSetting::automatic:
        break;
    }
    switch (sdl_gamepad_type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return PadLook::playstation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return PadLook::nintendo;
    default:
        return PadLook::xbox; // (an Xbox's, a Steam Deck's, a generic one's, none known)
    }
}

bool shows_pad(PadSetting setting, bool pad_used_last) {
    return setting != PadSetting::automatic || pad_used_last;
}

void set_pad_look(PadLook look) {
    look_now = look;
}

PadLook current_pad_look() {
    return look_now;
}

std::optional<PadGlyph> pad_glyph(PadLook look, std::string_view name) {
    const Button *button = button_named(name);
    if (button == nullptr) {
        return std::nullopt;
    }
    switch (look) {
    case PadLook::playstation:
        return button->playstation;
    case PadLook::xbox:
        return button->xbox;
    case PadLook::nintendo:
        return button->nintendo;
    }
    return std::nullopt;
}

std::string pad_glyph_picture(PadLook look, std::string_view button) {
    return std::string(picture_prefix) + pad_look_name(look) + ":" + std::string(button);
}

std::optional<PadGlyph> pad_glyph_of_picture(std::string_view picture) {
    if (!picture.starts_with(picture_prefix)) {
        return std::nullopt;
    }
    std::string_view rest = picture.substr(picture_prefix.size());
    size_t colon = rest.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }
    for (PadLook look : looks) {
        if (rest.substr(0, colon) == pad_look_name(look)) {
            return pad_glyph(look, rest.substr(colon + 1));
        }
    }
    return std::nullopt;
}

} // namespace player_menu
