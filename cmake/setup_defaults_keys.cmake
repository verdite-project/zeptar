# Setup's Default Bindings stepped from Keyboard and Mouse past Keyboard Only to the controller's sets
# (tools/kbm/setup_defaults.txt): the file written has the last set's buttons and still the keyboard and mouse's keys, a
# key of the player's own (Interact on J) among them.
#
#   cmake -DEXE=zeptar -DDISC=... -DDIR=out -DEVENTS=tools/kbm/setup_defaults.txt -P setup_defaults_keys.cmake
foreach(v EXE DISC DIR EVENTS)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "setup_defaults_keys: ${v} is not set")
    endif()
endforeach()
file(MAKE_DIRECTORY ${DIR})
set(ENV{ST_DATA_DIR} ${DIR}/data)
set(ini ${DIR}/settings.ini)
file(WRITE ${ini} "settings_version = 3\n[controls]\nversion = 2\nscheme = keyboard_mouse\nlayout = souls\ninteract = J, Pad a\n")
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --skip-frontend --renderer native
        --render-settings ${ini} --ui-open setup-controls --kbm-events ${EVENTS} --max-vblanks 580
    OUTPUT_FILE ${DIR}/run.log ERROR_FILE ${DIR}/run.log RESULT_VARIABLE r)
file(READ ${ini} text)
foreach(want "layout = twin_stick" "turn_left = Left, Pad dpleft" "right_hand = Mouse Left, Pad y"
        "left_hand = Mouse Right, Pad x" "interact = J, Pad a")
    string(FIND "${text}" "\n${want}\n" at)
    if(at LESS 0)
        message(FATAL_ERROR "setup_defaults_keys: no '${want}' in ${ini}:\n${text}")
    endif()
endforeach()
