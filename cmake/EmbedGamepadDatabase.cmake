foreach(variable INPUT OUTPUT)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "EmbedGamepadDatabase.cmake needs -D${variable}=...")
    endif()
endforeach()

file(READ "${INPUT}" database)
string(REPLACE "\r\n" "\n" database "${database}")
string(REPLACE "\\" "\\\\" database "${database}")
string(REPLACE "\"" "\\\"" database "${database}")
string(REPLACE "\n" "\\n\"\n\"" database "${database}")

get_filename_component(output_directory "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${output_directory}")
string(RANDOM LENGTH 12 suffix)
set(temporary "${OUTPUT}.${suffix}.tmp")
file(WRITE "${temporary}"
    "/* Generated from the vendored SDL_GameControllerDB data. Do not edit. */\n"
    "const char tb_evdev_sdl_gamepad_database[] =\n\"${database}\";\n")
file(COPY_FILE "${temporary}" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${temporary}")
