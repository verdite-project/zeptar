# RmlUi (third_party/rmlui, MIT) with its FreeType font engine (third_party/freetype, FTL): the player menu's layout
# and drawing (port/ui/player_menu.cpp, docs/F1_MENU.md). Both copied into the repository (the FreeType build is
# verdite1's), so a release builds without the network. Two fonts (port/ui/menu_fonts.h): the game's own
# (port/ui/game_font.h) and a TrueType one FreeType draws. Third-party code: no warnings, optimised in every build.
set(ST_FREETYPE ${CMAKE_CURRENT_LIST_DIR}/../third_party/freetype)
add_library(st_freetype STATIC
  ${ST_FREETYPE}/src/base/ftbase.c
  ${ST_FREETYPE}/src/base/ftinit.c
  ${ST_FREETYPE}/src/base/ftsystem.c
  ${ST_FREETYPE}/src/base/ftdebug.c
  ${ST_FREETYPE}/src/base/ftbitmap.c
  ${ST_FREETYPE}/src/base/ftglyph.c
  ${ST_FREETYPE}/src/base/ftmm.c
  ${ST_FREETYPE}/src/base/ftstroke.c
  ${ST_FREETYPE}/src/base/ftsynth.c
  ${ST_FREETYPE}/src/truetype/truetype.c
  ${ST_FREETYPE}/src/sfnt/sfnt.c
  ${ST_FREETYPE}/src/smooth/smooth.c
  ${ST_FREETYPE}/src/autofit/autofit.c
  ${ST_FREETYPE}/src/psnames/psnames.c
  ${ST_FREETYPE}/src/cff/cff.c
  ${ST_FREETYPE}/src/psaux/psaux.c
  ${ST_FREETYPE}/src/pshinter/pshinter.c)
target_include_directories(st_freetype SYSTEM PUBLIC ${ST_FREETYPE}/include PRIVATE ${ST_FREETYPE})
target_compile_definitions(st_freetype PRIVATE FT2_BUILD_LIBRARY
  "FT_CONFIG_MODULES_H=<config/ftmodule.h>" "FT_CONFIG_OPTIONS_H=<config/ftoption.h>")
target_compile_options(st_freetype PRIVATE -w -O2)
set_target_properties(st_freetype PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(ST_RMLUI ${CMAKE_CURRENT_LIST_DIR}/../third_party/rmlui)
file(GLOB_RECURSE ST_RMLUI_SOURCES CONFIGURE_DEPENDS ${ST_RMLUI}/Source/Core/*.cpp)
add_library(st_rmlui STATIC ${ST_RMLUI_SOURCES})
target_include_directories(st_rmlui SYSTEM PUBLIC ${ST_RMLUI}/Include)
target_compile_definitions(st_rmlui PUBLIC RMLUI_STATIC_LIB PRIVATE RMLUI_FONT_ENGINE_FREETYPE "RMLUI_VERSION=\"6.3\"")
target_link_libraries(st_rmlui PRIVATE st_freetype)
target_compile_options(st_rmlui PRIVATE -w -O2)
set_target_properties(st_rmlui PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)

# The menu's documents, style sheets and logo (port/ui/res/) and its TrueType fonts (third_party/cabin, third_party/noto_sans_jp), carried inside the
# program as arrays: ui_files.cpp (port/ui/ui_files.h)
function(st_ui_files out_cpp)
    file(GLOB files CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/port/ui/res/*.rml ${CMAKE_SOURCE_DIR}/port/ui/res/*.rcss
        ${CMAKE_SOURCE_DIR}/port/ui/res/*.rgba
        ${CMAKE_SOURCE_DIR}/third_party/cabin/*.ttf ${CMAKE_SOURCE_DIR}/third_party/noto_sans_jp/*.ttf)
    list(SORT files)
    set(body "// Written by cmake/rmlui.cmake from port/ui/res/: do not edit\n#include \"ui_files.h\"\n\n")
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
    string(APPEND body "\nconst UiFile ui_files[] = {\n${table}};\nconst int ui_file_count = ${n};\n")
    file(CONFIGURE OUTPUT ${out_cpp} CONTENT "${body}" @ONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
endfunction()
