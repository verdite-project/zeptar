// Small files read and replaced whole (file_text.h)
#include "file_text.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace launcher {

namespace fs = std::filesystem;

std::string read_whole(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool write_whole(const fs::path &file, const std::string &bytes) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    fs::path fresh = file;
    fresh += ".new";
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out << bytes;
    out.close();
    if (out)
        fs::rename(fresh, file, error);
    if (!out || error) {
        fs::remove(fresh, error);
        return false;
    }
    return true;
}

} // namespace launcher
