# Test (cmake -P): the globals a program's objects (ST.EXE's, VS.EXE's) define more than once are exactly the
# allowed ones.
#
# Retail's compiler made an uninitialized global a COMMON symbol, and two of ST.EXE's objects each
# keep a tentative definition of the same variable, which the PS1 linker merged. The port compiles
# with -fno-common (every global in its object's .bss, between the image markers) and links with
# --allow-multiple-definition, which binds every reference to the first definition: the same merge.
# This test keeps that from hiding any other duplicate.
#   NM        llvm-nm or nm
#   OBJECTS   the program's objects
#   ALLOWED   the names allowed twice
#   PROGRAM   its name for the messages (default ST.EXE)
#
# VS.EXE has more of them: each variable of its .sbss is defined where the linker placed it (src/units/vs/sbss_*.c,
# first in the link) and again, tentatively, in the module that uses it.

cmake_minimum_required(VERSION 3.20)
if(NOT DEFINED PROGRAM)
    set(PROGRAM ST.EXE)
endif()
set(seen)
set(dups)
foreach(object IN LISTS OBJECTS)
    execute_process(COMMAND ${NM} --defined-only --extern-only --format=just-symbols ${object}
        OUTPUT_VARIABLE out RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${NM} failed on ${object}")
    endif()
    string(REPLACE "\n" ";" names "${out}")
    foreach(name IN LISTS names)
        # (and the sanitizers' own symbols in a sanitizer build: one set per object, by design)
        if(name STREQUAL "" OR name MATCHES "^(\.refptr\.)?_*(asan|odr_asan|ubsan|sancov)")
            continue()
        endif()
        if(name IN_LIST seen)
            list(APPEND dups ${name})
        else()
            list(APPEND seen ${name})
        endif()
    endforeach()
endforeach()
list(REMOVE_DUPLICATES dups)
list(SORT dups)
list(SORT ALLOWED)
if(NOT "${dups}" STREQUAL "${ALLOWED}")
    message(FATAL_ERROR "${PROGRAM}'s duplicate definitions are [${dups}], allowed [${ALLOWED}]")
endif()
message(STATUS "${PROGRAM}: only the allowed duplicates [${dups}]")
