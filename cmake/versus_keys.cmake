# Versus mode's keys (docs/CONTROLS.md "Versus mode"; port/platform/controls.c): a match of two computers that stand still, whose
# round of 10 seconds ends on time but for the pauses.
#   rebound:  player 1's Pause on P: P stops the round, Tab does not
#   menus:    the pause menu goes on with the menus' Back (Backspace, Escape); Space, held to face the opponent as the round
#             stops, does not choose there
#   second:   player 2's Pause (Right Ctrl) stops it too, and goes on; and where player 2 is a player, with a pad apart (two)
#   lines:    CONTROLS, between the pause menu's CONTINUE and EXIT, opens the window; Right turns its page
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P versus_keys.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "versus_keys: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)
file(READ ${CMAKE_CURRENT_LIST_DIR}/../tools/kbm/versus_fight.txt start)

# the vblank the round ends at, with the events added
function(ends step events)
    file(WRITE ${DIR}/${step}.txt "${start}\n${events}")
    file(WRITE ${DIR}/${step}.ini "settings_version = 2\nversus_opponent = 1\n[controls]\nversion = 2\nversus_1p_pause = P\n")
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --renderer oracle --render-settings ${DIR}/${step}.ini
        --start vs --versus-demo 1 --versus-opponent 1 --versus-idle --versus-time 10 --max-vblanks 2200 --kbm-events ${DIR}/${step}.txt ${ARGN}
        RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
    file(WRITE ${DIR}/${step}.log "${out}")
    if(NOT r EQUAL 2 OR NOT out MATCHES "\\[versus\\] vblank ([0-9]+):")
        message(FATAL_ERROR "versus_keys (${step}): exit ${r}, or no round ended (${DIR}/${step}.log)")
    endif()
    set(at ${CMAKE_MATCH_1} PARENT_SCOPE)
endfunction()

# the round ends `low` to `high` vblanks after the one nobody stopped
function(later step low high)
    math(EXPR d "${at} - ${none}")
    message(STATUS "versus_keys (${step}): ${d} vblanks later")
    if(d LESS low OR d GREATER high)
        message(FATAL_ERROR "versus_keys (${step}): the round ended ${d} vblanks later, not ${low} to ${high}")
    endif()
endfunction()

ends(none "")
set(none ${at})
ends(tab "1000 key down Tab\n1006 key up Tab\n")
later(tab 0 0)
ends(back "1000 key down P\n1006 key up P\n1200 key down Backspace\n1206 key up Backspace\n")
later(back 195 215)
ends(held "980 key down Space\n1000 key down P\n1006 key up P\n1100 key up Space\n1200 key down Escape\n1206 key up Escape\n")
later(held 195 215)
ends(second "1000 key down Right Ctrl\n1006 key up Right Ctrl\n1200 key down Right Ctrl\n1206 key up Right Ctrl\n")
later(second 195 215)
ends(two "1000 key down Right Ctrl\n1006 key up Right Ctrl\n1200 key down Right Ctrl\n1206 key up Right Ctrl\n"
    --ui-set 900:versus_opponent=0)
later(two 195 215)
# the pause menu's lines: Down, CONTROLS, closed again; Up, CONTINUE
ends(lines "1000 key down P\n1006 key up P\n1040 key down S\n1046 key up S\n1080 key down E\n1086 key up E\n1100 key down D\n1106 key up D\n1120 key down Escape\n1126 key up Escape\n1160 key down W\n1166 key up W\n1200 key down E\n1206 key up E\n")
later(lines 195 215)
file(READ ${DIR}/lines.log log)
string(REGEX MATCHALL "controls window [a-z]+" window "${log}")
if(NOT window STREQUAL "controls window opens;controls window turns;controls window closes")
    message(FATAL_ERROR "versus_keys (lines): the controls window: ${window} (${DIR}/lines.log)")
endif()
message(STATUS "versus_keys: ok")
