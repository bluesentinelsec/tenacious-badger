cmake_minimum_required(VERSION 3.25)
project(carried_files LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A program that is one file: what it reads is packed and linked into it
# (badger_target_files()), and read through a VFS as files on disk are.
badger_example(carried_files SOURCES main.c WITHOUT ruby windowing rhi renderer gui)
foreach(target IN ITEMS carried_files carried_files_shared)
    if(TARGET ${target})
        badger_target_files(${target} NAME carried_files_archive FILES "texts=files")
    endif()
endforeach()

badger_example_test(carried_files reads_what_it_carries
    PROPERTIES PASS_REGULAR_EXPRESSION "^texts/greeting.txt: Carried inside the program")
