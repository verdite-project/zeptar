# Zeptar's launcher (docs/LAUNCHER.md): on the first start a window of its own asks for the disc (checked and
# remembered by the game, zeptar --check-disc), then the game starts on its own SETUP; later starts go straight into
# the game. "The game stopped" after a crash or an error, self-update from the project's GitHub releases. Verdite1's
# launcher in shape, in the F1 menu's look. Built with the game (CMakeLists.txt: ST_LAUNCHER), on SDL3 and RmlUi
# (cmake/rmlui.cmake), beside zeptar in the build folder, as a release ships them.

# the release's version: ZEPTAR_VERSION (the top CMakeLists.txt, as the game says it too); empty in a developer's
# build, which never updates itself
if(ZEPTAR_VERSION)
    set(ZEPTAR_RELEASE 1)
else()
    set(ZEPTAR_RELEASE 0)
endif()
# The release key (docs/LAUNCHER.md, "Updates"): every release's SHA256SUMS is signed with it. Its public half is
# deploy/release-key.pub (64 hex digits a line, a line a key: any one of them signs a release); without one the launcher trusts no release (all zeros signs nothing).
set(ZEPTAR_RELEASE_KEY_HEX "")
if(EXISTS ${CMAKE_SOURCE_DIR}/deploy/release-key.pub)
    file(READ ${CMAKE_SOURCE_DIR}/deploy/release-key.pub ZEPTAR_RELEASE_KEY_HEX)
    string(STRIP "${ZEPTAR_RELEASE_KEY_HEX}" ZEPTAR_RELEASE_KEY_HEX)
    string(REGEX REPLACE "[ \t\r\n]+" "," ZEPTAR_RELEASE_KEY_HEX "${ZEPTAR_RELEASE_KEY_HEX}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/deploy/release-key.pub)
endif()

set(ST_LAUNCHER_FLAGS -std=c++20 -Wall -Wextra -Wno-unused-parameter)

# Third-party code the updates need: cJSON (MIT) for GitHub's answers (st_cjson, the top CMakeLists.txt, which the
# game's update notice uses too), Monocypher (CC0 / BSD-2) for Ed25519
add_library(st_monocypher STATIC ${CMAKE_SOURCE_DIR}/third_party/monocypher/monocypher.c
    ${CMAKE_SOURCE_DIR}/third_party/monocypher/monocypher-ed25519.c)
target_include_directories(st_monocypher SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/monocypher)
target_compile_options(st_monocypher PRIVATE -w -O2)

if(WIN32)
    set(ST_LAUNCHER_DESKTOP desktop_icon_windows.cpp)
else()
    set(ST_LAUNCHER_DESKTOP desktop_icon_linux.cpp desktop_places_linux.cpp)
endif()

# The launcher's parts without a window (no SDL): tested on their own (tests/launcher_test.cpp)
add_library(st_launcher_core STATIC
    process.cpp game_process.cpp game_stopped.cpp report_lines.cpp setup_flow.cpp undub.cpp sha256.cpp release_update.cpp
    curl_download.cpp update_check_thread.cpp mod_list.cpp mod_fetch.cpp file_text.cpp
    # the icon (docs/LAUNCHER.md, "The icon"), read with the game's own reader
    icon_files.cpp ${ST_LAUNCHER_DESKTOP} ${CMAKE_SOURCE_DIR}/port/platform/card_icon.c
    # the crash report, with the parts the game's report is made of (docs/PROBLEM_REPORTS.md)
    crash_report.cpp ${CMAKE_SOURCE_DIR}/port/report/pc_facts.cpp ${CMAKE_SOURCE_DIR}/port/report/report_bundle.cpp
    ${CMAKE_SOURCE_DIR}/port/report/report_text.cpp ${CMAKE_SOURCE_DIR}/port/report/zip_archive.cpp)
target_include_directories(st_launcher_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/port/report
    ${CMAKE_SOURCE_DIR}/port/include)
target_compile_options(st_launcher_core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${ST_LAUNCHER_FLAGS}> $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra>)
target_compile_definitions(st_launcher_core PRIVATE ZEPTAR_VERSION="${ZEPTAR_VERSION}")
target_link_libraries(st_launcher_core PUBLIC st_update_core st_cjson st_monocypher st_disc_release st_ui_text)
if(WIN32)
    target_link_libraries(st_launcher_core PUBLIC ole32 shell32 uuid) # (desktop_icon_windows.cpp)
endif()
set_target_properties(st_launcher_core PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

# The pages, their style sheet and the text fonts, carried inside the launcher (launcher_files.h)
function(launcher_carried_files out_cpp)
    file(GLOB files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/*.rml ${CMAKE_CURRENT_SOURCE_DIR}/res/*.rcss)
    list(SORT files)
    list(APPEND files ${CMAKE_SOURCE_DIR}/third_party/cabin/Cabin-Regular.ttf ${CMAKE_SOURCE_DIR}/third_party/cabin/Cabin-Bold.ttf
        ${CMAKE_SOURCE_DIR}/third_party/noto_sans_jp/NotoSansJP-Regular.ttf ${CMAKE_SOURCE_DIR}/third_party/noto_sans_jp/NotoSansJP-Bold.ttf)
    set(body "// Written by launcher/CMakeLists.txt from launcher/res/, third_party/cabin/ and third_party/noto_sans_jp/: do not edit\n#include \"launcher_files.h\"\n\n")
    set(table "")
    set(n 0)
    foreach(f ${files})
        get_filename_component(name ${f} NAME)
        file(READ ${f} hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
        string(APPEND body "static const unsigned char file_${n}[] = {${hex}0};\n")
        file(SIZE ${f} size)
        string(APPEND table "    {\"${name}\", file_${n}, ${size}},\n")
        math(EXPR n "${n} + 1")
    endforeach()
    string(APPEND body "\nconst LauncherFile launcher_files[] = {\n${table}};\nconst int launcher_file_count = ${n};\n")
    file(CONFIGURE OUTPUT ${out_cpp} CONTENT "${body}" @ONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
endfunction()
launcher_carried_files(${CMAKE_BINARY_DIR}/gen/launcher_files.cpp)

if(WIN32)
    set(ST_LAUNCHER_INSTALLATION installation_windows.cpp mod_links_windows.cpp)
else()
    set(ST_LAUNCHER_INSTALLATION installation_linux.cpp mod_links_linux.cpp)
endif()
# The windows' icon, apart: SDL's headers want Windows' own process.h, which a C file finds launcher/process.h for with
# this folder in its path
add_library(st_window_icon STATIC ${CMAKE_SOURCE_DIR}/port/platform/window_icon.c)
target_include_directories(st_window_icon PUBLIC ${CMAKE_SOURCE_DIR}/port/platform PRIVATE ${CMAKE_SOURCE_DIR}/port/include)
target_compile_options(st_window_icon PRIVATE -Wall -Wextra)
target_link_libraries(st_window_icon PUBLIC SDL3::SDL3)
add_executable(zeptar_launcher main.cpp session.cpp setup_pages.cpp stopped_page.cpp window.cpp fonts.cpp
    update_page.cpp update_offer.cpp self_update.cpp mod_page.cpp ${ST_LAUNCHER_INSTALLATION} port_log.cpp
    ${CMAKE_BINARY_DIR}/gen/launcher_files.cpp
    # the F1 menu's drawn pictures (the lenses: port/ui/game_art.h), with the disc reader it is built with
    ${CMAKE_SOURCE_DIR}/port/ui/game_art.cpp ${CMAKE_SOURCE_DIR}/port/ui/text_fonts.cpp ${CMAKE_SOURCE_DIR}/port/platform/disc.c ${CMAKE_SOURCE_DIR}/port/platform/disc_image.c ${CMAKE_SOURCE_DIR}/port/platform/disc_release_read.c)
set_target_properties(zeptar_launcher PROPERTIES OUTPUT_NAME zeptar-launcher CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}) # (beside zeptar, which it runs)
target_include_directories(zeptar_launcher PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/port/ui
    ${CMAKE_SOURCE_DIR}/port/include)
# (text_fonts.cpp, the F1 menu's too, makes RmlUi's FreeType font engine itself, from its source folder)
set_property(SOURCE ${CMAKE_SOURCE_DIR}/port/ui/text_fonts.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/rmlui/Source/Core")
target_compile_options(zeptar_launcher PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${ST_LAUNCHER_FLAGS}>)
target_compile_definitions(zeptar_launcher PRIVATE ZEPTAR_VERSION="${ZEPTAR_VERSION}" ZEPTAR_RELEASE=${ZEPTAR_RELEASE}
    ZEPTAR_RELEASE_KEY_HEX="${ZEPTAR_RELEASE_KEY_HEX}")
target_link_libraries(zeptar_launcher PRIVATE st_window_icon st_launcher_core st_rmlui st_freetype SDL3::SDL3)
if(WIN32)
    # a window program: no console of its own (main.cpp prints into the one it was started from); no llvm-mingw DLLs
    target_link_options(zeptar_launcher PRIVATE -mwindows -static)
    add_dependencies(zeptar_launcher st_sdl3_dll)
endif()
add_dependencies(zeptar_launcher zeptar) # (it runs the game beside it)

# Tests: the launcher's parts with a pretend game (tests/launcher_test.cpp, tests/fake_game.cpp)
add_executable(st_launcher_fake_game tests/fake_game.cpp)
target_compile_options(st_launcher_fake_game PRIVATE ${ST_LAUNCHER_FLAGS})
set_target_properties(st_launcher_fake_game PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_executable(st_launcher_test tests/launcher_test.cpp ${CMAKE_SOURCE_DIR}/port/platform/disc.c ${CMAKE_SOURCE_DIR}/port/platform/disc_image.c port_log.cpp)
target_link_libraries(st_launcher_test PRIVATE st_launcher_core)
# (the release key as the launcher carries it: test_release_key checks what it refuses)
target_compile_definitions(st_launcher_test PRIVATE ZEPTAR_RELEASE_KEY_HEX="${ZEPTAR_RELEASE_KEY_HEX}")
target_compile_options(st_launcher_test PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${ST_LAUNCHER_FLAGS}>)
set_target_properties(st_launcher_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
if(WIN32)
    target_link_options(st_launcher_test PRIVATE -static)
    target_link_libraries(st_launcher_test PRIVATE ws2_32) # (test_mod_fetch_closed's silent site)
    target_link_options(st_launcher_fake_game PRIVATE -static)
endif()
add_test(NAME launcher COMMAND st_launcher_test $<TARGET_FILE:st_launcher_fake_game>)
