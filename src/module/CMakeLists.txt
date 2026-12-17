# Native modules: C code that extends the runtime through its registries,
# linked in or loaded while the program runs (badger/module.h).
set(TB_MODULE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/module.c"
    CACHE INTERNAL "Native module sources")
target_sources(badger PRIVATE ${TB_MODULE_SOURCES})
target_sources(badger_static PRIVATE ${TB_MODULE_SOURCES})
