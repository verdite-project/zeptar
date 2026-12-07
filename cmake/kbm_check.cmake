# The keyboard and mouse, headless (docs/CONTROLS.md, "Tests"): synthetic SDL events (tools/kbm/kbm_events.txt,
# pushed into SDL's queue at their vblanks by --kbm-events) from area 0's start, then the game's view and position
# as player_update_look leaves them (--kbm-log) must be exactly these; a second run must give the same log
# (deterministic); and with the native renderer at a simulated 240 Hz display the mouse lead turns the picture at
# the vblank the mouse moved, before the game's tick takes the turn, and lands on the tick's camera.
#
#   cmake -DEXE=shadowtower -DDISC=... -DDIR=out -DEVENTS=tools/kbm/kbm_events.txt -P kbm_check.cmake
foreach(v EXE DISC DIR EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "kbm_check: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(common --disc ${DISC} --headless --no-audio --renderer oracle --skip-frontend --frames 150 --max-vblanks 20000
    --kbm-events ${EVENTS})

function(kbm_lines log out)
    file(STRINGS ${log} lines REGEX "^\\[kbm\\]")
    set(${out} "${lines}" PARENT_SCOPE)
endfunction()

foreach(n 1 2)
    execute_process(COMMAND ${EXE} ${common} --kbm-log OUTPUT_FILE ${DIR}/kbm_${n}.log ERROR_FILE ${DIR}/kbm_${n}.log
        RESULT_VARIABLE r)
    if(NOT r EQUAL 0)
        message(FATAL_ERROR "run ${n} exited ${r}: ${DIR}/kbm_${n}.log")
    endif()
    kbm_lines(${DIR}/kbm_${n}.log lines_${n})
endforeach()
if(NOT lines_1 STREQUAL lines_2)
    message(FATAL_ERROR "two runs of the same events differ: ${DIR}/kbm_1.log ${DIR}/kbm_2.log")
endif()
list(LENGTH lines_1 count)
if(count LESS 100)
    message(FATAL_ERROR "only ${count} [kbm] lines: ${DIR}/kbm_1.log")
endif()

# each: a line that must be in the log (vblank, the view's yaw and pitch, the position, the buttons, the mouse's turn)
set(expect
    # standing at the start, facing yaw 3072
    "vblank 299 look yaw 3072 pitch 0 pos 262144 267712 258048 held 0000 mouse 0 0"
    # W (300..360): UP held, walking towards +x
    "vblank 302 look yaw 3072 pitch 0 pos 262144 267712 258048 held 0010 mouse 0 0"
    "vblank 359 look yaw 3072 pitch 0 pos 265504 267712 258048 held 0010 mouse 0 0"
    # the mouse 100 counts right at 400: 170 of 170.67 units off the yaw at the next tick (the rest carried)
    "vblank 401 look yaw 2902 pitch 0 pos 266368 268340 258048 held 0000 mouse -170 0"
    # 50 counts up at 420: the pitch 85 units up
    "vblank 422 look yaw 2902 pitch -85 pos 266368 268224 258048 held 0000 mouse 0 -85"
    # Q (440..470): LEFT held, the game's own turn (eased: 10, 20, 30, 40 a tick)
    "vblank 443 look yaw 2912 pitch -85 pos 266368 268224 258048 held 0080 mouse 0 0"
    "vblank 470 look yaw 3242 pitch -85 pos 266368 268224 258048 held 0080 mouse 0 0"
    # the left mouse button (500..504): the right hand, TRIANGLE
    "vblank 503 look yaw 3302 pitch -85 pos 266368 268224 258048 held 1000 mouse 0 0"
    # A (520..550): L1, a step left
    "vblank 524 look yaw 3302 pitch -85 pos 266368 268224 258048 held 0400 mouse 0 0"
    "vblank 551 look yaw 3302 pitch -85 pos 265874 267664 259389 held 0400 mouse 0 0"
)
foreach(e IN LISTS expect)
    string(FIND "${lines_1}" "${e}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "missing in ${DIR}/kbm_1.log: ${e}")
    endif()
endforeach()
# the carried fraction: 0.67 + 3 x 1.71 = 5.79 units over the three one-count moves (600, 603, 606): 5 taken
set(taken 0)
foreach(l IN LISTS lines_1)
    if(l MATCHES "vblank (60[0-9]|61[0-9]) look .* mouse (-?[0-9]+) 0$")
        math(EXPR taken "${taken} + ${CMAKE_MATCH_2}")
    endif()
endforeach()
if(NOT taken EQUAL -5)
    message(FATAL_ERROR "the one-count moves turned ${taken} units, not -5 (the fraction is carried)")
endif()

# the mouse lead: the picture's yaw (the picture log's 13th field) at vblank 400 (the mouse moved, the game has
# not taken it) is already the turned one, 90 + 170.67 x 360 / 4096 = 105.0 degrees; without the lead it is 90
foreach(lead 1 0)
    execute_process(COMMAND ${EXE} ${common} --renderer native --display-hz 240 --mouse-lead ${lead}
        --picture-log ${DIR}/kbm_pictures_${lead}.log OUTPUT_FILE ${DIR}/kbm_lead_${lead}.log
        ERROR_FILE ${DIR}/kbm_lead_${lead}.log RESULT_VARIABLE r)
    if(NOT r EQUAL 0)
        message(FATAL_ERROR "the lead ${lead} run exited ${r}: ${DIR}/kbm_lead_${lead}.log")
    endif()
    file(STRINGS ${DIR}/kbm_pictures_${lead}.log at400 REGEX "^400 ")
    list(GET at400 -1 last)
    string(REPLACE " " ";" f "${last}")
    list(GET f 12 yaw_${lead})
endforeach()
if(NOT yaw_1 MATCHES "^10[45]\\.9|^105\\.0" OR NOT yaw_0 MATCHES "^90\\.0")
    message(FATAL_ERROR "the picture's yaw at vblank 400: ${yaw_1} with the lead (want 105.0), ${yaw_0} without (90.0)")
endif()
message(STATUS "kbm: ${count} ticks, every expected line; the lead's picture at vblank 400: ${yaw_1} (without: ${yaw_0})")
