// The save picture as PNG and .ico files (icon_files.h)
#include "icon_files.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace launcher {
namespace {

constexpr std::array ico_times{1, 2, 3, 4, 8, 16};
constexpr std::size_t stored_block_most = 65535; // deflate's

struct Picture {
    int side;
    std::vector<unsigned char> rgba;

    [[nodiscard]] const unsigned char *at(int x, int y) const {
        return rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(side) + static_cast<std::size_t>(x)) * 4;
    }
};

Picture enlarged(const PortCardIcon &icon, int times) {
    const int side = PORT_CARD_ICON_SIDE * times;
    Picture picture{side, std::vector<unsigned char>(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4)};
    port_card_icon_enlarge(&icon, times, picture.rgba.data());
    return picture;
}

void put_byte(std::string &out, std::uint32_t value) {
    out += static_cast<char>(value & 0xFFu);
}
void put_big32(std::string &out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        put_byte(out, value >> shift);
}
void put_little16(std::string &out, std::uint32_t value) {
    put_byte(out, value);
    put_byte(out, value >> 8);
}
void put_little32(std::string &out, std::uint32_t value) {
    put_little16(out, value);
    put_little16(out, value >> 16);
}

// PNG's CRC-32 of a chunk's name and data
std::uint32_t crc_of(std::string_view bytes) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const char c : bytes) {
        crc ^= static_cast<unsigned char>(c);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1u) != 0 ? 0xEDB88320u ^ (crc >> 1) : crc >> 1;
    }
    return ~crc;
}

void put_chunk(std::string &out, std::string_view name, std::string_view data) {
    std::string named(name);
    named += data;
    put_big32(out, static_cast<std::uint32_t>(data.size()));
    out += named;
    put_big32(out, crc_of(named));
}

// zlib's format with nothing compressed: the icons are small files, written once
std::string zlib_stored(std::string_view data) {
    std::string out = "\x78\x01";
    std::uint32_t low = 1, high = 0; // Adler-32
    for (const char c : data) {
        low = (low + static_cast<unsigned char>(c)) % 65521;
        high = (high + low) % 65521;
    }
    do {
        const std::string_view block = data.substr(0, stored_block_most);
        data.remove_prefix(block.size());
        put_byte(out, data.empty() ? 1 : 0); // (the last block)
        put_little16(out, static_cast<std::uint32_t>(block.size()));
        put_little16(out, ~static_cast<std::uint32_t>(block.size()));
        out += block;
    } while (!data.empty());
    put_big32(out, high << 16 | low);
    return out;
}

// A picture in an .ico: a bitmap without its file header, rows from the bottom, blue first, then a one-bit mask nothing
// reads beside an alpha channel (all 0)
std::string ico_bitmap(const Picture &picture) {
    const auto side = static_cast<std::uint32_t>(picture.side);
    const std::uint32_t mask_bytes = (side + 31) / 32 * 4 * side;
    std::string out;
    put_little32(out, 40); // the header's size
    put_little32(out, side);
    put_little32(out, side * 2); // the picture's rows and the mask's
    put_little16(out, 1);        // planes
    put_little16(out, 32);       // bits a pixel
    put_little32(out, 0);        // not compressed
    put_little32(out, side * side * 4 + mask_bytes);
    out.append(16, '\0'); // pixels a metre, colours in a palette: none
    for (int y = picture.side - 1; y >= 0; --y)
        for (int x = 0; x < picture.side; ++x) {
            const unsigned char *rgba = picture.at(x, y);
            for (const int channel : {2, 1, 0, 3})
                put_byte(out, rgba[channel]);
        }
    out.append(mask_bytes, '\0');
    return out;
}

} // namespace

std::string icon_png(const PortCardIcon &icon, int times) {
    const Picture picture = enlarged(icon, times);
    std::string header;
    put_big32(header, static_cast<std::uint32_t>(picture.side));
    put_big32(header, static_cast<std::uint32_t>(picture.side));
    header += std::string_view("\x08\x06\0\0\0", 5); // 8 bits a channel, RGBA
    std::string rows;
    for (int y = 0; y < picture.side; ++y) {
        put_byte(rows, 0); // (the row's filter: none)
        const unsigned char *row = picture.at(0, y);
        std::for_each(row, row + static_cast<std::size_t>(picture.side) * 4, [&rows](unsigned char c) { put_byte(rows, c); });
    }
    std::string out = "\x89PNG\r\n\x1a\n";
    put_chunk(out, "IHDR", header);
    put_chunk(out, "IDAT", zlib_stored(rows));
    put_chunk(out, "IEND", "");
    return out;
}

std::string icon_ico(const PortCardIcon &icon) {
    std::string out;
    put_little16(out, 0);
    put_little16(out, 1); // an icon
    put_little16(out, ico_times.size());
    std::string bitmaps;
    const std::size_t bitmaps_at = 6 + ico_times.size() * 16;
    for (const int times : ico_times) {
        const Picture picture = enlarged(icon, times);
        const std::string bitmap = ico_bitmap(picture);
        const auto side = static_cast<std::uint32_t>(picture.side);
        put_byte(out, side); // (256 is written 0)
        put_byte(out, side);
        put_little16(out, 0); // no palette
        put_little16(out, 1);
        put_little16(out, 32);
        put_little32(out, static_cast<std::uint32_t>(bitmap.size()));
        put_little32(out, static_cast<std::uint32_t>(bitmaps_at + bitmaps.size()));
        bitmaps += bitmap;
    }
    return out + bitmaps;
}

} // namespace launcher
