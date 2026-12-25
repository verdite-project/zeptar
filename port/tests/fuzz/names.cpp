// The game's names and fonts read out of STAT.T, which a mod can replace (port/platform/names.c). The input changes a
// made-up STAT.T: each change a place (3 bytes, little-endian, modulo the size), a count, then that many bytes.
#include "fuzz_target.h"

#include <algorithm>
#include <vector>

extern "C" {
#include <port/names.h>
}

namespace {

constexpr std::size_t sector = 2048;

void use_text(const char *text) {
    if (text != nullptr) {
        fuzz_use(text, std::char_traits<char>::length(text));
    }
}

// Five members, each a table of messages and a font's picture: enough for every check of the reader to pass
std::vector<std::uint8_t> made_up_names() {
    constexpr std::size_t members = 5, member_bytes = 4 * sector, text_bytes = 0xc00 + 256, words = 32, rows = 64;
    std::vector<std::uint8_t> out(sector + members * member_bytes);
    const auto put = [&out](std::size_t at, std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; i++) {
            out[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (8 * i));
        }
    };
    put(0, members + 1, 2);
    for (std::size_t m = 0; m <= members; m++) {
        put(2 + m * 2, static_cast<std::uint32_t>(1 + m * 4), 2);
    }
    for (std::size_t m = 0; m < members; m++) {
        const std::size_t text = sector + m * member_bytes, tim = text + 4 + text_bytes;
        put(text, text_bytes, 4);
        for (std::size_t i = 0; i < 0xc00 / 2; i++) {
            put(text + 4 + i * 2, static_cast<std::uint32_t>(i % 100 * 2), 2);
        }
        for (std::size_t i = 0; i < 128; i++) {
            put(text + 4 + 0xc00 + i * 2, i % 9 == 8 ? 0xffff : static_cast<std::uint32_t>(i * 3 % 120), 2);
        }
        put(tim, 8 + 44 + 12 + words * 2 * rows, 4);
        put(tim + 4, 0x10, 4);
        put(tim + 8, 8, 4);
        put(tim + 12, 44, 4);
        put(tim + 26, 0x7fff, 2);
        put(tim + 56, 12 + words * 2 * rows, 4);
        put(tim + 64, words, 2);
        put(tim + 66, rows, 2);
        for (std::size_t i = 0; i < words * 2 * rows; i++) {
            out[tim + 68 + i] = i % 3 == 0 ? 0x11 : 0;
        }
    }
    return out;
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    std::span<const std::uint8_t> changes(data, size);
    std::vector<std::uint8_t> bytes = made_up_names();
    while (changes.size() >= 5) {
        const std::size_t at = changes[0] | changes[1] << 8 | static_cast<std::size_t>(changes[2]) << 16;
        const std::size_t count = std::min<std::size_t>(changes[3], changes.size() - 4);
        for (std::size_t i = 0; i < count; i++) {
            bytes[(at + i) % bytes.size()] = changes[4 + i];
        }
        changes = changes.subspan(4 + count);
    }
    st_names_reset();
    if (st_names_load_from(bytes.data(), static_cast<unsigned int>(bytes.size())) != 0) {
        return 0;
    }
    for (int i = 0; i < 48; i++) {
        use_text(st_names_area(i));
        use_text(st_names_world(i));
        use_text(st_names_spell(i));
    }
    for (int i = 0; i < 320; i++) {
        use_text(st_names_item(i));
        use_text(st_names_item_description(i));
        use_text(st_names_creature(i));
        st_names_ring_spells(i);
    }
    for (int member = 0; member < 5; member++) {
        for (int id = 0; id < 1600; id += 7) {
            use_text(st_names_message(member, id));
        }
        for (int c = ' '; c < 127; c++) {
            unsigned short cell[12 * 12];
            int w = 0, h = 0;
            if (st_names_font_glyph(member, c, cell, &w, &h) == 0) {
                fuzz_use(cell, static_cast<std::size_t>(w * h) * sizeof cell[0]);
            }
        }
    }
    return 0;
}
