// The disc image (port/platform/disc.c). The first byte says what the rest is: a .cue (even), or an .iso's sectors from
// 16 on, looked up in as the game does (odd).
#include "fuzz_target.h"

#include <vector>

extern "C" {
#include <port/disc.h>
}

namespace {

constexpr long sector = 2048;
constexpr long descriptor = 16;

void read_image(std::span<const std::uint8_t> bytes) {
    static const FuzzFolder folder;
    std::vector<std::uint8_t> sectors(bytes.begin(), bytes.end());
    sectors.resize((sectors.size() + sector - 1) / sector * sector);
    const std::string path = folder.write("disc.iso", sectors, descriptor * sector);
    if (port_disc_open(path.c_str()) != 0) {
        return;
    }
    for (const char *name : {"\\SYSTEM.CNF;1", "\\ST\\COM\\FDAT.T", "\\ST\\COM\\STAT.T;1", "/ST", "\\"}) {
        unsigned int lba = 0, size = 0;
        if (port_disc_find(name, &lba, &size) == 0) {
            unsigned char raw[2340];
            if (port_disc_read_raw(lba, raw) == 0) {
                fuzz_use(raw, sizeof raw);
            }
        }
    }
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const std::span<const std::uint8_t> rest(data + 1, size - 1);
    if (data[0] % 2 == 0) {
        static const FuzzFolder folder;
        port_disc_open(folder.write("disc.cue", rest).c_str());
    } else {
        read_image(rest);
    }
    port_disc_open(""); // (closes the image, so that its file can go)
    return 0;
}
