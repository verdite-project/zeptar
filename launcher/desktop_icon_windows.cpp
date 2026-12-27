// The icon on Windows (desktop_icon.h). A program's own icon is in its file, which a release cannot give the game's art;
// a shortcut names a file of its own. So the picture goes into icon.ico in the data folder, and the shortcuts to this
// launcher on the desktop, in the Start menu and pinned to the taskbar are pointed at it.
#include "desktop_icon.h"

#include "file_text.h"
#include "icon_files.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace launcher {
namespace {

namespace fs = std::filesystem;

constexpr DWORD longest_path = 32768;
constexpr std::uintmax_t largest_shortcut_bytes = 1024 * 1024; // (a shortcut has a few thousand)

// COM on this thread while it lives
class ComSession {
public:
    ComSession() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
    ~ComSession() {
        if (SUCCEEDED(result_))
            CoUninitialize();
    }
    ComSession(const ComSession &) = delete;
    ComSession &operator=(const ComSession &) = delete;
    // (another part of the program may have it, in the other way)
    [[nodiscard]] bool usable() const { return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE; }

private:
    HRESULT result_;
};

struct ReleaseCom {
    void operator()(IUnknown *object) const { object->Release(); }
};
template <typename T> using ComPtr = std::unique_ptr<T, ReleaseCom>;

struct FreeTaskMemory {
    void operator()(wchar_t *text) const { CoTaskMemFree(text); }
};

fs::path known_folder(const KNOWNFOLDERID &which) {
    wchar_t *text = nullptr;
    const HRESULT result = SHGetKnownFolderPath(which, KF_FLAG_DEFAULT, nullptr, &text);
    const std::unique_ptr<wchar_t, FreeTaskMemory> owned(text); // (to be freed after a failure too)
    return SUCCEEDED(result) && text != nullptr ? fs::path(text) : fs::path();
}

fs::path this_program() {
    std::wstring path(longest_path, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), longest_path);
    path.resize(length < longest_path ? length : 0);
    return path;
}

// Whether the shortcut's bytes have the program's file name, in either of the two ways one is written: so that the other
// few hundred of a Start menu are not opened through COM
bool may_start(const fs::path &shortcut, const fs::path &program) {
    std::error_code error;
    const std::uintmax_t size = fs::file_size(shortcut, error);
    if (error || size > largest_shortcut_bytes)
        return false;
    const std::string bytes = read_whole(shortcut);
    const std::wstring name = program.stem().wstring();
    std::string narrow, wide;
    for (const wchar_t c : name) {
        narrow += static_cast<char>(c & 0xFF);
        wide += static_cast<char>(c & 0xFF);
        wide += static_cast<char>(c >> 8);
    }
    return bytes.find(narrow) != std::string::npos || bytes.find(wide) != std::string::npos;
}

// True when the shortcut starts `program` and was not yet on `icon`: it is now
bool point_shortcut(const fs::path &shortcut, const fs::path &program, const fs::path &icon) {
    IShellLinkW *made = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&made))))
        return false;
    const ComPtr<IShellLinkW> link(made);
    IPersistFile *as_file = nullptr;
    if (FAILED(link->QueryInterface(IID_PPV_ARGS(&as_file))))
        return false;
    const ComPtr<IPersistFile> file(as_file);
    if (FAILED(file->Load(shortcut.c_str(), STGM_READWRITE)))
        return false;
    std::wstring text(longest_path, L'\0');
    if (link->GetPath(text.data(), static_cast<int>(text.size()), nullptr, 0) != S_OK ||
        CompareStringOrdinal(text.c_str(), -1, program.c_str(), -1, TRUE) != CSTR_EQUAL)
        return false;
    int index = 0;
    if (SUCCEEDED(link->GetIconLocation(text.data(), static_cast<int>(text.size()), &index)) && index == 0 &&
        CompareStringOrdinal(text.c_str(), -1, icon.c_str(), -1, TRUE) == CSTR_EQUAL)
        return false;
    if (FAILED(link->SetIconLocation(icon.c_str(), 0)) || FAILED(file->Save(shortcut.c_str(), TRUE))) {
        std::fprintf(stderr, "[icon] cannot change the shortcut %ls\n", shortcut.c_str());
        return false;
    }
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, shortcut.c_str(), nullptr);
    return true;
}

std::vector<fs::path> shortcuts_in(const fs::path &folder) {
    std::vector<fs::path> found;
    std::error_code error;
    if (folder.empty())
        return found;
    fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, error);
    for (; !error && at != fs::recursive_directory_iterator(); at.increment(error)) {
        if (at.depth() > 0 && at->is_directory(error))
            at.disable_recursion_pending(); // (a program's folder in the Start menu, no deeper)
        if (at->path().extension() == L".lnk")
            found.push_back(at->path());
    }
    return found;
}

} // namespace

void put_icon_on_desktop(const PortCardIcon &icon, const fs::path &data_folder) {
    const char *asked = std::getenv("ZEPTAR_ICON_INSTALL");
    const fs::path program = this_program();
    if ((asked != nullptr && std::string_view(asked) == "0") || program.empty() || data_folder.empty())
        return;
    const fs::path file = (data_folder / L"icon.ico").make_preferred();
    const std::string bytes = icon_ico(icon);
    const bool fresh = read_whole(file) != bytes;
    if (fresh && !write_whole(file, bytes)) {
        std::fprintf(stderr, "[icon] cannot write %ls\n", file.c_str());
        return;
    }
    const ComSession com;
    if (!com.usable())
        return;
    const fs::path roaming = known_folder(FOLDERID_RoamingAppData);
    const std::array folders{
        known_folder(FOLDERID_Desktop), known_folder(FOLDERID_Programs),
        roaming.empty() ? roaming : roaming / L"Microsoft/Internet Explorer/Quick Launch/User Pinned/TaskBar"};
    int pointed = 0;
    for (const fs::path &folder : folders)
        for (const fs::path &shortcut : shortcuts_in(folder))
            if (may_start(shortcut, program) && point_shortcut(shortcut, program, file))
                ++pointed;
    if (fresh) // (Explorer keeps the picture it read from that path before)
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (pointed > 0)
        std::fprintf(stderr, "[icon] %d shortcuts have the game's save icon now\n", pointed);
}

} // namespace launcher
