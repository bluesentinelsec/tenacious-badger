# Embeds the files of a directory of tests/data that match a glob ("**/" to
# look at any depth), as the array
# NAME of tb_test_file (see support/test_data.h), in the C source that OUTPUT
# names, to add to a test executable's sources. Several executables share the
# source, so one target makes it, and each of them waits for that target: with
# Makefiles, executables that each ran the command would race to write it.
#
# A directory that is absolute is taken as it is, in place of one of tests/data.
function(tb_embed_test_data output name directory pattern)
    if(IS_ABSOLUTE "${directory}")
        set(source_directory "${directory}")
    else()
        set(source_directory "${CMAKE_CURRENT_SOURCE_DIR}/data/${directory}")
    endif()
    if(pattern MATCHES "^\\*\\*/(.*)$")
        file(GLOB_RECURSE files CONFIGURE_DEPENDS "${source_directory}/${CMAKE_MATCH_1}")
    else()
        file(GLOB files CONFIGURE_DEPENDS "${source_directory}/${pattern}")
    endif()
    set(source "${CMAKE_CURRENT_BINARY_DIR}/test_data/${name}.c")
    add_custom_command(OUTPUT "${source}"
        COMMAND "${CMAKE_COMMAND}" "-DOUTPUT=${source}" "-DNAME=${name}"
            "-DDIRECTORY=${source_directory}" "-DPATTERN=${pattern}"
            -P "${PROJECT_SOURCE_DIR}/cmake/EmbedTestData.cmake"
        DEPENDS ${files} "${PROJECT_SOURCE_DIR}/cmake/EmbedTestData.cmake"
        COMMENT "Embedding test data ${directory}/${pattern}"
        VERBATIM)
    add_custom_target(${name}_data DEPENDS "${source}")
    set_property(GLOBAL APPEND PROPERTY TB_TEST_DATA_TARGETS ${name}_data)
    set(${output} "${source}" PARENT_SCOPE)
endfunction()

# JSONTestSuite's parsing corpus (MIT; see data/jsontestsuite/README.md).
tb_embed_test_data(TB_JSON_SUITE_SOURCE tb_json_suite_files jsontestsuite/test_parsing "*.json")

# Archives that GNU tar, bsdtar, and Python wrote (tools/make_tar_test_data.py).
tb_embed_test_data(TB_TAR_DATA_SOURCE tb_tar_files tar "*.tar*")

# Archives that Python, bsdtar, and .NET wrote (tools/make_zip_test_data.py).
tb_embed_test_data(TB_ZIP_DATA_SOURCE tb_zip_files zip "*.zip")

# PNG files that Python's zlib, WIC and GDI+ wrote (tools/make_png_test_data.py).
tb_embed_test_data(TB_PNG_DATA_SOURCE tb_png_files png "*.png")

# JPEG files that libjpeg wrote (tools/make_jpeg_test_data.py).
tb_embed_test_data(TB_JPEG_DATA_SOURCE tb_jpeg_files jpeg "*.jpg")

# Lead sheets and what is played of them (see data/musicxml/README.md).
tb_embed_test_data(TB_MUSICXML_DATA_SOURCE tb_musicxml_files musicxml "*.*")

# A score with one of everything that is read of scores, to write it and read it again.
tb_embed_test_data(TB_MUSICXML_WRITE_DATA_SOURCE tb_musicxml_write_files musicxml_write
    "*.musicxml")

# A model of Kenney's Platformer Kit, CC0, and its texture (see data/gltf/README.md).
tb_embed_test_data(TB_GLTF_DATA_SOURCE tb_gltf_files gltf "**/*.[gp][ln][bg]")

# Fonts of the author's font pack, under the licenses beside them (see data/fonts/README.md).
tb_embed_test_data(TB_FONT_DATA_SOURCE tb_font_files fonts "*.ttf")

# Shaders, and what DXC reports for them (tools/shader_reflection_goldens.py).
tb_embed_test_data(TB_SHADER_REFLECTION_SOURCE tb_shader_reflection_files shader_reflection "*")

# mruby's own Ruby test suites, with upstream's assertion library (MIT; see
# data/mruby/README.md).
tb_embed_test_data(TB_MRUBY_CORE_SOURCE tb_mruby_core_files mruby/core "*.rb")
tb_embed_test_data(TB_MRUBY_GEM_SOURCE tb_mruby_gem_files mruby/gems "*/*.rb")
tb_embed_test_data(TB_MRUBY_SUPPORT_SOURCE tb_mruby_support_files mruby/support "*.rb")
# The scripts, and the scenes that run them, of the tests of badger/script.h:
# Ruby in files of its own, so that the Ruby style check reads it.
tb_embed_test_data(TB_SCRIPT_DATA_SOURCE tb_script_test_files script "**/*")
# The engine's own Ruby tests of its runtime, in upstream's form.
tb_embed_test_data(TB_MRUBY_ENGINE_SOURCE tb_mruby_engine_files mruby/engine "*.rb")
# The Ruby formatter's golden pairs: each input, and the layout it must have.
tb_embed_test_data(TB_RUBY_FORMAT_INPUT_SOURCE tb_ruby_format_inputs ruby_format "*.input")
tb_embed_test_data(TB_RUBY_FORMAT_EXPECTED_SOURCE tb_ruby_format_expected ruby_format "*.expected")
# Every Ruby file of the project, which the formatter must format idempotently
# and without changing what it does: the demos', the runtime's, the tests'.
tb_embed_test_data(TB_RUBY_DEMO_SOURCE tb_ruby_demo_files "${PROJECT_SOURCE_DIR}/demo" "**/*.rb")
tb_embed_test_data(TB_RUBY_RUNTIME_SOURCE tb_ruby_runtime_files "${PROJECT_SOURCE_DIR}/src" "**/*.rb")
tb_embed_test_data(TB_RUBY_TEST_DATA_SOURCE tb_ruby_test_data_files "${CMAKE_CURRENT_SOURCE_DIR}/data" "**/*.rb")
# Bytecode for the tests of mruby's loader: badger-mrbc compiles a program to
# a C array, as the build compiles mrblib (src/mruby/CMakeLists.txt).
if(TB_MRBC)
    set(tb_test_mrbc "${TB_MRBC}")
else()
    set(tb_test_mrbc badger-mrbc)
endif()
set(TB_MRUBY_LOADER_PROGRAM "${CMAKE_CURRENT_SOURCE_DIR}/data/mruby/bytecode/loader_program.rb")
set(TB_MRUBY_LOADER_BYTECODE "${CMAKE_CURRENT_BINARY_DIR}/test_data/tb_mruby_loader_bytecode.c")
# badger-mrbc writes into it, and Makefiles do not make an output's directory.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test_data")
add_custom_command(OUTPUT "${TB_MRUBY_LOADER_BYTECODE}"
    COMMAND ${tb_test_mrbc} "${TB_MRUBY_LOADER_BYTECODE}" tb_mruby_loader_bytecode
        "${TB_MRUBY_LOADER_PROGRAM}"
    DEPENDS "${TB_MRUBY_LOADER_PROGRAM}" ${tb_test_mrbc}
    COMMENT "Compiling the loader tests' program to mruby bytecode"
    VERBATIM)
add_custom_target(tb_mruby_loader_bytecode_data DEPENDS "${TB_MRUBY_LOADER_BYTECODE}")
set_property(GLOBAL APPEND PROPERTY TB_TEST_DATA_TARGETS tb_mruby_loader_bytecode_data)

# The cases of the embedded fonts expect what TB_EMBED_FONTS chose.
set(tb_embed_fonts_modes all defaults none)
list(FIND tb_embed_fonts_modes "${TB_EMBED_FONTS}" tb_embed_fonts_mode)
set_source_files_properties(font/font_catalog_test.c PROPERTIES
    COMPILE_DEFINITIONS "TB_TEST_EMBED_FONTS=${tb_embed_fonts_mode}")

# Every test case of the project, in one executable: tb_tests. Add the source
# of a new test here. Suites are named <module>_<feature>, so one pattern
# selects a module (tb_tests "core_*") or a feature (tb_tests "core_sum.*").
set(TB_TEST_CASE_SOURCES
    codec/base64_test.c
    codec/block_compression_test.c
    codec/chacha20_test.c
    codec/checksum_test.c
    codec/deflate_test.c
    codec/inflate_test.c
    builder/pack_test.c
    codec/package_test.c
    codec/sha256_test.c
    codec/tar_test.c
    ${TB_TAR_DATA_SOURCE}
    codec/zip_test.c
    ${TB_ZIP_DATA_SOURCE}
    core/allocator_test.c
    core/ap_test.c
    core/arena_test.c
    core/reserved_arena_test.c
    core/array_test.c
    core/assert_test.c
    core/atom_test.c
    core/bit_test.c
    core/cancel_test.c
    core/cli_test.c
    core/cli_benchmark_test.c
    core/color_test.c
    core/command_test.c
    core/license_test.c
    core/naming_test.c
    core/engine_version_test.c
    core/semver_test.c
    core/decimal_test.c
    core/fraction_test.c
    core/environment_test.c
    core/exclusive_test.c
    core/fatal_test.c
    core/fmt_test.c
    core/frame_memory_test.c
    core/fs_test.c
    core/geometry_test.c
    core/collision2d_test.c
    core/hash_test.c
    core/list_test.c
    core/log_test.c
    core/log_fields_test.c
    core/log_file_test.c
    core/math_test.c
    core/memory_test.c
    core/memory_debug_test.c
    core/history_test.c
    core/path_test.c
    core/pool_test.c
    core/progress_test.c
    core/regex_test.c
    core/result_test.c
    core/ring_test.c
    core/rng_test.c
    core/runtime_test.c
    core/set_test.c
    core/shutdown_test.c
    core/size_test.c
    core/sort_test.c
    core/str_test.c
    core/stream_test.c
    core/subsystem_allocators_test.c
    core/sum_test.c
    core/table_test.c
    core/text_builder_test.c
    core/text_test.c
    core/thread_safety_test.c
    core/utf8_test.c
    core/watcher_test.c
    core/xp_test.c
    font/font_builder.c
    font/font_catalog_test.c
    font/font_test.c
    font/font_damage_test.c
    font/font_raster_test.c
    font/font_atlas_test.c
    font/font_layout_test.c
    ${TB_FONT_DATA_SOURCE}
    jobs/jobs_allocator_test.c
    jobs/jobs_test.c
    jobs/jobs_service_test.c
    audio/audio_allocator_test.c
    audio/audio_test.c
    audio/dsp_test.c
    audio/mixer_stream_test.c
    audio/mixer_test.c
    audio/mixer_unit_test.c
    audio/spatial_audio_test.c
    audio/resampler_test.c
    effects/effect_test.c
    effects/sound_graph_test.c
    instruments/catalog_test.c
    midi/midi_file_test.c
    midi/midi_map_test.c
    midi/midi_play_test.c
    band/band_export_test.c
    band/band_test.c
    score/score_test.c
    audio/audio_callback_test.c
    audio/audio_unit_test.c
    midi/midi_port_test.c
    midi/midi_test.c
    sequence/event_processor_test.c
    sequence/sequence_file_test.c
    sequence/sequence_test.c
    sequence/sequencer_test.c
    instruments/chip_test.c
    instruments/instrument_effect_test.c
    instruments/instrument_preset_test.c
    instruments/instrument_test.c
    instruments/instrument_type_test.c
    instruments/plucked_test.c
    instruments/struck_test.c
    media/bitmap_bmp_test.c
    media/bitmap_jpeg_test.c
    ${TB_JPEG_DATA_SOURCE}
    media/bitmap_png_malformed_test.c
    media/bitmap_png_test.c
    media/bitmap_tga_test.c
    ${TB_PNG_DATA_SOURCE}
    media/bitmap_test.c
    media/hdr_test.c
    media/icon_test.c
    media/model_test.c
    ${TB_GLTF_DATA_SOURCE}
    media/png_builder.c
    media/sound_edit_test.c
    media/sound_test.c
    media/sprite_atlas_test.c
    media/sprite_player_test.c
    media/sprite_test.c
    media/wav_builder.c
    media/wav_malformed_test.c
    media/wav_test.c
    media/wav_write_test.c
    media/wav_writer_test.c
    data_model/data_allocator_test.c
    data_model/data_document_test.c
    data_model/data_engine_formats_test.c
    data_model/data_fixture.c
    data_model/data_fuzz_test.c
    data_model/data_migration_test.c
    data_model/data_node_test.c
    data_model/data_registry_test.c
    data_model/data_struct_test.c
    save/save_fixture.c
    save/save_games_test.c
    save/save_store_test.c
    # A project's Ruby read into a documentation index, looked up and rendered.
    doc/doc_test.c
    project/project_test.c
    project/project_new_test.c
    project/vcs_test.c
    project/dependencies_test.c
    project/dependencies_git_test.c
    tool/tool_package_test.c
    tool/tool_test.c
    scene/scene_test.c
    scene/scene_run_test.c
    serialize/json_test.c
    serialize/json_suite_test.c
    ${TB_JSON_SUITE_SOURCE}
    serialize/json_writer_test.c
    serialize/xml_document_test.c
    serialize/xml_reader_test.c
    serialize/xml_writer_test.c
    music/musicxml_attributes_test.c
    music/musicxml_chords_test.c
    music/musicxml_fuzz_test.c
    music/musicxml_groups_test.c
    music/musicxml_instruments_test.c
    music/musicxml_marks_test.c
    music/musicxml_notes_test.c
    music/musicxml_order_test.c
    music/musicxml_playback_test.c
    music/musicxml_signs_test.c
    music/musicxml_tunes_test.c
    ${TB_MUSICXML_DATA_SOURCE}
    ${TB_MUSICXML_WRITE_DATA_SOURCE}
    music/musicxml_schema_test.c
    music/musicxml_score_test.c
    music/musicxml_spans_test.c
    music/musicxml_describe.c
    music/musicxml_write_test.c
    demo/level_world_test.c
    demo/level_edit_test.c
    demo/level_tools_test.c
    demo/level_editor_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer/level_world.c"
    # The text editor demo: its documents and highlighters alone, and the
    # whole editor built in a GUI with no window.
    demo/text_document_test.c
    demo/text_editor_app_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/text_editor/text_document.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/text_editor/text_highlight.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/text_editor/text_editor_app.c"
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
    # What a game's interface needs of the GUI, and the RPG interface demo:
    # its game, and its screens built without a window.
    gui/gui_hud_test.c
    demo/rpg_state_test.c
    demo/rpg_screens_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_state.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_screens.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_hud.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_inventory.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui/rpg_pages.c"
    demo/courtyard_fair_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/courtyard/courtyard_fair.c"
    demo/data_browser_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/data_browser/data_browser_ui.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/data_browser/data_store.c"
    demo/graph_editor_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/graph_editor/graph_editor_ui.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/graph_editor/graph_model.c"
    demo/file_browser_test.c
    demo/tools_layout_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/file_browser/file_browser_ui.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/file_browser/file_list.c"
    demo/settings_app_test.c
    "${PROJECT_SOURCE_DIR}/demo/scenes/settings_app/settings_ui.c"
    "${PROJECT_SOURCE_DIR}/demo/scenes/settings_app/prefs.c"
    game/first_person_test.c
    game/game_loop_input_test.c
    game/game_loop_test.c
    game/kit_2d_test.c
    gui/gui_accessible_test.c
    gui/gui_actions_test.c
    gui/gui_allocator_test.c
    support/counting_allocator.c
    gui/gui_choice_test.c
    gui/gui_clipboard_test.c
    gui/gui_combobox_test.c
    gui/gui_controls_test.c
    gui/gui_deferred_test.c
    gui/gui_dialog_test.c
    gui/gui_dock_file_test.c
    gui/gui_dock_test.c
    gui/gui_drag_test.c
    gui/gui_draw_test.c
    gui/gui_entry_test.c
    gui/gui_event_test.c
    gui/gui_file_kinds_test.c
    gui/gui_file_test.c
    gui/gui_files_test.c
    gui/gui_fixture.c
    menus/options_graphics_test.c
    menus/options_menu_test.c
    menus/game_menus_test.c
    host/host_test.c
    app/app_test.c
    app/app_hatch_test.c
    app/app_attach_test.c
    # A native module linked into the program, and the registry that takes it.
    module/module_fixture.c
    module/module_test.c
    # A module from outside the engine that adds an entry to each registry:
    # the example's, compiled in as the program's own sources are.
    module/module_kit_test.c
    ../examples/module/kit.c
    gui/gui_grid_test.c
    gui/gui_listbox_test.c
    gui/gui_animate_test.c
    gui/gui_tool_test.c
    gui/gui_inspect_test.c
    gui/gui_keyboard_test.c
    gui/gui_looks_test.c
    gui/gui_unregister_test.c
    gui/gui_paint_test.c
    gui/gui_table_test.c
    gui/gui_text_box_test.c
    gui/gui_iconview_test.c
    gui/gui_treeview_edit_test.c
    gui/gui_performance_test.c
    gui/gui_menu_test.c
    gui/gui_names_test.c
    gui/gui_navigation_test.c
    gui/gui_notebook_test.c
    gui/gui_popup_test.c
    gui/gui_range_test.c
    gui/gui_scale_test.c
    gui/gui_scroll_test.c
    gui/gui_style_test.c
    gui/gui_theme_file_test.c
    gui/gui_tree_test.c
    gui/gui_treeview_test.c
    gui/gui_var_test.c
    gui/gui_watch_test.c
    input/input_allocator_test.c
    input/input_bindings_test.c
    input/input_file_test.c
    input/input_gamepad_test.c
    input/input_test.c
    input/input_quick_test.c
    input/input_rebind_test.c
    input/input_recording_test.c
    input/input_rules_test.c
    jobs/loop_test.c
    anim/anim_test.c
    platform/audio_device_test.c
    platform/clipboard_test.c
    platform/gamepad_test.c
    platform/watch_test.c
    platform/window_test.c
    settings/engine_settings_test.c
    settings/settings_test.c
    settings/settings_watch_test.c
    edit/completion_test.c
    edit/edit_actions_test.c
    edit/edit_buffer_test.c
    edit/keymap_test.c
    edit/line_history_test.c
    edit/window_keys_test.c
    terminal/cells_test.c
    terminal/line_editor_test.c
    terminal/screen_test.c
    terminal/terminal_test.c
    terminal/vt_test.c
    shader/shader_c_test.c
    shader/shader_cache_test.c
    shader/shader_compile_test.c
    ${TB_SHADER_REFLECTION_SOURCE}
    render/canvas_slice_test.c
    render/canvas_test.c
    render/camera2d_test.c
    render/device_check_test.c
    render/fade_test.c
    render/image_load_test.c
    render/light_test.c
    render/material_test.c
    render/render_model_sample.c
    render/render_model_test.c
    render/quality_test.c
    render/graphics_presets_test.c
    render/text_test.c
    render/viewport_test.c
    render/world_grid_test.c
    render/render_graph_test.c
    render/renderer_test.c
    render/skinning_test.c
    render/sky_test.c
    render/rays_test.c
    render/upscaler_test.c
    render/latency_test.c
    render/frame_generation_test.c
    rhi/rhi_rays_test.c
    rhi/rhi_test.c
    ui/ui_allocator_test.c
    ui/ui_draw_test.c
    ui/ui_fixture.c
    ui/ui_test.c
    ui/ui_text_field_test.c
    shader/shader_dxbc_test.c
    shader/shader_dxil_test.c
    shader/shader_library_test.c
    shader/shader_manifest_test.c
    shader/shader_preprocess_test.c
    vfs/vfs_test.c
    script/script_fixture.c
    ${TB_SCRIPT_DATA_SOURCE}
    script/script_test.c
    script/script_log_test.c
    script/script_cli_test.c
    script/script_math_test.c
    script/script_actor_test.c
    script/script_confine_test.c
    script/script_debug_test.c
    script/script_feature_test.c
    script/script_testing_test.c
    script/script_scene_test.c
    script/script_native_test.c
    script/script_session_test.c
    repl/ruby_repl_test.c
    repl/ruby_repl_view_test.c
    framework/selftest/checks_test.c
    framework/selftest/options_test.c
    framework/selftest/pattern_test.c
    framework/selftest/random_test.c)

# Builds an executable of engine test cases. Its entry point turns the engine's
# fatal conditions into test results and checks every case for leaks; see
# support/engine_test.h. The arguments go to badger_add_test_executable.
function(tb_add_tests target)
    badger_add_test_executable(${target}
        MAIN "${CMAKE_CURRENT_SOURCE_DIR}/support/engine_main.c"
        ${ARGN})
    target_sources(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/support/engine_log.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/support/engine_memory.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/support/spirv_check.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/support/test_allocator.c")
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/support"
        # The level designer demo's world, which is tested without its GUI.
        "${PROJECT_SOURCE_DIR}/demo/scenes/level_designer"
        # The text editor demo, which is tested without a window.
        "${PROJECT_SOURCE_DIR}/demo/scenes/text_editor"
        # The RPG interface demo's game and screens, tested without a window.
        "${PROJECT_SOURCE_DIR}/demo/scenes/rpg_ui"
        # The data browser demo's records and window, tested without a window.
        "${PROJECT_SOURCE_DIR}/demo/scenes/courtyard"
        "${PROJECT_SOURCE_DIR}/demo/scenes/data_browser"
        # The graph editor demo's graph and window, tested the same way.
        "${PROJECT_SOURCE_DIR}/demo/scenes/graph_editor"
        "${PROJECT_SOURCE_DIR}/demo/scenes/file_browser"
        "${PROJECT_SOURCE_DIR}/demo/scenes/settings_app"
        # The framework's own cases test its internal interfaces.
        "${CMAKE_CURRENT_SOURCE_DIR}/framework/src")
    tb_configure_target(${target})
    get_property(data_targets GLOBAL PROPERTY TB_TEST_DATA_TARGETS)
    if(data_targets)
        add_dependencies(${target} ${data_targets})
    endif()
endfunction()

# The RHI's test shaders, which its cases compile for the backend they draw on, and the
# DXIL that tools/make_rhi_test_shaders.py compiled of them, for Direct3D 12.
tb_embed_test_data(TB_RHI_HLSL_SOURCE tb_rhi_hlsl_files rhi "*.hlsl")
tb_embed_test_data(TB_RHI_SHADER_SOURCE tb_rhi_shader_files rhi "*.dxil")
list(APPEND TB_TEST_CASE_SOURCES shader/shader_msl_test.c shader/shader_library_msl_test.c
    shader/shader_spirv_test.c ${TB_RHI_HLSL_SOURCE} rhi/ray_tracer.c rhi/rhi_rays_native_test.c
    ${TB_RHI_SHADER_SOURCE} rhi/rhi_rig.c rhi/rhi_draw_test.c rhi/rhi_timestamps_test.c)

set(tb_test_audio_display platform/audio_display_state.c)

# Vulkan's cases, where the platform builds the backend: they skip where the
# machine has no Vulkan device the backend runs on.
if((WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux") AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
    list(APPEND TB_TEST_CASE_SOURCES rhi/rhi_vulkan_test.c)
    set_source_files_properties(rhi/rhi_vulkan_test.c PROPERTIES COMPILE_DEFINITIONS
        "TB_TEST_SHADER_MANIFEST=\"${PROJECT_SOURCE_DIR}/shaders/Engine/Shaders.manifest\"")
endif()

# Frames the renderer drew on WARP, looked at by eye (see docs/testing.md).
tb_embed_test_data(TB_GOLDEN_SOURCE tb_golden_files golden "*.bmp")

# Windowing is above the platform adapters, so its cases of one platform
# are cases of the engine's tests.
if(WIN32)
    list(APPEND TB_TEST_CASE_SOURCES platform/win32/window_messages_test.c)
    # A followed settings file out of reach while it is replaced, as only Windows
    # leaves one.
    list(APPEND TB_TEST_CASE_SOURCES settings/win32/settings_watch_replace_test.c)
    list(APPEND TB_TEST_CASE_SOURCES rhi/rhi_d3d12_test.c rhi/rhi_rays_d3d12_test.c
        rhi/rhi_d3d11_test.c
        render/ray_effects.c render/rays_d3d12_test.c render/rays_vulkan_test.c
        render/resize_frame_test.c render/dlss_d3d12_test.c render/latency_d3d12_test.c
        render/reflex_d3d12_test.c
        render/dlss_generator_d3d12_test.c
        render/frame_generation_d3d12_test.c
        render/upscale_quality_test.c render/upscaler_d3d12_test.c shader/shader_library_d3d12_test.c
        shader/shader_library_d3d11_test.c)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND TB_TEST_CASE_SOURCES platform/linux/window_x11_test.c)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND TB_TEST_CASE_SOURCES platform/macos/midi_macos_test.c
        platform/macos/window_events_test.c)
    if(TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        list(APPEND TB_TEST_CASE_SOURCES render/ray_effects.c render/rays_metal_test.c
            render/upscale_quality_test.c)
    endif()
    # Real output and wake checks are opt-in on the operator's Mac.
    set(tb_test_audio_display platform/macos/audio_display_state.c)
    add_executable(tb_macos_audio_probe platform/macos/audio_output_probe.c ${tb_test_audio_display})
    target_link_libraries(tb_macos_audio_probe PRIVATE TenaciousBadger::badger)
    tb_configure_target(tb_macos_audio_probe)
endif()

# Frames the renderer draws, each on every backend that has a case of it: one of a
# backend that this platform has not skips, and the software renderer's run on all.
if(WIN32 OR (TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER))
    list(APPEND TB_TEST_CASE_SOURCES render/golden.c ${TB_GOLDEN_SOURCE}
        render/batches_frame_test.c render/canvas_frame_test.c render/decals_frame_test.c render/fog_frame_test.c
        render/lighting_frame_test.c render/light_shadows_frame_test.c render/material_frame_test.c
        render/compressed_textures_frame_test.c render/mesh_levels_frame_test.c
        render/particles_frame_test.c
        render/picture_frame_test.c render/flashing_frame_test.c render/render_model_frame_test.c render/renderer_frame_test.c
        render/skinning_frame_test.c render/sky_frame_test.c render/text_frame_test.c
        render/viewport_frame_test.c gui/gui_frame_test.c gui/gui_look_frame_test.c)
endif()

list(APPEND TB_TEST_CASE_SOURCES ${tb_test_audio_display})
# Links on disk, which a test can make only where making one needs no privilege.
if(NOT WIN32)
    list(APPEND TB_TEST_CASE_SOURCES script/script_links_test.c)
endif()
# The cases of a native module loaded from its shared library need the shared
# runtime that the module links, which of the test programs only this one has.
tb_add_tests(tb_tests SOURCES ${TB_TEST_CASE_SOURCES} module/module_shared_test.c
    module/module_kit_shared_test.c
    LIBRARIES TenaciousBadger::badger)
if(WIN32)
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/render/DlssGeneratorAlone.cmake")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/platform/linux/MouseTakesTurns.cmake")
endif()
# The engine's shaders: the manifest, and the libraries the build compiles
# from it beside the executables (tools/shaderc), which the cases on D3D12 and D3D11
# compare with what they compile at run time.
set_source_files_properties(shader/shader_library_msl_test.c shader/shader_library_d3d12_test.c shader/shader_library_d3d11_test.c render/ray_effects.c render/sky_frame_test.c
    PROPERTIES COMPILE_DEFINITIONS
    "TB_TEST_SHADER_MANIFEST=\"${PROJECT_SOURCE_DIR}/shaders/Engine/Shaders.manifest\";TB_TEST_SHADER_DIRECTORY=\"${PROJECT_BINARY_DIR}/bin\"")
if(TB_BUILD_SHADERS)
    add_dependencies(tb_tests badger_shaders)
endif()

if(TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
    set_property(SOURCE shader/shader_library_msl_test.c APPEND PROPERTY COMPILE_DEFINITIONS
        "TB_TEST_COOKED_GLSL=\"${PROJECT_BINARY_DIR}/bin/Shaders/opengl.tbsl\"")
    if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set_property(SOURCE shader/shader_library_msl_test.c APPEND PROPERTY COMPILE_DEFINITIONS
            "TB_TEST_COOKED_SPIRV=\"${PROJECT_BINARY_DIR}/bin/Shaders/vulkan.tbsl\"")
    endif()
    if(APPLE)
        set_property(SOURCE shader/shader_library_msl_test.c APPEND PROPERTY COMPILE_DEFINITIONS
            "TB_TEST_COOKED_MSL=\"${PROJECT_BINARY_DIR}/bin/Shaders/metal.tbsl\"")
    endif()
endif()

# Repeat the allocation contracts with the checking functions installed.
tb_add_tests(tb_memory_checked_tests SUFFIX ".checked"
    SOURCES core/memory_test.c LIBRARIES TenaciousBadger::badger)
target_compile_definitions(tb_memory_checked_tests PRIVATE TB_TEST_CHECK_MEMORY)

# What a module keeps to itself is not in the engine library's interface, so
# tb_tests cannot reach it. The cases that test it are built from the engine's
# sources in place of linking the library: tb_internal_tests. A source of the
# engine is named here as it is named within the engine, such as
# "jobs/deque.h".
# The software renderer's lanes, with this processor's kernel and the portable
# one, and what shaders written as C give: those of data/soft, as
# badger-shaderc wrote them.
file(GLOB tb_soft_test_shaders CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi/software/shaders/*.c")
set(TB_SOFT_TEST_SOURCES rhi/software/soft_lanes_test.c rhi/software/soft_lanes_portable_test.c
    rhi/software/soft_shader_test.c rhi/software/soft_easel.c rhi/software/soft_raster_test.c
    rhi/software/soft_device_test.c ${tb_soft_test_shaders})
set_source_files_properties(${TB_SOFT_SOURCES} ${TB_SOFT_TEST_SOURCES}
    PROPERTIES INCLUDE_DIRECTORIES "${TB_SOFT_INCLUDE_DIRECTORIES}")
# The engine has a table of the same name.
set_source_files_properties(${tb_soft_test_shaders} rhi/software/soft_shader_test.c
    PROPERTIES COMPILE_DEFINITIONS "tb_soft_shaders=tb_soft_test_shaders")
set_source_files_properties(${TB_SOFT_SHADERS} ${tb_soft_test_shaders}
    PROPERTIES COMPILE_OPTIONS "${TB_NOT_ANALYZED}")
set(TB_INTERNAL_TEST_CASE_SOURCES
    builder/build_files_test.c
    builder/build_icon_test.c
    builder/build_links_test.c
    builder/build_metadata_test.c
    builder/build_target_test.c
    core/decimal_fast_test.c
    terminal/terminal_decode_test.c
    core/decimal_rounding_test.c
    core/exclusive_list_test.c
    core/fs_transaction_test.c
    core/math_kernels_test.c
    core/utf8_kernels_test.c
    core/unicode_data_test.c
    core/reserved_arena_failure_test.c
    codec/crc32_table_test.c
    font/font_embedded_cache_test.c
    game/game_loop_refresh_test.c
    # The host's director, home screen rows, shell and kit, which it keeps
    # to itself; the shell from the files the host ships.
    host/host_director_test.c
    host/host_gui_test.c
    host/host_kit_test.c
    host/host_new_test.c
    host/host_run_test.c
    host/host_format_command_test.c
    host/host_repl_command_test.c
    host/host_test_command_test.c
    host/host_doc_test.c
    host/host_plugins_test.c
    host/host_play_test.c
    host/host_rows_test.c
    host/host_shell_test.c
    jobs/deque_test.c
    render/canvas_batch_test.c
    # A window's scale changed as its adapter changes it, with Roboto of the test data.
    render/canvas_scale_test.c
    ${TB_FONT_DATA_SOURCE}
    render/frame_pacer_test.c
    render/resolution_pacer_test.c
    render/batches_test.c
    render/mesh_levels_test.c
    render/compressed_textures_test.c
    render/bloom_test.c
    render/decals_test.c
    render/fog_test.c
    render/particles_test.c
    render/picture_test.c
    render/color_vision_test.c
    render/exposure_test.c
    render/hdr_output_test.c
    render/light_grid_test.c
    render/light_pack_test.c
    render/light_shadows_test.c
    render/device_frames_test.c
    render/missing_shaders_test.c
    render/temporal_test.c
    rhi/rhi_choice_test.c
    ${TB_SOFT_TEST_SOURCES}
    rhi/rhi_device_test.c
    rhi/rhi_stage_test.c
    rhi/rhi_shader_library_test.c
    shader/shader_check_test.c
    shader/shader_dxc_test.c
    shader/shader_form_test.c
    shader/shader_hlsl_test.c
    shader/shader_parse_test.c
    # A GUI given the clipboard of a window system of the test's own.
    gui/gui_system_clipboard_test.c
    platform/clipboard_front_test.c
    platform/clipboard_transfer_test.c
    platform/window_input_test.c
    platform/window_size_test.c
    # mruby's suites, which call the runtime's own headers.
    mruby/mruby_suite_test.c
    mruby/mruby_vformat.c
    mruby/mruby_fiber.c
    mruby/mruby_gem_helpers.c
    mruby/mruby_parser_test.c
    mruby/mruby_loader_test.c
    mruby/mruby_api_test.c
    mruby/mruby_numbers_test.c
    ruby_format/ruby_format_test.c
    ruby_format/ruby_format_corpus_test.c
    ruby_format/ruby_format_tree_test.c
    ruby_format/ruby_style_test.c
    ${TB_RUBY_FORMAT_INPUT_SOURCE}
    ${TB_RUBY_FORMAT_EXPECTED_SOURCE}
    ${TB_RUBY_DEMO_SOURCE}
    ${TB_RUBY_RUNTIME_SOURCE}
    ${TB_RUBY_TEST_DATA_SOURCE}
    ${TB_MRUBY_CORE_SOURCE}
    ${TB_MRUBY_GEM_SOURCE}
    ${TB_MRUBY_SUPPORT_SOURCE}
    ${TB_MRUBY_ENGINE_SOURCE}
    ${TB_MRUBY_LOADER_BYTECODE})
set_source_files_properties(mruby/mruby_suite_test.c mruby/mruby_vformat.c mruby/mruby_fiber.c
    mruby/mruby_gem_helpers.c mruby/mruby_parser_test.c mruby/mruby_loader_test.c
    mruby/mruby_api_test.c mruby/mruby_numbers_test.c ${TB_SCRIPT_SOURCES}
    ruby_format/ruby_format_corpus_test.c ${TB_RUBY_FORMAT_SOURCES} ${TB_DOC_SOURCES}
    PROPERTIES INCLUDE_DIRECTORIES "${TB_MRUBY_INCLUDE_DIRECTORIES}")
# The Ruby style check reads the project's Ruby from the source tree,
# leaving out the build tree when it is inside it.
set_source_files_properties(ruby_format/ruby_style_test.c PROPERTIES COMPILE_DEFINITIONS
    "TB_RUBY_STYLE_ROOT=\"${PROJECT_SOURCE_DIR}\";TB_RUBY_STYLE_BUILD=\"${PROJECT_BINARY_DIR}\"")
# The host's tests read its content from the source tree.
set_source_files_properties(host/host_play_test.c host/host_shell_test.c host/host_test.c PROPERTIES COMPILE_DEFINITIONS
    "TB_HOST_TEST_CONTENT=\"${TB_HOST_CONTENT}\"")
# Gamepads are above the platform adapters, as windowing is: the shared
# front with a backend of the test's own, and what each backend makes of
# its system's pads. What an evdev device's codes mean, the mappings of
# SDL's database, the protocols of HID pads and the mux of backends are
# standard C, so they are tested on every platform with an adapter. The
# mappings' tests read the whole database, every platform's lines, from the
# source tree.
if(TB_GAMEPAD_SOURCES)
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/gamepad_front_test.c
        platform/gamepad_mapping_test.c
        platform/gamepad_evdev_test.c platform/gamepad_mux_test.c
        platform/gamepad_switch2_test.c platform/gamepad_dualsense_test.c)
    set_source_files_properties(platform/gamepad_mapping_test.c PROPERTIES COMPILE_DEFINITIONS
        "TB_GAMEPAD_TEST_DATABASE=\"${PROJECT_SOURCE_DIR}/vendor/SDL_GameControllerDB/gamecontrollerdb.txt\"")
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES
            "${PROJECT_SOURCE_DIR}/src/platform/linux/gamepad_evdev.c")
    endif()
    if(NOT WIN32)
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES
            "${PROJECT_SOURCE_DIR}/src/platform/shared/gamepad_mux.c"
            "${PROJECT_SOURCE_DIR}/src/platform/shared/gamepad_hid.c"
            "${PROJECT_SOURCE_DIR}/src/platform/shared/gamepad_switch2.c"
            "${PROJECT_SOURCE_DIR}/src/platform/shared/gamepad_dualsense.c")
    endif()
endif()
# Audio devices are above the platform adapters too: the shared front with
# a backend of the test's own, and what each backend makes of its system's
# formats and names.
if(TB_AUDIO_DEVICE_SOURCES)
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES audio/audio_device_test.c)
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/audio_device_front_test.c
        platform/audio_pipewire_test.c)
    if(WIN32)
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/win32/audio_wasapi_test.c)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/linux/audio_linux_test.c)
    endif()
    # A PipeWire format is standard C, so it is tested on every platform.
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES
            "${PROJECT_SOURCE_DIR}/src/platform/linux/audio_pipewire_pod.c")
    endif()
endif()
# How a system's names and units become the engine's, and what Linux writes
# under /proc and in /etc/os-release, are standard C over text, so they are
# tested on every platform.
list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/system_text_test.c)
if(TB_USE_DEFAULT_PLATFORM_ADAPTER)
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES
        "${PROJECT_SOURCE_DIR}/src/platform/shared/system_text.c")
endif()
if(TB_USE_DEFAULT_PLATFORM_ADAPTER OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES
        "${PROJECT_SOURCE_DIR}/src/platform/linux/system_proc.c")
endif()
# What the clipboards of X11 and Wayland share is standard C, so it is tested
# on every platform with windowing.
if(TB_WINDOW_SOURCES AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES
        "${PROJECT_SOURCE_DIR}/src/platform/shared/clipboard_transfer.c")
endif()
# Input that a platform sends only to the window in front is handed to its
# backend's handling directly.
if(WIN32)
    if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/wait_test.c rhi/gl_context_test.c rhi/gl_timing_test.c rhi/rhi_opengl_test.c rhi/gl_win32_test.c
            render/recovery_vulkan_test.c)
    endif()
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/win32/random_fill_test.c
        platform/win32/window_clipboard_test.c
        platform/win32/window_raw_test.c
        platform/win32/gamepad_xinput_test.c platform/win32/gamepad_rawhid_test.c)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/linux/window_input_test.c
        platform/linux/window_clipboard_test.c
        platform/linux/gamepad_linux_test.c)
    if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/linux/math_versions_test.c
            "${TB_MATH_VERSIONS_SOURCE}")
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/wait_test.c rhi/gl_context_test.c rhi/gl_timing_test.c rhi/rhi_opengl_test.c rhi/gl_linux_test.c
            render/recovery_vulkan_test.c)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/macos/gamepad_macos_test.c
        platform/macos/message_box_macos_test.c)
    if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES rhi/rhi_metal_test.c platform/wait_test.c rhi/gl_context_test.c rhi/gl_timing_test.c rhi/rhi_opengl_test.c rhi/gl_macos_test.c render/recovery_metal_test.c ${TB_RHI_HLSL_SOURCE})
    endif()
endif()
if(TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
    list(APPEND TB_INTERNAL_TEST_CASE_SOURCES render/pipeline_library_test.c render/stage_resources_test.c)
    if(WIN32)
        # OpenGL makes mips on the CPU, and Direct3D in a compute pass.
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES render/stage_mips_win32_test.c render/hdr_output_frame_test.c)
        set_source_files_properties(render/stage_mips_win32_test.c render/hdr_output_frame_test.c PROPERTIES COMPILE_DEFINITIONS
            "TB_TEST_SHADER_DIRECTORY=\"${PROJECT_BINARY_DIR}/bin\"")
        set(tb_transfer_backends "TB_TEST_SOURCE_BACKEND=TB_RHI_BACKEND_D3D11;TB_TEST_DESTINATION_BACKEND=TB_RHI_BACKEND_D3D12;TB_TEST_ADAPTER=TB_RHI_ADAPTER_SOFTWARE")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(tb_transfer_backends "TB_TEST_SOURCE_BACKEND=TB_RHI_BACKEND_OPENGL;TB_TEST_DESTINATION_BACKEND=TB_RHI_BACKEND_OPENGL;TB_TEST_ADAPTER=TB_RHI_ADAPTER_HIGH_PERFORMANCE")
    else()
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES render/hdr_output_frame_test.c)
        set_source_files_properties(render/hdr_output_frame_test.c PROPERTIES COMPILE_DEFINITIONS
            "TB_TEST_SHADER_DIRECTORY=\"${PROJECT_BINARY_DIR}/bin\"")
        set(tb_transfer_backends "TB_TEST_SOURCE_BACKEND=TB_RHI_BACKEND_METAL;TB_TEST_DESTINATION_BACKEND=TB_RHI_BACKEND_METAL;TB_TEST_ADAPTER=TB_RHI_ADAPTER_HIGH_PERFORMANCE")
    endif()
    set_source_files_properties(render/pipeline_library_test.c render/stage_resources_test.c PROPERTIES COMPILE_DEFINITIONS
        "${tb_transfer_backends};TB_TEST_SHADER_DIRECTORY=\"${PROJECT_BINARY_DIR}/bin\"")
endif()
# Terminal drivers, on terminals each case makes: a pseudoconsole on
# Windows, in which tb_terminal_probe runs as a command-line program, and a
# pseudo-terminal on Linux and macOS.
if(TB_TERMINAL_DRIVER_SOURCES)
    if(WIN32)
        add_executable(tb_terminal_probe platform/win32/terminal_probe.c)
        target_link_libraries(tb_terminal_probe PRIVATE TenaciousBadger::badger)
        tb_configure_target(tb_terminal_probe)
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/win32/terminal_console_test.c)
        set_source_files_properties(platform/win32/terminal_console_test.c PROPERTIES
            COMPILE_DEFINITIONS "TB_TERMINAL_PROBE=\"$<TARGET_FILE:tb_terminal_probe>\"")
    else()
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/posix/terminal_pty_test.c)
        list(APPEND TB_INTERNAL_TEST_CASE_SOURCES platform/posix/shutdown_terminal_test.c)
    endif()
endif()
set(TB_ENGINE_SOURCES ${TB_CORE_SOURCES} ${TB_PLATFORM_SOURCES} ${TB_JOBS_SOURCES}
    ${TB_CODEC_SOURCES} ${TB_MEDIA_SOURCES} ${TB_SERIALIZE_SOURCES} ${TB_MUSIC_SOURCES} ${TB_DATA_SOURCES} ${TB_PROJECT_SOURCES} ${TB_TOOL_SOURCES} ${TB_BUILD_SOURCES} ${TB_SCENE_SOURCES} ${TB_FONT_SOURCES} ${TB_FONT_DATA_OBJECTS}
    ${TB_VFS_SOURCES} ${TB_SCRIPT_SOURCES} ${TB_RUBY_FORMAT_SOURCES} ${TB_DOC_SOURCES}
    ${TB_SETTINGS_SOURCES} ${TB_WINDOW_SOURCES} ${TB_DXC_SOURCES} ${TB_GAME_SOURCES}
    ${TB_SHADER_SOURCES} ${TB_RHI_SOURCES} ${TB_RENDER_SOURCES} ${TB_ANIM_SOURCES}
    ${TB_UI_SOURCES} ${TB_GUI_SOURCES} ${TB_MENUS_SOURCES} ${TB_HOST_SOURCES} ${TB_APP_SOURCES} ${TB_MODULE_SOURCES} ${TB_INPUT_SOURCES} ${TB_GAMEPAD_SOURCES}
    ${TB_AUDIO_DEVICE_SOURCES} ${TB_AUDIO_SOURCES} ${TB_SOUND_SOURCES} ${TB_EFFECT_SOURCES} ${TB_INSTRUMENT_SOURCES} ${TB_SEQUENCE_SOURCES} ${TB_MIDI_SOURCES} ${TB_MIDI_PORT_SOURCES} ${TB_BAND_SOURCES} ${TB_SCORE_SOURCES} ${TB_TERMINAL_SOURCES} ${TB_EDIT_SOURCES} ${TB_REPL_SOURCES}
    ${TB_SAVE_SOURCES}
    ${TB_TERMINAL_DRIVER_SOURCES} ${TB_WATCH_SOURCES} ${TB_MESSAGE_BOX_SOURCES} ${TB_MRUBY_OBJECTS})

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TB_AUDIO_DEVICE_SOURCES)
    # Named null PCMs let the ALSA test open a late registry entry on any host.
    set(tb_alsa_fixture "<confdir:alsa.conf>\n")
    foreach(index RANGE 1 80)
        string(APPEND tb_alsa_fixture
            "pcm.tb_virtual${index} { type null hint { show on description \"Virtual test output\" } }\n")
    endforeach()
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/audio-many.conf" CONTENT "${tb_alsa_fixture}" @ONLY)
    set_source_files_properties(platform/linux/audio_linux_test.c PROPERTIES
        COMPILE_DEFINITIONS "TB_ALSA_FIXTURE=\"${CMAKE_CURRENT_BINARY_DIR}/audio-many.conf\"")
endif()

# The arguments go to tb_add_tests.
function(tb_add_internal_tests target)
    tb_add_tests(${target} SOURCES ${TB_INTERNAL_TEST_CASE_SOURCES} module/module_runtime_test.c
        ${ARGN})
    # The module it loads, and refuses: built against the shared runtime,
    # which is not this program's.
    add_dependencies(${target} tb_module_fixture)
    if(tb_transfer_backends)
        add_dependencies(${target} badger_shaders)
    endif()
    if(TARGET tb_terminal_probe)
        add_dependencies(${target} tb_terminal_probe)
    endif()
    target_sources(${target} PRIVATE ${TB_ENGINE_SOURCES})
    target_link_libraries(${target} PRIVATE ${TB_MATH_LIBRARIES})
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
endfunction()

# Some behaviors cannot be cases of tb_tests because they end the process or
# must fail: the framework's own failure reports (framework/selftest/fixture),
# the engine's default handling of fatal conditions, and the test support's
# own checks. tb_probe holds those cases; a script per topic runs them in a
# child process and checks the outcome.
tb_add_tests(tb_probe NO_CTEST
    SOURCES core/assert_probe.c core/cli_probe.c core/crash_probe.c core/fatal_probe.c
        core/fmt_probe.c core/memory_probe.c
        core/memory_debug_probe.c core/fmt_failure_probe.c core/log_probe.c platform/process_probe.c platform/virtual_memory_probe.c support/support_probe.c
    LIBRARIES TenaciousBadger::badger)
function(tb_add_probe_test name script)
    add_test(NAME ${name}
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROBE=$<TARGET_FILE:tb_probe>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/${script}")
endfunction()
tb_add_probe_test(core_assert.default_handler_reports_and_aborts ExpectAssertAbort.cmake)
tb_add_probe_test(core_fatal.default_handler_reports_and_aborts ExpectFatalAbort.cmake)
tb_add_probe_test(core_crash.reports_crashes_with_their_stacks ExpectCrashReport.cmake)
tb_add_probe_test(core_fmt.prints_to_the_standard_streams ExpectFormattedOutput.cmake)
tb_add_probe_test(core_cli.finishing_writes_to_the_standard_streams ExpectCommandLine.cmake)
tb_add_probe_test(core_memory.default_handler_reports_and_aborts ExpectOutOfMemoryAbort.cmake)
tb_add_probe_test(test_support.leaks_and_failure_injection ExpectTestSupport.cmake)
tb_add_probe_test(core_memory_debug.reports_and_aborts ExpectMemoryDebug.cmake)

# Checks of the source text. They run with the tests so that a violation fails
# locally, before it fails in CI.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_subdirectory(cpp)
add_test(NAME core_log.stderr_output_and_failure
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/log_sink_test.py"
        "$<TARGET_FILE:tb_probe>")
add_test(NAME platform_process.output_goes_to_a_file
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/output_file_test.py"
        "$<TARGET_FILE:tb_probe>")
# What a program started from a desktop shows when it fails.
add_executable(tb_message_box_probe tools/message_box_probe.c)
target_link_libraries(tb_message_box_probe PRIVATE TenaciousBadger::badger_static)
tb_configure_target(tb_message_box_probe)
add_test(NAME platform_message_box.a_failure_nobody_reads_is_shown
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/message_box_test.py"
        "$<TARGET_FILE:tb_message_box_probe>")
add_test(NAME platform_memory.inaccessible_pages_fault
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/virtual_memory_fault_test.py"
        "$<TARGET_FILE:tb_probe>")
add_test(NAME core_fmt.failed_standard_streams_are_reported
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/stream_failure_test.py"
        "$<TARGET_FILE:tb_probe>")
add_test(NAME packaging.child_python_uses_the_running_interpreter
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/package_sdk_test.py")
if(UNIX)
    add_test(NAME install.path_entry_is_written_once
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/verify_install.py" --self-test)
endif()
# A coverage build instruments the libraries, so a consumer of that install
# is not the link this test proves. The install job and every other build do.
if(NOT TB_ENABLE_COVERAGE AND TARGET badger_studio)
    add_test(NAME install.prefix_overwrites_and_links
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/verify_install.py"
            --build "${CMAKE_BINARY_DIR}"
            --source "${CMAKE_SOURCE_DIR}"
            --config "$<CONFIG>"
            --expect-asserts "$<IF:$<CONFIG:Debug>,true,false>")
    set_tests_properties(install.prefix_overwrites_and_links PROPERTIES TIMEOUT 600)
endif()
add_test(NAME source_checks.foundation
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_foundation.py")
add_test(NAME source_checks.foundation_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_foundation.py" --self-test)
add_test(NAME source_checks.analyzer_driver_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/analyze_with_clang.py" --self-test)
add_test(NAME source_checks.tables
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_tables.py")
add_test(NAME source_checks.tables_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_tables.py" --self-test)
add_test(NAME source_checks.musicxml_elements
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_musicxml_elements.py")
add_test(NAME source_checks.musicxml_elements_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_musicxml_elements.py"
        --self-test)
add_test(NAME source_checks.type_names
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_type_names.py")
add_test(NAME source_checks.type_names_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_type_names.py" --self-test)
add_test(NAME source_checks.contracts
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_contracts.py")
add_test(NAME source_checks.contracts_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_contracts.py" --self-test)
add_test(NAME source_checks.api_docs
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_api_docs.py")
add_test(NAME source_checks.api_docs_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_api_docs.py" --self-test)
add_test(NAME source_checks.c_cheatsheet
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/c_cheatsheet.py" --check)
add_test(NAME source_checks.c_cheatsheet_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/c_cheatsheet.py" --self-test)
add_test(NAME source_checks.ruby_cheatsheet
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_ruby_cheatsheet.py")
add_test(NAME source_checks.ruby_cheatsheet_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_ruby_cheatsheet.py"
        --self-test)
add_test(NAME source_checks.benchmark_comparison_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/compare_benchmarks.py" --self-test)
add_test(NAME source_checks.coverage_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_coverage.py" --self-test)
# A Python program consumes the shared library through ctypes, with no
# header and no wrapper: one thing done in each of several modules, then
# every function the public headers declare looked up by name and compared
# with docs/api-symbols.txt. CI runs the same against the installed SDK.
add_test(NAME ffi.python_calls_the_library_and_finds_every_function
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/ffi/ctypes_smoke.py"
        --library "$<TARGET_FILE:badger>"
        --include "${PROJECT_SOURCE_DIR}/include" --include "${PROJECT_BINARY_DIR}/generated")
add_test(NAME ffi.api_symbols_self_test
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/ffi/api_symbols.py" --self-test)
add_test(NAME source_checks.static_contents_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_static_contents.py"
        --self-test)
# GNU's dialect of C++, which TB_BUILD_AS_CPP compiles the engine as, takes strtoul and
# sscanf at glibc 2.38's versions, and so does what GCC adds to count coverage. What ships
# is C, and has neither.
if(TB_MATH_VERSIONS_SOURCE AND NOT TB_BUILD_AS_CPP AND NOT TB_ENABLE_COVERAGE)
    set(tb_linux_programs "$<TARGET_FILE:badger>")
    if(TARGET badger_studio)
        list(APPEND tb_linux_programs "$<TARGET_FILE:badger_studio>")
    endif()
    add_test(NAME platform.programs_start_on_the_oldest_glibc
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_glibc.py"
            ${tb_linux_programs})
endif()
add_test(NAME source_checks.text
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_text.py")
add_test(NAME source_checks.text_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_text.py" --self-test)
add_test(NAME source_checks.mruby_configuration
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/mruby_config.py" --check)
add_test(NAME source_checks.mruby_configuration_self_test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/mruby_config.py" --self-test)
add_test(NAME source_checks.mruby_parser_matches_its_grammar
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/generate_mruby_parser.py" --check)

if(TARGET badger_studio)
    # badger, the studio: the runtime's host with every demo. Its command
    # line (badger/command.h): the commands, the list, a demo not
    # registered, and the output in a file.
    add_test(NAME studio.lists_its_demos COMMAND badger_studio demos)
    set_tests_properties(studio.lists_its_demos PROPERTIES PASS_REGULAR_EXPRESSION
        "spinning_shapes +3D Rendering/Lighting")
    add_test(NAME studio.a_demo_not_registered_is_refused
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=--demo=nope" "-DTB_STATUS=2" "-DTB_EXPECTED=no demo is named nope; .* demos. names them"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    add_test(NAME studio.a_card_needs_a_demo
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=--card" "-DTB_STATUS=2" "-DTB_EXPECTED=--card needs --demo"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    add_test(NAME studio.help_is_written
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=--help" "-DTB_STATUS=0" "-DTB_EXPECTED=^usage: badger \\[options\\]"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    add_test(NAME studio.help_lists_its_commands
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=help" "-DTB_STATUS=0"
            "-DTB_EXPECTED=commands:.*demos .*studio .*Run 'badger help COMMAND'"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    add_test(NAME studio.help_for_a_command_is_its_own
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=help|studio" "-DTB_STATUS=0"
            "-DTB_EXPECTED=^usage: badger studio \\[options\\].*--renderer NAME"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    add_test(NAME studio.an_unknown_command_names_the_nearest
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=demso" "-DTB_STATUS=2"
            "-DTB_EXPECTED=unknown command 'demso'; did you mean 'demos'\\?"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    add_test(NAME studio.version_is_written
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_SOURCE=${PROJECT_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/VersionCommit.cmake")
    add_test(NAME studio.a_studio_option_after_a_command_is_refused
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=demos|--renderer|null" "-DTB_STATUS=2"
            "-DTB_EXPECTED=badger demos: error: unknown option '--renderer'"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    # badger new, as a user runs it without a terminal: the project, its
    # plain Ruby, and what it refuses.
    add_test(NAME studio.new_makes_a_tool_project
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_new_test.py"
            "$<TARGET_FILE:badger_studio>")
    # badger new --github and --ci, with a program in place of gh that reaches
    # no network; skipped without git.
    add_executable(tb_fake_gh tools/fake_gh/gh.c)
    set_target_properties(tb_fake_gh PROPERTIES OUTPUT_NAME gh
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fake_gh/$<CONFIG>")
    target_link_libraries(tb_fake_gh PRIVATE TenaciousBadger::badger_static)
    tb_configure_target(tb_fake_gh)
    add_test(NAME studio.new_puts_a_project_on_github
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_github_test.py"
            "$<TARGET_FILE:badger_studio>" "$<TARGET_FILE:tb_fake_gh>")
    set_tests_properties(studio.new_puts_a_project_on_github PROPERTIES SKIP_RETURN_CODE 77)
    # badger release: a version tagged and pushed to a repository on this disk, and
    # packages published through the same program in place of gh; skipped without git.
    add_test(NAME studio.release_tags_and_publishes_a_version
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_release_test.py"
            "$<TARGET_FILE:badger_studio>" "$<TARGET_FILE:tb_fake_gh>")
    set_tests_properties(studio.release_tags_and_publishes_a_version PROPERTIES
        SKIP_RETURN_CODE 77)
    # badger run: tool projects run with their arguments, their exit codes,
    # their streams, and what cannot run.
    add_test(NAME studio.run_runs_a_tool_project
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_run_test.py"
            "$<TARGET_FILE:badger_studio>")
    # badger test: the tests badger new writes pass, with the examples and
    # without; a failing test exits 1; --run and --json.
    add_test(NAME studio.test_runs_a_tool_project_s_tests
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_test_test.py"
            "$<TARGET_FILE:badger_studio>")
    # badger build: badger new, then badger build, then the archive extracted
    # into a directory of its own and the program run, in both data modes and
    # with obfuscation by each source of a key; and the checks before a build.
    # It builds the runtime once, into a cache in the build tree that later
    # runs reuse, which takes minutes on a slow runner.
    add_test(NAME studio.build_ships_a_tool_that_runs_from_its_archive
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_build_test.py"
            "$<TARGET_FILE:badger_studio>" "${CMAKE_CURRENT_BINARY_DIR}/badger_build")
    set_tests_properties(studio.build_ships_a_tool_that_runs_from_its_archive
        PROPERTIES TIMEOUT 1800)
    # A project in C made, built, run and tested by an installed badger: this
    # build is installed in a directory of its own first.
    add_test(NAME studio.a_project_in_c_is_built_run_and_tested
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_project_test.py"
            "${CMAKE_COMMAND}" "${PROJECT_BINARY_DIR}" "$<CONFIG>"
            "${CMAKE_CURRENT_BINARY_DIR}/badger_project")
    set_tests_properties(studio.a_project_in_c_is_built_run_and_tested PROPERTIES TIMEOUT 900)
    if(TB_ENABLE_COVERAGE)
        # What links the instrumented engine links its counters' runtime too.
        set_tests_properties(studio.a_project_in_c_is_built_run_and_tested PROPERTIES
            ENVIRONMENT "LDFLAGS=--coverage")
    endif()
    # A project's engine fetched, kept, moved on and replaced for one build, with
    # stand-ins for the engine that compile in a moment.
    add_test(NAME studio.a_project_fetches_its_engine
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_engine_test.py"
            "${CMAKE_COMMAND}" "$<TARGET_FILE:badger_studio>"
            "${CMAKE_CURRENT_BINARY_DIR}/badger_engine")
    set_tests_properties(studio.a_project_fetches_its_engine PROPERTIES TIMEOUT 600)
    # The same in C++: a tool and a game, packaged too.
    add_test(NAME studio.a_project_in_cpp_is_built_tested_and_packaged
        COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_cpp_project_test.py"
            "${CMAKE_COMMAND}" "${PROJECT_BINARY_DIR}" "$<CONFIG>"
            "${CMAKE_CURRENT_BINARY_DIR}/badger_cpp_project")
    set_tests_properties(studio.a_project_in_cpp_is_built_tested_and_packaged
        PROPERTIES TIMEOUT 900)
    if(TB_ENABLE_COVERAGE)
        set_tests_properties(studio.a_project_in_cpp_is_built_tested_and_packaged PROPERTIES
            ENVIRONMENT "LDFLAGS=--coverage")
    endif()
    # A library in each language: what its package gives the programs that link it.
    add_test(NAME studio.a_project_is_a_shared_library
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_library_test.py"
            "${CMAKE_COMMAND}" "${PROJECT_BINARY_DIR}" "$<CONFIG>"
            "${CMAKE_CURRENT_BINARY_DIR}/badger_library")
    set_tests_properties(studio.a_project_is_a_shared_library PROPERTIES TIMEOUT 900)
    if(TB_ENABLE_COVERAGE)
        set_tests_properties(studio.a_project_is_a_shared_library PROPERTIES
            ENVIRONMENT "LDFLAGS=--coverage")
    endif()
    # One packaged: what its archive holds, and what stops it.
    add_test(NAME studio.a_project_in_c_is_packaged
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_package_test.py"
            "${CMAKE_COMMAND}" "${PROJECT_BINARY_DIR}" "$<CONFIG>"
            "${CMAKE_CURRENT_BINARY_DIR}/badger_package")
    set_tests_properties(studio.a_project_in_c_is_packaged PROPERTIES TIMEOUT 900)
    if(TB_ENABLE_COVERAGE)
        set_tests_properties(studio.a_project_in_c_is_packaged PROPERTIES
            ENVIRONMENT "LDFLAGS=--coverage")
    endif()
    # How the files of one ship: live, inside it, and beside it with a password.
    add_test(NAME studio.the_files_of_a_project_ship_each_way
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_files_test.py"
            "${CMAKE_COMMAND}" "${PROJECT_BINARY_DIR}" "$<CONFIG>"
            "${CMAKE_CURRENT_BINARY_DIR}/badger_files")
    set_tests_properties(studio.the_files_of_a_project_ship_each_way PROPERTIES TIMEOUT 900)
    if(TB_ENABLE_COVERAGE)
        set_tests_properties(studio.the_files_of_a_project_ship_each_way PROPERTIES
            ENVIRONMENT "LDFLAGS=--coverage")
    endif()
    # badger format: what badger new writes is formatted; --check, --diff,
    # in place, fmt, diagnostics, and what it leaves alone.
    add_test(NAME studio.format_formats_a_tool_project
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/badger_format_test.py"
            "$<TARGET_FILE:badger_studio>")
    # Every command badger lists, and badger itself, answers --help, -h,
    # --HELP and -H with its help alone, and does nothing else (#549).
    add_test(NAME studio.every_command_answers_help
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>" "-DTB_NAME=badger"
            "-DTB_WORK=${CMAKE_CURRENT_BINARY_DIR}/every_command_help/badger"
            "-DTB_HELP_COMMAND=ON"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectEveryCommandHelp.cmake")
    # A wrong command line: the usage, the error, and where to learn more,
    # on standard error, with status 2.
    add_test(NAME studio.a_usage_error_says_where_to_learn_more
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=new|--colour=always" "-DTB_STATUS=2"
            "-DTB_EXPECTED=^usage: badger new \\[options\\][^a-z]+badger new: error: unknown option '--colour'; did you mean '--color'\\?[^a-z]+Run 'badger new --help' for more\\.[^a-z]*$"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    # Help wins over a mistake before it, and never asks or creates.
    add_test(NAME studio.help_wins_over_a_mistake
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger_studio>"
            "-DTB_ARGUMENT=new|--name|x|--name|y|--colour|--HELP" "-DTB_STATUS=0"
            "-DTB_EXPECTED=^usage: badger new \\[options\\]"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectProgramOutput.cmake")
    add_test(NAME studio.writes_its_output_to_a_log_file
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/log_file_test.py"
            "$<TARGET_FILE:badger_studio>" "shapes" demos)
    # The host driven by navigation alone, in a window with the null
    # renderer, through every demo; skipped where there is no display.
    add_test(NAME studio.the_host_plays_every_demo_and_returns
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/demo_host_test.py"
            "$<TARGET_FILE:badger_studio>")
    set_tests_properties(studio.the_host_plays_every_demo_and_returns PROPERTIES
        SKIP_RETURN_CODE 77)
    # The native plugins from the command line, and the Ruby REPL's plugin
    # run by itself in a window with the null renderer; skipped where there
    # is no display.
    add_test(NAME studio.lists_and_opens_its_plugins
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/repl_plugin_test.py"
            "$<TARGET_FILE:badger_studio>")
    set_tests_properties(studio.lists_and_opens_its_plugins PROPERTIES SKIP_RETURN_CODE 77)
    # The foundry, a demo that is a project too: tested, packaged and played by
    # an installed badger, as its author would (docs/projects.md).
    add_test(NAME studio.the_foundry_is_a_project
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/foundry_project_test.py"
            "${CMAKE_COMMAND}" "${PROJECT_BINARY_DIR}" "$<CONFIG>"
            "${CMAKE_CURRENT_BINARY_DIR}/foundry_project")
    set_tests_properties(studio.the_foundry_is_a_project PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 900)
    if(TB_ENABLE_COVERAGE)
        set_tests_properties(studio.the_foundry_is_a_project PROPERTIES
            ENVIRONMENT "LDFLAGS=--coverage")
    endif()
    # A card captured as the build captures it, twice the same; skipped
    # where there is no display.
    add_test(NAME studio.captures_a_card_the_same_each_time
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/demo_card_test.py"
            "$<TARGET_FILE:badger_studio>" ${TB_DEMO_CARD_ARGUMENTS})
    set_tests_properties(studio.captures_a_card_the_same_each_time PROPERTIES SKIP_RETURN_CODE 77)

    # Each developer demo played by itself as a card is captured (--card:
    # no home screen, no fades, one tick a frame), for a few frames. A demo
    # played with an overlay of the kit, which a card draws none of, or
    # with sound, which a card opens no device for, is played from the home
    # screen with fades that cut.
    if(APPLE AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        add_test(NAME studio.samples_a_checkerboard_on_metal
            COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/metal_play_test.py"
                card "$<TARGET_FILE:badger_studio>")
        set_tests_properties(studio.samples_a_checkerboard_on_metal PROPERTIES
            SKIP_RETURN_CODE 77 ENVIRONMENT "MTL_DEBUG_LAYER=1")
    endif()
    # A demo paused, the graphics device changed at the pause, and the
    # paused frame the same after (tb_renderer_check_device()), drawn by
    # the cooked shaders alone. Each change runs by itself, so that a
    # software GPU has a whole timeout for each; the drawable tests are
    # serial.
    if(APPLE AND TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        foreach(diagnostic IN ITEMS recreate-renderer-on-pause lose-device-on-pause
                stage-scene-on-pause switch-renderer-on-pause=opengl
                switch-renderer-on-pause=metal)
            string(REPLACE "=" "_" test_name "studio.cooked_shaders_${diagnostic}")
            add_test(NAME "${test_name}" COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/metal_play_test.py" paused
                "$<TARGET_FILE:badger_studio>" "${diagnostic}")
            set_tests_properties("${test_name}" PROPERTIES SKIP_RETURN_CODE 77
                ENVIRONMENT "MTL_DEBUG_LAYER=1" RESOURCE_LOCK studio_metal_gpu TIMEOUT 630)
        endforeach()
    endif()
    if(WIN32 AND TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        add_test(NAME studio.opengl_wgl COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/windows_gl_play_test.py"
            "$<TARGET_FILE:badger_studio>")
        set_tests_properties(studio.opengl_wgl PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        foreach(transport IN ITEMS wayland x11 glx)
            add_test(NAME studio.opengl_${transport} COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/linux_gl_play_test.py" ${transport}
                "$<TARGET_FILE:badger_studio>")
            set_tests_properties(studio.opengl_${transport} PROPERTIES SKIP_RETURN_CODE 77)
        endforeach()
    endif()
    # badger selftest: the runtime loads, and the screens build from the
    # content beside the executable, without a window.
    add_test(NAME studio.selftest_finds_the_runtime_and_the_content COMMAND badger_studio selftest)
    set_tests_properties(studio.selftest_finds_the_runtime_and_the_content PROPERTIES
        PASS_REGULAR_EXPRESSION "runtime: loaded\ncontent: ")
    set(tb_studio_cut --set demo.fade_seconds=0 --frames 10)
    set(tb_studio_null_tests "")
    foreach(demo triangle text ui gui gui_tool gui_fonts level_designer data_browser
            graph_editor file_browser settings_app lighting display input gamepad rpg_ui
            text_editor)
        add_test(NAME studio.draws_${demo}_on_the_null_backend
            COMMAND badger_studio --renderer null --demo ${demo} --card --frames 3)
        list(APPEND tb_studio_null_tests studio.draws_${demo}_on_the_null_backend)
    endforeach()
    add_test(NAME studio.shows_the_inspector_on_the_null_backend
        COMMAND badger_studio --renderer null --demo shapes --inspector ${tb_studio_cut})
    add_test(NAME studio.opens_audio_on_the_null_backend
        COMMAND badger_studio --renderer null --demo audio ${tb_studio_cut})
    # A machine without a display, as some CI runners are, has no window.
    set_tests_properties(${tb_studio_null_tests} studio.shows_the_inspector_on_the_null_backend
        studio.opens_audio_on_the_null_backend PROPERTIES SKIP_REGULAR_EXPRESSION "no window")
    if(TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        # The software renderer, which every platform has, in a small window.
        foreach(demo shapes lighting courtyard skinning gui_tool)
            add_test(NAME studio.draws_${demo}_on_software
                COMMAND badger_studio --renderer software --validation --demo ${demo} --card
                    --set display.window_width=640 --set display.window_height=360
                    --frames 3
                    --capture "${CMAKE_CURRENT_BINARY_DIR}/studio_${demo}_software.bmp")
            set_tests_properties(studio.draws_${demo}_on_software PROPERTIES
                PASS_REGULAR_EXPRESSION "saved" SKIP_REGULAR_EXPRESSION "no window")
        endforeach()
    endif()
    if(TB_BUILD_SHADERS AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        # A whole map, with lamps, shadows, fog, lava and decals together, the same picture by
        # every renderer a platform has: one for GPUs, and one with less in it for processors.
        # It loads a part a frame, and is drawn for three after.
        set(tb_studio_pictures software)
        if(WIN32)
            list(APPEND tb_studio_pictures d3d12 d3d11 vulkan opengl "d3d12 --software"
                "d3d11 --software")
        elseif(APPLE)
            list(APPEND tb_studio_pictures metal)
        else()
            list(APPEND tb_studio_pictures vulkan opengl)
        endif()
        foreach(picture IN LISTS tb_studio_pictures)
            string(REPLACE " --" "_" name "${picture}")
            separate_arguments(options UNIX_COMMAND "${picture}")
            add_test(NAME studio.the_foundry_looks_right_on_${name}
                COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/studio_picture_test.py"
                    "$<TARGET_FILE:badger_studio>" foundry 14
                    "${CMAKE_CURRENT_LIST_DIR}/data/studio/foundry.bmp"
                    "${CMAKE_CURRENT_LIST_DIR}/data/studio/foundry_on_a_processor.bmp"
                    -- --validation --renderer ${options})
            set_tests_properties(studio.the_foundry_looks_right_on_${name} PROPERTIES
                SKIP_RETURN_CODE 77)
        endforeach()
    endif()
    if(WIN32)
        # The demos drawn by D3D12 and D3D11 on WARP, under validation, the
        # last frame saved: the shapes, materials (textures uploaded and
        # mipmapped on the GPU), the raster lighting mode, a cube map's faces
        # drawn as the sky, text, skinning (clips blended on the job system,
        # skinned by a compute pass), the interface, the retained GUI as a
        # form, an editor and a font browser, and the display policy (a lit
        # scene expanded to fill a 4:3 frame). D3D11's shaders are written for
        # Shader Model 5, its resources bound from their heap indices.
        foreach(backend d3d12 d3d11)
            foreach(demo shapes materials lighting courtyard sky_cube text skinning ui gui gui_tool gui_fonts
                    level_designer text_editor display
                    rpg_ui)
                if(backend STREQUAL "d3d11" AND demo STREQUAL "gui_fonts")
                    continue()
                endif()
                set(window "")
                if(demo STREQUAL "display")
                    set(window --set display.window_width=800 --set display.window_height=600)
                endif()
                add_test(NAME studio.draws_${demo}_on_${backend}
                    COMMAND badger_studio --renderer ${backend} --software --validation
                        --demo ${demo} --card ${window} --frames 3
                        --capture "${CMAKE_CURRENT_BINARY_DIR}/studio_${demo}_${backend}.bmp")
                set_tests_properties(studio.draws_${demo}_on_${backend} PROPERTIES
                    PASS_REGULAR_EXPRESSION "saved")
            endforeach()
        endforeach()
        # The retained GUI at half as large again.
        add_test(NAME studio.draws_the_gui_larger_on_d3d12
            COMMAND badger_studio --renderer d3d12 --software --validation --demo gui --card
                --ui-scale 150 --frames 3 --capture "${CMAKE_CURRENT_BINARY_DIR}/studio_gui_150.bmp")
        # The inspector: every setting, and the frame's statistics.
        add_test(NAME studio.shows_the_inspector_on_d3d12
            COMMAND badger_studio --renderer d3d12 --software --validation --demo shapes
                --inspector ${tb_studio_cut}
                --capture "${CMAKE_CURRENT_BINARY_DIR}/studio_inspector.bmp")
        # Skinned on the CPU, from the frame's uploads, with the inspector
        # saying so.
        add_test(NAME studio.draws_skinning_on_the_cpu_on_d3d12
            COMMAND badger_studio --renderer d3d12 --software --validation --demo skinning
                --cpu-skinning --inspector ${tb_studio_cut}
                --capture "${CMAKE_CURRENT_BINARY_DIR}/studio_skinning_cpu.bmp")
        set_tests_properties(studio.draws_the_gui_larger_on_d3d12 studio.shows_the_inspector_on_d3d12
            studio.draws_skinning_on_the_cpu_on_d3d12 PROPERTIES PASS_REGULAR_EXPRESSION "saved")
        # Without a shader compiler, as under Proton, which has no DXC, the
        # demos the renderer draws from its shader libraries are drawn, and
        # one that compiles its own shaders says why it cannot be. A card
        # turns run-time compiling on, and --set comes after it.
        add_test(NAME studio.draws_without_a_shader_compiler_on_d3d12
            COMMAND badger_studio --renderer d3d12 --software --validation --demo shapes --card
                --set shaders.runtime_compile=false --frames 3)
        add_test(NAME studio.a_demo_that_compiles_says_it_needs_a_compiler_on_d3d12
            COMMAND badger_studio --renderer d3d12 --software --demo triangle --card
                --set shaders.runtime_compile=false --frames 3)
        set_tests_properties(studio.a_demo_that_compiles_says_it_needs_a_compiler_on_d3d12
            PROPERTIES PASS_REGULAR_EXPRESSION "compiles its shaders as it runs")
    endif()
endif()

add_executable(tb_static_tests consumers/static/main.c)
target_link_libraries(tb_static_tests PRIVATE TenaciousBadger::badger_static)
tb_configure_target(tb_static_tests)
add_test(NAME consumers.static COMMAND tb_static_tests)

# Compiles engine sources into a test executable in place of linking the
# engine library, so that the tests reach what the library does not export.
function(tb_make_standalone target)
    target_include_directories(${target} PRIVATE
        "${PROJECT_SOURCE_DIR}/include" "${PROJECT_BINARY_DIR}/generated")
    target_compile_definitions(${target} PRIVATE TB_STATIC)
endfunction()

tb_add_internal_tests(tb_internal_tests)
if(TARGET tb_internal_tests AND APPLE AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
    # A GPU often reads what an encoder was never told of, all the same. Only
    # Metal's validation of shaders holds the backend to telling it.
    add_test(NAME rhi_metal.is_valid_to_metal COMMAND tb_internal_tests "rhi_metal.*")
    set_tests_properties(rhi_metal.is_valid_to_metal PROPERTIES
        SKIP_RETURN_CODE 77 ENVIRONMENT "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1")
endif()
tb_make_standalone(tb_internal_tests)

# The platform adapters are the layer beneath the foundation modules. Their
# tests are built from the selected adapter's sources and nothing else of the
# engine, which keeps the adapters free of the modules above them and lets a
# test call a function that is private to an adapter.
set(TB_PLATFORM_TEST_SOURCES
    platform/fs_test.c platform/virtual_memory_test.c
    platform/atomic_test.c platform/contract_test.c platform/crash_text_test.c
    platform/library_test.c platform/name_test.c platform/process_test.c
    platform/environment_test.c
    platform/process_run_test.c
    platform/random_test.c platform/semaphore_test.c platform/stack_test.c platform/system_test.c
    platform/system_info_test.c
    platform/shutdown_test.c
    platform/thread_local_test.c
    platform/thread_options_test.c platform/thread_test.c platform/time_test.c)
# An adapter reports a broken contract through tb_assert_fail(), which the
# core defines. Executables built from an adapter alone get it from here, as
# a trap of the test framework.
set(TB_PLATFORM_TEST_SUPPORT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/support/platform_assert.c")
set(TB_PLATFORM_PRIVATE_DIRECTORY "")
if(WIN32)
    list(APPEND TB_PLATFORM_TEST_SOURCES
        platform/win32/affinity_test.c platform/win32/counter_test.c
        platform/win32/crash_dump_test.c platform/win32/library_test.c
        platform/win32/process_test.c platform/win32/process_run_test.c
        platform/win32/processors_test.c platform/win32/thread_priority_test.c
        platform/win32/shutdown_test.c
        platform/win32/thread_wait_test.c)
    set(TB_PLATFORM_PRIVATE_DIRECTORY "${PROJECT_SOURCE_DIR}/src/platform/win32")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND TB_PLATFORM_TEST_SOURCES
        platform/linux/affinity_test.c platform/linux/library_test.c
        platform/linux/processors_test.c
        platform/linux/thread_priority_test.c platform/posix/crash_dump_test.c
        platform/posix/shutdown_test.c
        platform/posix/process_run_test.c)
    set(TB_PLATFORM_PRIVATE_DIRECTORY "${PROJECT_SOURCE_DIR}/src/platform/linux")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND TB_PLATFORM_TEST_SOURCES platform/macos/library_test.c
        platform/macos/thread_priority_test.c
        platform/posix/shutdown_test.c
        platform/posix/crash_dump_test.c platform/posix/process_run_test.c)
endif()

# A shared library for the platform tests to load at run time and never link.
# It is built into the directory of the test executables, where a library
# that ships with a program is found.
add_library(tb_library_fixture MODULE platform/library_fixture.c)
target_include_directories(tb_library_fixture PRIVATE "${PROJECT_SOURCE_DIR}/include")
set_target_properties(tb_library_fixture PROPERTIES PREFIX "" WINDOWS_EXPORT_ALL_SYMBOLS ON)
tb_configure_target(tb_library_fixture)

# A native module for the tests of badger/module.h, built from one source the
# ways badger_add_module() builds one (cmake/BadgerModule.cmake):
# - compiled into the test programs with their other sources, where
#   module_test.c takes it by its descriptor;
# - as a shared library beside the test programs, which tb_tests loads, having
#   the shared runtime the module links, and tb_internal_tests is refused,
#   having a runtime of its own;
# - as a static library on the static runtime, linked into a program that
#   ships as one executable.
badger_add_module(NAME tb_module_fixture SOURCES module/module_fixture.c SHARED)
tb_configure_target(tb_module_fixture)
add_dependencies(tb_tests tb_module_fixture tb_library_fixture)
set_source_files_properties(module/module_shared_test.c module/module_runtime_test.c PROPERTIES
    COMPILE_DEFINITIONS
    "TB_MODULE_FIXTURE_FILE=\"$<TARGET_FILE_NAME:tb_module_fixture>\";TB_MODULE_PLAIN_LIBRARY_FILE=\"$<TARGET_FILE_NAME:tb_library_fixture>\"")
# The kit, examples/module/kit.c: a module from outside the engine, which adds
# an entry to each registry. It is compiled into the test programs, and built
# here as the shared library tb_tests loads. Its cases read its header.
badger_add_module(NAME tb_module_kit SOURCES ../examples/module/kit.c SHARED)
tb_configure_target(tb_module_kit)
add_dependencies(tb_tests tb_module_kit)
set_source_files_properties(module/module_kit_test.c module/module_kit_shared_test.c PROPERTIES
    INCLUDE_DIRECTORIES "${PROJECT_SOURCE_DIR}/examples/module")
set_source_files_properties(module/module_kit_shared_test.c PROPERTIES
    COMPILE_DEFINITIONS "TB_MODULE_KIT_FILE=\"$<TARGET_FILE_NAME:tb_module_kit>\"")
badger_add_module(NAME tb_module_fixture_linked SOURCES module/module_fixture.c STATIC)
tb_configure_target(tb_module_fixture_linked)
add_executable(tb_module_consumer consumers/module/main.c)
target_link_libraries(tb_module_consumer PRIVATE tb_module_fixture_linked)
tb_configure_target(tb_module_consumer)
add_test(NAME consumers.static_module COMMAND tb_module_consumer)

# A program for the platform tests to run as a child process, with a file beside it that it reads by a relative path.
add_executable(tb_process_child platform/process_child.c)
target_link_libraries(tb_process_child PRIVATE TenaciousBadger::badger_static)
tb_configure_target(tb_process_child)
add_custom_command(TARGET tb_process_child POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/platform/process_child_fixture.txt"
        "$<TARGET_FILE_DIR:tb_process_child>/process_child_fixture.txt")

# The arguments go to badger_add_test_executable.
function(tb_add_platform_tests target)
    badger_add_test_executable(${target} SOURCES ${TB_PLATFORM_TEST_SOURCES} ${ARGN})
    target_sources(${target} PRIVATE ${TB_PLATFORM_SOURCES} ${TB_PLATFORM_TEST_SUPPORT_SOURCES})
    # What the adapters share is tested on every platform.
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/shared")
    if(TB_PLATFORM_PRIVATE_DIRECTORY)
        target_include_directories(${target} PRIVATE "${TB_PLATFORM_PRIVATE_DIRECTORY}")
    endif()
    tb_configure_target(${target})
    tb_make_standalone(${target})
    add_dependencies(${target} tb_library_fixture tb_process_child)
    target_compile_definitions(${target} PRIVATE
        "TB_PROCESS_CHILD_PATH=\"$<TARGET_FILE:tb_process_child>\""
        "TB_PROCESS_CHILD_DIRECTORY=\"$<TARGET_FILE_DIR:tb_process_child>\"")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(${target} PRIVATE
            "TB_LIBRARY_FIXTURE_PATH=\"$<TARGET_FILE:tb_library_fixture>\"")
    endif()
    target_compile_definitions(${target} PRIVATE
        "TB_LIBRARY_FIXTURE_FILE=\"$<TARGET_FILE_NAME:tb_library_fixture>\"")
endfunction()

tb_add_platform_tests(tb_platform_tests)

# A platform without an adapter of its own is built with the default one,
# whose every function reports "not implemented" and ends the process. It is
# standard C, so it is built and probed here on every platform: a function
# cannot join a platform interface without its default.
badger_add_test_executable(tb_platform_default_probe NO_CTEST SOURCES platform/default_probe.c)
target_sources(tb_platform_default_probe PRIVATE ${TB_PLATFORM_DEFAULT_SOURCES})
target_include_directories(tb_platform_default_probe PRIVATE
    "${TB_PLATFORM_DEFAULT_INCLUDE_DIRECTORY}")
tb_configure_target(tb_platform_default_probe)
tb_make_standalone(tb_platform_default_probe)
set(TB_PLATFORM_INTERFACE_HEADERS
    "${PROJECT_SOURCE_DIR}/include/badger/audio_device.h"
    "${PROJECT_SOURCE_DIR}/include/badger/crash.h"
    "${PROJECT_SOURCE_DIR}/include/badger/d3dcompiler.h"
    "${PROJECT_SOURCE_DIR}/include/badger/dxc.h"
    "${PROJECT_SOURCE_DIR}/include/badger/environment.h"
    "${PROJECT_SOURCE_DIR}/include/badger/virtual_memory.h"
    "${PROJECT_SOURCE_DIR}/include/badger/file.h"
    "${PROJECT_SOURCE_DIR}/include/badger/gamepad.h"
    "${PROJECT_SOURCE_DIR}/include/badger/library.h"
    "${PROJECT_SOURCE_DIR}/include/badger/message_box.h"
    "${PROJECT_SOURCE_DIR}/include/badger/midi_port.h"
    "${PROJECT_SOURCE_DIR}/include/badger/platform.h"
    "${PROJECT_SOURCE_DIR}/include/badger/process.h"
    "${PROJECT_SOURCE_DIR}/include/badger/random.h"
    "${PROJECT_SOURCE_DIR}/include/badger/shutdown.h"
    "${PROJECT_SOURCE_DIR}/include/badger/stack.h"
    "${PROJECT_SOURCE_DIR}/include/badger/system.h"
    "${PROJECT_SOURCE_DIR}/include/badger/terminal.h"
    "${PROJECT_SOURCE_DIR}/include/badger/thread.h"
    "${PROJECT_SOURCE_DIR}/include/badger/watch.h"
    "${PROJECT_SOURCE_DIR}/include/badger/window.h")
list(JOIN TB_PLATFORM_INTERFACE_HEADERS "," tb_platform_interface_headers)
add_test(NAME platform_default.every_function_reports_not_implemented
    COMMAND "${CMAKE_COMMAND}" "-DTB_PROBE=$<TARGET_FILE:tb_platform_default_probe>"
        "-DTB_HEADERS=${tb_platform_interface_headers}"
        "-DTB_SYSTEM_NAME=${CMAKE_SYSTEM_NAME}"
        "-DTB_ENGINE_SOURCES=${PROJECT_SOURCE_DIR}/src/core/gamepad.c,${PROJECT_SOURCE_DIR}/src/core/audio_device.c,${PROJECT_SOURCE_DIR}/src/platform/shared/process_outcome.c,${PROJECT_SOURCE_DIR}/src/terminal/terminal.c,${PROJECT_SOURCE_DIR}/src/core/shutdown.c,${PROJECT_SOURCE_DIR}/src/core/message_box.c,${PROJECT_SOURCE_DIR}/src/core/environment.c,${PROJECT_SOURCE_DIR}/src/core/watch.c,${PROJECT_SOURCE_DIR}/src/midi/midi_port.c,${PROJECT_SOURCE_DIR}/src/midi/midi_virtual.c"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectPlatformDefault.cmake")
# The package key: compiled in from a key file and from a password, it comes
# back whole and is nowhere in the executable; and keys are made and kept.
add_executable(tb_package_key_probe tools/package_key_probe.c)
target_link_libraries(tb_package_key_probe PRIVATE TenaciousBadger::badger)
tb_configure_target(tb_package_key_probe)
tb_add_package_key(tb_package_key_probe FUNCTION tb_probe_file_key
    KEY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/data/keys/test.key")
tb_add_package_key(tb_package_key_probe FUNCTION tb_probe_password_key
    PASSWORD_FILE "${CMAKE_CURRENT_SOURCE_DIR}/data/keys/test.password")
add_test(NAME package_key.comes_back_whole_and_is_nowhere_in_the_executable
    COMMAND "${CMAKE_COMMAND}" "-DTB_PROBE=$<TARGET_FILE:tb_package_key_probe>"
        "-DTB_KEY_FILE=${CMAKE_CURRENT_SOURCE_DIR}/data/keys/test.key"
        "-DTB_PASSWORD_FILE=${CMAKE_CURRENT_SOURCE_DIR}/data/keys/test.password"
        "-DTB_MODULE=${PROJECT_SOURCE_DIR}/cmake/BadgerPackageKey.cmake"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectPackageKey.cmake")
add_test(NAME package_key.keys_are_made_kept_and_refused
    COMMAND "${CMAKE_COMMAND}" "-DTB_MODULE=${PROJECT_SOURCE_DIR}/cmake/BadgerPackageKey.cmake"
        "-DTB_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/package_key_generation"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectPackageKeyGeneration.cmake")

add_test(NAME consumer_shaders.programs_of_one_directory_are_given_them_at_once
    COMMAND "${CMAKE_COMMAND}" "-DTB_MODULE=${PROJECT_SOURCE_DIR}/cmake/BadgerShaders.cmake"
        "-DTB_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/shared_shader_directory"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectSharedShaderDirectory.cmake")

add_test(NAME platform_selection.an_unsupported_platform_stops_the_build
    COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectPlatformSelection.cmake")

if(TB_SANITIZER)
    # Compile engine sources into standalone test executables. The shipping
    # shared library and badger never acquire sanitizer dependencies. The
    # build has one kind of sanitizer, address or thread (cmake/Sanitizers.cmake),
    # and the same executables are built for either.
    # Each of these is built from the engine's sources, mruby's instrumented
    # as theirs are.
    string(REPLACE "${TB_MRUBY_OBJECTS}" "${TB_MRUBY_SANITIZED_OBJECTS}" TB_ENGINE_SOURCES
        "${TB_ENGINE_SOURCES}")
    function(tb_make_standalone_sanitized target)
        tb_make_standalone(${target})
        tb_enable_sanitizers(${target})
        target_link_libraries(${target} PRIVATE ${TB_MATH_LIBRARIES})
    endfunction()

    tb_add_tests(tb_tests_sanitized
        SUFFIX ".sanitized" FRAMEWORK tb_test_sanitized
        SOURCES ${TB_TEST_CASE_SOURCES})
    target_sources(tb_tests_sanitized PRIVATE ${TB_ENGINE_SOURCES})
    tb_make_standalone_sanitized(tb_tests_sanitized)

    tb_add_internal_tests(tb_internal_tests_sanitized
        SUFFIX ".sanitized" FRAMEWORK tb_test_sanitized)
    tb_make_standalone_sanitized(tb_internal_tests_sanitized)

    if(TB_SANITIZER STREQUAL "address")
        # The same buffer overruns are detected independently by ASan.
        tb_add_tests(tb_memory_raw_probe_sanitized NO_CTEST FRAMEWORK tb_test_sanitized
            SOURCES core/memory_debug_probe.c)
        target_sources(tb_memory_raw_probe_sanitized PRIVATE ${TB_ENGINE_SOURCES})
        target_compile_definitions(tb_memory_raw_probe_sanitized PRIVATE TB_MEMORY_PROBE_RAW)
        tb_make_standalone_sanitized(tb_memory_raw_probe_sanitized)
        add_test(NAME core_memory_debug.sanitizer_agrees_on_overruns.sanitized
            COMMAND "${CMAKE_COMMAND}" "-DTB_PROBE=$<TARGET_FILE:tb_memory_raw_probe_sanitized>"
                -DTB_RAW=ON -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectMemoryDebug.cmake")

        # Touching memory that an arena has released must end with a report.
        set(tb_sanitizer_probe_sources core/arena_probe.c)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID STREQUAL "GNU"
                AND TB_AUDIO_DEVICE_SOURCES)
            list(APPEND tb_sanitizer_probe_sources support/support_probe.c)
            add_custom_target(tb_check_pipewire_output
                COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/pipewire_output_test.py"
                    "$<TARGET_FILE:tb_tests_sanitized>"
                    "$<TARGET_FILE:tb_internal_tests_sanitized>" "$<TARGET_FILE:tb_probe_sanitized>"
                COMMENT "Check a real PipeWire output under ASan, UBSan and LeakSanitizer"
                USES_TERMINAL VERBATIM)
        endif()
        tb_add_tests(tb_probe_sanitized NO_CTEST FRAMEWORK tb_test_sanitized
            SOURCES ${tb_sanitizer_probe_sources})
        target_sources(tb_probe_sanitized PRIVATE ${TB_ENGINE_SOURCES})
        tb_make_standalone_sanitized(tb_probe_sanitized)
        add_test(NAME core_arena.released_memory_is_reported.sanitized
            COMMAND "${CMAKE_COMMAND}" "-DTB_PROBE=$<TARGET_FILE:tb_probe_sanitized>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectArenaPoison.cmake")
    endif()

    tb_add_platform_tests(tb_platform_tests_sanitized
        SUFFIX ".sanitized" FRAMEWORK tb_test_sanitized)
    tb_enable_sanitizers(tb_platform_tests_sanitized)

    if(TB_SANITIZER STREQUAL "thread")
        # A run that reports no data race proves nothing unless the sanitizer
        # can see one. This probe races on purpose, and repeats the race behind
        # each thing the engine offers to prevent it; a script checks that the
        # first is reported and the others are not.
        badger_add_test_executable(tb_race_probe_sanitized NO_CTEST FRAMEWORK tb_test_sanitized
            SOURCES platform/race_probe.c)
        target_sources(tb_race_probe_sanitized PRIVATE
            ${TB_PLATFORM_SOURCES} ${TB_PLATFORM_TEST_SUPPORT_SOURCES})
        tb_configure_target(tb_race_probe_sanitized)
        tb_make_standalone(tb_race_probe_sanitized)
        tb_enable_sanitizers(tb_race_probe_sanitized)
        add_test(NAME platform_race.a_data_race_is_reported_and_synchronized_access_is_not.sanitized
            COMMAND "${CMAKE_COMMAND}" "-DTB_PROBE=$<TARGET_FILE:tb_race_probe_sanitized>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectDataRace.cmake")
    endif()
endif()

# The other programs built on badger/cli.h answer every spelling of help, and
# so does each command they list (#549). Their targets are made after this
# directory, so they are named by the options that build them.
if(TB_BUILD_DATA_TOOL)
    add_test(NAME data_tool.every_command_answers_help
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger-data>" "-DTB_NAME=badger-data"
            "-DTB_WORK=${CMAKE_CURRENT_BINARY_DIR}/every_command_help/badger-data"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectEveryCommandHelp.cmake")
endif()
if(TB_BUILD_SHADERS)
    add_test(NAME shaderc.answers_help
        COMMAND "${CMAKE_COMMAND}" "-DTB_PROGRAM=$<TARGET_FILE:badger-shaderc>"
            "-DTB_NAME=badger-shaderc"
            "-DTB_WORK=${CMAKE_CURRENT_BINARY_DIR}/every_command_help/badger-shaderc"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectEveryCommandHelp.cmake")
endif()
