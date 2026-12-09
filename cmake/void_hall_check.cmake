# The Void's hall (docs/GAMEPLAY.md, "The Void's hall"): a new game warped (--auto-key-test, the game's own
# player_warp, which loads the area as a quick save image's load does) into area 30's last hall.
#
#   rebuilt  the knight (table A entry 0) and the lizard (entry 3) counted killed first: the area's load rebuilds
#            the hall's words (hall word 1), then the player walks back over the hall's end twice, facing -z: the
#            hall word goes 1, 0, and is held at 0 instead of -1
#   over     neither killed: the hall starts over, the viewer put on table B entry 9's square
#
#   cmake -DEXE=shadowtower -DDISC=... -DDIR=out -DSRC=<source dir> -P void_hall_check.cmake
foreach(v EXE DISC DIR SRC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "void_hall_check: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data) # no settings file of the user's

function(run name)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend ${ARGN}
        OUTPUT_FILE ${DIR}/${name}.log ERROR_FILE ${DIR}/${name}.log RESULT_VARIABLE r)
    # exit 2: --max-vblanks reached, the end of the run
    if(NOT r EQUAL 2)
        message(FATAL_ERROR "${name}: exited ${r}: ${DIR}/${name}.log")
    endif()
    file(READ ${DIR}/${name}.log log)
    set(log_${name} "${log}" PARENT_SCOPE)
endfunction()

function(expect name regex)
    if(NOT log_${name} MATCHES "${regex}")
        message(FATAL_ERROR "${name}: no \"${regex}\" in ${DIR}/${name}.log")
    endif()
endfunction()

run(rebuilt --max-vblanks 1500 --kbm-events ${SRC}/tools/state_tests/void_hall_events.txt
    --auto-key-test 200:gone:30:0,200:gone:30:3,200:warp:30:284672:260544:266000:2048)
expect(rebuilt "FDAT_302\.BIN \(area 30\)")
expect(rebuilt "\[void\] hall rebuilt at 284672 260544 266000: knight and lizard beaten, hall 1")
expect(rebuilt "\[void\] hall word held at 0")

run(over --max-vblanks 600 --auto-key-test 200:warp:30:284672:260544:276480:0,500:report)
expect(over "\[void\] hall started over: knight not beaten, lizard not beaten; viewer 284672 260544 276480 to the square at 262144 283648")
expect(over "\[autokey\] report: vblank [0-9]+ area 30 viewer 262144 [0-9]+ 283648")
if(log_over MATCHES "hall rebuilt")
    message(FATAL_ERROR "over: the hall was rebuilt with the knight not beaten: ${DIR}/over.log")
endif()
message(STATUS "void hall: rebuilt from the killed list, the hall word held at 0, started over with the knight alive")
