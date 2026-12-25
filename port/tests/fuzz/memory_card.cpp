// A memory card's image (port/sdk/card.c): its directory as given, the files read, written, made and deleted as the
// game does it (memory_card_game.c). Any image of the right size is taken; what the files hold is the game's to check,
// by its own sum.
#include "fuzz_target.h"

#include <algorithm>
#include <vector>

extern "C" void fuzz_card_play(const unsigned char *image);

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static std::vector<unsigned char> image(0x20000);
    std::fill(image.begin(), image.end(), static_cast<unsigned char>(0));
    std::copy_n(data, std::min(size, image.size()), image.begin());
    fuzz_card_play(image.data());
    return 0;
}
