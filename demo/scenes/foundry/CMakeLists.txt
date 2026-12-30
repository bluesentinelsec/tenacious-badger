# The foundry as a project of its own, built by badger, by an IDE, or by CMake with an
# installed badger. The studio plays the same scene as a demo (demo.cmake).
cmake_minimum_required(VERSION 3.25)
project(Foundry LANGUAGES C)
enable_testing()
find_package(TenaciousBadger REQUIRED CONFIG)
badger_project(SCREENS)

# NVIDIA's libraries for DLSS and Reflex go beside the program on Windows, with their
# licenses, where tools/fetch_streamline.py has put them. Without them it draws with the
# engine's own upscaler.
set(streamline "${CMAKE_CURRENT_SOURCE_DIR}/../../../vendor/streamline")
if(WIN32 AND EXISTS "${streamline}/version.txt")
    install(DIRECTORY "${streamline}/" DESTINATION streamline)
    install(FILES NVIDIA.txt DESTINATION .)
endif()
