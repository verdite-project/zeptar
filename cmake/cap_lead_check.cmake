# The frame cap and the mouse lead (docs/M2_HIGHFPS.md, section 6; docs/CONTROLS.md, "Mouse look"): headless at
# real time (--realtime) with a frame cap of 240 and no vsync, the mouse turning steadily to the right (a move every
# vblank, tools/kbm/cap_lead_turn.txt). Every picture's yaw (the picture log's 13th field) must move on or stand,
# never step back. Until 12-13 a capped picture whose wait for its slot overran the vblank was drawn at t = 1, and
# at t = 1 the lead was dropped: that picture showed the game's camera, turned back by the mouse's waiting movement,
# and the next turned forward again (the owner's ghost pictures with a frame cap; never seen uncapped, where such
# a picture lasts a fraction of a millisecond). A timing test: the fault came in about one picture in 450.
#
# The same holds in the PS1 look (-DEXTRA=--ps1-look: its in-between pictures replay the GTE through the picture's
# camera, docs/M2_HIGHFPS.md section 10).
#
#   cmake -DEXE=zeptar -DDISC=... -DDIR=out -DEVENTS=tools/kbm/cap_lead_turn.txt [-DEXTRA=--ps1-look] -P cap_lead_check.cmake
foreach(v EXE DISC DIR EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "cap_lead_check: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --render-settings none --skip-frontend
    --renderer native --realtime --vsync 0 --frame-cap 240 --interpolate 1 --window 640x360
    --kbm-events ${EVENTS} --picture-log ${DIR}/cap_lead_pictures.log --max-vblanks 680 ${EXTRA}
    OUTPUT_FILE ${DIR}/cap_lead.log ERROR_FILE ${DIR}/cap_lead.log RESULT_VARIABLE r)
# (--max-vblanks ends the run with 2)
if(NOT r EQUAL 0 AND NOT r EQUAL 2)
    message(FATAL_ERROR "the run exited ${r}: ${DIR}/cap_lead.log")
endif()
file(STRINGS ${DIR}/cap_lead_pictures.log lines REGEX "^[0-9]")
set(count 0)
set(back 0)
set(held 0)
set(last "")
foreach(line IN LISTS lines)
    string(REPLACE " " ";" f "${line}")
    list(GET f 0 vblank)
    list(GET f 5 t)
    list(GET f 12 yaw)
    if(vblank LESS 310 OR vblank GREATER 650 OR yaw STREQUAL "-")
        set(last "")
        continue()
    endif()
    math(EXPR count "${count} + 1")
    if(t STREQUAL "1.00000")
        math(EXPR held "${held} + 1")
    endif()
    if(NOT last STREQUAL "")
        # the step in thousandths of a degree (the yaw wraps at 180: a step over 180 degrees is the wrap)
        math(EXPR step "0")
        string(REGEX REPLACE "^(-?)([0-9]+)\\.([0-9][0-9][0-9]).*" "\\1\\2\\3" a "${last}")
        string(REGEX REPLACE "^(-?)([0-9]+)\\.([0-9][0-9][0-9]).*" "\\1\\2\\3" b "${yaw}")
        math(EXPR step "${b} - ${a}")
        if(step LESS -180000)
            math(EXPR step "${step} + 360000")
        endif()
        # (a thousandth or two of a degree back is the slerp's rounding; the fault was 0.08 to 4 degrees)
        if(step LESS -20)
            math(EXPR back "${back} + 1")
            if(back LESS 6)
                message(STATUS "a step back: ${last} -> ${line}")
            endif()
        endif()
    endif()
    set(last "${yaw}")
endforeach()
if(count LESS 300)
    message(FATAL_ERROR "only ${count} pictures in the turn: ${DIR}/cap_lead_pictures.log")
endif()
if(back GREATER 0)
    message(FATAL_ERROR "${back} of ${count} capped pictures stepped back while the mouse turned steadily "
        "(${held} at t = 1): ${DIR}/cap_lead_pictures.log")
endif()
message(STATUS "cap_lead: ${count} capped pictures in the turn, none stepped back (${held} at t = 1)")
