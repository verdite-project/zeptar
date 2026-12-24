# Versus mode's item select after a fight (docs/VERSUS.md "The menus' speed"; port/sdk/cd.c port_cd_read_done), with Instant
# Menus and without: two playthroughs' saves loaded, a fight, EXIT from the pause menu, 1P ITEM SELECT, down the list, back
# out and the controls window on the setup page. The fight's music leaves the drive in its own mode; an item's picture read
# in it never came, and the way out waits for it.
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P versus_items.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "versus_items: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(common --disc ${DISC} --headless --no-audio --renderer oracle --render-settings none --saves)

# two new games' saves (area 1's save point): the second has what the first has not, to be asked for
file(WRITE ${DIR}/seed.txt "480 key down E\n484 key up E\n")
foreach(n 1 2)
    set(give "")
    if(n EQUAL 2)
        set(give --give equipment,items)
    endif()
    execute_process(COMMAND ${EXE} ${common} --skip-frontend --rand-seed ${n} --teleport 1:1 --saves-pick 540:new
        --max-vblanks 900 ${give} --kbm-events ${DIR}/seed.txt RESULT_VARIABLE r OUTPUT_VARIABLE log ERROR_VARIABLE log)
    file(WRITE ${DIR}/seed${n}.log "${log}")
endforeach()

# presses (VBLANK KEY pairs) held 6 vblanks
set(events "")
set(list 300 S 340 E 420 E 640 S 680 E 760 E 1000 W 1040 W 1080 E 1160 E 1900 Tab 1950 S 1980 S 2020 E
    2300 S 2330 S 2360 S 2390 S 2420 S 2470 E 2800 S 2840 S 2880 S 3150 Escape 3300 F)
while(list)
    list(POP_FRONT list at key)
    math(EXPR up "${at} + 6")
    if(at EQUAL 2020)
        set(up 2120) # (EXIT held on: no press on the setup page it leads to)
    endif()
    string(APPEND events "${at} key down ${key}\n${up} key up ${key}\n")
endwhile()
file(WRITE ${DIR}/events.txt "${events}")
foreach(instant 1 0)
    execute_process(COMMAND ${EXE} ${common} --start vs --saves-pick 500:s1,860:s2 --fast-menu-loads ${instant}
        --versus-demo 1 --versus-idle --max-vblanks 3400 --kbm-events ${DIR}/events.txt --verbose --verbose
        RESULT_VARIABLE r OUTPUT_VARIABLE log ERROR_VARIABLE log)
    file(WRITE ${DIR}/instant${instant}.log "${log}")
    string(REGEX MATCHALL "controls window opens .vblank [0-9]+" window "${log}")
    if(NOT r EQUAL 2 OR NOT window MATCHES "vblank 330[0-9]")
        message(FATAL_ERROR "versus_items: exit ${r}, no way out of item select (${window}; ${DIR}/instant${instant}.log)")
    endif()
endforeach()
message(STATUS "versus_items: ok")
