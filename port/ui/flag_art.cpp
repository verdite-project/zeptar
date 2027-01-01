// The Language row's flags (port/ui/flag_art.h)
#include "flag_art.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

#include "logo_art.h"

namespace player_menu {

namespace {
constexpr std::string_view source_prefix = "flag:";
}

std::string flag_source(std::string_view country, int height_px) {
    return std::string(source_prefix) + std::string(country) + ":" + std::to_string(height_px);
}

std::optional<ArtImage> flag_art(std::string_view source) {
    if (source.substr(0, source_prefix.size()) != source_prefix) {
        return std::nullopt;
    }
    source.remove_prefix(source_prefix.size());
    const size_t colon = source.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view size = source.substr(colon + 1);
    int height_px = 0;
    const char *end = size.data() + size.size();
    const auto [stopped, error] = std::from_chars(size.data(), end, height_px);
    if (error != std::errc() || stopped != end || height_px <= 0) {
        return std::nullopt;
    }
    std::optional<ArtImage> picture = carried_picture("flag_" + std::string(source.substr(0, colon)) + ".rgba");
    if (!picture) {
        return std::nullopt;
    }
    const double width_px = double(picture->width) * std::min(height_px, picture->height) / picture->height;
    return shrunk_to_width(std::move(*picture), std::max(1, int(std::lround(width_px))));
}

} // namespace player_menu
