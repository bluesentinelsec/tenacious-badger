# tb_bench times the public operations of the foundation modules and prints a
# line for each case. Add the benchmarks of a new module to the sources here,
# and its entry point to harness/tb_bench.h and harness/tb_bench.c.
add_executable(tb_bench
    main.c
    harness/tb_bench.c
    harness/tb_bench_memory.c
    codec/base64_bench.c
    codec/block_compression_bench.c
    codec/chacha20_bench.c
    codec/checksum_bench.c
    codec/deflate_bench.c
    codec/sha256_bench.c
    codec/tar_bench.c
    codec/zip_bench.c
    codec/package_bench.c
    codec/inflate_bench.c
    core/ap_bench.c
    core/array_bench.c
    core/atom_bench.c
    core/bit_bench.c
    core/cli_bench.c
    core/decimal_bench.c
    core/diagnostics_bench.c
    core/fmt_bench.c
    core/frame_memory_bench.c
    core/fs_bench.c
    core/hash_bench.c
    core/math_bench.c
    core/memory_bench.c
    core/pool_bench.c
    core/ring_bench.c
    core/rng_bench.c
    core/sort_bench.c
    core/stream_bench.c
    core/table_bench.c
    core/strings_bench.c
    core/regex_bench.c
    core/edit_bench.c
    core/repl_bench.c
    core/text_bench.c
    core/text_units_bench.c
    core/xp_bench.c
    gui/gui_bench.c
    # The level editor, the demo's own, which the GUI's benchmark times.
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_world.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_edit.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_file.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_console.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_assets.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_timeline.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_editor.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_gallery.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/editor_viewport.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/editor_hierarchy.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/editor_inspector.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/editor_assets.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/editor_console.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/editor_timeline.c"
    # The RPG interface demo's game and screens, which the GUI's scenes of a
    # game's interface are.
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_state.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_screens.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_hud.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_inventory.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_pages.c"
    jobs/jobs_bench.c
    layers/layers_bench.c
    media/png_bench.c
    render/canvas_bench.c
    render/draws_bench.c
    render/mesh_levels_bench.c
    scale/json_scale.c
    scale/registry_scale.c
    scale/sound_scale.c
    scale/stream_scale.c
    scale/vfs_scale.c
    serialize/json_bench.c
    serialize/xml_bench.c
    audio/dsp_bench.c
    audio/effect_bench.c
    audio/midi_bench.c
    audio/mixer_bench.c
    audio/band_bench.c
    audio/sequence_bench.c
    audio/sound_graph_bench.c
    audio/instrument_bench.c
    music/musicxml_bench.c
    vfs/vfs_bench.c
    platform/atomic_bench.c
    platform/native_bench.c
    platform/thread_bench.c
    platform/time_bench.c)

# What the benchmarks ask of the system itself (platform/native.h): what the
# process has cost, and the native calls that the platform's primitives are
# measured beside. Each platform's are in a directory of its own, chosen here
# as the engine's adapter is, so that no benchmark asks which platform it is
# on. A platform with no adapter has no rival, and says so.
include("${PROJECT_SOURCE_DIR}/cmake/PlatformAdapter.cmake")
tb_select_platform_adapter("${CMAKE_SYSTEM_NAME}" "${TB_USE_DEFAULT_PLATFORM_ADAPTER}"
    tb_bench_platform)
if(tb_bench_platform STREQUAL "win32")
    target_sources(tb_bench PRIVATE platform/win32/native_win32.c)
elseif(tb_bench_platform STREQUAL "linux")
    target_sources(tb_bench PRIVATE platform/posix/native_posix.c platform/linux/native_linux.c)
elseif(tb_bench_platform STREQUAL "macos")
    target_sources(tb_bench PRIVATE platform/posix/native_posix.c platform/macos/native_macos.c)
else()
    target_sources(tb_bench PRIVATE platform/none/native_none.c)
endif()
target_include_directories(tb_bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/harness"
    "${CMAKE_CURRENT_SOURCE_DIR}/platform"
    "${CMAKE_CURRENT_SOURCE_DIR}/layers"
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui"
    # The streams that the decompression tests decode are what it times.
    "${PROJECT_SOURCE_DIR}/tests/codec")
# The shared library, as badger and games use it: the calls that are timed
# cross the same boundary as theirs.
target_link_libraries(tb_bench PRIVATE TenaciousBadger::badger)
tb_configure_target(tb_bench)

# Timings are not tested: no machine that runs the tests is quiet enough. What
# is tested is that every benchmark still runs, at a small size, so that a
# change to a module cannot leave its benchmark broken.
if(TB_BUILD_TESTS)
    add_test(NAME benchmarks.every_case_runs COMMAND tb_bench --quick)
    # The workloads at scale, at a small size: a few hundred entries and a
    # buffer's worth of bytes, so that they stay alive without their cost.
    add_test(NAME benchmarks.every_case_at_scale_runs COMMAND tb_bench --quick --scale)
    # The other ways of printing and of counting, over a few modules: one with
    # cases that are compared, one on several threads, and the GUI, which
    # reports frames it timed itself. Every case has run once above already.
    add_test(NAME benchmarks.cases_run_as_records
        COMMAND tb_bench --quick --json memory native jobs gui)
    add_test(NAME benchmarks.cases_run_with_their_bytes_counted
        COMMAND tb_bench --quick --memory memory native jobs)
    add_test(NAME benchmarks.the_statistics_give_the_known_answers COMMAND tb_bench --self-test)
    add_test(NAME benchmarks.an_unknown_module_is_a_usage_error COMMAND tb_bench no_such_module)
    set_tests_properties(benchmarks.an_unknown_module_is_a_usage_error PROPERTIES
        WILL_FAIL TRUE)
endif()
