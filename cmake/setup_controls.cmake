# Setup's Controls page (tools/kbm/setup_controls.txt): Input Device changes no setting; the layouts stepped through put
# their buttons in and turn twin sticks on, Original leaves them on until they are turned off. The file written has
# Original's buttons and still the player's keys, one of their own (Interact on J) among them.
#
#   cmake -DEXE=zeptar -DDISC=... -DDIR=out -DEVENTS=tools/kbm/setup_controls.txt -P setup_controls.cmake
foreach(v EXE DISC DIR EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "setup_controls: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(ini ${DIR}/settings.ini)
file(WRITE ${ini} "settings_version = 3\ncontroller_layout = souls\nstick_controls = tank\n[controls]\nversion = 2\nlayout = souls\ninteract = J, Pad a\n")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --renderer native
        --render-settings ${ini} --ui-open setup-controls --kbm-events ${EVENTS} --max-vblanks 580
    OUTPUT_FILE ${DIR}/run.log ERROR_FILE ${DIR}/run.log RESULT_VARIABLE r)
file(READ ${DIR}/run.log log)
if(NOT log MATCHES "controller_layout = souls_triggers\n.*controller_layout = souls\n.*controller_layout = classic\n.*stick_controls = tank\n")
    message(FATAL_ERROR "setup_controls: the layouts were not stepped through (${r}): ${DIR}/run.log")
endif()
file(READ ${ini} text)
foreach(want "controller_layout = classic" "stick_controls = tank" "layout = classic" "turn_left = Left, Pad dpleft"
        "right_hand = Mouse Left, Space, Pad y" "left_hand = Mouse Right, Left Ctrl, Pad x" "interact = J, Pad a")
    string(FIND "${text}" "\n${want}\n" at)
    if(at LESS 0)
        message(FATAL_ERROR "setup_controls: no '${want}' in ${ini}:\n${text}")
    endif()
endforeach()
