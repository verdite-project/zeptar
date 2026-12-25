# The Run Button (docs/GAMEPLAY.md, game/st_run.c) with tools/kbm/run_button.txt: W held, walk, run past an empty gauge, walk,
# run with a shield raised, stand with Run held; a hit of the same strength walking and at a run.
#
#   cmake -DEXE=zeptar -DDISC=... -DDIR=out -DEVENTS=... -P run_button_check.cmake
foreach(v EXE DISC DIR EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "run_button_check: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data) # no settings file of the user's

foreach(on 0 1)
    set(log ${DIR}/run_${on}.log)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --renderer oracle --skip-frontend
        --max-vblanks 1200 --auto-key-test 250:equip:16:163 --cheat-test 380:hit:3:0,480:hit:3:0 --run-button ${on}
        --kbm-events ${EVENTS} --kbm-log OUTPUT_FILE ${log} ERROR_FILE ${log} RESULT_VARIABLE r)
    # exit 2: --max-vblanks reached, the end of the run
    if(NOT r EQUAL 2)
        message(FATAL_ERROR "run_button ${on}: exited ${r}: ${log}")
    endif()
    file(READ ${log} text_${on})
    string(REGEX MATCHALL "(before|after) the hit: [^\n]* hp [0-9]+/" hits "${text_${on}}")
    list(TRANSFORM hits REPLACE ".* hp ([0-9]+)/" "\\1")
    list(GET hits 0 a)
    list(GET hits 1 b)
    list(GET hits 2 c)
    list(GET hits 3 d)
    math(EXPR walk_${on} "${a} - ${b}")
    math(EXPR run_${on} "${c} - ${d}")
endforeach()

function(expect what regex)
    if(NOT text_1 MATCHES "${regex}")
        message(FATAL_ERROR "run_button: ${what}: ${DIR}/run_1.log")
    endif()
endfunction()
if(text_0 MATCHES "\\[run\\]" OR NOT walk_0 EQUAL run_0)
    message(FATAL_ERROR "run_button 0: something ran: ${DIR}/run_0.log")
endif()
if(NOT walk_1 EQUAL walk_0 OR NOT run_1 GREATER walk_1)
    message(FATAL_ERROR "run_button: a hit takes ${walk_0} without it, ${walk_1} walking, ${run_1} at a run: ${DIR}/run_1.log")
endif()
expect("the slower walk" "vblank 39[0-9] walking speed 153 top 153 gauges 5120 ")
expect("the run, its gauge empty" "vblank 47[0-9] running speed 257 top 257 gauges 0 0 wait 40 guard 1024")
expect("the wait after it" "vblank 5[0-9][0-9] walking speed 153 top 153 gauges 0 0 wait 2[0-9] ")
expect("the gauge full again" "vblank 69[0-9] walking speed 153 top 153 gauges [45][0-9][0-9][0-9] ")
expect("a walk behind the shield" "vblank 7[5-7][0-9] walking speed 153 ")
expect("nothing standing still" "vblank 110[0-9] walking speed 0 top 153 gauges 5120 0 wait 0 guard 4096")
if(text_1 MATCHES "vblank (4[5-9]|5[0-9]|6[0-9])[0-9] hands busy")
    message(FATAL_ERROR "run_button: the attack pressed at a run was struck: ${DIR}/run_1.log")
endif()
message(STATUS "run button: as expected (a hit: ${walk_1} walking, ${run_1} at a run)")
