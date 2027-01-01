// The F1 menu's logo (port/ui/logo_art.h)
#include "logo_art.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <utility>

#include "ui_files.h"

namespace player_menu {

namespace {

constexpr std::string_view source_prefix = "logo:", word_name = "word:", rurufon_name = "rurufon:";
constexpr size_t header_bytes = 12;
constexpr uint32_t most_side_px = 4096;

uint32_t read_u32(std::span<const uint8_t> bytes, size_t at) {
    return uint32_t(bytes[at]) | uint32_t(bytes[at + 1]) << 8 | uint32_t(bytes[at + 2]) << 16 |
           uint32_t(bytes[at + 3]) << 24;
}

bool take_prefix(std::string_view &text, std::string_view prefix) {
    if (text.substr(0, prefix.size()) != prefix) {
        return false;
    }
    text.remove_prefix(prefix.size());
    return true;
}

// How much of source pixel `i` lies between `from` and `to`, in source pixels
double covered(int i, double from, double to) {
    return std::max(0.0, std::min(to, double(i + 1)) - std::max(from, double(i)));
}

// The average of the picture's pixels in x0..x1, y0..y1, by their alpha: what is clear lends no colour
void average(const ArtImage &image, double x0, double x1, double y0, double y1, uint8_t *out) {
    double colour[3] = {}, alpha = 0.0;
    for (int y = int(y0); y < image.height && double(y) < y1; y++) {
        for (int x = int(x0); x < image.width && double(x) < x1; x++) {
            const uint8_t *p = &image.rgba[(size_t(y) * size_t(image.width) + size_t(x)) * 4];
            const double a = covered(x, x0, x1) * covered(y, y0, y1) * double(p[3]);
            alpha += a;
            for (int c = 0; c < 3; c++) {
                colour[c] += a * double(p[c]);
            }
        }
    }
    for (int c = 0; c < 3; c++) {
        out[c] = alpha > 0.0 ? uint8_t(std::min(255.0, colour[c] / alpha + 0.5)) : uint8_t(0);
    }
    out[3] = uint8_t(std::min(255.0, alpha / ((x1 - x0) * (y1 - y0)) + 0.5));
}

} // namespace

std::string logo_source(Logo logo, int width_px) {
    std::string source(source_prefix);
    source += logo == Logo::with_rurufon ? rurufon_name : word_name;
    return source + std::to_string(width_px);
}

std::optional<ArtImage> logo_art(std::string_view source) {
    if (!take_prefix(source, source_prefix)) {
        return std::nullopt;
    }
    const bool with_rurufon = take_prefix(source, rurufon_name);
    if (!with_rurufon && !take_prefix(source, word_name)) {
        return std::nullopt;
    }
    int width_px = 0;
    const char *end = source.data() + source.size();
    const auto [stopped, error] = std::from_chars(source.data(), end, width_px);
    if (error != std::errc() || stopped != end || width_px <= 0) {
        return std::nullopt;
    }
    std::optional<ArtImage> picture = carried_picture(with_rurufon ? "logo_rurufon.rgba" : "logo.rgba");
    if (!picture) {
        return std::nullopt;
    }
    return shrunk_to_width(std::move(*picture), width_px);
}

std::optional<ArtImage> carried_picture(std::string_view name) {
    for (int i = 0; i < ui_file_count; i++) {
        if (name == ui_files[i].name) {
            return read_carried_picture({ui_files[i].data, ui_files[i].size});
        }
    }
    return std::nullopt;
}

std::optional<ArtImage> read_carried_picture(std::span<const uint8_t> file) {
    if (file.size() < header_bytes || std::memcmp(file.data(), "ZRGB", 4) != 0) {
        return std::nullopt;
    }
    const uint32_t width = read_u32(file, 4), height = read_u32(file, 8);
    if (width == 0 || height == 0 || width > most_side_px || height > most_side_px ||
        file.size() - header_bytes != size_t(width) * size_t(height) * 4) {
        return std::nullopt;
    }
    ArtImage image;
    image.width = int(width);
    image.height = int(height);
    image.rgba.assign(file.begin() + long(header_bytes), file.end());
    return image;
}

ArtImage shrunk_to_width(ArtImage image, int width_px) {
    if (width_px <= 0 || width_px >= image.width) {
        return image;
    }
    ArtImage out;
    out.width = width_px;
    out.height = std::max(1, int(std::lround(double(image.height) * width_px / image.width)));
    out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);
    const double step_x = double(image.width) / out.width, step_y = double(image.height) / out.height;
    for (int y = 0; y < out.height; y++) {
        for (int x = 0; x < out.width; x++) {
            average(image, x * step_x, (x + 1) * step_x, y * step_y, (y + 1) * step_y,
                    &out.rgba[(size_t(y) * size_t(out.width) + size_t(x)) * 4]);
        }
    }
    return out;
}

} // namespace player_menu
