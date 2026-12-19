# Applications: a profile for each kind of program, and the runner that opens
# what a profile needs and runs it (badger/app.h).
set(TB_APP_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/app.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/app_none.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/app_profile.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/app_profiles.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/app_terminal.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/app_window.c"
    CACHE INTERNAL "Application runner sources")
target_sources(badger PRIVATE ${TB_APP_SOURCES})
target_sources(badger_static PRIVATE ${TB_APP_SOURCES})
