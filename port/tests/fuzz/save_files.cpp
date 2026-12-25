// A save slot's files: the save and its picture (port/platform/save_file.c), the exact state (state_file.c, with its LZ4
// blocks), and what the mods keep at a file's end (mods_part.c). The first byte says which reader comes first; each
// tries every file, as a file can lie in the folder under any name.
#include "fuzz_target.h"

#include <cstdlib>
#include <cstring>
#include <vector>

#include "../../platform/mods_part.h"
#include "../../platform/save_file.h"
extern "C" {
#include "../../platform/state_file.h"
#include <port/lz4_block.h>
}

namespace {

constexpr std::size_t header_room = sizeof(StateHeader);

// Blocks behind a good header, so that the reading of them is reached. (The body's hash is not right: it is checked last,
// and what is behind it is the state of this very build, port/platform/savestate.c.)
std::vector<std::uint8_t> with_header(std::span<const std::uint8_t> blocks, std::uint64_t body_size) {
    StateHeader header{};
    std::memcpy(header.magic, STATE_MAGIC, sizeof STATE_MAGIC);
    header.version = STATE_VERSION;
    header.header_size = header_room;
    header.body_size = body_size;
    std::vector<std::uint8_t> file(header_room + blocks.size());
    std::memcpy(file.data(), &header, header_room);
    if (!blocks.empty()) {
        std::memcpy(file.data() + header_room, blocks.data(), blocks.size());
    }
    return file;
}

void read_all(const std::string &path) {
    SaveFileHeader save;
    std::vector<unsigned char> image(SAVE_FILE_IMAGE_MAX);
    if (save_file_read(path.c_str(), &save, image.data(), image.size())) {
        SaveFileFacts facts;
        save_file_facts(image.data(), save.image_size, &facts);
        fuzz_use(&facts, sizeof facts);
    }
    int w = 0, h = 0;
    if (unsigned char *pixels = save_thumb_read(path.c_str(), &w, &h)) {
        fuzz_use(pixels, static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
        std::free(pixels);
    }
    if (char *kept = mods_part_read(path.c_str())) {
        fuzz_use(kept, std::strlen(kept));
        std::free(kept);
    }
    StateHeader state;
    std::uint8_t *body = nullptr;
    if (state_read_header(path.c_str(), &state) && state_read_file(path.c_str(), &state, &body) == nullptr) {
        fuzz_use(body, state.body_size);
        std::free(body);
    }
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static const FuzzFolder folder;
    if (size < 4) {
        return 0;
    }
    const std::span<const std::uint8_t> rest(data + 4, size - 4);
    const std::size_t unpacked = static_cast<std::size_t>(data[1] | data[2] << 8);
    if (data[0] % 3 == 0) {
        read_all(folder.write("save", rest));
    } else if (data[0] % 3 == 1) {
        read_all(folder.write("state", with_header(rest, unpacked)));
    } else if (unpacked > 0) {
        std::vector<std::uint8_t> out(unpacked);
        if (lz_decompress(rest.data(), rest.size(), out.data(), out.size())) {
            fuzz_use(out.data(), out.size());
        }
    }
    return 0;
}
