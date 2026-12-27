# The F1 menu's settings (docs/F1_MENU.md, "Tests") and the settings file's layout (docs/M2_FEATURES.md, "The
# settings file"), over a copy of tools/state_tests/menu_settings.ini, which an earlier build's save left broken:
# general keys after its [controls] section.
#   1. a run reads the copy as it is (--print-settings 1): the general keys after [controls] load (the owner's
#      file of 2026-12-05: ssao, darkness, ... came back at their defaults), the [controls] keys too
#   2. a run changes settings as the menu does (--ui-set: every family of general keys, then two [controls] keys as
#      the Controls tab changes them). The file must then hold the new values on the same lines, keep its comments,
#      its other keys and its unknown keys, gain the changed keys it lacked, and have every general key (the moved
#      ones too) before its one [controls] section
#      The settings that went (sharpness, menu_mouse) are read without a word and left out
#   3. a new run reads it back: every value round-trips
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -DSRC=tools/state_tests/menu_settings.ini -P menu_settings.cmake
foreach(v EXE DIR DISC SRC)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "menu_settings: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ini ${DIR}/menu_settings.ini)
configure_file(${SRC} ${ini} COPYONLY)

# out must hold each "[settings] key = value" (general keys) or "key = value" line ([controls]) of the list
function(want_printed out step)
    foreach(want ${ARGN})
        string(FIND "${out}" "${want}\n" at)
        if(at LESS 0)
            message(FATAL_ERROR "menu_settings (${step}): '${want}' is not what was read:\n${out}")
        endif()
    endforeach()
endfunction()

# 1. the broken file reads as meant
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 30
        --render-settings ${ini} --print-settings 1
    RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(REPLACE "\r" "" out "${out}")
# (and its renderer = oracle, without settings_version: an earlier build's template line, read as native)
want_printed("${out}" "the broken file" "[settings] renderer = native" "[settings] ssao = 75" "[settings] darkness = 60"
    "[settings] msaa = 4" "[settings] draw_distance = 2" "forward = W, Up" "back = S, Down")

# 2. the menu's saves: render settings (each family), then the controls
set(sets "100:msaa=8,115:filter=3point,130:volume=40,145:renderer=native,160:aspect=16:9,175:show_fps=1")
string(APPEND sets ",190:ui_scale=130,220:fog_shape=radial,235:vignette=30,250:darkness=55")
string(APPEND sets ",265:controls.forward=I,280:controls.mouse_sensitivity=2.5")
string(APPEND sets ",295:automap=1,310:automap_minimap_corner=3,340:automap_cheat_ids=1,355:automap_cheat_secrets=1")
string(APPEND sets ",370:automap_trail=recent")
string(APPEND sets ",390:crt=custom,392:crt_scanlines=70,394:crt_mask_kind=slot")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 400
        --render-settings ${ini} --ui-set ${sets}
    RESULT_VARIABLE r OUTPUT_FILE ${DIR}/menu_settings_1.log ERROR_FILE ${DIR}/menu_settings_1.log)
file(READ ${ini} text)
string(REPLACE "\r" "" text "${text}")
foreach(want "# the menu's test file" "\nsettings_version = 2\n" "msaa = 8  # a comment after the value" "filter = 3point\n" "renderer = native\n"
        "not_a_key = 1" "# a comment menu_pause shared\nshow_fps = 1\n" "not_a_key_either = 2" "draw_distance = 2" "volume = 40\n" "aspect = 16:9\n"
        "\nforward = I, Up\n" "\nmouse_sensitivity = 2.500\n" "\nback = S, Down\n"
        "automap = 1\n" "automap_minimap_corner = 3\n"
        "automap_cheat_ids = 1\n" "automap_cheat_secrets = 1\n" "automap_trail = recent\n"
        "crt = custom\n" "crt_scanlines = 70\n" "crt_mask_kind = slot\n")
    string(FIND "${text}" "${want}" at)
    if(at LESS 0)
        message(FATAL_ERROR "menu_settings: '${want}' is not in the written file:\n${text}")
    endif()
endforeach()
# the retired keys (render.c, retired_keys), a general one with its comment and one of [controls], are out
foreach(gone sharpness menu_mouse "menu_pause =" "a retired key's comment")
    if(text MATCHES "${gone}")
        message(FATAL_ERROR "menu_settings: '${gone}' is still in the written file:\n${text}")
    endif()
endforeach()
# the layout: the general keys (each once), then the one [controls] section
string(FIND "${text}" "\n[controls]\n" controls_at)
string(FIND "${text}" "[controls]" controls_last REVERSE)
math(EXPR controls_header "${controls_at} + 1")
if(controls_at LESS 0 OR NOT controls_last EQUAL controls_header)
    message(FATAL_ERROR "menu_settings: not one [controls] section:\n${text}")
endif()
foreach(key renderer msaa filter draw_distance not_a_key not_a_key_either volume aspect show_fps ui_scale
        fog_shape vignette darkness ssao)
    string(FIND "${text}" "\n${key} =" first)
    string(FIND "${text}" "\n${key} =" last REVERSE)
    if(first LESS 0 OR NOT first EQUAL last OR first GREATER controls_at)
        message(FATAL_ERROR "menu_settings: ${key} is not once before [controls] in the written file:\n${text}")
    endif()
endforeach()

# 3. read back by a new run
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 60
        --render-settings ${ini} --print-settings 1
    RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(REPLACE "\r" "" out "${out}")
string(FIND "${out}" "native: modern; msaa 8, supersample 1, aspect 1.778, scale 0, filter 3point, texture aa 4" at)
if(at LESS 0)
    message(FATAL_ERROR "menu_settings: the written file does not read back:\n${out}")
endif()
want_printed("${out}" "read back" "[settings] renderer = native" "[settings] msaa = 8" "[settings] filter = 3point"
    "[settings] aspect = 16:9" "[settings] draw_distance = 2" "[settings] volume = 40" "[settings] show_fps = 1"
    "[settings] ui_scale = 130" "[settings] fog_shape = radial" "[settings] vignette = 30"
    "[settings] darkness = 55" "[settings] ssao = 75" "forward = I, Up" "back = S, Down"
    "mouse_sensitivity = 2.500" "[settings] automap_trail = recent"
    "[settings] crt = custom" "[settings] crt_scanlines = 70" "[settings] crt_mask_kind = slot" "[settings] crt_mask = 30")
message("${text}")
