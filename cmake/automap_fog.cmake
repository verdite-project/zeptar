# The automap's fog of war and where it is kept (docs/AUTOMAP.md, "Tests"). Each run reads the fog's cell counts from
# the automap's log lines:
#   1. a walk in area 3 (tools/kbm/automap_walk.txt), then a quick save: the fog is written beside it (quick.stamap);
#   2. a new game that quick-loads the save image (not the exact state): the fog starts empty, then the sidecar's fog
#      comes back, the same count;
#   3. the walk again with a save state at vblank 600, loaded at 1100: the fog comes back as it was at 600;
#   4. a card save at area 1's save point on a new card (tools/kbm/automap_card_save.txt): the sidecar is written,
#      named by the save's hash;
#   5. a new game that loads that save from the pause menu (tools/kbm/automap_card_load.txt): its fog comes back.
# ST_DATA_DIR is a folder of the test's own (the live file and the card sidecars go there).
#
#   cmake -DEXE=shadowtower -DDIR=out -DDISC=... -DKBM=tools/kbm -P automap_fog.cmake
foreach(v EXE DIR DISC KBM)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "automap_fog: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(common --disc ${DISC} --headless --no-audio --renderer oracle --render-settings none --skip-frontend --automap
    --automap-shot-dir ${DIR})

# run `name` with the arguments after it; its log in `log_${name}`
function(run name)
    execute_process(COMMAND ${EXE} ${common} ${ARGN} RESULT_VARIABLE r OUTPUT_FILE ${DIR}/${name}.log
        ERROR_FILE ${DIR}/${name}.log)
    file(READ ${DIR}/${name}.log text)
    set(log_${name} "${text}" PARENT_SCOPE)
endfunction()

# the count in the first line of `text` matching `pattern` (its "(N cells seen" after it) into `out`
function(cells out text pattern what)
    string(REGEX MATCH "${pattern}[^\n]*\\(([0-9]+) cells seen" m "${text}")
    if(NOT m)
        message(FATAL_ERROR "automap_fog: ${what}: no line '${pattern}' in the log (${DIR})")
    endif()
    set(${out} ${CMAKE_MATCH_1} PARENT_SCOPE)
endfunction()

# 1. the walk and the quick save
run(walk --teleport 3:2 --kbm-events ${KBM}/automap_walk.txt --quick-save-at 1100:${DIR}/quick.stquick
    --automap-shot full@1050 --max-vblanks 1200)
cells(walked "${log_walk}" "fog written beside the quick save" "the walk")
if(walked LESS 500 OR NOT EXISTS ${DIR}/quick.stamap)
    message(FATAL_ERROR "automap_fog: the walk saw ${walked} cells (${DIR}/walk.log)")
endif()

# 2. the quick load in a new game
run(quick --quick-load ${DIR}/quick.stquick --quick-image-only --automap-shot full@900 --max-vblanks 1000)
string(FIND "${log_quick}" "a new game: the fog starts empty" new_game)
string(FIND "${log_quick}" "read beside the quick save" read)
cells(back "${log_quick}" "read beside the quick save" "the quick load")
if(new_game LESS 0 OR read LESS new_game OR NOT back EQUAL walked)
    message(FATAL_ERROR "automap_fog: the quick load gave ${back} cells, the quick save had ${walked} (${DIR}/quick.log)")
endif()

# 3. a save state's fog (the walk goes on after it and sees more; the load brings back what it had)
run(state --teleport 3:2 --kbm-events ${KBM}/automap_walk.txt --save-state-at 600:${DIR}/fog.ststate
    --load-state 1100:${DIR}/fog.ststate --max-vblanks 1150)
string(REGEX MATCHALL "fog into the save state \\(([0-9]+) cells seen" saves "${log_state}")
list(GET saves -1 last_save) # (the first is the start's own state, empty)
string(REGEX MATCH "([0-9]+) cells" m "${last_save}")
set(saved ${CMAKE_MATCH_1})
cells(loaded "${log_state}" "from the save state" "the state load")
if(NOT loaded EQUAL saved OR saved LESS 100)
    message(FATAL_ERROR "automap_fog: the state held ${saved} cells, its load gave ${loaded} (${DIR}/state.log)")
endif()

# 4. a card save (on a new card)
run(card_save --teleport 1:1 --card ${DIR}/card.mcd --kbm-events ${KBM}/automap_card_save.txt --max-vblanks 1000)
cells(card_saved "${log_card_save}" "card save: fog written to" "the card save")
file(GLOB sidecars ${DIR}/data/automap/card/*.stamap)
list(LENGTH sidecars n)
if(NOT n EQUAL 1 OR card_saved LESS 50)
    message(FATAL_ERROR "automap_fog: the card save left ${n} sidecars, ${card_saved} cells (${DIR}/card_save.log)")
endif()

# 5. the card load in a new game
run(card_load --card ${DIR}/card.mcd --kbm-events ${KBM}/automap_card_load.txt --automap-shot full@1700
    --max-vblanks 1800)
cells(card_loaded "${log_card_load}" "a card save loaded: its fog" "the card load")
if(NOT card_loaded EQUAL card_saved OR NOT log_card_load MATCHES "FDAT_012.BIN \\(area 1\\)")
    message(FATAL_ERROR "automap_fog: the card load gave ${card_loaded} cells, the save had ${card_saved} "
        "(${DIR}/card_load.log)")
endif()
message("automap_fog: walk ${walked} cells, quick load ${back}, state ${saved}/${loaded}, card ${card_saved}/${card_loaded}")
