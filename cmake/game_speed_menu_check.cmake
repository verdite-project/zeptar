# Game Speed in the player menu (docs/F1_MENU.md "The mouse on a slider"): tools/kbm/game_speed_menu.txt from 100%:
# Right twice (125, 150; a third changes nothing), a click on the bar between two presets (96), Right to the preset
# above (100), a press and a drag by a percent (110, then 111, saved once), Left twice (100, 75). Run with a settings
# file of its own, which then holds the last.
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -DEVENTS=game_speed_menu.txt -P game_speed_menu_check.cmake
foreach(v EXE DIR DISC EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "game_speed_menu_check: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR}/data)
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(ini ${DIR}/settings.ini)
file(WRITE ${ini} "# game_speed_menu's\nsettings_version = 3\ngame_speed = 100\n")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 800 --renderer native
        --window 1280x720 --render-settings ${ini} --ui-open gameplay --kbm-events ${EVENTS}
    OUTPUT_VARIABLE log ERROR_VARIABLE log)
file(WRITE ${DIR}/run.log "${log}")
string(REGEX MATCHALL "\\[menu\\] [a-z_]+ = [^\n\r]*" saves "${log}")
string(REGEX REPLACE "\\[menu\\] game_speed = " "" values "${saves}")
string(REPLACE ";" " " values "${values}")
if(NOT values STREQUAL "133 167 200 128 133 148 133 100" OR log MATCHES "RmlUi:")
    message(FATAL_ERROR "the speeds saved were not 133 167 200 128 133 148 133 100: ${values} (${DIR}/run.log)")
endif()
file(READ ${ini} text)
if(NOT text MATCHES "\ngame_speed = 100\n")
    message(FATAL_ERROR "the settings file does not hold game_speed = 100:\n${text}")
endif()
message("game_speed_menu: ${values}")
