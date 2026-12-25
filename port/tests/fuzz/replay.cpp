// A fuzz target without libFuzzer: every file named, or in a folder named, once through it. The corpus is a test this
// way in every build (docs/FUZZING.md). Fails without a single file.
#include "fuzz_target.h"

#include <algorithm>
#include <cstdarg>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

int main(int argc, char **argv) {
    std::vector<fs::path> files;
    for (int i = 1; i < argc; i++) {
        if (fs::is_directory(argv[i])) {
            for (const auto &entry : fs::directory_iterator(argv[i])) {
                files.push_back(entry.path());
            }
        } else {
            files.emplace_back(argv[i]);
        }
    }
    std::ranges::sort(files);
    for (const fs::path &file : files) {
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            std::printf("cannot read %s\n", file.string().c_str());
            return 1;
        }
        const std::vector<char> read{std::istreambuf_iterator<char>(in), {}};
        std::printf("%s (%zu bytes)\n", file.filename().string().c_str(), read.size());
        std::fflush(stdout); // (the file a crash is in is the last one named)
        // (an allocation of exactly its size: a sanitizer sees a read past the end)
        const std::vector<std::uint8_t> bytes(read.begin(), read.end());
        LLVMFuzzerTestOneInput(bytes.data(), bytes.size());
    }
    std::printf("%zu files\n", files.size());
    return files.empty() ? 1 : 0;
}
