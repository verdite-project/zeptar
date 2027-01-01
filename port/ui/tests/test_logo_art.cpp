// The menu's logo (port/ui/logo_art.h): the pictures the program carries, files cut short, and making one smaller
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "flag_art.h"
#include "logo_art.h"

namespace {

using namespace player_menu;

int failures = 0;

void check(bool ok, const char *what, int line) {
    if (!ok) {
        std::fprintf(stderr, "test_logo_art.cpp:%d: %s\n", line, what);
        failures++;
    }
}
#define CHECK(x) check((x), #x, __LINE__)

// 2 x 1: opaque red, clear green
std::vector<uint8_t> small_picture() {
    return {'Z', 'R', 'G', 'B', 2, 0, 0, 0, 1, 0, 0, 0, 255, 0, 0, 255, 0, 255, 0, 0};
}

void test_read() {
    const std::vector<uint8_t> small_file = small_picture();
    std::optional<ArtImage> image = read_carried_picture(small_file);
    CHECK(image && image->width == 2 && image->height == 1 && image->rgba.size() == 8 && image->rgba[0] == 255);
    for (size_t size = 0; size < small_file.size(); size++) {
        CHECK(!read_carried_picture({small_file.data(), size}));
    }
    std::vector<uint8_t> bad = small_file;
    bad[0] = 'X';
    CHECK(!read_carried_picture(bad));
    bad = small_file;
    bad[7] = 0xff; // (a width far past the file)
    CHECK(!read_carried_picture(bad));
    bad = small_file;
    bad[8] = 0; // (no rows)
    CHECK(!read_carried_picture(bad));
}

void test_flags() {
    for (const char *country : {"us", "jp"}) {
        const std::optional<ArtImage> flag = flag_art(flag_source(country, 14));
        CHECK(flag && flag->height == 14 && flag->width > 14 && flag->rgba.size() == size_t(flag->width) * 14 * 4);
    }
    CHECK(flag_source("jp", 14) == "flag:jp:14");
    for (const char *none : {"flag:xx:14", "flag:us", "flag:us:", "flag:us:0", "flag:us:-3", "flag:us:14x", "logo:word:14", ""}) {
        CHECK(!flag_art(none));
    }
}

void test_shrink() {
    const std::optional<ArtImage> read = read_carried_picture(small_picture());
    CHECK(read.has_value());
    if (!read) {
        return;
    }
    const ArtImage &image = *read;
    const ArtImage one = shrunk_to_width(image, 1);
    CHECK(one.width == 1 && one.height == 1);
    // half covered, and still pure red: the clear pixel's green is not in it
    CHECK(one.rgba[0] == 255 && one.rgba[1] == 0 && one.rgba[2] == 0 && one.rgba[3] == 128);
    CHECK(shrunk_to_width(image, 2).rgba == image.rgba);
    CHECK(shrunk_to_width(image, 9).width == 2);
    CHECK(shrunk_to_width(image, 0).width == 2);
}

// (coloured: more red than blue by far, as Rurufon's orange is and the word's white is not)
bool has_orange(const ArtImage &image) {
    for (size_t i = 0; i < image.rgba.size(); i += 4) {
        if (image.rgba[i + 3] > 200 && image.rgba[i] > image.rgba[i + 2] + 80) {
            return true;
        }
    }
    return false;
}

// the word's last letter, where Rurufon does not reach, is the same in both to a small difference
bool same_last_letter(const ArtImage &a, const ArtImage &b) {
    long difference = 0, count = 0;
    for (int y = 0; y < a.height; y++) {
        for (int x = a.width * 5 / 6; x < a.width; x++, count++) {
            const size_t alpha = (size_t(y) * size_t(a.width) + size_t(x)) * 4 + 3;
            difference += std::abs(int(a.rgba[alpha]) - int(b.rgba[alpha]));
        }
    }
    return difference <= count;
}

void test_carried_logos() {
    for (int width_px : {84, 168, 504}) {
        std::optional<ArtImage> word = logo_art(logo_source(Logo::word, width_px));
        std::optional<ArtImage> full = logo_art(logo_source(Logo::with_rurufon, width_px));
        CHECK(word && full);
        if (!word || !full) {
            return;
        }
        // one canvas, so the word does not move when she joins it
        CHECK(word->width == width_px && full->width == width_px && word->height == full->height);
        CHECK(word->height == full->height && same_last_letter(*word, *full));
        CHECK(!has_orange(*word) && has_orange(*full));
    }
}

void test_sources() {
    CHECK(logo_source(Logo::with_rurufon, 168) == "logo:rurufon:168");
    for (const char *source : {"", "logo:", "logo:word", "logo:word:", "logo:word:0", "logo:word:-4", "logo:word:12x",
                               "logo:other:12", "logo:word:99999999999", "game-art:stone"}) {
        CHECK(!logo_art(source));
    }
}

} // namespace

int main() {
    test_read();
    test_shrink();
    test_flags();
    test_carried_logos();
    test_sources();
    if (failures == 0) {
        std::printf("st_logo_art_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
