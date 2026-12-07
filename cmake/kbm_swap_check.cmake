# The swap keys, headless (docs/CONTROLS.md, "Tests"): from area 0's start, a LONG SWORD (3) put in the right
# reserve, a SMALL SHIELD (163) in the left hand and a BUCKLER (161) in its reserve (--auto-key-test equip steps),
# then the events of tools/kbm/swap_events.txt. --kbm-log prints the hands and reserves each time they change:
# each swap key must exchange its hand with the reserve through the game's own combination (CROSS, then the hand:
# PAD_COMBO_SWAP_*, player_swap_hand_items), G pressed just after an attack must wait for the swing and the
# combination window and then swap, and G in the main menu must do nothing.
#
#   cmake -DEXE=shadowtower -DDISC=... -DDIR=out -DEVENTS=tools/kbm/swap_events.txt -P kbm_swap_check.cmake
foreach(v EXE DISC DIR EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "kbm_swap_check: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data) # no settings file of the user's
set(log ${DIR}/kbm_swap.log)
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --renderer oracle --skip-frontend --max-vblanks 1000
    --kbm-events ${EVENTS} --kbm-log --auto-key-test 250:equip:4:3,250:equip:16:163,250:equip:17:161
    OUTPUT_FILE ${log} ERROR_FILE ${log} RESULT_VARIABLE r)
# exit 2: --max-vblanks reached, the end of the run
if(NOT r EQUAL 2)
    message(FATAL_ERROR "exited ${r}: ${log}")
endif()
file(STRINGS ${log} hands REGEX "^\\[kbm\\] vblank [0-9]+ hands ")
file(STRINGS ${log} pads REGEX "^\\[kbm\\] vblank [0-9]+ pad ")

# each change of the hands after the equip steps, in order: (vblank range) the hands after it
set(expect
    "290 299|right 0 reserve 3 left 163 reserve 161"   # the equip steps
    "301 310|right 3 reserve 0 left 163 reserve 161"   # G (300): the right hand swapped
    "361 370|right 0 reserve 3 left 163 reserve 161"   # the wheel up (360): swapped back
    "421 430|right 0 reserve 3 left 161 reserve 163"   # T (420): the left hand swapped
    "481 490|right 0 reserve 3 left 163 reserve 161"   # the wheel down (480): swapped back
    "560 640|right 3 reserve 0 left 163 reserve 161"   # G (546) during the attack (540): after the swing
    "901 910|right 0 reserve 3 left 163 reserve 161"   # G (900) back in play; nothing from G in the menu (760)
)
list(LENGTH hands n)
list(LENGTH expect want)
math(EXPR want "${want} + 1")
if(NOT n EQUAL want)
    message(FATAL_ERROR "${n} changes of the hands, not ${want} (the start, then each swap):\n${hands}\n(${log})")
endif()
set(i 1)
foreach(e IN LISTS expect)
    string(REPLACE "|" ";" e "${e}")
    list(GET e 0 range)
    list(GET e 1 text)
    string(REPLACE " " ";" range "${range}")
    list(GET range 0 from)
    list(GET range 1 to)
    list(GET hands ${i} line)
    if(NOT line MATCHES "vblank ([0-9]+) hands (.*)$")
        message(FATAL_ERROR "cannot read \"${line}\"")
    endif()
    if(CMAKE_MATCH_1 LESS from OR CMAKE_MATCH_1 GREATER to OR NOT CMAKE_MATCH_2 STREQUAL text)
        message(FATAL_ERROR "change ${i}: \"${line}\", want \"${text}\" at vblank ${from}..${to} (${log})")
    endif()
    math(EXPR i "${i} + 1")
endforeach()

# the swap after the attack: nothing pressed (no CROSS that would examine) until the swing and the window are over
foreach(p IN LISTS pads)
    if(p MATCHES "vblank (5[4-7][0-9]) pad 4000 play")
        if(CMAKE_MATCH_1 LESS 560)
            message(FATAL_ERROR "the swap did not wait for the attack: ${p} (${log})")
        endif()
    endif()
    # in the menu (705 .. 805) G presses nothing
    if(p MATCHES "vblank (7[0-9][0-9]) pad ([0-9a-f]+) menu" AND NOT CMAKE_MATCH_2 STREQUAL "0000")
        message(FATAL_ERROR "G pressed a button in the menu: ${p} (${log})")
    endif()
endforeach()
message(STATUS "kbm swap: G / the wheel up and T / the wheel down swapped the hands with their reserves; "
    "G waited for an attack; nothing in the menu")
