# The HUD's fade when idle (docs/ON_SCREEN.md) with tools/kbm/hud_fade.txt: the runs' "[hud] vblank N: faded"
# and ": back" lines. Off: none. Hide: gone after the quiet start, not brought back by a walk or a run, back with the
# swing at 1300, gone again. An ailment, or HP at a quarter or less, keeps it in view. The PS1 look and the oracle: none.
#
#   cmake -DEXE=zeptar -DDISC=... -DDIR=out -DEVENTS=... -P hud_fade_check.cmake
foreach(v EXE DISC DIR EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "hud_fade_check: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data) # no settings file of the user's

# expects the lines' order, as `faded back faded`, in the run NAME with the options after it
function(run name want)
    set(log ${DIR}/${name}.log)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --teleport 12:1 --max-vblanks 2000
        --run-button 1 ${ARGN} OUTPUT_FILE ${log} ERROR_FILE ${log} RESULT_VARIABLE r)
    if(NOT r EQUAL 2) # (--max-vblanks reached)
        message(FATAL_ERROR "hud_fade ${name}: exited ${r}: ${log}")
    endif()
    file(READ ${log} text)
    string(REGEX MATCHALL "\\[hud\\] vblank [0-9]+: [a-z]+" lines "${text}")
    set(got "")
    foreach(line IN LISTS lines)
        string(REGEX REPLACE ".*: " "" word "${line}")
        string(APPEND got " ${word}")
        string(REGEX REPLACE ".*vblank ([0-9]+):.*" "\\1" at "${line}")
        if(word STREQUAL "back" AND (at LESS 1300 OR at GREATER 1320) AND name MATCHES "^swing")
            message(FATAL_ERROR "hud_fade ${name}: back at vblank ${at}, not with the swing: ${log}")
        endif()
    endforeach()
    string(STRIP "${got}" got)
    if(NOT got STREQUAL want)
        message(FATAL_ERROR "hud_fade ${name}: \"${got}\", not \"${want}\": ${log}")
    endif()
endfunction()

run(off "" --renderer native --kbm-events ${EVENTS})
run(swing_hide "faded back faded" --renderer native --hud-fade hide --kbm-events ${EVENTS})
run(swing_dim "faded back faded" --renderer native --hud-fade dim --kbm-events ${EVENTS})
run(ailment "faded back" --renderer native --hud-fade hide --status-test 1300:curse)
run(low_hp "faded back" --renderer native --hud-fade hide --cheat-test 1300:hp:100)
run(ps1_look "" --renderer native --ps1-look --hud-fade hide)
run(oracle "" --renderer oracle --hud-fade hide)
message(STATUS "hud fade: as expected")
