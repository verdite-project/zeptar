# The player menu's preview (docs/F1_MENU.md "Previewing a change"): tools/kbm/player_menu_preview.txt changes
# Texture Filter (a setting the picture shows) with the keys and the mouse about. The menu fades out at the first change,
# stays out through the key's release, a mouse move within the row and a second change, comes back at Down (a press
# that changes nothing), fades out again at Left and comes back when the mouse moves onto another row. Then a click on
# a list's choice (Anisotropic Filtering) fades it out, a move within the row the closed list left under the pointer keeps it
# out (and the focus on Anisotropic Filtering), and Down brings it back. Right at Movie Filter's last choice changes nothing and keeps
# it out. On Draw Distance's list with the keys, opening it again, moving in it, choosing and closing it keep the
# menu out; Down to another row brings it back.
#
#   cmake -DEXE=zeptar -DDIR=out -DDISC=... -DEVENTS=player_menu_preview.txt -P player_menu_preview_check.cmake
foreach(v EXE DIR DISC EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "player_menu_preview_check: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR}/data)
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(ini ${DIR}/settings.ini)
file(WRITE ${ini} "# player_menu_preview's\nfilter = bicubic\nfilter_picture = bilinear\n")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --max-vblanks 880 --renderer native
        --window 1280x720 --render-settings ${ini} --ui-open graphics --kbm-events ${EVENTS}
    OUTPUT_VARIABLE log ERROR_VARIABLE log)
file(WRITE ${DIR}/run.log "${log}")
# the changes, the focus and the preview, in order
string(REGEX MATCHALL "\\[menu\\] (filter(_2d|_picture)? = [a-z]+|texture_aa = [0-9]+|draw_distance = [0-9.]+|player menu: graphics, row [0-9]+|preview: [a-z ]+)" lines "${log}")
string(REPLACE "[menu] " "" lines "${lines}")
string(REPLACE "player menu: graphics, " "" lines "${lines}")
string(REPLACE ";" ", " text "${lines}")
message("${text}")
set(want "filter = sharp, row 5, preview: faded out, filter = bilinear, row 5, row 8, preview: back, row 5, "
    "filter = sharp, row 5, preview: faded out, preview: back, row 7, row 8, texture_aa = 2, row 8, "
    "preview: faded out, row 9, preview: back, row 10, filter_picture = sharp, row 10, preview: faded out, row 10, row 10, "
    "row 10, row 12, preview: back, row 13, draw_distance = 1.5, row 13, preview: faded out, row 13, row 13, "
    "draw_distance = 2, row 13, row 13, row 13, row 14, preview: back")
string(CONCAT want ${want})
if(NOT text STREQUAL want OR log MATCHES "RmlUi:")
    message(FATAL_ERROR "the preview was not\n  ${want}\nbut\n  ${text}\nor RmlUi complained (${DIR}/run.log)")
endif()
message("player_menu_preview: faded out at each change (keys and a list's choice), back at a press and at the mouse's move to another row")
