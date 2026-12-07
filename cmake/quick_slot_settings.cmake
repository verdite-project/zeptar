# The save states' and quick saves' slot is remembered (docs/SAVE_STATES.md, "Keys and files"): F6 writes it into the
# settings file (save_slot, through settings_write) and the next run starts in it.
#   1. an older file without save_slot loads, in slot 1 (the default)
#   2. Shift+F6 (slot 0, the owner's) writes save_slot = 0 before [controls], with its comment; the file's other lines
#      stay
#   3. a new run reads it back: slot 0, and F2 quick saves into slot 0
#   4. F6 back to slot 1 (the default): the line and its comment leave the file (a key at its default stays out)
#   5. a file without the key, F6 then Shift+F6 (back at the default): the key stays out
#   6. out-of-range values clamp (42 -> 9, -3 -> 0); not a number is ignored (slot 1)
# ST_DATA_DIR is a folder of the test's own (the quick save goes there).
#
#   cmake -DEXE=shadowtower -DDIR=out -DDISC=... -P quick_slot_settings.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "quick_slot_settings: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR}/data)
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(ini ${DIR}/settings.ini)
set(old_file "# an older build's file, without the slot\nsettings_version = 2\nmsaa = 4\nvolume = 70\n\n[controls]\nforward = W, Up\n")

function(run step out_var)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --render-settings ${ini}
            ${ARGN}
        RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
    string(REPLACE "\r" "" out "${out}")
    file(WRITE ${DIR}/quick_slot_${step}.log "${out}")
    set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

function(want text step)
    foreach(w ${ARGN})
        string(FIND "${text}" "${w}" at)
        if(at LESS 0)
            message(FATAL_ERROR "quick_slot_settings (${step}): '${w}' is not in:\n${text}")
        endif()
    endforeach()
endfunction()

function(read_ini out_var)
    file(READ ${ini} text)
    string(REPLACE "\r" "" text "${text}")
    set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

# 1. an older file loads, in the default slot
file(WRITE ${ini} "${old_file}")
run(1 out --max-vblanks 30 --print-settings 1)
want("${out}" "old file" "[settings] save_slot = 1\n" "[settings] volume = 70\n")

# 2. Shift+F6: slot 0, written into the file
run(2 out --max-vblanks 120 --press 100:S-F6)
want("${out}" "Shift+F6" "Slot 0")
read_ini(text)
want("${text}" "Shift+F6's file" "\nsave_slot = 0\n" "# the slot of the save states" "# an older build's file"
    "\nmsaa = 4\n" "\nvolume = 70\n" "\nforward = W, Up\n")
string(FIND "${text}" "\nsave_slot = 0\n" slot_at)
string(FIND "${text}" "\n[controls]\n" controls_at)
if(slot_at GREATER controls_at)
    message(FATAL_ERROR "quick_slot_settings: save_slot is not before [controls]:\n${text}")
endif()

# 3. read back: slot 0, and F2 quick saves there
run(3 out --max-vblanks 1100 --print-settings 1 --press 1000:F2)
want("${out}" "read back" "[settings] save_slot = 0\n" "Quick saved: slot 0")
if(NOT EXISTS ${DIR}/data/quicksaves/quick0.stquick)
    message(FATAL_ERROR "quick_slot_settings: no quick0.stquick in ${DIR}/data/quicksaves:\n${out}")
endif()

# 4. F6 back to the default: the line and its comment leave the file again, the rest stays
run(4 out --max-vblanks 120 --press 100:F6)
read_ini(text)
want("${text}" "F6 to the default" "# an older build's file" "\nmsaa = 4\n" "\nvolume = 70\n" "\nforward = W, Up\n")
string(FIND "${text}" "save_slot" at)
string(FIND "${text}" "# the slot of the save states" at2)
if(NOT at LESS 0 OR NOT at2 LESS 0)
    message(FATAL_ERROR "quick_slot_settings: save_slot back at its default is still in the file:\n${text}")
endif()
run(4b out --max-vblanks 30 --print-settings 1)
want("${out}" "F6 to the default, read back" "[settings] save_slot = 1\n")

# 5. a file without the key, back at the default: the key stays out
file(WRITE ${ini} "${old_file}")
run(5 out --max-vblanks 130 --press 100:F6,110:S-F6)
want("${out}" "F6, Shift+F6" "Slot 2" "Slot 1")
read_ini(text)
string(FIND "${text}" "save_slot" at)
if(NOT at LESS 0)
    message(FATAL_ERROR "quick_slot_settings: save_slot at its default was written:\n${text}")
endif()

# 6. out of range clamps; not a number is ignored
foreach(case "42;9" "-3;0" "abc;1")
    list(GET case 0 value)
    list(GET case 1 slot)
    file(WRITE ${ini} "settings_version = 2\nsave_slot = ${value}\n")
    run(6 out --max-vblanks 30 --print-settings 1)
    want("${out}" "save_slot = ${value}" "[settings] save_slot = ${slot}\n")
endforeach()
want("${out}" "save_slot = abc" "ignoring save_slot = abc")
message("quick_slot_settings: the slot round-trips")
