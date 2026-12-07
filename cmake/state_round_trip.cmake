# A save state round trip (docs/SAVE_STATES.md, "Tests"): run 1 saves a state at vblank SAVE_AT and
# another at CHECK_AT; run 2 loads the first (at its start, or at vblank LOAD_AT of a run of its own
# arguments LOAD_ARGS) and saves at CHECK_AT again. The two CHECK_AT states must hold the same game
# (st_state_tool same: every part but the stack's unused garbage; the VRAM and the SPU included).
#
#   cmake -DEXE=shadowtower -DTOOL=st_state_tool -DDIR=out -DNAME=case -DDISC=... "-DARGS=a;b"
#         -DSAVE_AT=N -DCHECK_AT=M [-DLOAD_AT=V "-DLOAD_ARGS=c;d"] -P state_round_trip.cmake
foreach(v EXE TOOL DIR NAME DISC SAVE_AT CHECK_AT)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "state_round_trip: ${v} is not set")
    endif()
endforeach()
if(NOT DEFINED LOAD_ARGS)
    set(LOAD_ARGS ${ARGS})
endif()
file(MAKE_DIRECTORY ${DIR})
set(a ${DIR}/${NAME}_a.ststate)
set(b ${DIR}/${NAME}_b.ststate)
set(c ${DIR}/${NAME}_c.ststate)
file(REMOVE ${a} ${b} ${c})
math(EXPR stop "${CHECK_AT} + 2")
set(common --disc ${DISC} --headless --no-audio --renderer oracle --max-vblanks ${stop})

execute_process(COMMAND ${EXE} ${common} ${ARGS} --save-state-at ${SAVE_AT}:${a},${CHECK_AT}:${b}
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/${NAME}_1.log ERROR_FILE ${DIR}/${NAME}_1.log)
# (exit 2: the vblank limit, the expected end)
if(NOT EXISTS ${a} OR NOT EXISTS ${b})
    message(FATAL_ERROR "run 1 (exit ${r}) wrote no states: ${DIR}/${NAME}_1.log")
endif()
if(DEFINED LOAD_AT)
    set(load ${LOAD_AT}:${a})
else()
    set(load ${a})
endif()
execute_process(COMMAND ${EXE} ${common} ${LOAD_ARGS} --load-state ${load} --save-state-at ${CHECK_AT}:${c}
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/${NAME}_2.log ERROR_FILE ${DIR}/${NAME}_2.log)
if(NOT EXISTS ${c})
    message(FATAL_ERROR "run 2 (exit ${r}) wrote no state: ${DIR}/${NAME}_2.log")
endif()
execute_process(COMMAND ${TOOL} same ${b} ${c} RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
message("${out}")
if(NOT r EQUAL 0)
    execute_process(COMMAND ${TOOL} diff ${b} ${c} 20 OUTPUT_VARIABLE d ERROR_VARIABLE d)
    message(FATAL_ERROR "the states after the round trip differ:\n${d}")
endif()
