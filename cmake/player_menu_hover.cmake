# The sidebar lights up under the pointer (docs/F1_MENU.md, "The mouse"): the same picture of the menu with the pointer
# away from everything, on Audio and on Display (shown now). Audio's differs, Display's does not (it stays as it is).
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P player_menu_hover.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "player_menu_hover: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)
foreach(at "away:1100 400" "audio:130 211" "display:130 149")
    string(REGEX MATCH "^([a-z]+):(.*)$" _ "${at}")
    set(name ${CMAKE_MATCH_1})
    set(place "${CMAKE_MATCH_2}")
    file(MAKE_DIRECTORY ${DIR}/${name})
    file(WRITE ${DIR}/${name}/events.txt "440 move ${place}\n")
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 520
            --renderer native --window 1280x720 --render-settings none --ui-open display
            --kbm-events ${DIR}/${name}/events.txt --ui-shot display@480 --ui-shot-dir ${DIR}/${name}
        OUTPUT_VARIABLE log ERROR_VARIABLE log)
    file(WRITE ${DIR}/${name}/run.log "${log}")
    if(log MATCHES "RmlUi:" OR NOT EXISTS ${DIR}/${name}/ui_display_000480.png)
        message(FATAL_ERROR "player_menu_hover: no picture, or RmlUi complained (${DIR}/${name}/run.log)")
    endif()
    file(SHA256 ${DIR}/${name}/ui_display_000480.png ${name})
endforeach()
if(audio STREQUAL away)
    message(FATAL_ERROR "player_menu_hover: the pointer on Audio changes nothing (${DIR})")
endif()
if(NOT display STREQUAL away)
    message(FATAL_ERROR "player_menu_hover: the pointer changes the section shown now (${DIR})")
endif()
message("player_menu_hover: a section lights up under the pointer, the one shown stays as it is")
