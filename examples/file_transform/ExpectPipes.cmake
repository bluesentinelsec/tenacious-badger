# Runs file_transform with files as its standard input and standard output,
# and checks that the bytes pass as they are.
#
#   PROGRAM  The program.
#   ENCODED  A file of Base64 whose nine bytes hold a zero, a line feed, a
#            carriage return and line feed, and an end-of-file character:
#            what a stream opened as text would change or stop at.
#   WORK     A directory for what the program writes.
#
# The Base64 is decoded from standard input to standard output, which must
# give exactly nine bytes: a line ending translated on the way out would
# give more. Those bytes are then encoded from standard input, which must
# give the Base64 again: a line ending translated on the way in, or an
# end-of-file character taken for the end, would give other text.
set(decoded_size 9)

file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${PROGRAM}" base64 --decode
    INPUT_FILE "${ENCODED}" OUTPUT_FILE "${WORK}/decoded.bin"
    RESULT_VARIABLE result ERROR_VARIABLE diagnostic TIMEOUT 60)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "decoding exited with '${result}': ${diagnostic}")
endif()
file(SIZE "${WORK}/decoded.bin" size)
if(NOT size EQUAL decoded_size)
    message(FATAL_ERROR "decoding wrote ${size} bytes to standard output, not ${decoded_size}")
endif()

execute_process(COMMAND "${PROGRAM}" base64
    INPUT_FILE "${WORK}/decoded.bin" OUTPUT_FILE "${WORK}/encoded.base64"
    RESULT_VARIABLE result ERROR_VARIABLE diagnostic TIMEOUT 60)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "encoding exited with '${result}': ${diagnostic}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${ENCODED}" "${WORK}/encoded.base64"
    RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    file(READ "${WORK}/encoded.base64" encoded HEX)
    message(FATAL_ERROR "the bytes read from standard input are not the bytes that were "
        "written: encoded again they are ${encoded}")
endif()
