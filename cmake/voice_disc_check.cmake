# The words of one disc, the voices of the other (docs/DISCS.md): a talk's sound with DISC and the voice disc VOICES is
# the one with VOICES alone, to the last sample.
#   cmake -DEXE=zeptar -DDISC=... -DVOICES=... -DDIR=... -P voice_disc_check.cmake
file(MAKE_DIRECTORY ${DIR})
set(talk --headless --render-settings none --start st --teleport 44:1 --max-vblanks 1500)
execute_process(
    COMMAND ${EXE} --disc ${DISC} --voices-from ${VOICES} ${talk} --dump-audio ${DIR}/both.wav
    OUTPUT_FILE ${DIR}/both.log ERROR_FILE ${DIR}/both.log)
execute_process(
    COMMAND ${EXE} --disc ${VOICES} ${talk} --dump-audio ${DIR}/voices.wav
    OUTPUT_FILE ${DIR}/voices.log ERROR_FILE ${DIR}/voices.log)
file(SHA256 ${DIR}/both.wav both)
file(SHA256 ${DIR}/voices.wav voices)
file(READ ${DIR}/both.log log)
if(NOT log MATCHES "the voices are ")
    message(FATAL_ERROR "no voice disc: ${DIR}/both.log")
endif()
if(NOT both STREQUAL voices)
    message(FATAL_ERROR "the talk does not sound as the voice disc's: ${DIR}/both.wav, ${DIR}/voices.wav")
endif()
message(STATUS "the talk sounds as the voice disc's")
