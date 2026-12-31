# Japanese Controls in a settings file (docs/CONTROLS.md section 1; port/platform/controls.c): what is saved is what is read.
#   on:      turned on in play: A and B change places on their actions, a button the player chose stays, both are saved
#   kept:    the next run reads them as they are, and turns nothing over again
#   off:     turned off: every button is back where it was
#   by_hand: the setting alone changed in the file: the buttons follow it as it is read
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P japanese_controls.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "japanese_controls: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)

function(play step)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --renderer oracle
        --render-settings ${DIR}/settings.ini --max-vblanks 340 ${ARGN}
        RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
    file(WRITE ${DIR}/${step}.log "${out}")
    if(NOT r EQUAL 2)
        message(FATAL_ERROR "japanese_controls (${step}): exit ${r} (${DIR}/${step}.log)")
    endif()
    string(REGEX MATCHALL "japanese controls [01]" turned "${out}")
    set(turned "${turned}" PARENT_SCOPE)
    file(READ ${DIR}/settings.ini saved)
    set(saved "${saved}" PARENT_SCOPE)
endfunction()

function(expect step)
    foreach(line ${ARGN})
        if(NOT saved MATCHES "\n${line}\n")
            message(FATAL_ERROR "japanese_controls (${step}): no line \"${line}\" in ${DIR}/settings.ini")
        endif()
    endforeach()
endfunction()

file(WRITE ${DIR}/settings.ini "settings_version = 2\ncontroller_layout = souls\n[controls]\nversion = 2\nlayout = souls\nswap_left = T, Pad a\ninteract = E, Pad x\n")
play(on --ui-set 300:japanese_controls=1)
expect(on "japanese_controls = 1" "circle_confirms = 1" "confirm = [^\n]*, Pad b" "cancel = [^\n]*, Pad a" "quick_use = Q, Pad a"
    "interact = E, Pad x" "swap_left = T, Pad a")
play(kept)
if(NOT turned STREQUAL "")
    message(FATAL_ERROR "japanese_controls (kept): the saved buttons were turned over: ${turned}")
endif()
play(off --ui-set 300:japanese_controls=0)
expect(off "japanese_controls = 0" "circle_confirms = 0" "confirm = [^\n]*, Pad a" "cancel = [^\n]*, Pad b" "quick_use = Q, Pad b"
    "interact = E, Pad x")
string(REPLACE "japanese_controls = 0" "japanese_controls = 1" saved "${saved}")
file(WRITE ${DIR}/settings.ini "${saved}")
play(by_hand)
if(NOT turned STREQUAL "japanese controls 1")
    message(FATAL_ERROR "japanese_controls (by_hand): the buttons did not follow the setting: ${turned}")
endif()
message(STATUS "japanese_controls: ok")
