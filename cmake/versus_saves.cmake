# Versus mode's saves (game/units/vs/vs_saves.c, port/platform/saves.c; docs/FRONTEND_AND_MOVIES.md "The title's VS
# MODE"): the card screen's LOAD and SAVE with the port's Load screen, from the saves of a seed run.
#   nothing: SAVE with nothing loaded: the game's message, which a press ends (it waits with vblanks passing)
#   manual:  LOAD, back out (the choice again), LOAD s0001, SAVE: written over s0001
#   quick:   player 2 LOADs the quick save, SAVE: a new manual save s0002 beside it, the quick save left alone
#   leave:   out of versus mode: TITLE.EXE
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P versus_saves.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "versus_saves: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(common --disc ${DISC} --headless --no-audio --renderer oracle --render-settings none --saves)

function(want text step)
    foreach(w ${ARGN})
        string(FIND "${text}" "${w}" at)
        if(at LESS 0)
            message(FATAL_ERROR "versus_saves (${step}): '${w}' is not in the log (${DIR}/${step}.log)")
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
        message(FATAL_ERROR "versus_saves (${step}): exit ${r} (${DIR}/${step}.log)")
    endif()
    set(log "${out}" PARENT_SCOPE)
endfunction()

# the seed: slot 1 with a manual save (area 1's save point, Save as new) and a quick save (F2)
file(WRITE ${DIR}/seed.txt "480 key down E\n484 key up E\n")
run(seed 2 --skip-frontend --teleport 1:1 --press 800:F2 --saves-pick 540:new --max-vblanks 900)
want("${log}" seed "/saves/slot01/saves/s0001.stsave (area 1)" "[quick] saved:")
set(slot ${DIR}/data/saves/slot01)
file(SHA256 ${slot}/quick/q0.stquick quick_before)

# 1P LOAD/SAVE (one row down), SAVE: the message; a press; back out; out of versus mode (END VS MODE? YES)
presses(nothing 300 S 340 E 400 S 440 E 560 E 640 Backspace 740 Backspace 790 A 830 E)
run(nothing 0 --start vs --until-program title --max-vblanks 1500)

# player 1: LOAD, back, LOAD, s0001; then SAVE; and leave
presses(manual 300 S 340 E 400 E 540 E 720 E 780 S 820 E 960 Backspace 1010 A 1050 E)
run(manual 0 --start vs --until-program title --saves-pick 460:back,600:s1 --max-vblanks 1800)
want("${log}" manual "[saves] back" "versus: player 1 loaded" "player 1's save written" "slot01/saves/s0001.stsave")
if(EXISTS ${slot}/saves/s0002.stsave)
    message(FATAL_ERROR "versus_saves (manual): a second save was made")
endif()

# player 2 (two rows down): LOAD the quick save, SAVE
presses(quick 300 S 330 S 370 E 430 E 620 E 680 Down 720 E 860 Backspace 910 A 950 E)
run(quick 0 --start vs --until-program title --saves-pick 500:quick --max-vblanks 1800)
want("${log}" quick "versus: player 2 loaded" "player 2's save written" "slot01/saves/s0002.stsave")
file(SHA256 ${slot}/quick/q0.stquick quick_after)
if(NOT quick_before STREQUAL quick_after)
    message(FATAL_ERROR "versus_saves (quick): the quick save was changed")
endif()
foreach(ext stsave stthumb)
    if(NOT EXISTS ${slot}/saves/s0002.${ext} AND (ext STREQUAL "stsave" OR EXISTS ${slot}/quick/q0.${ext}))
        message(FATAL_ERROR "versus_saves (quick): no s0002.${ext}")
    endif()
endforeach()
message(STATUS "versus_saves: ok")
