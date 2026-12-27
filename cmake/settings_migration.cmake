# The settings file's format version and its migration (docs/M2_FEATURES.md, "The settings file"). Builds before
# settings_version 2 wrote renderer = oracle into every new file (their template's default, not a choice), so:
#   1. a file without settings_version: renderer = oracle reads as the default, native; its other keys as they are
#   2. a file with settings_version = 2: renderer = oracle is a choice, kept
#   3. an old file saved by the menu (a key changed): it gains settings_version = 3 (before its first key, before
#      [controls]) and its renderer line says native; the keys it lacked and that changed are added; read back
#   4. an old file where the menu chooses the oracle: kept as the oracle once the file is current
#   5. game_speed, until settings_version 3 in percent of the PS1's limit: 100, every file's default, stays 100 (now three
#      quarters of that); any other goes on at the speed it was; saved, the file says today's number, once
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -P settings_migration.cmake
foreach(v EXE DIR DISC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "settings_migration: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})

# an earlier build's file: its template's renderer = oracle, some keys changed, no settings_version
set(old_file "# Shadow Tower PC: the renderer's settings (docs/M2_FEATURES.md). key = value; '#' starts a comment.
# The command line's options (--msaa 8, --aspect 4:3, ...) win over this file.

# oracle (the reference renderer) or native (the PC renderer)
renderer = oracle
ps1_look = 0
msaa = 8
filter = sharp
ssao = 30
tick_rate = 15

[controls]
mouse_sensitivity = 1.000
forward = W, Up
")

function(want text step)
    foreach(w ${ARGN})
        string(FIND "${text}" "${w}" at)
        if(at LESS 0)
            message(FATAL_ERROR "settings_migration (${step}): '${w}' is not in:\n${text}")
        endif()
    endforeach()
endfunction()

# the settings as a run reads them (--print-settings 1)
function(read_back ini outvar)
    execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 30
            --render-settings ${ini} --print-settings 1
        RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
    string(REPLACE "\r" "" out "${out}")
    set(${outvar} "${out}" PARENT_SCOPE)
endfunction()

# 1. the old file: renderer = oracle is the template's, read as native; the file itself only read. tick_rate (until
# 12-19) is no key any more: ignored
set(ini ${DIR}/settings_old.ini)
file(WRITE ${ini} "${old_file}")
read_back(${ini} out)
want("${out}" "old file" "[settings] renderer = native\n" "[settings] msaa = 8\n" "[settings] filter = sharp\n"
    "[settings] ssao = 30\n" "[settings] game_speed = 133\n" "forward = W, Up" "renderer = oracle read as the default")
file(READ ${ini} text)
if(NOT text STREQUAL old_file)
    message(FATAL_ERROR "settings_migration: a run that only read the file changed it:\n${text}")
endif()
# renderer = native in an old file: as it is
string(REPLACE "renderer = oracle" "renderer = native" old_native "${old_file}")
file(WRITE ${DIR}/settings_old_native.ini "${old_native}")
read_back(${DIR}/settings_old_native.ini out)
want("${out}" "old file, native" "[settings] renderer = native\n")

# 2. a current file: renderer = oracle is a choice
file(WRITE ${DIR}/settings_v2.ini "settings_version = 2\nrenderer = oracle\nmsaa = 2\n")
read_back(${DIR}/settings_v2.ini out)
# (and the defaults of keys it does not have: the game's speed, the PS1's in a run without a window, the sharp filter)
want("${out}" "current file" "[settings] renderer = oracle\n" "[settings] msaa = 2\n" "[settings] game_speed = 133\n"
    "[settings] filter = sharp\n")

# 3. the old file saved by the menu: the keys the owner's sparse file of 2026-12-06 lacked, changed
file(WRITE ${ini} "${old_file}")
set(sets "100:ssao=40,110:smooth_shading=0,120:texture_deband=0,140:texture_aa=8")
string(APPEND sets ",160:auto_key=0,170:fov=70")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 300
        --render-settings ${ini} --ui-set ${sets}
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/settings_migration_3.log ERROR_FILE ${DIR}/settings_migration_3.log)
file(READ ${ini} text)
string(REPLACE "\r" "" text "${text}")
want("${text}" "saved" "\nsettings_version = 3\n" "\nrenderer = native\n" "\nmsaa = 8\n" "\nssao = 40\n"
    "\nsmooth_shading = 0\n" "\ntexture_deband = 0\n" "\ntexture_aa = 8\n"
    "\nauto_key = 0\n" "\nfov = 70\n" "\nforward = W, Up\n" "# Shadow Tower PC: the renderer's settings")
string(FIND "${text}" "settings_version" version_at)
string(FIND "${text}" "\nrenderer =" renderer_at)
string(FIND "${text}" "[controls]" controls_at)
if(version_at GREATER renderer_at OR controls_at LESS renderer_at)
    message(FATAL_ERROR "settings_migration: settings_version is not the first key, before [controls]:\n${text}")
endif()
read_back(${ini} out)
want("${out}" "saved, read back" "[settings] renderer = native\n" "[settings] ssao = 40\n"
    "[settings] smooth_shading = 0\n" "[settings] texture_deband = 0\n"
    "[settings] texture_aa = 8\n" "[settings] auto_key = 0\n" "[settings] fov = 70\n")
string(FIND "${out}" "read as the default" at)
if(NOT at LESS 0)
    message(FATAL_ERROR "settings_migration: the saved file still reads as an old one:\n${out}")
endif()

# 4. the old file, the oracle chosen in the menu: a choice once the file is current
file(WRITE ${ini} "${old_file}")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 200
        --render-settings ${ini} --ui-set 100:renderer=oracle
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/settings_migration_4.log ERROR_FILE ${DIR}/settings_migration_4.log)
file(READ ${ini} text)
string(REPLACE "\r" "" text "${text}")
want("${text}" "oracle chosen" "\nsettings_version = 3\n" "\nrenderer = oracle\n")
read_back(${ini} out)
want("${out}" "oracle chosen, read back" "[settings] renderer = oracle\n")
message("${text}")

# 5. the game's speed
foreach(pair 100:100 75:100 60:80 125:167 150:200 90:120)
    string(REPLACE ":" ";" pair ${pair})
    list(GET pair 0 old)
    list(GET pair 1 new)
    file(WRITE ${DIR}/settings_speed.ini "settings_version = 2\ngame_speed = ${old}\n")
    read_back(${DIR}/settings_speed.ini out)
    want("${out}" "game_speed ${old} of version 2" "[settings] game_speed = ${new}\n")
endforeach()
file(WRITE ${DIR}/settings_speed.ini "settings_version = 3\ngame_speed = 125\n")
read_back(${DIR}/settings_speed.ini out)
want("${out}" "game_speed of version 3" "[settings] game_speed = 125\n")
file(WRITE ${ini} "settings_version = 2\nmsaa = 2\ngame_speed = 125\n")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 200
        --render-settings ${ini} --ui-set 100:msaa=4
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/settings_migration_5.log ERROR_FILE ${DIR}/settings_migration_5.log)
file(READ ${ini} text)
string(REPLACE "\r" "" text "${text}")
want("${text}" "game_speed saved" "settings_version = 3\n" "\nmsaa = 4\n" "\ngame_speed = 167\n")
read_back(${ini} out)
want("${out}" "game_speed saved, read back" "[settings] game_speed = 167\n")
