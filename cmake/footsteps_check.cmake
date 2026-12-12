# Mute Footsteps (docs/AUDIO.md "Mute Footsteps"): the same walk from a new game in area 0 (tools/kbm/footsteps_walk.txt)
# with it off and on. On: the player's steps are counted as not heard; the SPU's event trace (every key-on, key-off and
# the voices' registers) is the same as off, so the SPU and the game run the same; the dumps differ; from vblank 870
# (14.6 s) only footsteps play, and the dump with it on is silent there (RMS at most 3, their echo gone too), the one
# with it off is not.
#
#   cmake -DEXE=zeptar -DWAV_CHECK=st_wav_check -DDIR=out -DDISC=... -DEVENTS=footsteps_walk.txt -P footsteps_check.cmake
foreach(v EXE WAV_CHECK DIR DISC EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "footsteps_check: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR}/data)
set(ENV{ST_DATA_DIR} ${DIR}/data)
foreach(mute 0 1)
    # (exit 2: the vblank limit, the expected end)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 1500
            --render-settings none --kbm-events ${EVENTS} --mute-footsteps ${mute}
            --dump-audio ${DIR}/walk${mute}.wav --spu-trace ${DIR}/walk${mute}.trace
        OUTPUT_VARIABLE log${mute} ERROR_VARIABLE log${mute})
    file(WRITE ${DIR}/walk${mute}.log "${log${mute}}")
endforeach()
if(NOT log1 MATCHES "Mute Footsteps: ([1-9][0-9]*) of the player's steps not heard")
    message(FATAL_ERROR "no step left out with Mute Footsteps on (${DIR}/walk1.log)")
endif()
set(steps ${CMAKE_MATCH_1})
if(log0 MATCHES "Mute Footsteps:")
    message(FATAL_ERROR "a step left out with Mute Footsteps off (${DIR}/walk0.log)")
endif()
file(SHA256 ${DIR}/walk0.trace trace0)
file(SHA256 ${DIR}/walk1.trace trace1)
file(SHA256 ${DIR}/walk0.wav wav0)
file(SHA256 ${DIR}/walk1.wav wav1)
if(NOT trace0 STREQUAL trace1)
    message(FATAL_ERROR "the SPU's event traces differ: Mute Footsteps changed what the SPU did")
endif()
if(wav0 STREQUAL wav1)
    message(FATAL_ERROR "the dumps are the same: nothing was left out")
endif()
execute_process(COMMAND ${WAV_CHECK} ${DIR}/walk1.wav 14.6 16.6 0 3 RESULT_VARIABLE quiet1 OUTPUT_VARIABLE out1
    ERROR_VARIABLE out1)
execute_process(COMMAND ${WAV_CHECK} ${DIR}/walk0.wav 14.6 16.6 0 3 RESULT_VARIABLE quiet0 OUTPUT_VARIABLE out0
    ERROR_VARIABLE out0)
if(NOT quiet1 EQUAL 0 OR quiet0 EQUAL 0)
    message(FATAL_ERROR "the footsteps alone (14.6..16.6 s): with it on ${out1}; with it off ${out0}")
endif()
message("footsteps: ${steps} steps not heard, the SPU's traces the same, the steps alone silent with it on")
