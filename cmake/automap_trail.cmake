# The automap's trail modes (docs/AUTOMAP.md "The trail"): the fog test's walk in area 3 (tools/kbm/automap_walk.txt),
# the full map and the minimap taken with automap_trail off, recent (60 steps) and full. Each run's log line
# "[automap] trail: ..." (written as a picture is taken) must show:
#   - every mode: the same cells walked and the same odometer (the trail is recorded the same in every mode);
#   - off and full: no Recent cells; recent: some, no more than were walked (the walk is shorter than 60 steps; the
#     trail's end is st_automap_test's);
#   - the pictures: off and full differ (the trail is drawn), recent differs from both.
# ST_DATA_DIR is a folder of the test's own.
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -DKBM=tools/kbm -P automap_trail.cmake
foreach(v EXE DIR DISC KBM)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "automap_trail: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)

foreach(mode off recent full)
    file(MAKE_DIRECTORY ${DIR}/${mode})
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --render-settings none --skip-frontend
            --renderer native --window 1280x720 --automap --automap-trail ${mode}
            --teleport 3:2 --kbm-events ${KBM}/automap_walk.txt --automap-shot full@1040,mini@1100
            --automap-shot-dir ${DIR}/${mode} --max-vblanks 1200
        RESULT_VARIABLE r OUTPUT_FILE ${DIR}/${mode}.log ERROR_FILE ${DIR}/${mode}.log)
    file(READ ${DIR}/${mode}.log text)
    string(REGEX MATCH "trail: ${mode}, 60 steps: ([0-9]+) recent cells, [0-9]+ points kept, ([0-9]+) cells walked here, odometer ([0-9]+)"
        m "${text}")
    if(NOT m)
        message(FATAL_ERROR "automap_trail: ${mode}: no trail line in the log (${DIR}/${mode}.log)")
    endif()
    set(recent_${mode} ${CMAKE_MATCH_1})
    set(walked_${mode} ${CMAKE_MATCH_2})
    set(odometer_${mode} ${CMAKE_MATCH_3})
    foreach(kind full_001040 mini_001100)
        if(NOT EXISTS ${DIR}/${mode}/amap_${kind}.png)
            message(FATAL_ERROR "automap_trail: ${mode}: no amap_${kind}.png (${DIR}/${mode}.log)")
        endif()
        file(SHA256 ${DIR}/${mode}/amap_${kind}.png hash_${mode}_${kind})
    endforeach()
    message("automap_trail: ${mode}: ${recent_${mode}} recent cells, ${walked_${mode}} walked, odometer ${odometer_${mode}}")
endforeach()

if(walked_off LESS 50 OR NOT walked_off EQUAL walked_recent OR NOT walked_off EQUAL walked_full OR
        NOT odometer_off EQUAL odometer_recent OR NOT odometer_off EQUAL odometer_full)
    message(FATAL_ERROR "automap_trail: the modes recorded different trails (${walked_off}/${walked_recent}/${walked_full} cells)")
endif()
if(NOT recent_off EQUAL 0 OR NOT recent_full EQUAL 0 OR recent_recent LESS 10 OR recent_recent GREATER walked_recent)
    message(FATAL_ERROR "automap_trail: recent cells ${recent_off}/${recent_recent}/${recent_full} (off/recent/full)")
endif()
foreach(kind full_001040 mini_001100)
    if(hash_off_${kind} STREQUAL hash_full_${kind} OR hash_recent_${kind} STREQUAL hash_full_${kind} OR
            hash_recent_${kind} STREQUAL hash_off_${kind})
        message(FATAL_ERROR "automap_trail: the ${kind} pictures of two modes are the same")
    endif()
endforeach()
