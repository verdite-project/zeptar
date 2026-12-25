// Zeptar's launcher (docs/LAUNCHER.md): the disc chosen in a window of its own on the first start, then the game
// beside it. From Verdite1's launcher/main.cpp.
//
//   zeptar-launcher [--launcher] [--disc PATH | PATH] [zeptar://install/MOD] [-- game options...]
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "mod_list.h"
#include "session.h"

#ifndef ZEPTAR_VERSION
#define ZEPTAR_VERSION ""
#endif

namespace {

void usage() {
    std::printf("zeptar-launcher [--launcher] [--disc PATH | PATH] [zeptar://install/MOD] [-- game options...]\n"
                "  --launcher    show the launcher (change disc, data folder, updates) instead of starting the game\n"
                "  --disc PATH   the disc: remembered when there is none yet, else played this once\n"
                "  zeptar://...  a mod's Install link on verdite.org: asks, then installs it\n"
                "  --version     print the version\n"
                "  -- ...        everything after is passed to the game (zeptar --help lists it)\n");
}

// Windows: a window program prints nowhere; into the console it was started from, if any
void attach_console() {
#ifdef _WIN32
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::FILE *ignored = nullptr;
        if (GetStdHandle(STD_OUTPUT_HANDLE) == nullptr || GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_UNKNOWN)
            (void)freopen_s(&ignored, "CONOUT$", "w", stdout);
        if (GetStdHandle(STD_ERROR_HANDLE) == nullptr || GetFileType(GetStdHandle(STD_ERROR_HANDLE)) == FILE_TYPE_UNKNOWN)
            (void)freopen_s(&ignored, "CONOUT$", "w", stderr);
    }
#endif
}

} // namespace

int main(int argc, char **argv) {
    attach_console();
    launcher::LaunchOptions options;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--") == 0) {
            options.game_args.assign(argv + i + 1, argv + argc);
            break;
        }
        if (std::strcmp(argv[i], "--launcher") == 0) {
            options.show_launcher = true;
        } else if (std::strcmp(argv[i], "--disc") == 0 && i + 1 < argc) {
            options.disc = argv[++i];
        } else if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("Zeptar launcher %s\n", ZEPTAR_VERSION[0] ? ZEPTAR_VERSION : "(developer's build)");
            return 0;
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            usage();
            return 0;
        } else if (launcher::is_mod_link(argv[i])) {
            options.mod_link = argv[i];
        } else if (argv[i][0] != '-' && options.disc.empty()) {
            options.disc = argv[i];
        } else {
            std::fprintf(stderr, "zeptar-launcher: unknown option %s\n", argv[i]);
            usage();
            return 2;
        }
    }
    // (without the link: a launcher an update starts would ask again)
    std::copy_if(argv + 1, argv + argc, std::back_inserter(options.launcher_args),
                 [&options](const char *word) { return options.mod_link != word; });
    return launcher::run_session(options);
}
