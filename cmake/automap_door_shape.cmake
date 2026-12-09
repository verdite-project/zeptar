# A door keeps the map's shape (docs/AUTOMAP.md "Doors keep the map's shape"): from a quick save of one's own in front
# of area 6's cell door (object 11, shut; ST_TEST_SHAPE_SAVE: no save ships), the door is examined (F at vblank 600).
# Its part swap builds the plan again. The log must show:
#   - both plans with the same shape (the "shape" fingerprint of the plan's floors, kinds, walls and wall spans): the
#     plan is built with the doors the player knows open, whichever way they stand;
#   - before: object 11 a shut door (no floor through its doorway on the plan), some doorway floors shut;
#     after: "Door / Open" with a floor through its doorway, fewer doorway floors shut;
#   - the minimap before and after: the same cells drawn, fewer greyed once the door is open (the room behind a shut
#     door is drawn greyed, as another level's; open, it is lit);
#   - the fog's floors seen in area 6 do not drop across the swap.
# The save is copied into the test's own folder (its .stamap beside it: the owner's fog); ST_DATA_DIR is its own.
#
#   cmake -DEXE=shadowtower -DDIR=out -DDISC=... -DSAVE=.../quick2.stquick -P automap_door_shape.cmake
foreach(v EXE DIR DISC SAVE)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "automap_door_shape: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR}/data ${DIR}/save ${DIR}/shots)
set(ENV{ST_DATA_DIR} ${DIR}/data)
get_filename_component(save_dir ${SAVE} DIRECTORY)
get_filename_component(save_name ${SAVE} NAME_WE)
file(GLOB save_files ${save_dir}/${save_name}.*)
file(COPY ${save_files} DESTINATION ${DIR}/save)
get_filename_component(save_file ${SAVE} NAME)
file(WRITE ${DIR}/open.txt "600 key down F\n606 key up F\n")

execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --render-settings none --card none --skip-frontend
        --renderer oracle --quick-load ${DIR}/save/${save_file} --max-vblanks 1000 --automap --automap-markers-log
        --kbm-events ${DIR}/open.txt --automap-shot mini@500,mini@900 --automap-shot-dir ${DIR}/shots
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/run.log ERROR_FILE ${DIR}/run.log)
file(READ ${DIR}/run.log text)
string(REPLACE ";" "," text "${text}") # (a list splits at them)
set(fail "")

string(REGEX MATCHALL "area 6: plan [^\n]*" plans "${text}")
list(LENGTH plans n)
if(NOT n EQUAL 2)
    message(FATAL_ERROR "automap_door_shape: ${n} plans of area 6, not 2 (one shut, one open: ${DIR}/run.log)")
endif()
list(GET plans 0 before)
list(GET plans 1 after)
foreach(which before after)
    string(REGEX MATCH "([0-9]+) doorway floors shut, [0-9]+ floors under other blocks shut, shape ([0-9a-f]+)" m
        "${${which}}")
    if(NOT m)
        message(FATAL_ERROR "automap_door_shape: no doors in '${${which}}'")
    endif()
    set(shut_${which} ${CMAKE_MATCH_1})
    set(shape_${which} ${CMAKE_MATCH_2})
endforeach()
if(NOT shape_before STREQUAL shape_after)
    string(APPEND fail "the plan changed shape with the door (${shape_before} shut, ${shape_after} open); ")
endif()
if(NOT shut_after LESS shut_before)
    string(APPEND fail "doorway floors shut: ${shut_before} shut, ${shut_after} open (fewer wanted); ")
endif()

if(NOT text MATCHES "object 11, kind 0[^\n]*: Door\n.*area 6: plan.*object 11, kind 0[^\n]*: Door / Open [[]the plan: a floor through its doorway[]]")
    string(APPEND fail "object 11 not shut then open with a floor through its doorway; ")
endif()

string(REGEX MATCHALL "view: [0-9]+ cells drawn, [0-9]+ lit, [0-9]+ greyed [(]area 6[)]" views "${text}")
list(LENGTH views n)
if(NOT n EQUAL 2)
    message(FATAL_ERROR "automap_door_shape: ${n} minimap pictures logged, not 2 (${DIR}/run.log)")
endif()
foreach(k 0 1)
    list(GET views ${k} v)
    string(REGEX MATCH "([0-9]+) cells drawn, ([0-9]+) lit, ([0-9]+) greyed" m "${v}")
    set(drawn_${k} ${CMAKE_MATCH_1})
    set(greyed_${k} ${CMAKE_MATCH_3})
endforeach()
if(NOT drawn_0 EQUAL drawn_1)
    string(APPEND fail "the minimap drew ${drawn_0} cells shut, ${drawn_1} open (the same wanted); ")
endif()
if(NOT greyed_1 LESS greyed_0)
    string(APPEND fail "greyed: ${greyed_0} shut, ${greyed_1} open (fewer wanted once open); ")
endif()

string(REGEX MATCHALL "fog: area 6: ([0-9]+) floors seen" seen "${text}")
list(LENGTH seen n)
if(n LESS 2)
    message(FATAL_ERROR "automap_door_shape: the fog's counts not logged (${DIR}/run.log)")
endif()
list(GET seen 0 s0)
math(EXPR last "${n} - 1")
list(GET seen ${last} s1)
string(REGEX MATCH "([0-9]+) floors" m "${s0}")
set(seen_0 ${CMAKE_MATCH_1})
string(REGEX MATCH "([0-9]+) floors" m "${s1}")
set(seen_1 ${CMAKE_MATCH_1})
if(seen_1 LESS seen_0)
    string(APPEND fail "the fog lost floors with the door: ${seen_0} then ${seen_1}; ")
endif()

foreach(png mini_000500 mini_000900)
    if(NOT EXISTS ${DIR}/shots/amap_${png}.png)
        string(APPEND fail "no amap_${png}.png; ")
    endif()
endforeach()
if(fail)
    message(FATAL_ERROR "automap_door_shape: ${fail}(${DIR}/run.log)")
endif()
message("automap_door_shape: shape ${shape_before} shut and open; doorway floors shut ${shut_before} -> ${shut_after}; "
    "minimap ${drawn_0} cells, greyed ${greyed_0} -> ${greyed_1}; fog ${seen_0} -> ${seen_1} floors seen")
