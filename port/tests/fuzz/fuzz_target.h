// What the parser fuzz targets share (docs/FUZZING.md, "Files from outside"). A target is one LLVMFuzzerTestOneInput,
// linked with libFuzzer (ST_LIBFUZZER) or with replay.cpp, which runs the files of its corpus through it once.
#ifndef PORT_TESTS_FUZZ_TARGET_H
#define PORT_TESTS_FUZZ_TARGET_H

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <random>
#include <span>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size);

// A folder of this process's own, removed at its end, for readers that take a path
class FuzzFolder {
public:
    FuzzFolder()
        : folder_(std::filesystem::temp_directory_path() / ("zeptar-fuzz-" + std::to_string(std::random_device{}()))) {
        std::filesystem::create_directories(folder_);
    }
    ~FuzzFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(folder_, ignored);
    }
    FuzzFolder(const FuzzFolder &) = delete;
    FuzzFolder &operator=(const FuzzFolder &) = delete;

    const std::filesystem::path &path() const { return folder_; }
    // The bytes as a file in it, `at` bytes from its start; its path
    std::string write(const std::string &name, std::span<const std::uint8_t> bytes, long at = 0) const {
        const std::string path = (folder_ / name).string();
        if (std::FILE *f = std::fopen(path.c_str(), "wb")) {
            std::fseek(f, at, SEEK_SET);
            std::fwrite(bytes.data(), 1, bytes.size(), f);
            std::fclose(f);
        }
        return path;
    }

private:
    std::filesystem::path folder_;
};

// Keeps what a reader gave from being optimised away, and touches every byte of it
inline void fuzz_use(const void *bytes, std::size_t size) {
    static volatile unsigned char sink;
    for (std::size_t i = 0; i < size; i++) {
        sink = static_cast<unsigned char>(sink ^ static_cast<const unsigned char *>(bytes)[i]);
    }
}

#endif
