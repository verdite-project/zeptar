# A quick save loaded from its save image (docs/SAVE_STATES.md, "Quick saves"), as after an update:
# run 1 teleports to area 3 and quick-saves; run 2 starts a new game and loads the image with
# --quick-image-only (the exact state beside it is not used). The game must say it put the player
# back in area 3 where the save says (port_quick_done checks the area and the position). Run 3 asks
# for the same quick load in the title: it must go straight into the game.
#
# The image must hold area 3 as a card save would: the card saves record the area the player is in
# first (area_save_snapshot), and the area list's kill percentages are counted from that record
# when a save is loaded. Run 4 loads run 1's exact state and leaves area 3, which records it the
# game's own way (area_load_set); its quick save's rows for area 3 must be the same as run 1's.
#
#   cmake -DEXE=shadowtower -DDIR=out -DDISC=... -P quick_round_trip.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "quick_round_trip: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(q ${DIR}/quick_image.stquick)
set(left ${DIR}/quick_left.stquick)
file(REMOVE ${q} ${DIR}/quick_image.ststate ${left} ${DIR}/quick_left.ststate)
set(common --disc ${DISC} --headless --no-audio --renderer oracle --skip-frontend)
execute_process(COMMAND ${EXE} ${common} --max-vblanks 700 --teleport 3:2 --quick-save-at 600:${q}
    OUTPUT_VARIABLE out1 ERROR_VARIABLE out1)
if(NOT EXISTS ${q} OR NOT out1 MATCHES "Quick saved: [^\n]*[(]area 3[)]")
    message(FATAL_ERROR "run 1 made no quick save in area 3:\n${out1}")
endif()
execute_process(COMMAND ${EXE} ${common} --max-vblanks 900 --quick-image-only --quick-load ${q}
    OUTPUT_VARIABLE out2 ERROR_VARIABLE out2)
string(REGEX MATCH "Quick loaded[^\n]*" line "${out2}")
message("${line}")
if(NOT line MATCHES "[(]area 3, HP" OR out2 MATCHES "this build's exact state")
    message(FATAL_ERROR "the save image did not put the player back:\n${out2}")
endif()

# a quick load asked for in the title (F4 there): the machine resets into ST.EXE, then the image loads
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --renderer oracle --start title --max-vblanks 1500
    --quick-image-only --quick-load 300:${q} OUTPUT_VARIABLE out3 ERROR_VARIABLE out3)
string(REGEX MATCH "Quick loaded[^\n]*" line "${out3}")
message("from the title: ${line}")
if(NOT line MATCHES "[(]area 3, HP" OR NOT out3 MATCHES "reset to its boot state")
    message(FATAL_ERROR "the quick load in the title did not go into the game:\n${out3}")
endif()

# run 4: area 3 recorded by leaving it, from run 1's exact state
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --renderer oracle --max-vblanks 1200
    --load-state ${DIR}/quick_image.ststate --teleport 1:1 --quick-save-at 1000:${left}
    OUTPUT_VARIABLE out4 ERROR_VARIABLE out4)
if(NOT EXISTS ${left} OR NOT out4 MATCHES "Quick saved: [^\n]*[(]area 1[)]")
    message(FATAL_ERROR "run 4 made no quick save in area 1:\n${out4}")
endif()
# area 3's rows of game_progress in a quick save's image (StSaveData: creatures_gone at 0xc, then
# ground_items_gone, objects_removed, objects_unlocked, objects_finished, 48 areas each)
function(area_rows file area out)
    file(READ ${file} hs OFFSET 12 LIMIT 4 HEX)
    string(REGEX REPLACE "(..)(..)(..)(..)" "0x\\4\\3\\2\\1" hs "${hs}")
    math(EXPR hs "${hs}")
    set(rows "")
    foreach(row "12;8" "396;4" "588;32" "2124;32" "3660;32") # offset, bytes per area
        list(GET row 0 at)
        list(GET row 1 n)
        math(EXPR at "${hs} + ${at} + ${area} * ${n}")
        file(READ ${file} hex OFFSET ${at} LIMIT ${n} HEX)
        string(APPEND rows "${hex} ")
    endforeach()
    set(${out} "${rows}" PARENT_SCOPE)
endfunction()
area_rows(${q} 3 saved)
area_rows(${left} 3 recorded)
message("area 3 in the quick save: ${saved}")
if(NOT recorded MATCHES "[1-9a-f]")
    message(FATAL_ERROR "leaving area 3 recorded nothing (the test proves nothing):\n${recorded}")
endif()
if(NOT saved STREQUAL recorded)
    message(FATAL_ERROR "the quick save does not hold area 3 as the game records it:\n"
        "quick save: ${saved}\nrecorded:   ${recorded}")
endif()
