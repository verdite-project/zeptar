// The game's art on the HUD's canvas: port/ui/hud_art.h
#include "hud_art.h"

#include <map>
#include <optional>
#include <string>

#include "button_art.h"
#include "key_caps.h"

namespace hud {

namespace {

using player_menu::ArtImage;

const ArtImage *art(const std::string &name) {
    static std::map<std::string, std::optional<ArtImage>> kept;
    auto [at, added] = kept.try_emplace(name);
    if (added) {
        at->second = player_menu::game_art(name);
        if (!at->second) {
            at->second = player_menu::button_art(name);
        }
    }
    return at->second ? &*at->second : nullptr;
}

const ArtImage *button_picture(std::string_view binding) {
    const std::string name = player_menu::key_cap(binding).picture;
    return name.empty() ? nullptr : art(name);
}

} // namespace

void window(Canvas &canvas, int x, int y, int w, int h, int wash) {
    canvas.fill(x + 1, y + 1, w - 2, h - 2, {4, 6, 10, static_cast<uint8_t>(wash)});
    if (const ArtImage *frame = art("window:" + std::to_string(w) + "x" + std::to_string(h))) {
        canvas.picture(*frame, x, y);
    }
}

int button_width(std::string_view binding, int across) {
    const ArtImage *picture = button_picture(binding);
    return (picture != nullptr ? picture->width : 6) * across;
}

int button(Canvas &canvas, int x, int y, std::string_view binding, int across) {
    if (const ArtImage *picture = button_picture(binding)) {
        canvas.picture(*picture, x, y, across);
    } else {
        canvas.text(across > 1 ? Font::wide : Font::page, x, y + 2, "-", Ink::dim);
    }
    return button_width(binding, across);
}

int prompt(Canvas &canvas, int x, int y, std::string_view binding, std::string_view words) {
    return canvas.text(Font::page, x + button(canvas, x, y, binding) + 4, y + 2, words, Ink::text);
}

void art_at(Canvas &canvas, int x, int y, std::string_view name) {
    if (const ArtImage *image = art(std::string(name))) {
        canvas.picture(*image, x, y);
    }
}

void lens(Canvas &canvas, int x, int y, int w) {
    if (const ArtImage *light = art("row-lit")) {
        canvas.stretched(*light, x, y, w, 10);
    }
}

} // namespace hud
