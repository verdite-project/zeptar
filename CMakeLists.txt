# The PC port of Shadow Tower: the decomp's game code (ST.EXE and the 36 FDAT.T map overlays) compiled
# natively for a 64-bit host, with the PS1 side (port/) under it. See docs/ARCHITECTURE.md and
# docs/BUILDING.md.
#
# Layout:
#   decomp/          git submodule of shadow-tower-decomp, pinned to one commit and compiled as is. Never
#                    edited here: PC changes the decomp needs are made upstream, then the pin is moved.
#   port/            the PS1 side: SDK replacements (port/sdk), the C GTE (port/gte), the host (port/platform)
#                    and the headers that stand in for decomp ones (port/override).
#   game/            PC-only game code compiled like the decomp's: the units the port replaces.
cmake_minimum_required(VERSION 3.21)
# Without a preset: clang where it is installed (CC/CXX or -DCMAKE_C_COMPILER still choose)
if(NOT DEFINED CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
    find_program(ST_DEFAULT_CC clang)
    if(ST_DEFAULT_CC)
        set(CMAKE_C_COMPILER ${ST_DEFAULT_CC})
    endif()
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "The build type (the presets': RelWithDebInfo)" FORCE)
endif()
project(shadow_tower_pc C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The PC port is 64-bit only")
endif()
if(MSVC AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "The game code is GNU C: build it with clang or gcc (docs/BUILDING.md)")
endif()

# ---- How the game code is compiled ---------------------------------------------------------------
# The PS1 compiler's behaviour where the game may depend on it: no type-based alias analysis, wrapping
# signed overflow, no fused multiply-add, signed char, GCC's bit-field layout (also on Windows), no
# optimising on reads past an array's end or on pointers tested after use. -fno-common keeps every
# global in .data or .bss, where the image markers (below) find it.
set(ST_GAME_FLAGS
    -fno-strict-aliasing -fwrapv -ffp-contract=off -fno-fast-math -fsigned-char -fno-common
    -fgnu89-inline -fno-delete-null-pointer-checks -fno-stack-protector)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    list(APPEND ST_GAME_FLAGS -fno-aggressive-loop-optimizations -fno-toplevel-reorder)
endif()
# No stack protector in any of the port's code (some distributions' GCC turn it on by default):
# its canary is per process, and a save state carries the game's stack, frames of host code
# included, into the next run (docs/SAVE_STATES.md).
add_compile_options(-fno-stack-protector)
if(WIN32)
    list(APPEND ST_GAME_FLAGS -mno-ms-bitfields)
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        # no .refptr indirections: the game is linked statically, and the overlays' symbols are renamed
        # (cmake/overlay_rename.cmake) without them
        list(APPEND ST_GAME_FLAGS -fno-auto-import)
    endif()
else()
    # the image markers bracket .data and .bss: keep pointer data out of .data.rel*
    list(APPEND ST_GAME_FLAGS -fno-pic -fno-pie)
endif()
# The mods' plugins can hook any function of the decomp's (port/plugins/hooks.hpp): each begins with 16 bytes that do nothing,
# which a hook writes a jump over, and only what is declared `inline` is inlined, so that a hook catches every call.
set(ST_HOOK_FLAGS)
set(ST_HOOK_EVERY_CALL_FLAGS)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(ST_HOOK_FLAGS -fpatchable-function-entry=16)
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        set(ST_HOOK_EVERY_CALL_FLAGS -fno-inline-functions -fno-inline-small-functions -fno-inline-functions-called-once
            -fno-partial-inlining -fno-ipa-cp -fno-ipa-cp-clone -fno-ipa-sra -fno-ipa-icf -fno-ipa-ra -fno-ipa-pure-const
            -fno-ipa-modref -fno-ipa-reference -fno-ipa-vrp -fno-ipa-bit-cp -fno-ipa-stack-alignment)
    else()
        set(ST_HOOK_EVERY_CALL_FLAGS -finline-hint-functions)
    endif()
endif()
# Nothing may squeeze a 64-bit pointer into 32 bits silently or call a function it has not declared.
# The exceptions still in the game are listed in docs/ARCHITECTURE.md ("Known 64-bit gaps").
set(ST_GAME_ERRORS
    -Werror=int-to-pointer-cast -Werror=implicit-function-declaration -Werror=implicit-int
    -Werror=int-conversion)
set(ST_GAME_WARNINGS -Wno-unused-but-set-variable -Wno-unused-variable -Wno-unused-function
    -Wno-missing-braces -Wno-unused-value -Wno-comment -Wno-pointer-sign)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    list(APPEND ST_GAME_ERRORS -Werror=incompatible-function-pointer-types)
    list(APPEND ST_GAME_WARNINGS -Wno-parentheses-equality -Wno-array-bounds -Wno-tautological-pointer-compare
        -Wno-pointer-bool-conversion -Wno-format-security)
    # the decomp's old-style definitions (creature_take_damage, quad_add_at_depth, ...): retail's register allocation
    # needs their narrow parameter types, which a prototype would widen; valid C before C23
    list(APPEND ST_GAME_WARNINGS -Wno-deprecated-non-prototype)
endif()

# The M0 comparison with the retail game (tools/state-compare): input replay, per-frame state capture and
# the replay of a PCSX-Redux timing trace, with ST.EXE's units compiled with -finstrument-functions to count
# the main loop's stages. Test-only: a normal build has none of it (port/include/port/replay.h's stand-ins).
option(ST_STATE_COMPARE "Build the comparison with the retail game (input/timing replay, state capture)" OFF)
if(ST_STATE_COMPARE)
    add_compile_definitions(PORT_STATE_COMPARE=1)
    # the draw census (tools/draw-census): LIBGPU's addPrim and VRAM transfers report to it
    add_compile_definitions(PORT_DRAW_CENSUS=1)
endif()

# The sanitizer builds (the *-asan presets, docs/SANITIZERS.md). With address, the port also tells ASan
# about the PS1's memory: the arena, the Psy-Q heaps, the game's block heap, the scratchpad
# (port/include/port/asan.h). Not for play: about three times slower.
set(ST_SANITIZE "" CACHE STRING "Build with these sanitizers (-fsanitize=...), e.g. address,undefined")
set(ST_ASAN OFF)
if(ST_SANITIZE)
    add_compile_options(-fsanitize=${ST_SANITIZE} -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${ST_SANITIZE})
    if(ST_SANITIZE MATCHES "address")
        set(ST_ASAN ON)
        # a fake stack lives in ASan's heap, not on the game's fixed stack, which save states carry; the
        # tour collects every finding of a run (halt_on_error=0), so ASan's checks may go on after one
        add_compile_options(-fsanitize-address-use-after-return=never -fsanitize-recover=address
            -fsanitize-ignorelist=${CMAKE_SOURCE_DIR}/tools/sanitizers/asan_ignorelist.txt)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS tools/sanitizers/asan_ignorelist.txt)
        if(WIN32)
            # On COFF, ASan's dead-global stripping puts each global in a section of its own (.bss$name),
            # which the linker sorts by name: the images' markers would no longer bound their objects'
            # variables (the image_layout test). One metadata array instead keeps the link order.
            add_compile_options("SHELL:-mllvm -asan-globals-live-support=0")
        endif()
    endif()
endif()

# The parser fuzz targets with libFuzzer (docs/FUZZING.md): everything carries its coverage
option(ST_LIBFUZZER "Link the parser fuzz targets (fuzz_*) with clang's libFuzzer" OFF)
if(ST_LIBFUZZER)
    add_compile_options(-fsanitize=fuzzer-no-link)
endif()

# ---- The decomp: pinned, unedited, compiled from the submodule -------------------------------------
set(ST_DECOMP ${CMAKE_SOURCE_DIR}/decomp)
if(NOT EXISTS ${ST_DECOMP}/config/units.toml)
    message(FATAL_ERROR "decomp/ is missing: run git submodule update --init")
endif()
set(ST_SRC ${ST_DECOMP})
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ST_SRC}/config/units.toml)

include(cmake/units.cmake)
st_read_units(${ST_SRC}/config/units.toml)

# The game's include path: the port's stand-ins for decomp headers first, then the decomp's own, then the
# SDK. Game code never sees the host's headers but the compiler's own (stddef.h, stdarg.h, ...).
set(ST_GAME_INCLUDES ${CMAKE_SOURCE_DIR}/port/override ${ST_SRC}/include ${CMAKE_SOURCE_DIR}/port/sdk/include
    ${CMAKE_SOURCE_DIR}/port/include)
# NULL as a pointer, as the PS1's int 0 was pointer-sized there: it is passed through `...` (effect_spawn)
set(ST_GAME_DEFINES "NULL=((void *)0)")
# the C GTE's DMPSX packet stores (gte_stsxy3_*) write the port's LIBGPU.H POLY_* members by name
# and its headers take their fixed-width types from the compiler, not the host's <stdint.h>
list(APPEND ST_GAME_DEFINES STGTE_HAVE_LIBGPU STGTE_NO_HOST_HEADERS)
# room for the maps of mods, which the PlayStation had not (port/area_file/new_area.hpp has the same numbers)
list(APPEND ST_GAME_DEFINES AREA_WORLD_BYTES=0x80000 AREA_COLLISION_BYTES=0x20000)
# The SDK's and the game's `long` is a 32-bit word (VECTOR, MATRIX.t, player_hit's `long *`), as it
# is on Windows. On an LP64 host (Linux) the game side is compiled with long as int. Game-side code
# (the game, port/sdk, and the port/gte headers they include) therefore never includes a host header
# but the compiler's own.
if(NOT WIN32)
    list(APPEND ST_GAME_DEFINES "long=int")
endif()

function(st_game_target target)
    target_include_directories(${target} PRIVATE ${ST_GAME_INCLUDES})
    target_compile_definitions(${target} PRIVATE ${ST_GAME_DEFINES})
    target_compile_options(${target} PRIVATE ${ST_GAME_FLAGS} ${ST_GAME_ERRORS} ${ST_GAME_WARNINGS}
        ${ST_HOOK_FLAGS} ${ST_HOOK_EVERY_CALL_FLAGS}
        # retail's sources call memcpy and memset without a declaration in scope (the PS1 compiler's builtins)
        -include ${CMAKE_SOURCE_DIR}/port/sdk/include/MEMORY.H)
endfunction()

# The port's own switches for a unit, after its units.toml `defines`:
# - st.xa declares LIBC's memcpy itself with an int size (src/game/sound/xa.c): it gets the port's
#   port_memcpy_int (port/sdk/libc.c), and MEMORY.H leaves its own memcpy out of that unit.
set(ST_UNIT_PORT_DEFINES_st.xa PORT_UNIT_DECLARES_MEMCPY "memcpy=port_memcpy_int")

# Functions the port stands in front of (the Invincible cheat, game/st_cheats.c): in the source that defines one it is
# compiled as st_<name>, and the port's <name>, which every other source's calls reach, calls it. With the cheat off
# that is all it does. The header is included first, so the sources after it in the unit see the plain prototypes.
set(ST_SOURCE_PORT_HEADER_src/game/player/player_status.c game/player/player.h)
set(ST_SOURCE_PORT_RENAMES_src/game/player/player_status.c player_kill player_check_fall_death)
set(ST_SOURCE_PORT_HEADER_src/game/player/player_equipment.c game/player/player.h)
set(ST_SOURCE_PORT_RENAMES_src/game/player/player_equipment.c player_add_hp)
set(ST_SOURCE_PORT_HEADER_src/game/player/player_damage.c game/player/player.h)
set(ST_SOURCE_PORT_RENAMES_src/game/player/player_damage.c player_hit player_hit_in_radius)
set(ST_SOURCE_PORT_HEADER_src/game/effect/effect_update.c game/effect/effect.h)
set(ST_SOURCE_PORT_RENAMES_src/game/effect/effect_update.c effect_update)
# (Shot Leading, game/st_tracking.c)
set(ST_SOURCE_PORT_HEADER_src/game/creature/creature.c game/creature/creature.h)
set(ST_SOURCE_PORT_RENAMES_src/game/creature/creature.c creature_aim_shot)

# The menus' letters, which another release's disc draws its own way (game/release_text.h)
foreach(ui game versus)
    set(ST_SOURCE_PORT_HEADER_src/${ui}/ui/text.c game/ui/text.h)
    set(ST_SOURCE_PORT_RENAMES_src/${ui}/ui/text.c ui_draw_glyph ui_draw_text ui_draw_number ui_draw_number_fixed)
    set(ST_SOURCE_PORT_HEADER_src/${ui}/ui/ui_draw.c game/ui/text.h)
    set(ST_SOURCE_PORT_RENAMES_src/${ui}/ui/ui_draw.c ui_draw_image ui_draw_panel ui_draw_rect_outline)
endforeach()
# ... and its pages that release lays out in its own way (game/st_release_pages.c)
set(ST_SOURCE_PORT_HEADER_src/game/menu/menu_draw.c game/menu/menu.h)
set(ST_SOURCE_PORT_RENAMES_src/game/menu/menu_draw.c menu_area_info_draw)
set(ST_SOURCE_PORT_HEADER_src/game/menu/creature_book_draw.c game/menu/menu.h)
set(ST_SOURCE_PORT_RENAMES_src/game/menu/creature_book_draw.c menu_creature_book_draw)
# ... and a fight's banners and names (game/units/vs/vs_release_hud.c)
set(ST_SOURCE_PORT_HEADER_src/versus/ui/round_hud.c versus/ui/ui.h)
set(ST_SOURCE_PORT_RENAMES_src/versus/ui/round_hud.c hud_draw_banner hud_draw_fighter_names round_draw_opening)

# - st.player: player_update.c's calls to the hands' and the steps' updates, defined in the unit's sources before it,
#   go by game/st_seam_fight.c (a seamless door's other side): its header comes before that source, macros and all.
set(ST_UNIT_PORT_BEFORE_st.player src/game/player/player_update.c port/seam_player.h)

# Each unit is compiled as one translation unit, like kf's build/gen/tu/: a wrapper that includes its
# sources in link order. A unit's `defines` are its wrapper's.
set(ST_TU_DIR ${CMAKE_BINARY_DIR}/gen/tu)
function(st_unit_wrapper unit out)
    string(MAKE_C_IDENTIFIER "${unit}" stem)
    set(path ${ST_TU_DIR}/${stem}.c)
    set(text "/* generated from decomp/config/units.toml, unit ${unit} */\n")
    foreach(def IN LISTS ST_UNIT_${unit}_DEFINES ST_UNIT_PORT_DEFINES_${unit})
        if(def MATCHES "^([^=]+)=(.*)$")
            string(APPEND text "#define ${CMAKE_MATCH_1} ${CMAKE_MATCH_2}\n")
        else()
            string(APPEND text "#define ${def} 1\n")
        endif()
    endforeach()
    foreach(src IN LISTS ST_UNIT_${unit}_SOURCES)
        set(undefs)
        if(ST_UNIT_PORT_BEFORE_${unit})
            list(GET ST_UNIT_PORT_BEFORE_${unit} 0 before)
            if(src STREQUAL before)
                list(GET ST_UNIT_PORT_BEFORE_${unit} 1 header)
                string(APPEND text "#include <${header}>\n")
            endif()
        endif()
        if(DEFINED ST_SOURCE_PORT_RENAMES_${src})
            string(APPEND text "#include <${ST_SOURCE_PORT_HEADER_${src}}>\n")
            foreach(name IN LISTS ST_SOURCE_PORT_RENAMES_${src})
                string(APPEND text "#define ${name} st_${name}\n")
                string(APPEND undefs "#undef ${name}\n")
            endforeach()
        endif()
        string(APPEND text "#include \"${ST_SRC}/${src}\"\n${undefs}")
    endforeach()
    file(CONFIGURE OUTPUT ${path} CONTENT "${text}" @ONLY)
    set(${out} ${path} PARENT_SCOPE)
endfunction()

# ---- ST.EXE -------------------------------------------------------------------------------------
# Every ST.EXE unit but the ones the port replaces (game/units/): the link-time bounds of the overlay
# area become host pointers into the main-RAM arena.
set(ST_REPLACED_UNITS st.rdata_bss_bounds)
set(ST_GAME_SOURCES)
foreach(unit IN LISTS ST_IMAGE_UNITS_ST_EXE)
    if(unit IN_LIST ST_REPLACED_UNITS)
        continue()
    endif()
    st_unit_wrapper(${unit} wrapper)
    list(APPEND ST_GAME_SOURCES ${wrapper})
endforeach()
list(APPEND ST_GAME_SOURCES game/units/st/rdata_bss_bounds.c)
add_library(st_game OBJECT ${ST_GAME_SOURCES})
st_game_target(st_game)
# the timing replay counts the main loop's stages as the main thread enters them (port/sdk/timing.c)
if(ST_STATE_COMPARE)
    target_compile_options(st_game PRIVATE -finstrument-functions)
endif()
# ST's main is called by the program state machine (port/platform/programs.c)
set_source_files_properties(${ST_TU_DIR}/st_main.c PROPERTIES COMPILE_DEFINITIONS "main=st_main")
# the item page, which Item Categories opens (game/st_item_categories.c has the function the pause menu calls)
set_source_files_properties(${ST_TU_DIR}/st_menu.c PROPERTIES
    COMPILE_DEFINITIONS "menu_use_item_run=menu_use_item_page_run;menu_equip_info_run=menu_equip_info_page_run")
# EQUIP's screen and the equip info's frame, which Merged Equipment stands in for (game/st_merged_equip.c)
set_source_files_properties(${ST_TU_DIR}/st_menu_equip_arrange.c PROPERTIES
    COMPILE_DEFINITIONS "menu_equip_run=menu_equip_slots_run")
set_source_files_properties(${ST_TU_DIR}/st_render.c PROPERTIES
    COMPILE_DEFINITIONS "menu_equip_info_draw=menu_equip_info_page_draw")
# fade_run_frames' pictures (its unit's one call of world_render_frame), which Quick Interactions hurries
# (game/st_quick_interactions.c)
set_source_files_properties(${ST_TU_DIR}/st_objects.c PROPERTIES
    COMPILE_DEFINITIONS "world_render_frame=st_fade_render_frame")
# the disc reads and the vblank's look at the pad, for the pause menu's reads as you move in a page (game/st_menu_reads.c)
set_source_files_properties(${ST_TU_DIR}/st_cd.c PROPERTIES COMPILE_DEFINITIONS "CdControlB=st_read_control")
set_source_files_properties(${ST_TU_DIR}/st_cdreq.c PROPERTIES COMPILE_DEFINITIONS "pad_read=st_menu_pad_read")
# creature_talk's frames, between which a talk goes on with the speaker's next line (game/st_quick_interactions.c)
set_source_files_properties(${ST_TU_DIR}/st_xa_talk.c PROPERTIES
    COMPILE_DEFINITIONS "world_run_frame=st_talk_run_frame")

# ---- The FDAT overlays --------------------------------------------------------------------------
# Every overlay defines the same names (maps/common's 21 creature functions, map_restore_progress, ...).
# Each overlay's objects get their defined symbols prefixed (fdat_012_...) after compiling, by
# cmake/overlay_rename.cmake, so the 36 link into one program. See docs/ARCHITECTURE.md.
get_filename_component(ST_COMPILER_DIR ${CMAKE_C_COMPILER} DIRECTORY)
find_program(ST_OBJCOPY NAMES llvm-objcopy objcopy HINTS ${ST_COMPILER_DIR})
find_program(ST_NM NAMES llvm-nm nm HINTS ${ST_COMPILER_DIR})
if(NOT ST_OBJCOPY OR NOT ST_NM)
    message(FATAL_ERROR "objcopy and nm (llvm's or binutils') are needed to link the overlays")
endif()
set(ST_OVERLAYS)
set(ST_OVERLAY_OBJECTS)
get_cmake_property(all_vars VARIABLES)
foreach(var IN LISTS all_vars)
    if(var MATCHES "^ST_IMAGE_UNITS_FDAT_([0-9][0-9][0-9])_BIN$")
        list(APPEND ST_OVERLAYS ${CMAKE_MATCH_1})
    endif()
endforeach()
list(SORT ST_OVERLAYS)
list(LENGTH ST_OVERLAYS ST_OVERLAY_COUNT)
if(NOT ST_OVERLAY_COUNT EQUAL 36)
    message(FATAL_ERROR "units.toml names ${ST_OVERLAY_COUNT} FDAT overlays, not 36")
endif()
foreach(n IN LISTS ST_OVERLAYS)
    set(sources)
    foreach(unit IN LISTS ST_IMAGE_UNITS_FDAT_${n}_BIN)
        st_unit_wrapper(${unit} wrapper)
        list(APPEND sources ${wrapper})
    endforeach()
    add_library(fdat_${n} OBJECT ${sources})
    if(ST_ASAN AND NOT WIN32 AND CMAKE_C_COMPILER_ID MATCHES "Clang")
        # On ELF, ASan would put a file's static variable in a COMDAT group named after it and its unit. The
        # shops' overlays (442, 452, 462, 472) are the same source, so the linker kept one shop's group and
        # dropped the variables the others still use.
        target_compile_options(fdat_${n} PRIVATE -fno-sanitize-address-globals-dead-stripping)
    endif()
    st_game_target(fdat_${n})
    # renamed copies of the objects, in the same order
    set(renamed)
    list(LENGTH sources count)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
        list(APPEND renamed ${CMAKE_BINARY_DIR}/overlays/fdat_${n}/u${i}${CMAKE_C_OUTPUT_EXTENSION})
    endforeach()
    add_custom_command(OUTPUT ${renamed}
        COMMAND ${CMAKE_COMMAND} -DNM=${ST_NM} -DOBJCOPY=${ST_OBJCOPY} -DPREFIX=fdat_${n}_
            "-DOBJECTS=$<TARGET_OBJECTS:fdat_${n}>" "-DOUTPUTS=${renamed}"
            -DMAP=${CMAKE_BINARY_DIR}/overlays/fdat_${n}/symbols.map
            -P ${CMAKE_SOURCE_DIR}/cmake/overlay_rename.cmake
        DEPENDS fdat_${n} $<TARGET_OBJECTS:fdat_${n}> ${CMAKE_SOURCE_DIR}/cmake/overlay_rename.cmake
        COMMENT "Prefixing FDAT_${n}.BIN's symbols with fdat_${n}_"
        VERBATIM)
    set_source_files_properties(${renamed} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    set(ST_OVERLAY_${n}_OBJECTS ${renamed})
endforeach()

# ---- The front-end programs -----------------------------------------------------------------------
# STR.EXE (the boot movies), TITLE.EXE, OPTXT.EXE (the opening text) and END.EXE (the ending) were each
# linked at 0x80011000 and loaded by PSX.EXE in turn, so their names collide with each other's and with
# ST.EXE's (main, display, next_program, ...). As with the overlays, each program's defined symbols get a
# prefix after compiling (prg_title_main, prg_title_display, ...); game/st_programs.c runs them.
# VS.EXE's link-time heap bounds are replaced like ST.EXE's (game/units/vs/).
set(ST_FRONTEND_PROGRAMS str title optxt end vs)
set(ST_REPLACED_UNITS_VS vs.rdata_bss_bounds)
foreach(prg IN LISTS ST_FRONTEND_PROGRAMS)
    string(TOUPPER "${prg}" PRG)
    set(sources)
    foreach(unit IN LISTS ST_IMAGE_UNITS_${PRG}_EXE)
        if(unit IN_LIST ST_REPLACED_UNITS_${PRG})
            list(APPEND sources ${CMAKE_SOURCE_DIR}/game/units/${prg}/rdata_bss_bounds.c)
            continue()
        endif()
        st_unit_wrapper(${unit} wrapper)
        list(APPEND sources ${wrapper})
    endforeach()
    if(prg STREQUAL "vs")
        # the port's load and save screens in place of VS.EXE's card screens, its setup page's additions and the
        # computer opponent
        list(APPEND sources ${CMAKE_SOURCE_DIR}/game/units/vs/vs_saves.c ${CMAKE_SOURCE_DIR}/game/units/vs/vs_menu.c
            ${CMAKE_SOURCE_DIR}/game/units/vs/vs_cpu.c ${CMAKE_SOURCE_DIR}/game/units/vs/vs_render.c
            ${CMAKE_SOURCE_DIR}/game/units/vs/vs_rules.c ${CMAKE_SOURCE_DIR}/game/units/vs/vs_2d.c
            ${CMAKE_SOURCE_DIR}/game/units/vs/vs_mouse.c ${CMAKE_SOURCE_DIR}/game/units/vs/vs_moves.c ${CMAKE_SOURCE_DIR}/game/units/vs/vs_pause.c ${CMAKE_SOURCE_DIR}/game/units/vs/vs_balance.c
            ${CMAKE_SOURCE_DIR}/game/units/vs/vs_league.c
            ${CMAKE_SOURCE_DIR}/game/units/vs/vs_release.c ${CMAKE_SOURCE_DIR}/game/units/vs/vs_release_hud.c
            ${CMAKE_SOURCE_DIR}/game/release_text.c ${CMAKE_SOURCE_DIR}/game/release_book.c
            ${CMAKE_SOURCE_DIR}/game/release_card.c)
        # its words' grid and the page they are on, which another release's disc lays out its own way
        set_source_files_properties(${ST_TU_DIR}/vs_cd_read.c PROPERTIES
            COMPILE_DEFINITIONS "cd_read_member=st_cd_read_member")
        set_source_files_properties(${ST_TU_DIR}/vs_ui_cell_grid.c PROPERTIES
            COMPILE_DEFINITIONS "ui_draw_cell_grid=st_ui_draw_cell_grid")
        set_source_files_properties(${ST_TU_DIR}/vs_menu_creature_book_entry.c PROPERTIES
            COMPILE_DEFINITIONS "menu_creature_book_draw_entry=st_menu_creature_book_draw_entry")
    endif()
    if(NOT sources)
        message(FATAL_ERROR "units.toml names no unit of ${PRG}.EXE")
    endif()
    add_library(prg_${prg} OBJECT ${sources})
    st_game_target(prg_${prg})
    set(renamed)
    list(LENGTH sources count)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
        list(APPEND renamed ${CMAKE_BINARY_DIR}/programs/${prg}/u${i}${CMAKE_C_OUTPUT_EXTENSION})
    endforeach()
    add_custom_command(OUTPUT ${renamed}
        COMMAND ${CMAKE_COMMAND} -DNM=${ST_NM} -DOBJCOPY=${ST_OBJCOPY} -DPREFIX=prg_${prg}_
            "-DOBJECTS=$<TARGET_OBJECTS:prg_${prg}>" "-DOUTPUTS=${renamed}"
            -DMAP=${CMAKE_BINARY_DIR}/programs/${prg}/symbols.map
            -P ${CMAKE_SOURCE_DIR}/cmake/overlay_rename.cmake
        DEPENDS prg_${prg} $<TARGET_OBJECTS:prg_${prg}> ${CMAKE_SOURCE_DIR}/cmake/overlay_rename.cmake
        COMMENT "Prefixing ${PRG}.EXE's symbols with prg_${prg}_"
        VERBATIM)
    set_source_files_properties(${renamed} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    set(ST_PROGRAM_${prg}_OBJECTS ${renamed})
endforeach()

# ---- Image markers -------------------------------------------------------------------------------
# A program or overlay is reloaded from disc on the PS1, so its .data and .bss start over each time it
# is run. Here each image's objects are linked between two marker objects (port/platform/image_marker.c)
# whose variables bound its .data and .bss; port/platform/images.c keeps a pristine copy of .data and
# puts it back (and clears .bss) when the image is "loaded". The linkers lay out sections in the
# order of the objects on the command line (no -fdata-sections, no LTO for these).
set(ST_IMAGES st)
foreach(prg IN LISTS ST_FRONTEND_PROGRAMS)
    list(APPEND ST_IMAGES prg_${prg})
endforeach()
foreach(n IN LISTS ST_OVERLAYS)
    list(APPEND ST_IMAGES fdat_${n})
endforeach()
set(ST_LINK_OBJECTS)
foreach(image IN LISTS ST_IMAGES)
    foreach(edge begin end)
        add_library(marker_${image}_${edge} OBJECT port/platform/image_marker.c)
        target_compile_definitions(marker_${image}_${edge} PRIVATE PORT_IMAGE=${image} PORT_IMAGE_EDGE_${edge})
        target_compile_options(marker_${image}_${edge} PRIVATE -fno-common)
    endforeach()
    list(APPEND ST_LINK_OBJECTS $<TARGET_OBJECTS:marker_${image}_begin>)
    if(image STREQUAL "st")
        list(APPEND ST_LINK_OBJECTS $<TARGET_OBJECTS:st_game>)
    elseif(image MATCHES "^prg_(.+)$")
        list(APPEND ST_LINK_OBJECTS ${ST_PROGRAM_${CMAKE_MATCH_1}_OBJECTS})
    else()
        string(REPLACE "fdat_" "" n ${image})
        list(APPEND ST_LINK_OBJECTS ${ST_OVERLAY_${n}_OBJECTS})
    endif()
    list(APPEND ST_LINK_OBJECTS $<TARGET_OBJECTS:marker_${image}_end>)
endforeach()

# the overlay table: one entry per overlay, from its renamed FdatHeader (game/st_overlay.c)
set(text "/* generated by CMakeLists.txt: the FDAT overlays and their images */\n")
string(APPEND text "#include <port/overlays.h>\n\n")
foreach(n IN LISTS ST_OVERLAYS)
    string(APPEND text "extern const unsigned char fdat_${n}_fdat_header[];\n")
endforeach()
string(APPEND text "\nconst PortOverlay port_overlays[] = {\n")
foreach(n IN LISTS ST_OVERLAYS)
    math(EXPR number "1${n} - 1000")
    math(EXPR area "${number} / 10")
    string(APPEND text "    { ${number}, ${area}, \"FDAT_${n}.BIN\", fdat_${n}_fdat_header, \"fdat_${n}\" },\n")
endforeach()
string(APPEND text "};\nconst int port_overlay_count = ${ST_OVERLAY_COUNT};\n")
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/gen/overlay_table.c CONTENT "${text}" @ONLY)

set(text "/* generated by CMakeLists.txt: the images whose data is reset on load */\n")
string(APPEND text "#include <port/images.h>\n\n")
foreach(image IN LISTS ST_IMAGES)
    foreach(what data_begin data_end bss_begin bss_end)
        string(APPEND text "extern unsigned char port_image_${image}_${what}[];\n")
    endforeach()
endforeach()
string(APPEND text "\nPortImage port_images[] = {\n")
foreach(image IN LISTS ST_IMAGES)
    string(APPEND text "    { \"${image}\", port_image_${image}_data_begin, port_image_${image}_data_end, "
        "port_image_${image}_bss_begin, port_image_${image}_bss_end, 0 },\n")
endforeach()
list(LENGTH ST_IMAGES image_count)
string(APPEND text "};\nconst int port_image_count = ${image_count};\n")
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/gen/image_table.c CONTENT "${text}" @ONLY)

# ---- The PS1 side ----------------------------------------------------------------------------------
# port/sdk is compiled like the game (it sees the game's headers and the SDK's, not the host's);
# port/platform is host code and sees only the host's headers and port/include.
enable_testing()

# port/gte: the C GTE, LIBGTE and the DMPSX macros (st_gte, with its own unit tests). Its headers are
# included by game code through port/sdk/include/{INLINE_C,GTEMAC,LIBGTE}.H; its .c files are host code
# with fixed-width types. With the port's LIBGPU.H, RCpoly* and gte_stsxy3_* write the POLY_* records by
# member name; primitives are linked into ordering tables through stgte_prim_addr, which port/sdk/gpu.c
# points at the same 24-bit link setaddr() stores.
set(ST_GTE_LIBGPU_INCLUDE_DIR ${CMAKE_SOURCE_DIR}/port/sdk/include CACHE PATH
    "Directory containing the port's LIBGPU.H (port/gte)" FORCE)
add_subdirectory(port/gte)

# port/mdec: the MDEC model and the movies' bitstream decoder (LIBPRESS, port/sdk/press.c; host code
# with a header game code can include). port/movie: XA audio decoding and its route to the audio
# output (port/audio). docs/FRONTEND_AND_MOVIES.md.
add_subdirectory(port/mdec)
add_library(st_movie STATIC port/movie/xa_adpcm.c port/movie/xa_out.c)
target_include_directories(st_movie PUBLIC port/include)
target_compile_options(st_movie PRIVATE -Wall -Wextra -Wno-unused-parameter)
# the XA streams go to port/audio's audio_stream_* (into the SPU's CD input; st_audio, below)
target_include_directories(st_movie PRIVATE port/audio)
add_executable(st_xa_test port/movie/tests/test_xa.c port/movie/xa_adpcm.c)
add_test(NAME st_xa_test COMMAND st_xa_test)
add_executable(st_intro_skip_test port/sdk/tests/test_intro_skip.c port/sdk/intro_skip.c)
target_compile_options(st_intro_skip_test PRIVATE -Wall -Wextra)
add_test(NAME st_intro_skip_test COMMAND st_intro_skip_test)
# the game's speed as whole vblanks (docs/GAMEPLAY.md "Game speed"): every percent exact, the seconds of the timers
add_executable(st_tick_clock_test port/sdk/tests/test_tick_clock.c port/sdk/tick_clock.c)
target_include_directories(st_tick_clock_test PRIVATE port/include)
target_compile_options(st_tick_clock_test PRIVATE -Wall -Wextra)
if(UNIX)
    target_link_libraries(st_tick_clock_test PRIVATE m)
endif()
add_test(NAME st_tick_clock_test COMMAND st_tick_clock_test)
add_executable(st_menu_load_test port/sdk/tests/test_menu_load.c port/sdk/menu_load.c)
target_compile_options(st_menu_load_test PRIVATE -Wall -Wextra)
add_test(NAME st_menu_load_test COMMAND st_menu_load_test)

add_library(st_sdk STATIC
    port/sdk/api.c
    port/sdk/card.c
    port/sdk/cd.c
    port/sdk/cd_stream.c
    port/sdk/etc.c
    port/sdk/gpu.c
    port/sdk/heap.c
    port/sdk/intro_skip.c
    port/sdk/menu_load.c
    port/sdk/libc.c
    port/sdk/pad.c
    port/sdk/pad_etc.c
    port/sdk/tick_clock.c
    port/sdk/press.c
    port/sdk/snd.c
    game/st_creature_types.c
    game/st_overlay.c
    game/st_programs.c
    game/st_quicksave.c
    game/st_setup_preview.c
    game/st_saves.c
    game/st_teleport.c
    game/st_fdat.c
    game/st_automap.c
    game/st_release.c
    game/st_release_pages.c
    game/release_text.c
    game/release_book.c
    game/release_card.c
    port/menu/release_text.c
    game/st_status_hud.c
    game/st_hud_fade.c
    game/st_controls.c
    game/st_quick_items.c
    game/st_cinematic.c
    game/st_menu_mouse.c
    game/st_auto_key.c
    game/st_items.c
    game/st_new_game.c
    game/st_new_game_plus.c
    game/st_area_light.c
    game/st_magic.c
    game/st_area_room.c
    game/st_mod_menu.c
    game/st_shots.c
    game/st_gear.c
    game/st_ailments.c
    game/st_player_moves.c
    game/st_new_areas.c
    game/st_mods.c
    game/st_scripts.c
    game/st_cheats.c
    game/st_run.c
    game/st_tracking.c
    game/st_use_item.c
    game/st_item_categories.c
    game/st_quick_interactions.c
    port/menu/item_categories.c
    game/st_merged_equip.c
    game/st_menu_reads.c
    port/menu/merged_equip.c
    port/menu/page_words.c
    port/menu/menu_glide.c
    game/st_fx_test.c
    game/st_duel_test.c
    game/st_void_hall.c
    game/st_seam.c
    game/st_seam_fight.c
    game/st_seam_frame.c
    game/st_shaft.c
    game/st_stats.c
    game/st_menu_sounds.c
    game/st_footsteps.c
    game/st_story.c
    game/st_title.c
    port/stats/stats_model.c
    game/render/st_render_world.c
    game/render/st_render_model.c
    game/render/st_render_fix.c
    ${CMAKE_BINARY_DIR}/gen/overlay_table.c)
if(ST_ASAN)
    target_sources(st_sdk PRIVATE game/st_asan_heap.c)
endif()
if(ST_STATE_COMPARE)
    target_sources(st_sdk PRIVATE port/sdk/timing.c game/st_state_watch.c game/st_timing_stages.c
        game/st_draw_census_cursor.c)
endif()
st_game_target(st_sdk)

# port/render's VRAM store and PNG writer (host code with game-safe headers): the game's texture memory,
# which LIBGPU's transfers land in and the M1 oracle draws into; it outlives the oracle (docs/M2_CORE.md)
add_library(st_render_core OBJECT port/render/vram_store.c port/render/render_png.c)
target_include_directories(st_render_core PUBLIC port/include)
target_compile_options(st_render_core PRIVATE -Wall -Wextra -Wno-unused-parameter)

# port/gpu: the M1 reference renderer (TEMPORARY, port/gpu/README.md): a software PS1 GPU that LIBGPU
# (port/sdk/gpu.c) draws into. Host code. Deleted once the M2 renderer draws everything.
add_library(st_gpu OBJECT
    port/gpu/dump.c
    port/gpu/gp0.c
    port/gpu/gpu_link.c
    port/gpu/raster.c)
target_include_directories(st_gpu PUBLIC port/include)
target_compile_options(st_gpu PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_executable(st_gpu_test port/gpu/tests/test_raster.c $<TARGET_OBJECTS:st_gpu> $<TARGET_OBJECTS:st_render_core>)
target_include_directories(st_gpu_test PRIVATE port/include)
# LIBGPU's VRAM clears (port/sdk/gpu.c, compiled like the game) on the reference renderer
add_library(st_libgpu_test_sdk OBJECT port/sdk/gpu.c port/sdk/menu_load.c)
st_game_target(st_libgpu_test_sdk)
add_executable(st_libgpu_test port/sdk/tests/test_libgpu.c $<TARGET_OBJECTS:st_libgpu_test_sdk>
    $<TARGET_OBJECTS:st_gpu> $<TARGET_OBJECTS:st_render_core>)
if(ST_STATE_COMPARE)
    target_sources(st_libgpu_test PRIVATE port/sdk/tests/census_stub.c)
endif()
target_include_directories(st_libgpu_test PRIVATE port/include)
target_link_libraries(st_libgpu_test PRIVATE st_gte)
if(NOT WIN32)
    target_link_options(st_libgpu_test PRIVATE -no-pie) # gpu.c is compiled like the game: -fno-pie
endif()

# port/platform: SDL3 (cmake/sdl3.cmake), the window and GL context, input, the frame shown. Without SDL3
# (-DST_SDL3=OFF) the program is headless only.
option(ST_SDL3 "Build the platform layer on SDL3 (window, GL, input); OFF: headless only" ON)
if(ST_SDL3)
    include(cmake/sdl3.cmake)
endif()

# port/spu (the SPU) and port/audio (the output, the mixer and the streams; SDL3's audio when ST_SDL3)
add_subdirectory(port/spu)
add_subdirectory(port/audio)
target_include_directories(st_sdk PRIVATE port/spu port/audio)
# the clocks of the sound: XA through the CD input without gaps, the device fed without drops or
# underruns (port/audio/tests/test_audio.c; never opens a device)
add_executable(st_audio_test port/audio/tests/test_audio.c)
target_link_libraries(st_audio_test PRIVATE st_audio st_spu)
target_compile_options(st_audio_test PRIVATE -Wall -Wextra)
if(NOT WIN32)
    target_link_libraries(st_audio_test PRIVATE m)
endif()
add_test(NAME st_audio_test COMMAND st_audio_test)
add_executable(st_wav_check port/audio/tests/wav_check.c)
target_compile_options(st_wav_check PRIVATE -Wall -Wextra)
if(NOT WIN32)
    target_link_libraries(st_wav_check PRIVATE m)
endif()

# port/render: the native renderer (M2; docs/M2_CORE.md, docs/M2_RENDERER_PLAN.md). st_render: frame
# records, the record -> draw pipeline, the emitters, picture comparison and the GL 3.3 / GLES 3.0
# backend (with SDL3); render.c (options, presentation, dumps, the in-game comparison) is part of the
# platform layer.
add_library(st_render OBJECT
    port/render/render_compare.c
    port/render/render_emitters.c
    port/render/render_world.c
    port/render/render_model.c
    port/render/render_2d.c
    port/render/render_points.c
    port/render/render_status_row.c
    port/render/render_mesh.c
    port/render/render_frame.c
    port/render/render_interp.c
    port/render/render_skeleton.c
    port/platform/cinematic_math.c
    port/render/render_texanim.c
    port/render/render_pipeline.c)
if(ST_SDL3)
    target_sources(st_render PRIVATE port/render/render_gl.c)
    target_link_libraries(st_render PUBLIC SDL3::SDL3)
    # the code the GL backend shares with Vulkan's shaders (port/render/vk/shaders: the CRT filter, the occlusion's
    # distances and its pass) as C strings: gen/<name>_glsl.h, each written again when its file changes (CMake runs
    # again)
    foreach(name crt ao_z ao_main)
        set(glsl ${CMAKE_SOURCE_DIR}/port/render/vk/shaders/${name}.glsl)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${glsl})
        file(READ ${glsl} glsl_src)
        string(REPLACE "\r" "" glsl_src "${glsl_src}")
        string(REPLACE "\\" "\\\\" glsl_src "${glsl_src}")
        string(REPLACE "\"" "\\\"" glsl_src "${glsl_src}")
        string(REPLACE "\n" "\\n\"\n    \"" glsl_src "${glsl_src}")
        file(WRITE ${CMAKE_BINARY_DIR}/gen/${name}_glsl.h.new
            "/* written by CMakeLists.txt from port/render/vk/shaders/${name}.glsl */\nstatic const char ${name}_glsl[] =\n    \"${glsl_src}\";\n")
        configure_file(${CMAKE_BINARY_DIR}/gen/${name}_glsl.h.new ${CMAKE_BINARY_DIR}/gen/${name}_glsl.h COPYONLY)
    endforeach()
    set_source_files_properties(port/render/render_gl.c PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_BINARY_DIR}/gen)
endif()
target_include_directories(st_render PUBLIC port/include)
target_compile_options(st_render PRIVATE -Wall -Wextra -Wno-unused-parameter)

# port/render/vk: the Vulkan 1.1 backend (docs/VULKAN.md), chosen with gpu = vulkan. It needs SDL3, Vulkan's
# headers and glslangValidator (the shaders are compiled to SPIR-V and built in); the Vulkan loader is found at
# run time through SDL, so nothing more is linked. On Windows cmake/vulkan.cmake fetches them when they are missing;
# on Linux the program is then built with GL only.
option(ST_VULKAN "Build the native renderer's Vulkan backend (Vulkan headers and glslangValidator)" ON)
if(ST_VULKAN AND ST_SDL3)
    include(cmake/vulkan.cmake) # (sets ST_VULKAN to OFF when something is missing)
else()
    set(ST_VULKAN OFF)
endif()
if(ST_VULKAN)
    message(STATUS "Vulkan backend: on (${ST_GLSLANG})")
    set(ST_VK_SHADER_DIR ${CMAKE_SOURCE_DIR}/port/render/vk/shaders)
    set(ST_VK_SHADER_OUT ${CMAKE_BINARY_DIR}/gen/vk_shaders)
    set(ST_VK_SHADER_HEADERS)
    # each: source, symbol, glslang's extra options
    foreach(spec "scene.vert|scene_vert|" "scene.frag|scene_frag|" "quad.vert|quad_vert|" "image.frag|image_frag|"
            "vram.frag|vram_frag|" "ao_depth.frag|ao_depth_frag|" "ao_down.frag|ao_down_frag|" "ao.frag|ao_frag|"
            "ao_blur.frag|ao_blur_frag|" "ao_apply.frag|ao_apply_frag|" "look.frag|look_frag|"
            "depth_copy.frag|depth_copy_frag|" "depth_copy.frag|depth_copy_ms_frag|-DMS" "crt.frag|crt_frag|")
        string(REPLACE "|" ";" parts "${spec}")
        list(GET parts 0 source)
        list(GET parts 1 symbol)
        list(LENGTH parts n)
        set(extra)
        if(n GREATER 2)
            list(GET parts 2 extra)
        endif()
        add_custom_command(OUTPUT ${ST_VK_SHADER_OUT}/${symbol}.h
            COMMAND ${CMAKE_COMMAND} -E make_directory ${ST_VK_SHADER_OUT}
            COMMAND ${ST_GLSLANG} --quiet -V --target-env vulkan1.1 ${extra} --vn ${symbol} -o ${ST_VK_SHADER_OUT}/${symbol}.h
                ${ST_VK_SHADER_DIR}/${source}
            DEPENDS ${ST_VK_SHADER_DIR}/${source} ${ST_VK_SHADER_DIR}/scene.glsl ${ST_VK_SHADER_DIR}/quad.glsl
                ${ST_VK_SHADER_DIR}/crt.glsl ${ST_VK_SHADER_DIR}/ao_z.glsl ${ST_VK_SHADER_DIR}/ao_main.glsl
            COMMENT "SPIR-V ${symbol}" VERBATIM)
        list(APPEND ST_VK_SHADER_HEADERS ${ST_VK_SHADER_OUT}/${symbol}.h)
    endforeach()
    target_sources(st_render PRIVATE port/render/vk/vk_device.c port/render/vk/vk_window.c port/render/vk/vk_cache.c port/render/vk/vk_backend.c
        ${ST_VK_SHADER_HEADERS})
    set_source_files_properties(port/render/vk/vk_backend.c PROPERTIES INCLUDE_DIRECTORIES ${ST_VK_SHADER_OUT})
    target_link_libraries(st_render PUBLIC Vulkan::Headers)
    target_compile_definitions(st_render PUBLIC ST_HAVE_VULKAN=1)
endif()

# cJSON (MIT, third_party/cjson): the launcher's GitHub answers and update.json, the game's update notice, the mods'
# mod.json
add_library(st_cjson STATIC third_party/cjson/cJSON.c)
target_include_directories(st_cjson SYSTEM PUBLIC third_party/cjson)
target_compile_options(st_cjson PRIVATE -w -O2)
# mods (port/mods, docs/MODS.md), C++20: all but mods.cpp need no game
enable_language(CXX)
# which release's disc is played (port/include/port/disc_release.h): the table alone, for all that asks it
add_library(st_disc_release STATIC port/platform/disc_release.c)
target_include_directories(st_disc_release PUBLIC port/include)
target_compile_options(st_disc_release PRIVATE -Wall -Wextra)
# the words of Zeptar's own screens in the player's language (port/include/port/ui_text.h, docs/F1_MENU.md "Languages")
file(GLOB ST_TRANSLATIONS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/port/text/japanese*.cpp)
add_library(st_ui_text STATIC port/text/ui_text.cpp port/text/menu_language.c port/text/pixel_glyphs.c ${ST_TRANSLATIONS})
target_include_directories(st_ui_text PUBLIC port/include port/text)
target_link_libraries(st_ui_text PUBLIC st_disc_release)
set_target_properties(st_ui_text PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_ui_text PRIVATE -Wall -Wextra -Wshadow)
add_library(st_mods_core STATIC port/mods/archive.cpp port/mods/delta.cpp port/mods/disc_files.cpp port/mods/mod_list.cpp port/mods/mod_settings.cpp port/mods/mod_pages.cpp
    port/mods/added_textures.cpp port/mods/held_weapon.cpp port/mods/message_table.cpp port/mods/model_parts.cpp port/mods/mod_package.cpp port/mods/zip_file.cpp
    port/mods/new_items.cpp port/mods/kept_items.cpp port/mods/new_areas.cpp port/mods/new_magic.cpp port/mods/tim_colours.cpp port/mods/new_game.cpp
    port/mods/area_light.cpp
    port/mods/keys.cpp port/mods/new_creatures.cpp port/mods/book_pages.cpp port/mods/shot_model.cpp port/mods/kept_things.cpp)
target_include_directories(st_mods_core PUBLIC port/mods port/include)
target_link_libraries(st_mods_core PUBLIC st_area_core st_cjson st_disc_release)
set_target_properties(st_mods_core PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_core PRIVATE -Wall -Wextra -Wshadow)
# an area's lists (port/area_file, docs/AREA_FILES.md), C++20: the mods' changes to them and the editor's export
add_library(st_area_core STATIC port/area_file/area_changes.cpp port/area_file/area_file.cpp
    port/area_file/area_images.cpp port/area_file/area_models.cpp port/area_file/glb_file.cpp
    port/area_file/new_area.cpp port/area_file/area_map.cpp)
target_include_directories(st_area_core PUBLIC port/area_file port/include)
target_link_libraries(st_area_core PUBLIC st_cjson)
set_target_properties(st_area_core PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_area_core PRIVATE -Wall -Wextra -Wshadow)
# mods' native code (port/plugins, docs/MODS.md "Native code"), C++20
add_library(st_plugins_core STATIC port/plugins/hooks.cpp)
target_include_directories(st_plugins_core PUBLIC port/plugins port/include)
set_target_properties(st_plugins_core PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_plugins_core PRIVATE -Wall -Wextra -Wshadow)
# mods' scripts (port/scripts, docs/MODS.md "Scripts"), C++20: the project they run in, made of plain files, and Godot run
# from libverdot, which is loaded only when a mod has scripts
add_library(st_scripts_core STATIC port/scripts/scripts_project.cpp port/scripts/own_folder.cpp
    port/scripts/godot_runtime.cpp)
target_include_directories(st_scripts_core PUBLIC port/scripts port/include)
target_include_directories(st_scripts_core SYSTEM PRIVATE third_party/libgodot)
set_target_properties(st_scripts_core PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_scripts_core PRIVATE -Wall -Wextra -Wshadow)
find_package(Threads REQUIRED)
target_link_libraries(st_scripts_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
add_library(st_platform STATIC
    port/platform/menu_sound.c
    port/platform/menu_sound_finish.c
    port/automap/automap.c
    port/automap/automap_fog.c
    port/automap/automap_guide.c
    port/automap/automap_label.c
    port/automap/automap_markers.c
    port/automap/automap_plan.c
    port/automap/automap_tower.c
    port/automap/status_hud.c
    port/platform/data_dir.c
    port/platform/disc.c
    port/platform/disc_check.c
    port/platform/disc_fixes.c
    port/platform/disc_image.c
    port/platform/disc_release_read.c
    port/platform/voice_disc.c
    port/platform/fiber.c
    port/platform/host.c
    port/platform/images.c
    port/platform/lz4_block.c
    port/platform/memory.c
    port/platform/names.c
    port/platform/names_glyphs.c
    port/platform/osd.c
    port/platform/hud_fade.c
    port/platform/screen_texts.c
    port/platform/keys.c
    port/platform/areas.c
    port/platform/quicksave.c
    port/platform/sticks.c
    port/platform/enemy_tracking.c
    port/platform/quick_interactions.c
    port/platform/save_slots.c
    port/platform/save_file.c
    port/platform/mods_part.c
    port/platform/saves.c
    port/platform/versus.c
    port/platform/gameplay.c
    port/platform/cheats.c
    port/platform/cinematic.c
    port/platform/fx_test.c
    port/platform/duel_test.c
    port/stats/stats_options.c
    port/music/disc_tracks.c
    port/music/versus_music.c
    port/stats/stats_creatures.c
    port/platform/run_clock.c
    port/platform/savestate.c
    port/platform/seam.c
    port/platform/setup_preview_child.c
    port/platform/state_file.c
    port/platform/stubs.c
    $<$<BOOL:${ST_ASAN}>:${CMAKE_SOURCE_DIR}/port/platform/asan.c>
    $<TARGET_OBJECTS:st_gpu>
    $<TARGET_OBJECTS:st_render_core>
    port/render/render.c
    port/render/presets.c
    $<TARGET_OBJECTS:st_render>
    ${CMAKE_BINARY_DIR}/gen/image_table.c)
# the release's version (scripts/version.sh): the launcher's updates (launcher/CMakeLists.txt) and the game's update
# notice (port/include/port/update_notice.h); empty in a developer's build, which is never told about releases
set(ZEPTAR_VERSION "" CACHE STRING "The release's version (0.2.0); empty for a developer's build")
if(NOT ZEPTAR_VERSION MATCHES "^([0-9]+(\\.[0-9]+)*)?$")
    message(FATAL_ERROR "ZEPTAR_VERSION must be dotted numbers (0.2.0), not '${ZEPTAR_VERSION}'")
endif()
# the build, as the F1 sidebar's foot and a problem report show it (docs/PACKAGING.md, "The tag is the version"): a
# release built at its own tag is the tag (v0.1.0); any other build is git describe at configure time (the commit,
# -dirty with changes)
set(ST_BUILD_ID "")
if(ZEPTAR_VERSION)
    execute_process(COMMAND git rev-parse -q --verify "refs/tags/v${ZEPTAR_VERSION}^{commit}"
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} OUTPUT_VARIABLE st_tag_commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND git rev-parse HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} OUTPUT_VARIABLE st_head_commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(st_tag_commit AND st_tag_commit STREQUAL st_head_commit)
        set(ST_BUILD_ID "v${ZEPTAR_VERSION}")
    endif()
endif()
if(NOT ST_BUILD_ID)
    execute_process(COMMAND git describe --always --dirty --abbrev=7 WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE ST_BUILD_ID OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
if(NOT ST_BUILD_ID MATCHES "^[0-9A-Za-z._-]+$")
    set(ST_BUILD_ID unknown)
endif()
if(ST_SDL3)
    target_sources(st_platform PRIVATE port/platform/platform_sdl.c port/platform/disc_ahead.c port/platform/display_gl.c port/platform/present_gl.c
        port/platform/card_icon.c port/platform/window_icon.c
        port/platform/controls.c port/platform/controls_menu.c port/platform/controls_synth.c
        port/platform/control_schemes.c port/platform/double_press.c port/platform/fuzz.c)
    target_compile_definitions(st_platform PRIVATE ST_HAVE_GL=1)
    if(ZEPTAR_VERSION)
        # a release: the developers' keys (F12's renderer switch) do nothing
        set_property(SOURCE port/platform/platform_sdl.c APPEND PROPERTY COMPILE_DEFINITIONS ZEPTAR_RELEASE=1)
    endif()
    target_link_libraries(st_platform PUBLIC SDL3::SDL3)
    # The F1 menu (port/ui, docs/F1_MENU.md): Dear ImGui (third_party/imgui, as released) with its SDL3 and
    # OpenGL 3 (and Vulkan) backends, in C++ without exceptions or RTTI
    enable_language(CXX)
    add_library(st_imgui STATIC
        third_party/imgui/imgui.cpp
        third_party/imgui/imgui_draw.cpp
        third_party/imgui/imgui_tables.cpp
        third_party/imgui/imgui_widgets.cpp
        third_party/imgui/backends/imgui_impl_sdl3.cpp
        third_party/imgui/backends/imgui_impl_opengl3.cpp)
    target_include_directories(st_imgui PUBLIC third_party/imgui)
    target_link_libraries(st_imgui PUBLIC SDL3::SDL3)
    set_target_properties(st_imgui PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_imgui PRIVATE -fno-exceptions -fno-rtti)
    target_sources(st_platform PRIVATE port/ui/menu.cpp port/ui/menu_controls.cpp port/ui/automap_view.cpp
        port/ui/status_view.cpp port/ui/menu_gl.cpp port/ui/game_look.cpp port/ui/guide_tab.cpp)
    set_source_files_properties(port/ui/menu.cpp port/ui/menu_controls.cpp port/ui/automap_view.cpp
        port/ui/status_view.cpp port/ui/menu_gl.cpp port/ui/game_look.cpp port/ui/guide_tab.cpp
        PROPERTIES
        COMPILE_OPTIONS "-fno-exceptions;-fno-rtti;-std=c++17")
    target_link_libraries(st_platform PUBLIC st_imgui)
    # The player menu (port/ui/player_menu.h): RmlUi drawn through Dear ImGui, in the game's own art and font
    include(cmake/rmlui.cmake)
    st_ui_files(${CMAKE_BINARY_DIR}/gen/ui_files.cpp)
    set(ST_PLAYER_MENU_SOURCES port/ui/player_menu.cpp port/ui/player_rows.cpp port/ui/general_rows.cpp port/ui/mod_page.cpp
        port/ui/menu_model.cpp port/ui/save_text.cpp
        port/ui/game_art.cpp port/ui/game_font.cpp port/ui/menu_fonts.cpp port/ui/text_fonts.cpp port/ui/key_caps.cpp port/ui/button_art.cpp port/ui/button_letters.cpp port/ui/rml_imgui.cpp
        port/ui/logo_art.cpp
        port/ui/flag_art.cpp
        port/ui/pad_glyphs.cpp port/ui/map_style.cpp port/ui/setup.cpp port/ui/setup_preview.cpp port/ui/save_screen.cpp port/ui/save_view.cpp
        port/ui/hud_canvas.cpp port/ui/hud_art.cpp port/ui/hud_view.cpp port/ui/stats_sheet.cpp port/ui/stats_names.cpp
        port/ui/stats_view.cpp port/ui/page_words_view.cpp port/ui/versus_view.cpp
        port/ui/guide.cpp ${CMAKE_BINARY_DIR}/gen/ui_files.cpp)
    set_property(SOURCE port/ui/player_menu.cpp APPEND PROPERTY COMPILE_DEFINITIONS ZEPTAR_BUILD=${ST_BUILD_ID})
    target_sources(st_platform PRIVATE port/ui/menu_tables.cpp ${ST_PLAYER_MENU_SOURCES})
    set_source_files_properties(port/ui/menu_tables.cpp PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-rtti;-std=c++17")
    set_source_files_properties(${ST_PLAYER_MENU_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-std=c++20;-Wall;-Wextra"
        INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/port/ui")
    # (text_fonts.cpp makes RmlUi's FreeType font engine itself, from its source folder)
    set_property(SOURCE port/ui/text_fonts.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
        "${CMAKE_SOURCE_DIR}/third_party/rmlui/Source/Core")
    target_link_libraries(st_platform PUBLIC st_rmlui)
    # the release check's kept answer (update.json) and the request for an update (update-request.json): the
    # launcher's (launcher/update_check.h, update_request.h), read and written by the game too
    add_library(st_update_core STATIC launcher/update_check.cpp launcher/update_request.cpp)
    # (the launcher's folder only where it is wanted: its process.h would stand in for the system's)
    target_include_directories(st_update_core PRIVATE launcher)
    target_link_libraries(st_update_core PUBLIC st_cjson)
    set_target_properties(st_update_core PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_update_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
    # The F1 menu's Report a Problem (docs/PROBLEM_REPORTS.md, port/report/: Holyland's parts by way of Citadel's)
    # and Updates (port/include/port/update_notice.h)
    set(ST_REPORT_SOURCES port/report/problem_report.cpp port/report/report_bundle.cpp port/report/report_text.cpp
        port/report/zip_archive.cpp port/report/pc_facts.cpp port/report/update_notice.cpp
        port/report/update_offer.cpp)
    target_sources(st_platform PRIVATE ${ST_REPORT_SOURCES} port/report/report_host.c)
    set_source_files_properties(${ST_REPORT_SOURCES} PROPERTIES COMPILE_OPTIONS "-std=c++20;-Wall;-Wextra"
        INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/launcher")
    set_property(SOURCE port/report/problem_report.cpp APPEND PROPERTY COMPILE_DEFINITIONS ZEPTAR_BUILD=${ST_BUILD_ID})
    set_property(SOURCE port/report/update_notice.cpp APPEND PROPERTY COMPILE_DEFINITIONS
        ZEPTAR_VERSION_TEXT=${ZEPTAR_VERSION})
    target_link_libraries(st_platform PUBLIC st_update_core)
    if(ST_VULKAN)
        # gpu = vulkan (docs/VULKAN.md): the window on Vulkan, and the menu through Dear ImGui's Vulkan backend
        target_sources(st_imgui PRIVATE third_party/imgui/backends/imgui_impl_vulkan.cpp)
        target_compile_definitions(st_imgui PUBLIC IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
        target_link_libraries(st_imgui PUBLIC Vulkan::Headers)
        target_sources(st_platform PRIVATE port/platform/display_vk.c port/ui/menu_vk.cpp)
        set_source_files_properties(port/ui/menu_vk.cpp PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-rtti;-std=c++17")
        target_compile_definitions(st_platform PRIVATE ST_HAVE_VULKAN=1)
    endif()
    if(WIN32)
        # (llvm-mingw: the C++ runtime and its unwinder linked in: no libc++.dll or libunwind.dll beside the program)
        target_link_options(st_platform INTERFACE -static-libstdc++ -static-libgcc)
        # (and its threads: CMake's -lpthread alone takes libwinpthread-1.dll)
        target_link_libraries(st_platform PUBLIC -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic)
    endif()
else()
    target_sources(st_platform PRIVATE port/platform/platform_none.c)
endif()
if(ST_STATE_COMPARE)
    target_sources(st_platform PRIVATE port/platform/input.c port/platform/state_out.c port/platform/timing_load.c
        port/platform/draw_census.c)
    # the front-end programs' frames and the movies' MDEC output (host code reading their globals)
    target_sources(st_platform PRIVATE game/st_frontend_watch.c)
endif()
target_include_directories(st_platform PUBLIC port/include)
if(ST_ASAN)
    # the UBSan suppressions the program's default options name (port/platform/asan.c)
    set_property(SOURCE port/platform/asan.c APPEND PROPERTY COMPILE_DEFINITIONS
        "ST_UBSAN_SUPPRESSIONS=\"${CMAKE_SOURCE_DIR}/tools/sanitizers/ubsan.supp\"")
endif()
target_include_directories(st_platform PRIVATE port/audio port/spu)
target_sources(st_platform PRIVATE port/area_file/area_export.cpp port/mods/mods.cpp port/scripts/scripts.cpp
        port/scripts/mod_sounds.cpp port/scripts/mod_files.cpp port/scripts/screen_pictures.cpp port/plugins/plugins.cpp
        game/hook_probe.c)
set_source_files_properties(game/hook_probe.c PROPERTIES COMPILE_OPTIONS "${ST_HOOK_FLAGS}")
set_source_files_properties(port/area_file/area_export.cpp port/mods/mods.cpp port/scripts/scripts.cpp port/scripts/mod_sounds.cpp
    port/scripts/mod_files.cpp port/scripts/screen_pictures.cpp port/plugins/plugins.cpp PROPERTIES COMPILE_OPTIONS "-std=c++20;-Wall;-Wextra;-Wshadow")
set(ST_VERDOT_SOURCE ${CMAKE_SOURCE_DIR}/third_party/verdot CACHE PATH "Verdot's source")
# mods' own sounds and music (port/scripts/mod_sounds.hpp): decoded and mixed by what every game Verdot makes mods for shares
add_subdirectory(${ST_VERDOT_SOURCE}/sound ${CMAKE_BINARY_DIR}/verdot_sound EXCLUDE_FROM_ALL)
# their title: title.json and its picture (port/mods/mods.cpp)
add_subdirectory(${ST_VERDOT_SOURCE}/title ${CMAKE_BINARY_DIR}/verdot_title EXCLUDE_FROM_ALL)
add_subdirectory(${ST_VERDOT_SOURCE}/pictures ${CMAKE_BINARY_DIR}/verdot_pictures EXCLUDE_FROM_ALL)
target_link_libraries(verdot_title PRIVATE st_cjson)
target_link_libraries(st_platform PRIVATE verdot_sound verdot_title verdot_pictures)
target_link_libraries(st_platform PUBLIC st_ui_text st_disc_release st_mods_core st_area_core st_scripts_core st_plugins_core)
# the save states' writer thread (port/platform/savestate.c)
find_package(Threads REQUIRED)
target_link_libraries(st_platform PUBLIC Threads::Threads)
target_compile_options(st_platform PRIVATE -Wall -Wextra -Wno-unused-parameter)

# The game's functions and variables by name, for the mods' plugins (port/plugins/game_names.hpp)
set(ST_GAME_NAMES ${CMAKE_BINARY_DIR}/gen/game_names.cpp)
set(ST_NAMED_OBJECTS $<TARGET_OBJECTS:st_game>)
foreach(prg IN LISTS ST_FRONTEND_PROGRAMS)
    list(APPEND ST_NAMED_OBJECTS ${ST_PROGRAM_${prg}_OBJECTS})
endforeach()
foreach(n IN LISTS ST_OVERLAYS)
    list(APPEND ST_NAMED_OBJECTS ${ST_OVERLAY_${n}_OBJECTS})
endforeach()
add_custom_command(OUTPUT ${ST_GAME_NAMES}.stamp BYPRODUCTS ${ST_GAME_NAMES}
    COMMAND ${CMAKE_COMMAND} -DNM=${ST_NM} "-DOBJECTS=${ST_NAMED_OBJECTS}" -DOUT=${ST_GAME_NAMES}
        -P ${CMAKE_SOURCE_DIR}/cmake/game_names.cmake
    DEPENDS ${ST_NAMED_OBJECTS} ${CMAKE_SOURCE_DIR}/cmake/game_names.cmake
    COMMENT "Listing the game's functions and variables"
    VERBATIM)
add_custom_target(st_game_names DEPENDS ${ST_GAME_NAMES}.stamp)
set_source_files_properties(${ST_GAME_NAMES} PROPERTIES GENERATED TRUE
    COMPILE_OPTIONS "-std=c++20;-w" INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR})
add_executable(zeptar port/platform/main.c ${ST_GAME_NAMES} ${ST_LINK_OBJECTS})
add_dependencies(zeptar st_game_names)
target_link_libraries(zeptar PRIVATE st_sdk st_gte st_mdec st_movie st_platform st_audio st_spu st_sdk)
# Two ST.EXE objects each define a variable retail's linker merged as COMMON (cmake/check_duplicates.cmake):
# the first definition takes every reference. The st_duplicates test allows only those.
set(ST_ALLOWED_DUPLICATES game_exit_request overlay_area_hooks)
target_link_options(zeptar PRIVATE -Wl,--allow-multiple-definition)
# What the mods' scripts need beside the program: the API's GDScript in verdot/, as the editor has it, and libverdot when
# there is one (third_party/verdot/runtime builds it; without it mods' scripts are off, and the log says so)
set(ST_VERDOT_API_FOLDER ${ST_VERDOT_SOURCE}/godot/addons/verdot/zeptar/api)
if(NOT EXISTS ${ST_VERDOT_API_FOLDER}/scripts_main.gd)
    message(FATAL_ERROR "${ST_VERDOT_SOURCE} has no Zeptar scripts: run git submodule update --init")
endif()
file(GLOB ST_VERDOT_API CONFIGURE_DEPENDS ${ST_VERDOT_API_FOLDER}/*.gd)
file(GLOB ST_VERDOT_STORY CONFIGURE_DEPENDS ${ST_VERDOT_SOURCE}/godot/addons/verdot/story/*.gd) # what every game's stories share
if(WIN32)
    set(ST_VERDOT_LIBRARY windows/libverdot.dll)
else()
    set(ST_VERDOT_LIBRARY linux/libverdot.so)
endif()
set(ST_VERDOT_PREBUILT ${CMAKE_SOURCE_DIR}/out/verdot CACHE PATH "where libverdot is: linux/libverdot.so, windows/libverdot.dll")
set(ST_VERDOT_OUT ${CMAKE_CURRENT_BINARY_DIR}/verdot)
set(ST_VERDOT_COPY
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${ST_VERDOT_OUT}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${ST_VERDOT_OUT}/addons/verdot/zeptar/api ${ST_VERDOT_OUT}/addons/verdot/story
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ST_VERDOT_STORY} ${ST_VERDOT_OUT}/addons/verdot/story
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ST_VERDOT_API} ${ST_VERDOT_OUT}/addons/verdot/zeptar/api)
if(EXISTS ${ST_VERDOT_PREBUILT}/${ST_VERDOT_LIBRARY})
    get_filename_component(ST_VERDOT_LIBRARY_FOLDER ${ST_VERDOT_PREBUILT}/${ST_VERDOT_LIBRARY} DIRECTORY)
    list(APPEND ST_VERDOT_COPY
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ST_VERDOT_PREBUILT}/${ST_VERDOT_LIBRARY} ${CMAKE_CURRENT_BINARY_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ST_VERDOT_LIBRARY_FOLDER}/GODOT_LICENSE.txt ${ST_VERDOT_OUT})
    if(WIN32)
        # libverdot.dll is built with llvm-mingw's C++ library as two libraries of its own, which Windows does not have
        foreach(name libc++ libunwind)
            find_file(ST_${name}_DLL ${name}.dll PATHS ${ST_COMPILER_DIR}/../x86_64-w64-mingw32/bin ${ST_COMPILER_DIR}
                NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
            if(ST_${name}_DLL)
                list(APPEND ST_VERDOT_COPY
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ST_${name}_DLL} ${CMAKE_CURRENT_BINARY_DIR})
            else()
                message(WARNING "${name}.dll is not beside the compiler: mods' scripts will not run without it")
            endif()
        endforeach()
    endif()
endif()
add_custom_target(st_verdot_files ALL ${ST_VERDOT_COPY})
add_dependencies(zeptar st_verdot_files)
# Fighting through a seamless door (game/st_seam_fight.c): the game's calls to these come by it
# and the Freeze World cheat holds the four updates of the world (game/st_cheats.c)
foreach(fn creature_take_damage creatures_update effects_run effect_spawn_attack objects_update ground_items_update)
    target_link_options(zeptar PRIVATE -Wl,--wrap=${fn})
endforeach()
# The random player's simulated clock (port/platform/fuzz.c, docs/FUZZING.md): the menus' calls to SDL's come by it
if(ST_SDL3)
    foreach(fn SDL_GetTicks SDL_GetTicksNS SDL_GetPerformanceCounter)
        target_link_options(zeptar PRIVATE -Wl,--wrap=${fn})
    endforeach()
endif()
# The ASan build wraps the game's block heap (game/st_asan_heap.c): each call keeps the shadow in step
if(ST_ASAN)
    foreach(fn heap_init heap_alloc heap_free heap_compact heap_find_free heap_block_release heap_merge_free
            heap_wait_loading heap_set_state heap_get_state heap_set_tag heap_get_tag heap_set_slot heap_get_slot)
        target_link_options(zeptar PRIVATE -Wl,--wrap=${fn})
    endforeach()
endif()
# Linked at a fixed address (no ASLR): a save state holds pointers to the program's globals and
# functions and return addresses into its code, so the same build must load at the same place each
# run (port/platform/savestate.c, docs/SAVE_STATES.md).
if(NOT WIN32)
    target_link_libraries(zeptar PRIVATE m)
    # -z now: every library symbol bound at start, not at its first call, whose resolver would run
    # on the game's stack and leave there what only that run left (docs/SAVE_STATES.md)
    target_link_options(zeptar PRIVATE -no-pie -Wl,-z,now)
else()
    # Save states need the program at the same address every run: no ASLR (docs/SAVE_STATES.md).
    # The game's correctness does not depend on the base (StVabSlot.buf once did, decomp
    # PR #24); ST_IMAGE_BASE=<hex> or ASLR builds a test program elsewhere, whose states still
    # work but only at that base.
    set(ST_IMAGE_BASE "0x7ff600000000" CACHE STRING
        "Windows image base of zeptar.exe (hex), or ASLR for a relocatable test build")
    if(ST_IMAGE_BASE STREQUAL "ASLR")
        target_link_options(zeptar PRIVATE -Wl,--dynamicbase -Wl,--high-entropy-va)
    else()
        target_link_options(zeptar PRIVATE -Wl,--disable-dynamicbase -Wl,--image-base=${ST_IMAGE_BASE})
    endif()
endif()
if(ST_SDL3 AND WIN32)
    # the MinGW package's SDL3.dll beside the programs, copied by one rule: zeptar and
    # st_render_test share the build folder, and two POST_BUILD copies of it in a parallel build
    # can collide on the file ("Permission denied" on Windows CI)
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/SDL3.dll
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> ${CMAKE_BINARY_DIR}/SDL3.dll
        DEPENDS $<TARGET_FILE:SDL3::SDL3>
        COMMENT "Copying SDL3.dll")
    add_custom_target(st_sdl3_dll ALL DEPENDS ${CMAKE_BINARY_DIR}/SDL3.dll)
    add_dependencies(zeptar st_sdl3_dll)
endif()
# the launcher (launcher/, docs/LAUNCHER.md): the first start's disc page, "the game stopped", self-update; a
# window of its own on SDL3 and RmlUi, beside zeptar in the build folder
option(ST_LAUNCHER "Build the launcher (zeptar-launcher)" ON)
if(ST_SDL3 AND ST_LAUNCHER)
    add_subdirectory(launcher)
endif()

# st_state_tool: looks into save state files (tools/state_tool.c, docs/SAVE_STATES.md)
add_executable(st_state_tool tools/state_tool.c port/platform/state_file.c port/platform/mods_part.c port/platform/lz4_block.c)
target_include_directories(st_state_tool PRIVATE port/include)
target_compile_options(st_state_tool PRIVATE -Wall -Wextra)
# the on-screen line the save states' messages use (port/platform/osd.c)
# the automap's floor plan builder on synthetic collision parts (docs/AUTOMAP.md, "Tests")
add_executable(st_automap_test port/automap/tests/test_plan.c port/automap/tests/test_fog.c
    port/automap/tests/test_markers.c port/automap/tests/test_tower.c port/automap/tests/test_guide.c
    port/automap/tests/test_label.c port/automap/automap_label.c
    port/automap/automap_plan.c port/automap/automap_fog.c port/automap/automap_markers.c
    port/automap/automap_tower.c port/automap/automap_guide.c)
target_include_directories(st_automap_test PRIVATE port/include port/automap)
target_compile_options(st_automap_test PRIVATE -Wall -Wextra)
if(NOT WIN32)
    target_link_libraries(st_automap_test PRIVATE m)
endif()
add_test(NAME st_automap_test COMMAND st_automap_test)
add_executable(st_osd_test port/platform/tests/test_osd.c port/platform/osd.c port/platform/screen_texts.c)
target_include_directories(st_osd_test PRIVATE port/include)
target_link_libraries(st_osd_test PRIVATE st_ui_text)
add_test(NAME st_osd_test COMMAND st_osd_test)
# the HUD's fade when idle: its timing (port/platform/hud_fade.c)
add_executable(st_hud_fade_test port/platform/tests/test_hud_fade.c port/platform/hud_fade.c)
target_include_directories(st_hud_fade_test PRIVATE port/include)
target_compile_options(st_hud_fade_test PRIVATE -Wall -Wextra)
add_test(NAME st_hud_fade_test COMMAND st_hud_fade_test)
# the names decoder (port/platform/names.c, docs/NAMES.md) on a made-up STAT.T; st_names_disc below
add_executable(st_names_test port/platform/tests/test_names.c
    port/platform/names.c port/platform/names_glyphs.c port/platform/disc_release.c port/platform/disc_release_read.c
    port/menu/release_text.c port/platform/disc.c port/platform/disc_image.c)
target_include_directories(st_names_test PRIVATE port/include)
target_compile_options(st_names_test PRIVATE -Wall -Wextra)
target_link_libraries(st_names_test PRIVATE st_ui_text)
add_test(NAME st_names_test COMMAND st_names_test)
# the save picture that is the program's icon (port/platform/card_icon.c) on a made-up one; st_card_icon_disc below
add_executable(st_card_icon_test port/platform/tests/test_card_icon.c port/platform/card_icon.c port/platform/disc.c port/platform/disc_image.c
    port/platform/disc_release.c port/platform/disc_release_read.c)
target_include_directories(st_card_icon_test PRIVATE port/include)
target_compile_options(st_card_icon_test PRIVATE -Wall -Wextra)
add_test(NAME st_card_icon_test COMMAND st_card_icon_test)
# the control schemes' defaults (port/include/port/control_schemes.h): as docs/CONTROLS.md's table gives them, no
# key on two actions inside a scheme, each scheme in its own slots
add_executable(st_control_schemes_test port/platform/tests/test_control_schemes.c port/platform/control_schemes.c)
target_include_directories(st_control_schemes_test PRIVATE port/include)
target_compile_options(st_control_schemes_test PRIVATE -Wall -Wextra)
add_test(NAME st_control_schemes_test COMMAND st_control_schemes_test ${CMAKE_SOURCE_DIR}/docs/CONTROLS.md)
# a button pressed twice in a row (port/include/port/double_press.h)
add_executable(st_double_press_test port/platform/tests/test_double_press.c port/platform/double_press.c)
target_include_directories(st_double_press_test PRIVATE port/include)
target_compile_options(st_double_press_test PRIVATE -Wall -Wextra)
add_test(NAME st_double_press_test COMMAND st_double_press_test)
# the cinematic camera's arithmetic (port/platform/cinematic_math.c, docs/CONTROLS.md): the easing the same at any step,
# the directions, the speed kept through the ticks between two pictures
add_executable(st_cinematic_test port/platform/tests/test_cinematic.c port/platform/cinematic_math.c)
target_include_directories(st_cinematic_test PRIVATE port/include)
target_compile_options(st_cinematic_test PRIVATE -Wall -Wextra)
if(NOT WIN32)
    target_link_libraries(st_cinematic_test PRIVATE m)
endif()
add_test(NAME st_cinematic_test COMMAND st_cinematic_test)
# the controller's sticks (port/include/port/sticks.h): deadzones, top speeds, the direction walked, easing
add_executable(st_mods_archive_test port/mods/tests/test_archive.cpp)
target_link_libraries(st_mods_archive_test PRIVATE st_mods_core)
set_target_properties(st_mods_archive_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME st_mods_archive_test COMMAND st_mods_archive_test)
add_executable(st_mods_list_test port/mods/tests/test_mod_list.cpp)
target_link_libraries(st_mods_list_test PRIVATE st_mods_core)
set_target_properties(st_mods_list_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME st_mods_list_test COMMAND st_mods_list_test)
add_executable(st_mods_pages_test port/mods/tests/test_mod_pages.cpp)
target_link_libraries(st_mods_pages_test PRIVATE st_mods_core)
set_target_properties(st_mods_pages_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_pages_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_pages_test COMMAND st_mods_pages_test)
add_executable(st_mods_package_test port/mods/tests/test_mod_package.cpp port/report/zip_archive.cpp)
target_link_libraries(st_mods_package_test PRIVATE st_mods_core)
set_target_properties(st_mods_package_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_package_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_package_test COMMAND st_mods_package_test)
# ---- Files from outside, damaged in every way (port/tests/fuzz, docs/FUZZING.md) ----
# Without ST_LIBFUZZER each target reads its corpus once, a test.
function(st_fuzz_target name)
    add_executable(fuzz_${name} port/tests/fuzz/${name}.cpp port/tests/fuzz/quiet_log.cpp ${ARGN})
    target_include_directories(fuzz_${name} PRIVATE port/include)
    set_target_properties(fuzz_${name} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(fuzz_${name} PRIVATE -Wall -Wextra)
    if(ST_LIBFUZZER)
        target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
    else()
        target_sources(fuzz_${name} PRIVATE port/tests/fuzz/replay.cpp)
    endif()
    if(NOT WIN32)
        target_link_libraries(fuzz_${name} PRIVATE m)
    endif()
    add_test(NAME fuzz_corpus_${name} COMMAND fuzz_${name} ${CMAKE_SOURCE_DIR}/port/tests/fuzz/corpus/${name})
    if(ST_LIBFUZZER)
        set_tests_properties(fuzz_corpus_${name} PROPERTIES DISABLED ON) # (tools/fuzz/fuzz.py --targets runs them)
    endif()
endfunction()
st_fuzz_target(disc_image port/platform/disc.c port/platform/disc_image.c)
st_fuzz_target(names port/platform/names.c port/text/pixel_glyphs.c port/platform/names_glyphs.c port/platform/disc_release.c port/menu/release_text.c port/platform/disc.c port/platform/disc_image.c)
st_fuzz_target(save_files port/tests/fuzz/save_files_stubs.c port/platform/save_file.c port/platform/state_file.c
    port/platform/mods_part.c port/platform/lz4_block.c port/platform/run_clock.c)
add_library(fuzz_memory_card_game OBJECT port/tests/fuzz/memory_card_game.c)
st_game_target(fuzz_memory_card_game)
st_fuzz_target(memory_card $<TARGET_OBJECTS:fuzz_memory_card_game>)
if(NOT WIN32)
    target_link_options(fuzz_memory_card PRIVATE -no-pie)
endif()
st_fuzz_target(automap_fog port/automap/automap_fog.c port/automap/automap_plan.c)
st_fuzz_target(mod_files)
target_link_libraries(fuzz_mod_files PRIVATE st_mods_core)
st_fuzz_target(mod_entry launcher/mod_list.cpp)
target_link_libraries(fuzz_mod_entry PRIVATE st_cjson)
add_executable(st_mods_textures_test port/mods/tests/test_added_textures.cpp)
target_link_libraries(st_mods_textures_test PRIVATE st_mods_core)
set_target_properties(st_mods_textures_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_textures_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_textures_test COMMAND st_mods_textures_test)
add_executable(st_mods_weapon_test port/mods/tests/test_held_weapon.cpp)
target_link_libraries(st_mods_weapon_test PRIVATE st_mods_core)
set_target_properties(st_mods_weapon_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_weapon_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_weapon_test COMMAND st_mods_weapon_test)
add_executable(st_mods_shot_test port/mods/tests/test_shot_model.cpp)
target_link_libraries(st_mods_shot_test PRIVATE st_mods_core)
set_target_properties(st_mods_shot_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_shot_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_shot_test COMMAND st_mods_shot_test)
add_executable(st_mods_names_test port/mods/tests/test_message_table.cpp)
target_link_libraries(st_mods_names_test PRIVATE st_mods_core)
set_target_properties(st_mods_names_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_names_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_names_test COMMAND st_mods_names_test)
add_executable(st_mods_items_test port/mods/tests/test_new_items.cpp)
target_link_libraries(st_mods_items_test PRIVATE st_mods_core)
set_target_properties(st_mods_items_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_items_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_items_test COMMAND st_mods_items_test)
add_executable(st_mods_magic_test port/mods/tests/test_new_magic.cpp)
target_link_libraries(st_mods_magic_test PRIVATE st_mods_core)
set_target_properties(st_mods_magic_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_magic_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_magic_test COMMAND st_mods_magic_test)
add_executable(st_mods_new_game_test port/mods/tests/test_new_game.cpp)
target_link_libraries(st_mods_new_game_test PRIVATE st_mods_core)
set_target_properties(st_mods_new_game_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_new_game_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_new_game_test COMMAND st_mods_new_game_test)
add_executable(st_mods_area_light_test port/mods/tests/test_area_light.cpp)
target_link_libraries(st_mods_area_light_test PRIVATE st_mods_core)
set_target_properties(st_mods_area_light_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_area_light_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_area_light_test COMMAND st_mods_area_light_test)
add_executable(st_mods_creatures_test port/mods/tests/test_new_creatures.cpp)
target_link_libraries(st_mods_creatures_test PRIVATE st_mods_core)
set_target_properties(st_mods_creatures_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_creatures_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_creatures_test COMMAND st_mods_creatures_test)
add_executable(st_mods_book_test port/mods/tests/test_book_pages.cpp)
target_link_libraries(st_mods_book_test PRIVATE st_mods_core)
set_target_properties(st_mods_book_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_book_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_book_test COMMAND st_mods_book_test)
add_executable(st_mods_areas_test port/mods/tests/test_new_areas.cpp port/platform/areas.c)
target_link_libraries(st_mods_areas_test PRIVATE st_mods_core)
set_target_properties(st_mods_areas_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_mods_areas_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_mods_areas_test COMMAND st_mods_areas_test)
add_executable(st_mods_part_test port/platform/tests/test_mods_part.c port/platform/mods_part.c)
target_compile_options(st_mods_part_test PRIVATE -Wall -Wextra)
add_test(NAME st_mods_part_test COMMAND st_mods_part_test ${CMAKE_CURRENT_BINARY_DIR}/mods_part_test.tmp)
add_executable(st_save_file_test port/platform/tests/test_save_file.c port/platform/save_file.c
    port/platform/mods_part.c port/platform/run_clock.c)
target_include_directories(st_save_file_test PRIVATE port/include)
target_compile_options(st_save_file_test PRIVATE -Wall -Wextra)
add_test(NAME st_save_file_test COMMAND st_save_file_test ${CMAKE_CURRENT_BINARY_DIR})
add_executable(st_plugins_hooks_test port/plugins/tests/test_hooks.cpp port/plugins/tests/hooked.c)
set_source_files_properties(port/plugins/tests/hooked.c PROPERTIES COMPILE_OPTIONS "${ST_HOOK_FLAGS}")
target_link_libraries(st_plugins_hooks_test PRIVATE st_plugins_core)
set_target_properties(st_plugins_hooks_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_plugins_hooks_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_plugins_hooks_test COMMAND st_plugins_hooks_test)
# the example of a mod with native code, as the mods_scripts test runs it
if(WIN32)
    set(ST_MOD_SYSTEM windows-x64)
else()
    set(ST_MOD_SYSTEM linux-x64)
endif()
set(ST_EXAMPLE_MOD ${CMAKE_BINARY_DIR}/example_mods/hello)
add_library(st_example_mod MODULE modding/examples/hello/src/hello.c)
target_include_directories(st_example_mod PRIVATE modding/include)
target_compile_options(st_example_mod PRIVATE -Wall -Wextra)
set_target_properties(st_example_mod PROPERTIES PREFIX "" OUTPUT_NAME hello LIBRARY_OUTPUT_DIRECTORY ${ST_EXAMPLE_MOD}/bin/${ST_MOD_SYSTEM})
add_custom_command(TARGET st_example_mod POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/modding/examples/hello/mod.json ${ST_EXAMPLE_MOD})
add_executable(st_scripts_project_test port/scripts/tests/test_scripts_project.cpp)
target_link_libraries(st_scripts_project_test PRIVATE st_scripts_core)
set_target_properties(st_scripts_project_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME st_scripts_project_test COMMAND st_scripts_project_test ${CMAKE_CURRENT_BINARY_DIR}/scripts_project_test)
# mods' files on a made-up disc; with the game's (st_mods_disc below), every archive of it
add_executable(st_mods_disc_test port/mods/tests/test_disc_files.cpp port/platform/disc.c port/platform/disc_image.c)
target_link_libraries(st_mods_disc_test PRIVATE st_mods_core)
set_target_properties(st_mods_disc_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME st_mods_disc_test COMMAND st_mods_disc_test)
# an area's lists, made up; with the game's disc (st_area_disc below), every area's
add_executable(st_area_test port/area_file/tests/test_area_file.cpp port/platform/disc.c port/platform/disc_image.c)
target_link_libraries(st_area_test PRIVATE st_area_core st_mods_core)
set_target_properties(st_area_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME st_area_test COMMAND st_area_test)
add_executable(st_area_new_test port/area_file/tests/test_new_area.cpp)
target_link_libraries(st_area_new_test PRIVATE st_area_core)
set_target_properties(st_area_new_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_area_new_test PRIVATE -Wall -Wextra -Wshadow)
add_test(NAME st_area_new_test COMMAND st_area_new_test)
add_executable(st_area_map_test port/area_file/tests/test_area_map.cpp port/platform/disc.c port/platform/disc_image.c)
target_link_libraries(st_area_map_test PRIVATE st_area_core st_mods_core)
set_target_properties(st_area_map_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(st_area_map_test PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wshadow>)
add_test(NAME st_area_map_test COMMAND st_area_map_test)
add_executable(st_area_models_test port/area_file/tests/test_area_models.cpp)
target_link_libraries(st_area_models_test PRIVATE st_area_core)
set_target_properties(st_area_models_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME st_area_models_test COMMAND st_area_models_test)
add_executable(st_sticks_test port/platform/tests/test_sticks.c port/platform/sticks.c)
target_include_directories(st_sticks_test PRIVATE port/include)
target_compile_options(st_sticks_test PRIVATE -Wall -Wextra)
if(NOT WIN32)
    target_link_libraries(st_sticks_test PRIVATE m)
endif()
add_test(NAME st_sticks_test COMMAND st_sticks_test)
# Enemy Tracking's and Shot Leading's sums (docs/GAMEPLAY.md)
add_executable(st_enemy_tracking_test port/platform/tests/test_enemy_tracking.c port/platform/enemy_tracking.c)
target_include_directories(st_enemy_tracking_test PRIVATE port/include)
target_compile_options(st_enemy_tracking_test PRIVATE -Wall -Wextra)
add_test(NAME st_enemy_tracking_test COMMAND st_enemy_tracking_test)
# Quick Interactions: which moments of a talk pass quickly, and which talks go on (docs/GAMEPLAY.md)
add_executable(st_quick_interactions_test port/platform/tests/test_quick_interactions.c port/platform/quick_interactions.c)
target_include_directories(st_quick_interactions_test PRIVATE port/include)
target_compile_options(st_quick_interactions_test PRIVATE -Wall -Wextra)
add_test(NAME st_quick_interactions_test COMMAND st_quick_interactions_test)
# the extended stats' model (port/stats, docs/STATS.md): hand-worked figures for each formula, the slot rules, the
# retail quirks; the equivalence with the game's own functions is the disc test stats_equiv below
# The player menu's parts that need no window (port/ui/tests/test_player_menu.cpp): its rows' navigation, the
# disc's art read from a made-up image stream, and how each binding is drawn
if(ST_SDL3)
    add_executable(st_player_menu_test port/ui/tests/test_player_menu.cpp port/ui/menu_model.cpp port/ui/game_art.cpp
        port/ui/key_caps.cpp port/ui/button_art.cpp port/ui/button_letters.cpp port/ui/pad_glyphs.cpp
        port/platform/disc.c port/platform/disc_image.c port/platform/disc_release.c port/platform/menu_sound_finish.c)
    # (SDL3's headers for its controller types' numbers, pad_glyphs.cpp; nothing of SDL is linked)
    target_include_directories(st_player_menu_test PRIVATE port/include port/ui
        $<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>)
    set_target_properties(st_player_menu_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_player_menu_test PRIVATE -Wall -Wextra)
    add_test(NAME st_player_menu_test COMMAND st_player_menu_test)
    # the button pictures in the game's style (port/ui/button_art.h): the blanks recovered from a made-up menu page,
    # and every key's, mouse button's and controller button's picture drawn on them
    add_executable(st_button_art_test port/ui/tests/test_button_art.cpp port/ui/button_art.cpp
        port/ui/button_letters.cpp port/ui/key_caps.cpp port/ui/pad_glyphs.cpp port/ui/game_art.cpp port/platform/disc.c port/platform/disc_image.c port/platform/disc_release.c)
    target_include_directories(st_button_art_test PRIVATE port/include port/ui
        $<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>)
    set_target_properties(st_button_art_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_button_art_test PRIVATE -Wall -Wextra)
    add_test(NAME st_button_art_test COMMAND st_button_art_test)
    # the menu's logo (port/ui/logo_art.h): the carried pictures, cut files, and the picture made smaller
    add_executable(st_logo_art_test port/ui/tests/test_logo_art.cpp port/ui/logo_art.cpp port/ui/flag_art.cpp
        ${CMAKE_BINARY_DIR}/gen/ui_files.cpp)
    target_include_directories(st_logo_art_test PRIVATE port/include port/ui)
    set_target_properties(st_logo_art_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_logo_art_test PRIVATE -Wall -Wextra)
    add_test(NAME st_logo_art_test COMMAND st_logo_art_test)
    # the settings rows' gates (port/ui/menu_tables.cpp row_blocked): the PS1 look leaves Frame Interpolation and the
    # high frame rate's rows usable (docs/M2_HIGHFPS.md section 10); each option of another row off with it
    add_executable(st_menu_rows_test port/ui/tests/test_menu_rows.cpp port/ui/menu_tables.cpp)
    target_include_directories(st_menu_rows_test PRIVATE port/include port/ui)
    set_target_properties(st_menu_rows_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_menu_rows_test PRIVATE -Wall -Wextra)
    add_test(NAME st_menu_rows_test COMMAND st_menu_rows_test)
    # both kinds of build: Graphics API is greyed out without the Vulkan backend
    add_executable(st_menu_rows_vulkan_test port/ui/tests/test_menu_rows.cpp port/ui/menu_tables.cpp)
    target_include_directories(st_menu_rows_vulkan_test PRIVATE port/include port/ui)
    set_target_properties(st_menu_rows_vulkan_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_definitions(st_menu_rows_vulkan_test PRIVATE ST_HAVE_VULKAN=1)
    add_test(NAME st_menu_rows_vulkan_test COMMAND st_menu_rows_vulkan_test)
    # the presets' table: what changes the game is off in every one (docs/PRESETS.md)
    add_executable(st_presets_test port/render/tests/test_presets.c port/render/presets.c)
    target_include_directories(st_presets_test PRIVATE port/include)
    target_compile_options(st_presets_test PRIVATE -Wall -Wextra)
    add_test(NAME st_presets_test COMMAND st_presets_test)
    # the Guide's topics (port/ui/guide.h): well formed, short Title Case titles, nothing of the markup left on the page
    add_executable(st_guide_test port/ui/tests/test_guide.cpp port/ui/guide.cpp)
    target_include_directories(st_guide_test PRIVATE port/include port/ui)
    set_target_properties(st_guide_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_guide_test PRIVATE -Wall -Wextra)
    target_link_libraries(st_guide_test PRIVATE st_ui_text)
    add_test(NAME st_guide_test COMMAND st_guide_test)
    # the translations (port/text/ui_text.h): how texts are looked up, the tables well formed, and none of the settings',
    # presets' or Guide's words left out
    add_executable(st_ui_text_test port/text/tests/test_ui_text.cpp port/ui/menu_tables.cpp port/ui/guide.cpp)
    target_include_directories(st_ui_text_test PRIVATE port/include port/ui)
    set_target_properties(st_ui_text_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_ui_text_test PRIVATE -Wall -Wextra)
    target_link_libraries(st_ui_text_test PRIVATE st_ui_text)
    add_test(NAME st_ui_text_test COMMAND st_ui_text_test)
    # the game's font in the menu's ImGui atlas, over a switch of the Graphics API (port/ui/game_look.h)
    add_executable(st_game_look_test port/ui/tests/test_game_look.cpp port/ui/game_look.cpp)
    target_include_directories(st_game_look_test PRIVATE port/include port/ui)
    set_target_properties(st_game_look_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_link_libraries(st_game_look_test PRIVATE st_imgui)
    add_test(NAME st_game_look_test COMMAND st_game_look_test)
    # the HUD's canvas (port/ui/hud_canvas.h): letters, line breaks, edges, pictures, one canvas over another
    add_executable(st_hud_canvas_test port/ui/tests/test_hud_canvas.cpp port/ui/hud_canvas.cpp)
    target_include_directories(st_hud_canvas_test PRIVATE port/include port/ui)
    set_target_properties(st_hud_canvas_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_hud_canvas_test PRIVATE -Wall -Wextra)
    target_link_libraries(st_hud_canvas_test PRIVATE st_ui_text)
    add_test(NAME st_hud_canvas_test COMMAND st_hud_canvas_test)
    # the Load, Save and New Game screens (port/ui/save_screen.h, save_view.h) on made-up saves
    add_executable(st_save_screen_test port/ui/tests/test_save_screen.cpp port/ui/save_screen.cpp port/ui/save_view.cpp
        port/ui/save_text.cpp port/ui/hud_canvas.cpp)
    target_include_directories(st_save_screen_test PRIVATE port/include port/ui
        $<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>)
    set_target_properties(st_save_screen_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_save_screen_test PRIVATE -Wall -Wextra)
    target_link_libraries(st_save_screen_test PRIVATE st_ui_text)
    add_test(NAME st_save_screen_test COMMAND st_save_screen_test)
    # the problem report's parts (port/report/tests/test_report.cpp): redaction, the issue link, a log's start and
    # end, a zip read back, a bundle's redaction; the update notice's logic on made-up update.json files
    add_executable(st_report_test port/report/tests/test_report.cpp port/report/report_text.cpp
        port/report/zip_archive.cpp port/report/report_bundle.cpp port/report/pc_facts.cpp
        port/report/update_notice.cpp port/report/update_offer.cpp port/mods/mod_pages.cpp port/platform/data_dir.c)
    target_include_directories(st_report_test PRIVATE port/include port/report launcher)
    target_link_libraries(st_report_test PRIVATE st_update_core SDL3::SDL3)
    set_target_properties(st_report_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(st_report_test PRIVATE -Wall -Wextra)
    add_test(NAME st_report_test COMMAND st_report_test ${CMAKE_BINARY_DIR}/test_report_unit)
endif()

add_executable(st_stats_test port/stats/tests/test_stats_model.c port/stats/stats_model.c)
target_include_directories(st_stats_test PRIVATE port/include port/stats)
target_compile_options(st_stats_test PRIVATE -Wall -Wextra)
add_test(NAME st_stats_test COMMAND st_stats_test)
# Item Categories: what is in which, the cut of a list, the words (port/include/port/item_categories.h)
add_executable(st_item_categories_test port/menu/tests/test_item_categories.c port/menu/item_categories.c)
target_include_directories(st_item_categories_test PRIVATE port/include)
target_compile_options(st_item_categories_test PRIVATE -Wall -Wextra)
add_test(NAME st_item_categories_test COMMAND st_item_categories_test)
# Merged Equipment: the page's rows and moves, its list's window, the words (port/include/port/merged_equip.h)
add_executable(st_merged_equip_test port/menu/tests/test_merged_equip.c port/menu/merged_equip.c)
target_include_directories(st_merged_equip_test PRIVATE port/include)
target_compile_options(st_merged_equip_test PRIVATE -Wall -Wextra)
add_test(NAME st_merged_equip_test COMMAND st_merged_equip_test)
# the port's words on a page of the game's (port/include/port/page_words.h)
add_executable(st_page_words_test port/menu/tests/test_page_words.c port/menu/page_words.c)
target_include_directories(st_page_words_test PRIVATE port/include)
target_compile_options(st_page_words_test PRIVATE -Wall -Wextra)
add_test(NAME st_page_words_test COMMAND st_page_words_test)
# the discs of other releases (docs/DISCS.md): the table, SYSTEM.CNF, the fixes on a made-up disc; the fonts' cells,
# numbers, weights and titles; UTF-8
add_executable(st_disc_release_test port/platform/tests/test_disc_release.c port/platform/disc_release.c
    port/platform/disc_release_read.c port/platform/disc_fixes.c)
target_include_directories(st_disc_release_test PRIVATE port/include)
target_compile_options(st_disc_release_test PRIVATE -Wall -Wextra)
add_test(NAME st_disc_release_test COMMAND st_disc_release_test)
# the image reader and the voice disc (docs/DISCS.md) on two made-up discs; voice_disc_real below
add_executable(st_voice_disc_test port/platform/tests/test_voice_disc.c port/platform/voice_disc.c port/platform/disc.c
    port/platform/disc_image.c port/platform/disc_check.c port/platform/disc_release.c port/platform/disc_release_read.c
    port/platform/data_dir.c)
target_include_directories(st_voice_disc_test PRIVATE port/include port/platform)
target_compile_options(st_voice_disc_test PRIVATE -Wall -Wextra)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_voice_disc)
add_test(NAME st_voice_disc_test COMMAND st_voice_disc_test ${CMAKE_BINARY_DIR}/test_voice_disc)
set_tests_properties(st_voice_disc_test PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_voice_disc")
add_executable(st_release_text_test port/menu/tests/test_release_text.c port/menu/release_text.c)
target_include_directories(st_release_text_test PRIVATE port/include)
target_compile_options(st_release_text_test PRIVATE -Wall -Wextra)
add_test(NAME st_release_text_test COMMAND st_release_text_test)
# the cursor that glides between the slots (port/include/port/menu_glide.h)
add_executable(st_menu_glide_test port/menu/tests/test_menu_glide.c port/menu/menu_glide.c)
target_include_directories(st_menu_glide_test PRIVATE port/include)
target_compile_options(st_menu_glide_test PRIVATE -Wall -Wextra)
add_test(NAME st_menu_glide_test COMMAND st_menu_glide_test)
# the pages of figures over an item screen (port/include/port/stats.h, port_stats_offer): the Stats key and Back
add_executable(st_stats_pages_test port/stats/tests/test_stats_pages.c port/stats/stats_options.c)
target_include_directories(st_stats_pages_test PRIVATE port/include)
target_compile_options(st_stats_pages_test PRIVATE -Wall -Wextra)
add_test(NAME st_stats_pages_test COMMAND st_stats_pages_test)
# the native renderer's core (port/render/tests): ordering, batching, VRAM dirty tiles, tick factors
# without GL; then, on a hidden GL context, synthetic records drawn natively at 1x in the PS1 look
# against the same primitives drawn by the oracle, per path (skipped, 77, where no GL context opens)
add_executable(st_render_test port/render/tests/test_render.c $<TARGET_OBJECTS:st_render>
    $<TARGET_OBJECTS:st_render_core> $<TARGET_OBJECTS:st_gpu>)
target_include_directories(st_render_test PRIVATE port/include)
target_link_libraries(st_render_test PRIVATE st_gte) # the field of view's stgte_scaled_h
target_compile_options(st_render_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(ST_SDL3)
    target_compile_definitions(st_render_test PRIVATE ST_HAVE_GL=1)
    target_link_libraries(st_render_test PRIVATE SDL3::SDL3)
    if(ST_VULKAN)
        # (st_render is an object library: its usage requirements are not passed on)
        target_compile_definitions(st_render_test PRIVATE ST_HAVE_VULKAN=1)
        target_link_libraries(st_render_test PRIVATE Vulkan::Headers)
    endif()
    if(WIN32)
        add_dependencies(st_render_test st_sdl3_dll) # (the copy rule beside zeptar's)
    endif()
endif()
if(NOT WIN32)
    target_link_libraries(st_render_test PRIVATE m)
endif()
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_render)
add_test(NAME st_render_test COMMAND st_render_test ${CMAKE_BINARY_DIR}/test_render)
set_tests_properties(st_render_test PROPERTIES SKIP_RETURN_CODE 77)
# the Vulkan backend (docs/VULKAN.md "Validation"): the same tests on the GPU and on Mesa's CPU driver (llvmpipe), with
# the validation layers on (any error fails); then every picture of the GL run against the Vulkan run's. 77 (skipped):
# no Vulkan device. Host layers that insert themselves (overlays, frame generators) are kept out.
if(ST_VULKAN)
    foreach(device gpu llvmpipe)
        add_test(NAME st_render_test_vulkan_${device} COMMAND st_render_test ${CMAKE_BINARY_DIR}/test_render vulkan)
        set(environment ST_VK_VALIDATION=1 VK_LOADER_LAYERS_DISABLE=~implicit~)
        if(device STREQUAL llvmpipe)
            list(APPEND environment ST_VK_DEVICE=llvmpipe)
        endif()
        set_tests_properties(st_render_test_vulkan_${device} PROPERTIES ENVIRONMENT "${environment}"
            SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "\\[vulkan\\] error")
    endforeach()
    add_test(NAME st_render_test_gl_vs_vulkan COMMAND st_render_test ${CMAKE_BINARY_DIR}/test_render gl-vs-vulkan)
    set_tests_properties(st_render_test_gl_vs_vulkan PROPERTIES ENVIRONMENT "VK_LOADER_LAYERS_DISABLE=~implicit~"
        SKIP_RETURN_CODE 77)
endif()

# ---- Tests ---------------------------------------------------------------------------------------
# (port/gte registers st_gte_test_gte, st_gte_test_libgte and st_gte_test_libgte_retail; the last
# checks LIBGTE's generated tables against ST_RETAIL_EXE/ST_RETAIL_VS_EXE when they are set)
# the reference renderer's rasteriser and command processor (port/gpu/tests)
add_test(NAME st_gpu_test COMMAND st_gpu_test)
# LIBGPU's ClearImage/ClearImage2 as Psy-Q's _clr (port/sdk/tests): a whole-VRAM clear clears it
add_test(NAME st_libgpu_test COMMAND st_libgpu_test)
# every overlay's and ST's .data/.bss symbols lie between their image's markers
add_test(NAME image_layout
    COMMAND ${CMAKE_COMMAND} -DNM=${ST_NM} -DEXE=$<TARGET_FILE:zeptar> "-DIMAGES=${ST_IMAGES}"
        -P ${CMAKE_SOURCE_DIR}/cmake/check_image_layout.cmake)
add_test(NAME st_duplicates
    COMMAND ${CMAKE_COMMAND} -DNM=${ST_NM} "-DOBJECTS=$<TARGET_OBJECTS:st_game>"
        "-DALLOWED=${ST_ALLOWED_DUPLICATES}" -P ${CMAKE_SOURCE_DIR}/cmake/check_duplicates.cmake)
set(ST_ALLOWED_DUPLICATES_VS DAT_80063310 both_items_requested camera_speed choice_slider current_fighter fight_banner
    menu_sound_vab_id mesh_mirror mesh_semi_trans requested_items round_index round_phase round_timer round_wins
    save_loaded_1p save_loaded_2p screen_start_frame)
add_test(NAME vs_duplicates
    COMMAND ${CMAKE_COMMAND} -DNM=${ST_NM} "-DOBJECTS=$<TARGET_OBJECTS:prg_vs>" -DPROGRAM=VS.EXE
        "-DALLOWED=${ST_ALLOWED_DUPLICATES_VS}" -P ${CMAKE_SOURCE_DIR}/cmake/check_duplicates.cmake)
# The tests that need the retail disc (-DST_TEST_DISC=... or ST_DISC in the environment): a headless
# boot, the front end, save states, the shop and tablet warps.
set(ST_TEST_DISC "$ENV{ST_DISC}" CACHE FILEPATH "Retail disc image (.bin/.cue) for the boot test")
# Without one (CI has no game data) they are still registered, and each reports itself skipped.
if(ST_TEST_DISC AND EXISTS "${ST_TEST_DISC}")
    set(ST_HAVE_DISC ON)
else()
    set(ST_HAVE_DISC OFF)
endif()
# add_test(NAME name ...) for a test that needs the disc: without it, a test that reports itself skipped
# (the other arguments must hold no list: st_state_test registers its own)
function(st_disc_test name)
    if(ST_HAVE_DISC)
        add_test(NAME ${name} ${ARGN})
    else()
        add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -E echo "SKIP: needs the retail disc (ST_TEST_DISC or ST_DISC)")
        set_tests_properties(${name} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP: needs the retail disc")
    endif()
endfunction()
# the game's names off the disc (port/platform/names.c): known names, no unknown glyph, the glyph
# tables line up with the disc's fonts; the list in test_names/names.txt
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_names)
st_disc_test(st_mods_disc COMMAND st_mods_disc_test ${ST_TEST_DISC})
st_disc_test(st_area_disc COMMAND st_area_test ${ST_TEST_DISC})
st_disc_test(st_area_map_disc COMMAND st_area_map_test ${ST_TEST_DISC})
# the editor's files of an area whose creatures have skeletons, and the areas' list (docs/AREA_FILES.md)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_area ${CMAKE_BINARY_DIR}/test_area_new)
st_disc_test(area_export COMMAND zeptar --disc ${ST_TEST_DISC} --headless --area-export 17:${CMAKE_BINARY_DIR}/test_area)
st_disc_test(area_export_new COMMAND zeptar --disc ${ST_TEST_DISC} --headless --area-export 7:${CMAKE_BINARY_DIR}/test_area_new)
st_disc_test(area_export_list COMMAND zeptar --disc ${ST_TEST_DISC} --headless --area-export
    list:${CMAKE_BINARY_DIR}/test_area)
# the mods' scripts in the game (tools/scripts_test): events, what they ask, saves, an endless one, a reload
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    # the random player (docs/FUZZING.md): a short run, twice from its seed and once from its file, all three the same
    st_disc_test(fuzz_smoke COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/fuzz/fuzz.py --exe $<TARGET_FILE:zeptar>
        --disc ${ST_TEST_DISC} --twice --runs 1 --seed 3 --ticks 2000 -j 1 --out ${CMAKE_BINARY_DIR}/test_fuzz)
    # the game's card screens with cards it did not write, and with one it did (docs/SANITIZERS.md, F4)
    st_disc_test(card_screens COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/card_test/run.py
        --exe $<TARGET_FILE:zeptar> --disc ${ST_TEST_DISC} --out ${CMAKE_BINARY_DIR}/test_card_screens)
    # New Game+ from a cleared save: what is brought and collected, all else as in a new game
    st_disc_test(new_game_plus COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/new_game_plus_test.py
        $<TARGET_FILE:zeptar> ${ST_TEST_DISC} ${CMAKE_BINARY_DIR}/test_new_game_plus)
    st_disc_test(mods_scripts COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/scripts_test/run.py
        --zeptar $<TARGET_FILE:zeptar> --disc ${ST_TEST_DISC} --work ${CMAKE_BINARY_DIR}/test_scripts)
    set_tests_properties(mods_scripts PROPERTIES SKIP_RETURN_CODE 77)
endif()
st_disc_test(st_names_disc COMMAND st_names_test --disc ${ST_TEST_DISC} --dump ${CMAKE_BINARY_DIR}/test_names/names.txt)
st_disc_test(st_card_icon_disc COMMAND st_card_icon_test --disc ${ST_TEST_DISC})
st_disc_test(dump_names COMMAND zeptar --disc ${ST_TEST_DISC} --dump-names ${CMAKE_BINARY_DIR}/test_names/names_cli.txt)
# the launcher's questions to the game (docs/LAUNCHER.md): the disc check on the retail disc and on a file that is
# no disc (the build folder's CMakeCache.txt), each in a data folder of its own; the data status after the check
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_launcher) # (the data folder is made, not its parents)
st_disc_test(check_disc COMMAND zeptar --check-disc ${ST_TEST_DISC})
add_test(NAME check_disc_wrong COMMAND zeptar --check-disc ${CMAKE_BINARY_DIR}/CMakeCache.txt)
set_tests_properties(check_disc_wrong PROPERTIES PASS_REGULAR_EXPRESSION "@error "
    ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_launcher/wrong_data")
if(ST_HAVE_DISC)
    set_tests_properties(check_disc PROPERTIES PASS_REGULAR_EXPRESSION "@done"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_launcher/disc_data")
    add_test(NAME data_status COMMAND zeptar --data-status)
    set_tests_properties(data_status PROPERTIES DEPENDS check_disc PASS_REGULAR_EXPRESSION "@disc-ok"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_launcher/disc_data")
endif()
# (no --renderer: the default, the native renderer; every other test names its renderer)
st_disc_test(boot_headless COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend --frames 300
    --max-vblanks 20000)
if(ST_HAVE_DISC AND ST_SDL3)
    set_tests_properties(boot_headless PROPERTIES PASS_REGULAR_EXPRESSION "\\[render\\] native: modern")
endif()
# the renderers (docs/M2_CORE.md): the oracle and the native renderer each boot and draw; the native
# one also through its frame dumps and VRAM view; the comparison harness runs and reports
foreach(r oracle native)
    st_disc_test(boot_headless_${r} COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --frames 300 --max-vblanks 20000 --renderer ${r})
endforeach()
st_disc_test(render_native_dump COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --frames 200 --max-vblanks 20000 --renderer native --render-debug vram --dump-frames ${CMAKE_BINARY_DIR}/test_render/dump
    --dump-every 100)
# in the comparison build the oracle draws only the paths asked for (the census classifies its
# primitives): with none, both pictures are black and every picture matches. Later phases add
# their paths here (M2c: world on s_idle, s_walk, ...; docs/M2_CORE.md "Comparison")
st_disc_test(render_compare_none COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --frames 200 --max-vblanks 20000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_none --draw-only none
    --render-compare-every 10)
if(ST_STATE_COMPARE)
    set_tests_properties(render_compare_none PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit")
else()
    set_tests_properties(render_compare_none PROPERTIES PASS_REGULAR_EXPRESSION "compare: [1-9][0-9]* pictures")
endif()
# the Berserker's flame (effect 89, docs/FX_COMPARE.md): --fx-test makes the BERZERKER in area 18 cast
# it in front of the player; its fire starts under the floor, drawn over it on the PS1 by its OT
# slots. Vblanks 781-830 hold the fire's rise: the native renderer drew 3 effect pixels there before
# effect-bias and effect-floor (port/render/render_model.c, docs/M2_MODELS.md), 954 with effect-bias
# alone, 1,420 with both
st_disc_test(fx_berserker_flame COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --teleport 18 --fx-test 300:heal,300:still,700:cast:89:5000 --max-vblanks 830
    --render-compare ${CMAKE_BINARY_DIR}/test_render/fx_berserker_flame --render-compare-look modern
    --render-compare-effects 1 --render-compare-from 781)
if(ST_HAVE_DISC)
    set_tests_properties(fx_berserker_flame PROPERTIES PASS_REGULAR_EXPRESSION
        "native effect pixels [1-9][0-9][0-9][0-9]+ in [3-9] pictures")
endif()
# the HUD's damage numbers at 16:9: every digit of every row at the left edge (docs/M2_FEATURES.md "The HUD")
st_disc_test(hud_damage_numbers COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar>
    -DDIR=${CMAKE_BINARY_DIR}/test_render/damage_numbers -DDISC=${ST_TEST_DISC}
    -P ${CMAKE_SOURCE_DIR}/cmake/damage_numbers_check.cmake)
if(ST_STATE_COMPARE)
    # M2c, the world alone (docs/M2_WORLD.md "Comparison"): the native world in the PS1 look against
    # the oracle's world primitives. Area 0 idle; then area 0's first arrival point with the tour's
    # walk, turn, attack and look, down the stairwell where vis_lists holds more than 128 blocks
    # (the "Now Loading" picture is an M2e frame operation: it matches too)
    st_disc_test(render_compare_world COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --frames 600 --max-vblanks 20000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_world --draw-only world)
    set_tests_properties(render_compare_world PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit")
    st_disc_test(render_compare_world_stairs COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --teleport 0:1 --input ${CMAKE_SOURCE_DIR}/tools/state_tests/world_walk.txt --input-sync 300000
        --frames 450 --max-vblanks 5000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_world_stairs
        --draw-only world)
    set_tests_properties(render_compare_world_stairs PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit")
    # M2d, the models alone (docs/M2_MODELS.md "Comparison"): creatures, objects, items and the
    # hands in the PS1 look against the oracle's model primitives. Area 0 idle (the hands, the
    # doors); area 0 with the tour's walk and attack (the swing), world and models together; the
    # snake lady's shop in area 44 (an NPC; with M2e's frame operations the loading picture and the
    # shop's entry, drawn with the VRAM as it was, match too)
    st_disc_test(render_compare_model COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --frames 600 --max-vblanks 20000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_model --draw-only model)
    set_tests_properties(render_compare_model PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit")
    st_disc_test(render_compare_model_walk COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --teleport 0:1 --input ${CMAKE_SOURCE_DIR}/tools/state_tests/world_walk.txt --input-sync 300000
        --frames 450 --max-vblanks 5000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_model_walk
        --draw-only world,model)
    set_tests_properties(render_compare_model_walk PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit")
    st_disc_test(render_compare_model_npc COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --teleport 44:1 --frames 300 --max-vblanks 5000
        --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_model_npc --draw-only model)
    set_tests_properties(render_compare_model_npc PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit")
    # M2e, everything ST.EXE draws (docs/M2_2D.md "Comparison"): the HUD, text, windows, menus,
    # fades, effects and the frame operations, with the world and the models, all paths. Area 0
    # from the loading screen on; area 0 with the tour's walk and attack; the snake lady's shop
    # (area 44: her dialogue, the shop's entry drawn with the VRAM as it was); area 47's arrival,
    # a shop over the saved screen; the pause menu (SELECT) over its saved screen, then its pages
    st_disc_test(render_compare_all COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --frames 600 --max-vblanks 20000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_all)
    st_disc_test(render_compare_all_walk COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --teleport 0:1 --input ${CMAKE_SOURCE_DIR}/tools/state_tests/world_walk.txt --input-sync 300000
        --frames 450 --max-vblanks 5000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_all_walk)
    st_disc_test(render_compare_all_npc COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --teleport 44:1 --frames 300 --max-vblanks 5000
        --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_all_npc)
    st_disc_test(render_compare_all_shop COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --teleport 47:1 --frames 300 --max-vblanks 3000
        --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_all_shop)
    st_disc_test(render_compare_all_menu COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --input ${CMAKE_SOURCE_DIR}/tools/state_tests/menu_select.txt --input-sync 1528
        --frames 900 --max-vblanks 8000 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_all_menu)
    set_tests_properties(render_compare_all render_compare_all_walk render_compare_all_npc render_compare_all_shop
        render_compare_all_menu PROPERTIES PASS_REGULAR_EXPRESSION "compare: [1-9][0-9]* pictures, 0 over the limit")
    # M2f, the front-end programs (docs/M2_FRONTEND.md "Comparison"): STR.EXE from power-on (AGETEC.STR,
    # the FROM SOFTWARE logo's fades, OPEN.STR: 24-bit movies); TITLE.EXE (the title, its timeout's fade,
    # DEMO.STR with the title blended over it); OPTXT.EXE (the text pages, the picture of part 2); END.EXE
    # (END.STR 24-bit, then STAFF.STR 16-bit under the staff roll). They end at the vblank limit (exit 2)
    st_disc_test(render_compare_fe_boot COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --max-vblanks 1500 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_fe_boot)
    st_disc_test(render_compare_fe_title COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start title --max-vblanks 1700 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_fe_title)
    st_disc_test(render_compare_fe_optxt COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start optxt --max-vblanks 1700 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_fe_optxt)
    st_disc_test(render_compare_fe_end COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start end --max-vblanks 5600 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_fe_end)
    # VS.EXE's setup page (its first picture, one the PS1's drawing shows a frame later, is over)
    st_disc_test(render_compare_fe_vs COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start vs --max-vblanks 900 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_fe_vs)
    set_tests_properties(render_compare_fe_vs PROPERTIES PASS_REGULAR_EXPRESSION
        "front end: [1-9][0-9]* pictures, [01] over")
    set_tests_properties(render_compare_fe_boot render_compare_fe_title render_compare_fe_optxt render_compare_fe_end
        PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit.*front end: [1-9][0-9]* pictures, 0 over")
    # M2g: the comparison is the PS1 look at 1x whatever the picture features say: with widescreen, MSAA
    # and supersampling asked for, the pause menu's run still matches (every feature off in the PS1 look)
    st_disc_test(render_compare_features_menu COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --input ${CMAKE_SOURCE_DIR}/tools/state_tests/menu_select.txt --input-sync 1528
        --frames 900 --max-vblanks 8000 --window 1280x720 --msaa 8 --supersample 2 --render-filter 3point
        --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_features_menu)
    set_tests_properties(render_compare_features_menu PROPERTIES PASS_REGULAR_EXPRESSION
        "compare: [1-9][0-9]* pictures, 0 over the limit")
    # M2g: the pause menu and its pages shown natively at 16:9 (widescreen over the saved screen of play)
    st_disc_test(render_native_dump_wide_menu COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --start st --input ${CMAKE_SOURCE_DIR}/tools/state_tests/menu_select.txt --input-sync 1528
        --frames 900 --max-vblanks 8000 --renderer native --window 1280x720
        --dump-frames ${CMAKE_BINARY_DIR}/test_render/dump_wide_menu --dump-every 100)
    # the pause menu at 16:9 keeps the widescreen world behind it, darkened as retail darkens its saved screen
    # (cmake/menu_wide_check.cmake: the columns beside the 4:3 box against the play picture before SELECT)
    st_disc_test(render_native_wide_menu_backdrop
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_render/wide_menu_backdrop
            -DDISC=${ST_TEST_DISC} -DINPUT=${CMAKE_SOURCE_DIR}/tools/state_tests/menu_select.txt
            -P ${CMAKE_SOURCE_DIR}/cmake/menu_wide_check.cmake)
endif()
# M2f: the front end shown natively (movies 24-bit, the logo, the title), in modern at 3x
st_disc_test(render_native_dump_fe COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
    --max-vblanks 900 --renderer native --render-scale 3 --dump-frames ${CMAKE_BINARY_DIR}/test_render/dump_fe
    --dump-every 100)
set_tests_properties(render_native_dump_fe PROPERTIES PASS_REGULAR_EXPRESSION "vblank limit reached")
# M2g, the picture features (docs/M2_FEATURES.md): play at 16:9 with 4x MSAA (the HUD at the edges);
# the front end at 21:9 (pillarboxed) with 2x supersampling, the 3-point filter and sharp pictures; a
# settings file read headless, with the command line over it (and a key it does not know, ignored)
st_disc_test(render_native_dump_wide COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --frames 300 --max-vblanks 20000 --renderer native --window 1280x720 --msaa 4
    --dump-frames ${CMAKE_BINARY_DIR}/test_render/dump_wide --dump-every 100)
set_tests_properties(render_native_dump_wide PROPERTIES PASS_REGULAR_EXPRESSION
    "native: modern; msaa 4, supersample 1, aspect auto")
st_disc_test(render_native_dump_features COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
    --max-vblanks 900 --renderer native --window 640x360 --aspect 21:9 --supersample 2 --render-filter 3point
    --dump-frames ${CMAKE_BINARY_DIR}/test_render/dump_features --dump-every 100)
set_tests_properties(render_native_dump_features PROPERTIES PASS_REGULAR_EXPRESSION "vblank limit reached")
# M2h, the high frame rate (docs/M2_HIGHFPS.md): play at a simulated 240 Hz display, the pictures between the
# 20 Hz ticks interpolated (the camera walking in; a creature in area 20) and none in the PS1 look (20 fps)
st_disc_test(render_highfps COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --frames 300 --max-vblanks 20000 --renderer native --display-hz 240)
set_tests_properties(render_highfps PROPERTIES PASS_REGULAR_EXPRESSION
    "pictures: [0-9]+ presented, [1-9][0-9][0-9]+ interpolated, [0-9]+ snapped .interpolate 1.")
# the PS1 look keeps the player's frame rate (docs/M2_HIGHFPS.md section 10): in-between pictures, the world and the
# models replayed through the picture's camera in the PS1's arithmetic; the check (the replay through each tick's own
# camera gives the record's translations and vertices) finds no difference. Standing (area 0), in a fight (area 20:
# moving creatures, parts replayed), and none with interpolation off
st_disc_test(render_highfps_ps1 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --frames 300 --max-vblanks 20000 --renderer native --display-hz 240 --ps1-look)
set_tests_properties(render_highfps_ps1 PROPERTIES PASS_REGULAR_EXPRESSION
    "pictures: [0-9]+ presented, [1-9][0-9]+ interpolated, 0 snapped .interpolate 1, the PS1 look.\n[^\n]*PS1 look between the ticks: [1-9][0-9]+ worlds and [0-9]+ parts replayed through the picture's camera; checked [1-9][0-9]+ records .0 differ. and [1-9][0-9]+ parts .0 differ.")
st_disc_test(render_highfps_ps1_combat COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --teleport 20 --max-vblanks 700 --renderer native --display-hz 240 --ps1-look)
set_tests_properties(render_highfps_ps1_combat PROPERTIES PASS_REGULAR_EXPRESSION
    "PS1 look between the ticks: [1-9][0-9]+ worlds and [1-9][0-9][0-9]+ parts replayed through the picture's camera; checked [1-9][0-9]+ records .0 differ. and [1-9][0-9][0-9]+ parts .0 differ.")
st_disc_test(render_highfps_ps1_off COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --frames 300 --max-vblanks 20000 --renderer native --display-hz 240 --ps1-look --interpolate 0)
set_tests_properties(render_highfps_ps1_off PROPERTIES PASS_REGULAR_EXPRESSION
    "pictures: [0-9]+ presented, 0 interpolated, 0 snapped .interpolate 0, the PS1 look.")
# smooth texture animation (docs/M2_HIGHFPS.md section 9): area 3's lava page placed between the ticks at a
# simulated 240 Hz display
st_disc_test(render_texanim COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --start st --teleport 3
    --frames 120 --max-vblanks 20000 --renderer native --display-hz 240)
set_tests_properties(render_texanim PROPERTIES PASS_REGULAR_EXPRESSION
    "smooth texture animation: [1-9][0-9][0-9]+ pictures")
# in the PS1 look the page moves in whole texels (render_texanim_whole): the pictures between the ticks still move it
st_disc_test(render_texanim_ps1 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --start st --teleport 3
    --frames 120 --max-vblanks 20000 --renderer native --display-hz 240 --ps1-look)
set_tests_properties(render_texanim_ps1 PROPERTIES PASS_REGULAR_EXPRESSION
    "smooth texture animation: [1-9][0-9][0-9]+ pictures")
st_disc_test(render_settings_file COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --frames 60 --max-vblanks 20000 --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/render_settings.ini
    --msaa 2)
set_tests_properties(render_settings_file PROPERTIES PASS_REGULAR_EXPRESSION
    "ignoring not_a_key = 1.*native: modern; msaa 2, supersample 1, aspect 1.778, scale 0, filter 3point, texture aa 8, draw distance 2")
# gpu = vulkan (docs/VULKAN.md "Validation") on the game itself, with the validation layers on (an error fails):
# play compared with the oracle as render_compare_all; play at 16:9 with 4x MSAA, the lighting features and a 240 Hz
# display; the oracle shown through the Vulkan window picture; the F1 menu's pictures through Dear ImGui's Vulkan backend
if(ST_VULKAN)
    set(vk_env ST_VK_VALIDATION=1 VK_LOADER_LAYERS_DISABLE=~implicit~)
    st_disc_test(vulkan_render_compare_all COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --skip-frontend --frames 600 --max-vblanks 20000 --gpu vulkan
        --render-compare ${CMAKE_BINARY_DIR}/test_render/vulkan_compare_all)
    st_disc_test(vulkan_play_features COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --frames 300 --max-vblanks 20000 --gpu vulkan --renderer native --window 1280x720 --msaa 4 --ssao 60
        --darkness 40 --vignette 30 --film-grain 20 --display-hz 240
        --dump-frames ${CMAKE_BINARY_DIR}/test_render/vulkan_dump --dump-every 100)
    st_disc_test(vulkan_oracle COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --frames 120 --max-vblanks 20000 --gpu vulkan --renderer oracle)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_render/vulkan ${CMAKE_BINARY_DIR}/test_render/vulkan_switch)
    st_disc_test(vulkan_menu_shot COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 700 --gpu vulkan --renderer native --window 1280x720
        --ui-shot display@500,tools@560,bindings@600,bindings:end@640
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/vulkan)
    # the pipelines made ahead (docs/VULKAN.md): the cache kept on disk is written by the first run, read by the second,
    # and a damaged one is left alone; the disc read ahead on its thread, from a hard disk, in the same runs
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_render/vulkan_cache)
    set(vulkan_cache zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend --frames 60 --max-vblanks 20000
        --gpu vulkan --renderer native --window 640x480 --msaa 4)
    st_disc_test(vulkan_cache_clean COMMAND ${CMAKE_COMMAND} -E rm -f
        ${CMAKE_BINARY_DIR}/test_render/vulkan_cache/vulkan-pipelines.bin)
    st_disc_test(vulkan_cache_first COMMAND ${vulkan_cache} --disc-ahead 1 --slow-disc 1,2000)
    st_disc_test(vulkan_cache_kept COMMAND ${vulkan_cache})
    st_disc_test(vulkan_cache_damage COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/LICENSE
        ${CMAKE_BINARY_DIR}/test_render/vulkan_cache/vulkan-pipelines.bin)
    st_disc_test(vulkan_cache_damaged COMMAND ${vulkan_cache})
    if(ST_HAVE_DISC)
        set_tests_properties(vulkan_cache_first vulkan_cache_kept vulkan_cache_damaged PROPERTIES
            ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_render/vulkan_cache"
            FAIL_REGULAR_EXPRESSION "\\[vulkan\\] error|not foreseen: |cannot write|did not start")
        set_tests_properties(vulkan_cache_first PROPERTIES DEPENDS vulkan_cache_clean PASS_REGULAR_EXPRESSION
            " 0 KB kept.*pipelines: [0-9]+, [1-9][0-9]* made ahead, 0 not foreseen.*the game waited")
        set_tests_properties(vulkan_cache_kept PROPERTIES DEPENDS vulkan_cache_first PASS_REGULAR_EXPRESSION
            " [1-9][0-9]* KB kept")
        set_tests_properties(vulkan_cache_damage PROPERTIES DEPENDS vulkan_cache_kept)
        set_tests_properties(vulkan_cache_damaged PROPERTIES DEPENDS vulkan_cache_damage PASS_REGULAR_EXPRESSION
            " 0 KB kept")
    endif()
    # the F1 menu's Graphics API switched live (docs/VULKAN.md "Use"): GL -> Vulkan -> GL -> Vulkan with the menu
    # open, and once more while the oracle's picture is shown; each switch reopens the window on the other GPU
    st_disc_test(vulkan_gpu_switch COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 700 --gpu gl --renderer native --window 1280x720 --ui-shot display@400,graphics@480
        --ui-set 405:gpu=vulkan,485:gpu=gl,540:gpu=vulkan,580:renderer=oracle,620:gpu=gl
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/vulkan_switch)
    if(ST_HAVE_DISC)
        set_tests_properties(vulkan_gpu_switch PROPERTIES PASS_REGULAR_EXPRESSION
            "on vulkan .was gl.*ui_display_000400.png.*on gl .was vulkan.*ui_graphics_000480.png.*on vulkan .was gl.*on gl .was vulkan")
        set_tests_properties(vulkan_render_compare_all vulkan_play_features vulkan_oracle vulkan_menu_shot
            vulkan_gpu_switch PROPERTIES
            ENVIRONMENT "${vk_env}" FAIL_REGULAR_EXPRESSION "\\[vulkan\\] error|\\[vulkan\\] not foreseen|Vulkan: VkResult|did not open|did not start")
        set_tests_properties(vulkan_render_compare_all PROPERTIES PASS_REGULAR_EXPRESSION
            "compare: [1-9][0-9]* pictures, 0 over the limit")
        set_tests_properties(vulkan_play_features PROPERTIES PASS_REGULAR_EXPRESSION
            "\\[vulkan\\] [^\n]*MSAA.*pictures: [0-9]+ presented, [1-9][0-9][0-9]+ interpolated")
        set_tests_properties(vulkan_menu_shot PROPERTIES PASS_REGULAR_EXPRESSION
            "1280x720, [^\n]*ui_display_000500.png.*1280x720, [^\n]*ui_tools_000560.png.*ui_bindings_000600.png.*ui_bindings_end_000640.png")
    endif()
endif()
# the F1 menu (docs/F1_MENU.md): its pictures headless over play in both renderers, at the window's resolution;
# its settings written into the settings file as the menu writes them
if(ST_SDL3)
    st_disc_test(menu_shot_native COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 700 --renderer native --window 1280x720 --ui-shot display@500,tools@560
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render)
    set_tests_properties(menu_shot_native PROPERTIES PASS_REGULAR_EXPRESSION
        "1280x720, [^
]*ui_display_000500.png.*1280x720, [^
]*ui_tools_000560.png")
    # the player menu (F1, port/ui/player_menu.h): its pages in the game's art and its font (Cabin loaded:
    # port/ui/menu_fonts.h), the developers' menu beside it (dev-TAB), and its keys and mouse
    # (tools/kbm/player_menu_events.txt)
    st_disc_test(player_menu_shot COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 820 --renderer native --window 1280x720
        --ui-shot hint@440,display@500,controls@560,bindings@620,bindings:end@680,guide@720,audio@740,dev-display@760,setup@780
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render)
    set_tests_properties(player_menu_shot PROPERTIES PASS_REGULAR_EXPRESSION
        "ui_hint_000440.png.*ui_display_000500.png.*ui_controls_000560.png.*ui_bindings_000620.png.*ui_bindings_end_000680.png.*ui_guide_000720.png.*ui_audio_000740.png.*ui_dev-display_000760.png.*setup opens .the first start, page welcome.*ui_setup_000780.png"
        FAIL_REGULAR_EXPRESSION "no player menu|RmlUi:|has no image|no game art|did not load")
    # the same at 4:3 (the window fitted to the width, the help still a column), and an old section id (menu: now in
    # General)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_render/4x3)
    st_disc_test(player_menu_shot_4x3 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 640 --renderer native --window 960x720 --ui-shot graphics@500,bindings@540,menu@580
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/4x3)
    set_tests_properties(player_menu_shot_4x3 PROPERTIES PASS_REGULAR_EXPRESSION
        "960x720, [^\n]*ui_graphics_000500.png.*ui_bindings_000540.png.*ui_menu_000580.png"
        FAIL_REGULAR_EXPRESSION "no player menu|RmlUi:|has no image|no game art|did not load")
    # the controller's pictures (port/ui/pad_glyphs.h, tools/kbm/pad_glyphs_menu.txt): with the Switch look forced, a
    # controller press makes the hint, Key Bindings (its prompt bar and its controller slots) and the setup show
    # its pictures, and still after a key press; on Auto the key press brings the keys back; "game", an older settings file's word, is the PlayStation look
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_render/pad_glyphs)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_render/pad_glyphs_auto)
    st_disc_test(pad_glyphs_menu COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 640 --renderer native --window 1280x720 --render-settings none --pad-glyphs switch
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_glyphs_menu.txt
        --ui-shot hint@440,bindings:end@500,setup-controls@540,bindings@600
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/pad_glyphs)
    set_tests_properties(pad_glyphs_menu PROPERTIES PASS_REGULAR_EXPRESSION
        "button pictures: switch .pad_glyphs switch.*hint prompts: switch.*ui_hint_000440.png.*menu prompts: switch.*ui_bindings_end_000500.png.*setup prompts: switch.*ui_setup-controls_000540.png.*menu prompts: switch.*ui_bindings_000600.png"
        FAIL_REGULAR_EXPRESSION "RmlUi:|did not load|prompts: keys")
    st_disc_test(pad_glyphs_auto COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 640 --renderer native --window 1280x720 --render-settings none --pad-glyphs auto
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_glyphs_menu.txt --ui-shot bindings@500,bindings@600
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/pad_glyphs_auto)
    set_tests_properties(pad_glyphs_auto PROPERTIES PASS_REGULAR_EXPRESSION
        "menu prompts: (playstation|xbox|switch).*ui_bindings_000500.png.*menu prompts: keys.*ui_bindings_000600.png"
        FAIL_REGULAR_EXPRESSION "RmlUi:|did not load")
    st_disc_test(pad_glyphs_game COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 560 --renderer native --window 1280x720 --render-settings none --pad-glyphs game
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_glyphs_menu.txt --ui-shot bindings@500
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/pad_glyphs)
    set_tests_properties(pad_glyphs_game PROPERTIES PASS_REGULAR_EXPRESSION
        "button pictures: playstation .pad_glyphs playstation.*menu prompts: playstation.*ui_bindings_000500.png"
        FAIL_REGULAR_EXPRESSION "RmlUi:|did not load|prompts: (switch|xbox)")
    # the Load screen's prompts (tools/kbm/pad_glyphs_saves.txt): opened by the keys, the Xbox look's when that is
    # chosen; on Auto the keys', then the controller's after a press in it; the automap's keys in the PlayStation look after a controller press in play
    st_disc_test(pad_glyphs_saves COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 700 --renderer native --window 1280x720 --render-settings none --pad-glyphs xbox --saves
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_glyphs_saves.txt --ui-shot saves-load@640
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/pad_glyphs)
    set_tests_properties(pad_glyphs_saves PROPERTIES PASS_REGULAR_EXPRESSION
        "the Load screen opens.*saves prompts: xbox.*ui_saves-load_000640.png"
        FAIL_REGULAR_EXPRESSION "RmlUi:|did not load|prompts: keys")
    st_disc_test(pad_glyphs_saves_auto COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 700 --renderer native --window 1280x720 --render-settings none --pad-glyphs auto --saves
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_glyphs_saves.txt --ui-shot saves-load@640
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/pad_glyphs_auto)
    set_tests_properties(pad_glyphs_saves_auto PROPERTIES PASS_REGULAR_EXPRESSION
        "the Load screen opens.*saves prompts: keys.*saves prompts: (playstation|xbox|switch).*ui_saves-load_000640.png"
        FAIL_REGULAR_EXPRESSION "RmlUi:|did not load")
    st_disc_test(pad_glyphs_automap COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 600 --renderer native --window 1280x720 --render-settings none --pad-glyphs playstation
        --automap --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_glyphs_menu.txt --automap-shot full@500
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_render/pad_glyphs)
    set_tests_properties(pad_glyphs_automap PROPERTIES PASS_REGULAR_EXPRESSION
        "\\[automap\\] prompts: playstation.*amap_full_000500.png"
        FAIL_REGULAR_EXPRESSION "RmlUi:|did not load|automap\\] prompts: keys")
    # Key Bindings (tools/kbm/player_menu_bindings.txt): a key slot takes a key, a controller slot ignores a key and
    # takes a button, Delete while waiting empties, F1 gives up (the menu stays open), Delete empties a slot, the
    # wait gives up after 5 s; nothing saved
    st_disc_test(player_menu_bindings COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 1040 --renderer native --window 1280x720 --render-settings none --ui-open bindings
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_bindings.txt)
    set_tests_properties(player_menu_bindings PROPERTIES PASS_REGULAR_EXPRESSION
        "bindings, row 4 .Walk Forward.*forward slot 0 = K\n.*forward slot 2 = Pad a\n.*forward slot 2 emptied\n.*rebinding cancelled\n.*bindings, row 4 .Walk Forward.\n.*forward slot 0 emptied\n.*rebinding gave up.*Walk Forward., closed"
        FAIL_REGULAR_EXPRESSION "RmlUi:|slot [0-9] = J")
    # ... and takes the wheel, a side button and a trigger (tools/kbm/player_menu_rebind.txt)
    st_disc_test(player_menu_rebind COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 600 --renderer native --window 1280x720 --render-settings none --ui-open bindings
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_rebind.txt)
    set_tests_properties(player_menu_rebind PROPERTIES PASS_REGULAR_EXPRESSION
        "right_hand slot 0 = Wheel Up\n.*right_hand slot 1 = Mouse X2\n.*right_hand slot 2 = Pad lefttrigger\n"
        FAIL_REGULAR_EXPRESSION "RmlUi:")
    # the sticks rest while the F1 menu is open and the game runs on behind it (tools/kbm/sticks_menu_events.txt): the
    # stick pushed from 300 turns nothing until the menu closes at 320, and nothing again from 360
    configure_file(tools/kbm/sticks_menu_settings.ini ${CMAKE_BINARY_DIR}/test_sticks/sticks_menu_settings.ini COPYONLY)
    st_disc_test(sticks_f1 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 440 --renderer native --window 1280x720 --kbm-log --ui-open bindings
        --render-settings ${CMAKE_BINARY_DIR}/test_sticks/sticks_menu_settings.ini
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/sticks_menu_events.txt)
    set_tests_properties(sticks_f1 PROPERTIES PASS_REGULAR_EXPRESSION
        "vblank 317 look yaw 3072 .*vblank 323 look yaw 2992 .*vblank 359 look yaw 2512 .*vblank 398 look yaw 2512 "
        FAIL_REGULAR_EXPRESSION "RmlUi:")
    # the game's BUTTON option opens Key Bindings on the controller slot, never the game's own page; Escape returns to
    # the options page still on BUTTON, and E opens it again (tools/kbm/button_page.txt; docs/CONTROLS.md)
    st_disc_test(button_page COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 900 --renderer native --window 1280x720 --render-settings none --ui-open bindings
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/button_page.txt)
    set_tests_properties(button_page PROPERTIES PASS_REGULAR_EXPRESSION
        "the game's BUTTON entry: Key Bindings, row [0-9]+, controller slot.*\n.*BUTTON chosen in the game's options.*closed.*the game's BUTTON entry.*\n.*BUTTON chosen in the game's options"
        FAIL_REGULAR_EXPRESSION "RmlUi:|button_config")
    # with no F1 menu the game's own page opens, but a change there is put back to the defaults at once
    st_disc_test(button_page_fallback COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 840 --renderer oracle --render-settings none
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/button_page_fallback.txt)
    set_tests_properties(button_page_fallback PROPERTIES PASS_REGULAR_EXPRESSION
        "button configuration put back to its defaults" FAIL_REGULAR_EXPRESSION "BUTTON chosen|BUTTON entry")
    # the mouse at rest does not take the focus from the keys as the rows scroll under it; moving, it does
    # (tools/kbm/player_menu_mouse_rest.txt)
    st_disc_test(player_menu_mouse_rest COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 640 --renderer native --window 1280x720 --render-settings none --ui-open bindings
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_mouse_rest.txt)
    set_tests_properties(player_menu_mouse_rest PROPERTIES PASS_REGULAR_EXPRESSION
        "row 11 .Right Hand.*row 12 .Left Hand.*row 18 .Interact.*row 24 .Look Up.*row 26 .Level View.\n.*bindings, row 19 .Next Quick Item."
        FAIL_REGULAR_EXPRESSION "RmlUi:")
    # closed and opened again under a held mouse button, pressed again, the section changed before the release (a
    # sanitizer build sees a freed row used, tools/kbm/player_menu_press_held.txt)
    st_disc_test(player_menu_press_held COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 560 --renderer native --window 1280x720 --render-settings none --ui-open display
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_press_held.txt)
    set_tests_properties(player_menu_press_held PROPERTIES PASS_REGULAR_EXPRESSION
        "closed .vblank 444.*open .vblank 460.*graphics, row 1 .*closed .vblank 500" FAIL_REGULAR_EXPRESSION "AddressSanitizer|RmlUi:")
    st_disc_test(player_menu_input COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 720 --renderer native --window 1280x720 --render-settings none --ui-open display
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_events.txt)
    set_tests_properties(player_menu_input PROPERTIES PASS_REGULAR_EXPRESSION
        "display, row 5 .Frame Interpolation.*graphics, row 1 .*audio, row 1 .*graphics, row 1 .*graphics, row 2 .MSAA., its list open.*graphics, row 2 .MSAA.\n.*display, row 3 .Aspect Ratio.\n.*display, row 3 .Aspect Ratio., its list open.*display, row 3 .Aspect Ratio.\n.*closed\n"
        FAIL_REGULAR_EXPRESSION "RmlUi:|\\[menu\\] [a-z_]+ = ")
    # the Guide (tools/kbm/player_menu_guide.txt): the d-pad down scrolls a long page to its end, then goes to the next
    # topic; up from there goes back to the topic before; B closes
    st_disc_test(player_menu_guide COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 720 --renderer native --window 1280x720 --render-settings none --ui-open guide
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_guide.txt)
    set_tests_properties(player_menu_guide PROPERTIES PASS_REGULAR_EXPRESSION
        "guide, row 3 .Damage.\n.*guide page damage scrolled to ([1-9][0-9]*) of [1-9][0-9]*\n.*guide page damage scrolled to .*guide, row 4 .Elements.\n.*guide, row 3 .Damage.\n.*closed\n"
        FAIL_REGULAR_EXPRESSION "RmlUi:|\\[menu\\] [a-z_]+ = ")
    # the sliders and the mouse: a press on a bar sets it, a drag follows the pointer anywhere, the release saves once
    # (tools/kbm/player_menu_slider.txt, cmake/player_menu_slider_check.cmake)
    st_disc_test(player_menu_slider COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_render/player_menu_slider -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_slider.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/player_menu_slider_check.cmake)
    # Game Speed's bar: Left and Right go between its presets, the mouse sets any percent (tools/kbm/game_speed_menu.txt)
    st_disc_test(game_speed_menu COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_render/game_speed_menu -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/game_speed_menu.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/game_speed_menu_check.cmake)
    # the preview: a change to a setting the picture shows fades the menu out until a press that changes none, or a
    # mouse move onto another row (tools/kbm/player_menu_preview.txt, cmake/player_menu_preview_check.cmake)
    st_disc_test(player_menu_preview COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_render/player_menu_preview -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_preview.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/player_menu_preview_check.cmake)
    # the first-start setup (docs/PRESETS.md): each preset's card picked with the keys, the file written against the
    # docs' table; Skip writes nothing of it
    st_disc_test(setup_presets COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_render/setup_presets -DDOC=${CMAKE_SOURCE_DIR}/docs/PRESETS.md
        -P ${CMAKE_SOURCE_DIR}/cmake/setup_presets_check.cmake)
    # the Mods section, with tools/mods_test's mods: what is said of each, and its picture
    st_disc_test(player_menu_mods COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --mods ${CMAKE_SOURCE_DIR}/tools/mods_test --max-vblanks 460 --renderer native --window 1280x720
        --render-settings none --ui-open mods --ui-shot mods@440 --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render)
    set_tests_properties(player_menu_mods PROPERTIES PASS_REGULAR_EXPRESSION
        "another-game: This mod is for another game.\n.*needs-another: Requires not-here, which is off or not installed.\n.*plain 1.2\n.*with-code: off\n"
        FAIL_REGULAR_EXPRESSION "RmlUi:|Sanitizer")
    # a mod's settings there, changed with the keys and kept (tools/kbm/player_menu_mod_settings.txt)
    st_disc_test(player_menu_mod_settings COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_render/player_menu_mod_settings -DMODS=${CMAKE_SOURCE_DIR}/tools/mods_test
        -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_mod_settings.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/player_menu_mod_settings_check.cmake)
    # its Lighting page and the preview behind it (docs/PRESETS.md "The lighting preview"): the picture follows the
    # settings, no trace in the game, run again in play and Cancel, Classic without the page
    foreach(what picture state again classic)
        st_disc_test(setup_lighting_${what} COMMAND ${CMAKE_COMMAND} -DWHAT=${what} -DEXE=$<TARGET_FILE:zeptar>
            -DTOOL=$<TARGET_FILE:st_state_tool> -DDISC=${ST_TEST_DISC}
            -DDIR=${CMAKE_BINARY_DIR}/test_render/setup_lighting_${what}
            -P ${CMAKE_SOURCE_DIR}/cmake/setup_lighting_check.cmake)
    endforeach()
    # the Cheats section (tools/kbm/player_menu_cheats.txt): no cheat row in any section until five clicks on the
    # ZEPTAR name; then the Cheats section has them all, after Report a Problem
    st_disc_test(player_menu_cheats COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 560 --renderer native --window 1280x720 --render-settings none --ui-open map
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_cheats.txt)
    set_tests_properties(player_menu_cheats PROPERTIES PASS_REGULAR_EXPRESSION
        "cheat rows shown: none\n.*name clicked .4 of 5.\n.*name clicked .5 of 5.\n.*cheats_shown = 1\n.*cheat rows shown: Invincible, Enemies Ignore You, Infinite MP, Move Speed, Restore HP and MP, Repair Equipment, All Equipment, All Items, Max Stats, Give Everything, Area, Place, Teleport, Reveal Map, Items, Mechanisms, Creatures, Secrets, Hints, Spoilers, Film Mode, Hide HUD, Hide Hands, Freeze World, Slow Motion, Cinematic Camera, Flight Speed, Move Smoothing, Look Smoothing, Camera Sway, Path Time, Remove Last Mark, Clear Marks\n.*player menu: general, .*player menu: guide, .*player menu: mods, .*player menu: report, .*player menu: cheats, row [0-9]+ .Invincible."
        FAIL_REGULAR_EXPRESSION "RmlUi:|cheat rows shown: [A-Z][^\n]*\n.*name clicked .1 of 5")
    # the logo (docs/F1_MENU.md "The logo"): Zeptar alone, and with Rurufon from the picture after story flag 14 is set
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_render/logo)
    st_disc_test(player_menu_logo COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 560 --renderer native --window 1280x720 --render-settings none --auto-key-test 480:flag:14
        --ui-shot general@440,general@530 --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render/logo)
    set_tests_properties(player_menu_logo PROPERTIES PASS_REGULAR_EXPRESSION
        "player menu: logo word, .*ui_general_000440.png.*player menu: logo with Rurufon, .*ui_general_000530.png"
        FAIL_REGULAR_EXPRESSION "no player menu|RmlUi:|has no image|did not load")
    # the sidebar's hover (cmake/player_menu_hover.cmake)
    st_disc_test(player_menu_hover COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_render/player_menu_hover
        -P ${CMAKE_SOURCE_DIR}/cmake/player_menu_hover.cmake)
    # Quit to Desktop wants two presses (tools/kbm/player_menu_quit.txt): the run ends at the second, not before
    st_disc_test(player_menu_quit COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 900 --renderer native --window 1280x720 --render-settings none --ui-open quit
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_quit.txt)
    set_tests_properties(player_menu_quit PROPERTIES PASS_REGULAR_EXPRESSION
        "quit: press again.*quit: press again.*player menu: display, .*player menu: quit, .*quit: press again.*quit to desktop\n.*the window was closed, or Quit to Desktop"
        FAIL_REGULAR_EXPRESSION "RmlUi:|quit to desktop.*player menu: display")
    # General's save slot: what Quick Save and Quick Load do in the current slot, another and a new one
    st_disc_test(menu_save_slots COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_menu_save_slots -P ${CMAKE_SOURCE_DIR}/cmake/menu_save_slots.cmake)
    # the Cheats section used: Invincible on, a teleport (the menu closes), All Equipment (given once play resumes)
    st_disc_test(player_menu_cheats_use COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 1100 --renderer native --window 1280x720 --render-settings none --ui-open map
        --ui-set 300:cheats_shown=1 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_cheats_use.txt)
    set_tests_properties(player_menu_cheats_use PROPERTIES PASS_REGULAR_EXPRESSION
        "invincible on\n.*cheats, row [0-9]+ .Teleport.*FDAT_022.BIN .area 2. loaded.*Teleported: area 2 .*cheats, row [0-9]+ .All Equipment.*264 pieces of equipment added[.]\n"
        FAIL_REGULAR_EXPRESSION "RmlUi:")
    # the first start's setup at launch (tools/kbm/setup_at_launch.txt): over STR.EXE's boot logo, its sounds from
    # the disc's bank (the game has loaded none yet), Original picked and Finish
    st_disc_test(setup_at_launch COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --max-vblanks 320
        --renderer native --window 1280x720 --render-settings none --first-start
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/setup_at_launch.txt)
    set_tests_properties(setup_at_launch PROPERTIES PASS_REGULAR_EXPRESSION
        "running STR.EXE\n.*setup opens .the first start, page welcome, vblank [0-9]\\)\n.*preset original .45 settings.\n.*sound confirm .the disc's bank.: [1-9][0-9]* samples, peak [1-9][0-9]*\n.*setup done: setup_version 1, preset original\n"
        FAIL_REGULAR_EXPRESSION "RmlUi:|running TITLE.EXE")
    # the setup's Audio and Gameplay pages (tools/kbm/setup_audio.txt): the volume turned
    # down; then on Map and HUD a feature turned on and its own option, which shows only then, changed
    st_disc_test(setup_audio COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 640 --renderer native --window 1280x720 --render-settings none
        --ui-open setup-audio --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/setup_audio.txt)
    set_tests_properties(setup_audio PROPERTIES PASS_REGULAR_EXPRESSION
        "page audio.*[^_]volume = 95\n.*setup: gameplay.*setup: interface.*automap = 1.*automap_full_opacity = [0-9]+.*setup: ready.*setup done"
        FAIL_REGULAR_EXPRESSION "RmlUi:")
    # the setup's Controls page (tools/kbm/setup_controls.txt): Input Device, the layouts and the sticks
    st_disc_test(setup_controls COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_setup_controls -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/setup_controls.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/setup_controls.cmake)
    # the menu's sounds in the front end, from the disc's bank (tools/kbm/player_menu_sounds_fe.txt): on the title,
    # and on the boot logo and in the opening movie; not silent
    st_disc_test(player_menu_sounds_title COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --start title
        --max-vblanks 400 --renderer native --render-settings none --ui-open audio
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_sounds_fe.txt)
    set_tests_properties(player_menu_sounds_title PROPERTIES PASS_REGULAR_EXPRESSION
        "running TITLE.EXE\n.*sound move .the disc's bank.: [1-9][0-9]* samples, peak [1-9][0-9]*\n")
    st_disc_test(player_menu_sounds_movie COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
        --max-vblanks 1600 --renderer native --render-settings none --ui-open audio
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_sounds_fe.txt)
    set_tests_properties(player_menu_sounds_movie PROPERTIES PASS_REGULAR_EXPRESSION
        "running STR.EXE\n.*sound move .the disc's bank.: [1-9][0-9]* samples, peak [1-9][0-9]*\n.*sound move .the disc's bank.: [1-9][0-9]* samples, peak [1-9][0-9]*\n"
        FAIL_REGULAR_EXPRESSION "running TITLE.EXE")
    st_disc_test(menu_shot_oracle COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --max-vblanks 700 --window 800x600 --ui-shot graphics@500 --ui-shot-dir ${CMAKE_BINARY_DIR}/test_render)
    set_tests_properties(menu_shot_oracle PROPERTIES PASS_REGULAR_EXPRESSION "800x600, [^
]*ui_graphics_000500.png")
    st_disc_test(menu_settings
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_render
            -DDISC=${ST_TEST_DISC} -DSRC=${CMAKE_SOURCE_DIR}/tools/state_tests/menu_settings.ini
            -P ${CMAKE_SOURCE_DIR}/cmake/menu_settings.cmake)
    # [controls] (docs/CONTROLS.md section 2): a section of an older version gets the new defaults, whatever
    # keys it had, and keeps the mouse's settings; one of this version is read as it is, the keys' and the layout's
    # defaults where it has no line. Headless: read only, the files are not written
    st_disc_test(controls_old_defaults COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 30 --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_old.ini --print-settings 1)
    set_tests_properties(controls_old_defaults PROPERTIES PASS_REGULAR_EXPRESSION
        "an older .controls. section: the new default keys.*version = 2\n.*mouse_sensitivity = 2.500\n.*turn_right = Right\n.*map = M, Pad back\n.*right_hand = Mouse Left, Space, Pad rightshoulder\n.*swap_right = R, Pad y\n.*interact = E, Mouse Middle, Pad a\n.*quick_use = Q, Pad b\n.*menu = Escape, Tab, Pad start\n.*confirm = E, Space, Pad a\n.*cancel = Backspace, Tab, Pad b\n"
        FAIL_REGULAR_EXPRESSION "swap_right = H|\nscheme|map = N|\npad_l1")
    st_disc_test(controls_kept COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 30 --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_kept.ini --print-settings 1)
    set_tests_properties(controls_kept PROPERTIES PASS_REGULAR_EXPRESSION
        "stick_controls = tank\n.*layout = classic\n.*turn_right = Right, Pad dpright\n.*right_hand = Space\n.*left_hand = Mouse Right, Left Ctrl, Pad x\n.*interact = G, Pad y\n.*quick_use = J, Pad lefttrigger\n.*confirm =\n"
        FAIL_REGULAR_EXPRESSION "an older .controls. section|mouse_look|\nscheme")
    # a file from when Original's buttons with twin sticks were a layout of their own, a button of the player's among them
    st_disc_test(controls_twin_stick COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 30 --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_twin_stick.ini --print-settings 1)
    set_tests_properties(controls_twin_stick PROPERTIES PASS_REGULAR_EXPRESSION
        "controller_layout = classic\n.*stick_controls = twin\n.*\nlayout = classic\n.*right_hand = Mouse Left, Pad righttrigger\n.*interact = E, Mouse Middle, Pad a\n")
    # a file with Modern's word of before 2026-12-26: the hands go to the bumpers and magic to the triggers, unless a button of the
    # four is the player's own
    st_disc_test(controls_modern COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 30 --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_modern.ini --print-settings 1)
    set_tests_properties(controls_modern PROPERTIES PASS_REGULAR_EXPRESSION
        "layout = souls\n.*right_hand = Mouse Left, Pad rightshoulder\n.*left_hand = Mouse Right, Pad leftshoulder\n.*cast_right = 1, Pad righttrigger\n.*cast_left = 2, Pad lefttrigger\n")
    st_disc_test(controls_modern_own COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 30 --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_modern_own.ini --print-settings 1)
    set_tests_properties(controls_modern_own PROPERTIES PASS_REGULAR_EXPRESSION
        "layout = souls\n.*right_hand = Mouse Left, Pad righttrigger\n.*left_hand = Mouse Right, Pad x\n.*cast_right = 1, Pad rightshoulder\n.*cast_left = 2, Pad leftshoulder\n")
    # a mod's key bound in the settings file, and one of a mod that is not here now, which is kept
    st_disc_test(controls_mods_keys COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --mods ${CMAKE_SOURCE_DIR}/tools/mods_test --max-vblanks 30
        --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_mods.ini --print-settings 1)
    set_tests_properties(controls_mods_keys PROPERTIES PASS_REGULAR_EXPRESSION
        "mod.plain.open = J, Pad x\nmod.gone.jump = Space\n")
    # an internal resolution no graphics card draws (the game all but stood still): the line is refused
    st_disc_test(settings_scale COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --max-vblanks 3
        --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/scale_too_large.ini --print-settings 1)
    set_tests_properties(settings_scale PROPERTIES PASS_REGULAR_EXPRESSION "[[]settings[]] scale = 0\n"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_settings/data")
    # the settings file's format version: an older file's renderer = oracle (its template's) reads as native, a
    # current file's is kept; the menu's save moves an old file to the current format (docs/M2_FEATURES.md)
    st_disc_test(settings_migration
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_settings
            -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/settings_migration.cmake)
endif()
# the automap's floor plans (docs/AUTOMAP.md, "Tests"): every area's plan from the disc, the player's from memory
st_disc_test(automap_dump
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_automap/dump
        -DDISC=${ST_TEST_DISC} -DEXPECTED=${CMAKE_SOURCE_DIR}/tools/automap/expected_counts.tsv
        -P ${CMAKE_SOURCE_DIR}/cmake/automap_dump.cmake)
# the automap's pictures (docs/AUTOMAP.md, "Tests"): the full map and the minimap in area 12, over either renderer
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/oracle)
if(ST_SDL3)
    st_disc_test(automap_shot_native COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 1200 --renderer native --window 1280x720 --automap
        --automap-shot full@900,mini@1000 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap)
    set_tests_properties(automap_shot_native PROPERTIES PASS_REGULAR_EXPRESSION
        "automap. area 12: plan [^
]*.*1280x720, [^
]*amap_full_000900.png.*1280x720, [^
]*amap_mini_001000.png")
    # the status row (docs/AUTOMAP.md "The minimap and the status icons"): every status on at vblank 900, the
    # minimap in the bottom right corner; the row under the HP gauge, and with status_display 0 the game's places
    configure_file(tools/state_tests/status_hud_settings.ini ${CMAKE_BINARY_DIR}/test_automap/status_hud_settings.ini
        COPYONLY)
    st_disc_test(status_hud_shot COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 1100 --renderer native --window 1280x720 --automap
        --render-settings ${CMAKE_BINARY_DIR}/test_automap/status_hud_settings.ini --status-test 900:all
        --automap-shot mini@1000 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/status_on)
    set_tests_properties(status_hud_shot PROPERTIES PASS_REGULAR_EXPRESSION
        "status. test: durability on.*1280x720, [^
]*amap_mini_001000.png")
    st_disc_test(status_hud_shot_off COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 1100 --renderer native --window 1280x720 --automap --status-display 0
        --render-settings ${CMAKE_BINARY_DIR}/test_automap/status_hud_settings.ini --status-test 900:all
        --automap-shot mini@1000 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/status_off)
    set_tests_properties(status_hud_shot_off PROPERTIES PASS_REGULAR_EXPRESSION
        "status. test: durability on.*1280x720, [^
]*amap_mini_001000.png")
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/status_on ${CMAKE_BINARY_DIR}/test_automap/status_off)
    # the area's name over the minimap (docs/AUTOMAP.md "The area's name over the minimap"): the longest name on the
    # disc (area 32) whole in the minimap's bottom right corner (its world in the top left one), in the bottom right
    # corner, at 1280x720 and at 3840x2160; hidden until the area's title card is gone
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/area_name ${CMAKE_BINARY_DIR}/test_automap/area_name_4k
        ${CMAKE_BINARY_DIR}/test_automap/area_name_entry)
    st_disc_test(automap_area_name COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 32:1 --max-vblanks 1100 --renderer native --window 1280x720 --automap
        --render-settings ${CMAKE_BINARY_DIR}/test_automap/status_hud_settings.ini --status-test 900:all
        --automap-shot mini@1000 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/area_name)
    set_tests_properties(automap_area_name PROPERTIES PASS_REGULAR_EXPRESSION
        "minimap name: .WATERY LABYRINTH AREA. for .WATERY LABYRINTH AREA. .whole., 0.90 px a texel, 113 of 159 px wide, at 1138,[0-9]+ in 1280x720.*status. test: durability on.*1280x720, [^
]*amap_mini_001000.png")
    st_disc_test(automap_area_name_4k COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 32:1 --max-vblanks 1100 --renderer native --window 3840x2160 --automap
        --automap-shot mini@1000 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/area_name_4k)
    set_tests_properties(automap_area_name_4k PROPERTIES PASS_REGULAR_EXPRESSION
        "minimap name: .WATERY LABYRINTH AREA. for .WATERY LABYRINTH AREA. .whole., 3.00 px a texel, 378 of 480 px wide, [^
]* in 3840x2160.*3840x2160, [^
]*amap_mini_001000.png")
    st_disc_test(automap_area_name_entry COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 800 --renderer native --window 1280x720 --automap
        --automap-shot mini@330,mini@700 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/area_name_entry)
    set_tests_properties(automap_area_name_entry PROPERTIES PASS_REGULAR_EXPRESSION
        "amap_mini_000330.png.*minimap name: .QUAKING CAVERN. for .QUAKING CAVERN. .whole., 0.90 px a texel.*amap_mini_000700.png"
        FAIL_REGULAR_EXPRESSION "minimap name.*amap_mini_000330")
    st_disc_test(automap_shot_oracle COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --teleport 12:1 --max-vblanks 1200 --window 800x600 --automap --automap-level 1
        --automap-shot full@900,mini@1000 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/oracle)
    set_tests_properties(automap_shot_oracle PROPERTIES PASS_REGULAR_EXPRESSION
        "800x600, [^
]*amap_full_000900.png.*800x600, [^
]*amap_mini_001000.png")
    # off by default: no plan is built, the map never opens
    st_disc_test(automap_off COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --teleport 12:1 --max-vblanks 1000 --automap-shot full@900 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap)
    set_tests_properties(automap_off PROPERTIES PASS_REGULAR_EXPRESSION "Teleported: area 12"
        FAIL_REGULAR_EXPRESSION "automap. area|amap_full")
    # its keys (tools/kbm/automap_events.txt): M, and the controller's Y bound to the map in the settings file, open
    # the full map; Escape, B and F9 close it; W while it is open does not walk (the player stays where he arrived,
    # 768 in front of area 12's save point: game/st_teleport.c)
    configure_file(tools/kbm/automap_settings.ini ${CMAKE_BINARY_DIR}/test_automap/automap_settings.ini COPYONLY)
    st_disc_test(automap_keys COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --teleport 12:1 --render-settings ${CMAKE_BINARY_DIR}/test_automap/automap_settings.ini
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/automap_events.txt --kbm-log --max-vblanks 950
        --automap-shot mini@450 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap)
    set_tests_properties(automap_keys PROPERTIES PASS_REGULAR_EXPRESSION
        "full map open .vblank 500.*vblank 59[0-9] look yaw 1024 pitch 0 pos 204544 264640 294912.*full map closed .vblank 600.*full map open .vblank 700.*full map closed .vblank 760.*full map open .vblank 800.*full map closed .vblank 840")
    # (a data folder of the test's own)
    set_tests_properties(automap_keys PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_automap/keys_data")
    # the fog of war and where it is kept (cmake/automap_fog.cmake): a walk, a quick save and its load in a new game,
    # a save state, a card save at a save point and its load from the pause menu
    # the trail's modes (cmake/automap_trail.cmake): off, recent and full over the same walk, their pictures
    st_disc_test(automap_trail COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar>
        -DDIR=${CMAKE_BINARY_DIR}/test_automap/trail -DDISC=${ST_TEST_DISC} -DKBM=${CMAKE_SOURCE_DIR}/tools/kbm
        -P ${CMAKE_SOURCE_DIR}/cmake/automap_trail.cmake)
    st_disc_test(automap_fog COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar>
        -DDIR=${CMAKE_BINARY_DIR}/test_automap/fog -DDISC=${ST_TEST_DISC} -DKBM=${CMAKE_SOURCE_DIR}/tools/kbm
        -P ${CMAKE_SOURCE_DIR}/cmake/automap_fog.cmake)
    # area 4 (SOLITARY REGION): its arrival points are off the doors it is entered by (game/st_teleport.c), so a
    # teleport there lands on a floor and the map opens
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/area4)
    st_disc_test(automap_area4 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --teleport 4:1 --max-vblanks 1000 --automap --automap-shot full@900
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/area4)
    set_tests_properties(automap_area4 PROPERTIES PASS_REGULAR_EXPRESSION
        "Teleported: area 4.*automap. area 4: plan.*full map open .vblank 900" FAIL_REGULAR_EXPRESSION "HP 0/")
    # a door opened in play (M7): from a quick save facing area 5's shut side door (object 14; a save of one's own,
    # ST_TEST_DOOR_SAVE: no save ships), the door is examined (tools/kbm/automap_door_open.txt); its part swap builds
    # the plan again, and its marker turns "Open" with a floor through its doorway (the view's cells made again: the
    # plan's version is new, never one the fog gave the old plan)
    set(ST_TEST_DOOR_SAVE "" CACHE FILEPATH "a quick save facing area 5's side door (object 14), for automap_door_open")
    if(ST_TEST_DOOR_SAVE AND EXISTS "${ST_TEST_DOOR_SAVE}")
        file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/door_open)
        st_disc_test(automap_door_open COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
            --render-settings none --skip-frontend --quick-load ${ST_TEST_DOOR_SAVE} --max-vblanks 1000 --automap
            --automap-cheat ids --automap-markers-log --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/automap_door_open.txt)
        set_tests_properties(automap_door_open PROPERTIES ENVIRONMENT
            "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_automap/door_open" PASS_REGULAR_EXPRESSION
            "object 14, kind 0[^\n]*: Door / [(]object #14 in area 5[)]\n.*automap. area 5: plan.*object 14, kind 0[^\n]*: Door / Open / [(]object #14 in area 5[)] .the plan: a floor through its doorway.")
    else()
        add_test(NAME automap_door_open COMMAND ${CMAKE_COMMAND} -E echo "SKIP: needs ST_TEST_DOOR_SAVE")
        set_tests_properties(automap_door_open PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP: needs ST_TEST_DOOR_SAVE")
    endif()
    # a door keeps the map's shape (cmake/automap_door_shape.cmake): from a quick save in front of area 6's shut cell
    # door (object 11; a save of one's own, its .stamap beside it, ST_TEST_SHAPE_SAVE or ST_SHAPE_SAVE in the
    # environment: no save ships), the door is opened: the plan's shape is the same, the minimap draws the same cells,
    # fewer greyed, and the fog keeps its floors
    set(ST_TEST_SHAPE_SAVE "$ENV{ST_SHAPE_SAVE}" CACHE FILEPATH
        "a quick save (.stquick) facing area 6's shut cell door (object 11), for automap_door_shape")
    if(ST_TEST_SHAPE_SAVE AND EXISTS "${ST_TEST_SHAPE_SAVE}")
        st_disc_test(automap_door_shape COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar>
            -DDIR=${CMAKE_BINARY_DIR}/test_automap/door_shape -DDISC=${ST_TEST_DISC} -DSAVE=${ST_TEST_SHAPE_SAVE}
            -P ${CMAKE_SOURCE_DIR}/cmake/automap_door_shape.cmake)
    else()
        add_test(NAME automap_door_shape COMMAND ${CMAKE_COMMAND} -E echo "SKIP: needs ST_TEST_SHAPE_SAVE")
        set_tests_properties(automap_door_shape PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP: needs ST_TEST_SHAPE_SAVE")
    endif()
    # the markers and their hover labels (M4) in area 12, every marker shown (the reveal cheat): the markers counted
    # as on the disc, and the mouse put on the first way out labels it with the area it leads to, the game's own
    # name (not the "Area N" of an area with none)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/hover)
    st_disc_test(automap_hover COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 1000 --renderer native --window 1280x720 --automap --automap-cheat reveal
        --automap-hover exit --automap-shot full@900 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/hover)
    set_tests_properties(automap_hover PROPERTIES PASS_REGULAR_EXPRESSION
        "area 12 markers: 2 doors .0 locked., 2 exits, 0 save points, 0 healing points, 1 message stones, 0 items.*hover: To [A-Z][A-Z' -]+[|]Passage.*amap_full_000900.png"
        FAIL_REGULAR_EXPRESSION "hover: To Area ")
    # with every cheat, over the oracle: the creatures, and a creature's label (not in the creature book of a new game:
    # no name, its HP)
    st_disc_test(automap_hover_creature COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --skip-frontend --teleport 12:1 --max-vblanks 1000 --window 800x600 --automap --automap-cheats
        --automap-hover creature --automap-shot full@900 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/oracle)
    set_tests_properties(automap_hover_creature PROPERTIES PASS_REGULAR_EXPRESSION
        "area 12 markers: [^|]* [1-9][0-9]* items, [^|]* 28 creatures, 0 secrets.*hover: [A-Z][A-Z' ]+[|]Not here now; may appear later[|]Not in your creature book yet[|][^|]*[(]creature #0 in area 12[)]"
        FAIL_REGULAR_EXPRESSION "hover: Creature[|]")
    # the cheats (M6): the ids cheat (with reveal) shows the door's table entry and nothing else
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/cheats)
    st_disc_test(automap_hover_ids COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 1000 --renderer native --window 1280x720 --automap --automap-cheat reveal,ids
        --automap-hover door --automap-shot full@900 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/cheats)
    set_tests_properties(automap_hover_ids PROPERTIES PASS_REGULAR_EXPRESSION
        "area 12 markers: 2 doors .0 locked., 2 exits, 0 save points, 0 healing points, 1 message stones, 0 items, 0 people, 0 creatures, 0 secrets.*hover: Door[|][(]object #2 in area 12[)].*amap_full_000900.png")
    # a hint from the test's hints file (tools/automap/test_hints.txt, not the shipped table) on that door; the ids
    # cheat from the settings file, the hints cheat off there and on from the command line (it wins)
    configure_file(tools/automap/cheat_settings.ini ${CMAKE_BINARY_DIR}/test_automap/cheat_settings.ini COPYONLY)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/cheats/oracle)
    st_disc_test(automap_hover_hint COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --teleport 12:1 --max-vblanks 1000 --window 800x600
        --render-settings ${CMAKE_BINARY_DIR}/test_automap/cheat_settings.ini --automap-cheat reveal,hints
        --automap-hints ${CMAKE_SOURCE_DIR}/tools/automap/test_hints.txt --automap-hover door --automap-shot full@900
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/cheats/oracle)
    set_tests_properties(automap_hover_hint PROPERTIES PASS_REGULAR_EXPRESSION
        "1 hints from .*hover: Door[|]TEST HINT: THE FIXTURE'S[|]SECOND LINE[|][(]object #2 in area 12[)].*amap_full_000900.png")
    # the Interface section at the map's rows (an older id, map), and at its end
    st_disc_test(automap_menu_cheats COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 700 --renderer native --window 1280x960 --automap-cheat secrets,hints --ui-shot map@450,map:end@500
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_automap/cheats)
    set_tests_properties(automap_menu_cheats PROPERTIES PASS_REGULAR_EXPRESSION "ui_map_000450.png.*ui_map_end_000500.png")
    # the map browser (M5) from area 12 with the reveal cheat: its way into POISONOUS CAVERN (27) shows that area's
    # title and plan off the disc; area 12 built as a browsed area is the live plan cell for cell ("self"); the
    # shop beside the arrival point, with no cheat, shows its title only
    foreach(d browse browse/shop browse/tower browse/tower_cheats)
        file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/${d})
    endforeach()
    st_disc_test(automap_browse COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 1100 --renderer native --window 1280x720 --automap --automap-cheat reveal
        --automap-browse 27,self,27/back --automap-shot full@900,full@950,full@1000
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/browse)
    set_tests_properties(automap_browse PROPERTIES PASS_REGULAR_EXPRESSION
        "browse: area 27 .[A-Z][A-Z' ]+.: plan [1-9][0-9]* x [1-9][0-9]* cells .[1-9][0-9]* blocks., [1-9][0-9]* markers.*amap_full_000900.png.*browse self: area 12: [0-9]+ cells, 0 differ from the live plan; seen: 0 floors lost.*browse: home"
        FAIL_REGULAR_EXPRESSION "browse: area 27 .Area|cannot be read|cannot be shown|no way into")
    st_disc_test(automap_browse_shop COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --teleport 12:1 --max-vblanks 1000 --window 800x600 --automap --automap-browse 47 --automap-shot full@900
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/browse/shop)
    set_tests_properties(automap_browse_shop PROPERTIES PASS_REGULAR_EXPRESSION
        "browse: area 47 .SHOP [^)]*..: no map, the title only.*amap_full_000900.png")
    # the Tower view (M5): with no cheat, area 12's neighbours not visited yet are "???"; with the reveal cheat they
    # are named; the oracle and the native renderer
    st_disc_test(automap_tower COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --teleport 12:1 --max-vblanks 1000 --window 800x600 --automap --automap-browse point:12
        --automap-shot tower@900 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/browse/tower)
    set_tests_properties(automap_tower PROPERTIES PASS_REGULAR_EXPRESSION
        "tower: [A-Z][A-Z' ]+: to [?][?][?], [?][?][?].*amap_tower_000900.png")
    st_disc_test(automap_tower_cheats COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 12:1 --max-vblanks 1000 --renderer native --window 1280x720 --automap --automap-cheats
        --automap-browse point:12,tower/27 --automap-shot tower@900,full@950
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/browse/tower_cheats)
    set_tests_properties(automap_tower_cheats PROPERTIES PASS_REGULAR_EXPRESSION
        "tower: [A-Z][A-Z' ]+: to [A-Z][A-Z' ]+, SHOP .*amap_tower_000900.png.*browse: area 27 .[A-Z][A-Z' ]+.: plan.*amap_full_000950.png"
        FAIL_REGULAR_EXPRESSION "tower: [^|]*[?][?][?]")
    # the stairwell (M7): areas 0, 40 and 41 mapped; from area 0 its tabs show 40 and 41 (no way joins them), back to
    # 0 and its way out into SOLITARY REGION (4); its levels are its landings, the last one said (a level asked for
    # past the top); the Tower view opens a section
    foreach(d stairwell stairwell/tower hazard secret secret/cheat)
        file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_automap/${d})
    endforeach()
    st_disc_test(automap_stairwell COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 0:1 --max-vblanks 1100 --renderer native --window 1280x720 --automap --automap-cheat reveal
        --automap-level 9 --automap-browse 40/41/0/4 --automap-shot full@900,full@1000
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/stairwell)
    set_tests_properties(automap_stairwell PROPERTIES PASS_REGULAR_EXPRESSION
        "area 0: plan [1-9][0-9]* x [1-9][0-9]* cells.*browse: area 40 .SHADOW TOWER.: plan [1-9][0-9]* x [1-9][0-9]* cells.*browse: area 41 .SHADOW TOWER.: plan [1-9][0-9]* x [1-9][0-9]* cells.*browse: home.*browse: area 4 .[A-Z][A-Z' ]+.: plan.*amap_full_000900.png.*level 0: height [0-9]+ .the top..*amap_full_001000.png"
        FAIL_REGULAR_EXPRESSION "cannot be read|cannot be shown|no way into|no map, the title only")
    st_disc_test(automap_stairwell_tower COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --skip-frontend --teleport 12:1 --max-vblanks 1000 --window 800x600 --automap --automap-cheats
        --automap-browse tower/41 --automap-shot tower@900
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/stairwell/tower)
    set_tests_properties(automap_stairwell_tower PROPERTIES PASS_REGULAR_EXPRESSION
        "browse: area 41 .SHADOW TOWER.: plan [1-9][0-9]* x [1-9][0-9]* cells.*amap_tower_000900.png"
        FAIL_REGULAR_EXPRESSION "no map, the title only")
    # area 6's death pit (block 68): a hazard marker labelled on hover; the body that falls over when examined
    # (object #14, the owner's notes: scenery) has no marker, even with every cheat
    st_disc_test(automap_hazard COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --teleport 6:1 --max-vblanks 1000 --renderer native --window 1280x720 --automap --automap-cheats
        --automap-markers-log --automap-hover hazard --automap-shot full@900
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/hazard)
    set_tests_properties(automap_hazard PROPERTIES PASS_REGULAR_EXPRESSION
        "area 6 markers: [^\n]*, 1 hazards.*[(]object #13 in area 6[)].*hover: Deadly drop[|]Instant death.*amap_full_000900.png"
        FAIL_REGULAR_EXPRESSION "[(]object #14 in area 6[)]")
    # area 11's secret doors (the owner's notes, objects #0..#2): no marker without the secrets cheat, even with the
    # reveal cheat; a faint one with it
    st_disc_test(automap_secret_door COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --skip-frontend --teleport 11:1 --max-vblanks 1000 --window 800x600 --automap --automap-cheat reveal,ids
        --automap-markers-log --automap-shot full@900 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/secret)
    set_tests_properties(automap_secret_door PROPERTIES PASS_REGULAR_EXPRESSION
        "area 11 markers: .*[(]object #[0-9]+ in area 11[)].*amap_full_000900.png"
        FAIL_REGULAR_EXPRESSION "[(]object #[012] in area 11[)]|Secret door")
    st_disc_test(automap_secret_door_cheat COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --skip-frontend --teleport 11:1 --max-vblanks 1000 --window 800x600 --automap
        --automap-cheat reveal,ids,secrets --automap-markers-log --automap-shot full@900
        --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap/secret/cheat)
    set_tests_properties(automap_secret_door_cheat PROPERTIES PASS_REGULAR_EXPRESSION
        "Secret door / Looks like a wall; not found yet / [(]object #1 in area 11[)].*amap_full_000900.png")
endif()
# texture sharpness (docs/M2_TEXTURES.md): play with the sharp filter and 16 texture AA samples; the defaults'
# line (sharp, texture AA 4)
st_disc_test(render_native_dump_texture COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
    --start st --teleport 30:1 --frames 200 --max-vblanks 20000 --renderer native --window 1280x720
    --render-filter sharp --texture-aa 16
    --dump-frames ${CMAKE_BINARY_DIR}/test_render/dump_texture --dump-every 100)
set_tests_properties(render_native_dump_texture PROPERTIES PASS_REGULAR_EXPRESSION
    "filter sharp, texture aa 16.*main-loop frames")
st_disc_test(render_native_texture_defaults COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
    --skip-frontend --frames 30 --max-vblanks 20000 --renderer native)
set_tests_properties(render_native_texture_defaults PROPERTIES PASS_REGULAR_EXPRESSION
    "filter sharp, texture aa 4")
# lighting (docs/M2_LIGHTING.md): every lighting feature on in the area 4-like dark cave of area 12 (sharp texels for
# the deband, 4x MSAA under the look pass and the occlusion), and the defaults' line
st_disc_test(render_native_dump_lighting COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
    --start st --teleport 12:1 --frames 200 --max-vblanks 20000 --renderer native --window 1280x720 --msaa 4
    --render-filter sharp --ssao 60 --darkness 40 --fog-shape radial --vignette 30 --film-grain 20
    --dump-frames ${CMAKE_BINARY_DIR}/test_render/dump_lighting --dump-every 100)
set_tests_properties(render_native_dump_lighting PROPERTIES PASS_REGULAR_EXPRESSION
    "lighting: smooth shading 1, texture deband 1, fog radial, darkness 40, ssao 60, vignette 30, film grain 20.*main-loop frames")
st_disc_test(render_native_lighting_defaults COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio
    --skip-frontend --frames 30 --max-vblanks 20000 --renderer native)
set_tests_properties(render_native_lighting_defaults PROPERTIES PASS_REGULAR_EXPRESSION
    "lighting: smooth shading 1, texture deband 1, fog planar, darkness 0, ssao 0, vignette 0, film grain 0")
# the front-end programs, each on its way to the next: STR's boot movies to TITLE, TITLE's timeout
# back to STR, the opening text to ST, the ending's two movies to TITLE (docs/FRONTEND_AND_MOVIES.md)
st_disc_test(frontend_str COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --until-program title --max-vblanks 12000)
st_disc_test(frontend_title COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --start title --until-program str
    --max-vblanks 3000)
# the title's PRESS START taken by the interact key, then NEW GAME (game/st_title.c); it needs SDL's events
if(ST_SDL3)
    st_disc_test(frontend_title_interact COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --start title --until-program optxt --max-vblanks 1200
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/title_interact_events.txt)
    # VS MODE starts VS.EXE (versus mode)
    # a newer release offered over the title once (port/include/port/update_offer.h); no menu here, so it is answered Later
    # and the run goes on to NEW GAME; and not offered when the launcher did before the game
    foreach(kind made not_again)
        set(data ${CMAKE_BINARY_DIR}/test_update_offer/${kind})
        file(WRITE ${data}/update.json
            "{\"tag\": \"v0.2.0\", \"url\": \"https://github.com/verdite-project/zeptar/releases/tag/v0.2.0\"}")
        st_disc_test(update_offer_${kind} COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
            --start title --until-program optxt --max-vblanks 1200
            --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/title_interact_events.txt)
    endforeach()
    if(ST_HAVE_DISC)
        set_tests_properties(update_offer_made PROPERTIES
            ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_update_offer/made;ZEPTAR_UPDATE_TEST_VERSION=0.1.0"
            PASS_REGULAR_EXPRESSION "v0.2.0 offered at the title.*later.*OPTXT.EXE starts: the run ends here"
            FAIL_REGULAR_EXPRESSION "offered at the title.*offered at the title")
        set_tests_properties(update_offer_not_again PROPERTIES
            ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_update_offer/not_again;ZEPTAR_UPDATE_TEST_VERSION=0.1.0;ZEPTAR_UPDATE_OFFERED=v0.2.0"
            PASS_REGULAR_EXPRESSION "OPTXT.EXE starts: the run ends here" FAIL_REGULAR_EXPRESSION "offered at the title")
    endif()
    # ... and answered in the menu's box with the keyboard: Update leaves the launcher's request and ends the game, Skip
    # keeps the release skipped and the title goes on (cmake/update_offer_check.cmake)
    foreach(answer update skip)
        st_disc_test(update_offer_${answer} COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
            -DDIR=${CMAKE_BINARY_DIR}/test_update_offer/${answer} -DANSWER=${answer}
            -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/update_offer_${answer}.txt
            -P ${CMAKE_SOURCE_DIR}/cmake/update_offer_check.cmake)
    endforeach()
    st_disc_test(frontend_title_versus COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --start title --until-program vs --max-vblanks 1200
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/title_versus_events.txt)
    if(ST_HAVE_DISC)
        set_tests_properties(frontend_title_versus PROPERTIES
            PASS_REGULAR_EXPRESSION "VS.EXE starts: the run ends here"
            FAIL_REGULAR_EXPRESSION "next program [01234];not ported yet")
    endif()
endif()
# versus mode's setup page runs (its menus loaded and drawn) until the limit, nothing crashing
st_disc_test(frontend_vs COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --start vs --max-vblanks 900)
if(ST_HAVE_DISC)
    set_tests_properties(frontend_vs PROPERTIES PASS_REGULAR_EXPRESSION "running VS.EXE.*vblank limit reached"
        FAIL_REGULAR_EXPRESSION "crash")
endif()
st_disc_test(frontend_optxt COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --start optxt --until-program st
    --max-vblanks 4000)
st_disc_test(frontend_end COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --start end --until-program title
    --max-vblanks 12000)
# The Japanese disc (docs/DISCS.md; -DST_TEST_DISC_JP=... or ST_DISC_JP in the environment): the disc check, its names,
# and every program of the game with its data: the movies (it has fewer), the title, the opening text, play, the pause
# menu's pages, versus mode, the ending
set(ST_TEST_DISC_JP "$ENV{ST_DISC_JP}" CACHE FILEPATH "The Japanese release's disc image (.bin/.cue) for the tests")
function(st_japanese_disc_test name)
    if(ST_TEST_DISC_JP AND EXISTS "${ST_TEST_DISC_JP}")
        add_test(NAME ${name} ${ARGN})
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_japanese/${name}"
            FAIL_REGULAR_EXPRESSION "crash;AddressSanitizer;runtime error")
    else()
        add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -E echo "SKIP: needs the Japanese disc (ST_TEST_DISC_JP or ST_DISC_JP)")
        set_tests_properties(${name} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP: needs the Japanese disc")
    endif()
endfunction()
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_japanese)
set(japanese_run --disc ${ST_TEST_DISC_JP} --headless --no-audio --renderer oracle)
st_japanese_disc_test(japanese_names COMMAND st_names_test --disc ${ST_TEST_DISC_JP})
st_japanese_disc_test(japanese_card_icon COMMAND st_card_icon_test --disc ${ST_TEST_DISC_JP})
st_japanese_disc_test(japanese_check_disc COMMAND zeptar --check-disc ${ST_TEST_DISC_JP})
st_japanese_disc_test(japanese_movies COMMAND zeptar ${japanese_run} --until-program title --max-vblanks 12000)
st_japanese_disc_test(japanese_opening COMMAND zeptar ${japanese_run} --start optxt --until-program st --max-vblanks 4000)
st_japanese_disc_test(japanese_ending COMMAND zeptar ${japanese_run} --start end --until-program title --max-vblanks 12000)
st_japanese_disc_test(japanese_versus COMMAND zeptar ${japanese_run} --start vs --max-vblanks 900)
st_japanese_disc_test(japanese_play COMMAND zeptar --disc ${ST_TEST_DISC_JP} --headless --no-audio --skip-frontend --frames 300
    --max-vblanks 20000)
if(ST_SDL3)
    st_japanese_disc_test(japanese_menus COMMAND zeptar --disc ${ST_TEST_DISC_JP} --headless --no-audio --skip-frontend
        --max-vblanks 1220 --renderer native --stats-test 300:give:23,301:give:7,302:give:8
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_pages_equip_events.txt)
endif()
# Both discs: the words of one, the voices of the other (docs/DISCS.md)
if(ST_HAVE_DISC)
    st_japanese_disc_test(voice_disc_real COMMAND st_voice_disc_test --discs ${ST_TEST_DISC} ${ST_TEST_DISC_JP})
    st_japanese_disc_test(voice_disc_real_english COMMAND st_voice_disc_test --discs ${ST_TEST_DISC_JP} ${ST_TEST_DISC})
    st_japanese_disc_test(voice_disc_talk COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DVOICES=${ST_TEST_DISC_JP} -DDIR=${CMAKE_BINARY_DIR}/test_voice_disc/japanese
        -P ${CMAKE_SOURCE_DIR}/cmake/voice_disc_check.cmake)
    st_japanese_disc_test(voice_disc_talk_english COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar>
        -DDISC=${ST_TEST_DISC_JP} -DVOICES=${ST_TEST_DISC} -DDIR=${CMAKE_BINARY_DIR}/test_voice_disc/english
        -P ${CMAKE_SOURCE_DIR}/cmake/voice_disc_check.cmake)
endif()
# (these two run until their limit, which is no success of its own)
if(ST_TEST_DISC_JP AND EXISTS "${ST_TEST_DISC_JP}")
    set_tests_properties(japanese_versus PROPERTIES PASS_REGULAR_EXPRESSION "running VS.EXE.*vblank limit reached")
    if(ST_SDL3)
        set_tests_properties(japanese_menus PROPERTIES PASS_REGULAR_EXPRESSION "gave item 8.*vblank limit reached")
    endif()
endif()
# their sound (docs/AUDIO.md, "Clocks"): the boot movies are heard (CdInit's CD_initvol; PCSX-Redux
# plays them with either BIOS), at the CD volume CD_initvol sets, and the movies, the title music
# and the opening text's XA have no click (a gap or drop in the XA stream). Each run writes a WAV
# that st_wav_check reads; the times are in the dump's own (simulated) seconds.
set(audio_dir ${CMAKE_BINARY_DIR}/test_audio)
file(MAKE_DIRECTORY ${audio_dir})
st_disc_test(frontend_str_audio_run COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --until-program title --max-vblanks 12000 --dump-audio ${audio_dir}/str.wav)
st_disc_test(frontend_str_audio COMMAND st_wav_check ${audio_dir}/str.wav 12 80 2000 6000)
st_disc_test(frontend_title_audio_run COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --start title --until-program str --max-vblanks 3000 --dump-audio ${audio_dir}/title.wav)
st_disc_test(frontend_title_audio COMMAND st_wav_check ${audio_dir}/title.wav 0.1 12 1500 6000)
st_disc_test(frontend_optxt_audio_run COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --start optxt --until-program st --max-vblanks 4000 --dump-audio ${audio_dir}/optxt.wav)
st_disc_test(frontend_optxt_audio COMMAND st_wav_check ${audio_dir}/optxt.wav 0.1 40 1500 6000)
foreach(t str title optxt)
    set_tests_properties(frontend_${t}_audio_run PROPERTIES FIXTURES_SETUP audio_${t})
    set_tests_properties(frontend_${t}_audio PROPERTIES FIXTURES_REQUIRED audio_${t})
endforeach()
# the volume sliders (docs/AUDIO.md "Volume"), applied in the mix, so the dump has them: each sound is silent at its
# own slider's 0 (st_wav_check's RMS at most 1) and as loud as above at the others' 0; at 50 it is half as loud.
# Music: the title's XA; Video: the boot movies; Sound Effects: area 0 from a new game (its sounds from 7 s)
function(st_volume_test name check)
    st_disc_test(volume_${name}_run COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        ${ARGN} --dump-audio ${audio_dir}/volume_${name}.wav)
    st_disc_test(volume_${name} COMMAND st_wav_check ${audio_dir}/volume_${name}.wav ${check})
    if(ST_HAVE_DISC)
        set_tests_properties(volume_${name}_run PROPERTIES FIXTURES_SETUP volume_${name})
        set_tests_properties(volume_${name} PROPERTIES FIXTURES_REQUIRED volume_${name})
    endif()
endfunction()
set(volume_title --start title --until-program str --max-vblanks 3000)
set(volume_str --until-program title --max-vblanks 12000)
set(volume_st --skip-frontend --frames 300)
st_volume_test(music0 "0.1;12;0;1" ${volume_title} --music-volume 0)
st_volume_test(music_others0 "0.1;12;1500;6000" ${volume_title} --sfx-volume 0 --video-volume 0)
st_volume_test(music50 "0.1;12;750;3000" ${volume_title} --music-volume 50)
st_volume_test(video0 "12;80;0;1" ${volume_str} --video-volume 0)
st_volume_test(video_others0 "12;80;2000;6000" ${volume_str} --music-volume 0 --sfx-volume 0)
st_volume_test(sfx0 "2;17;0;1" ${volume_st} --sfx-volume 0)
st_volume_test(sfx_others0 "8;17;7000;11000" ${volume_st} --music-volume 0 --video-volume 0)
st_volume_test(sfx50 "8;17;3500;5500" ${volume_st} --sfx-volume 50)
# Mute Footsteps (docs/AUDIO.md): a walk with it off and on (cmake/footsteps_check.cmake); and from the same state,
# the walk on with it reaches the same game and SPU
st_disc_test(mute_footsteps COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DWAV_CHECK=$<TARGET_FILE:st_wav_check>
    -DDISC=${ST_TEST_DISC} -DDIR=${CMAKE_BINARY_DIR}/test_audio/footsteps
    -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/footsteps_walk.txt -P ${CMAKE_SOURCE_DIR}/cmake/footsteps_check.cmake)

# save state round trips (docs/SAVE_STATES.md, "Tests"): run, save at A and B; load A, save at B;
# the two B states hold the same game. NAME, then SAVE_AT, CHECK_AT, the runs' options, and
# optionally where the second run loads (a vblank of its own run, or start) and its own options.
set(state_dir ${CMAKE_BINARY_DIR}/test_states)
file(MAKE_DIRECTORY ${state_dir})
function(st_state_test name save_at check_at args)
    if(NOT ST_HAVE_DISC)
        st_disc_test(state_${name})
        return()
    endif()
    set(extra "")
    if(ARGC GREATER 4)
        string(REPLACE ";" "\;" load_args "${ARGV5}") # (kept one argument in the list `extra`)
        list(APPEND extra "-DLOAD_ARGS=${load_args}")
        if(NOT ARGV4 STREQUAL "start")
            list(APPEND extra -DLOAD_AT=${ARGV4})
        endif()
    endif()
    add_test(NAME state_${name}
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DTOOL=$<TARGET_FILE:st_state_tool>
            -DDIR=${state_dir} -DNAME=${name} -DDISC=${ST_TEST_DISC} "-DARGS=${args}"
            -DSAVE_AT=${save_at} -DCHECK_AT=${check_at} ${extra}
            -P ${CMAKE_SOURCE_DIR}/cmake/state_round_trip.cmake)
endfunction()
# area 0 standing still, loaded at the start and in a run of its own
st_state_test(area0 1000 2000 "--skip-frontend")
st_state_test(area0_mid 1000 2000 "--skip-frontend" 300 "--skip-frontend")
# during an area change (its CD reads in flight) and just after it (the teleport, then none)
st_state_test(area_loading 235 900 "--skip-frontend;--teleport;3:2" start "--skip-frontend")
st_state_test(area_changed 300 900 "--skip-frontend;--teleport;3:2" start "--skip-frontend")
# a creature attacking (area 20's arrival point is in reach of one: HP falls from vblank ~300)
st_state_test(combat 400 1000 "--skip-frontend;--teleport;20" start "--skip-frontend")
# across an overlay switch: saved in area 4, loaded while area 0's overlay is in
st_state_test(overlay_switch 280 900 "--skip-frontend;--teleport;4" 150 "--skip-frontend")
# the volume sliders change only what is heard (docs/AUDIO.md "Volume"): from the same state, a fight (its sounds)
# and the boot movies (their XA through the CD input) played with every slider at 0 reach the same game and SPU
set(volume0 "--volume;0;--music-volume;0;--sfx-volume;0;--video-volume;0")
st_state_test(volume0_combat 400 1000 "--skip-frontend;--teleport;20" start "--skip-frontend;${volume0}")
st_state_test(volume0_movies 400 900 "--start;str" start "--start;str;${volume0}")
set(footsteps_walk "--skip-frontend;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/footsteps_walk.txt")
st_state_test(mute_footsteps 300 1200 "${footsteps_walk}" start "${footsteps_walk};--mute-footsteps;1")
# the front end: the boot movies (MDEC, XA), the title music, the opening text's XA
st_state_test(movies 400 900 "--start;str")
st_state_test(title 300 800 "--start;title")
st_state_test(optxt 300 900 "--start;optxt")
st_state_test(vs 300 900 "--start;vs")
# the same with the native renderer shown (its records are host memory, never in a state)
st_state_test(area0_native 1000 2000 "--skip-frontend;--renderer;native")
st_state_test(combat_native 400 1000 "--skip-frontend;--teleport;20;--renderer;native" start
    "--skip-frontend;--renderer;native")
# M2f: the same with the native renderer shown (the front end's records too are host memory): in the logo's
# fade (STR at 300: AGETEC.STR is 314 vblanks), in a 24-bit movie, in the title, in the opening text
st_state_test(logo_native 340 700 "--start;str;--renderer;native")
st_state_test(movies_native 400 900 "--start;str;--renderer;native")
st_state_test(title_native 300 800 "--start;title;--renderer;native")
st_state_test(optxt_native 300 900 "--start;optxt;--renderer;native")
# M2g: the same with the picture features on (16:9, 4x MSAA, 2x supersampling: presentation only)
st_state_test(area0_wide 1000 2000 "--skip-frontend;--renderer;native;--window;1280x720;--supersample;2")
st_state_test(title_wide 300 800 "--start;title;--renderer;native;--window;1280x720;--msaa;8")
# lighting: the save-state round trip with every lighting feature on (the renderer never changes the game)
st_state_test(area0_lighting 1000 2000 "--skip-frontend;--renderer;native;--window;1280x720;--ssao;80;--darkness;50;--fog-shape;radial;--vignette;40;--film-grain;30")
# M2h: the same with in-between pictures at a simulated 240 Hz display, and at 144 Hz
st_state_test(area0_highfps 1000 2000 "--skip-frontend;--renderer;native;--display-hz;240")
st_state_test(combat_highfps 400 1000 "--skip-frontend;--teleport;20;--renderer;native;--display-hz;144"
    start "--skip-frontend;--renderer;native;--display-hz;240")
# and in the PS1 look, which keeps the player's frame rate (its in-between pictures are presentation only)
st_state_test(combat_ps1_highfps 400 1000 "--skip-frontend;--teleport;20;--renderer;native;--ps1-look;--display-hz;240"
    start "--skip-frontend;--renderer;native;--ps1-look;--display-hz;240")
# an in-game state loaded anywhere in the front end (the program and overlay switch with it): in
# the F1 menu open (two of its pictures between the states) changes nothing in the game: the run that loads the
# first state without the menu reaches the same second state (both renderers)
if(ST_SDL3)
    st_state_test(menu_native 1000 2000
        "--skip-frontend;--renderer;native;--ui-shot;tools@1100,display@1600;--ui-shot-dir;${state_dir}" start
        "--skip-frontend;--renderer;native")
    st_state_test(menu_oracle 1000 2000 "--skip-frontend;--ui-shot;graphics@1100;--ui-shot-dir;${state_dir}" start
        "--skip-frontend")
    # the player menu's sounds (port/include/port/menu_sounds.h) are made on a copy of the sound state: all four,
    # between the states, change nothing
    st_state_test(player_menu_sounds 1000 2000
        "--skip-frontend;--renderer;native;--ui-open;audio;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_sounds.txt"
        start "--skip-frontend;--renderer;native")
    # and in the front end, where the copy is started afresh and the disc's bank opened on it: on the title, and in
    # the opening movie (its XA playing), the game's own state comes out the same
    st_state_test(player_menu_sounds_title 250 500
        "--start;title;--renderer;native;--ui-open;audio;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_sounds_fe.txt"
        5 "--start;title;--renderer;native")
    st_state_test(player_menu_sounds_movie 1400 1700
        "--renderer;native;--ui-open;audio;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/player_menu_sounds_fe.txt"
        5 "--renderer;native")
endif()
# the automap open (its full map and minimap, with every cheat shown: host reads only) changes nothing in the game:
# the run that loads the first state without it reaches the same second state
if(ST_SDL3)
    st_state_test(automap 600 1200
        "--skip-frontend;--teleport;12:1;--automap;--automap-cheats;--automap-shot;full@700,mini@900;--automap-shot-dir;${state_dir}"
        start "--skip-frontend")
    # and its keys: every press while the full map is open is the map's, so the run that loads the first state
    # without the map or the presses reaches the same second state
    st_state_test(automap_keys 450 900
        "--skip-frontend;--teleport;12:1;--render-settings;${CMAKE_BINARY_DIR}/test_automap/automap_settings.ini;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/automap_events.txt;--automap-shot;mini@460;--automap-shot-dir;${state_dir}"
        start "--skip-frontend")
endif()
# the boot movie's first frames, in the opening movie with its XA, in the title
st_state_test(from_boot 1000 2000 "--skip-frontend" 5 "")
st_state_test(from_movie 1000 2000 "--skip-frontend" 1500 "")
st_state_test(from_title 1000 2000 "--skip-frontend" 300 "--start;title")
# no click where a state loads in the title music (the output cross-fades from its last sample)
st_disc_test(state_audio_save COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --start title
    --max-vblanks 402 --save-state-at 400:${state_dir}/title400.ststate)
st_disc_test(state_audio_run COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --start title
    --max-vblanks 1000 --load-state 650:${state_dir}/title400.ststate --dump-audio ${state_dir}/title_load.wav)
st_disc_test(state_audio COMMAND st_wav_check ${state_dir}/title_load.wav 9 12 1500 6000)
# (they end at the vblank limit, exit 2)
set_tests_properties(state_audio_save PROPERTIES FIXTURES_SETUP state_audio_1
    PASS_REGULAR_EXPRESSION "wrote [^ ]*title400")
set_tests_properties(state_audio_run PROPERTIES FIXTURES_REQUIRED state_audio_1 FIXTURES_SETUP state_audio_2
    PASS_REGULAR_EXPRESSION "State loaded")
set_tests_properties(state_audio PROPERTIES FIXTURES_REQUIRED state_audio_2)
# nor where an in-game state loads in the opening movie's XA (25 s in), the game's sound after it
st_disc_test(state_audio_movie_save COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --skip-frontend --max-vblanks 1002 --save-state-at 1000:${state_dir}/game1000.ststate)
st_disc_test(state_audio_movie_run COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --max-vblanks 1900 --load-state 1500:${state_dir}/game1000.ststate --dump-audio ${state_dir}/movie_load.wav)
st_disc_test(state_audio_movie COMMAND st_wav_check ${state_dir}/movie_load.wav 21 31 1000 20000)
set_tests_properties(state_audio_movie_save PROPERTIES FIXTURES_SETUP state_audio_movie_1
    PASS_REGULAR_EXPRESSION "wrote [^ ]*game1000")
set_tests_properties(state_audio_movie_run PROPERTIES FIXTURES_REQUIRED state_audio_movie_1
    FIXTURES_SETUP state_audio_movie_2 PASS_REGULAR_EXPRESSION "State loaded")
set_tests_properties(state_audio_movie PROPERTIES FIXTURES_REQUIRED state_audio_movie_2)
# the keyboard and mouse (docs/CONTROLS.md): synthetic events headless, the view, the position and the buttons
# exactly as expected, twice the same, and the mouse lead's picture at a simulated 240 Hz display
st_disc_test(kbm_headless
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DDIR=${CMAKE_BINARY_DIR}/test_kbm
        -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/kbm_events.txt -P ${CMAKE_SOURCE_DIR}/cmake/kbm_check.cmake)
st_disc_test(kbm_events_nan COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --max-vblanks 10
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/not_a_number.txt)
set_tests_properties(kbm_events_nan PROPERTIES PASS_REGULAR_EXPRESSION "cannot read .400 motion nan 1"
    ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_kbm/data")
# the cinematic camera (docs/F1_MENU.md "Cinematic Camera"): by its keys, through walls to a far room, a quick save in
# flight; in the comparison build the whole state off, on and after a flight
set(cinematic_tests keys sticks wall quick_save)
if(ST_STATE_COMPARE)
    list(APPEND cinematic_tests state)
endif()
foreach(t IN LISTS cinematic_tests)
    set(events cinematic_events.txt)
    if(t STREQUAL "sticks")
        set(events cinematic_sticks_events.txt)
    endif()
    st_disc_test(cinematic_${t}
        COMMAND ${CMAKE_COMMAND} -DWHAT=${t} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
            -DDIR=${CMAKE_BINARY_DIR}/test_cinematic_${t} -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/${events}
            -P ${CMAKE_SOURCE_DIR}/cmake/cinematic_check.cmake)
endforeach()
# seamless doors (docs/SEAMLESS.md): a door opened and walked through three times, with nothing held up; with the
# setting off the game's own door, one area loaded after the other
set(seamless_door --disc ${ST_TEST_DISC} --headless --no-audio --start st --invincible --max-vblanks 1000
    --auto-key-test 330:warp:4:299008:268736:292088:2048 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/seamless_door.txt)
st_disc_test(seamless_door COMMAND zeptar ${seamless_door} --seamless-doors 1)
set_tests_properties(seamless_door PROPERTIES PASS_REGULAR_EXPRESSION
    "the other area in [0-9]+ vblanks.*: through, .*: through, .*: through, " FAIL_REGULAR_EXPRESSION "could not|stands still")
if(ST_VULKAN)
    st_disc_test(seamless_door_vulkan COMMAND zeptar ${seamless_door} --seamless-doors 1 --gpu vulkan)
    set_tests_properties(seamless_door_vulkan PROPERTIES ENVIRONMENT "ST_VK_VALIDATION=1;VK_LOADER_LAYERS_DISABLE=~implicit~"
        PASS_REGULAR_EXPRESSION "\\[vulkan\\] .*: through, .*: through, .*: through, "
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\] error|did not open|did not start|could not|stands still")
endif()
st_disc_test(seamless_door_off COMMAND zeptar ${seamless_door} --seamless-doors 0)
set_tests_properties(seamless_door_off PROPERTIES PASS_REGULAR_EXPRESSION "area 4. loaded.*area 1. loaded"
    FAIL_REGULAR_EXPRESSION "\\[seam\\]")
# a controller's analog sticks in both layouts (docs/CONTROLS.md, "The sticks"): the view and the position exactly
foreach(layout tank twin)
    st_disc_test(sticks_${layout}
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DDIR=${CMAKE_BINARY_DIR}/test_sticks
            -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/sticks_events.txt -DLAYOUT=${layout}
            -P ${CMAKE_SOURCE_DIR}/cmake/sticks_check.cmake)
endforeach()
# the frame cap and the mouse lead (docs/M2_HIGHFPS.md section 6): headless at real time, cap 240, a steady mouse
# turn; no picture steps back (the ghost pictures of 12-13: the lead dropped at t = 1)
st_disc_test(cap_lead
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DDIR=${CMAKE_BINARY_DIR}/test_cap_lead
        -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/cap_lead_turn.txt -P ${CMAKE_SOURCE_DIR}/cmake/cap_lead_check.cmake)
set_tests_properties(cap_lead PROPERTIES RUN_SERIAL TRUE)
# the same in the PS1 look (it keeps the player's frame rate: docs/M2_HIGHFPS.md section 10)
st_disc_test(cap_lead_ps1
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DDIR=${CMAKE_BINARY_DIR}/test_cap_lead_ps1
        -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/cap_lead_turn.txt -DEXTRA=--ps1-look
        -P ${CMAKE_SOURCE_DIR}/cmake/cap_lead_check.cmake)
set_tests_properties(cap_lead_ps1 PROPERTIES RUN_SERIAL TRUE)
# the mouse whipped round (tools/kbm/mouse_whip.txt): no picture rolls, stands still or cuts to the next tick's, in either
# look (docs/CONTROLS.md, "Mouse look")
st_disc_test(mouse_whip COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
    -DDIR=${CMAKE_BINARY_DIR}/test_mouse_whip -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/mouse_whip.txt
    -P ${CMAKE_SOURCE_DIR}/cmake/mouse_whip_check.cmake)
st_disc_test(mouse_whip_ps1 COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
    -DDIR=${CMAKE_BINARY_DIR}/test_mouse_whip_ps1 -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/mouse_whip.txt
    -DEXTRA=--ps1-look -P ${CMAKE_SOURCE_DIR}/cmake/mouse_whip_check.cmake)
# Instant WASD (docs/CONTROLS.md): the walk keys at full speed at once, and the game's own walking without it
# Quick Interactions (docs/GAMEPLAY.md): how long each scene keeps the player waiting, with it and without
foreach(scene item back talk skip conversation sign warp title)
    st_disc_test(quick_interactions_${scene} COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_quick_interactions -DSCENE=${scene}
        -P ${CMAKE_SOURCE_DIR}/cmake/quick_interactions_check.cmake)
endforeach()
# Enemy Tracking (docs/GAMEPLAY.md): a fight with it and without
st_disc_test(enemy_tracking COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DAREA=30 -DTYPE=0
    -P ${CMAKE_SOURCE_DIR}/cmake/enemy_tracking_check.cmake)
st_disc_test(instant_wasd COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
    -DDIR=${CMAKE_BINARY_DIR}/test_instant_wasd -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/instant_wasd.txt
    -P ${CMAKE_SOURCE_DIR}/cmake/instant_wasd_check.cmake)
# a frame cap slower than the vblanks (30): 30 pictures a second, the game's vblanks still about 59.8 a second (its
# sound is made per vblank: until 12-13 each vblank waited for a picture's slot, the vblanks ran at the cap's rate,
# the game at half speed and its sound starved, scratchy and lagging)
st_disc_test(cap_30 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --render-settings none --skip-frontend
    --renderer native --realtime --vsync 0 --frame-cap 30 --interpolate 1 --window 640x360 --max-vblanks 400)
set_tests_properties(cap_30 PROPERTIES RUN_SERIAL TRUE PASS_REGULAR_EXPRESSION
    "display loop: [0-9]+ pictures in [0-9]+ vblanks .(29\\.[5-9]|30\\.[0-4]) a second. the vblanks (59\\.[5-9][0-9]|60\\.[01][0-9]) a second")
# and in the PS1 look
# pictures slower than the vblanks (25 ms each, a slow GPU): the game's vblanks still about 59.8 a second, never as late as
# the 50 ms of sound the device holds (below 60 pictures a second the game ran slow and its sound starved)
st_disc_test(slow_picture COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --render-settings none --skip-frontend
    --renderer native --realtime --vsync 0 --frame-cap 240 --interpolate 1 --window 640x360 --slow-picture 25 --max-vblanks 400)
set_tests_properties(slow_picture PROPERTIES RUN_SERIAL TRUE PASS_REGULAR_EXPRESSION
    "display loop: [0-9]+ pictures in [0-9]+ vblanks .[23][0-9]\\.[0-9] a second. the vblanks (59\\.[5-9][0-9]|60\\.[01][0-9]) a second")

st_disc_test(cap_30_ps1 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --render-settings none --skip-frontend
    --renderer native --realtime --vsync 0 --frame-cap 30 --interpolate 1 --ps1-look --window 640x360 --max-vblanks 400)
set_tests_properties(cap_30_ps1 PROPERTIES RUN_SERIAL TRUE PASS_REGULAR_EXPRESSION
    "display loop: [0-9]+ pictures in [0-9]+ vblanks .(29\\.[5-9]|30\\.[0-4]) a second. the vblanks (59\\.[5-9][0-9]|60\\.[01][0-9]) a second")
# the cheats against control runs without them (cmake/cheats_check.cmake, docs/GAMEPLAY.md "Cheats")
foreach(mode invincible ignore give)
    st_disc_test(cheat_${mode}
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DMODE=${mode}
            -DDIR=${CMAKE_BINARY_DIR}/test_cheats/${mode} -P ${CMAKE_SOURCE_DIR}/cmake/cheats_check.cmake)
endforeach()
# the filming cheats and the camera's path (cmake/filming_check.cmake, docs/F1_MENU.md "Filming")
foreach(what hud hands freeze magic walk slow path marks land)
    st_disc_test(filming_${what}
        COMMAND ${CMAKE_COMMAND} -DWHAT=${what} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DSRC=${CMAKE_SOURCE_DIR}
            -DDIR=${CMAKE_BINARY_DIR}/test_filming_${what} -P ${CMAKE_SOURCE_DIR}/cmake/filming_check.cmake)
endforeach()
# the Run Button: speed, gauges, the wait, the shield, a hit at a run (cmake/run_button_check.cmake, docs/GAMEPLAY.md)
if(ST_SDL3)
    st_disc_test(run_button COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_run_button -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/run_button.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/run_button_check.cmake)
    # the HUD's fade when idle: what brings it back and what does not (cmake/hud_fade_check.cmake, docs/ON_SCREEN.md)
    st_disc_test(hud_fade COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_hud_fade -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/hud_fade.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/hud_fade_check.cmake)
endif()
# the PS1's quick items with the weapon gauge run empty (tools/kbm/run_quick_items.txt): the right hand's button goes to the
# next one in the wait after a run and at a run, and nothing is struck then or later
st_disc_test(run_quick_items COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --controller-layout classic --run-button 1 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/run_quick_items.txt --kbm-log
    --max-vblanks 800 --stats-test 200:give:290,200:give:291,200:equip:5:290,200:equip:11:291)
set_tests_properties(run_quick_items PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 51[0-9] walking [^\n]* wait [1-9][0-9]* [^\n]*quick 0\n.*vblank 53[0-9] walking [^\n]* wait [1-9][0-9]* [^\n]*quick 1\n.*vblank 55[0-9] walking [^\n]* wait [1-9][0-9]* [^\n]*quick 2\n.*vblank 59[0-9] running [^\n]*quick 3\n.*vblank 79[0-9] walking [^\n]*quick 3\n"
    FAIL_REGULAR_EXPRESSION "hands busy")
# unlock with keys you carry (docs/GAMEPLAY.md): area 6's BRASS KEY door built from the disc (a new game, the game's
# warp, the key given), interacted with: unlocked and opened exactly as after the item menu's use of the key, also
# with the PS1 look; nothing with auto_key 0 or without the key
st_disc_test(auto_key
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_auto_key -DSRC=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/cmake/auto_key_check.cmake)
# the Void's hall (docs/GAMEPLAY.md): area 30's last hall loaded with the player in it (a new game, the game's warp):
# rebuilt from the killed list with the knight and lizard beaten (hall word 1), the hall word held at 0 walking back;
# started over from its square with the knight alive; its door put back when the save counts it removed; the demon king
# speaking while his model loads
st_disc_test(void_hall
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_void_hall -DSRC=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/cmake/void_hall_check.cmake)
# the extended stats (docs/STATS.md): the model (port/stats/stats_model.c) against the game's own
# player_sum_equipment_bonuses + player_compute_derived_stats on 3000 random equipment sets, every figure, the game's
# memory put back after each; an item's duration (Evil Eye: its timer runs twice its peak, 600 ticks)
st_disc_test(stats_equiv COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --max-vblanks 500 --stats-test 400:equiv:3000:7)
set_tests_properties(stats_equiv PROPERTIES PASS_REGULAR_EXPRESSION "equiv: 3000 sets [^\n]*: 0 differ"
    ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
st_disc_test(stats_duration COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
    --max-vblanks 2400 --stats-test 300:give:290,310:use:290)
set_tests_properties(stats_duration PROPERTIES PASS_REGULAR_EXPRESSION
    "timer 6 started \\(peak 300\\).*timer 6 ran out after 600 ticks, 1800 vblanks"
    ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
# the equip screen's panels headless (tools/kbm/stats_equip_events.txt: the menu, EQUIP, the right hand's list
# paged): the compare and the hidden effects of each candidate as logged, and their pictures in test_stats
if(ST_SDL3)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_stats)
    st_disc_test(stats_panel COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 1000 --renderer native --window 1280x720 --stats-test 300:give:23,301:give:7,302:give:8
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_equip_events.txt --stats-log --stats-shot 820,980
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats)
    set_tests_properties(stats_panel PROPERTIES PASS_REGULAR_EXPRESSION
        "panel equip 7: [^|]+ \\| against [^|]+ \\| Max HP 754 \\+2 .*[A-Z]+ 72: [A-Z]+ damage on each hit, level 43.*panel equip 23: [^|]+ .*[A-Z]+ atk 56 \\+56 .*Drains MP: 5%.*Repair: 1248 HP.*stats_000980.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # the other screens with the panels (tools/kbm/stats_*_events.txt): the shops (area 44's BUY list walked down to a
    # piece of equipment; area 45's TRADE list; area 47's REPAIR list, its price), the equip info (the figure page's
    # More figures, then a weapon from the right hand's list), the arrange lists, a pick-up in play (area 1's floor)
    set(stats_run --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend --renderer native --window 1280x720
        --stats-log)
    foreach(screen shop shop_item trade trade_worn repair repair_worn equip_info arrange pickup pickup_potion pickup_weapon pickup_ring spell ring_magic ring_spells
            soul_pod book book_left book_here book_met pages_equip pages_shop guide)
        file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test_stats/${screen})
    endforeach()
    # the pages of figures at 240 lines, with the key and the controller's button (tools/kbm/stats_pages_*_events.txt): in
    # place on the equip screen, kept from item to item; over the shop's list, where Back closes them and not the shop
    st_disc_test(stats_pages_equip COMMAND zeptar ${stats_run} --render-scale 1 --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/pages_equip
        --max-vblanks 1220 --stats-test 300:give:23,301:give:7,302:give:8
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_pages_equip_events.txt --stats-shot 1015,1055,1135)
    set_tests_properties(stats_pages_equip PROPERTIES PASS_REGULAR_EXPRESSION
        "page 1 of [0-9]+ over equip_item.*stats_001015.png.*page 2 of [0-9]+ over equip_item.*stats_001055.png.*page 3 of [0-9]+ over equip_item.*stats_001135.png.*page 0 of "
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_pages_shop COMMAND zeptar ${stats_run} --render-scale 1 --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/pages_shop
        --max-vblanks 1660 --stats-test 300:give:266,301:give:7 --teleport 400:44:1
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_pages_shop_events.txt --stats-shot 1475,1515,1595,1640)
    set_tests_properties(stats_pages_shop PROPERTIES PASS_REGULAR_EXPRESSION
        "page 1 of 2 over shop_buy.*stats_001475.png.*page 0 of 2 over shop_buy.*stats_001515.png.*page 1 of 2 over shop_buy.*page 2 of 2 over shop_buy.*stats_001595.png.*page 0 of 2 over shop_buy.*stats_001640.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_shop COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/shop --max-vblanks 1480
        --stats-test 300:give:266,301:give:7 --teleport 400:44:1
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_shop_events.txt --stats-shot 1440)
    set_tests_properties(stats_shop PROPERTIES PASS_REGULAR_EXPRESSION
        "panel shop_buy 18: [^|]+ \\| against [^|]+ \\| Max HP .*Special .*stats_001440.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # the same shop's consumables: the game's own description (USE ITEM's line, off the disc) under the name, the
    # first one's measured duration after it; the second one in the list and then in the confirm box (E)
    st_disc_test(stats_shop_item COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/shop_item
        --max-vblanks 1220 --stats-test 300:give:266,301:give:7 --teleport 400:44:1
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_shop_item_events.txt --stats-shot 1130,1190)
    set_tests_properties(stats_shop_item PROPERTIES PASS_REGULAR_EXPRESSION
        "panel shop_buy 268: [^|\n]+ \\| [A-Z][^|\n]+ \\| Lasts 400 s[^|\n]*\n.*panel shop_buy 270: [^|\n]+ \\| [A-Z][^|\n]+\n.*panel shop_confirm 270: [^|\n]+ \\| [A-Z][^|\n]+\n.*stats_001190.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_trade COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/trade --max-vblanks 1180
        --stats-test 300:give:266,301:give:23,302:give:7 --teleport 400:45:1 --stats-shot 1140)
    set_tests_properties(stats_trade PROPERTIES PASS_REGULAR_EXPRESSION
        "panel shop_trade 7: [^|]+ \\| Not worn [^|]+ \\| against [^|]+ \\| Max HP 754 \\+2 .*stats_001140.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # an item worn and one more of it carried (V:give twice, V:equip): the TRADE list leaves it out (its rows: 0 and
    # 23); the REPAIR list holds it once, marked EQUIPPED, its panel and confirm box saying where it is worn
    st_disc_test(stats_trade_worn COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/trade_worn
        --max-vblanks 1180 --stats-test 300:give:266,301:give:7,302:give:7,303:equip:3:7,304:give:23 --teleport 400:45:1
        --stats-shot 1140)
    set_tests_properties(stats_trade_worn PROPERTIES PASS_REGULAR_EXPRESSION
        "marks shop_trade: 0 23, cursor 0\n.*panel shop_trade 0: SHORT SWORD \\| Not worn \\(this list hides worn items\\)\\. \\| against FIERY LONG SWORD .*stats_001140.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_repair_worn COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/repair_worn
        --max-vblanks 1140 --stats-test 300:give:23,301:give:7,302:give:7,303:equip:3:7 --teleport 400:47:1
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_repair_worn_events.txt --stats-shot 1000,1060,1110)
    set_tests_properties(stats_repair_worn PROPERTIES PASS_REGULAR_EXPRESSION
        "marks shop_repair: 0 7\\* 23, cursor 0\n.*panel shop_repair 0: SHORT SWORD \\| Not worn\\. \\| against FIERY LONG SWORD .*stats_001000.png.*marks shop_repair: 0 7\\* 23, cursor 1\n.*panel shop_repair 7: FIERY LONG SWORD \\| Equipped \\(R HAND\\) \\| 1 of the 2 carried; copies share this row and one durability\\. \\| Max HP 754 .*stats_001060.png.*panel shop_confirm 7: FIERY LONG SWORD \\| Equipped \\(R HAND\\) \\| 1 of the 2 .*stats_001110.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_repair COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/repair --max-vblanks 1100
        --stats-test 300:give:23,301:give:7 --teleport 400:47:1
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_repair_events.txt --stats-shot 1060)
    set_tests_properties(stats_repair PROPERTIES PASS_REGULAR_EXPRESSION
        "panel shop_repair 7: .*Durability 2 / 15 \\| Repair: 507 HP.*stats_001060.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_equip_info COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/equip_info --max-vblanks 1120
        --stats-test 300:own:23,301:own:7,302:own:8,303:own:77
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_equip_info_events.txt --stats-shot 700,1060)
    set_tests_properties(stats_equip_info PROPERTIES PASS_REGULAR_EXPRESSION
        "panel status -1: More figures \\| [A-Z]+ atk 33 .*stats_000700.png.*panel equip_info_item 7: [^|]+ \\| against [^|]+ \\| Max HP 754 \\+2 .*stats_001060.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_arrange COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/arrange --max-vblanks 840
        --stats-test 300:give:23,301:give:7,302:give:77,304:give:284
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_arrange_events.txt --stats-shot 800)
    set_tests_properties(stats_arrange PROPERTIES PASS_REGULAR_EXPRESSION
        "panel arrange 77: [^|]+ \\| against nothing worn \\| Max HP 811 \\+59 .*stats_000800.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_pickup COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/pickup --max-vblanks 820
        --auto-key-test 400:warp:1:287744:261044:260300:2048
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_pickup_events.txt --stats-shot 780)
    set_tests_properties(stats_pickup PROPERTIES PASS_REGULAR_EXPRESSION
        "holding item 77 .*panel pick-up 77: [^|]+ \\| Defense [+][0-9]+ \\| Magic def [+][0-9]+ \\| Max HP [+][0-9]+ \\| Max MP [+][0-9]+\n.*stats_000780.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # a consumable picked up (a HEALING POTION on area 1's floor): its card gives the game's own description
    # a weapon nearly worn out, and a ring with its two spells (area 2's floor), at 240 lines
    st_disc_test(stats_pickup_weapon COMMAND zeptar ${stats_run} --render-scale 1 --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/pickup_weapon
        --max-vblanks 820 --teleport 250:2:1 --auto-key-test 500:warp:2:236544:265908:278208:2048
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_pickup_events.txt --stats-shot 780)
    set_tests_properties(stats_pickup_weapon PROPERTIES PASS_REGULAR_EXPRESSION
        "panel pick-up 41: [^|]+ \\| [^|]+ [+]101 \\| [^|]+ [+]55 \\| [^|]+ [+]48 \\| Defense [+]5 \\| Max HP [+]409 \\| Dura 5/24\n.*stats_000780.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_pickup_ring COMMAND zeptar ${stats_run} --render-scale 1 --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/pickup_ring
        --max-vblanks 820 --teleport 250:2:1 --auto-key-test 500:warp:2:292480:265908:265280:0
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_pickup_events.txt --stats-shot 780)
    set_tests_properties(stats_pickup_ring PROPERTIES PASS_REGULAR_EXPRESSION
        "panel pick-up 221: [^|]+ \\| [A-Z ]+ \\| [A-Z ]+ \\| Magic def [+]13 \\| Max MP [+]213\n.*stats_000780.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_pickup_potion COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/pickup_potion
        --max-vblanks 820 --auto-key-test 400:warp:1:287232:261044:264000:0
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_pickup_events.txt --stats-shot 780)
    set_tests_properties(stats_pickup_potion PROPERTIES PASS_REGULAR_EXPRESSION
        "holding item 284 .*panel pick-up 284: [^|\n]+ \\| [A-Z][^|\n]+\n.*stats_000780.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # the spell card: the equip screen's magic list (a fire ring worn) and the equip info's ring grid (a spell the
    # ring cannot cast)
    st_disc_test(stats_spell COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/spell
        --max-vblanks 960 --stats-test 300:give:196,301:equip:0:196
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_spell_events.txt --stats-shot 920)
    set_tests_properties(stats_spell PROPERTIES PASS_REGULAR_EXPRESSION
        "panel equip_magic -1: [^|]+ \\| [A-Z]+, 30 MP, 1 shot \\| Level 69, x3 on a hit \\| .*Ring wear 1 a cast \\(18 / 18\\) \\| Recast 3.3 s.*stats_000920.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # the Soul Pod's attribute screen: the attribute's blurb, the next point, the points placed so far
    st_disc_test(stats_soul_pod COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/soul_pod
        --max-vblanks 940 --stats-test 300:give:310
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_soul_pod_events.txt --stats-shot 900)
    set_tests_properties(stats_soul_pod PROPERTIES PASS_REGULAR_EXPRESSION
        "panel soul pod -1: [^|]+ \| [^|]+ \| Next point: Max HP \+1\. \| 3 placed, 2 left \| Max HP 763 \+11 .*stats_000900.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_ring_magic COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/ring_magic
        --max-vblanks 1020 --stats-test 300:give:196,301:equip:0:196
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_ring_magic_events.txt --stats-shot 980)
    set_tests_properties(stats_ring_magic PROPERTIES PASS_REGULAR_EXPRESSION
        "panel ring_magic -1: [^|]+ \\| Not on this ring \\| [A-Z]+, 39 MP, 4 shots .*stats_000980.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # the magics a ring lets you equip, in its Special box: a 4-spell ring worn (the slot list's right ring row, then
    # its item list), then a 1-spell fire ring further on in the list
    # one magic in the log: its name, then the spell card's figures
    set(spell " \\| [^|]+ \\| [A-Z]+, [0-9]+ MP, [0-9] shots?, level [0-9]+")
    st_disc_test(stats_ring_spells COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/ring_spells
        --max-vblanks 1120 --stats-test 300:give:196,301:give:223,302:equip:0:223
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_ring_spells_events.txt --stats-shot 840,920,1080)
    set_tests_properties(stats_ring_spells PROPERTIES PASS_REGULAR_EXPRESSION
        "panel equip slots 223: [^|]+ \\| Special .*\\| Magic${spell}${spell}${spell}${spell} \\| Durability.*stats_000840.png.*panel equip 196: .*\\| Magic \\| [^|]+ \\| [A-Z]+, 30 MP, 1 shot, level 69 \\| Durability.*stats_001080.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # the optional fixes: a fire sword and a cold spell worn, the element attacks
    # (the game's own by default, then with fix_weapon_element on) and the stats page's magic attack (always the hit's)
    set(stats_fix_steps 300:give:7,301:equip:3:7,302:give:196,303:equip:0:196,304:equip:6:3,400:report)
    st_disc_test(stats_fix_off COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 420 --stats-test ${stats_fix_steps})
    set_tests_properties(stats_fix_off PROPERTIES PASS_REGULAR_EXPRESSION
        "element attack 0 0 0 0 0 0 magic attack shown 120 0"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_fix_on COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --max-vblanks 420 --stats-test ${stats_fix_steps}
        --ui-set 10:fix_weapon_element=1)
    set_tests_properties(stats_fix_on PROPERTIES PASS_REGULAR_EXPRESSION
        "element attack 44 0 0 0 0 0 magic attack shown 120 0"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data_fix")
    # the F1 Guide tab drawn (its text takes the attribute and element names off the disc)
    st_disc_test(stats_guide COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend
        --renderer native --window 1280x720 --max-vblanks 640 --ui-shot guide@500,guide:ailments@540,guide:damage:end@580
        --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/guide)
    set_tests_properties(stats_guide PROPERTIES PASS_REGULAR_EXPRESSION
        "ui_guide_000500.png.*guide, row [0-9]+ .Ailments.*ui_guide_ailments_000540.png.*ui_guide_damage_end_000580.png"
        FAIL_REGULAR_EXPRESSION "RmlUi:|no row"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # the creature book: a kind met (killed) and seen only, the second where its record differs from the book's
    st_disc_test(stats_book COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/book
        --max-vblanks 940 --stats-test 300:killed:2
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_book_events.txt --stats-shot 900)
    set_tests_properties(stats_book PROPERTIES PASS_REGULAR_EXPRESSION
        "panel book -1: [^|]+ \| Weak: [A-Z]+ 38 \| Strong: [A-Z]+ 72, [A-Z]+ 81 \| Full swing [0-9]+: [0-9]+ hits? to kill .*stats_000900.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # and left at once: its lists are freed while the entry is still in focus (a sanitizer build saw them read)
    st_disc_test(stats_book_left COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/book_left
        --max-vblanks 1010 --stats-test 300:killed:2 --fast-menu-loads 0
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_book_left_events.txt --stats-shot 1000)
    set_tests_properties(stats_book_left PROPERTIES PASS_REGULAR_EXPRESSION "panel book -1: .*vblank limit reached"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    st_disc_test(stats_book_here COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/book_here
        --max-vblanks 1240 --stats-test 300:seen:4 --teleport 250:26:1
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_book_here_events.txt --stats-shot 1200)
    set_tests_properties(stats_book_here PROPERTIES PASS_REGULAR_EXPRESSION
        "panel book -1: [^|]+ \| HP 2100 here \(book 384\) \| Kill one to see more.*stats_001200.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
    # a kind killed: its weak and strong kinds, each with its weight
    st_disc_test(stats_book_met COMMAND zeptar ${stats_run} --ui-shot-dir ${CMAKE_BINARY_DIR}/test_stats/book_met
        --max-vblanks 1240 --stats-test 300:killed:4 --teleport 250:26:1
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/stats_book_met_events.txt --stats-shot 1200)
    set_tests_properties(stats_book_met PROPERTIES PASS_REGULAR_EXPRESSION
        "panel book -1: [^|]+ \| HP 2100 here \(book 384\) \| Weak: SMASH 40, HOLY 40 \| Strong: PIERCE 105, .*stats_001200.png"
        ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_stats/data")
endif()
# a save state round trip across the same events (saved before them; the loaded run replays them from its vblank)
st_state_test(kbm 280 700 "--skip-frontend;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/kbm_events.txt")
st_state_test(kbm_highfps 280 700
    "--skip-frontend;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/kbm_events.txt;--renderer;native;--display-hz;240")
# the keys in the menus (tools/kbm/menu_events.txt): the main menu's d-pad, and on its area list page (a two-page
# screen, menu_page_flip) D and A flip the pages (R1, L1) and S scrolls; D is RIGHT again back in the main menu,
# and W walks once it is closed. Then a save state round trip with the area list open.
st_disc_test(kbm_menus COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/menu_events.txt --kbm-log --max-vblanks 960)
set_tests_properties(kbm_menus PROPERTIES PASS_REGULAR_EXPRESSION
    "vblank 401 pad 1000 menu.*vblank 501 pad 0800 menu.*vblank 541 pad 0040 menu.*vblank 621 pad 0400 menu.*vblank 661 pad 2000 menu.*vblank 701 pad 0020 menu.*vblank 741 pad 0040 menu.*vblank 786 pad 0000 play.*look yaw 3072 pitch 0 pos 262192 267712 258048 held 0010")
st_state_test(kbm_menus 450 900 "--skip-frontend;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/menu_events.txt")
# the swap keys (tools/kbm/swap_events.txt): R swaps the right hand with its reserve, T the left, through the game's
# own combination; R just after an attack waits for it; nothing in a menu
st_disc_test(kbm_swap
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DDIR=${CMAKE_BINARY_DIR}/test_kbm_swap
        -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/swap_events.txt -P ${CMAKE_SOURCE_DIR}/cmake/kbm_swap_check.cmake)
# the quick item selector (tools/kbm/quick_items_events.txt; docs/CONTROLS.md, "Quick items"): the wheel skips the empty
# slots, fast notches all count, the hand attacks while the strip shows, the strip goes after two seconds, Q uses the
# selected item and the slot is empty after it, neither does anything in a menu. Then a save state round trip over the
# uses (saved with no strip up: a strip is the host's and is dropped by a load, and it moves the cursor's blink)
set(quick_items_steps 200:give:290,200:give:291,200:give:292,200:equip:5:290,200:equip:11:291,200:equip:20:292)
st_disc_test(quick_items COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/quick_items_events.txt --kbm-log --max-vblanks 1000
    --stats-test ${quick_items_steps})
set_tests_properties(quick_items PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 30[0-3] selected slot 2 item 291\n.*vblank 34[1-3] selected slot 3 item 292\n.*vblank 34[1-3] selected slot 0 item 290\n.*vblank 34[1-3] selected slot 2 item 291\n.*selected slot 0 item 290\n.*pad 1010 play\n.*hands busy.*hands free.*vblank 48[0-5] strip gone\n.*vblank 60[0-9] use slot 0 item 290\n.*vblank 66[0-9] use slot 0 item 65535\n.*vblank 70[0-3] selected slot 2 item 291\n.*vblank 71[0-9] use slot 2 item 291\n.*pad 0000 menu.*screen main cursor 1 .*pad 0000 play"
    FAIL_REGULAR_EXPRESSION "vblank (3[0-9][0-9]|4[0-9][0-9]|[89][0-9][0-9]) use|vblank [89][0-9][0-9] selected")
st_state_test(quick_items 560 900
    "--skip-frontend;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/quick_items_events.txt;--stats-test;${quick_items_steps}"
    start "--skip-frontend;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/quick_items_events.txt") # (loaded: the items are there)
# the controller layouts (tools/kbm/pad_modern_events.txt, pad_original_events.txt): Modern's triggers press past 12000 and
# hold down to 8000, each hand's magic and swap is one button, the D-pad and B the quick items; Original has the PS1's
# buttons and its combinations, with either sticks
set(pad_layout_steps
    --stats-test 200:give:290,200:give:291,200:give:196,200:equip:0:196,200:equip:13:196,200:equip:5:290,200:equip:19:291,200:equip:6:0,200:equip:12:3
    --auto-key-test 200:equip:4:3,200:equip:16:163,200:equip:17:161)
st_disc_test(pad_modern COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_modern_events.txt --kbm-log --max-vblanks 1500 ${pad_layout_steps})
set_tests_properties(pad_modern PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 311 pad 1000 play\n.*vblank 326 pad 0000 play\n.*vblank 401 pad 8000 play\n.*vblank 431 pad 0000 play\n.*pad 2000 play\n.*pad 3000 play\n.*mp 520\n.*pad a000 play\n.*mp 481\n.*hands right 3 reserve 0 left 163 reserve 161\n.*hands right 3 reserve 0 left 161 reserve 163\n.*selected slot 1 item 291\n.*selected slot 0 item 290\n.*use slot 0 item 290\n.*pad 4000 play\n.*pad 0300 play\n.*pad 0001 play\n.*screen main cursor 1 .*screen area_info.*screen main cursor 1 .*pad 0000 play\n"
    FAIL_REGULAR_EXPRESSION "vblank 3(0[0-9]|10|2[7-9]|[3-9][0-9]) pad 1000|vblank 4(7[0-9]|80) pad [0-9a-f]*[1-9a-f][0-9a-f]* play|vblank 14[0-9][0-9] (use|pad [1-9a-f][0-9a-f]+ play)")
st_disc_test(pad_modern_triggers COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --skip-frontend --controller-layout souls_triggers --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_modern_triggers_events.txt
    --kbm-log --max-vblanks 900 ${pad_layout_steps})
set_tests_properties(pad_modern_triggers PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 30[0-9] pad 1000 play\n.*vblank 40[0-9] pad 8000 play\n.*pad 3000 play\n.*mp 520\n.*pad a000 play\n.*mp 481\n")
# the keys without the mouse (tools/kbm/keys_alone_events.txt)
st_disc_test(keys_alone COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/keys_alone_events.txt --kbm-log --max-vblanks 800 ${pad_layout_steps})
set_tests_properties(keys_alone PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 30[0-9] pad 1000 play\n.*vblank 40[0-9] pad 8000 play\n.*selected slot 1 item 291\n.*selected slot 0 item 290\n.*use slot 0 item 290\n.*pad 0020 play\n.*pad 0100 play\n")
set(pad_original_log "pad 0010 play\n.*pad 0800 play\n.*pad 0400 play\n.*pad 0100 play\n.*pad 0300 play\n.*pad 0200 play\n.*pad 1000 play\n.*hands busy.*pad 2000 play\n.*pad 3000 play\n.*mp 520\n.*pad 4000 play\n.*pad 1000 play\n.*hands right 3 reserve 0 left 163 reserve 161\n.*vblank 801 pad 2000 play\n.*vblank 861 pad 1000 play\n.*vblank 901 pad 4000 play\n.*vblank 1001 pad 0001 play\n.*screen area_info cursor 0 .*pad 0800 menu\n.*screen area_info cursor 1 .*screen main.*pad 0000 play\n.*vblank 1401 pad 0008 play\n.*vblank 1405 pad 0000 menu\n.*vblank 1481 pad 0008 menu\n.*pad 0000 play\n")
foreach(sticks tank twin)
    st_disc_test(pad_original_${sticks} COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --controller-layout classic --stick-controls ${sticks}
        --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_original_events.txt --kbm-log
        --max-vblanks 1560 ${pad_layout_steps})
    set_tests_properties(pad_original_${sticks} PROPERTIES
        PASS_REGULAR_EXPRESSION "${pad_original_log}"
        FAIL_REGULAR_EXPRESSION "\\[quick\\]")
endforeach()
# Japanese Controls: the same presses with A and B exchanged do the same
file(READ ${CMAKE_SOURCE_DIR}/tools/kbm/pad_original_events.txt japanese_events)
string(REGEX REPLACE "(pad (down|up) Pad )a\n" "\\1A_BUTTON\n" japanese_events "${japanese_events}")
string(REGEX REPLACE "(pad (down|up) Pad )b\n" "\\1a\n" japanese_events "${japanese_events}")
string(REPLACE "A_BUTTON" "b" japanese_events "${japanese_events}")
file(WRITE ${CMAKE_BINARY_DIR}/gen/pad_original_japanese_events.txt "${japanese_events}")
st_disc_test(pad_original_japanese COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --controller-layout classic --stick-controls tank --japanese-controls 1
    --kbm-events ${CMAKE_BINARY_DIR}/gen/pad_original_japanese_events.txt --kbm-log --max-vblanks 1560 ${pad_layout_steps})
set_tests_properties(pad_original_japanese PROPERTIES PASS_REGULAR_EXPRESSION "${pad_original_log}"
    FAIL_REGULAR_EXPRESSION "\\[quick\\]")
# ... and the setting in a file, with a button of the player's own (cmake/japanese_controls.cmake)
if(ST_SDL3)
    st_disc_test(japanese_controls COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_japanese_controls -P ${CMAKE_SOURCE_DIR}/cmake/japanese_controls.cmake)
endif()
# the PS1's combinations typed by hand (tools/kbm/typed_combos_events.txt): Interact or the magic button, then a hand, is
# two presses from the keyboard, the mouse and the modern layouts, also next to an Original controller, whose own swap; the swap
# keys swap everywhere
foreach(layout souls classic)
    st_disc_test(typed_combos_${layout} COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --skip-frontend --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_typed.ini
        --controller-layout ${layout} --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/typed_combos_events.txt --kbm-log
        --max-vblanks 1150 ${pad_layout_steps})
    set_tests_properties(typed_combos_${layout} PROPERTIES ENVIRONMENT
        "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_typed_combos_${layout}"
        PASS_REGULAR_EXPRESSION "vblank 30[7-9] hands busy.*hands free.*vblank 38[2-9] hands busy.*hands free.*vblank 45[1-9] hands busy.*pad 2000 play\n.*pad 1000 play\n.*vblank 70[0-9] pad [45]000 play\n.*vblank 7[01][0-9] hands right 3 reserve 0 left 163 reserve 161\n.*vblank 8[01][0-9] hands busy.*vblank 10[01][0-9] hands right 0 reserve 3 left 163 reserve 161\n"
        FAIL_REGULAR_EXPRESSION "vblank ([3-6]|[89])[0-9][0-9] hands right|mp [0-4]|mp 5[0-4]")
endforeach()
# Interact at a save point and a hand three vblanks later: the save point answers
st_disc_test(interact_then_hand COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --saves
    --skip-frontend --teleport 1:1 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/interact_then_hand.txt --kbm-log
    --max-vblanks 600)
set_tests_properties(interact_then_hand PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_interact_then_hand"
    PASS_REGULAR_EXPRESSION "vblank 481 pad 4000 play\n.*the Save screen opens")
# Start on the Modern layout closes the game's menu from any page (tools/kbm/pad_start_closes_events.txt): the main menu,
# EQUIP's item list, USE ITEM with an item under the cursor, END GAME's question, the arrange list; one press each, held on
# past the close, opens, uses and answers nothing more. A press of the player's on the way out stops it
st_disc_test(pad_start_closes COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --skip-frontend --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/pad_start_closes_events.txt --kbm-log --max-vblanks 2600
    --stats-test 200:give:290)
set_tests_properties(pad_start_closes PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 301 pad 0001 play\n.*vblank 421 pad 2000 menu\n.*vblank 42[0-9] pad 0000 play\n.*vblank 541 pad 0001 play\n.*screen equip cursor -1 .*vblank 821 pad 2000 menu\n.*screen equip cursor 0 .*screen main .*pad 0000 play\n.*vblank 1001 pad 0001 play\n.*screen use_item .*vblank 1181 pad 2000 menu\n.*screen main .*pad 0000 play\n.*vblank 1341 pad 0001 play\n.*screen end_game .*vblank 1521 pad 2000 menu\n.*screen main .*pad 0000 play\n.*vblank 1641 pad 0001 play\n.*screen arrange_list .*vblank 1961 pad 2000 menu\n.*screen main .*pad 0000 play\n.*vblank 2161 pad 0001 play\n.*screen use_item .*vblank 2341 pad 2000 menu\n.*screen main cursor 1 .*stubs"
    FAIL_REGULAR_EXPRESSION "vblank (4[2-9][0-9]|8[2-9][0-9]|9[0-9][0-9]|1[12][89][0-9]|15[2-9][0-9]|2[3-5][0-9][0-9]) pad [0-9a-f]*[1-9a-f][0-9a-f]* play|vblank 2[3-5][0-9][0-9] pad 0000 play|TITLE.EXE starts")
# Item Categories (docs/GAMEPLAY.md): the categories, the chosen one's items, Back to where the cursor was, an item used
# closes the menu; then by the mouse, and Start out of the innermost page
set(item_categories_run --headless --no-audio --renderer native --window 960x720 --skip-frontend --item-categories 1
    --stats-test 200:give:268,201:give:272,202:give:280,203:give:284,204:give:285,205:give:290 --stats-log --kbm-log)
st_disc_test(item_categories COMMAND zeptar --disc ${ST_TEST_DISC} ${item_categories_run} --max-vblanks 900
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/item_categories_events.txt)
set_tests_properties(item_categories PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_item_categories/keys"
    PASS_REGULAR_EXPRESSION "vblank 401 pad 4000 menu\n.*screen use_item cursor 0 .*screen use_item cursor 1 .*screen use_item cursor 2 .*vblank 521 pad 4000 menu\n.*focus use_item 268 .*vblank 601 pad 2000 menu\n.*screen use_item cursor 2 .*screen use_item cursor 1 .*vblank 701 pad 4000 menu\n.*focus use_item 290 .*vblank 781 pad 4000 menu\n.*pad 0000 play\n")
st_disc_test(item_categories_mouse COMMAND zeptar --disc ${ST_TEST_DISC} ${item_categories_run} --max-vblanks 900
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/item_categories_mouse_events.txt)
set_tests_properties(item_categories_mouse PROPERTIES
    ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_item_categories/mouse"
    PASS_REGULAR_EXPRESSION "screen use_item cursor 2 scroll 0 target 2 .*focus use_item 268 .*vblank 601 pad 2000 menu\n.*screen use_item cursor 2 .*vblank 665 pad 4000 menu\n.*vblank 741 pad 2000 menu\n.*screen main .*pad 0000 play\n")
# Merged Equipment (docs/GAMEPLAY.md): EQUIP on the gear page, an item from the right hand's list worn and marked as it is
# opened again, a helm left alone, the pages, a ring and its magic grid, Back to the pause menu; by the mouse in a 16:9
# picture; quick taps, none lost; and
# EQUIP as the game has it with the setting off
set(merged_equip_run --headless --no-audio --renderer native --window 960x720 --skip-frontend
    --stats-test 300:own:23,301:own:7,302:own:77,303:own:196 --stats-log --kbm-log)
st_disc_test(merged_equip COMMAND zeptar --disc ${ST_TEST_DISC} ${merged_equip_run} --merged-equipment 1 --max-vblanks 2700
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/merged_equip_events.txt)
set_tests_properties(merged_equip PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_merged_equip/keys"
    PASS_REGULAR_EXPRESSION "screen equip_info cursor 3 .*focus equip_info_item 0 .*focus equip_info_item 7 .*screen equip_info cursor 3 .*screen equip_info cursor 1 .*focus equip_info_item 7 .*screen equip_info cursor 8 .*focus equip_info_item -1 .*focus equip_info_item 77 .*screen equip_info cursor 8 .*focus status 0 .*screen equip_info cursor 0 .*focus equip_info_item 196 .*focus ring_magic 0 .*screen equip_info cursor 6 .*screen main cursor 1 ")
st_disc_test(merged_equip_mouse COMMAND zeptar --disc ${ST_TEST_DISC} ${merged_equip_run} --window 1280x720 --merged-equipment 1
    --max-vblanks 1900 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/merged_equip_mouse_events.txt)
set_tests_properties(merged_equip_mouse PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_merged_equip/mouse"
    PASS_REGULAR_EXPRESSION "focus equip_info_item 0 .*jump .hover. to 2\n.*focus equip_info_item 23 .*focus status 0 .*jump .hover. to 1\n.*jump .hover. to 3\n.*focus equip_info_item 23 ")
st_disc_test(merged_equip_taps COMMAND zeptar --disc ${ST_TEST_DISC} ${merged_equip_run} --merged-equipment 1 --max-vblanks 1400
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/merged_equip_taps_events.txt)
set_tests_properties(merged_equip_taps PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_merged_equip/taps"
    PASS_REGULAR_EXPRESSION "focus equip_info_item 0 .*screen equip_info cursor 3 [^\n]*\n.*focus equip_info_item 7 ")
# with Instant Menus the page is hidden until its last icon is loaded (over 100 vblanks; it draws from the first one on), and
# a list opened and a step in it load as hidden
st_disc_test(merged_equip_loads COMMAND zeptar --disc ${ST_TEST_DISC} ${merged_equip_run} --merged-equipment 1 --fast-menu-loads 1
    --max-vblanks 1400 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/merged_equip_taps_events.txt)
set_tests_properties(merged_equip_loads PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_merged_equip/loads"
    PASS_REGULAR_EXPRESSION "screen [0-9]+ loaded in 1[0-9][0-9] vblanks\n.*focus equip_info_item 0 .*loaded in [0-9]+ vblanks\n.*focus equip_info_item 7 .*loaded in [0-9]+ vblanks\n.*focus equip_info_item 23 ")
# the reads as a page moves (game/st_menu_reads.c): each row of the creature book is a hidden load of its own, and a held
# button waits its whole delay after one (without that the second row of the hold comes at vblank 1334)
st_disc_test(menu_reads COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend --fast-menu-loads 1 --kbm-log
    --stats-test 200:killed:1,201:killed:2,202:killed:3,203:killed:4,204:killed:5,205:killed:6,206:killed:7,207:killed:8,208:killed:9,209:killed:10,210:killed:11,211:killed:12,212:killed:13,213:killed:14,214:killed:15,215:killed:16,216:killed:17,217:killed:18,218:killed:19,219:killed:20,220:killed:21,221:killed:22,222:killed:23,223:killed:24,224:killed:25,225:killed:26,226:killed:27,227:killed:28,228:killed:29,229:killed:30,230:killed:31,231:killed:32,232:killed:33,233:killed:34,234:killed:35,235:killed:36,236:killed:37,237:killed:38,238:killed:39,239:killed:40
    --max-vblanks 1420 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/menu_reads_events.txt)
set_tests_properties(menu_reads PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 1003 screen creature_book .*loaded in 20 vblanks.*vblank 1303 screen creature_book .*loaded in 20 vblanks\n.*vblank 13[5-6][0-9] screen creature_book .*loaded in 20 vblanks")
# the Original layout's CIRCLE twice, the second press later than the game's own window (tools/kbm/menu_twice_events.txt)
st_disc_test(menu_twice COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --skip-frontend --controller-layout classic
    --stats-test 200:give:290,200:equip:5:290 --kbm-log --max-vblanks 760
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/menu_twice_events.txt)
set_tests_properties(menu_twice PROPERTIES PASS_REGULAR_EXPRESSION "vblank 43[0-9] pad 0001 play\n.*vblank 4[3-5][0-9] screen main "
    FAIL_REGULAR_EXPRESSION "vblank (6[5-9]|7[0-9])[0-9] screen main ")
st_disc_test(merged_equip_off COMMAND zeptar --disc ${ST_TEST_DISC} ${merged_equip_run} --max-vblanks 700
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/merged_equip_events.txt)
set_tests_properties(merged_equip_off PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_merged_equip/off"
    PASS_REGULAR_EXPRESSION "screen equip cursor 0 " FAIL_REGULAR_EXPRESSION "screen equip_info ")
# Back and Confirm (tools/kbm/back_and_confirm_events.txt, every press held on past the change it makes): Escape,
# Backspace and Tab back out a page at a time and out of the menu, Enter confirms, Escape, Enter, P and B leave the
# pause screen, Escape closes the map; none of them does a second thing
st_disc_test(back_and_confirm COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --skip-frontend --automap --automap-shot mini@450 --automap-shot-dir ${CMAKE_BINARY_DIR}/test_automap
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/back_and_confirm_events.txt --kbm-log --max-vblanks 2120)
set_tests_properties(back_and_confirm PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_automap/back_data"
    PASS_REGULAR_EXPRESSION "vblank 301 pad 0001 play\n.*vblank 421 pad 4000 menu\n.*screen use_item .*vblank 541 pad 2000 menu\n.*screen main .*vblank 641 pad 2000 menu\n.*vblank 64[0-9] pad 0000 play\n.*vblank 761 pad 0001 play\n.*vblank 861 pad 4000 menu\n.*screen use_item .*vblank 961 pad 2000 menu\n.*screen main .*vblank 1061 pad 2000 menu\n.*vblank 106[0-9] pad 0000 play\n.*vblank 1161 pad 0008 play\n.*vblank 1231 pad 2008 menu\n.*vblank 123[0-9] pad 0000 play\n.*vblank 1321 pad 0008 play\n.*vblank 1391 pad 4008 menu\n.*vblank 139[0-9] pad 0000 play\n.*vblank 1481 pad 0008 play\n.*vblank 1551 pad 0008 menu\n.*vblank 155[0-9] pad 0000 play\n.*vblank 1641 pad 0008 play\n.*vblank 1711 pad 2008 menu\n.*vblank 171[0-9] pad 0000 play\n.*full map open .vblank 1800.*full map closed .vblank 1850.*vblank 1941 pad 4000 play\n.*vblank 19[45][0-9] pad 0000 menu\n.*vblank 2041 pad 2000 menu\n.*pad 0000 play\n"
    FAIL_REGULAR_EXPRESSION "vblank (6[4-9][0-9]|7[0-5][0-9]|107[0-9]|1[89][0-3][0-9]) pad (0001|2000|4000) play|\\[quick\\]")
# Back, Confirm and Start skip the movies, the logo and the opening text; a press held on does nothing at the title or in
# play; Back chooses nothing at the title, Enter chooses NEW GAME (tools/kbm/movies_back_events.txt)
st_disc_test(movies_skip COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/movies_back_events.txt --kbm-log --max-vblanks 2300)
set_tests_properties(movies_skip PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 761 pad 2000 menu\n.*running TITLE.EXE\n.*vblank 901 pad 0000 menu\n.*vblank 1101 pad 2000 menu\n.*vblank 1181 pad 4000 menu\n.*running OPTXT.EXE\n.*vblank 1421 pad 2000 menu\n.*running ST.EXE\n.*vblank 1[67][0-9][0-9] pad 0000 play\n"
    FAIL_REGULAR_EXPRESSION "vblank (1[6-9]|2[0-9])[0-9][0-9] pad 0001")
# the menu keys beyond Confirm and Back (tools/kbm/menu_keys_events.txt): the page keys press the screen's own page button,
# C held as ARRANGE ITEMS is chosen shows the icons, Tidy and Select Range press only where they mean something
st_disc_test(menu_keys COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/menu_keys_events.txt --kbm-log --max-vblanks 2100)
set_tests_properties(menu_keys PROPERTIES
    PASS_REGULAR_EXPRESSION "screen arrange_list .*vblank 701 pad 0100 menu\n.*scroll 11 .*vblank 741 pad 0400 menu\n.*scroll 0 .*vblank 781 pad 1000 menu\n.*vblank 901 pad 8000 menu\n.*vblank 981 pad 0001 menu\n.*vblank 1041 pad 2000 menu\n.*vblank 1211 pad 4800 menu\n.*screen arrange_icons .*vblank 1741 pad 4000 menu\n.*vblank 1901 pad 0200 menu\n.*screen equip cursor 0 scroll 5 .*vblank 1941 pad 0800 menu\n.*screen equip cursor 0 scroll 0 .*vblank 2041 pad 2000 menu\n"
    FAIL_REGULAR_EXPRESSION "vblank (19[89]|20[0-3])[0-9] pad [0-9a-f]*[1-9a-f]")
# rebound actions (tools/state_tests/controls_rebound.ini, tools/kbm/rebound_events.txt): keys, mouse buttons, the wheel,
# controller buttons and triggers, in play, in menus and the system's; what they were bound to does nothing; with no key
# on Back Escape goes back, and Enter confirms
st_disc_test(controls_rebound COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --skip-frontend --render-settings ${CMAKE_SOURCE_DIR}/tools/state_tests/controls_rebound.ini
    --stats-test 200:give:290,200:give:291,200:equip:5:290,200:equip:19:291
    --auto-key-test 200:equip:16:163,200:equip:17:161
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/rebound_events.txt --kbm-log --max-vblanks 1760)
set_tests_properties(controls_rebound PROPERTIES ENVIRONMENT "ST_DATA_DIR=${CMAKE_BINARY_DIR}/test_kbm_rebound"
    PASS_REGULAR_EXPRESSION "vblank 301 pad 1000 play\n.*vblank 371 pad 1000 play\n.*vblank 441 pad 8000 play\n.*vblank 521 pad 8000 play\n.*vblank 601 pad 4000 play\n.*vblank 621 pad 4000 play\n.*selected slot 1 item 291\n.*selected slot 0 item 290\n.*selected slot 1 item 291\n.*use slot 1 item 291\n.*use slot 1 item 65535\n.*vblank 801 pad 0001 play\n.*vblank 881 pad 0040 menu\n.*vblank 901 pad 0040 menu\n.*vblank 941 pad 1000 menu\n.*vblank 1041 pad 2000 menu\n.*vblank 1141 pad 2000 menu\n.*vblank 1201 pad 0001 play\n.*vblank 1281 pad 4000 menu\n.*vblank 1381 pad 2000 menu\n.*vblank 1441 pad 4000 menu\n.*vblank 1541 pad 2000 menu\n.*vblank 1601 pad 2000 menu\n.*pad 0000 play\n.*quick. saved:"
    FAIL_REGULAR_EXPRESSION "vblank (7[4-9][0-9]|92[0-9]) pad [0-9a-f]*[1-9a-f]|quick. saved:.*quick. saved:")
# the mouse in menus (tools/kbm/menu_mouse_events.txt; docs/CONTROLS.md, "Mouse in menus"), the pointer in a 16:9
# window: hover moves the main menu's cursor (down, then up), a click beside the rows does nothing, a click opens
# EQUIP, hover and the wheel move and scroll its slot list, right-click goes back, a click on OPTIONS from another
# row goes there first, hover in the options, EQUIP INFO's 640-wide slot grid in one jump, the area list's
# arrows (R1, L1) and wheel; play again after Tab.
st_disc_test(kbm_menu_mouse COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/menu_mouse_events.txt --kbm-window 1280x720 --kbm-log --max-vblanks 2700)
set_tests_properties(kbm_menu_mouse PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 40[12] screen main cursor 4 scroll 0 target 4 .*screen main cursor 1 scroll 0 target 1 .*screen main cursor 1 scroll 0 target -1 kind 0 at 166 200.*press 4000 confirm.*screen equip cursor 0 .*screen equip cursor 2 scroll 0 target 2 .*screen equip cursor 3 scroll 0 .*screen equip cursor 4 scroll 0 .*screen equip cursor 4 scroll 1 .*pad 2000 menu.*screen main cursor 1 scroll 0 target 5 .*screen main cursor 5 scroll 0 target 5 .*press 4000 confirm.*screen options cursor 2 scroll 0 target 2 .*vblank 180[12] screen equip_info cursor 8 scroll 0 target 8 .*screen area_info cursor 0 .*press 0800 button.*screen area_info cursor 1 scroll 2 .*press 0400 button.*screen area_info cursor 0 scroll 2 .*pad 0000 play"
    FAIL_REGULAR_EXPRESSION "vblank 6[0-5][0-9] press")
# the game's speed (docs/GAMEPLAY.md): at 100% the game's frames in play come 4 vblanks apart
st_disc_test(game_speed_100 COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend --kbm-log
    --game-speed 100 --max-vblanks 260)
set_tests_properties(game_speed_100 PROPERTIES PASS_REGULAR_EXPRESSION "vblank 245 look.*vblank 249 look.*vblank 253 look"
    FAIL_REGULAR_EXPRESSION "vblank (24[678]|25[012]) look")
# at 167% 2.4 apart, 2 or 3 and exact on average; and the pictures between the ticks even at a simulated 240 Hz, as at
# the PS1's 133% (docs/M2_HIGHFPS.md section 11)
foreach(speed 133 167 183)
    st_disc_test(game_speed_even_${speed}
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC} -DSPEED=${speed}
            -DDIR=${CMAKE_BINARY_DIR}/test_game_speed_${speed} -DEVENTS=${CMAKE_SOURCE_DIR}/tools/kbm/game_speed_turn.txt
            -P ${CMAKE_SOURCE_DIR}/cmake/game_speed_check.cmake)
endforeach()
# the click as Verdite1's: pressed on EQUIP and let go on OPTIONS confirms nothing, a click far from the rows backs
# out to play, clicks inside the 8-pixel margin press nothing
st_disc_test(kbm_menu_mouse_back COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/menu_mouse_back_events.txt --kbm-window 1280x720 --kbm-log
    --max-vblanks 1000)
set_tests_properties(kbm_menu_mouse_back PROPERTIES
    PASS_REGULAR_EXPRESSION "screen main cursor 1 scroll 0 target 1 .*screen main cursor 5 scroll 0 target 5 .*vblank 57[0-9] press 2000 back .clear..*pad 0000 play.*pad 0000 menu"
    FAIL_REGULAR_EXPRESSION "press 4000|vblank [89][0-9][0-9] press")
# the speed: the cursor onto the row under the pointer by the next loop's draw (at most 3 vblanks), however far
# (the main menu's 0 to 7, the equip slot list's 0 to 4, the arrange list's 0 to 10), with no rows between; the
# arrange list's wheel pages; the options' volume slider takes its row and value in one go
st_disc_test(kbm_menu_mouse_fast COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
    --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/menu_mouse_fast_events.txt --kbm-window 1280x720 --kbm-log
    --max-vblanks 2450)
set_tests_properties(kbm_menu_mouse_fast PROPERTIES
    PASS_REGULAR_EXPRESSION "vblank 45[12] screen main cursor 7 scroll 0 target 7 .*vblank 52[12] screen main cursor 0 scroll 0 target 0 .*vblank 76[12] screen equip cursor 4 scroll 0 target 4 .*screen arrange_list cursor 0 scroll 0 target 10 .*vblank 115[12] screen arrange_list cursor 10 scroll 0 target 10 .*press 0100 wheel page.*screen arrange_list cursor 4 scroll 11 .*press 0400 wheel page.*screen arrange_list cursor 0 scroll 0 .*screen creature_book.*screen options .*jump .slider. to 0.*jumped at 222 88"
    FAIL_REGULAR_EXPRESSION "screen main cursor [1-6] scroll 0 target [07] |screen equip cursor [1-3] scroll 0 target [04] |screen arrange_list cursor [1-9] scroll 0 target 10 |vblank 12[5-9][0-9] screen arrange_list cursor [1-9] scroll 0 target 0 |press 00[1-8]0 step|press 00[1-8]0 slider")
st_state_test(kbm_menu_mouse 450 900 "--skip-frontend;--kbm-events;${CMAKE_SOURCE_DIR}/tools/kbm/menu_mouse_events.txt")
# the keys themselves (--press): F2 in play into save slot 1's ring (the quick save and its state), then F4 in the boot
# movie's first frames (the state) and F2 after it
st_disc_test(state_keys_save COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --skip-frontend --max-vblanks 1010 --press 1000:F2)
st_disc_test(state_keys_load COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
    --max-vblanks 1100 --press 5:F4,1050:F2)
set_tests_properties(state_keys_save PROPERTIES FIXTURES_SETUP state_keys
    ENVIRONMENT "ST_DATA_DIR=${state_dir}/keys" PASS_REGULAR_EXPRESSION "\\[state\\] Saved.*wrote [^ ]*slot01/quick/q[0-2].ststate")
set_tests_properties(state_keys_load PROPERTIES FIXTURES_REQUIRED state_keys
    ENVIRONMENT "ST_DATA_DIR=${state_dir}/keys" PASS_REGULAR_EXPRESSION "\\[state\\] Loaded.*\\[state\\] Saved")
# F2 writes both into the save slot's ring of three, F4 loads the newest's state or falls back to its quick save
# (another build's, missing, damaged, earlier), per member (cmake/quick_state_pair.cmake)
st_disc_test(quick_state_pair
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DTOOL=$<TARGET_FILE:st_state_tool>
        -DDIR=${CMAKE_BINARY_DIR}/test_quick_pair -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/quick_state_pair.cmake)
# quick saves: the save image loaded (not the exact state beside it) puts back the area and place
st_disc_test(quick_image
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${state_dir} -DDISC=${ST_TEST_DISC}
        -P ${CMAKE_SOURCE_DIR}/cmake/quick_round_trip.cmake)
# the save slots (docs/SAVE_STATES.md): --save-slot chooses one, the settings file remembers it (current_slot; an older
# file's save_slot leaves it), F2 / F4 use its folder; F6 does nothing
st_disc_test(save_slots
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_save_slots
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/save_slots.cmake)
# the F1 menu's Report a Problem (cmake/report_check.cmake, docs/PROBLEM_REPORTS.md): the zip's files, the picture,
# the quick save taken for it and the slot's saves, the log from memory, from the output's file and from the launcher's zeptar.log, the issue link, and no
# user name or home folder anywhere in them
if(ST_SDL3)
    st_disc_test(report_zip
        COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_report
            -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/report_check.cmake)
endif()
# the Load and Save screens (cmake/save_screens.cmake, docs/SAVE_STATES.md "Save screens"): the take-over of the card
# screen, a manual save equal byte for byte to the card's at the same moment, its load, quick loads, delete, rename
st_disc_test(save_screens
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_save_screens
        -DDISC=${ST_TEST_DISC} -DKBM=${CMAKE_SOURCE_DIR}/tools/kbm -P ${CMAKE_SOURCE_DIR}/cmake/save_screens.cmake)
# backing out of each save screen with each input while the menus hold the game (cmake/save_screens_back.cmake)
st_disc_test(save_screens_back
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_save_screens_back
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/save_screens_back.cmake)
# the title's NEW GAME and CONTINUE through the slot picker, back to the title's menu (cmake/save_screens_title.cmake)
st_disc_test(save_screens_title
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_save_screens_title
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/save_screens_title.cmake)
# a held controller press acts once: the screen or question it opens waits for the next (cmake/save_screens_held.cmake)
st_disc_test(save_screens_held
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_save_screens_held
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/save_screens_held.cmake)
# versus mode's LOAD and SAVE with the save slots' saves (cmake/versus_saves.cmake)
st_disc_test(versus_saves
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_versus_saves
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/versus_saves.cmake)
# its computer opponent and the setup page's additions (cmake/versus_cpu.cmake, docs/VERSUS.md)
st_disc_test(versus_cpu
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_versus_cpu
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/versus_cpu.cmake)
# its menus with the mouse and with Instant Menus (cmake/versus_mouse.cmake, docs/CONTROLS.md "Versus mode")
st_disc_test(versus_mouse
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_versus_mouse
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/versus_mouse.cmake)
# its rules: the round's time, the music, the damage, the 2D controls (cmake/versus_rules.cmake, docs/VERSUS.md)
st_disc_test(versus_rules
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_versus_rules
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/versus_rules.cmake)
# its item select after a fight, whose music leaves the drive in another mode (cmake/versus_items.cmake)
st_disc_test(versus_items
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_versus_items
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/versus_items.cmake)
# its keys: a fight's own bindings, the menus' in the pause menu (cmake/versus_keys.cmake, docs/CONTROLS.md "Versus mode")
st_disc_test(versus_keys
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDIR=${CMAKE_BINARY_DIR}/test_versus_keys
        -DDISC=${ST_TEST_DISC} -P ${CMAKE_SOURCE_DIR}/cmake/versus_keys.cmake)
# versus mode's fight, two computers' (docs/VERSUS.md "The picture"): only the setup page's first picture is over
st_disc_test(render_compare_vs_fight COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --render-settings none
    --start vs --versus-demo 3 --versus-opponent 3 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/versus_fight.txt
    --max-vblanks 1500 --render-compare ${CMAKE_BINARY_DIR}/test_render/compare_vs_fight)
set_tests_properties(render_compare_vs_fight PROPERTIES PASS_REGULAR_EXPRESSION
    "[0-9][0-9][0-9] pictures, 1 over the limit")
# and between the ticks, wide: interpolated, the camera's records whole
st_disc_test(versus_highfps COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --render-settings none
    --start vs --versus-demo 3 --versus-opponent 3 --kbm-events ${CMAKE_SOURCE_DIR}/tools/kbm/versus_fight.txt
    --max-vblanks 1200 --renderer native --ps1-look --aspect 16:9 --display-hz 144)
set_tests_properties(versus_highfps PROPERTIES PASS_REGULAR_EXPRESSION
    "[0-9][0-9][0-9][0-9] interpolated.*checked [0-9]+ records .0 differ. and [0-9]+ parts .0 differ.")
# a shop's warp back (player_warp_back): a new character has no Cunes, so the buy shop's keeper
# sends it away after her XA line, the potion shops after theirs. The XA leaves the drive in
# whole-sector mode (xa_stop_stream) and the area load back reads through the request ring:
# it hung there (a black screen) while the port's CdGetSector did not read the drive's FIFO.
foreach(area 44 45 46)
    st_disc_test(shop_warp_back_${area} COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle
        --skip-frontend --teleport ${area} --frames 300 --max-vblanks 4000)
    set_tests_properties(shop_warp_back_${area} PROPERTIES PASS_REGULAR_EXPRESSION
        "Teleported: area ${area}.*FDAT_002\\.BIN \\(area 0\\).*reached 300 main-loop frames")
endforeach()
if(ST_STATE_COMPARE)
    # the reported way in: the tablet in area 5 (Hidden Region) to area 44 and back, by the
    # schedule s_tablet (tools/state-compare; its pokes in the port's layout: poke_map.py)
    st_disc_test(tablet_warp COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --start st
        --input ${CMAKE_SOURCE_DIR}/tools/state-compare/scripts/s_tablet.txt --input-sync 1528
        --poke "1700:viewer:0:628:5,1700:viewer:0:629:67,1700:viewer:0:630:63,1700:viewer:0:631:62,1700:viewer:0:632:167,1700:viewer:0:633:6,1700:viewer:0:634:192,1700:viewer:0:635:9,1700:viewer:0:636:67,1700:viewer:0:637:0,1700:viewer:0:638:0,1700:viewer:0:639:12,1701:viewer:0:43:1"
        --frames 400 --max-vblanks 8000)
    set_tests_properties(tablet_warp PROPERTIES PASS_REGULAR_EXPRESSION
        "FDAT_442\\.BIN \\(area 44\\).*FDAT_052\\.BIN \\(area 5\\).*reached 400 main-loop frames")
    # the message dim (docs/M2_2D.md): an inscription in area 4 examined and closed (the save point warp puts the
    # player in front of it); in modern the native renderer dims the screen behind its text card (about 127 pictures),
    # in the PS1 look it does not (retail)
    set(message_dim_run --disc ${ST_TEST_DISC} --headless --no-audio --start st --renderer native
        --input ${CMAKE_SOURCE_DIR}/tools/state_tests/message_dim.txt --input-sync 1528
        --poke "1700:viewer:0:628:4,1700:viewer:0:629:61,1700:viewer:0:630:63,1700:viewer:0:631:75,1700:viewer:0:632:60,1700:viewer:0:633:3,1700:viewer:0:634:192,1700:viewer:0:635:9,1700:viewer:0:636:60,1700:viewer:0:637:15,1700:viewer:0:638:178,1700:viewer:0:639:3,1701:viewer:0:43:1"
        --max-vblanks 3600)
    st_disc_test(message_dim_modern COMMAND zeptar ${message_dim_run})
    set_tests_properties(message_dim_modern PROPERTIES PASS_REGULAR_EXPRESSION
        "FDAT_042\\.BIN \\(area 4\\).*message dim: 1[0-9][0-9] pictures")
    st_disc_test(message_dim_ps1_look COMMAND zeptar ${message_dim_run} --ps1-look)
    set_tests_properties(message_dim_ps1_look PROPERTIES
        PASS_REGULAR_EXPRESSION "FDAT_042\\.BIN \\(area 4\\).*pictures: [0-9]+ presented"
        FAIL_REGULAR_EXPRESSION "message dim:")
    # no blackout between areas (docs/GAMEPLAY.md): the walk of s_area over the seamless boundary into area 4; with
    # skip_area_blackout on the world shows through the entry fade's 2 seconds of black once the load is done, with it
    # off the pictures stay black until the area's title (cmake/area_blackout_check.cmake)
    st_disc_test(area_blackout COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:zeptar> -DDISC=${ST_TEST_DISC}
        -DDIR=${CMAKE_BINARY_DIR}/test_area_blackout -DINPUT=${CMAKE_SOURCE_DIR}/tools/state-compare/scripts/s_area.txt
        -P ${CMAKE_SOURCE_DIR}/cmake/area_blackout_check.cmake)
    # with the input replay (its state is in the comparison build's states): the menu open
    # (SELECT), then moved in after the state was saved
    st_state_test(menu 1000 1500
        "--start;st;--input;${CMAKE_SOURCE_DIR}/tools/state_tests/menu_select.txt;--input-sync;1528")
    # an in-game state loaded in the pause menu and on the memory card screen (LOAD DATA, no card);
    # a state saved and loaded on the card screen
    set(card_input "--input;${CMAKE_SOURCE_DIR}/tools/state_tests/menu_card.txt;--input-sync;1528")
    st_state_test(from_menu 2000 2500 "--start;st" 1400
        "--start;st;--input;${CMAKE_SOURCE_DIR}/tools/state_tests/menu_select.txt;--input-sync;1528")
    st_state_test(from_card 2000 2500 "--start;st" 1700 "--start;st;${card_input}")
    st_state_test(card 1700 2200 "--start;st;${card_input}")
    # mouse look in a replay: an --input script's `look` lines (docs/CONTROLS.md)
    st_disc_test(kbm_input_look COMMAND zeptar --disc ${ST_TEST_DISC} --headless --no-audio --renderer oracle --skip-frontend
        --input ${CMAKE_SOURCE_DIR}/tools/kbm/look_input.txt --input-sync 300000 --kbm-log --frames 150
        --max-vblanks 20000)
    set_tests_properties(kbm_input_look PROPERTIES PASS_REGULAR_EXPRESSION
        "4 mouse looks.*look yaw 2972 pitch 0 [^
]*mouse -100 0.*look yaw 2972 pitch 40 [^
]*mouse 0 40.*held 0010.*mouse 50 -10")
endif()

# The sanitizer presets: a report does not end a test's run (the decomp's findings pending its pin,
# tools/sanitizers/known.txt, would end the runs that reach them); the reports are in the logs, and
# the sanitizer tour (docs/SANITIZERS.md) is what fails on a new one.
if(ST_SANITIZE)
    get_property(st_tests DIRECTORY PROPERTY TESTS)
    # (UBSan's suppressions named here too: on Windows its runtime DLL does not see the program's defaults;
    # appended: a test's own environment, the Vulkan tests' device and validation layers, is kept)
    set_property(TEST ${st_tests} APPEND PROPERTY ENVIRONMENT
        "ASAN_OPTIONS=halt_on_error=0" "UBSAN_OPTIONS=halt_on_error=0:print_stacktrace=1:suppressions=\"${CMAKE_SOURCE_DIR}/tools/sanitizers/ubsan.supp\"")
    # (these measure the game against the clock, and this build is about three times slower)
    foreach(timed cap_30 slow_picture cap_30_ps1)
        if(TEST ${timed})
            set_tests_properties(${timed} PROPERTIES DISABLED ON)
        endif()
    endforeach()
endif()
