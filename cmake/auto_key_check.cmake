# Unlock with keys you carry (docs/GAMEPLAY.md, "Tests"): a new game warped (--auto-key-test, the game's own
# player_warp) to the barred door of area 6 (Forgotten Region) that the BRASS KEY opens (object #11, lock 7), facing
# it, the key given, then the interact key pressed (--kbm-events). Each run ends with a report of the area's locks.
#
#   auto     auto_key on: the interact unlocks and opens the door (lock 255, opening), the key kept
#   menu     auto_key off, the key used as the item menu does (item_use) before the same press: the same report
#   ps1      auto_key on with the native renderer's PS1 look: the same (the PS1 look does not turn it off)
#   off      auto_key off, no use: the door stays locked, nothing unlocked
#   nokey    auto_key on without the key: the door stays locked
#
#   cmake -DEXE=shadowtower -DDISC=... -DDIR=out -DSRC=<source dir> -P auto_key_check.cmake
foreach(v EXE DISC DIR SRC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "auto_key_check: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data) # no settings file of the user's
set(warp "200:warp:6:265315:260544:249564:2286")
set(common --disc ${DISC} --headless --no-audio --renderer oracle --skip-frontend --max-vblanks 800
    --kbm-events ${SRC}/tools/state_tests/auto_key_events.txt)

function(run name)
    execute_process(COMMAND ${EXE} ${common} ${ARGN} OUTPUT_FILE ${DIR}/${name}.log ERROR_FILE ${DIR}/${name}.log
        RESULT_VARIABLE r)
    # exit 2: --max-vblanks reached, the end of the run
    if(NOT r EQUAL 2)
        message(FATAL_ERROR "${name}: exited ${r}: ${DIR}/${name}.log")
    endif()
    file(STRINGS ${DIR}/${name}.log report REGEX "^\\[autokey\\] report: (key|object)")
    file(STRINGS ${DIR}/${name}.log unlocked REGEX "^\\[autokey\\] object #[0-9]+: unlocked")
    file(STRINGS ${DIR}/${name}.log warped REGEX "FDAT_062\\.BIN \\(area 6\\)")
    if(NOT warped)
        message(FATAL_ERROR "${name}: never reached area 6: ${DIR}/${name}.log")
    endif()
    list(LENGTH report n)
    if(n LESS 5)
        message(FATAL_ERROR "${name}: no report: ${DIR}/${name}.log")
    endif()
    set(report_${name} "${report}" PARENT_SCOPE)
    set(unlocked_${name} "${unlocked}" PARENT_SCOPE)
endfunction()

function(expect name text)
    string(FIND "${report_${name}}" "${text}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "${name}: no \"${text}\" in the report:\n${report_${name}}\n(${DIR}/${name}.log)")
    endif()
endfunction()

run(auto --auto-key 1 --auto-key-test ${warp},300:give:279,700:report)
run(menu --auto-key 0 --auto-key-test ${warp},300:give:279,400:use:279,700:report)
run(ps1 --auto-key 1 --renderer native --ps1-look --auto-key-test ${warp},300:give:279,700:report)
run(off --auto-key 0 --auto-key-test ${warp},300:give:279,700:report)
run(nokey --auto-key 1 --auto-key-test ${warp},700:report)

set(open "object #11 kind 0 lock 255 state 2 examined 1")
set(shut "object #11 kind 0 lock 7 state 0 examined 1")
expect(auto "${open}")
expect(auto "key 279 x1")
if(NOT unlocked_auto MATCHES "object #11: unlocked with item 279 \\(BRASS KEY\\), 1 left")
    message(FATAL_ERROR "auto: no unlock line (${unlocked_auto}): ${DIR}/auto.log")
endif()
if(NOT report_auto STREQUAL report_menu)
    message(FATAL_ERROR "auto and the item menu's use differ:\nauto: ${report_auto}\nmenu: ${report_menu}")
endif()
if(NOT report_auto STREQUAL report_ps1)
    message(FATAL_ERROR "the PS1 look changed the auto key:\nauto: ${report_auto}\nps1: ${report_ps1}")
endif()
expect(off "${shut}")
expect(off "key 279 x1")
expect(nokey "${shut}")
foreach(name menu off nokey)
    if(unlocked_${name})
        message(FATAL_ERROR "${name}: the auto key acted (${unlocked_${name}}): ${DIR}/${name}.log")
    endif()
endforeach()
message(STATUS "auto key: unlocked and opened as the item menu's use does; not with auto_key 0 or without the key")
