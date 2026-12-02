# The native metadata of the exported application, badger, and of the engine
# library it ships with; and where the library is built, so that badger finds
# it at a path relative to itself, in the build tree and in an export alike
# (tools/package_desktop.py, docs/releasing.md). Included after the targets
# exist.
configure_file("${PROJECT_SOURCE_DIR}/resources/desktop-metadata.json.in"
    "${PROJECT_BINARY_DIR}/desktop-metadata.json" @ONLY)

if(WIN32)
    # Version resources and the icon: the library's, and badger's, whose CMake
    # target is badger_studio since `badger` is the library's.
    foreach(target badger badger_studio burrow)
        if(NOT TARGET ${target})
            continue()
        endif()
        if(target STREQUAL "badger")
            set(TB_RESOURCE_DESCRIPTION "Tenacious Badger Runtime")
            set(TB_RESOURCE_FILENAME "badger.dll")
            set(TB_RESOURCE_TYPE VFT_DLL)
        elseif(target STREQUAL "badger_studio")
            set(TB_RESOURCE_DESCRIPTION "Tenacious Badger Studio")
            set(TB_RESOURCE_FILENAME "badger.exe")
            set(TB_RESOURCE_TYPE VFT_APP)
        else()
            set(TB_RESOURCE_DESCRIPTION "Burrow")
            set(TB_RESOURCE_FILENAME "burrow.exe")
            set(TB_RESOURCE_TYPE VFT_APP)
        endif()
        configure_file("${PROJECT_SOURCE_DIR}/resources/windows/version.rc.in"
            "${PROJECT_BINARY_DIR}/generated/${target}.rc" @ONLY)
        target_sources(${target} PRIVATE "${PROJECT_BINARY_DIR}/generated/${target}.rc")
    endforeach()
elseif(APPLE)
    # badger is a plain executable in the build tree, run from a terminal as
    # any command line tool is; the export assembles Badger.app around it,
    # with the library in Contents/Frameworks. It looks there first, then in
    # lib/ beside itself, where the build puts the library.
    if(TARGET badger_studio)
        set_target_properties(badger_studio PROPERTIES
            BUILD_WITH_INSTALL_RPATH TRUE
            INSTALL_RPATH "@executable_path/../Frameworks;@executable_path/lib")
    endif()
    configure_file("${PROJECT_SOURCE_DIR}/resources/macos/Info.plist.in"
        "${PROJECT_BINARY_DIR}/generated/Info.plist" @ONLY)
    set(library_directory "${PROJECT_BINARY_DIR}/bin/lib")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    foreach(target badger_studio burrow)
        if(TARGET ${target})
            set_target_properties(${target} PROPERTIES
                BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN/lib")
        endif()
    endforeach()
    set(library_directory "${PROJECT_BINARY_DIR}/bin/lib")
    configure_file("${PROJECT_SOURCE_DIR}/resources/linux/badger.desktop.in"
        "${PROJECT_BINARY_DIR}/generated/${TB_APP_ID}.desktop" @ONLY)
    configure_file("${PROJECT_SOURCE_DIR}/resources/linux/badger.metainfo.xml.in"
        "${PROJECT_BINARY_DIR}/generated/${TB_APP_ID}.metainfo.xml" @ONLY)
endif()

if(DEFINED library_directory)
    set_target_properties(badger PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${library_directory}")
    foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        set_target_properties(badger PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY_${config} "${library_directory}")
    endforeach()
endif()
