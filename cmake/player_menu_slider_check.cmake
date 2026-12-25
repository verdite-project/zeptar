# The player menu's sliders and the mouse (docs/F1_MENU.md "The mouse on a slider"): tools/kbm/player_menu_slider.txt
# drags Sound Effects' bar from 50% to off the bar, over other rows and back, and lets go away from it (31%); clicks
# Music's bar near its start (7%); clicks Movies and Voices' name (nothing changes). Run with a settings file of its
# own: each slider is saved once, on its release, and the file holds the values; the drag never moved the focus.
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -DEVENTS=player_menu_slider.txt -P player_menu_slider_check.cmake
foreach(v EXE DIR DISC EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "player_menu_slider_check: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR}/data)
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(ini ${DIR}/settings.ini)
file(WRITE ${ini} "# player_menu_slider's\nvolume = 100\n")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 800 --renderer native
        --window 1280x720 --render-settings ${ini} --ui-open audio --kbm-events ${EVENTS}
    OUTPUT_VARIABLE log ERROR_VARIABLE log)
file(WRITE ${DIR}/run.log "${log}")
string(REGEX MATCHALL "\\[menu\\] [a-z_]+ = [^\n]*" saves "${log}")
string(REPLACE ";" ", " saves_text "${saves}")
message("saved: ${saves_text}")
if(NOT saves STREQUAL "[menu] sfx_volume = 31;[menu] music_volume = 7")
    message(FATAL_ERROR "the saves were not sfx_volume 31 then music_volume 7, once each: ${saves_text} (${DIR}/run.log)")
endif()
string(REGEX MATCHALL "player menu: audio, row [0-9]+ \\([A-Za-z ]+\\)" focus "${log}")
string(REPLACE ";" ", " focus_text "${focus}")
string(REPLACE "player menu: audio, " "" focus_text "${focus_text}")
if(NOT focus_text STREQUAL "row 3 (Sound Effects), row 3 (Sound Effects), row 2 (Music), row 2 (Music), row 4 (Movies and Voices)"
   OR log MATCHES "RmlUi:")
    message(FATAL_ERROR "the focus was not Sound Effects through the drag, then Music, then Movies and Voices (${focus_text}),"
        " or RmlUi complained (${DIR}/run.log)")
endif()
file(READ ${ini} file_text)
if(NOT file_text MATCHES "\nsfx_volume = 31\n" OR NOT file_text MATCHES "\nmusic_volume = 7\n")
    message(FATAL_ERROR "the settings file does not hold the values:\n${file_text}")
endif()
message("player_menu_slider: saved once each, the file holds sfx_volume = 31 and music_volume = 7")
