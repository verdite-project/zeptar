// zeptar:// links on Windows (mod_links.h), as packaging/windows/zeptar.iss writes them: so the zip's copy has them too,
// and a copy moved elsewhere takes them over
#include "mod_links.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <array>
#include <cstdio>
#include <optional>
#include <string>

namespace launcher {
namespace {

constexpr const wchar_t *link_key = L"Software\\Classes\\zeptar";
constexpr const wchar_t *command_key = L"Software\\Classes\\zeptar\\shell\\open\\command";
constexpr const wchar_t *icon_key = L"Software\\Classes\\zeptar\\DefaultIcon";
constexpr DWORD longest_path = 32768;

std::wstring program_path() {
    std::wstring path(longest_path, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), longest_path);
    path.resize(length < longest_path ? length : 0);
    return path;
}

std::optional<std::wstring> value_of(const wchar_t *key, const wchar_t *name) {
    std::array<wchar_t, 2048> text{}; // (a longer one is not ours)
    DWORD bytes = sizeof(text);
    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, text.data(), &bytes) != ERROR_SUCCESS)
        return std::nullopt;
    return std::wstring(text.data());
}

bool set_value(const wchar_t *key, const wchar_t *name, const std::wstring &value) {
    const auto bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    const LSTATUS result = RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value.c_str(), bytes);
    if (result != ERROR_SUCCESS)
        std::fprintf(stderr, "[mods] install links not registered: %ls: error %ld\n", key, static_cast<long>(result));
    return result == ERROR_SUCCESS;
}

} // namespace

void register_mod_links() {
    const std::wstring program = program_path();
    if (program.empty())
        return;
    const std::wstring command = L"\"" + program + L"\" \"%1\"";
    if (value_of(command_key, L"") == command && value_of(link_key, L"URL Protocol"))
        return;
    if (set_value(link_key, L"", L"URL:Zeptar mod install link") && set_value(link_key, L"URL Protocol", L"") &&
        set_value(icon_key, L"", L"\"" + program + L"\",0") && set_value(command_key, L"", command))
        std::fprintf(stderr, "[mods] install links registered for %ls\n", program.c_str());
}

} // namespace launcher
