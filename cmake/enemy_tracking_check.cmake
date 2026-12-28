# Enemy Tracking (docs/GAMEPLAY.md): the same fight (--duel-test, the game's own creature) with it off and on Auto. Against a
# player who turns with the pad's buttons nothing may change; against one with a mouse the creature has him behind it for less time.
#
#   cmake -DEXE=zeptar -DDISC=... -DAREA=30 -DTYPE=0 -P enemy_tracking_check.cmake
foreach(v EXE DISC AREA TYPE)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "enemy_tracking_check: ${v} is not set")
    endif()
endforeach()

function(fight style tracking outvar)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --render-settings none --skip-frontend --renderer oracle
        --invincible --rand-seed 1 --max-vblanks 4000 --teleport ${AREA} --duel-test ${AREA}:${TYPE}:${style}:300
        --enemy-tracking ${tracking} OUTPUT_VARIABLE log ERROR_VARIABLE log RESULT_VARIABLE r)
    if(NOT r EQUAL 0 OR NOT log MATCHES "\\[duel\\] (area [^\n]*)")
        message(FATAL_ERROR "the fight ${style}, ${tracking}, exited ${r}:\n${log}")
    endif()
    message("${style}, ${tracking}: ${CMAKE_MATCH_1}")
    set(${outvar} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

function(behind fight outvar)
    string(REGEX MATCH " behind ([0-9]+)" m "${fight}")
    set(${outvar} ${CMAKE_MATCH_1} PARENT_SCOPE)
endfunction()

fight(circle_pad off pad_off)
fight(circle_pad auto pad_auto)
if(NOT pad_off STREQUAL pad_auto)
    message(FATAL_ERROR "enemy_tracking: Auto changed a fight with the pad")
endif()
fight(circle_mouse off mouse_off)
fight(circle_mouse auto mouse_auto)
behind("${mouse_off}" off)
behind("${mouse_auto}" auto)
math(EXPR most "${off} * 3 / 4")
if(NOT auto LESS most)
    message(FATAL_ERROR "enemy_tracking: behind it ${auto} ticks on Auto, ${off} off")
endif()
