# The title's NEW GAME and CONTINUE with the save slots (game/st_title.c, docs/SAVE_STATES.md "Save slots"), with the
# menus holding the game as they do with a window (--menu-pause-headless):
#   none:        NEW GAME with nothing saved: no picker, slot 1, the opening text
#   new_HOW:     NEW GAME (a slot has saves): the picker, "New slot" (focused): slot 2, the opening text
#   over_HOW:    NEW GAME, back: the title's menu; NEW GAME again, the saved slot, the warning, yes: the slot cleared,
#                slot 1 current, the opening text
#   continue_HOW: CONTINUE, back: the title's menu; CONTINUE again, the slot, its newest save: loaded in ST.EXE,
#                F2 saves in play
# HOW: the keyboard (Return, Escape), the controller (Cross, Circle) and the mouse (clicks on the rows and the
# warning's DELETE AND START, the right button for back). The title itself is driven with E (its interact key) and
# Down. ST_DATA_DIR: the test's own.
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P save_screens_title.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "save_screens_title: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
# (640x480, the headless picture: the mouse's positions below are twice save_view.cpp's places on the 320 x 240 screen)
set(common --disc ${DISC} --headless --no-audio --renderer oracle --render-settings none --saves
    --menu-pause-headless)

function(want text step)
    foreach(w ${ARGN})
        string(FIND "${text}" "${w}" at)
        if(at LESS 0)
            message(FATAL_ERROR "save_screens_title (${step}): '${w}' is not in the log (${DIR}/${step}.log)")
        endif()
    endforeach()
endfunction()

function(refuse text step)
    foreach(w ${ARGN})
        string(FIND "${text}" "${w}" at)
        if(NOT at LESS 0)
            message(FATAL_ERROR "save_screens_title (${step}): '${w}' is in the log (${DIR}/${step}.log)")
        endif()
    endforeach()
endfunction()

# a run: events in ${DIR}/${step}.txt, data in ${DIR}/${step}; the log in `log`
function(run step)
    set(ENV{ST_DATA_DIR} ${DIR}/${step})
    execute_process(COMMAND ${EXE} ${common} --kbm-events ${DIR}/${step}.txt ${ARGN}
            RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
    file(WRITE ${DIR}/${step}.log "${out}")
    set(log "${out}" PARENT_SCOPE)
    set(result ${r} PARENT_SCOPE)
endfunction()

# events "down" then "up" 4 vblanks later, at `at`: confirm (row x y for the mouse), back
function(confirm_lines out how at x y)
    math(EXPR up "${at} + 4")
    if(how STREQUAL "key")
        set(${out} "${at} key down Return\n${up} key up Return\n" PARENT_SCOPE)
    elseif(how STREQUAL "pad")
        set(${out} "${at} pad down Pad a\n${up} pad up Pad a\n" PARENT_SCOPE)
    else()
        math(EXPR before "${at} - 6")
        set(${out} "${before} move ${x} ${y}\n${at} button down Mouse Left\n${up} button up Mouse Left\n" PARENT_SCOPE)
    endif()
endfunction()

function(back_lines out how at)
    math(EXPR up "${at} + 4")
    if(how STREQUAL "key")
        set(${out} "${at} key down Escape\n${up} key up Escape\n" PARENT_SCOPE)
    elseif(how STREQUAL "pad")
        set(${out} "${at} pad down Pad b\n${up} pad up Pad b\n" PARENT_SCOPE)
    else()
        set(${out} "${at} button down Mouse Right\n${up} button up Mouse Right\n" PARENT_SCOPE)
    endif()
endfunction()

# the title: PRESS START (E), then NEW GAME (E) or CONTINUE (Down, E)
set(title_new "300 key down E\n304 key up E\n360 key down E\n364 key up E\n")
set(title_continue "300 key down E\n304 key up E\n340 key down Down\n344 key up Down\n400 key down E\n404 key up E\n")

# none: nothing saved anywhere
file(WRITE ${DIR}/none.txt "${title_new}")
run(none --start title --until-program optxt --max-vblanks 1200)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "save_screens_title (none): exit ${result} (${DIR}/none.log)")
endif()
want("${log}" none "[saves] new game: slot 1 (nothing is saved yet)" "OPTXT.EXE starts")
refuse("${log}" none "slot picker opens")

# the saves the others start from: slot 1 with a quick save (F2 in play, this build's exact state beside it)
file(WRITE ${DIR}/seed.txt "")
run(seed --skip-frontend --press 600:F2 --max-vblanks 700)
want("${log}" seed "[quick] saved:")

foreach(how key pad mouse)
    # new: the picker, New slot (row 0, focused): slot 2
    confirm_lines(c1 ${how} 460 200 100)
    file(WRITE ${DIR}/new_${how}.txt "${title_new}${c1}")
    file(COPY ${DIR}/seed/saves DESTINATION ${DIR}/new_${how})
    run(new_${how} --start title --until-program optxt --max-vblanks 1200)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "save_screens_title (new_${how}): exit ${result} (${DIR}/new_${how}.log)")
    endif()
    want("${log}" new_${how} "[saves] the title's NEW GAME: the slot picker opens" "[saves] new game: slot 2 is the current slot" "[saves] the title's picker is done: go" "OPTXT.EXE starts")
    if(NOT EXISTS ${DIR}/new_${how}/saves/slot01/quick/q0.stquick)
        message(FATAL_ERROR "save_screens_title (new_${how}): slot 1's save is gone")
    endif()

    # over: back to the title's menu, NEW GAME again, slot 1 (Down; the mouse: its row), the warning, yes
    back_lines(b1 ${how} 460)
    if(how STREQUAL "mouse")
        confirm_lines(c1 ${how} 600 200 180)
        confirm_lines(c2 ${how} 680 248 276)
        set(pick "")
    else()
        confirm_lines(c1 ${how} 600 0 0)
        set(pick "640 key down Left\n644 key up Left\n")
        confirm_lines(c2 ${how} 680 0 0)
    endif()
    file(WRITE ${DIR}/over_${how}.txt "${title_new}${b1}520 key down E\n524 key up E\n"
        "570 key down Down\n574 key up Down\n${c1}${pick}${c2}")
    file(COPY ${DIR}/seed/saves DESTINATION ${DIR}/over_${how})
    run(over_${how} --start title --until-program optxt --max-vblanks 1400)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "save_screens_title (over_${how}): exit ${result} (${DIR}/over_${how}.log)")
    endif()
    want("${log}" over_${how} "[saves] the title's picker is done: back" "asking to clear the slot for the new game"
        "[saves] new game: slot 1 (its saves deleted first)" "[saves] slot 1 cleared for the new game"
        "[saves] the title's picker is done: go" "OPTXT.EXE starts")
    if(EXISTS ${DIR}/over_${how}/saves/slot01)
        message(FATAL_ERROR "save_screens_title (over_${how}): slot 1 is still there")
    endif()

    # continue: back to the title's menu, CONTINUE again (E), the slot, its newest save, then F2 in play
    back_lines(b1 ${how} 460)
    confirm_lines(c1 ${how} 600 200 100)
    confirm_lines(c2 ${how} 660 200 100)
    file(WRITE ${DIR}/continue_${how}.txt "${title_continue}${b1}520 key down E\n524 key up E\n${c1}${c2}")
    file(COPY ${DIR}/seed/saves DESTINATION ${DIR}/continue_${how})
    run(continue_${how} --start title --press 1500:F2 --max-vblanks 1600)
    if(NOT result EQUAL 2)
        message(FATAL_ERROR "save_screens_title (continue_${how}): exit ${result} (${DIR}/continue_${how}.log)")
    endif()
    want("${log}" continue_${how} "[saves] the title's CONTINUE: the slot picker opens"
        "[saves] the title's picker is done: back" "[saves] Load screen: slot 1"
        "[saves] load (the title's CONTINUE): " "[saves] the title's choice is loaded"
        "[saves] loading the exact state" "[quick] saved:")
    refuse("${log}" continue_${how} "FDAT_002.BIN (area 0) loaded")
endforeach()
message(STATUS "save_screens_title: NEW GAME (nothing saved: slot 1; New slot; a slot cleared after the warning) "
    "and CONTINUE, back to the title's menu each time, with the keyboard, the controller and the mouse")
