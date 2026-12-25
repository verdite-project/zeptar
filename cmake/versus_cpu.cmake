# Versus mode's additions (docs/VERSUS.md; game/units/vs/vs_menu.c, vs_cpu.c, vs_saves.c):
#   line:   the opponent's line, up from START BATTLE, changed right and with the second controller's keys; remembered
#           in the settings file
#   pads:   player 2's keys load player 1's save; 2P's SAVE does not write the save lent to it
#   fight:  the computer against the computer (--versus-demo): matches with teams drawn by lot, to their results; twice
#           the same
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P versus_cpu.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "versus_cpu: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(common --disc ${DISC} --headless --no-audio --renderer oracle --saves)

function(want text step)
    foreach(w ${ARGN})
        string(FIND "${text}" "${w}" at)
        if(at LESS 0)
            message(FATAL_ERROR "versus_cpu (${step}): '${w}' is not in the log (${DIR}/${step}.log)")
        endif()
    endforeach()
endfunction()

# presses (VBLANK KEY pairs) held 6 vblanks, as --kbm-events lines in ${DIR}/${step}.txt
function(presses step)
    set(text "")
    set(list ${ARGN})
    while(list)
        list(POP_FRONT list at key)
        math(EXPR up "${at} + 6")
        string(APPEND text "${at} key down ${key}\n${up} key up ${key}\n")
    endwhile()
    file(WRITE ${DIR}/${step}.txt "${text}")
endfunction()

function(run step expect)
    set(ENV{ST_DATA_DIR} ${DIR}/data)
    execute_process(COMMAND ${EXE} ${common} --kbm-events ${DIR}/${step}.txt ${ARGN}
            RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
    file(WRITE ${DIR}/${step}.log "${out}")
    if(NOT r EQUAL ${expect})
        message(FATAL_ERROR "versus_cpu (${step}): exit ${r} (${DIR}/${step}.log)")
    endif()
    set(log "${out}" PARENT_SCOPE)
endfunction()

# up to the opponent's line; right: hard; right: a second player; the arrow's right: easy; out
presses(line 300 W 340 D 380 D 420 Right 460 Backspace 500 A 540 E)
file(WRITE ${DIR}/settings.ini "settings_version = 2\n")
run(line 0 --start vs --until-program title --max-vblanks 1500 --render-settings ${DIR}/settings.ini)
want("${log}" line "[versus] opponent 3" "[versus] opponent 0" "[versus] opponent 1")
file(READ ${DIR}/settings.ini settings)
want("${settings}" line "versus_opponent = 1" "# versus mode's opponent")

# a save (area 1's save point), then 1P LOAD/SAVE with the arrows and Space; 2P's, SAVE (nothing of its own)
file(WRITE ${DIR}/seed.txt "480 key down E\n484 key up E\n")
run(seed 2 --skip-frontend --teleport 1:1 --saves-pick 540:new --render-settings none --max-vblanks 900)
file(GLOB_RECURSE before ${DIR}/data/saves/*.stsave)
presses(pads 300 Down 340 Space 400 Space 580 S 620 E 680 S 720 E 820 E 900 Backspace 1000 Escape 1050 A 1090 E)
run(pads 0 --start vs --until-program title --saves-pick 460:s1 --render-settings none --max-vblanks 1800)
want("${log}" pads "versus: player 1 loaded")
string(FIND "${log}" "save written" at)
file(GLOB_RECURSE after ${DIR}/data/saves/*.stsave)
if(NOT at EQUAL -1 OR NOT before STREQUAL after)
    message(FATAL_ERROR "versus_cpu (pads): the save lent to player 2 was written")
endif()

set(keys "")
foreach(at RANGE 300 5000 40)
    list(APPEND keys ${at} E)
endforeach()
presses(fight ${keys})
foreach(n 1 2)
    run(fight 2 --start vs --versus-demo 3 --versus-opponent 2 --render-settings none --max-vblanks 5000)
    string(REGEX MATCHALL "\\[versus\\] vblank [^\n]*" rounds${n} "${log}")
endforeach()
list(LENGTH rounds1 count)
if(count LESS 2 OR NOT rounds1 MATCHES "wins")
    message(FATAL_ERROR "versus_cpu (fight): ${count} rounds decided (${DIR}/fight.log)")
endif()
if(NOT rounds1 STREQUAL rounds2)
    message(FATAL_ERROR "versus_cpu (fight): two runs differ:\n${rounds1}\n${rounds2}")
endif()
message(STATUS "versus_cpu: ok, ${count} rounds")
