include(CMakePackageConfigHelpers)

if(TB_BUILD_SHARED_LIBRARY)
    set(tb_installed_libraries badger badger_static)
else()
    set(tb_installed_libraries badger_static)
endif()
install(TARGETS ${tb_installed_libraries} EXPORT TenaciousBadgerTargets
    RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
# badger-pack and badger-icon, which badger_target_files() and badger_project() run
# in a consumer's build.
if(PROJECT_IS_TOP_LEVEL)
    install(TARGETS badger-pack badger-icon EXPORT TenaciousBadgerTargets RUNTIME DESTINATION bin)
endif()
# badger, the command and the studio. Its shared library is the one above:
# beside the executable on Windows, and in lib/ on macOS and Linux, where the
# executable's rpath looks (cmake/DesktopExports.cmake).
if(TARGET badger_studio)
    install(TARGETS badger_studio RUNTIME DESTINATION bin)
    install(FILES "${PROJECT_BINARY_DIR}/bin/badger-runtime-source.txt" DESTINATION bin)
endif()
# The engine's shader libraries, beside the installed badger, which finds
# them there as any program that draws does. A consumer's program takes
# them from here with badger_target_shaders() (cmake/BadgerShaders.cmake).
if(TB_BUILD_SHADERS)
    file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/bin/Shaders")
    install(DIRECTORY "${PROJECT_BINARY_DIR}/bin/Shaders/" DESTINATION bin/Shaders
        FILES_MATCHING PATTERN "*.tbsl")
endif()
install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/badger" DESTINATION include)
install(FILES "${PROJECT_BINARY_DIR}/generated/badger/api.h"
    "${PROJECT_BINARY_DIR}/generated/badger/thread_storage.h"
    "${PROJECT_BINARY_DIR}/generated/badger/version.h" DESTINATION include/badger)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/NOTICE"
    DESTINATION .)
# The fonts the library carries are under licenses that travel with them (NOTICE).
install(DIRECTORY "${PROJECT_SOURCE_DIR}/resources/fonts/licenses/" DESTINATION licenses/fonts)
install(FILES "${PROJECT_SOURCE_DIR}/resources/fonts/README.md" DESTINATION licenses/fonts)
# So is mruby, which the library carries as its scripting runtime (NOTICE).
install(FILES "${PROJECT_SOURCE_DIR}/src/mruby/LICENSE" DESTINATION licenses/mruby)
if(WIN32 AND TB_WINDOWS_SELF_SIGN)
    install(FILES "${TB_SIGNING_DIRECTORY}/self-signing.cer"
        "${TB_SIGNING_DIRECTORY}/signing.json" DESTINATION .)
endif()
# What `badger package` signs a project's program with.
if(WIN32)
    install(FILES "${PROJECT_SOURCE_DIR}/scripts/windows/Sign-Binary.ps1"
        DESTINATION lib/cmake/TenaciousBadger)
endif()
install(EXPORT TenaciousBadgerTargets NAMESPACE TenaciousBadger::
    DESTINATION lib/cmake/TenaciousBadger)
configure_package_config_file("${PROJECT_SOURCE_DIR}/cmake/TenaciousBadgerConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/TenaciousBadgerConfig.cmake"
    INSTALL_DESTINATION lib/cmake/TenaciousBadger)
write_basic_package_version_file("${PROJECT_BINARY_DIR}/TenaciousBadgerConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMinorVersion)
install(FILES "${PROJECT_BINARY_DIR}/TenaciousBadgerConfig.cmake"
    "${PROJECT_BINARY_DIR}/TenaciousBadgerConfigVersion.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/BadgerPackageKey.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/BadgerModule.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/BadgerShaders.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/BadgerFiles.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/BadgerProject.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/badger_project.h.in"
    "${PROJECT_SOURCE_DIR}/cmake/badger_project.rc.in"
    DESTINATION lib/cmake/TenaciousBadger)
# The screens of tb_host_play(), and what asks for a laptop's faster GPU.
install(DIRECTORY "${PROJECT_SOURCE_DIR}/resources/host/"
    DESTINATION lib/cmake/TenaciousBadger/screens)
if(WIN32)
    install(FILES "${PROJECT_SOURCE_DIR}/src/platform/win32/gpu_preference.c"
        DESTINATION lib/cmake/TenaciousBadger)
endif()
# The icon of a project that names none.
install(FILES "${PROJECT_SOURCE_DIR}/resources/icons/badger.png"
    DESTINATION lib/cmake/TenaciousBadger RENAME badger_project.png)

if(MSVC)
    set_target_properties(badger_static PROPERTIES
        COMPILE_PDB_NAME badger_static
        COMPILE_PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib"
        COMPILE_PDB_OUTPUT_DIRECTORY_DEBUG "${PROJECT_BINARY_DIR}/lib")
    if(TB_BUILD_SHARED_LIBRARY)
        install(FILES "$<TARGET_PDB_FILE:badger>" DESTINATION lib CONFIGURATIONS Debug OPTIONAL)
    endif()
    install(FILES "${PROJECT_BINARY_DIR}/lib/badger_static.pdb"
        DESTINATION lib CONFIGURATIONS Debug OPTIONAL)
endif()
