# C cheat sheet

The whole C API of the library on one page, after Raylib's cheat sheet: one line for
each function, its signature and what it is for, grouped by header, and the headers
by what a developer is doing. A signature too long for a line is shortened to its
parameters' names. The header has the rest: each parameter, what comes back, how a
call fails, who owns what it gives and which thread may call it
([conventions](conventions.md#comments)).

`tools/c_cheatsheet.py` writes this page from the 3724 functions the public
headers declare, and the suite fails when a header and the page disagree. Do not edit
it by hand. [The Ruby cheat sheet](ruby-cheatsheet.md) is its counterpart for Ruby.

## Contents

- [Common tasks](#common-tasks)
- [An application](#an-application): a program on the application runner, its settings, its project and its scenes
- [Windows and input](#windows-and-input): a window, its events, and what a player presses
- [Drawing](#drawing): frames in 2D and 3D, from the canvas down to the render hardware interface
- [GUI](#gui): widgets in a grid, retained or immediate
- [Sound](#sound): a file played in a call, and the mixer, sounds and devices beneath
- [Music](#music): scores in MusicXML
- [Files and data](#files-and-data): files, paths, streams, archives, JSON, XML and the data model
- [Saved games](#saved-games): slots that survive a crash, and saves as documents
- [Background work](#background-work): jobs, threads, and being told to stop
- [A game's rules](#a-games-rules): mathematics, shapes, collisions and random numbers
- [Console programs](#console-programs): arguments, streams, a terminal, logging and an exit code
- [Editing and the REPL](#editing-and-the-repl): text a user types, its history, keys and completion, and the Ruby REPL on a terminal or in a GUI
- [The toolchain](#the-toolchain): what the `badger` command line is made of
- [The foundation](#the-foundation): memory, containers, text and the platform, under everything else

## Common tasks

The tasks of the [productivity targets](library-benchmarks.md#the-productivity-targets),
each as the calls it takes. [Examples](examples.md) says how the examples are built.

### 1. Open a window

The runner opens one from a description; without the runner, a window system and a window are two calls.

- `int tb_app_run(const tb_app_desc *desc, tb_app_report *report)`: Run an application (`badger/app.h`)
- `tb_window_result tb_window_system_open(options, system, error)`: Connect to the system's windowing (`badger/window.h`)
- `tb_window_result tb_window_create(system, options, window, error)`: Create a window and show it (`badger/window.h`)

Examples that call `tb_app_run()`: [`game_sound`](../examples/game_sound), [`instrument_workshop`](../examples/instrument_workshop), [`isolation`](../examples/isolation), [`minimal_desktop`](../examples/minimal_desktop), [`minimal_game`](../examples/minimal_game), [`minimal_service`](../examples/minimal_service), [`module`](../examples/module), [`piano`](../examples/piano), [`ruby_desktop`](../examples/ruby_desktop).

### 2. Load and display an image

Load, draw in each frame, destroy.

- `tb_image_result tb_image_load(renderer, vfs, path, options, image, error)`: Load an image from a file (`badger/canvas.h`)
- `void tb_canvas_draw_image(renderer, image, position, tint)`: An image at its size, one unit a texel, its top left at `position` (`badger/canvas.h`)
- `void tb_image_destroy(tb_renderer *renderer, tb_image *image)`: Destroy an image, outside a frame or in one that has not drawn it (`badger/canvas.h`)

Examples that call `tb_image_load()`: [`minimal_game`](../examples/minimal_game).

### 3. Play an audio file

Open the audio once, play by path, close.

- `tb_audio_result tb_audio_open(options, audio, report)`: Open the audio system, the default device and a mixer wired to it (`badger/audio.h`)
- `tb_audio_result tb_audio_play(audio, path, options, voice)`: Play a sound file in one call (`badger/audio.h`)
- `void tb_audio_close(tb_audio *audio)`: Stop the device and release everything the facade opened (`badger/audio.h`)

Examples that call `tb_audio_open()`: [`game_sound`](../examples/game_sound), [`score_player`](../examples/score_player).

### 4. Read an action mapped from a key and a pad

Map once, then ask in each tick.

- `tb_input_action tb_input_map_action(input, name, keys, key_count)`: Make an action that keys, mouse buttons and gamepad buttons drive (`badger/input.h`)
- `bool tb_input_pressed(tb_input *input, size_t player, const char *name)`: Whether an action, by its name, went down in the last tick (`badger/input.h`)

Examples that call `tb_input_map_action()`: [`game_sound`](../examples/game_sound), [`minimal_game`](../examples/minimal_game).

### 5. Run a ticking application

One description: its profile and its functions.

- `int tb_app_run(const tb_app_desc *desc, tb_app_report *report)`: Run an application (`badger/app.h`)

Examples that call `tb_app_run()`: [`game_sound`](../examples/game_sound), [`instrument_workshop`](../examples/instrument_workshop), [`isolation`](../examples/isolation), [`minimal_desktop`](../examples/minimal_desktop), [`minimal_game`](../examples/minimal_game), [`minimal_service`](../examples/minimal_service), [`module`](../examples/module), [`piano`](../examples/piano), [`ruby_desktop`](../examples/ruby_desktop).

### 6. Make a GUI button

One declaration, in its parent's grid.

- `tb_widget tb_button(tb_widget parent, const tb_button_desc *desc)`: Make a button (`badger/gui.h`)
- `bool tb_grid(tb_widget widget, const tb_grid_options *options)`: Place a widget in its parent's grid (`badger/gui.h`)

Examples that call `tb_button()`: [`game_sound`](../examples/game_sound), [`instrument_workshop`](../examples/instrument_workshop), [`minimal_desktop`](../examples/minimal_desktop), [`piano`](../examples/piano), [`window`](../examples/window).

### 7. Save and load application state

Preferences go through settings; a structure of the program's own is described once and then read and written in a call each.

- `tb_data_result tb_data_struct_defaults(members, count, object, error)`: Set every member of a structure to its default (`badger/data.h`)
- `tb_data_result tb_data_struct_load_file(path, members, count, object, error)`: Load a structure from a file in one call (`badger/data.h`)
- `tb_data_result tb_data_struct_save_file(path, members, count, object, error)`: Save a structure to a file in one call (`badger/data.h`)
- `tb_fs_result tb_settings_save_file(const tb_settings *settings, tb_path_view path)`: Save the player's choices to a file (`badger/settings.h`)
- `tb_fs_result tb_settings_load_file(settings, layer, path, report, context)`: Load a layer from a settings file (`badger/settings.h`)

No example calls `tb_data_struct_defaults()` yet.

### 8. Switch the rendering backend

One setting, `graphics.renderer`, read when the renderer is made; a running renderer moves with one call.

- `tb_setting_result tb_settings_set(settings, layer, name, value, error)`: Set a setting by its name, at a layer, from text (`badger/settings.h`)
- `tb_rhi_result tb_renderer_switch_device(renderer, options, shaders, error)`: Switch devices between frames, preserving renderer-owned scene handles and indices (`badger/renderer.h`)

No example calls `tb_settings_set()` yet.

### 9. Start background work

One call; wait for it, or ask whether it finished.

- `tb_job tb_jobs_run(tb_jobs *jobs, tb_job_function *function, void *argument)`: Submit a foreground job with no dependencies (`badger/jobs.h`)
- `void tb_jobs_wait(tb_jobs *jobs, tb_job job)`: Return when a job has finished, running other jobs meanwhile (`badger/jobs.h`)
- `bool tb_jobs_is_finished(tb_jobs *jobs, tb_job job)`: Whether a job has finished (`badger/jobs.h`)

No example calls `tb_jobs_run()` yet.

### 10. Run a headless service

The runner with the `console` profile; a request to stop is a primitive beside it.

- `int tb_app_run(const tb_app_desc *desc, tb_app_report *report)`: Run an application (`badger/app.h`)
- `tb_shutdown_result tb_shutdown_acquire(void)`: Begin to be told of requests to stop, in place of being ended by them (`badger/shutdown.h`)
- `tb_shutdown_reason tb_shutdown_requested(void)`: Whether the program was asked to stop (`badger/shutdown.h`)

Examples that call `tb_app_run()`: [`game_sound`](../examples/game_sound), [`instrument_workshop`](../examples/instrument_workshop), [`isolation`](../examples/isolation), [`minimal_desktop`](../examples/minimal_desktop), [`minimal_game`](../examples/minimal_game), [`minimal_service`](../examples/minimal_service), [`module`](../examples/module), [`piano`](../examples/piano), [`ruby_desktop`](../examples/ruby_desktop).

## An application

A program on the application runner, its settings, its project and its scenes.

### `badger/app.h`

Applications: a profile for each kind of program, and one runner that opens what a profile needs and runs it.

- `const tb_app_front_functions *tb_app_front_window(void)`: What runs a window
- `const tb_app_front_functions *tb_app_front_terminal(void)`: What runs a terminal's screen of cells
- `const tb_app_front_functions *tb_app_front_none(void)`: What runs a program with no front
- `const tb_app_profile *tb_app_profile_desktop(void)`: The engine's profile of a desktop GUI application
- `const tb_app_profile *tb_app_profile_game(void)`: The engine's profile of a video game
- `const tb_app_profile *tb_app_profile_web(void)`: The engine's profile of a GUI in a browser
- `const tb_app_profile *tb_app_profile_mobile(void)`: The engine's profile of a GUI on a phone or a tablet
- `const tb_app_profile *tb_app_profile_console(void)`: The engine's profile of a command-line program or a daemon
- `const tb_app_profile *tb_app_profile_console_gui(void)`: The engine's profile of a console GUI
- `tb_app_profile_state tb_app_profile_status(profile, why, capacity)`: Whether this platform runs a profile's programs
- `const char *tb_app_front_name(tb_app_front front)`: A front's name
- `tb_app_profiles *tb_app_profiles_create(void)`: Make a registry that holds the engine's six profiles, in the order of the table above
- `void tb_app_profiles_destroy(tb_app_profiles *profiles)`: Release a registry
- `bool tb_app_profiles_add(tb_app_profiles *profiles, const tb_app_profile *profile)`: Add a profile
- `bool tb_app_profiles_remove(tb_app_profiles *profiles, const char *name)`: Remove a profile by its name
- `const tb_app_profile *tb_app_profiles_find(const tb_app_profiles *profiles, const char *name)`: A registered profile, by name
- `size_t tb_app_profiles_count(const tb_app_profiles *profiles)`: How many profiles are registered
- `const tb_app_profile *tb_app_profiles_at(const tb_app_profiles *profiles, size_t index)`: A registered profile, by index, in the order registered
- `const char *tb_app_result_name(tb_app_result result)`: Name a result
- `tb_app_result tb_app_open(const tb_app_desc *desc, tb_app **app, tb_app_report *report)`: Open an application
- `bool tb_app_step(tb_app *app)`: Run one step of an application
- `int tb_app_close(tb_app *app, tb_app_report *report)`: Close an application
- `int tb_app_run(const tb_app_desc *desc, tb_app_report *report)`: Run an application
- `const tb_app_profile *tb_app_profile_of(const tb_app *app)`: The application's profile
- `const char *tb_app_name(const tb_app *app)`: The application's name
- `tb_window *tb_app_window(tb_app *app)`: Its window
- `tb_window_system *tb_app_window_system(tb_app *app)`: Its window system
- `tb_renderer *tb_app_renderer(tb_app *app)`: Its renderer
- `tb_gui *tb_app_gui(tb_app *app)`: Its GUI
- `tb_game_loop *tb_app_loop(tb_app *app)`: Its game loop
- `tb_input *tb_app_input(tb_app *app)`: Its input
- `tb_gamepad_system *tb_app_gamepads(tb_app *app)`: Its gamepads
- `tb_settings *tb_app_settings(tb_app *app)`: Its settings
- `const tb_engine_settings *tb_app_engine_settings(const tb_app *app)`: The engine's settings, by field
- `tb_font_catalog *tb_app_fonts(tb_app *app)`: Its font catalog
- `tb_terminal *tb_app_terminal(tb_app *app)`: Its terminal
- `tb_screen *tb_app_screen(tb_app *app)`: Its screen
- `struct tb_vfs *tb_app_vfs(tb_app *app)`: Where the application's resources are read from
- `struct tb_audio *tb_app_audio(tb_app *app)`: The application's sound (badger/audio.h)
- `struct tb_jobs *tb_app_jobs(tb_app *app)`: The application's job scheduler (badger/jobs.h)
- `struct tb_save_games *tb_app_saves(tb_app *app)`: The application's saved games (badger/save.h), opened when the description asked for them...
- `const tb_allocator *tb_app_allocator(const tb_app *app)`: The allocator the runner allocates with
- `void tb_app_last_report(const tb_app *app, tb_app_report *report)`: The last failure the runner met
- `void tb_app_post(tb_app *app, tb_app_post_function *function, void *user)`: Have a function called on the application's thread, at its next step
- `void tb_app_wake(tb_app *app)`: End the wait an application's step is in
- `tb_app_attached tb_app_attach(tb_app *app, const tb_app_attachment *attachment)`: Attach a module to an application
- `bool tb_app_detach(tb_app *app, tb_app_attached attached)`: Detach a module
- `void tb_app_draw_frame(tb_app *app, const tb_game_time *time)`: Draw a frame as the runner does without a `render` callback
- `bool tb_app_begin_frame(tb_app *app)`: Begin the renderer's frame (tb_renderer_begin_frame()) from the application's camera, over its clear color
- `void tb_app_draw_scene(tb_app *app, const tb_game_time *time)`: Draw the application's scene
- `void tb_app_draw_gui(tb_app *app)`: Draw the GUI over what the frame holds (tb_gui_draw()), give the window the cursor the GUI asks for
- `void tb_app_end_frame(tb_app *app)`: End the renderer's frame and present it (tb_renderer_end_frame())
- `void tb_app_set_camera(tb_app *app, const tb_camera *camera)`: The camera the 3D scene is drawn from, from the next frame on
- `void tb_app_set_clear(tb_app *app, tb_vec4 color)`: The color behind everything in the viewport, from the next frame on
- `void tb_app_quit(tb_app *app, int status)`: Stop the run after the step being run
- `bool tb_app_set_look(tb_app *app, const char *name, tb_gui_appearance appearance)`: Draw the GUI by a look, in an appearance, from now on
- `tb_gui_appearance tb_app_toggle_appearance(tb_app *app)`: Switch between the light and the dark appearance, keeping the look

### `badger/runtime.h`

The library a program is running with: its version, its ABI, and whether it is the one the program was built for.

- `const char *tb_runtime_version_string(void)`: The library's version
- `const char *tb_runtime_version_release(void)`: The library's release
- `uint32_t tb_runtime_version_major(void)`: The library's major version
- `uint32_t tb_runtime_version_minor(void)`: The library's minor version
- `uint32_t tb_runtime_version_patch(void)`: The library's patch version
- `uint32_t tb_runtime_abi(void)`: The library's ABI version
- `void tb_runtime_version_get(tb_runtime_version *version)`: The library's version and ABI version together
- `tb_runtime_result tb_runtime_check_versions(built, loaded, message, capacity)`: Whether a program built with one version runs with a library of another, by the rule this header states
- `tb_runtime_result tb_runtime_check(built, message, capacity)`: Whether the library this program is running with is one it was built for
- `const char *tb_runtime_result_name(tb_runtime_result result)`: Name a result

### `badger/settings.h`

Settings: the options a player or a developer chooses, with their defaults, changed at any time while the game runs.

- `tb_settings *tb_settings_create(void)`: Create an empty registry
- `void tb_settings_destroy(tb_settings *settings)`: Destroy a registry and every setting in it
- `void tb_settings_add_family(tb_settings *settings, const tb_settings_family *family)`: Add a family
- `size_t tb_settings_family_count(const tb_settings *settings)`: The number of families added
- `tb_settings_family tb_settings_family_at(const tb_settings *settings, size_t index)`: A family, by the order it was added in
- `tb_setting *tb_settings_add(tb_settings *settings, const tb_setting_definition *definition)`: Add a setting
- `size_t tb_settings_count(const tb_settings *settings)`: The number of settings added
- `tb_setting *tb_settings_at(const tb_settings *settings, size_t index)`: A setting, by the order it was added in
- `tb_setting *tb_settings_find(const tb_settings *settings, const char *name)`: Find a setting by its name
- `uint64_t tb_settings_version(const tb_settings *settings)`: The registry's version
- `const char *tb_setting_name(const tb_setting *setting)`: Its name, valid while the registry lives
- `const char *tb_setting_description(const tb_setting *setting)`: Its description
- `tb_setting_type tb_setting_type_of(const tb_setting *setting)`: The kind of value it holds
- `size_t tb_setting_family(const tb_setting *setting)`: The index of its family
- `bool tb_setting_for_players(const tb_setting *setting)`: Whether players see it and its value is kept in the player's file
- `void tb_setting_integer_range(const tb_setting *setting, int64_t *minimum, int64_t *maximum)`: The range of an integer setting
- `void tb_setting_number_range(const tb_setting *setting, double *minimum, double *maximum)`: The range of a number setting
- `size_t tb_setting_choice_count(const tb_setting *setting)`: The number of a choice setting's choices
- `const char *tb_setting_choice_name(const tb_setting *setting, size_t index)`: The name of one of a choice setting's choices
- `size_t tb_setting_find_choice(const tb_setting *setting, const char *name)`: The index of a choice setting's choice with a name
- `size_t tb_setting_text_limit(const tb_setting *setting)`: The longest text a text setting accepts, in bytes
- `bool tb_setting_boolean(const tb_setting *setting)`: A boolean setting's value
- `int64_t tb_setting_integer(const tb_setting *setting)`: An integer setting's value
- `double tb_setting_number(const tb_setting *setting)`: A number setting's value
- `size_t tb_setting_choice(const tb_setting *setting)`: The index of a choice setting's choice
- `size_t tb_setting_text(const tb_setting *setting, char *buffer, size_t capacity)`: A text setting's value
- `size_t tb_setting_format(setting, layer, buffer, capacity)`: Any setting's value as a file writes it
- `tb_setting_layer tb_setting_source(const tb_setting *setting)`: The layer the value comes from
- `bool tb_setting_has_layer(const tb_setting *setting, tb_setting_layer layer)`: Whether a layer has a value for a setting
- `uint64_t tb_setting_version(const tb_setting *setting)`: The setting's version
- `tb_setting_result tb_setting_set_boolean(tb_setting *setting, bool value)`: Set a boolean setting at the runtime layer
- `tb_setting_result tb_setting_set_integer(tb_setting *setting, int64_t value)`: Set an integer setting at the runtime layer
- `tb_setting_result tb_setting_set_number(tb_setting *setting, double value)`: Set a number setting at the runtime layer
- `tb_setting_result tb_setting_set_choice(tb_setting *setting, size_t index)`: Set a choice setting at the runtime layer
- `tb_setting_result tb_setting_set_text(tb_setting *setting, const char *text)`: Set a text setting at the runtime layer
- `tb_setting_result tb_setting_parse(setting, layer, text, length, error)`: Set any setting at a layer, from text written as a file writes it
- `tb_setting_result tb_settings_set(settings, layer, name, value, error)`: Set a setting by its name, at a layer, from text
- `void tb_setting_clear(tb_setting *setting, tb_setting_layer layer)`: Remove a layer's value from a setting
- `void tb_setting_restore_default(tb_setting *setting)`: Restore a setting's default
- `void tb_settings_restore_family(tb_settings *settings, const char *family)`: Restore the defaults of every setting of a family
- `void tb_settings_restore_all(tb_settings *settings)`: Restore the defaults of every setting
- `size_t tb_settings_load_text(settings, layer, text, length, report, context)`: Load a layer from settings text, replacing what the layer held
- `tb_fs_result tb_settings_load_file(settings, layer, path, report, context)`: Load a layer from a settings file
- `tb_settings_reload_result tb_settings_reload_file(settings, layer, path, unknown_is_fault, report, context)`: Load a layer from a settings file, whole or not at all
- `const char *tb_settings_reload_result_name(tb_settings_reload_result result)`: Name a result of loading a file again
- `tb_watch_result tb_settings_watch_file(settings, layer, path, options, watch)`: Follow a settings file
- `tb_watch_result tb_settings_watch_poll(tb_settings_watch *watch)`: Load the followed file again if it has changed and settled
- `void tb_settings_watch_close(tb_settings_watch *watch)`: Stop following a settings file
- `char *tb_settings_write_text(settings, allocator, length)`: Write the player's choices as settings text
- `tb_fs_result tb_settings_save_file(const tb_settings *settings, tb_path_view path)`: Save the player's choices to a file
- `tb_fs_result tb_settings_player_file_path(application, allocator, path)`: Where a game keeps the player's settings file
- `tb_fs_result tb_settings_set_aside_file(tb_path_view path)`: Move a player's settings file out of the way
- `const char *tb_setting_result_name(tb_setting_result result)`: Name a result
- `const char *tb_setting_layer_name(tb_setting_layer layer)`: Name a layer

### `badger/engine_settings.h`

The settings the engine defines, in the families players know from the options menus of AAA games.

- `void tb_engine_settings_add(settings, options, engine)`: Add the engine's families and settings to a registry
- `void tb_engine_settings_window_options(engine, title, options)`: The window that the `display` settings describe
- `void tb_engine_settings_device_options(engine, options)`: The device that the `graphics` settings describe
- `uint32_t tb_engine_settings_anisotropy(const tb_engine_settings *engine)`: The anisotropic filtering that `graphics.anisotropic_filtering` holds
- `void tb_engine_settings_set_quality(engine, quality)`: Set the overall quality
- `tb_graphics_quality tb_engine_settings_quality(const tb_engine_settings *engine)`: The overall quality

### `badger/game_loop.h`

The game loop: a simulation that ticks at a fixed rate, frames that render between ticks as fast as the settings allow, pausing, settings applied as they change, and quitting as players expect.

- `tb_game_loop *tb_game_loop_create(const tb_game_loop_options *options)`: Create a game loop
- `void tb_game_loop_destroy(tb_game_loop *loop)`: Destroy a game loop, leaving its window system without a refresh
- `void tb_game_loop_run(tb_game_loop *loop)`: Run frames until the game quits
- `bool tb_game_loop_step(tb_game_loop *loop)`: Run one frame
- `void tb_game_loop_quit(tb_game_loop *loop)`: Quit after the current frame, without asking
- `bool tb_game_loop_quitting(const tb_game_loop *loop)`: Whether the game quits
- `void tb_game_loop_set_paused(tb_game_loop *loop, bool paused)`: Pause or resume the game
- `bool tb_game_loop_paused(const tb_game_loop *loop)`: Whether the game is paused
- `bool tb_game_loop_pause_requested(const tb_game_loop *loop)`: Whether the game itself asked for the pause
- `bool tb_game_loop_focused(const tb_game_loop *loop)`: Whether the loop's window has the focus
- `void tb_game_loop_inject(tb_game_loop *loop, const tb_window_event *event)`: Handle an event as if the window system had sent it
- `tb_input *tb_game_loop_input(tb_game_loop *loop)`: The input the loop feeds and ticks
- `tb_gamepad_system *tb_game_loop_gamepads(tb_game_loop *loop)`: The gamepads the loop polls
- `void tb_game_loop_inject_gamepad(loop, slot, state, info)`: Give a slot a pad's state as if the gamepads had read it
- `void tb_game_loop_gamepad_info(const tb_game_loop *loop, size_t slot, tb_gamepad_info *info)`: What a slot's pad is, real or fake
- `bool tb_game_loop_awaiting_player(const tb_game_loop *loop, size_t player)`: Whether the loop is paused for a player whose pad went
- `void tb_game_loop_set_awaiting_player(tb_game_loop *loop, size_t player, bool awaiting)`: Await a player
- `bool tb_game_loop_action_prompt(loop, player, context, action, prompt)`: How to show the key a player presses for an action
- `void tb_game_loop_replay(tb_game_loop *loop, const tb_input_recording *recording)`: Replay a recording of the input (tb_input_record()) tick by tick, one recorded tick for each of the loop's...
- `bool tb_game_loop_replaying(const tb_game_loop *loop)`: Whether the loop is replaying a recording
- `bool tb_game_loop_is_fullscreen_shortcut(backend, event)`: Whether an event is the key that switches between windowed and fullscreen where a window system is

### `badger/project.h`

A project: its `project.json` loaded and checked, its content mounted, its defaults of settings layered, and the scene it starts in.

- `tb_project_result tb_project_load(registry, directory, options, project, diagnostics)`: Load a project from its directory
- `void tb_project_destroy(tb_project *project)`: Release a project
- `tb_data_document *tb_project_document(tb_project *project)`: The project file's document
- `const char *tb_project_id(const tb_project *project)`: The project's `id`
- `const char *tb_project_name(const tb_project *project)`: The project's `name`
- `const char *tb_project_type(const tb_project *project)`: The project's `type`
- `const char *tb_project_language(const tb_project *project)`: The project's `language`
- `bool tb_project_is_application(const tb_project *project)`: Whether the project's `type` is `app`
- `size_t tb_project_feature_count(const tb_project *project)`: How many features the project's `features` grants (decision 0009)
- `const char *tb_project_feature(const tb_project *project, size_t index)`: A feature the project's `features` grants, by its name, such as "console", in the file's order
- `const char *tb_project_start_scene(const tb_project *project)`: The scene the project starts in
- `tb_project_result tb_project_mount(project, vfs, key, diagnostics)`: Mount the project's content into a VFS
- `tb_project_result tb_project_apply_settings(project, settings, diagnostics)`: Put the project's defaults of settings into the settings' default file layer, under the player's own
- `tb_project_result tb_project_check(project, vfs, stage, diagnostics)`: Check a project and every scene it names, its start-up scene, its flow's and its persistent scenes
- `const char *tb_project_result_name(tb_project_result result)`: Name a result

### `badger/scene.h`

Scenes at run time: a `badger-scene` file made into a tree of actors, its instances placed and their overrides applied, its base scene extended; a stack of scenes; and a project's flow between them.

- `tb_scene_result tb_scene_load(registry, vfs, path, options, scene, diagnostics)`: Load a scene
- `void tb_scene_destroy(tb_scene *scene)`: Release a scene
- `const char *tb_scene_path(const tb_scene *scene)`: The scene's path
- `tb_data_node *tb_scene_root(tb_scene *scene)`: The scene's own values, its base's where it extends one
- `const char *tb_scene_role(const tb_scene *scene)`: The scene's `role`
- `size_t tb_scene_actor_count(const tb_scene *scene)`: Actors in the scene, at every depth
- `tb_actor tb_scene_find(const tb_scene *scene, const char *path)`: An actor by its path of IDs, `ship/gun`, through instances too
- `tb_actor tb_scene_first_child(const tb_scene *scene, tb_actor parent)`: The first actor at the top of the scene
- `tb_actor tb_scene_next_sibling(const tb_scene *scene, tb_actor actor)`: The actor after one among its siblings, in their order
- `tb_actor tb_scene_parent(const tb_scene *scene, tb_actor actor)`: An actor's parent
- `bool tb_actor_is_none(tb_actor actor)`: Whether a handle is #TB_ACTOR_NONE
- `bool tb_scene_alive(const tb_scene *scene, tb_actor actor)`: Whether a handle names an actor of the scene that is alive
- `const char *tb_actor_id(const tb_scene *scene, tb_actor actor)`: An actor's ID
- `const char *tb_actor_name(const tb_scene *scene, tb_actor actor)`: An actor's name
- `bool tb_actor_enabled(const tb_scene *scene, tb_actor actor)`: Whether an actor is enabled
- `bool tb_actor_has_tag(const tb_scene *scene, tb_actor actor, const char *tag)`: Whether an actor has a tag
- `size_t tb_actor_path(const tb_scene *scene, tb_actor actor, char *buffer, size_t capacity)`: An actor's path of IDs from the top of the scene, `ship/gun`
- `tb_data_node *tb_actor_components(const tb_scene *scene, tb_actor actor)`: An actor's components
- `tb_data_node *tb_actor_component(const tb_scene *scene, tb_actor actor, const char *key)`: An actor's component of a key, `"light"` or `"light#rim"`
- `void tb_scene_remove(tb_scene *scene, tb_actor actor)`: Remove an actor and every actor under it
- `tb_scene_result tb_scene_spawn(scene, parent, id, instance, spawned, diagnostics)`: Place a scene under an actor while the scene runs
- `bool tb_scene_add_behavior(tb_scene *scene, const tb_scene_behavior *behavior)`: Add a behavior
- `void tb_scene_start(tb_scene *scene)`: Start a scene
- `void *tb_actor_behavior_state(const tb_scene *scene, tb_actor actor, const char *key)`: What a behavior's attach gave for an actor's component, such as the script instance of its `"script"`
- `bool tb_scene_started(const tb_scene *scene)`: Whether a scene has started and not stopped
- `void tb_scene_fixed_update(tb_scene *scene, double seconds)`: Call `fixed_update` of what runs on each enabled actor, in the order they entered
- `void tb_scene_update(tb_scene *scene, double seconds)`: Call `update` of what runs on each enabled actor, in the order they entered
- `void tb_scene_late_update(tb_scene *scene, double seconds)`: Call `late_update` of what runs on each enabled actor, after every `update` of the frame
- `bool tb_scene_input(tb_scene *scene, tb_scene_input_event *event)`: Give an input event to what runs on each enabled actor, in the order they entered, until one consumes it
- `void tb_actor_set_enabled(tb_scene *scene, tb_actor actor, bool enabled)`: Enable or disable an actor
- `void tb_scene_set_paused(tb_scene *scene, bool paused)`: Pause or resume a scene
- `bool tb_scene_paused(const tb_scene *scene)`: Whether a scene is paused
- `void tb_scene_stop(tb_scene *scene)`: Stop a scene
- `tb_scene_stack *tb_scene_stack_create(void)`: Create an empty stack
- `void tb_scene_stack_destroy(tb_scene_stack *stack)`: Release a stack and every scene on it
- `bool tb_scene_stack_add_behavior(tb_scene_stack *stack, const tb_scene_behavior *behavior)`: Add a behavior to every scene the stack is given from now on
- `tb_scene_result tb_scene_stack_remove_behavior(tb_scene_stack *stack, const char *component)`: Take a behavior off a stack
- `tb_scene_result tb_scene_stack_push(tb_scene_stack *stack, tb_scene *scene)`: Put a scene on top, over what is there
- `bool tb_scene_stack_pop(tb_scene_stack *stack)`: Take the top scene off and destroy it
- `tb_scene_result tb_scene_stack_replace(tb_scene_stack *stack, tb_scene *scene)`: Destroy every scene on the stack and put one in their place
- `size_t tb_scene_stack_count(const tb_scene_stack *stack)`: Scenes on the stack
- `tb_scene *tb_scene_stack_at(const tb_scene_stack *stack, size_t index)`: A scene by position, from the bottom
- `bool tb_scene_stack_paused(const tb_scene_stack *stack, size_t index)`: Whether a scene of the stack is paused
- `void tb_scene_stack_update(tb_scene_stack *stack, double seconds)`: tb_scene_update() of each scene that is not paused, bottom to top
- `void tb_scene_stack_fixed_update(tb_scene_stack *stack, double seconds)`: tb_scene_fixed_update() of each scene that is not paused, bottom to top
- `void tb_scene_stack_late_update(tb_scene_stack *stack, double seconds)`: tb_scene_late_update() of each scene that is not paused, bottom to top
- `bool tb_scene_stack_input(tb_scene_stack *stack, tb_scene_input_event *event)`: tb_scene_input() of the scenes that are not paused, top to bottom, until one consumes the event
- `bool tb_flow_create(tb_data_document *project, tb_flow **flow)`: Create a project's flow, in its initial state
- `void tb_flow_destroy(tb_flow *flow)`: Release a flow
- `const char *tb_flow_state(const tb_flow *flow)`: The state a flow is in
- `const char *tb_flow_scene(const tb_flow *flow)`: The scene of the state a flow is in
- `bool tb_flow_send(tb_flow *flow, const char *event, tb_flow_change *change)`: An event a scene sent, `"play"`, `"next"`
- `bool tb_flow_update(tb_flow *flow, double seconds, tb_flow_change *change)`: Time passed in the state
- `const char *tb_scene_result_name(tb_scene_result result)`: Name a result

### `badger/script.h`

Ruby scripts: a state that loads Ruby source files through a VFS and runs them, with the engine's allocator, log, and errors.

- `size_t tb_script_feature_count(void)`: The features the engine knows, compiled in or not
- `const tb_script_feature *tb_script_feature_at(size_t index)`: A feature the engine knows, in a fixed order
- `const tb_script_feature *tb_script_feature_find(const char *name)`: A feature the engine knows, by name
- `tb_script_result tb_script_features_check(features, count, culprit)`: Whether features may be granted together
- `const tb_script_console *tb_script_standard_console(void)`: The process's standard input, output and error, through badger/process.h
- `tb_script_result tb_script_create(const tb_script_config *config, tb_script **script)`: Make a script state
- `void tb_script_destroy(tb_script *script)`: Release a state and everything its scripts made
- `tb_script_result tb_script_require(tb_script *script, const char *name)`: Run a script of the roots, once
- `bool tb_script_defines(const tb_script *script, const char *method)`: Whether the state's scripts define a method at the top level
- `tb_script_result tb_script_call_with_strings(script, method, strings, count)`: Call a method defined at the top level with one argument
- `tb_script_result tb_script_eval(script, name, source, length)`: Compile and run Ruby source that is not a file, such as a console line
- `void tb_script_interrupt(tb_script *script)`: Ask the Ruby running in a state to stop
- `void tb_script_interrupt_clear(tb_script *script)`: Forget a request of tb_script_interrupt() that no Ruby has heard yet
- `tb_script_result tb_script_compile(name, source, length, bytecode, size, syntax)`: Compile a Ruby source file to bytecode
- `tb_script_result tb_script_session_create(script, name, session)`: Open a session on a state
- `void tb_script_session_destroy(tb_script_session *session)`: Close a session
- `tb_script *tb_script_session_script(const tb_script_session *session)`: The state a session evaluates in
- `tb_script_entry_status tb_script_session_check(session, source, length)`: Whether a source is a whole entry
- `tb_script_result tb_script_session_eval(session, source, length, value)`: Evaluate an entry at the top level, keeping its local variables for the next
- `size_t tb_script_session_tokens(session, source, length, tokens, capacity)`: The tokens of a source, in order
- `void tb_script_session_names(session, each, context)`: Every name an entry may begin with at the top level
- `tb_script_result tb_script_session_members(session, receiver, length, kind, each, context)`: The names that may follow a receiver
- `tb_script_result tb_script_files(script, directory, length, each, context)`: The scripts and directories a `require` may name in a directory of the state's roots
- `tb_script_result tb_script_define_class(tb_script *script, const tb_script_class *definition)`: Define a class whose methods are C functions, in a state
- `tb_script_result tb_script_define_error(tb_script *script, const char *name)`: Define an error class, a subclass of `Badger::Error`, that methods defined in C raise with...
- `bool tb_script_call_integer(tb_script_call *call, size_t index, int64_t *value)`: An argument that is an Integer
- `bool tb_script_call_float(tb_script_call *call, size_t index, double *value)`: An argument that is a Float
- `bool tb_script_call_string(call, index, text, length)`: An argument that is a String
- `bool tb_script_call_bool(tb_script_call *call, size_t index, bool *value)`: An argument that is `true` or `false`
- `void *tb_script_call_object(const tb_script_call *call)`: The C object the receiver wraps
- `bool tb_script_call_set_object(tb_script_call *call, void *object)`: Give the receiver, an instance of a class defined in C, the C object it wraps
- `void tb_script_return_integer(tb_script_call *call, int64_t value)`: Return an Integer
- `void tb_script_return_float(tb_script_call *call, double value)`: Return a Float
- `void tb_script_return_string(tb_script_call *call, const char *text, size_t length)`: Return a String, a copy of the bytes
- `void tb_script_return_bool(tb_script_call *call, bool value)`: Return `true` or `false`
- `void tb_script_call_raise(tb_script_call *call, const char *error_class, const char *message)`: Raise an error when the method's function returns, in place of its value
- `tb_script_libraries *tb_script_libraries_create(void)`: Make an empty registry of native libraries
- `void tb_script_libraries_destroy(tb_script_libraries *libraries)`: Release a registry
- `tb_script_result tb_script_libraries_add(libraries, library)`: Add a native library
- `tb_script_result tb_script_libraries_remove(tb_script_libraries *libraries, const char *name)`: Remove a native library by its name
- `size_t tb_script_libraries_users(const tb_script_libraries *libraries, const char *name)`: How many states hold what a native library defined
- `size_t tb_script_libraries_count(const tb_script_libraries *libraries)`: How many native libraries the registry holds
- `const tb_script_library *tb_script_libraries_at(libraries, index)`: A native library, by index, in the order they were added
- `const tb_script_library *tb_script_libraries_find(libraries, name)`: A native library, by its name
- `tb_script_result tb_script_instance_create(script, config, instance)`: Make an instance of a script class
- `void tb_script_instance_destroy(tb_script_instance *instance)`: Release an instance
- `tb_script_result tb_script_instance_enter(tb_script_instance *instance)`: Call `enter`
- `tb_script_result tb_script_instance_ready(tb_script_instance *instance)`: Call `ready`
- `tb_script_result tb_script_instance_fixed_update(tb_script_instance *instance, double seconds)`: Call `fixed_update(dt)`, once a fixed tick of the simulation
- `tb_script_result tb_script_instance_update(tb_script_instance *instance, double seconds)`: Call `update(dt)`, once a frame
- `tb_script_result tb_script_instance_late_update(tb_script_instance *instance, double seconds)`: Call `late_update(dt)`, once a frame, after every `update`
- `tb_script_result tb_script_instance_input(instance, event)`: Call `on_input(event)`
- `tb_script_result tb_script_instance_enabled(tb_script_instance *instance)`: Call `on_enabled`
- `tb_script_result tb_script_instance_disabled(tb_script_instance *instance)`: Call `on_disabled`
- `tb_script_result tb_script_instance_paused(tb_script_instance *instance)`: Call `on_paused`
- `tb_script_result tb_script_instance_resumed(tb_script_instance *instance)`: Call `on_resumed`
- `tb_script_result tb_script_instance_leave(tb_script_instance *instance)`: Call `leave`
- `tb_script_result tb_script_instance_connect(instance, signal, function, context)`: Connect a C function to a signal the instance's class declares
- `tb_script_result tb_script_instance_emit(tb_script_instance *instance, const char *signal)`: Emit a signal of the instance, without arguments
- `tb_script *tb_script_instance_state(const tb_script_instance *instance)`: The state an instance belongs to
- `bool tb_script_instance_floats(instance, property, values, count)`: Read numbers an instance holds in a property
- `const char *tb_script_instance_id(const tb_script_instance *instance)`: The actor's ID an instance was made with
- `void tb_script_scene_behavior(tb_script *script, struct tb_scene_behavior *behavior)`: The behavior that runs a scene's `script` components with a state's classes (badger/scene.h)
- `bool tb_script_debugger_available(void)`: Whether this build carries the debugger
- `tb_script_result tb_script_debugger_attach(script, config, debugger)`: Attach a debugger to a state
- `void tb_script_debugger_detach(tb_script_debugger *debugger)`: Detach and release a debugger
- `tb_script_result tb_script_debugger_break_line(debugger, file, line, condition, id)`: Break at a line of a file
- `tb_script_result tb_script_debugger_break_method(debugger, method, condition, id)`: Break when a method is entered
- `tb_script_result tb_script_debugger_watch(debugger, expression, id)`: Stop when an expression's value changes
- `bool tb_script_debugger_delete(tb_script_debugger *debugger, int id)`: Delete a breakpoint or a watch by its ID
- `size_t tb_script_debugger_frame_count(const tb_script_debugger *debugger)`: Frames of the backtrace of the stop, the innermost first
- `void tb_script_debugger_frame(debugger, index, frame)`: A frame of the stop's backtrace
- `bool tb_script_debugger_select(tb_script_debugger *debugger, size_t index)`: Choose the frame the variables and expressions are of
- `size_t tb_script_debugger_variable_count(debugger, which)`: Variables of the selected frame
- `void tb_script_debugger_variable(debugger, which, index, name, value)`: A variable of the selected frame, its name and its value as Ruby's inspect gives it
- `tb_script_result tb_script_debugger_evaluate(debugger, expression, value)`: Evaluate Ruby in the selected frame
- `size_t tb_script_test_count(tb_script *script)`: Collect the tests the state's scripts define
- `const char *tb_script_test_name(const tb_script *script, size_t index)`: A test's name
- `tb_script_result tb_script_test_run(script, index, status)`: Run a test
- `const char *tb_script_test_status_name(tb_script_test_status status)`: A short name of a status
- `const tb_script_error *tb_script_last_error(const tb_script *script)`: What went wrong in the last call that did not return OK
- `const char *tb_script_result_name(tb_script_result result)`: A short name of a result, such as "syntax error"

### `badger/module.h`

Native modules: C code that extends the runtime through its registries, linked into a program or loaded while it runs, by one contract.

- `const void *tb_module_runtime(void)`: An address that names this copy of the runtime
- `tb_module_registry *tb_module_registry_create(const tb_module_host *host)`: Make an empty registry
- `size_t tb_module_registry_destroy(tb_module_registry *registry)`: Unload every module, the last loaded first
- `tb_module_result tb_module_registry_add(registry, module, error)`: Take a module linked into the program
- `tb_module_result tb_module_registry_load(registry, name, search, error)`: Load a module from a shared library
- `tb_module_result tb_module_registry_unload(registry, name, error)`: Unload a module by its name
- `tb_module_result tb_module_registry_reload(registry, name, error)`: Unload a module and take it again from where it came
- `size_t tb_module_registry_count(const tb_module_registry *registry)`: How many modules the registry holds
- `const tb_module *tb_module_registry_at(const tb_module_registry *registry, size_t index)`: A module, by index, in the order they were taken
- `const tb_module *tb_module_registry_find(const tb_module_registry *registry, const char *name)`: A module, by name
- `bool tb_module_registry_is_dynamic(const tb_module_registry *registry, const char *name)`: Whether a module was loaded from a shared library
- `const char *tb_module_result_name(tb_module_result result)`: Name a result

## Windows and input

A window, its events, and what a player presses.

### `badger/window.h`

Windows and displays: the window a game draws into, the monitors it may fill, and the events the system sends it.

- `tb_window_result tb_window_system_open(options, system, error)`: Connect to the system's windowing
- `void tb_window_system_close(tb_window_system *system)`: Close a window system
- `tb_window_backend tb_window_system_backend(const tb_window_system *system)`: The windowing a window system connected to
- `size_t tb_window_system_display_count(const tb_window_system *system)`: The number of displays
- `void tb_window_system_display(const tb_window_system *system, size_t index, tb_display *display)`: Describe a display
- `bool tb_window_system_poll(tb_window_system *system, tb_window_event *event)`: Take the next event, reading what the system has sent first
- `void tb_window_system_wait(tb_window_system *system, uint64_t nanoseconds)`: Wait until the system sends a message, tb_window_system_wake() is called
- `void tb_window_system_wake(tb_window_system *system)`: End a wait of the window system's thread, from any thread
- `void tb_window_system_set_refresh(system, refresh, context)`: Have a window system call back while the system holds its thread in a loop of its own
- `tb_window_result tb_window_create(system, options, window, error)`: Create a window and show it
- `void tb_window_destroy(tb_window *window)`: Destroy a window, giving back any display mode it set
- `tb_window_result tb_window_configure(window, options, error)`: Change a window's mode, display, size
- `void tb_window_state_of(const tb_window *window, tb_window_state *state)`: Where a window is, how large
- `void tb_window_native_of(const tb_window *window, tb_window_native *native)`: The system's own handles of a window
- `tb_window_result tb_window_confirm(window, title, message, confirmed)`: Ask the player a yes-or-no question in the system's own dialog, over a window
- `tb_window_result tb_window_present_pixels(window, pixels, error)`: Show an image in a window
- `tb_window_result tb_window_set_relative_mouse(window, relative, error)`: Turn relative mouse mode on or off
- `void tb_window_set_cursor(tb_window *window, tb_cursor cursor)`: Give the cursor a shape while it is over a window's client area
- `void tb_window_show_cursor(tb_window *window, bool shown)`: Show or hide the cursor while it is over a window's client area
- `tb_clipboard_result tb_clipboard_query(system, id, format)`: Ask whether a clipboard holds content in a format, without fetching it
- `tb_clipboard_result tb_clipboard_read(system, id, format, bytes, length)`: Take a copy of a clipboard's content in a format
- `tb_clipboard_result tb_clipboard_write(system, id, items, count)`: Put content on a clipboard, in one format or several, in place of whatever it held
- `uint64_t tb_clipboard_change_count(tb_window_system *system, tb_clipboard_id id)`: A number that is another whenever a clipboard's content has changed
- `const char *tb_clipboard_result_name(tb_clipboard_result result)`: Name a clipboard result
- `const char *tb_window_backend_name(tb_window_backend backend)`: Name a backend
- `const char *tb_window_result_name(tb_window_result result)`: Name a result
- `const char *tb_key_name(tb_key key)`: Name a key
- `bool tb_window_system_key_label(system, key, label, capacity)`: Look up the active layout's unmodified label for a physical key
- `const char *tb_mouse_button_name(tb_mouse_button button)`: Name a mouse button

### `badger/viewport.h`

The display policy: how an app's design resolution is placed on a frame of any size and shape, after Godot's stretch settings, and the viewport it gives.

- `tb_viewport tb_viewport_compute(policy, frame)`: The viewport a policy gives a frame
- `tb_vec2 tb_viewport_to_pixels(const tb_viewport *viewport, tb_vec2 units)`: The pixel of the frame where a point in units is drawn
- `tb_vec2 tb_viewport_from_pixels(const tb_viewport *viewport, tb_vec2 pixel)`: The point in units drawn at a pixel of the frame
- `bool tb_viewport_contains(const tb_viewport *viewport, tb_vec2 pixel)`: Whether a pixel of the frame is inside the viewport's rectangle, not on its bars
- `float tb_viewport_aspect_of(const tb_viewport *viewport)`: The viewport's aspect, width over height of what it shows
- `float tb_viewport_design_aspect(const tb_viewport *viewport)`: The design's aspect, width over height of the design rectangle
- `tb_vec2 tb_viewport_anchor(const tb_viewport *viewport, tb_vec2 anchor)`: A point of the visible rectangle, in units, by its anchor
- `tb_vec2 tb_viewport_design_anchor(const tb_viewport *viewport, tb_vec2 anchor)`: A point of the design rectangle, in units, by its anchor
- `float tb_viewport_uniform_scale(const tb_viewport *viewport)`: The pixels a unit of what must not stretch, such as text
- `tb_orientation tb_orientation_of(uint32_t width, uint32_t height)`: The orientation of a size
- `const char *tb_orientation_name(tb_orientation orientation)`: An orientation's name
- `tb_viewport_policy tb_viewport_policy_oriented(policy, permitted, frame_width, frame_height)`: A policy with its design turned to suit a frame, among the orientations an app permits
- `void tb_viewport_policy_from_settings(engine, policy)`: The policy the engine's settings describe
- `float tb_viewport_aspect_ratio_from_settings(const struct tb_engine_settings *engine)`: The player's aspect ratio, from `display.aspect_ratio`
- `bool tb_viewport_parse_color(const char *text, tb_vec4 *color)`: A color written `#rrggbb`
- `const char *tb_viewport_aspect_name(tb_viewport_aspect aspect)`: An aspect's name as `display.stretch_aspect` spells it
- `const char *tb_viewport_scale_mode_name(tb_viewport_scale_mode mode)`: A scale mode's name
- `const char *tb_viewport_render_mode_name(tb_viewport_render_mode mode)`: A render mode's name

### `badger/input.h`

Input: actions that a game reads, and the keys, buttons and axes that drive them, after Unreal's Enhanced Input.

- `tb_input *tb_input_create(const tb_input_options *options)`: Make an input
- `void tb_input_destroy(tb_input *input)`: Destroy an input, its players, actions, contexts and bindings
- `size_t tb_input_player_count(const tb_input *input)`: An input's players
- `tb_input_player *tb_input_player_at(tb_input *input, size_t index)`: One of an input's players
- `size_t tb_input_player_index(const tb_input_player *player)`: A player's index in its input
- `tb_input *tb_input_player_input(const tb_input_player *player)`: The input a player is of
- `void tb_input_assign_device(tb_input *input, tb_input_device device, size_t player)`: Give a device's keys to a player, from the next key it feeds
- `size_t tb_input_device_player(const tb_input *input, tb_input_device device)`: The player a device belongs to
- `void tb_input_set_settings(tb_input *input, const tb_input_settings *settings)`: Set the player's settings that settings modifiers apply, from the next tick
- `void tb_input_follow_settings(tb_input *input, const struct tb_engine_settings *engine)`: Read the player's settings from the engine's `controls.*` settings at the start of every tick
- `void tb_input_get_settings(const tb_input *input, tb_input_settings *settings)`: The settings the last tick used
- `tb_input_action tb_input_create_action(tb_input *input, const tb_input_action_desc *desc)`: Make an action
- `const char *tb_input_check_action(const tb_input *input, const tb_input_action_desc *desc)`: Why an action could not be made
- `tb_input_action tb_input_find_action(const tb_input *input, const char *name)`: An action by name
- `size_t tb_input_action_count(const tb_input *input)`: An input's actions
- `tb_input_action tb_input_action_at(const tb_input *input, size_t index)`: An action by its place, in the order made
- `const char *tb_input_action_name(const tb_input *input, tb_input_action action)`: An action's name
- `tb_input_value_type tb_input_action_type(const tb_input *input, tb_input_action action)`: An action's type
- `tb_input_context tb_input_create_context(tb_input *input, const char *name)`: Make a mapping context
- `tb_input_context tb_input_find_context(const tb_input *input, const char *name)`: A context by name
- `size_t tb_input_context_count(const tb_input *input)`: An input's contexts
- `tb_input_context tb_input_context_at(const tb_input *input, size_t index)`: A context by its place, in the order made
- `const char *tb_input_context_name(const tb_input *input, tb_input_context context)`: A context's name
- `void tb_input_context_map(input, context, desc)`: Add a mapping to a context
- `const char *tb_input_check_mapping(const tb_input *input, const tb_input_mapping_desc *desc)`: Why a mapping could not be added
- `size_t tb_input_context_mapping_count(const tb_input *input, tb_input_context context)`: A context's mappings
- `void tb_input_context_set_action_rules(input, context, desc)`: Set the modifiers and triggers a context adds to its mappings of an action, in place of any it had
- `void tb_input_context_swap_keys(input, context, first, second)`: Let two keys change places in the defaults of a context's mappings
- `void tb_input_context_swapped_keys(input, context, first, second)`: The two keys a context swaps
- `const char *tb_input_check_action_rules(input, desc)`: Why action rules could not be set
- `void tb_input_add_context(tb_input_player *player, tb_input_context context, int32_t priority)`: Add a context to a player's stack
- `bool tb_input_remove_context(tb_input_player *player, tb_input_context context)`: Take a context from a player's stack
- `void tb_input_clear_contexts(tb_input_player *player)`: Take every context from a player's stack
- `bool tb_input_has_context(const tb_input_player *player, tb_input_context context)`: Whether a player has a context
- `bool tb_input_feed_window_event(tb_input *input, const tb_window_event *event)`: Gather a window's event
- `void tb_input_feed_key(input, device, key, value)`: Gather a key's value from a device
- `void tb_input_feed_gamepad(input, device, state)`: Gather a gamepad's state
- `void tb_input_tick(tb_input *input, double seconds)`: Evaluate every player's actions with the input gathered since the last tick, call the callbacks bound to...
- `uint64_t tb_input_tick_count(const tb_input *input)`: The ticks an input has evaluated
- `double tb_input_seconds(const tb_input *input)`: The sum of the lengths of an input's ticks, in seconds
- `tb_input_value tb_input_key_value(const tb_input_player *player, tb_input_key key)`: A key's value as the last tick saw it
- `void tb_input_get_action_status(player, action, status)`: An action as the last tick left it
- `tb_input_value tb_input_action_value(const tb_input_player *player, tb_input_action action)`: An action's value
- `bool tb_input_action_active(const tb_input_player *player, tb_input_action action)`: Whether an action's value is not zero
- `bool tb_input_action_triggered(const tb_input_player *player, tb_input_action action)`: Whether an action triggered in the last tick
- `uint32_t tb_input_action_events(const tb_input_player *player, tb_input_action action)`: An action's #tb_input_event bits of the last tick
- `tb_input_trigger_state tb_input_action_state(player, action)`: An action's state
- `tb_input_binding tb_input_bind(player, action, events, callback, user)`: Call a function on an action's events, from inside tb_input_tick(), after every action of the player has been...
- `void tb_input_unbind(tb_input_player *player, tb_input_binding binding)`: Stop calling a binding
- `tb_input_action tb_input_map_action(input, name, keys, key_count)`: Make an action that keys, mouse buttons and gamepad buttons drive
- `tb_input_action tb_input_map_axis(input, name, negative, negative_count, positive, positive_count)`: Make an action of one axis, from -1 to 1
- `bool tb_input_pressed(tb_input *input, size_t player, const char *name)`: Whether an action, by its name, went down in the last tick
- `bool tb_input_down(tb_input *input, size_t player, const char *name)`: Whether an action, by its name, is held
- `bool tb_input_released(tb_input *input, size_t player, const char *name)`: Whether an action, by its name, was let go in the last tick
- `tb_input_value tb_input_value_of(tb_input *input, size_t player, const char *name)`: An action's value, by its name
- `tb_input_recording *tb_input_recording_create(void)`: Make an empty recording
- `void tb_input_recording_destroy(tb_input_recording *recording)`: Destroy a recording
- `size_t tb_input_recording_tick_count(const tb_input_recording *recording)`: The ticks a recording holds
- `void tb_input_record(tb_input *input, tb_input_recording *recording)`: Record every tick from now on at the end of a recording
- `void tb_input_replay_tick(tb_input *input, const tb_input_recording *recording, size_t tick)`: Replay one recorded tick
- `void tb_input_recording_info_of(recording, info)`: What a recording was made with
- `uint64_t tb_input_fingerprint(const tb_input *input)`: A number that stands for what an input's keys mean
- `tb_input_recording_result tb_input_recording_check(recording, input, tick_seconds)`: Whether a recording was made for an input like this one
- `tb_input_recording_result tb_input_recording_save(recording, sink)`: Write a recording to a stream
- `tb_input_recording_result tb_input_recording_load(source, recording)`: Read a recording that tb_input_recording_save() wrote, from a stream's position to the recording's end
- `const char *tb_input_recording_result_name(tb_input_recording_result result)`: A short name of a result, such as "truncated"
- `const char *tb_input_key_name(tb_input_key key)`: A key's name
- `tb_input_key tb_input_find_key(const char *name, size_t length)`: A key by its name
- `tb_input_value_type tb_input_key_type(tb_input_key key)`: The type of a key's value
- `tb_input_key tb_input_key_from_window(tb_key key)`: The key of a window's key
- `tb_input_key tb_input_key_from_mouse_button(tb_mouse_button button)`: The key of a mouse button
- `tb_input_key tb_input_key_from_gamepad_button(tb_gamepad_button button)`: The key of a gamepad's button
- `tb_input_key tb_input_key_from_gamepad_axis(tb_gamepad_axis axis)`: The key of a gamepad's axis
- `uint32_t tb_input_key_class_of(tb_input_key key)`: The class a key is of
- `void tb_input_context_mapping_at(input, context, mapping, info)`: A context's mapping, by its place in the order mapped
- `tb_input_key tb_input_binding_key(player, context, mapping)`: The key a player's mapping is bound to
- `void tb_input_rebind(player, context, mapping, key)`: Bind a player's mapping to another key, from the next tick
- `bool tb_input_is_rebound(player, context, mapping)`: Whether a player's mapping is bound to other than its default
- `void tb_input_reset_binding(tb_input_player *player, tb_input_context context, size_t mapping)`: Bind a player's mapping to its default again
- `void tb_input_reset_bindings(tb_input_player *player)`: Bind every mapping of a player to its default again
- `size_t tb_input_rebind_count(const tb_input_player *player)`: How many of a player's mappings are rebound
- `size_t tb_input_find_conflicts(player, context, mapping, key, conflicts, capacity)`: The mappings of a context whose keys a key would collide with for a player
- `tb_input_key tb_input_find_binding(player, context, action, classes)`: The key a prompt shows for an action
- `tb_input_device tb_input_player_last_device(const tb_input_player *player)`: The device that last gave a player a key
- `void tb_input_listen(tb_input *input, const tb_input_listen_desc *desc)`: Listen for the next key a player presses or moves
- `void tb_input_stop_listening(tb_input *input)`: Stop listening
- `tb_input_listen_state tb_input_listen_result(const tb_input *input, tb_input_capture *capture)`: Where a listener stands
- `void tb_input_key_prompt(tb_input_key key, tb_gamepad_family family, tb_input_prompt *prompt)`: How a key is shown for a family of gamepads
- `void tb_input_key_prompt_for_window(system, key, family, prompt)`: Resolve a prompt using the keyboard layout of a window system
- `tb_input_file_result tb_input_load(input, text, length, name, error)`: Make the actions and contexts of a file's text (see `docs/input.md`), all or nothing
- `tb_input_file_result tb_input_load_file(input, vfs, path, error)`: Make the actions and contexts of a file read through a VFS
- `tb_input_file_result tb_input_save(input, sink, error)`: Write every action and context of an input as a file that tb_input_load() reads back to the same
- `tb_input_file_result tb_input_load_bindings(player, text, length, name, error)`: Give a player the rebinds of a bindings file's text (see `docs/input.md`), in place of every rebind the...
- `tb_input_file_result tb_input_load_bindings_file(player, vfs, path, error)`: Give a player the rebinds of a bindings file read through a VFS
- `tb_input_file_result tb_input_save_bindings(player, sink, error)`: Write a player's rebinds, the differences from the defaults alone
- `tb_input_file_result tb_input_load_ui(tb_input *input, tb_input_file_error *error)`: Make the engine's interface actions and their context, `ui`
- `const char *tb_input_ui_definitions(size_t *length)`: The text of the engine's ui definitions, a `badger-input` file

### `badger/gamepad.h`

Gamepads: the controllers a player holds, read in one standard layout, with rumble where the platform has it.

- `tb_gamepad_result tb_gamepad_system_open(tb_gamepad_system **system, tb_gamepad_error *error)`: Connect to the platform's gamepads
- `void tb_gamepad_system_close(tb_gamepad_system *system)`: Stop every pad's rumble and close a gamepad system
- `void tb_gamepad_system_poll(tb_gamepad_system *system)`: Read every pad
- `bool tb_gamepad_system_next_event(tb_gamepad_system *system, tb_gamepad_event *event)`: Take the next event the polls queued
- `size_t tb_gamepad_system_add_mappings(system, text, length)`: Add mappings to those the system reads pads by
- `void tb_gamepad_system_set_vibration(tb_gamepad_system *system, float scale)`: Set how strongly pads rumble
- `void tb_gamepad_system_set_focus(tb_gamepad_system *system, bool focused)`: Say whether the game has the focus
- `void tb_gamepad_get_state(const tb_gamepad_system *system, size_t slot, tb_gamepad_state *state)`: A slot's pad
- `void tb_gamepad_get_info(const tb_gamepad_system *system, size_t slot, tb_gamepad_info *info)`: What a slot's pad is
- `bool tb_gamepad_rumble(system, slot, rumble)`: Rumble a pad's motors for a time, in place of any rumble it had, each motor multiplied by the system's...
- `const char *tb_gamepad_result_name(tb_gamepad_result result)`: Name a result
- `const char *tb_gamepad_button_name(tb_gamepad_button button)`: Name a button
- `const char *tb_gamepad_axis_name(tb_gamepad_axis axis)`: Name an axis
- `const char *tb_gamepad_family_name(tb_gamepad_family family)`: Name a family
- `const char *tb_gamepad_mapping_source_name(tb_gamepad_mapping_source source)`: Name where a layout comes from
- `tb_gamepad_family tb_gamepad_family_from_usb(uint16_t vendor, uint16_t product)`: The family of a pad by its USB vendor and product
- `bool tb_gamepad_button_down(const tb_gamepad_state *state, tb_gamepad_button button)`: Whether a button of a state is down
- `bool tb_gamepad_analog_button(float value, bool was_down, const tb_gamepad_threshold *threshold)`: Turn an analog value into a button
- `uint32_t tb_gamepad_virtual_buttons(state, previous, thresholds)`: The buttons a pad's sticks and triggers make, each through tb_gamepad_analog_button()

### `badger/first_person.h`

A first-person controller: a camera that flies (noclip), steered by the mouse and by what a tick's actions ask of it, as Unreal's spectator pawn is.

- `tb_first_person_look_options tb_first_person_look_from_settings(engine)`: The mouse's look as the player set it
- `tb_first_person tb_first_person_spawn(tb_vec3 position, float yaw)`: A controller at `position`, looking level at `yaw`, asking nothing, the mouse not yet captured
- `float tb_first_person_clamp_pitch(float pitch)`: `pitch` held within #TB_FIRST_PERSON_MOST_PITCH of level
- `tb_quat tb_first_person_orientation(float yaw, float pitch)`: The view's rotation from looking down -Z
- `void tb_first_person_basis(yaw, pitch, forward, right, up)`: The view's axes for a yaw and a pitch, each of unit length
- `float tb_first_person_vertical_fov(float horizontal_degrees)`: The vertical field of view, in radians, of `graphics.field_of_view`
- `tb_vec3 tb_first_person_move_direction(float yaw, const tb_first_person_intent *intent)`: The way an intent moves the controller, at most of unit length
- `void tb_first_person_look(player, delta_x, delta_y, options)`: Turn the view by the mouse's motion, in the window's relative units
- `void tb_first_person_let_go(tb_first_person *player)`: Ask nothing more of the controller
- `bool tb_first_person_event(player, event, options, request)`: A window event
- `void tb_first_person_tick(tb_first_person *player, double seconds)`: One fixed tick of `seconds`
- `tb_vec3 tb_first_person_eye(const tb_first_person *player, double alpha)`: Where the eye is drawn, `alpha` of the way from the tick before the last to the last

## Drawing

Frames in 2D and 3D, from the canvas down to the render hardware interface.

### `badger/renderer.h`

The renderer: frames drawn to a window from a camera, meshes, and debug drawing, through the render graph and the RHI.

- `tb_camera tb_camera_perspective(float vertical_fov)`: A perspective camera at the origin looking down −Z, near plane at 0.1
- `tb_camera tb_camera_orthographic(float height)`: An orthographic camera at the origin looking down −Z, showing `height` of the world from top to bottom, from...
- `bool tb_camera_look_at(tb_camera *camera, tb_vec3 eye, tb_vec3 target)`: Place a camera at `eye`, looking at `target` with +Y up
- `tb_mat4 tb_camera_view(const tb_camera *camera)`: The camera's view matrix
- `tb_mat4 tb_camera_projection_of(const tb_camera *camera, float aspect)`: The camera's projection for a view of an aspect (width over height), without a reference aspect
- `tb_mat4 tb_camera_projection_fit(const tb_camera *camera, float aspect, float reference_aspect)`: The camera's projection for a view of an aspect, its field of view given at a reference aspect and held by...
- `tb_vec2 tb_camera_half_extent(const tb_camera *camera, float aspect, float reference_aspect)`: Half the extents of the view that tb_camera_projection_fit() gives, across and down
- `tb_mat4 tb_camera_projection_in(camera, aspect, reference_aspect, rect)`: The camera's projection for a view
- `tb_ray tb_camera_ray(camera, aspect, reference_aspect, point)`: The ray a camera sees along at a point of its picture
- `const char *tb_camera_axis_constraint_name(tb_camera_axis_constraint constraint)`: A constraint's name
- `tb_rhi_result tb_renderer_create(options, renderer, error)`: Make a renderer
- `void tb_renderer_destroy(tb_renderer *renderer)`: Destroy a renderer, waiting for the GPU
- `tb_rhi_result tb_renderer_recover_device(tb_renderer *renderer, tb_rhi_error *error)`: Recover a reported device loss on a supported backend and restore renderer-owned assets
- `tb_rhi_result tb_renderer_stage_resources(renderer, options, library, staged, error)`: Stage the renderer's persistent scene resources on an independent destination device
- `tb_rhi_result tb_renderer_switch_device(renderer, options, shaders, error)`: Switch devices between frames, preserving renderer-owned scene handles and indices
- `tb_rhi_result tb_renderer_check_device(renderer, check, report, error)`: Prove that a change of the graphics device keeps what the renderer draws
- `tb_rhi_device *tb_renderer_device(tb_renderer *renderer)`: The renderer's device
- `void tb_renderer_size(const tb_renderer *renderer, uint32_t *width, uint32_t *height)`: The size of the frames in pixels
- `const struct tb_render_graph *tb_renderer_graph(const tb_renderer *renderer)`: The render graph the renderer records its frames through
- `void tb_renderer_set_vsync(tb_renderer *renderer, bool vsync)`: Wait for the display's refresh from the next frame on
- `void tb_renderer_set_viewport_policy(renderer, policy, aspect_ratio)`: Place the 3D scene by a display policy from now on
- `void tb_renderer_viewport_policy(const tb_renderer *renderer, tb_viewport_policy *policy)`: The display policy in use (tb_renderer_set_viewport_policy())
- `tb_viewport tb_renderer_viewport(const tb_renderer *renderer)`: The viewport
- `void tb_renderer_set_camera_rect(renderer, x, y, width, height)`: Place the camera's picture in a rectangle of the viewport from the frame being drawn on, in the viewport's...
- `tb_camera_rect tb_renderer_camera_rect(const tb_renderer *renderer)`: The rectangle tb_renderer_set_camera_rect() set
- `void tb_renderer_set_quality(tb_renderer *renderer, const tb_renderer_quality *quality)`: Ask for a quality from the next frame on
- `void tb_renderer_quality_of(const tb_renderer *renderer, tb_renderer_quality *quality)`: The quality the renderer draws with
- `void tb_renderer_set_exposure(tb_renderer *renderer, const tb_renderer_exposure *exposure)`: Set how bright the scene is shown, from the next frame until it is set again
- `void tb_renderer_exposure_of(const tb_renderer *renderer, tb_renderer_exposure *exposure)`: The exposure as it was set
- `bool tb_renderer_add_upscaler(tb_renderer *renderer, const tb_upscaler *upscaler)`: Give a renderer an upscaler
- `size_t tb_renderer_upscalers(renderer, upscalers, capacity)`: The upscalers a renderer was given, in the order they came
- `bool tb_renderer_upscaler_available(renderer, name, error)`: Whether an upscaler could run here, found without starting it
- `const tb_upscaler *tb_renderer_upscaler_automatic(const tb_renderer *renderer)`: Which upscaler #TB_UPSCALER_AUTOMATIC would ask for here, found without starting one
- `void tb_renderer_upscaler_status_of(renderer, status)`: Which upscaler drew the last frame
- `bool tb_renderer_add_latency_reducer(tb_renderer *renderer, const tb_latency_reducer *reducer)`: Give a renderer a latency reducer
- `bool tb_renderer_latency_reducer_available(const tb_renderer *renderer, tb_latency_error *error)`: Whether a latency reducer the renderer was given could run here, found without starting it
- `void tb_renderer_set_latency(tb_renderer *renderer, tb_latency_mode mode)`: Shorten the wait from input to its frame, from the next frame on
- `bool tb_renderer_add_frame_generator(tb_renderer *renderer, const tb_frame_generator *generator)`: Give a renderer a way to show frames between those it renders
- `uint32_t tb_renderer_frame_generation_most(renderer, error)`: The most frames that can be shown between two rendered ones here
- `void tb_renderer_set_frame_generation(tb_renderer *renderer, tb_frame_generation mode)`: Show generated frames between the rendered ones, from the next frame on
- `tb_frame_generation tb_renderer_frame_generation_from_settings(engine)`: The frame generation the engine's settings describe
- `void tb_renderer_hold_frame_generation(tb_renderer *renderer)`: Show no generated frames before one frame
- `void tb_renderer_generation_status_of(renderer, status)`: What generates frames, why it does not
- `void tb_renderer_set_hdr_output(tb_renderer *renderer, const tb_renderer_hdr_output *output)`: Show frames in high dynamic range, from the next one on, while the window is on a display that is in such a...
- `void tb_renderer_hdr_output_status_of(renderer, status)`: Whether frames are shown in high dynamic range
- `bool tb_renderer_hdr_output_available(const tb_renderer *renderer)`: Whether the display the window is on now would show high dynamic range, were it asked for
- `void tb_renderer_hdr_output_from_settings(engine, output)`: The high dynamic range output the engine's settings describe
- `tb_latency_mode tb_renderer_latency_from_settings(const struct tb_engine_settings *engine)`: The latency mode the engine's settings describe
- `void tb_renderer_wait_for_input(tb_renderer *renderer)`: Begin a frame
- `void tb_renderer_latency_status_of(renderer, status)`: What shortens the wait from input to its frame
- `void tb_renderer_capabilities_of(renderer, capabilities)`: What the renderer can draw
- `void tb_renderer_render_size(const tb_renderer *renderer, uint32_t *width, uint32_t *height)`: The size the scene renders at, in pixels
- `void tb_renderer_camera_cut(tb_renderer *renderer)`: Say that the next frame does not follow from the last
- `void tb_renderer_quality_from_settings(engine, quality)`: The quality the engine's settings describe
- `bool tb_renderer_begin_frame(tb_renderer *renderer, const tb_camera *camera, tb_vec4 clear)`: Begin a frame seen through a camera
- `tb_vec4 tb_renderer_display_clear(const tb_renderer *renderer, tb_vec4 display)`: The clear color that shows as a color given
- `tb_rhi_result tb_renderer_end_frame(tb_renderer *renderer)`: End the frame
- `void tb_renderer_capture_next_frame(tb_renderer *renderer)`: Save the next frame's pixels when it ends
- `const uint8_t *tb_renderer_captured(renderer, width, height)`: The pixels the last captured frame ended with
- `tb_mesh *tb_mesh_create(renderer, vertices, vertex_count, indices, index_count)`: Make a mesh from triangles
- `tb_mesh *tb_mesh_create_levels(renderer, vertices, vertex_count, levels, level_count)`: Make a mesh with levels of detail
- `size_t tb_mesh_level_count(const tb_mesh *mesh)`: How many levels of detail a mesh has
- `tb_mesh *tb_mesh_create_shape(tb_renderer *renderer, tb_mesh_shape shape, uint32_t detail)`: Make a mesh of a shape
- `void tb_mesh_generate(shape, detail, vertices, vertex_count, indices, index_count)`: Generate a shape's triangles without making a mesh
- `void tb_mesh_destroy(tb_renderer *renderer, tb_mesh *mesh)`: Destroy a mesh
- `void tb_renderer_set_object(tb_renderer *renderer, uint64_t object)`: Say what object the draws that follow are of
- `void tb_renderer_draw_mesh(renderer, mesh, transform, color)`: Draw a mesh this frame
- `void tb_renderer_draw_mesh_shaded(renderer, mesh, transform, color, shading)`: Draw a mesh this frame, shaded as asked
- `void tb_renderer_draw_custom(renderer, draw, context)`: Record a draw of the caller's own in this frame, after the meshes are lit and before the sky and the debug...
- `void tb_renderer_target_formats(renderer, color, depth)`: The formats of the targets custom draws draw into
- `void tb_debug_line(tb_renderer *renderer, tb_vec3 a, tb_vec3 b, tb_vec4 color, unsigned flags)`: A line from `a` to `b` this frame
- `void tb_debug_box(renderer, transform, half_extents, color, flags)`: The edges of a box, `half_extents` from its center along each axis, turned by `transform` (the identity for...
- `void tb_debug_sphere(renderer, center, radius, color, flags)`: A sphere, as three circles around its axes
- `void tb_debug_grid(renderer, center, size, divisions, color, flags)`: A square grid in XZ around `center`, `size` across, of `divisions` cells a side
- `void tb_debug_axes(tb_renderer *renderer, tb_mat4 transform, float size, unsigned flags)`: The axes of a transform, `size` long
- `void tb_debug_arrow(renderer, from, to, color, flags)`: An arrow from `from` to `to`, its head a fifth of its length
- `void tb_renderer_set_debug_font(tb_renderer *renderer, const struct tb_font *font, float size)`: Choose the font labels are drawn in (tb_debug_text())
- `void tb_debug_text(tb_renderer *renderer, tb_vec3 position, tb_text text, tb_vec4 color)`: A label at a point in the world this frame

### `badger/mesh_levels.h`

Levels of detail: a mesh in fewer and fewer triangles, for when it is far away.

- `void tb_mesh_levels_make(vertices, vertex_count, indices, index_count, levels)`: Make a mesh's levels
- `void tb_mesh_levels_release(tb_mesh_levels *levels)`: Release levels
- `size_t tb_mesh_simplify(vertices, vertex_count, indices, index_count, wanted, simplified, error)`: Show a mesh in fewer triangles, between vertices that it has

### `badger/canvas.h`

2D drawing over a frame: quads, sprites, images and anti-aliased shapes, sorted by layer, as Unreal's Canvas and Godot's CanvasItem are.

- `tb_canvas_view tb_canvas_view_pixels(void)`: A view in pixels
- `tb_canvas_view tb_canvas_view_logical(const tb_renderer *renderer)`: A view in the window's logical units
- `tb_canvas_view tb_canvas_view_fit(frame_width, frame_height, width, height, whole_pixels)`: A view that fits a game's own resolution, `width` by `height` units, in the middle of a frame
- `tb_canvas_view tb_canvas_view_viewport(const tb_viewport *viewport)`: A view in an app's design units, over the viewport its display policy gives the frame (tb_renderer_viewport())
- `tb_vec2 tb_canvas_view_to_pixels(const tb_canvas_view *view, tb_vec2 point)`: The pixel of the view's target, the frame's or the viewport's, where a point of the canvas is drawn
- `tb_vec2 tb_canvas_view_from_pixels(const tb_canvas_view *view, tb_vec2 pixel)`: The point of the canvas drawn at a pixel of the view's target
- `void tb_canvas_set_view(tb_renderer *renderer, const tb_canvas_view *view)`: Use a view for what is drawn after, in this frame
- `void tb_canvas_set_layer(tb_renderer *renderer, int32_t layer)`: Draw what comes after on a layer, in this frame
- `void tb_canvas_fill_rect(tb_renderer *renderer, tb_canvas_rect rect, tb_vec4 color)`: A filled rectangle
- `void tb_canvas_stroke_rect(renderer, rect, thickness, color)`: A rectangle's outline, `thickness` units wide inside its edges
- `void tb_canvas_fill_rounded_rect(renderer, rect, radius, color)`: A filled rectangle with corners rounded by `radius` units, at most half its shorter side
- `void tb_canvas_stroke_rounded_rect(renderer, rect, radius, thickness, color)`: A rounded rectangle's outline, `thickness` units wide inside its edges
- `void tb_canvas_fill_circle(tb_renderer *renderer, tb_vec2 center, float radius, tb_vec4 color)`: A filled circle
- `void tb_canvas_stroke_circle(renderer, center, radius, thickness, color)`: A circle's outline, `thickness` units wide inside its edge
- `void tb_canvas_line(tb_renderer *renderer, tb_vec2 a, tb_vec2 b, float thickness, tb_vec4 color)`: A line from `a` to `b`, `thickness` units wide, its ends square at `a` and `b`
- `void tb_canvas_draw_image(renderer, image, position, tint)`: An image at its size, one unit a texel, its top left at `position`
- `void tb_canvas_draw_sprite(tb_renderer *renderer, const tb_canvas_sprite *sprite)`: A sprite
- `tb_canvas_sprite tb_canvas_sprite_from_frame(image, frame, placement)`: The sprite that draws a frame of a sprite sheet, placed
- `void tb_canvas_draw_sprite_frame(renderer, image, frame, placement)`: Draw a frame of a sprite sheet
- `size_t tb_canvas_nine_slice_layout(slice, image_width, image_height, rect, pixels_per_unit, slices)`: Cut a nine-slice panel into the slices that draw it over a rectangle at a view's scale
- `void tb_canvas_draw_nine_slice(renderer, slice, rect, tint)`: A nine-slice panel over a rectangle, at the current view's scale
- `void tb_canvas_draw_text(renderer, font, text, size, position, color, options)`: Text, laid out by tb_font_layout_text() and drawn with its box's top left at `position`
- `tb_vec2 tb_canvas_measure_text(renderer, font, text, size, options)`: Measure text as tb_canvas_draw_text() would draw it in the current view, without drawing it
- `void tb_canvas_forget_font(tb_renderer *renderer, const tb_font *font)`: Forget the glyphs of a font, before it closes
- `void tb_canvas_stats_of(const tb_renderer *renderer, tb_canvas_stats *stats)`: What the canvas drew in the last frame that ended
- `tb_image *tb_image_create(renderer, desc, pixels, size)`: Make an image from RGBA pixels, 8 bits a channel, rows from the top
- `tb_image *tb_image_create_from_bitmap(renderer, bitmap, filter, name)`: Make an image from a bitmap (badger/bitmap.h) of any format
- `tb_image_result tb_image_load(renderer, vfs, path, options, image, error)`: Load an image from a file
- `tb_image_result tb_image_load_sheet(renderer, vfs, path, options, sheet, image, error)`: Load a sprite sheet and its image together
- `tb_image_result tb_image_load_grid(renderer, vfs, path, grid, options, sheet, image, error)`: Load an image and cut it into a sprite sheet by a grid
- `const char *tb_image_result_name(tb_image_result result)`: A short name of a result, such as "not found"
- `void tb_image_update(renderer, image, region, pixels, size)`: Replace a region of an image's pixels
- `void tb_image_destroy(tb_renderer *renderer, tb_image *image)`: Destroy an image, outside a frame or in one that has not drawn it
- `void tb_image_size(const tb_image *image, uint32_t *width, uint32_t *height)`: An image's size in pixels
- `void tb_image_fill_checkerboard(pixels, size, width, height, cell, a, b)`: Fill RGBA pixels with a checkerboard of `cell`-pixel squares, `a` at the top left
- `void tb_image_fill_gradient(pixels, size, width, height, direction, from, to)`: Fill RGBA pixels with a gradient from `from` to `to`, each pixel the color at its middle
- `void tb_image_fill_noise(pixels, size, width, height, cell, seed)`: Fill RGBA pixels with smooth gray value noise, opaque
- `void tb_image_fill_world_grid(uint8_t *pixels, size_t size)`: Fill RGBA pixels with the world grid, the texture a graybox level is drawn with

### `badger/sprite.h`

Sprite sheets: the named frames of an image, cut by a grid or listed one by one, the animations that play them, the files that describe them, and atlases that pack many bitmaps into one.

- `tb_sprite_sheet *tb_sprite_sheet_create(const tb_allocator *allocator)`: Make an empty sheet
- `void tb_sprite_sheet_destroy(tb_sprite_sheet *sheet)`: Release a sheet and its names
- `void tb_sprite_sheet_set_image(tb_sprite_sheet *sheet, const char *image)`: Name the image the sheet's frames are of
- `const char *tb_sprite_sheet_image(const tb_sprite_sheet *sheet)`: The image the sheet names
- `tb_sprite_result tb_sprite_sheet_add_frame(sheet, frame, index)`: Add a frame
- `tb_sprite_result tb_sprite_sheet_add_grid(sheet, grid, first, count)`: Cut a grid into frames, added in order
- `tb_sprite_result tb_sprite_sheet_add_animation(sheet, name, steps, count, loop, index)`: Add an animation
- `size_t tb_sprite_sheet_frame_count(const tb_sprite_sheet *sheet)`: Frames of a sheet
- `const tb_sprite_frame *tb_sprite_sheet_frame(const tb_sprite_sheet *sheet, size_t index)`: A frame
- `size_t tb_sprite_sheet_find_frame(const tb_sprite_sheet *sheet, const char *name)`: The index of a frame by name
- `size_t tb_sprite_sheet_animation_count(const tb_sprite_sheet *sheet)`: Animations of a sheet
- `const tb_sprite_animation *tb_sprite_sheet_animation(const tb_sprite_sheet *sheet, size_t index)`: An animation
- `size_t tb_sprite_sheet_find_animation(const tb_sprite_sheet *sheet, const char *name)`: The index of an animation by name
- `size_t tb_sprite_animation_step_at(const tb_sprite_animation *animation, uint64_t time_ms)`: The step an animation shows at a time from its start
- `void tb_sprite_player_start(player, sheet, animation)`: Play an animation from its first step, whatever the player was playing
- `bool tb_sprite_player_play(player, sheet, name)`: Play an animation by its name, unless the player is already playing it
- `uint32_t tb_sprite_player_advance(player, seconds, report)`: Move a player on by a time
- `const tb_sprite_frame *tb_sprite_player_frame(const tb_sprite_player *player)`: The frame a player shows
- `tb_sprite_result tb_sprite_sheet_load(sheet, text, length, name, error)`: Add the frames and animations of a file's text to a sheet, all or nothing
- `tb_sprite_result tb_sprite_sheet_load_file(sheet, vfs, path, error)`: As tb_sprite_sheet_load(), from a file of a VFS
- `tb_sprite_result tb_sprite_sheet_save(sheet, sink, error)`: Write a sheet in the engine's format
- `tb_sprite_result tb_sprite_atlas_pack(inputs, count, options, allocator, sheet, atlas)`: Pack bitmaps into one
- `const char *tb_sprite_result_name(tb_sprite_result result)`: A short name of a result, such as "name taken"

### `badger/camera2d.h`

A camera in 2D: which part of a world a rectangle of the canvas shows, and the helpers a game moves one with: following a target, staying inside a level, landing on whole pixels, and shaking.

- `tb_vec2 tb_camera2d_to_screen(const tb_camera2d *camera, tb_vec2 world)`: Where a point of the world is on the screen
- `tb_vec2 tb_camera2d_to_world(const tb_camera2d *camera, tb_vec2 screen)`: The point of the world shown at a point of the screen
- `tb_canvas_view tb_camera2d_view(const tb_camera2d *camera, const tb_canvas_view *base)`: The canvas view that draws the world through a camera
- `tb_canvas_sprite tb_camera2d_sprite(const tb_camera2d *camera, const tb_canvas_sprite *sprite)`: A sprite of the world as a sprite of the screen
- `tb_canvas_rect tb_camera2d_bounds(const tb_camera2d *camera)`: The rectangle of the world a camera shows
- `void tb_camera2d_follow(camera, target, desc, seconds)`: Move a camera toward a target
- `void tb_camera2d_clamp(tb_camera2d *camera, tb_canvas_rect bounds)`: Keep what a camera shows inside a level
- `tb_camera2d tb_camera2d_snapped(const tb_camera2d *camera, float pixels_per_unit)`: A camera moved onto whole pixels
- `void tb_camera2d_shake_start(shake, seed, amplitude, seconds)`: Begin a shake
- `void tb_camera2d_shake_advance(tb_camera2d_shake *shake, double seconds)`: Move a shake on
- `tb_vec2 tb_camera2d_shake_offset(const tb_camera2d_shake *shake)`: Where a shake puts the camera now
- `bool tb_camera2d_shake_active(const tb_camera2d_shake *shake)`: Whether a shake is still moving the camera

### `badger/fade.h`

A frame's fade: a color over a frame or a viewport that comes and goes over a time, and the transition made of two of them, out and in, with the scene swapped between while nothing is seen.

- `void tb_fade_start(tb_fade *fade, double to, double seconds, tb_fade_ease ease)`: Fade from how far it covers now to another cover, over a time
- `void tb_fade_advance(tb_fade *fade, double seconds)`: Move a fade on
- `double tb_fade_cover(const tb_fade *fade)`: How far a fade covers now
- `bool tb_fade_done(const tb_fade *fade)`: Whether a fade has reached where it goes
- `bool tb_fade_covered(const tb_fade *fade)`: Whether a fade has covered everything
- `tb_vec4 tb_fade_color(const tb_fade *fade)`: The color a fade is drawn with now
- `void tb_fade_draw(const tb_fade *fade, tb_renderer *renderer, const tb_viewport *viewport)`: Draw a fade through the canvas
- `double tb_fade_ease_at(tb_fade_ease ease, double share)`: An ease applied to a share of time
- `const char *tb_fade_ease_name(tb_fade_ease ease)`: An ease's name
- `void tb_fade_transition_start(transition, desc)`: Begin a transition
- `bool tb_fade_transition_advance(tb_fade_transition *transition, double seconds)`: Move a transition on
- `bool tb_fade_transition_active(const tb_fade_transition *transition)`: Whether a transition is under way

### `badger/bitmap.h`

Bitmaps: pixels in memory that the CPU reads and changes, and the image files they are read from and written to.

- `size_t tb_bitmap_format_bytes(tb_bitmap_format format)`: Bytes of one pixel of a format
- `const char *tb_bitmap_format_name(tb_bitmap_format format)`: A short name of a format, such as "RGBA8"
- `tb_bitmap *tb_bitmap_create(width, height, format, allocator)`: Make a bitmap whose pixels are zero
- `tb_bitmap *tb_bitmap_create_from(pixels, size, width, height, stride, format, allocator)`: Make a bitmap from a copy of the caller's pixels
- `tb_bitmap *tb_bitmap_wrap(pixels, size, width, height, stride, format, allocator)`: Make a bitmap that borrows the caller's pixels
- `tb_bitmap *tb_bitmap_wrap_region(parent, rect, allocator)`: Make a bitmap of a rectangle of another, borrowing its pixels
- `tb_bitmap *tb_bitmap_duplicate(const tb_bitmap *bitmap, const tb_allocator *allocator)`: Make a copy of a bitmap that owns its pixels, its rows packed
- `tb_bitmap *tb_bitmap_copy_rect(bitmap, rect, allocator)`: Make a bitmap of a copy of a rectangle of another
- `tb_bitmap *tb_bitmap_convert(bitmap, format, allocator)`: Make a copy of a bitmap in another format
- `tb_bitmap *tb_bitmap_scale(bitmap, width, height, filter, allocator)`: Make a copy of a bitmap at another size
- `void tb_bitmap_destroy(tb_bitmap *bitmap)`: Release a bitmap
- `void tb_bitmap_info_of(const tb_bitmap *bitmap, tb_bitmap_info *info)`: What a bitmap is
- `uint8_t *tb_bitmap_pixels(tb_bitmap *bitmap)`: The first byte of the top row
- `const uint8_t *tb_bitmap_const_pixels(const tb_bitmap *bitmap)`: The first byte of the top row
- `uint8_t *tb_bitmap_row(tb_bitmap *bitmap, uint32_t y)`: The first byte of a row
- `const uint8_t *tb_bitmap_const_row(const tb_bitmap *bitmap, uint32_t y)`: The first byte of a row
- `tb_bitmap_color tb_bitmap_get_pixel(const tb_bitmap *bitmap, uint32_t x, uint32_t y)`: A pixel, as the bitmap stores it
- `bool tb_bitmap_clip(const tb_bitmap *bitmap, tb_bitmap_rect rect, tb_bitmap_rect *clipped)`: Clip a rectangle to a bitmap
- `bool tb_bitmap_equal(const tb_bitmap *left, const tb_bitmap *right)`: Whether two bitmaps have the same dimensions, format, premultiplication and pixels
- `void tb_bitmap_set_pixel(tb_bitmap *bitmap, uint32_t x, uint32_t y, tb_bitmap_color color)`: Set a pixel
- `void tb_bitmap_fill(tb_bitmap *bitmap, tb_bitmap_color color)`: Set every pixel to a color
- `void tb_bitmap_fill_rect(tb_bitmap *bitmap, tb_bitmap_rect rect, tb_bitmap_color color)`: Set every pixel of a rectangle, clipped to the bitmap
- `void tb_bitmap_blit(destination, x, y, source, source_rect, blend)`: Put a rectangle of one bitmap on another
- `void tb_bitmap_flip_vertical(tb_bitmap *bitmap)`: Reverse the order of the rows
- `void tb_bitmap_flip_horizontal(tb_bitmap *bitmap)`: Reverse the order of the columns
- `void tb_bitmap_premultiply(tb_bitmap *bitmap)`: Multiply each color by its alpha
- `void tb_bitmap_unpremultiply(tb_bitmap *bitmap)`: Divide each color by its alpha
- `void tb_bitmap_set_premultiplied(tb_bitmap *bitmap, bool premultiplied)`: Say whether a bitmap's pixels are premultiplied, changing none of them
- `size_t tb_bitmap_color_key(tb_bitmap *bitmap, tb_bitmap_color key)`: Make every pixel of one color transparent
- `tb_bitmap_result tb_bitmap_decode(bytes, length, options, allocator, bitmap, error)`: Decode an image file held in memory, of any format the engine reads, recognized by its bytes
- `tb_bitmap_result tb_bitmap_read(stream, options, allocator, bitmap, error)`: Decode an image file from a stream, read from its position to its end
- `tb_bitmap_result tb_bitmap_load(vfs, path, options, allocator, bitmap, error)`: Decode an image file read through a VFS
- `tb_bitmap_result tb_bitmap_write_bmp(bitmap, depth, sink, error)`: Write a bitmap as a BMP file, rows from the bottom as is usual
- `tb_bitmap_result tb_bitmap_write_png(bitmap, options, sink, error)`: Write a bitmap as a PNG file
- `tb_bitmap_result tb_bitmap_write_tga(bitmap, compress, sink, error)`: Write a 32-bit TGA with straight alpha in top-left order
- `const char *tb_bitmap_result_name(tb_bitmap_result result)`: A short name of a result, such as "malformed"

### `badger/icon.h`

A program's icon, in the file its operating system takes one in, made from one picture.

- `tb_bitmap_result tb_icon_write(const tb_bitmap *picture, tb_icon_format format, tb_stream *sink)`: Write a picture as an icon of every size its format holds

### `badger/hdr.h`

Images of light: pixels of linear red, green and blue with no upper limit, read from Radiance HDR files, and made into what lights a scene.

- `tb_hdr *tb_hdr_create(uint32_t width, uint32_t height, const tb_allocator *allocator)`: Make an image of no light
- `void tb_hdr_destroy(tb_hdr *image)`: Destroy an image
- `void tb_hdr_size(const tb_hdr *image, uint32_t *width, uint32_t *height)`: An image's size
- `tb_vec3 *tb_hdr_pixels(tb_hdr *image)`: An image's pixels
- `tb_bitmap_result tb_hdr_decode(bytes, length, options, allocator, image, error)`: Decode a Radiance HDR file (`.hdr`, `.pic`) held in memory
- `tb_bitmap_result tb_hdr_load(vfs, path, options, allocator, image, error)`: Load a Radiance HDR file
- `tb_vec3 tb_hdr_direction(float u, float v)`: The way in the world a place in a panorama is
- `tb_vec3 tb_hdr_sample(const tb_hdr *image, tb_vec3 direction)`: The light of a panorama from one way, filtered between its pixels
- `bool tb_hdr_take_sun(tb_hdr *image, tb_hdr_sun *sun)`: Take the sun out of a panorama
- `void tb_hdr_to_cube(const tb_hdr *image, uint32_t side, uint16_t *texels, size_t count)`: Write a panorama as the six faces of a cube map
- `uint16_t tb_half_from_float(float value)`: A number as 16 bits of floating point, rounded to the nearest
- `float tb_half_to_float(uint16_t half)`: The number 16 bits of floating point hold

### `badger/model.h`

3D models in memory: meshes, materials, images, a hierarchy of nodes, skins and animations, and reading them from glTF 2.0 files.

- `tb_model_result tb_model_decode(bytes, length, vfs, options, allocator, model, error)`: Decode a model file held in memory
- `tb_model_result tb_model_load(vfs, path, options, allocator, model, error)`: Load a model file
- `void tb_model_destroy(tb_model *model)`: Destroy a model and all it holds
- `const tb_model_contents *tb_model_contents_of(const tb_model *model)`: What a model holds
- `uint32_t tb_model_find_clip(const tb_model *model, const char *name)`: The first clip of a name
- `const char *tb_model_result_name(tb_model_result result)`: Name a result

### `badger/render_model.h`

3D models on the GPU: a file loaded, uploaded and drawn, posed by its own animations.

- `tb_model_result tb_render_model_load(renderer, vfs, path, options, model, error)`: Read a model file and make it for drawing
- `tb_model_result tb_render_model_create(renderer, source, options, model, error)`: Make a model that is already read for drawing
- `void tb_render_model_destroy(tb_renderer *renderer, tb_render_model *model)`: Destroy a model, outside a frame that draws it
- `const tb_model_contents *tb_render_model_contents(const tb_render_model *model)`: What a model holds
- `const tb_anim_clip *tb_render_model_clip(const tb_render_model *model, const char *name)`: The first of a model's clips of a name
- `void tb_renderer_draw_model(tb_renderer *renderer, const tb_render_model_draw *draw)`: Draw a model this frame

### `badger/material.h`

Textures and materials for meshes: base color, normal, roughness and metallic, from data a caller gives, mipmapped on the GPU and filtered anisotropically.

- `tb_texture *tb_texture_create(renderer, desc, pixels, size)`: Make a texture from RGBA pixels, 8 bits a channel, rows from the top
- `tb_texture *tb_texture_create_cube(renderer, desc, pixels, size)`: Make a cube map from six square faces of RGBA pixels, one after another in Direct3D's order
- `tb_texture *tb_texture_from_rhi(tb_renderer *renderer, tb_rhi_texture texture)`: Make a texture of one a caller made through the RHI
- `void tb_texture_destroy(tb_renderer *renderer, tb_texture *texture)`: Destroy a texture, after the materials that use it and outside a frame that draws them
- `void tb_texture_size(texture, width, height, mips)`: A texture's size
- `bool tb_texture_is_compressed(const tb_texture *texture)`: Whether a texture was made of compressed blocks
- `tb_material *tb_material_create(tb_renderer *renderer, const tb_material_desc *desc)`: Make a material
- `void tb_material_set_offsets(tb_material *material, tb_vec2 uv_offset, tb_vec2 detail_uv_offset)`: Move a material's textures over its surface
- `void tb_material_destroy(tb_renderer *renderer, tb_material *material)`: Destroy a material, outside a frame that draws it
- `void tb_renderer_draw_mesh_material(renderer, mesh, transform, material)`: Draw a mesh with a material this frame
- `void tb_renderer_set_anisotropy(tb_renderer *renderer, uint32_t anisotropy)`: Filter materials anisotropically from the next frame on

### `badger/light.h`

Lights of a renderer's scene, for the raster lighting mode: directional, point and spot lights that last from frame to frame, named by handles, and the ambient light of a scene without a sky.

- `tb_light_id tb_renderer_add_light(tb_renderer *renderer, const tb_light *light)`: Add a light to the scene, from the next frame on
- `bool tb_renderer_set_light(tb_renderer *renderer, tb_light_id id, const tb_light *light)`: Change a light, from the next frame on
- `bool tb_renderer_get_light(const tb_renderer *renderer, tb_light_id id, tb_light *light)`: Read a light of the scene
- `void tb_renderer_remove_light(tb_renderer *renderer, tb_light_id id)`: Take a light out of the scene, from the next frame on
- `size_t tb_renderer_light_count(const tb_renderer *renderer)`: How many lights the scene holds
- `void tb_renderer_set_ambient(tb_renderer *renderer, tb_vec3 sky, tb_vec3 ground)`: Set the ambient light of frames without a sky

### `badger/sky.h`

The sky behind a renderer's scene: a procedural sky of a gradient and a sun, computed in a shader with no texture, or a cube map a caller fills.

- `void tb_renderer_set_sky(tb_renderer *renderer, const tb_sky *sky)`: Set the sky drawn behind every frame from the next on, until it is set again
- `tb_bitmap_result tb_sky_load(renderer, vfs, path, options, image, error)`: Load a panorama of light, a Radiance HDR file
- `void tb_sky_unload(tb_renderer *renderer, tb_sky_image *image)`: Release a sky's cube map, once another sky is set

### `badger/picture.h`

The picture: what a lens does to a scene's light on its way to the screen, as the makers of a game want it to look: bloom, the blur of what is out of focus and of what moves, the grading of its colors, a vignette, film grain and the fringes of a lens.

- `void tb_renderer_set_picture(tb_renderer *renderer, const tb_picture *picture)`: Set how the scene is pictured, from the next frame until it is set again
- `void tb_renderer_picture_of(const tb_renderer *renderer, tb_picture *picture)`: The picture as it was set, whatever of it the quality leaves out
- `void tb_renderer_set_frame_seconds(tb_renderer *renderer, float seconds)`: Say how much time passes in the scene from each frame to the next
- `tb_picture tb_picture_mix(const tb_picture *from, const tb_picture *to, float share)`: A picture between two, each of its members in a line from one's to the other's

### `badger/fog.h`

The fog of a renderer's scene: mist, dust or smoke that thickens with distance and thins with height, lit by the scene's lights, whose beams show in it.

- `void tb_renderer_set_fog(tb_renderer *renderer, const tb_fog *fog)`: Set the scene's fog, from the next frame until it is set again
- `void tb_renderer_fog_of(const tb_renderer *renderer, tb_fog *fog)`: The fog as it was set
- `tb_fog tb_fog_mix(const tb_fog *from, const tb_fog *to, float share)`: A fog between two, each of its members in a line from one's to the other's

### `badger/particles.h`

Particles: many small pictures that face the camera, which together are smoke, fire, sparks, rain or dust.

- `void tb_renderer_draw_particles(renderer, look, particles, count)`: Draw particles this frame, sorted among themselves by how far they are
- `tb_particles *tb_particles_create(effect, allocator)`: Make an effect, at the origin, emitting
- `void tb_particles_destroy(tb_particles *particles)`: Destroy an effect and its particles
- `void tb_particles_place(tb_particles *particles, tb_vec3 position, tb_quat orientation)`: Put an effect where it is to be
- `void tb_particles_set_emitting(tb_particles *particles, bool emitting)`: Whether particles are born by the effect's rate
- `size_t tb_particles_burst(tb_particles *particles, size_t count)`: Give birth to many at once, now
- `void tb_particles_update(tb_particles *particles, float seconds)`: Move an effect on by a time
- `void tb_particles_draw(tb_particles *particles, tb_renderer *renderer)`: Draw an effect's particles this frame
- `const tb_particle *tb_particles_alive(const tb_particles *particles, size_t *count)`: The particles alive

### `badger/decals.h`

Decals: materials projected on what a scene is made of.

- `tb_mat4 tb_decal_on(tb_vec3 position, tb_vec3 normal, float turn, tb_vec3 size)`: Where a decal is that lies on a surface
- `void tb_renderer_draw_decal(tb_renderer *renderer, const tb_decal *decal)`: Draw a decal this frame, over those drawn before it
- `tb_decals *tb_decals_create(size_t most, const tb_allocator *allocator)`: Make room for marks
- `void tb_decals_destroy(tb_decals *decals)`: Destroy the marks
- `void tb_decals_add(tb_decals *decals, const tb_decal *decal, float seconds)`: Add a mark
- `void tb_decals_update(tb_decals *decals, float seconds)`: Let time pass for the marks
- `void tb_decals_draw(const tb_decals *decals, tb_renderer *renderer)`: Draw the marks this frame, the oldest first
- `void tb_decals_clear(tb_decals *decals)`: Take every mark away
- `size_t tb_decals_count(const tb_decals *decals)`: How many marks there are
- `tb_decal tb_decals_at(const tb_decals *decals, size_t index)`: One of the marks

### `badger/skinning.h`

Skinned meshes: meshes whose vertices follow the joints of a skeleton, skinned each frame on the GPU by a compute shader, or on the CPU where the GPU cannot.

- `tb_skinned_mesh *tb_skinned_mesh_create(renderer, vertices, vertex_count, indices, index_count)`: Make a skinned mesh from triangles
- `void tb_skinned_mesh_destroy(tb_renderer *renderer, tb_skinned_mesh *mesh)`: Destroy a skinned mesh, outside a frame that draws it
- `void tb_renderer_draw_skinned(tb_renderer *renderer, const tb_skinned_draw *draw)`: Draw a skinned mesh this frame, posed by its joints' matrices
- `void tb_renderer_skinning_info(const tb_renderer *renderer, tb_skinning_info *info)`: Where the renderer skins this frame
- `void tb_renderer_force_cpu_skinning(tb_renderer *renderer, bool force)`: Skin on the CPU even where the GPU could, from the next frame on
- `const char *tb_skinning_path_name(tb_skinning_path path)`: Name a skinning path
- `void tb_skin_vertices(vertices, vertex_count, joints, joint_count, skinned)`: Skin vertices on the CPU

### `badger/anim.h`

Skeletal animation on the CPU: skeletons, clips of keyframes, sampling, blending, the pose of a hierarchy, and skinning matrices.

- `tb_mat4 tb_anim_transform_matrix(tb_anim_transform transform)`: A transform's matrix
- `tb_skeleton *tb_skeleton_create(const tb_skeleton_desc *desc)`: Make a skeleton
- `void tb_skeleton_destroy(tb_skeleton *skeleton)`: Destroy a skeleton, when nothing uses it
- `size_t tb_skeleton_joint_count(const tb_skeleton *skeleton)`: How many joints a skeleton has
- `uint32_t tb_skeleton_parent(const tb_skeleton *skeleton, size_t joint)`: A joint's parent
- `const char *tb_skeleton_joint_name(const tb_skeleton *skeleton, size_t joint)`: A joint's name
- `uint32_t tb_skeleton_find(const tb_skeleton *skeleton, const char *name)`: The first joint of a name
- `const tb_anim_transform *tb_skeleton_rest_pose(const tb_skeleton *skeleton)`: The rest pose
- `const tb_mat4 *tb_skeleton_inverse_bind(const tb_skeleton *skeleton)`: The inverse bind matrices, one for each joint, owned by the skeleton
- `tb_anim_clip *tb_anim_clip_create(const tb_anim_clip_desc *desc)`: Make a clip
- `void tb_anim_clip_destroy(tb_anim_clip *clip)`: Destroy a clip, when nothing uses it
- `float tb_anim_clip_duration(const tb_anim_clip *clip)`: A clip's duration in seconds
- `const char *tb_anim_clip_name(const tb_anim_clip *clip)`: A clip's name
- `float tb_anim_clip_time(const tb_anim_clip *clip, float time, tb_anim_wrap wrap)`: The time within a clip that a time comes to
- `void tb_anim_clip_sample(clip, skeleton, time, wrap, pose, pose_count)`: Sample a clip into a local pose
- `void tb_anim_blend(poses, weights, pose_count, result, joint_count)`: Blend poses by weight, joint by joint
- `void tb_anim_add(base, additive, reference, weight, result, joint_count)`: Add what a pose differs from a reference pose to a base pose, by a weight
- `void tb_anim_model_pose(skeleton, local, model, joint_count)`: The model matrix of each joint
- `void tb_anim_skinning_matrices(skeleton, model, skinning, joint_count)`: The skinning matrix of each joint
- `tb_mat4 tb_anim_skin_matrix(skinning, matrix_count, joints, weights)`: The matrix that skins one vertex
- `void tb_anim_evaluate(const tb_anim_instance *instance)`: Evaluate one instance on the calling thread
- `void tb_anim_evaluate_many(jobs, instances, count)`: Evaluate many instances, on every thread of a job system

### `badger/font_catalog.h`

The fonts the engine carries, a catalog to find fonts in by family, weight, and slant, the roles that name the font and size for each use (UI, body text, headings, code, and pixel art), and font specs, which ask for a role's font at a weight, a slant, and a size.

- `size_t tb_font_embedded_count(void)`: How many fonts this build of the engine holds
- `void tb_font_embedded_get_info(size_t index, tb_font_info *info)`: Describe an embedded font, without decompressing it
- `void tb_font_embedded_get_bytes(size_t index, const void **bytes, size_t *length)`: Get the bytes of an embedded font's `.ttf` file, decompressing them the first time they are asked for
- `tb_font_role_choice tb_font_default_role(tb_font_role role)`: Learn which font
- `tb_font_catalog *tb_font_catalog_create(const tb_allocator *allocator)`: Make a catalog of the embedded fonts
- `void tb_font_catalog_destroy(tb_font_catalog *catalog)`: Destroy a catalog
- `size_t tb_font_catalog_count(const tb_font_catalog *catalog)`: How many fonts a catalog holds
- `void tb_font_catalog_get_info(const tb_font_catalog *catalog, size_t index, tb_font_info *info)`: Describe a font of a catalog
- `void tb_font_catalog_get_bytes(catalog, index, bytes, length)`: Get the bytes of a font of a catalog, ready for tb_font_open()
- `bool tb_font_catalog_find(catalog, family, weight, italic, index)`: Find the font of a family that best matches a weight and a slant
- `tb_font_result tb_font_catalog_add(catalog, bytes, length, category, index, error)`: Add a font to a catalog, from the bytes of its `.ttf` file
- `void tb_font_catalog_set_role(catalog, role, choice)`: Say which font a role names
- `tb_font_role_choice tb_font_catalog_get_role(const tb_font_catalog *catalog, tb_font_role role)`: Learn which font a role names
- `bool tb_font_catalog_find_role(const tb_font_catalog *catalog, tb_font_role role, size_t *index)`: Find the font a role names
- `bool tb_font_catalog_open(catalog, index, allocator, font)`: Open a font of a catalog
- `tb_font_spec tb_font_spec_of_role(const tb_font_catalog *catalog, tb_font_role role)`: Start a spec from a role of a catalog
- `tb_font_spec tb_font_spec_bold(tb_font_spec spec)`: The spec at bold weight (#TB_FONT_WEIGHT_BOLD)
- `tb_font_spec tb_font_spec_italic(tb_font_spec spec)`: The spec in italics
- `tb_font_spec tb_font_spec_sized(tb_font_spec spec, float size)`: The spec at another size
- `bool tb_font_catalog_find_spec(const tb_font_catalog *catalog, tb_font_spec spec, size_t *index)`: Find the font of a spec
- `const char *tb_font_category_name(tb_font_category category)`: Name a category
- `const char *tb_font_license_name(tb_font_license license)`: Name a license
- `const char *tb_font_role_name(tb_font_role role)`: Name a role

### `badger/font.h`

TrueType fonts (`.ttf`), read from bytes in memory: which glyph draws a character, its outline as lines and quadratic curves, how far it advances, how it kerns against its neighbour, and the font's metrics, family, style, and weight.

- `tb_font_result tb_font_open(bytes, length, allocator, font, error)`: Open a font from the bytes of a `.ttf` file
- `void tb_font_close(tb_font *font)`: Close a font and release its memory
- `uint64_t tb_font_serial(const tb_font *font)`: A number that names an open font
- `void tb_font_get_metrics(const tb_font *font, tb_font_metrics *metrics)`: Get the measures of a font
- `void tb_font_get_style(const tb_font *font, tb_font_style *style)`: Get the family, style
- `uint16_t tb_font_find_glyph(const tb_font *font, uint32_t code_point)`: Find the glyph that draws a character
- `void tb_font_get_glyph_metrics(font, glyph, metrics)`: Get how far a glyph advances
- `int32_t tb_font_get_kerning(const tb_font *font, uint16_t left, uint16_t right)`: Get the kerning between two glyphs drawn side by side
- `tb_font_result tb_font_get_outline(font, glyph, arena, outline, error)`: Read a glyph's outline
- `const char *tb_font_result_name(tb_font_result result)`: A short name of a result, such as "malformed"

### `badger/font_layout.h`

Text laid out in lines: UTF-8 turned into glyphs placed in pixels at a size, kerned, broken into lines at a width, and aligned; measured without drawing; and the places of a caret between its characters.

- `void tb_font_layout_text(font, text, pixels_per_em, options, arena, layout)`: Lay out text
- `void tb_font_measure_text(font, text, pixels_per_em, options, size)`: Measure text as tb_font_layout_text() would lay it out, without keeping its glyphs
- `void tb_font_layout_caret(const tb_font_layout *layout, size_t offset, tb_font_caret *caret)`: Find where a caret goes at a byte offset of the text laid out
- `void tb_font_layout_hit(const tb_font_layout *layout, float x, float y, tb_font_caret *caret)`: Find the caret nearest a point

### `badger/font_raster.h`

Glyphs as pixels: a font's measures scaled to a size in pixels, glyph outlines rasterized into 8-bit coverage bitmaps, and an atlas that caches rasterized glyphs packed into one single-channel image.

- `float tb_font_scale(const tb_font *font, float pixels_per_em)`: How many pixels a font unit is at a size
- `void tb_font_get_line_metrics(font, pixels_per_em, metrics)`: Get the spacing of lines of a font at a size, from its `hhea` table
- `tb_font_result tb_font_measure_glyph(font, glyph, options, arena, image, error)`: Measure a glyph at a size, without drawing it
- `tb_font_result tb_font_rasterize_glyph(font, glyph, options, arena, image, error)`: Draw a glyph at a size into a new bitmap of coverage
- `tb_font_result tb_font_rasterize_outline(outline, placement, mode, target, scratch)`: Draw any outline into a bitmap the caller gives, replacing its pixels
- `tb_font_atlas *tb_font_atlas_create(options, allocator)`: Create an empty atlas, its image cleared to 0
- `void tb_font_atlas_destroy(tb_font_atlas *atlas)`: Release an atlas
- `tb_font_result tb_font_atlas_get_glyph(atlas, font, glyph, options, placed, error)`: Find a glyph in the atlas
- `void tb_font_atlas_reset(tb_font_atlas *atlas)`: Forget every glyph, clear the image to 0
- `uint64_t tb_font_atlas_generation(const tb_font_atlas *atlas)`: How many times the atlas has been cleared, by tb_font_atlas_reset() or because a glyph did not fit
- `size_t tb_font_atlas_glyph_count(const tb_font_atlas *atlas)`: How many glyphs the atlas holds, blank ones included
- `void tb_font_atlas_get_image(const tb_font_atlas *atlas, tb_font_atlas_image *image)`: Get the atlas's image
- `const tb_font_atlas_rect *tb_font_atlas_get_dirty(const tb_font_atlas *atlas, size_t *count)`: List the rectangles of the image that changed since the list was last cleared
- `void tb_font_atlas_clear_dirty(tb_font_atlas *atlas)`: Empty the list of changed rectangles, once they are copied

### `badger/render_graph.h`

The render graph: a frame's passes, the resources they read and write, and the barriers, lifetimes and memory between them worked out for them, as Unreal's render dependency graph does.

- `tb_render_graph *tb_render_graph_create(tb_rhi_device *device)`: Make a render graph that records for a device
- `void tb_render_graph_destroy(tb_render_graph *graph)`: Destroy a graph and the transient resources it keeps
- `void tb_render_graph_begin(tb_render_graph *graph)`: Begin a frame's graph
- `tb_render_graph_texture tb_render_graph_create_texture(graph, desc, name)`: A texture that lives for this frame alone
- `tb_render_graph_buffer tb_render_graph_create_buffer(graph, desc, name)`: A buffer of #TB_RHI_MEMORY_GPU that lives for this frame alone
- `tb_render_graph_texture tb_render_graph_import_texture(graph, texture, state, final_state, name)`: A texture that outlives the frame, such as a swap chain's image
- `tb_render_graph_buffer tb_render_graph_import_buffer(graph, buffer, state, final_state, name)`: A buffer that outlives the frame
- `void tb_render_graph_add_pass(tb_render_graph *graph, const tb_render_graph_pass *pass)`: Add a pass, after those added before it
- `tb_rhi_result tb_render_graph_execute(tb_render_graph *graph, uint64_t *submission)`: Cull, allocate, record and submit the frame's passes
- `tb_rhi_texture tb_render_graph_rhi_texture(graph, texture)`: The RHI's texture behind a handle, while the graph executes
- `tb_rhi_buffer tb_render_graph_rhi_buffer(graph, buffer)`: The RHI's buffer behind a handle, while the graph executes
- `size_t tb_render_graph_dump(const tb_render_graph *graph, char *buffer, size_t capacity)`: Describe the last executed frame
- `size_t tb_render_graph_pooled(const tb_render_graph *graph)`: Transient resources the graph keeps between frames
- `size_t tb_render_graph_timings(graph, timings, capacity)`: How long the GPU took over the passes of the last frame it has finished, a few frames behind the one being...
- `double tb_render_graph_gpu_seconds(const tb_render_graph *graph)`: How long the GPU took over the whole of the frame that tb_render_graph_timings() is of

### `badger/rhi.h`

The render hardware interface: one interface to every graphics API.

- `uint32_t tb_rhi_format_size(tb_rhi_format format)`: Bytes of one element of a format
- `uint32_t tb_rhi_format_block_side(tb_rhi_format format)`: Texels a side of a format's element
- `bool tb_rhi_format_is_depth(tb_rhi_format format)`: Whether a format holds depth
- `uint32_t tb_rhi_mip_count(uint32_t width, uint32_t height)`: Levels of a full mip chain for a size
- `uint32_t tb_rhi_mip_size(uint32_t size, uint32_t mip)`: Texels of a side at a level
- `tb_rhi_result tb_rhi_device_create(options, device, error)`: Make a device on the backend the options name
- `tb_rhi_result tb_rhi_device_create_for_window(window, options, device, error)`: Create a device on the native display of a presentation window
- `tb_rhi_result tb_rhi_device_stage_resources(source, options, resources, staged, error)`: Allocate selected live resources on a fresh device, preserving their handle generations and all...
- `tb_rhi_result tb_rhi_device_stage_resources_for_window(window, source, options, resources, staged, error)`: Stage resources on the native display of a future presentation window
- `void tb_rhi_device_destroy(tb_rhi_device *device)`: Destroy a device
- `tb_rhi_result tb_rhi_device_recreate(tb_rhi_device *device, tb_rhi_error *error)`: Recreate the device on its current backend and physical adapter
- `void tb_rhi_device_report_loss(tb_rhi_device *device)`: Report a device loss detected externally
- `tb_rhi_result tb_rhi_device_recover(tb_rhi_device *device, tb_rhi_error *error)`: Rebuild a lost device's objects without waiting for or reading its old GPU resources
- `void tb_rhi_device_info_of(const tb_rhi_device *device, tb_rhi_device_info *info)`: What a device is and has
- `const char *tb_rhi_backend_name(tb_rhi_backend backend)`: The name of a backend
- `bool tb_rhi_backend_implemented(tb_rhi_backend backend)`: Whether this build contains the named backend
- `const char *tb_rhi_result_name(tb_rhi_result result)`: The name of a result
- `tb_rhi_result tb_rhi_buffer_create(device, desc, buffer, error)`: Make a buffer
- `void tb_rhi_buffer_destroy(tb_rhi_device *device, tb_rhi_buffer buffer)`: Destroy a buffer
- `void tb_rhi_buffer_write(device, buffer, offset, data, size)`: Write to a buffer of #TB_RHI_MEMORY_UPLOAD
- `void tb_rhi_buffer_read(device, buffer, offset, data, size)`: Read from a buffer of #TB_RHI_MEMORY_READBACK, once the GPU has finished writing it
- `void tb_rhi_buffer_desc_of(device, buffer, desc)`: What a buffer was made with
- `uint32_t tb_rhi_buffer_index(tb_rhi_device *device, tb_rhi_buffer buffer)`: The index by which shaders read a buffer of #TB_RHI_BUFFER_SHADER_READ
- `uint32_t tb_rhi_buffer_storage_index(tb_rhi_device *device, tb_rhi_buffer buffer)`: The index by which shaders write a buffer of #TB_RHI_BUFFER_STORAGE
- `tb_rhi_result tb_rhi_texture_create(device, desc, texture, error)`: Make a texture
- `void tb_rhi_texture_destroy(tb_rhi_device *device, tb_rhi_texture texture)`: Destroy a texture
- `void tb_rhi_texture_desc_of(device, texture, desc)`: What a texture was made with, its defaults filled in
- `uint32_t tb_rhi_texture_index(tb_rhi_device *device, tb_rhi_texture texture)`: The index by which shaders sample a texture of #TB_RHI_TEXTURE_SAMPLED
- `uint32_t tb_rhi_texture_storage_index(tb_rhi_device *device, tb_rhi_texture texture)`: The index by which shaders write a texture of #TB_RHI_TEXTURE_STORAGE, its first level
- `uint32_t tb_rhi_texture_storage_mip_index(device, texture, mip)`: The index by which shaders write one level of a texture of #TB_RHI_TEXTURE_STORAGE
- `tb_rhi_result tb_rhi_sampler_create(device, desc, sampler, error)`: Make a sampler
- `void tb_rhi_sampler_destroy(tb_rhi_device *device, tb_rhi_sampler sampler)`: Destroy a sampler
- `uint32_t tb_rhi_sampler_index(tb_rhi_device *device, tb_rhi_sampler sampler)`: The index by which shaders reach a sampler
- `tb_rhi_result tb_rhi_shader_create(device, desc, shader, error)`: Make a shader from bytes made for this device's backend
- `void tb_rhi_shader_destroy(tb_rhi_device *device, tb_rhi_shader shader)`: Destroy a shader
- `tb_rhi_result tb_rhi_graphics_pipeline_create(device, desc, pipeline, error)`: Make a graphics pipeline
- `tb_rhi_result tb_rhi_compute_pipeline_create(device, desc, pipeline, error)`: Make a compute pipeline
- `void tb_rhi_pipeline_destroy(tb_rhi_device *device, tb_rhi_pipeline pipeline)`: Destroy a pipeline
- `bool tb_rhi_display_of(tb_rhi_device *device, struct tb_window *window, tb_rhi_display *display)`: What the display that shows most of a window can show
- `tb_rhi_result tb_rhi_swap_chain_create(device, window, desc, chain, error)`: Make a swap chain for a window, sized to its pixels
- `void tb_rhi_swap_chain_destroy(tb_rhi_swap_chain *chain)`: Destroy a swap chain, waiting for the GPU to finish with it
- `tb_rhi_texture tb_rhi_swap_chain_current(tb_rhi_swap_chain *chain)`: The image to draw this frame, in #TB_RHI_STATE_PRESENT until a barrier says otherwise
- `tb_rhi_result tb_rhi_swap_chain_present(tb_rhi_swap_chain *chain)`: Show the current image
- `tb_rhi_result tb_rhi_swap_chain_resize(chain, width, height, vsync, error)`: Size the images to a window's new size in pixels
- `tb_rhi_command_list *tb_rhi_command_list_begin(tb_rhi_device *device)`: Begin a command list
- `void tb_rhi_command_list_discard(tb_rhi_command_list *list)`: Give back a command list without running it
- `tb_rhi_result tb_rhi_submit(device, lists, count, submission)`: Run command lists on the GPU, in order, after every submission before
- `uint64_t tb_rhi_completed(tb_rhi_device *device)`: The number of the last submission the GPU has finished
- `tb_rhi_result tb_rhi_wait(tb_rhi_device *device, uint64_t submission)`: Wait until the GPU has finished a submission
- `tb_rhi_result tb_rhi_wait_idle(tb_rhi_device *device)`: Wait until the GPU has finished everything submitted
- `void tb_rhi_cmd_barriers(list, barriers, count)`: Change resources' states
- `void tb_rhi_cmd_barrier(tb_rhi_command_list *list, const tb_rhi_barrier *barrier)`: Change one resource's state
- `void tb_rhi_cmd_begin_pass(tb_rhi_command_list *list, const tb_rhi_pass *pass)`: Begin a pass
- `void tb_rhi_cmd_end_pass(tb_rhi_command_list *list)`: End the pass
- `void tb_rhi_cmd_viewport(list, x, y, width, height, near_depth, far_depth)`: Draw into a region of the targets
- `void tb_rhi_cmd_scissor(tb_rhi_command_list *list, tb_rhi_rect rect)`: Draw only inside a region of the targets
- `void tb_rhi_cmd_pipeline(tb_rhi_command_list *list, tb_rhi_pipeline pipeline)`: Use a pipeline for the draws or dispatches after
- `void tb_rhi_cmd_push_constants(tb_rhi_command_list *list, const void *data, size_t size)`: Give the shaders of the draws or dispatches after a block of constants, at register `b0`
- `void tb_rhi_cmd_constant_buffer(list, slot, buffer, offset)`: Bind a range of a constant buffer at register `b1` plus `slot`
- `void tb_rhi_cmd_vertex_buffer(list, slot, buffer, offset)`: Bind a vertex buffer of the pipeline from an offset
- `void tb_rhi_cmd_index_buffer(list, buffer, offset, format)`: Bind an index buffer of 16- or 32-bit indices
- `void tb_rhi_cmd_draw(list, vertices, instances, first_vertex, first_instance)`: Draw vertices, in a pass
- `void tb_rhi_cmd_draw_indexed(list, indices, instances, first_index, vertex_offset, first_instance)`: Draw indexed vertices, in a pass
- `void tb_rhi_cmd_dispatch(tb_rhi_command_list *list, uint32_t x, uint32_t y, uint32_t z)`: Run a compute pipeline's groups, out of any pass
- `void tb_rhi_cmd_timestamp(tb_rhi_command_list *list, tb_rhi_buffer dest, uint64_t dest_offset)`: Write the GPU's clock to a buffer once the GPU has finished what the list holds so far
- `void tb_rhi_cmd_copy_buffer(list, dest, dest_offset, source, source_offset, size)`: Copy bytes between buffers, out of any pass
- `void tb_rhi_cmd_copy_buffer_to_texture(list, copy)`: Copy from a buffer to a texture's image, out of any pass
- `void tb_rhi_cmd_copy_texture_to_buffer(list, copy)`: Copy from a texture's image to a buffer, out of any pass
- `void tb_rhi_cmd_begin_marker(tb_rhi_command_list *list, const char *name)`: Name the commands after, until tb_rhi_cmd_end_marker()
- `void tb_rhi_cmd_end_marker(tb_rhi_command_list *list)`: End the innermost marker

### `badger/rhi_shader_library.h`

Create portable shaders and rebuild their pipelines from a destination's cooked library.

- `tb_shader_target tb_rhi_backend_shader_target(tb_rhi_backend backend)`: The shader target a backend consumes
- `tb_rhi_result tb_rhi_shader_create_compiled(device, request, code, size, shader, error)`: Make a shader while retaining its virtual path and the cooked keys for its permutation
- `tb_rhi_result tb_rhi_pipeline_create_from_library(source, pipeline, destination, library, made, error)`: Build a graphics or compute pipeline on another device using only its cooked shader library

### `badger/shader.h`

The shader compiler: shaders written once, in HLSL, for every backend.

- `bool tb_shader_path_check(const char *path, size_t length)`: Check a virtual shader path
- `tb_shader_result tb_shader_preprocess(request, arena, output)`: Preprocess a shader
- `tb_shader_loader tb_shader_vfs_loader(struct tb_vfs *vfs)`: A loader that reads shader files from a VFS, the path `/Engine/X.hlsli` as the name `Engine/X.hlsli`
- `tb_shader_loader tb_shader_engine_loader(void)`: A loader that reads the engine's own shader files
- `size_t tb_shader_diagnostic_format(diagnostic, buffer, size)`: Write a diagnostic as editors read it
- `tb_shader_result tb_shader_compile(request, arena, output)`: Compile a shader's entry point for a stage
- `const char *tb_shader_stage_name(tb_shader_stage stage)`: Name a stage as `[shader("...")]` does
- `const char *tb_shader_feature_name(tb_shader_feature feature)`: Name a feature
- `const char *tb_shader_result_name(tb_shader_result result)`: Name a result

### `badger/shader_library.h`

Shader libraries: the compiled shaders a game ships, one library for each backend, found by their shader keys.

- `tb_shader_library_result tb_shader_library_open(bytes, size, library)`: Open a library held in memory, checking it whole
- `tb_shader_library_result tb_shader_library_load(vfs, name, length, library)`: Read a library from a VFS
- `void tb_shader_library_close(tb_shader_library *library)`: Close a library
- `bool tb_shader_library_find(library, key, code, size)`: Find a shader key's code
- `size_t tb_shader_library_count(const tb_shader_library *library)`: The shaders a library holds
- `const char *tb_shader_library_compiler(const tb_shader_library *library)`: The compiler that wrote a library
- `const char *tb_shader_library_result_name(tb_shader_library_result result)`: Name a result
- `tb_shader_result tb_shader_compile_cached(request, lookup, arena, output, key, origin)`: Find a shader in a library, then in a cache, else compile it and keep it in the cache
- `tb_shader_result tb_shader_manifest_read(text, length, name, arena, manifest)`: Read a manifest
- `bool tb_shader_manifest_entry_is_for(const tb_shader_manifest_entry *entry, const char *backend)`: Whether a manifest's shader is for a backend
- `tb_shader_library_writer *tb_shader_library_writer_create(void)`: Begin a library
- `void tb_shader_library_writer_destroy(tb_shader_library_writer *writer)`: Release a writer
- `bool tb_shader_library_writer_add(writer, key, code, size)`: Add a shader to a library
- `bool tb_shader_library_writer_finish(writer, compiler, arena, bytes, size)`: Write the library, its entries in the order of their keys

### `badger/shader_cache.h`

What a compiled shader is known by, and the cache on disk that keeps compiled shaders between runs.

- `tb_shader_result tb_shader_key_make(request, key)`: Make the shader key of a compile
- `tb_shader_result tb_shader_keys_for_targets(request, targets, count, keys)`: Compute library keys for the same source and permutation on several targets
- `void tb_shader_cache_key(const tb_shader_key *shader, const char *compiler, tb_shader_key *key)`: Make the cache key of a shader key compiled by a compiler
- `void tb_shader_key_format(const tb_shader_key *key, char *text)`: Write a key in lower-case hexadecimal
- `tb_shader_cache_result tb_shader_cache_open(const char *directory, tb_shader_cache **cache)`: Open a cache in a directory, making the directory and its parents where they are missing
- `bool tb_shader_cache_default_directory(char *buffer, size_t size)`: The cache every program of the engine shares by default
- `void tb_shader_cache_close(tb_shader_cache *cache)`: Close a cache
- `tb_shader_cache_result tb_shader_cache_get(cache, key, arena, code, size)`: Find a cache key's code
- `tb_shader_cache_result tb_shader_cache_put(cache, key, code, size)`: Keep a cache key's code, replacing any entry it has
- `const char *tb_shader_cache_result_name(tb_shader_cache_result result)`: Name a result

### `badger/dxc.h`

DXC, Microsoft's HLSL compiler, loaded at run time: the one compiler that writes DXIL, the bytecode D3D12 runs.

- `tb_dxc_result tb_dxc_open(tb_dxc **dxc, tb_dxc_error *error)`: Load DXC
- `void tb_dxc_close(tb_dxc *dxc)`: Close DXC, which tb_dxc_open() opened
- `tb_dxc_result tb_dxc_compile(dxc, request, output, error)`: Compile HLSL into DXIL
- `void tb_dxc_release(tb_dxc_output *output)`: Release what a compile gave
- `const char *tb_dxc_version(const tb_dxc *dxc)`: Name the DXC loaded
- `const char *tb_dxc_result_name(tb_dxc_result result)`: Name a result

### `badger/d3dcompiler.h`

D3DCompiler, the HLSL compiler that is part of Windows, loaded at run time: what compiles HLSL of Shader Model 5 into the DXBC bytecode D3D11 runs.

- `tb_d3dcompiler_result tb_d3dcompiler_open(compiler, error)`: Load D3DCompiler from the system directory
- `void tb_d3dcompiler_close(tb_d3dcompiler *compiler)`: Close a compiler tb_d3dcompiler_open() opened
- `tb_d3dcompiler_result tb_d3dcompiler_compile(compiler, request, output, error)`: Compile HLSL into DXBC
- `void tb_d3dcompiler_release(tb_d3dcompiler_output *output)`: Release what a compile gave
- `const char *tb_d3dcompiler_version(const tb_d3dcompiler *compiler)`: Name the compiler loaded, by its library's file version
- `const char *tb_d3dcompiler_result_name(tb_d3dcompiler_result result)`: Name a result

## GUI

Widgets in a grid, retained or immediate.

### `badger/gui.h`

A retained GUI, in the manner of Tkinter: widgets made once with options, laid out by a grid, and run by the toolkit, with `command` callbacks and bindings to events.

- `tb_gui *tb_gui_create(const tb_gui_options *options)`: Make a GUI
- `void tb_gui_destroy(tb_gui *gui)`: Destroy a GUI and every widget of it, without calling their callbacks
- `void tb_gui_set_theme(tb_gui *gui, const tb_ui_theme *theme)`: Use another palette
- `const tb_ui_theme *tb_gui_theme(const tb_gui *gui)`: The palette in use
- `void tb_gui_set_viewport(tb_gui *gui, const tb_viewport *viewport)`: Give the GUI the viewport it fills
- `tb_viewport tb_gui_viewport_of(const tb_gui *gui)`: The viewport the GUI fills (tb_gui_set_viewport())
- `void tb_gui_resize(tb_gui *gui, uint32_t width, uint32_t height, float display_scale)`: Give the GUI a whole frame in logical pixels, without a renderer
- `void tb_gui_set_scale(tb_gui *gui, float scale)`: Set the factor on top of the viewport's scale (tb_gui_options::scale)
- `void tb_gui_set_text_scale(tb_gui *gui, float scale)`: Scale the fonts used to measure and draw widget text
- `tb_gui_view tb_gui_view_of(const tb_gui *gui)`: How the GUI's units are placed on the frame now
- `void tb_gui_feed_event(tb_gui *gui, const tb_window_event *event)`: Give the GUI a window event
- `void tb_gui_feed_events(tb_gui *gui, const tb_window_event *events, size_t count)`: tb_gui_feed_event() for each of `count` events, in order
- `void tb_gui_update(tb_gui *gui, double delta_seconds)`: Run the GUI for a frame
- `const tb_ui_command *tb_gui_commands(const tb_gui *gui, size_t *count)`: What the last update built to draw
- `void tb_gui_draw(const tb_gui *gui, tb_renderer *renderer)`: Draw what the last update built on a renderer's canvas, between tb_renderer_begin_frame() and...
- `void tb_gui_forget_fonts(const tb_gui *gui, tb_renderer *renderer)`: Tell a renderer's canvas to forget the fonts the GUI opened from its catalog, before the GUI closes them in...
- `bool tb_gui_wants_mouse(const tb_gui *gui)`: Whether the GUI takes the mouse
- `bool tb_gui_wants_keyboard(const tb_gui *gui)`: Whether the GUI takes the keyboard
- `tb_cursor tb_gui_cursor(const tb_gui *gui)`: The cursor the mouse should show
- `tb_widget tb_gui_root(tb_gui *gui)`: The root: the frame every widget is in
- `void tb_gui_stats_of(const tb_gui *gui, tb_gui_stats *stats)`: How the GUI is doing
- `const tb_gui_property *tb_gui_common_properties(size_t *count)`: The properties every widget has, before its kind's
- `size_t tb_widget_property_count(tb_widget widget)`: How many properties a widget has
- `const tb_gui_property *tb_widget_property_at(tb_widget widget, size_t index)`: A widget's property, by index, below tb_widget_property_count()
- `const tb_gui_property *tb_widget_find_property(tb_widget widget, const char *name)`: A widget's property, by name
- `bool tb_widget_get(tb_widget widget, const char *name, tb_gui_value *value)`: Read a widget's property by name
- `bool tb_widget_set(tb_widget widget, const char *name, const tb_gui_value *value)`: Set a widget's property by name
- `tb_gui_value tb_gui_bool(bool value)`: A value of each type
- `tb_gui_value tb_gui_int(int32_t value)`: An integer
- `tb_gui_value tb_gui_float(float value)`: A number
- `tb_gui_value tb_gui_vec2(tb_vec2 value)`: A pair
- `tb_gui_value tb_gui_color(tb_vec4 value)`: A color
- `tb_gui_value tb_gui_text(tb_text value)`: Text, borrowed until it is set
- `tb_gui_value tb_gui_enum(int32_t value)`: One of an enumeration's values
- `tb_gui_value tb_gui_flags(uint32_t value)`: Flags
- `tb_gui_value tb_gui_font(tb_font_spec value)`: A font
- `tb_gui_value tb_gui_command_of(tb_gui_callback *callback, void *user)`: A callback
- `tb_gui_value tb_gui_variable(tb_var value)`: A variable
- `bool tb_bind(tb_widget widget, tb_gui_event_kind kind, tb_gui_callback *callback, void *user)`: Call a function when an event happens to a widget, after the functions bound before it and before the...
- `size_t tb_unbind(widget, kind, callback, user)`: Stop calling functions bound to a widget's event
- `void tb_gui_accept_event(const tb_gui_event *event)`: From a function bound to an event
- `bool tb_widget_invoke(tb_widget widget)`: Invoke a widget now
- `bool tb_widget_drag(tb_widget source, const tb_gui_drag_desc *desc)`: Begin dragging something from a widget, the primitive of drag and drop
- `bool tb_widget_carry(tb_widget source, const tb_gui_drag_desc *desc)`: Pick something up without the mouse, the primitive of drag and drop by the keyboard and a gamepad
- `const tb_gui_drag *tb_gui_dragging(const tb_gui *gui)`: What is being dragged
- `void tb_gui_cancel_drag(tb_gui *gui)`: End the drag under way with nothing dropped
- `bool tb_drag_source(tb_widget widget, const tb_gui_drag_desc *desc)`: Make a widget a drag source, the productivity layer of drag and drop
- `const char *tb_gui_role_name(tb_gui_role role)`: Name a role
- `bool tb_gui_register_class(tb_gui *gui, const tb_widget_class *kind)`: Register a kind
- `const tb_widget_class *tb_gui_find_class(const tb_gui *gui, const char *name)`: A registered kind, by name
- `size_t tb_gui_class_count(const tb_gui *gui)`: How many kinds are registered
- `const tb_widget_class *tb_gui_class_at(const tb_gui *gui, size_t index)`: A registered kind, by index, in the order registered
- `const char *tb_gui_registry_result_name(tb_gui_registry_result result)`: Name a result
- `size_t tb_gui_class_widget_count(const tb_gui *gui, const tb_widget_class *kind)`: How many widgets of a kind the GUI holds, registered or not
- `tb_gui_registry_result tb_gui_unregister_class(tb_gui *gui, const char *name)`: Take a kind out of the registry
- `const tb_widget_class *tb_frame_class(void)`: The engine's kinds
- `const tb_widget_class *tb_label_class(void)`: See tb_frame_class()
- `const tb_widget_class *tb_button_class(void)`: See tb_frame_class()
- `tb_widget tb_widget_create(tb_widget parent, const tb_widget_class *kind)`: Make a widget of a kind, the last child of another
- `void tb_widget_destroy(tb_widget widget)`: Destroy a widget and its children, its children first
- `bool tb_widget_alive(tb_widget widget)`: Whether a handle is of a widget alive
- `bool tb_widget_equal(tb_widget a, tb_widget b)`: Whether two handles are of one widget
- `tb_widget tb_widget_parent(tb_widget widget)`: A widget's parent
- `tb_widget tb_widget_first_child(tb_widget widget)`: A widget's first child, the first made
- `tb_widget tb_widget_next_sibling(tb_widget widget)`: The child of its parent after it
- `size_t tb_widget_child_count(tb_widget widget)`: How many children a widget has
- `const tb_widget_class *tb_widget_class_of(tb_widget widget)`: A widget's kind
- `void *tb_widget_data(tb_widget widget)`: A widget's data, of its kind's size
- `tb_canvas_rect tb_widget_rect(tb_widget widget)`: Where a widget is and how large, in units of the GUI
- `tb_vec2 tb_widget_natural_size(tb_widget widget)`: The size a widget wants, its insets included
- `bool tb_widget_request_layout(tb_widget widget)`: Lay a widget out again at the next update
- `uint32_t tb_widget_state(tb_widget widget)`: What a widget is doing
- `bool tb_widget_set_text(tb_widget widget, const char *text)`: Set a widget's text
- `tb_text tb_widget_text(tb_widget widget)`: A widget's text
- `void tb_widget_set_enabled(tb_widget widget, bool enabled)`: Enable a widget or disable it
- `bool tb_widget_enabled(tb_widget widget)`: Whether a widget is enabled itself, its ancestors aside
- `void tb_widget_set_visible(tb_widget widget, bool visible)`: Show a widget or hide it
- `bool tb_widget_visible(tb_widget widget)`: Whether a widget is visible itself, its ancestors aside
- `void tb_widget_set_style(tb_widget widget, const char *style)`: Name a widget's style
- `tb_text tb_widget_style(tb_widget widget)`: A widget's style
- `void tb_widget_set_name(tb_widget widget, const char *name)`: Name a widget
- `tb_text tb_widget_name(tb_widget widget)`: A widget's name
- `void tb_widget_set_cursor(tb_widget widget, tb_cursor cursor)`: Choose the cursor shown over a widget and the widgets in it that choose none
- `void tb_widget_set_mouse_filter(tb_widget widget, tb_gui_mouse_filter filter)`: Choose how a widget takes the mouse
- `bool tb_widget_focus(tb_widget widget)`: Give a widget the keyboard's focus
- `void tb_gui_clear_focus(tb_gui *gui)`: Take the focus from whichever widget has it
- `void tb_gui_focus_next(tb_gui *gui, bool backward)`: Move the focus as Tab does
- `bool tb_widget_show_modal(tb_widget widget)`: Show a widget modally
- `void tb_widget_end_modal(tb_widget widget)`: End a widget's being modal
- `void tb_gui_feed_navigation(tb_gui *gui, tb_gui_nav action)`: Give the GUI an action from a gamepad
- `bool tb_gui_map_key(tb_gui *gui, tb_key key, uint32_t modifiers, tb_gui_nav action)`: Map a key, with exactly the modifiers held
- `tb_gui_nav tb_gui_key_action(const tb_gui *gui, tb_key key, uint32_t modifiers)`: The action a key with exactly some modifiers is mapped to
- `void tb_gui_reset_key_map(tb_gui *gui)`: Map the keys as a GUI starts
- `void tb_gui_use_input(tb_gui *gui, const tb_gui_input_desc *desc)`: Navigate by a player's `ui` actions (tb_input_load_ui())
- `void tb_gui_clear_key_map(tb_gui *gui)`: Unmap every key
- `bool tb_gui_focus_direction(tb_gui *gui, tb_gui_nav direction)`: Move the focus as a direction does, now
- `bool tb_widget_set_focus_neighbor(tb_widget widget, tb_gui_nav side, tb_widget neighbor)`: Name the widget the focus goes to from one, on a side, instead of the nearest by geometry
- `tb_widget tb_widget_focus_neighbor(tb_widget widget, tb_gui_nav side)`: A widget's neighbour on a side
- `bool tb_widget_focus_default(tb_widget container)`: Give the focus to a screen's first widget
- `bool tb_widget_engaged(tb_widget widget)`: Whether the widget with the focus is engaged
- `bool tb_widget_engage(tb_widget widget, bool engaged)`: Engage the widget with the focus
- `bool tb_gui_focus_visible(const tb_gui *gui)`: Whether the focus is shown
- `void tb_gui_set_focus_visible(tb_gui *gui, bool visible)`: Show the focus
- `bool tb_grid(tb_widget widget, const tb_grid_options *options)`: Place a widget in its parent's grid
- `void tb_grid_forget(tb_widget widget)`: Take a widget out of its parent's grid
- `bool tb_grid_info(tb_widget widget, tb_grid_options *options)`: Where a widget is in its parent's grid
- `bool tb_grid_row_configure(tb_widget container, size_t row, const tb_grid_track *track)`: Configure a row of a widget's grid
- `bool tb_grid_column_configure(tb_widget container, size_t column, const tb_grid_track *track)`: Configure a column of a widget's grid
- `void tb_grid_anchor(tb_widget container, tb_gui_anchor anchor)`: Place a grid within its widget when it has extra space and no weights to give it, Tk's `grid anchor`
- `void tb_grid_size(tb_widget container, size_t *columns, size_t *rows)`: How many columns and rows a widget's grid has
- `bool tb_grid_bbox(container, column, row, column2, row2, rect)`: The rectangle of cells of a widget's grid
- `tb_vec2 tb_grid_request(tb_widget container)`: The size a widget's grid wants, in units, its insets not counted
- `tb_vec2 tb_widget_scroll_offset(tb_widget widget)`: How far a widget of a kind that scrolls (tb_widget_class::viewport) has its children scrolled, in units from...
- `bool tb_widget_scroll_to(tb_widget widget, tb_vec2 offset)`: Scroll a widget's children
- `bool tb_widget_see(tb_widget widget)`: Scroll each ancestor that scrolls as little as shows a widget, nearest first
- `bool tb_widget_popup(tb_widget widget, const tb_gui_popup_options *options)`: Show a widget as a popup
- `void tb_widget_close_popup(tb_widget widget)`: Close a popup
- `bool tb_widget_is_popup(tb_widget widget)`: Whether a widget is shown as a popup
- `void tb_gui_close_popups(tb_gui *gui)`: Close every popup that is not passive
- `tb_vec2 tb_gui_measure_text(tb_gui *gui, const tb_gui_text_block *block)`: The size text takes, in units, measured at the frame's pixels, in the root's style (tb_widget_measure_text())
- `tb_canvas_rect tb_gui_paint_rect(const tb_gui_paint *paint)`: The widget being drawn's place and size, in units
- `tb_canvas_rect tb_gui_paint_clip(const tb_gui_paint *paint)`: What of the widget being drawn can be seen, in units
- `void tb_gui_paint_fill(tb_gui_paint *paint, tb_canvas_rect rect, float radius, tb_vec4 color)`: Fill a rectangle, its corners rounded by `radius`, within the widget's clip
- `void tb_gui_paint_outline(paint, rect, radius, thickness, color)`: Outline a rectangle inside its edges, `thickness` units wide, at least a pixel
- `void tb_gui_paint_line(paint, from, to, thickness, color)`: A line
- `void tb_gui_paint_circle(tb_gui_paint *paint, tb_vec2 center, float radius, tb_vec4 color)`: A filled circle
- `void tb_gui_paint_arc(paint, center, radius, from, to, thickness, color)`: Part of a circle's edge
- `void tb_gui_paint_polyline(paint, points, count, thickness, color)`: Lines from each point to the next
- `void tb_gui_paint_curve(paint, from, control_from, control_to, to, thickness, color)`: A cubic curve from one point to another, pulled toward two control points
- `void tb_gui_paint_set_view(tb_gui_paint *paint, const tb_paint_view *view)`: Paint in the content's coordinates from now on
- `tb_canvas_rect tb_gui_paint_view_bounds(const tb_gui_paint *paint)`: The part of the content a paint's view shows, in the content's coordinates
- `tb_vec2 tb_paint_view_point(const tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point)`: A point of the GUI, the mouse's, in a view's content
- `tb_vec2 tb_paint_view_place(const tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point)`: A point of a view's content in units of the GUI
- `void tb_paint_view_zoom_about(view, rect, point, factor, least, most)`: Zoom a view by a factor about a point of the GUI, the mouse's
- `void tb_gui_paint_text(paint, block, rect, color)`: Text set in a rectangle and clipped to it
- `void tb_gui_paint_image(paint, image, rect, tint)`: An image stretched over a rectangle and tinted, within the widget's clip
- `tb_widget tb_frame(tb_widget parent, const tb_frame_desc *desc)`: Make a frame
- `tb_widget tb_label(tb_widget parent, const tb_label_desc *desc)`: Make a label
- `tb_widget tb_button(tb_widget parent, const tb_button_desc *desc)`: Make a button
- `tb_var tb_var_create(tb_gui *gui, const tb_gui_value *initial)`: Make a variable, owned by the GUI
- `tb_var tb_var_bool(tb_gui *gui, bool value)`: Make a bool variable, Tk's `BooleanVar`
- `tb_var tb_var_int(tb_gui *gui, int32_t value)`: Make an integer variable, Tk's `IntVar`
- `tb_var tb_var_float(tb_gui *gui, double value)`: Make a number variable, Tk's `DoubleVar`
- `tb_var tb_var_string(tb_gui *gui, const char *value)`: Make a text variable, Tk's `StringVar`
- `void tb_var_destroy(tb_var var)`: Destroy a variable
- `bool tb_var_alive(tb_var var)`: Whether a handle is of a variable alive
- `bool tb_var_equal(tb_var a, tb_var b)`: Whether two handles are of one variable
- `tb_gui_type tb_var_type(tb_var var)`: A variable's type
- `bool tb_var_get(tb_var var, tb_gui_value *value)`: Read a variable
- `bool tb_var_set(tb_var var, const tb_gui_value *value)`: Set a variable from a value of any of the four types, converted to the variable's as the typed setters do...
- `bool tb_var_set_bool(tb_var var, bool value)`: Set a variable to a bool
- `bool tb_var_set_int(tb_var var, int32_t value)`: Set a variable to an integer
- `bool tb_var_set_float(tb_var var, double value)`: Set a variable to a number
- `bool tb_var_set_text(tb_var var, const char *text)`: Set a variable from text
- `bool tb_var_get_bool(tb_var var)`: A variable as a bool
- `int32_t tb_var_get_int(tb_var var)`: A variable as an integer
- `double tb_var_get_float(tb_var var)`: A variable as a number
- `tb_text tb_var_get_text(tb_var var)`: A variable as text
- `uint64_t tb_var_version(tb_var var)`: A variable's version
- `bool tb_var_trace(tb_var var, tb_var_callback *callback, void *user)`: Call a function when a variable changes, Tk's `trace_add`
- `size_t tb_var_untrace(tb_var var, tb_var_callback *callback, void *user)`: Stop calling a function a variable's change called
- `void tb_var_set_name(tb_var var, const char *name)`: Name a variable
- `tb_text tb_var_name(tb_var var)`: A variable's name
- `tb_var tb_gui_find_var(tb_gui *gui, const char *name)`: A variable by its name
- `bool tb_var_bind_setting(tb_var var, tb_setting *setting)`: Bind a variable to an engine setting
- `tb_setting *tb_var_setting(tb_var var)`: The setting a variable is bound to
- `tb_var tb_gui_find_setting_var(tb_gui *gui, const tb_setting *setting)`: Find the variable bound to a setting, at once or deferred
- `bool tb_var_setting_accepts(tb_var var)`: Whether a variable's setting holds the variable's value
- `bool tb_var_bind_setting_deferred(tb_var var, tb_setting *setting)`: Bind a variable to an engine setting that takes its value only when it is applied
- `bool tb_var_deferred(tb_var var)`: Whether a variable is bound to its setting deferred
- `bool tb_var_pending(tb_var var)`: Whether a deferred variable holds a value its setting does not
- `bool tb_var_apply(tb_var var)`: Give a deferred variable's setting the value it holds, at the setting's runtime layer
- `bool tb_var_revert(tb_var var)`: Give a bound variable its setting's value, letting go of what a deferred one held
- `bool tb_var_restore_default(tb_var var)`: Give a bound variable its setting's default
- `bool tb_gui_apply_settings(tb_gui *gui)`: Apply every deferred variable of a GUI (tb_var_apply()), in the order of their slots
- `void tb_gui_revert_settings(tb_gui *gui)`: Revert every deferred variable of a GUI (tb_var_revert()), in the order tb_gui_apply_settings() applies them
- `void tb_gui_restore_default_settings(tb_gui *gui)`: Give every deferred variable of a GUI its setting's default (tb_var_restore_default())
- `bool tb_gui_settings_pending(tb_gui *gui)`: Whether any deferred variable of a GUI holds a change not yet applied (tb_var_pending())
- `void tb_gui_refuse_edit(tb_widget widget)`: Refuse the edit a #TB_GUI_EVENT_VALIDATE proposes, from its binding or its widget's `validate` command
- `bool tb_widget_selection(tb_widget widget, size_t *caret, size_t *anchor)`: Where the caret and the selection are in a widget's text
- `bool tb_widget_select(tb_widget widget, size_t caret, size_t anchor)`: Place the caret and the selection in a widget's text, kept within it and on characters' boundaries
- `bool tb_widget_undo(tb_widget widget)`: Take back the last edit the user made to a widget's text
- `bool tb_widget_redo(tb_widget widget)`: Make again the last edit taken back
- `size_t tb_widget_undo_count(tb_widget widget)`: How many edits of a widget's text there are to take back
- `size_t tb_widget_redo_count(tb_widget widget)`: How many edits taken back there are to make again
- `bool tb_widget_edit_text(tb_widget widget, size_t begin, size_t end, tb_text text)`: Put text in place of a range of a widget's text
- `bool tb_widget_put_text(tb_widget widget, size_t begin, size_t end, tb_text text)`: Put text in place of a range of a widget's text as the program does, not the user
- `bool tb_widget_see_caret(tb_widget widget)`: Scroll a widget's text so that its caret is seen
- `size_t tb_gui_find_text(tb_text text, tb_text needle, size_t from, uint32_t flags)`: Find text in text
- `void tb_gui_text_position(tb_text text, size_t offset, size_t *line, size_t *column)`: The line and the column of a byte of a text, both from 1
- `size_t tb_gui_text_offset(tb_text text, size_t line, size_t column)`: The byte of a text at a line and a column, both from 1
- `tb_text tb_gui_clipboard(tb_gui *gui)`: The text that Paste inserts
- `void tb_gui_set_clipboard(tb_gui *gui, tb_text text)`: Copy text to the clipboard
- `void tb_gui_set_clipboard_functions(tb_gui *gui, const tb_ui_clipboard_functions *functions)`: Give a GUI a clipboard in place of its own
- `void tb_gui_use_system_clipboard(tb_gui *gui, tb_window_system *system)`: Have a GUI cut, copy and paste through the system's clipboard, by way of a window system
- `bool tb_gui_clipboard_fell_back(const tb_gui *gui)`: Whether the last copy or paste could not use the clipboard the GUI was given
- `tb_widget tb_checkbutton(tb_widget parent, const tb_checkbutton_desc *desc)`: Make a check button
- `tb_widget tb_radiobutton(tb_widget parent, const tb_radiobutton_desc *desc)`: Make a radio button
- `tb_widget tb_entry(tb_widget parent, const tb_entry_desc *desc)`: Make an entry
- `tb_widget tb_text_box(tb_widget parent, const tb_text_box_desc *desc)`: Make a text box
- `bool tb_text_box_set_highlighter(text_box, highlighter, user)`: Give a text box a highlighter
- `size_t tb_text_box_lines(tb_widget text_box, tb_text_box_line *lines, size_t capacity)`: The rows of a text box that are in view, from the top
- `bool tb_text_box_scroll(tb_widget text_box, tb_vec2 *offset, tb_vec2 *content, tb_vec2 *view)`: How far a text box's text is scrolled
- `bool tb_text_box_scroll_to(tb_widget text_box, tb_vec2 offset)`: Scroll a text box's text, kept within it
- `tb_widget tb_spinbox(tb_widget parent, const tb_spinbox_desc *desc)`: Make a spin box
- `tb_widget tb_scale(tb_widget parent, const tb_scale_desc *desc)`: Make a slider
- `tb_widget tb_progressbar(tb_widget parent, const tb_progressbar_desc *desc)`: Make a progress bar
- `tb_widget tb_combobox(tb_widget parent, const tb_combobox_desc *desc)`: Make a combo box
- `bool tb_combobox_open(tb_widget widget)`: Whether a combo box's list is open
- `const tb_widget_class *tb_checkbutton_class(void)`: The engine's kinds of value widgets
- `const tb_widget_class *tb_radiobutton_class(void)`: See tb_checkbutton_class()
- `const tb_widget_class *tb_entry_class(void)`: See tb_checkbutton_class()
- `const tb_widget_class *tb_text_box_class(void)`: See tb_checkbutton_class()
- `const tb_widget_class *tb_spinbox_class(void)`: See tb_checkbutton_class()
- `const tb_widget_class *tb_scale_class(void)`: See tb_checkbutton_class()
- `const tb_widget_class *tb_progressbar_class(void)`: See tb_checkbutton_class()
- `const tb_widget_class *tb_combobox_class(void)`: See tb_checkbutton_class()
- `tb_widget tb_scrollframe(tb_widget parent, const tb_scrollframe_desc *desc)`: Make a scroll frame
- `tb_widget tb_scrollbar(tb_widget parent, const tb_scrollbar_desc *desc)`: Make a scroll bar, showing all, 0 to 1
- `bool tb_scrollbar_set(tb_widget scrollbar, float first, float last)`: Show the part of something seen, Tk's `set`, without calling the command
- `bool tb_scrollbar_get(tb_widget scrollbar, float *first, float *last)`: The part shown
- `tb_widget tb_listbox(tb_widget parent, const tb_listbox_desc *desc)`: Make a list box
- `size_t tb_listbox_insert(tb_widget listbox, size_t index, const char *text)`: Insert an item before another
- `size_t tb_listbox_delete(tb_widget listbox, size_t first, size_t count)`: Delete `count` items from `first`
- `size_t tb_listbox_size(tb_widget listbox)`: How many items a list has
- `tb_text tb_listbox_get(tb_widget listbox, size_t index)`: An item's text
- `bool tb_listbox_select(tb_widget listbox, size_t index, bool selected)`: Choose an item or not, without calling the command
- `void tb_listbox_clear_selection(tb_widget listbox)`: Choose no item
- `bool tb_listbox_selected(tb_widget listbox, size_t index)`: Whether an item is chosen
- `size_t tb_listbox_selection(tb_widget listbox, size_t *indices, size_t capacity)`: The items chosen, in order, Tk's `curselection`
- `size_t tb_listbox_active(tb_widget listbox)`: The active item
- `bool tb_listbox_activate(tb_widget listbox, size_t index)`: Make an item the active one
- `bool tb_listbox_see(tb_widget listbox, size_t index)`: Scroll the list
- `size_t tb_listbox_nearest(tb_widget listbox, float y)`: The item nearest a height, in units of the GUI, Tk's `nearest`
- `bool tb_listbox_set_item_color(tb_widget listbox, size_t index, const tb_vec4 *color)`: Draw an item's text in a color of its own
- `bool tb_listbox_item_color(tb_widget listbox, size_t index, tb_vec4 *color)`: An item's own color
- `tb_widget tb_menu(tb_widget parent)`: Make a menu, Tk's `menu`
- `size_t tb_menu_add(tb_widget menu, const tb_menu_item_desc *item)`: Add an item at the end of a menu
- `size_t tb_menu_item_count(tb_widget menu)`: How many items a menu has, separators counted
- `bool tb_menu_item_checked(tb_widget menu, size_t index)`: Whether a check or radio item is on
- `bool tb_menu_set_checked(tb_widget menu, size_t index, bool checked)`: Turn a check or radio item on or off, without calling its command
- `bool tb_menu_set_item_enabled(tb_widget menu, size_t index, bool enabled)`: Enable an item or disable it
- `size_t tb_menu_active(tb_widget menu)`: The item lit, by the mouse or the arrows
- `bool tb_menu_invoke(tb_widget menu, size_t index)`: Choose an item as a click does
- `bool tb_menu_popup(tb_widget menu, tb_vec2 position)`: Show a menu as a context menu, its top left at a point, after closing the popups shown
- `tb_widget tb_menubar(tb_widget parent)`: Make a menu bar
- `bool tb_gui_parse_accelerator(const char *text, tb_key *key, uint32_t *modifiers)`: Read an accelerator's text
- `bool tb_gui_invoke_accelerator(tb_gui *gui, tb_key key, uint32_t modifiers)`: Choose the menu item whose accelerator a key is, among the menus of the menu bars shown
- `size_t tb_menubar_add(tb_widget menubar, const char *label, tb_widget menu)`: Add a title to a menu bar, at its end
- `tb_widget tb_tooltip(tb_widget widget, const tb_tooltip_desc *desc)`: Give a widget a tooltip
- `const tb_widget_class *tb_scrollframe_class(void)`: The kinds of the containers and overlays
- `const tb_widget_class *tb_scrollbar_class(void)`: See tb_scrollframe_class()
- `const tb_widget_class *tb_listbox_class(void)`: See tb_scrollframe_class()
- `const tb_widget_class *tb_menu_class(void)`: See tb_scrollframe_class()
- `const tb_widget_class *tb_menubar_class(void)`: See tb_scrollframe_class()
- `const tb_widget_class *tb_tooltip_class(void)`: See tb_scrollframe_class()
- `tb_widget tb_treeview(tb_widget parent, const tb_treeview_desc *desc)`: Make a tree view
- `size_t tb_treeview_add_column(tb_widget treeview, const tb_treeview_column_desc *desc)`: Add a column of values at the right
- `float tb_treeview_column_width(tb_widget treeview, size_t column)`: A column's width, in units
- `bool tb_treeview_set_column_width(tb_widget treeview, size_t column, float width)`: Set a column's width, at least its least
- `tb_tree_item tb_treeview_insert(treeview, parent, index, desc)`: Insert an item, Tk's `insert`
- `bool tb_treeview_delete(tb_widget treeview, tb_tree_item item)`: Delete an item and every item in it
- `bool tb_treeview_exists(tb_widget treeview, tb_tree_item item)`: Whether an item is there
- `tb_tree_item tb_treeview_parent(tb_widget treeview, tb_tree_item item)`: An item's parent
- `tb_tree_item tb_treeview_first_child(tb_widget treeview, tb_tree_item item)`: An item's first child
- `tb_tree_item tb_treeview_next_sibling(tb_widget treeview, tb_tree_item item)`: The child of its parent after an item
- `tb_text tb_treeview_text(tb_widget treeview, tb_tree_item item)`: An item's text
- `bool tb_treeview_set_text(tb_widget treeview, tb_tree_item item, const char *text)`: Set an item's text
- `tb_text tb_treeview_value(tb_widget treeview, tb_tree_item item, size_t column)`: An item's value in a column of values
- `bool tb_treeview_set_value(treeview, item, column, text)`: Set an item's value in a column of values
- `bool tb_treeview_set_open(tb_widget treeview, tb_tree_item item, bool open)`: Open an item, showing its children
- `bool tb_treeview_is_open(tb_widget treeview, tb_tree_item item)`: Whether an item is open
- `bool tb_treeview_select(tb_widget treeview, tb_tree_item item, bool selected)`: Choose an item or not, without the command
- `void tb_treeview_clear_selection(tb_widget treeview)`: Choose no item
- `bool tb_treeview_selected(tb_widget treeview, tb_tree_item item)`: Whether an item is chosen
- `size_t tb_treeview_selection(tb_widget treeview, tb_tree_item *items, size_t capacity)`: The items chosen, in the order made
- `tb_tree_item tb_treeview_focus_item(tb_widget treeview)`: The item the keyboard is at, Tk's `focus`
- `bool tb_treeview_set_focus_item(tb_widget treeview, tb_tree_item item)`: Put the keyboard at an item
- `bool tb_treeview_see(tb_widget treeview, tb_tree_item item)`: Open an item's ancestors
- `tb_tree_item tb_treeview_identify_row(tb_widget treeview, float y)`: The item whose row is at a height, in units of the GUI, Tk's `identify row`
- `bool tb_treeview_move(tb_widget treeview, tb_tree_item item, tb_tree_item parent, size_t index)`: Move an item
- `size_t tb_treeview_index(tb_widget treeview, tb_tree_item item)`: An item's place among its parent's children, from 0, Tk's `index`
- `bool tb_treeview_edit(tb_widget treeview, tb_tree_item item)`: Rename an item in place
- `tb_tree_item tb_treeview_editing(tb_widget treeview)`: The item being renamed
- `bool tb_treeview_end_edit(tb_widget treeview, bool commit)`: End the rename under way
- `bool tb_treeview_pending_move(tb_widget treeview, tb_tree_move *move)`: From a tree's move command
- `void tb_treeview_refuse_move(tb_widget treeview)`: From a tree's move command
- `bool tb_treeview_set_item_image(tb_widget treeview, tb_tree_item item, const tb_image *image)`: Draw a picture before an item's text, a row high
- `bool tb_treeview_set_item_color(tb_widget treeview, tb_tree_item item, const tb_vec4 *color)`: Draw an item's row of text in a color of its own
- `tb_widget tb_table_view(tb_widget parent, const tb_table_view_desc *desc)`: Make a table
- `size_t tb_table_view_add_column(tb_widget table, const tb_table_view_column_desc *desc)`: Add a column at the right
- `size_t tb_table_view_column_count(tb_widget table)`: How many columns a table has
- `float tb_table_view_column_width(tb_widget table, size_t column)`: A column's width, in units
- `bool tb_table_view_set_column_width(tb_widget table, size_t column, float width)`: Set a column's width, at least its least
- `bool tb_table_view_set_source(tb_widget table, const tb_table_view_source *source)`: Show the rows of another source, unsorted, unfiltered apart from the filter set
- `bool tb_table_view_refresh(tb_widget table)`: Ask the source again
- `bool tb_table_view_sort(tb_widget table, size_t column, bool descending)`: Sort the rows by a column
- `size_t tb_table_view_sort_column(tb_widget table, bool *descending)`: The column the rows are sorted by
- `bool tb_table_view_set_filter(table, filter, user)`: Show only the rows a function accepts
- `bool tb_table_view_set_filter_text(table, text, columns, column_count)`: Show only the rows that hold a text, in any of some columns, the case of ASCII letters ignored
- `size_t tb_table_view_row_count(tb_widget table)`: How many rows are shown
- `size_t tb_table_view_row_at(tb_widget table, size_t position)`: The source's row shown at a place, from 0 at the top
- `size_t tb_table_view_position_of(tb_widget table, size_t row)`: The place a row of the source is shown at
- `bool tb_table_view_select(tb_widget table, size_t row, bool selected)`: Choose a row of the source or not, without the command
- `void tb_table_view_clear_selection(tb_widget table)`: Choose no row
- `bool tb_table_view_selected(tb_widget table, size_t row)`: Whether a row of the source is chosen
- `size_t tb_table_view_selection(tb_widget table, size_t *rows, size_t capacity)`: The rows chosen, by their numbers in the source, least first, those a filter leaves out included
- `size_t tb_table_view_active(tb_widget table)`: The active row
- `bool tb_table_view_activate(tb_widget table, size_t row)`: Make a row of the source the active one
- `bool tb_table_view_see(tb_widget table, size_t row)`: Scroll the table
- `bool tb_table_view_edit(tb_widget table, size_t row, size_t column)`: Edit a cell in place
- `bool tb_table_view_editing(tb_widget table, size_t *row, size_t *column)`: Whether a cell is being edited
- `bool tb_table_view_end_edit(tb_widget table, bool commit)`: End the edit under way
- `bool tb_table_view_last_edit(tb_widget table, tb_table_view_edit_result *result)`: How the last edit ended
- `tb_table_model *tb_table_model_create(size_t column_count)`: Make a model of some columns
- `void tb_table_model_destroy(tb_table_model *model)`: Destroy a model
- `tb_table_view_source tb_table_model_source(tb_table_model *model)`: The model as a data source
- `bool tb_table_view_set_model(tb_widget table, tb_table_model *model)`: Show a model's rows in a table
- `size_t tb_table_model_row_count(const tb_table_model *model)`: How many rows a model holds
- `size_t tb_table_model_column_count(const tb_table_model *model)`: How many columns it was made with
- `size_t tb_table_model_insert(model, index, cells, cell_count)`: Insert a row before another
- `size_t tb_table_model_delete(tb_table_model *model, size_t first, size_t count)`: Delete `count` rows from `first`
- `tb_text tb_table_model_get(const tb_table_model *model, size_t row, size_t column)`: A cell's text
- `bool tb_table_model_set(tb_table_model *model, size_t row, size_t column, const char *text)`: Set a cell's text
- `bool tb_table_model_set_numeric(tb_table_model *model, size_t column, bool numeric)`: Compare a column's cells as numbers when a table sorts by it
- `bool tb_table_model_sort(tb_table_model *model, size_t column, bool descending)`: Put the model's own rows in the order of a column
- `void tb_table_model_set_validator(model, validate, user)`: Check text typed into a cell before the model takes it, optional
- `tb_widget tb_iconview(tb_widget parent, const tb_iconview_desc *desc)`: Make an icon grid
- `bool tb_iconview_set_source(tb_widget iconview, const tb_iconview_source *source)`: Show the items of another source
- `bool tb_iconview_refresh(tb_widget iconview)`: Ask the source again
- `size_t tb_iconview_size(tb_widget iconview)`: How many items it shows
- `size_t tb_iconview_columns(tb_widget iconview)`: How many cells fit across it
- `bool tb_iconview_select(tb_widget iconview, size_t index, bool selected)`: Choose an item or not, without the command
- `void tb_iconview_clear_selection(tb_widget iconview)`: Choose no item
- `bool tb_iconview_selected(tb_widget iconview, size_t index)`: Whether an item is chosen
- `size_t tb_iconview_selection(tb_widget iconview, size_t *indices, size_t capacity)`: The items chosen, least first
- `size_t tb_iconview_active(tb_widget iconview)`: The active item
- `bool tb_iconview_activate(tb_widget iconview, size_t index)`: Make an item the active one
- `bool tb_iconview_see(tb_widget iconview, size_t index)`: Scroll the grid
- `size_t tb_iconview_item_at(tb_widget iconview, tb_vec2 point)`: The item whose cell a point is in, in units of the GUI
- `tb_canvas_rect tb_iconview_item_rect(tb_widget iconview, size_t index)`: Where an item's cell is, in units of the GUI
- `tb_widget tb_notebook(tb_widget parent, const tb_notebook_desc *desc)`: Make a notebook
- `size_t tb_notebook_add(tb_widget notebook, tb_widget page, const char *text)`: Add a page, Tk's `add`
- `size_t tb_notebook_tab_count(tb_widget notebook)`: How many tabs a notebook has
- `size_t tb_notebook_selected(tb_widget notebook)`: The tab chosen
- `bool tb_notebook_select(tb_widget notebook, size_t index)`: Choose a tab, without the command
- `tb_widget tb_notebook_page(tb_widget notebook, size_t index)`: A tab's page
- `bool tb_notebook_set_tab_text(tb_widget notebook, size_t index, const char *text)`: Set a tab's text
- `tb_widget tb_panedwindow(tb_widget parent, const tb_panedwindow_desc *desc)`: Make a paned window
- `size_t tb_panedwindow_add(tb_widget panedwindow, tb_widget pane, const tb_pane_options *options)`: Add a pane at the end, Tk's `add`
- `size_t tb_panedwindow_pane_count(tb_widget panedwindow)`: How many panes a paned window has
- `float tb_panedwindow_sash(tb_widget panedwindow, size_t sash)`: Where a sash starts along the panes' axis, in units of the GUI, Tk's `sashpos`
- `bool tb_panedwindow_set_sash(tb_widget panedwindow, size_t sash, float position)`: Move a sash as dragging it does, its panes kept at least their least sizes
- `tb_widget tb_gui_message_box(gui, title, text, buttons, callback, user)`: Show a message dialog, after Tk's `messagebox`
- `bool tb_gui_match_patterns(const char *patterns, tb_text name)`: Whether a name matches any of some patterns
- `tb_widget tb_file_browser(tb_widget parent, const tb_file_browser_desc *desc)`: Make a file browser
- `bool tb_file_browser_set_directory(tb_widget browser, const char *path)`: Show another directory
- `tb_text tb_file_browser_directory(tb_widget browser)`: The directory shown
- `bool tb_file_browser_up(tb_widget browser)`: Show the directory that holds the one shown
- `bool tb_file_browser_refresh(tb_widget browser)`: Read the directory shown again
- `bool tb_file_browser_loading(tb_widget browser)`: Whether the directory shown is still being read
- `size_t tb_file_browser_entry_count(tb_widget browser)`: How many entries have been read, those the filters hide included
- `bool tb_file_browser_entry(tb_widget browser, size_t index, tb_file_entry *entry)`: An entry, by its index
- `size_t tb_file_browser_shown_count(tb_widget browser)`: How many entries are shown
- `size_t tb_file_browser_shown_at(tb_widget browser, size_t position)`: The index of the entry shown at a place, from 0 at the top
- `size_t tb_file_browser_path(tb_widget browser, size_t index, char *buffer, size_t capacity)`: An entry's path
- `size_t tb_file_browser_selection(tb_widget browser, size_t *indices, size_t capacity)`: The entries chosen, by their indices, in whichever view is shown
- `size_t tb_file_browser_active(tb_widget browser)`: The active entry
- `bool tb_file_browser_select_name(tb_widget browser, const char *name)`: Choose the entry of a name, alone
- `bool tb_file_browser_set_view(tb_widget browser, tb_file_view view)`: Show the entries as a list or as icons
- `tb_file_view tb_file_browser_view(tb_widget browser)`: Which view is shown
- `bool tb_file_browser_set_patterns(tb_widget browser, const char *patterns)`: Show the files that match other patterns
- `bool tb_file_browser_set_filter_text(tb_widget browser, const char *text)`: Show only the entries whose names hold a text
- `bool tb_file_browser_rename(tb_widget browser, size_t index)`: Edit an entry's name in place, in the list
- `bool tb_file_browser_make_directory(tb_widget browser, const char *name)`: Make a directory in the one shown
- `tb_widget tb_file_browser_list(tb_widget browser)`: A file browser's table, the primitive its list is
- `tb_widget tb_file_browser_icons(tb_widget browser)`: A file browser's icon grid, whose items are the entries shown, in order
- `tb_widget tb_gui_file_dialog(tb_gui *gui, const tb_file_dialog_desc *desc)`: Show a file dialog, modally, in the middle of the root's grid
- `tb_widget tb_file_dialog_browser(tb_widget dialog)`: A file dialog's browser
- `tb_widget tb_file_dialog_name_field(tb_widget dialog)`: A file dialog's name field, an entry
- `bool tb_file_dialog_accept(tb_widget dialog)`: Do what a file dialog's button does
- `bool tb_file_dialog_cancel(tb_widget dialog)`: Answer a file dialog with no path
- `const tb_widget_class *tb_file_browser_class(void)`: The kinds "filebrowser" and "filedialog"
- `const tb_widget_class *tb_file_dialog_class(void)`: The kind "filedialog"
- `tb_canvas_rect tb_gui_fit_rect(size, rect, fit, anchor)`: The rectangle an image of a size is drawn in to fit a rectangle, placed by an anchor
- `tb_widget tb_image_widget(tb_widget parent, const tb_image_widget_desc *desc)`: Make an image widget, tinted white
- `bool tb_image_widget_set_image(tb_widget widget, const tb_image *image)`: Draw another image
- `const tb_image *tb_image_widget_image(tb_widget widget)`: The image drawn
- `tb_widget tb_canvas_widget(tb_widget parent, const tb_canvas_widget_desc *desc)`: Make a canvas widget
- `bool tb_canvas_widget_set_draw(tb_widget widget, tb_canvas_widget_draw *draw, void *user)`: Draw a canvas widget's content with another callback
- `tb_widget tb_separator(tb_widget parent, const tb_separator_desc *desc)`: Make a separator, a line between groups of widgets, after `ttk.Separator`
- `tb_widget tb_labelframe(tb_widget parent, const tb_labelframe_desc *desc)`: Make a labeled frame, Tk's `labelframe`
- `tb_widget tb_switch(tb_widget parent, const tb_switch_desc *desc)`: Make a switch
- `tb_widget tb_segmented(tb_widget parent, const tb_segmented_desc *desc)`: Make a segmented control
- `size_t tb_segmented_current(tb_widget widget)`: The index of the segment chosen
- `bool tb_segmented_select(tb_widget widget, size_t index)`: Choose a segment
- `tb_widget tb_toolbar(tb_widget parent)`: Make a tool bar
- `tb_widget tb_statusbar(tb_widget parent)`: Make a status bar
- `tb_widget tb_surface(tb_widget parent, const tb_surface_desc *desc)`: Make a surface
- `bool tb_surface_show(tb_widget surface, tb_renderer *renderer)`: Place the renderer's camera in a surface for the frame being drawn (tb_renderer_set_camera_rect()), by the...
- `tb_vec2 tb_surface_point(tb_widget surface, tb_vec2 position)`: A point of the GUI as a point of a surface's picture
- `float tb_surface_aspect(tb_widget surface)`: A surface's aspect, width over height
- `const tb_widget_class *tb_separator_class(void)`: The engine's kinds
- `const tb_widget_class *tb_labelframe_class(void)`: See tb_frame_class()
- `const tb_widget_class *tb_switch_class(void)`: See tb_frame_class()
- `const tb_widget_class *tb_segmented_class(void)`: See tb_frame_class()
- `const tb_widget_class *tb_surface_class(void)`: See tb_frame_class()
- `const tb_widget_class *tb_treeview_class(void)`: The kinds of trees, notebooks, paned windows, message dialogs, images
- `const tb_widget_class *tb_table_view_class(void)`: See tb_treeview_class()
- `const tb_widget_class *tb_iconview_class(void)`: See tb_treeview_class()
- `const tb_widget_class *tb_notebook_class(void)`: See tb_treeview_class()
- `const tb_widget_class *tb_panedwindow_class(void)`: See tb_treeview_class()
- `const tb_widget_class *tb_message_box_class(void)`: See tb_treeview_class()
- `const tb_widget_class *tb_image_widget_class(void)`: See tb_treeview_class()
- `const tb_widget_class *tb_canvas_widget_class(void)`: See tb_treeview_class()
- `bool tb_widget_set_opacity(tb_widget widget, float opacity)`: Draw a widget
- `float tb_widget_opacity(tb_widget widget)`: A widget's own opacity
- `bool tb_widget_set_shift(tb_widget widget, tb_vec2 shift)`: Draw a widget
- `tb_vec2 tb_widget_shift(tb_widget widget)`: A widget's own shift
- `bool tb_widget_set_scale(tb_widget widget, float scale)`: Draw a widget
- `float tb_widget_scale(tb_widget widget)`: A widget's own scale
- `tb_vec2 tb_widget_point(tb_widget widget, tb_vec2 point)`: A point of the GUI as a widget sees it
- `float tb_gui_ease_at(tb_gui_ease ease, float t)`: The progress of an animation at a part of its time
- `tb_animation tb_widget_animate(tb_widget widget, const tb_animation_desc *desc)`: Animate a property of a widget
- `bool tb_animation_running(tb_animation animation)`: Whether an animation has not ended
- `bool tb_animation_stop(tb_animation animation, bool finish)`: End an animation now
- `size_t tb_widget_stop_animations(tb_widget widget, bool finish)`: End every animation of a widget
- `size_t tb_gui_animation_count(const tb_gui *gui)`: How many animations a GUI has that have not ended
- `tb_animation tb_widget_fade(tb_widget widget, float opacity, double seconds)`: Fade a widget to an opacity, from the one it has
- `tb_animation tb_widget_slide_in(tb_widget widget, tb_vec2 from, double seconds)`: Slide a widget into its place from a shift, eased out
- `tb_animation tb_gui_transition_between(from, to, how, seconds)`: Go from one screen to another
- `tb_widget tb_expander(tb_widget parent, const tb_expander_desc *desc)`: Make an expander
- `tb_widget tb_expander_content(tb_widget expander)`: The frame an expander shows and hides
- `bool tb_expander_open(tb_widget expander)`: Whether an expander is unfolded
- `bool tb_expander_set_open(tb_widget expander, bool open)`: Fold or unfold an expander
- `const tb_widget_class *tb_expander_class(void)`: The kind of expanders
- `tb_widget tb_vector(tb_widget parent, const tb_vector_desc *desc)`: Make a vector field
- `int32_t tb_vector_get(tb_widget vector, float *values)`: A vector field's numbers
- `bool tb_vector_set(tb_widget vector, const float *values, int32_t count)`: Set a vector field's numbers
- `const tb_widget_class *tb_vector_class(void)`: The kind of vector fields
- `tb_vec4 tb_color_from_hsv(float hue, float saturation, float value, float alpha)`: A color from its hue, saturation and value, each from 0 to 1
- `void tb_color_to_hsv(tb_vec4 color, float *hue, float *saturation, float *value)`: A color's hue, saturation and value, each from 0 to 1
- `void tb_color_format(tb_vec4 color, bool alpha, char *text)`: Write a color as text
- `bool tb_color_parse(const char *text, tb_vec4 *color)`: Read a color from text
- `tb_widget tb_colorpicker(tb_widget parent, const tb_color_desc *desc)`: Make a color picker
- `tb_widget tb_colorbutton(tb_widget parent, const tb_color_desc *desc)`: Make a color button
- `tb_vec4 tb_color_widget_get(tb_widget widget)`: The color of a color picker or a color button
- `bool tb_color_widget_set(tb_widget widget, tb_vec4 color)`: Set the color of a color picker or a color button
- `const tb_widget_class *tb_colorpicker_class(void)`: The kind of color pickers
- `const tb_widget_class *tb_colorbutton_class(void)`: The kind of color buttons
- `tb_widget tb_inspector(tb_widget parent, const tb_inspector_desc *desc)`: Make an inspector
- `bool tb_inspector_show(tb_widget inspector, const tb_inspector_source *source)`: Show an object
- `bool tb_inspector_show_widget(tb_widget inspector, tb_widget widget)`: Show a widget's own properties, the common ones and its kind's
- `void tb_inspector_refresh(tb_widget inspector)`: Read the object again
- `size_t tb_inspector_row_count(tb_widget inspector)`: How many rows an inspector shows
- `tb_widget tb_inspector_editor(tb_widget inspector, size_t row)`: The editor of a row
- `tb_inspector_source tb_inspector_struct_source(fields, count, object)`: A source that reads and writes a C structure by its table of members
- `const tb_widget_class *tb_inspector_class(void)`: The kind of inspectors
- `tb_widget tb_radial(tb_widget parent, const tb_radial_desc *desc)`: Make a radial indicator
- `const tb_widget_class *tb_radial_class(void)`: The kind of radial indicators
- `tb_widget tb_toasts(tb_widget parent, const tb_toasts_desc *desc)`: Make a place for toasts
- `tb_widget tb_toast(tb_widget toasts, const char *text)`: Show a toast
- `bool tb_toast_dismiss(tb_widget toast)`: Send a toast away now
- `size_t tb_toasts_count(tb_widget toasts)`: How many toasts a place shows, those on their way out included
- `const tb_widget_class *tb_toasts_class(void)`: The kind of places for toasts
- `tb_gui_role tb_widget_role(tb_widget widget)`: A widget's role
- `bool tb_widget_set_role(tb_widget widget, tb_gui_role role)`: Give a widget a role of its own
- `bool tb_widget_set_accessible_name(tb_widget widget, const char *name)`: Name a widget for those who cannot see it
- `bool tb_widget_accessible(tb_widget widget, tb_accessible *accessible)`: Describe a widget
- `size_t tb_gui_accessible_walk(tb_gui *gui, tb_accessible_visitor *visitor, void *user)`: Describe every widget a GUI shows, each before the widgets in it, in the order they are drawn
- `tb_theme *tb_theme_create(void)`: Make an empty theme
- `tb_theme *tb_theme_create_tool(const tb_ui_theme *palette)`: Make the tool theme of a palette
- `tb_theme *tb_theme_create_light(void)`: Make the light tool theme
- `tb_theme *tb_theme_create_game(tb_renderer *renderer, tb_theme_game_look look)`: Make the sample game theme
- `void tb_theme_destroy(tb_theme *theme)`: Destroy a theme
- `bool tb_theme_set(theme, style_class, name, states, value)`: Set a value of a style class for a set of states, replacing the one set for the same states
- `bool tb_theme_set_color(theme, style_class, name, states, color)`: Set a color
- `bool tb_theme_set_number(theme, style_class, name, states, number)`: Set a number
- `bool tb_theme_set_edges(theme, style_class, name, states, edges)`: Set edges: tb_theme_set() of #TB_STYLE_EDGES
- `bool tb_theme_set_font(theme, style_class, name, states, font)`: Set a font
- `bool tb_theme_set_image(theme, style_class, name, states, image)`: Set a nine-slice image
- `bool tb_theme_get(theme, style_class, name, states, value)`: The value a style class holds for exactly a set of states, its fallbacks aside
- `void tb_theme_clear(tb_theme *theme)`: Remove every class and value
- `void tb_theme_add_image(tb_theme *theme, const char *path, const tb_image *image)`: Name an image by a path
- `const tb_image *tb_theme_image(const tb_theme *theme, const char *path)`: The image named by a path
- `uint64_t tb_theme_generation(const tb_theme *theme)`: A count that grows each time a theme changes
- `void tb_theme_fill_tool(tb_theme *theme, const tb_ui_theme *palette)`: Set every engine kind's styles in a theme from a palette's colors, sizes and spacing, flat
- `bool tb_gui_register_look(tb_gui *gui, const tb_gui_look *look)`: Register a look
- `const tb_gui_look *tb_gui_find_look(const tb_gui *gui, const char *name)`: A registered look, by name
- `const tb_gui_look *tb_gui_engine_look(const char *name)`: One of the engine's own looks, by name
- `size_t tb_gui_look_count(const tb_gui *gui)`: How many looks are registered
- `const tb_gui_look *tb_gui_look_at(const tb_gui *gui, size_t index)`: A registered look, by index, in the order registered
- `tb_gui_registry_result tb_gui_unregister_look(tb_gui *gui, const char *name)`: Take a look out of the registry
- `bool tb_gui_set_look(tb_gui *gui, const char *name, tb_gui_appearance appearance)`: Draw by a look, in an appearance, from now on
- `const tb_gui_look *tb_gui_look_of(const tb_gui *gui)`: The look the GUI is drawn by
- `tb_gui_appearance tb_gui_appearance_of(const tb_gui *gui)`: The appearance the GUI is drawn in
- `bool tb_gui_set_appearance(tb_gui *gui, tb_gui_appearance appearance)`: Change the appearance alone, keeping the look
- `bool tb_gui_follow_look_settings(tb_gui *gui, const struct tb_engine_settings *engine)`: Draw a GUI by the look and the appearance the engine's settings name (`interface.look`...
- `const char *tb_gui_appearance_name(tb_gui_appearance appearance)`: An appearance's name
- `void tb_gui_set_style_theme(tb_gui *gui, tb_theme *theme)`: Draw a GUI's widgets by a theme, before its default, the tool theme of its palette (tb_gui_set_theme())
- `tb_theme *tb_gui_style_theme(const tb_gui *gui)`: The theme set with tb_gui_set_style_theme()
- `const tb_theme *tb_gui_default_style_theme(const tb_gui *gui)`: The GUI's default theme
- `bool tb_widget_set_style_theme(tb_widget widget, tb_theme *theme)`: Draw a widget and the widgets in it by a theme, before their ancestors' and the GUI's
- `tb_theme *tb_widget_style_theme(tb_widget widget)`: The theme set on a widget itself
- `bool tb_widget_override_style(widget, name, states, value)`: Override one value of a widget's style, before every theme's
- `void tb_widget_clear_style_overrides(tb_widget widget)`: Remove every override of a widget's style
- `const tb_style *tb_style_of(tb_widget widget)`: A widget's style in the state it is in (tb_widget_state()), resolved once and kept until its styles change
- `const tb_style *tb_style_shown(tb_widget widget, uint32_t states)`: The style a widget is drawn with in the states given
- `const tb_style *tb_style_in(tb_widget widget, uint32_t states)`: A widget's style in a state given
- `tb_vec4 tb_style_color(const tb_style *style, size_t element)`: An element of a style by its index in its kind's desc, if it is set and of a type
- `float tb_style_number(const tb_style *style, size_t element)`: See tb_style_color()
- `tb_gui_edges tb_style_edges(const tb_style *style, size_t element)`: See tb_style_color()
- `tb_font_spec tb_style_font(const tb_style *style, size_t element)`: See tb_style_color()
- `const tb_style_image *tb_style_image_of(const tb_style *style, size_t element)`: See tb_style_color()
- `const tb_style_value *tb_style_find(const tb_style *style, const char *name)`: An element of a style by its name
- `void tb_gui_paint_box(tb_gui_paint *paint, tb_canvas_rect rect, const tb_style *style)`: Draw a style's box over a rectangle
- `void tb_gui_paint_nine_slice(paint, slice, rect, tint)`: Draw a nine-slice panel over a rectangle, cut at the GUI's scale
- `tb_vec2 tb_widget_measure_text(tb_widget widget, const tb_gui_text_block *block)`: The size of a text block in a widget's style
- `tb_widget tb_widget_find(tb_widget from, const char *path)`: Find a widget by its path from another
- `bool tb_widget_path(tb_widget widget, char *buffer, size_t capacity, size_t *length)`: The path of a widget from its GUI's root
- `bool tb_gui_register_command(gui, name, callback, user)`: Name a command
- `bool tb_gui_unregister_command(tb_gui *gui, const char *name)`: Forget a command's name
- `bool tb_gui_find_command(tb_gui *gui, const char *name, tb_gui_command *command)`: A command registered by name
- `void tb_gui_set_settings(tb_gui *gui, tb_settings *settings)`: Give the GUI the settings a layout file's variables bind to by name (`"setting": "graphics.fov"`...
- `tb_gui_file_result tb_gui_load(parent, text, length, name, widget, error)`: Build a widget
- `tb_gui_file_result tb_gui_load_file(parent, vfs, path, widget, error)`: tb_gui_load() of a file read through a VFS
- `tb_gui_file_result tb_gui_save(tb_widget widget, tb_stream *sink, tb_gui_file_error *error)`: Write a widget
- `tb_widget tb_dock(tb_widget parent, const tb_dock_desc *desc)`: Make a dock
- `bool tb_dock_add(tb_widget dock, tb_widget panel, const tb_dock_panel_desc *desc)`: Make a child of a dock one of its panels
- `bool tb_dock_remove(tb_widget dock, const char *id)`: Stop a widget being a panel
- `bool tb_dock_place(dock, id, beside, side, share)`: Put a panel somewhere else
- `bool tb_dock_float(tb_widget dock, const char *id, tb_canvas_rect rect)`: Float a panel in a group of its own, in front
- `bool tb_dock_close(tb_widget dock, const char *id)`: Close a panel
- `bool tb_dock_show(tb_widget dock, const char *id)`: Show a panel
- `bool tb_dock_select(tb_widget dock, const char *id)`: Choose a panel's tab in its group
- `bool tb_dock_set_title(tb_widget dock, const char *id, const char *title)`: Change a panel's title
- `size_t tb_dock_panel_count(tb_widget dock)`: How many panels a dock has, the closed ones counted
- `bool tb_dock_panel_at(tb_widget dock, size_t index, tb_dock_panel_info *info)`: A panel by its place among the dock's, in the order they were added
- `bool tb_dock_panel_find(tb_widget dock, const char *id, tb_dock_panel_info *info)`: A panel by its id
- `uint64_t tb_dock_revision(tb_widget dock)`: A number that grows each time the arrangement changes, by the user or by the program
- `const tb_widget_class *tb_dock_class(void)`: The dock kind, registered as "dock"
- `tb_gui_file_result tb_dock_save(tb_widget dock, tb_stream *sink, tb_gui_file_error *error)`: Write a dock's arrangement, a workspace
- `tb_gui_file_result tb_dock_load(dock, text, length, name, error)`: Arrange a dock's panels by a workspace's text
- `tb_gui_file_result tb_dock_load_file(dock, vfs, path, error)`: tb_dock_load() of a file read through a VFS
- `bool tb_dock_set_default(tb_widget dock)`: Remember the arrangement a dock has now as the one tb_dock_reset() goes back to
- `bool tb_dock_reset(tb_widget dock)`: Arrange a dock as tb_dock_set_default() remembered it, showing the panels that were shown then
- `tb_fs_result tb_dock_workspace_path(application, name, allocator, path)`: The file a program's workspace is kept in, in its user's configuration directory
- `bool tb_dock_keep(tb_widget dock, const char *path, tb_gui_file_error *error)`: Keep a dock's workspace in a file between runs
- `bool tb_gui_watch(widget, vfs, path, options)`: Load a widget again from its file whenever the file changes
- `bool tb_gui_unwatch(tb_widget widget)`: Stop watching a widget's file
- `tb_gui_file_result tb_theme_load(theme, text, length, name, error)`: Load a theme file's text into a theme, in place of its classes and values
- `tb_gui_file_result tb_theme_load_file(theme, vfs, path, error)`: tb_theme_load() of a file read through a VFS
- `bool tb_gui_watch_theme(gui, theme, vfs, path, options)`: Load a theme's file again each time it changes
- `bool tb_gui_unwatch_theme(tb_gui *gui, tb_theme *theme)`: Stop watching a theme's file
- `tb_gui_timer tb_gui_after(gui, seconds, function, user)`: Call a function once, in the first update after a time has passed, after Tk's `after`
- `tb_gui_timer tb_gui_every(gui, seconds, function, user)`: Call a function again and again, each time `seconds` have passed
- `bool tb_gui_timer_cancel(tb_gui_timer timer)`: End a timer
- `bool tb_gui_timer_running(tb_gui_timer timer)`: Whether a timer has yet to be called
- `size_t tb_gui_timer_count(const tb_gui *gui)`: How many timers a GUI has that have not ended
- `bool tb_surface_set_draw(tb_widget surface, tb_surface_draw *draw, void *user)`: Paint over a surface's scene
- `bool tb_surface_place(surface, camera, point, position)`: Where a point of the scene is in the GUI, through a surface
- `tb_widget tb_surface_overlay(tb_widget surface)`: The frame that widgets are laid out in over a surface's scene
- `bool tb_menu_set_item_label(tb_widget menu, size_t index, const char *label)`: Give a menu's item another label
- `tb_text tb_menu_item_label(tb_widget menu, size_t index)`: A menu item's label, without the mark of its mnemonic
- `size_t tb_table_view_copy_rows(tb_widget table)`: Copy a table's chosen rows to the GUI's clipboard

### `badger/game_menus.h`

A game's menus: a main menu, a pause menu, the options, saving and loading, the prompt for a gamepad that went, and the fades between them, worked by a controller, the keys and the mouse alike.

- `const char *tb_game_menus_result_name(tb_game_menus_result result)`: Name a result
- `const char *tb_game_menus_screen_name(tb_game_menus_screen screen)`: A screen's name
- `const char *tb_game_menus_layout(tb_game_menus_screen screen, size_t *length)`: The engine's own layout of a screen
- `const char *tb_game_menus_default_string(tb_game_menus_string string)`: The engine's own text of a string, in English
- `tb_game_menus_result tb_game_menus_create(desc, menus, report)`: Make a game's menus
- `tb_game_menus_result tb_game_menus_create_for_app(app, desc, menus, report)`: Make the menus of an application on the runner (`badger/app.h`), from what the runner opened
- `void tb_game_menus_destroy(tb_game_menus *menus)`: Release the menus
- `void tb_game_menus_update(tb_game_menus *menus, double seconds)`: Do a frame's work
- `bool tb_game_menus_takes_event(const tb_game_menus *menus, const tb_window_event *event)`: Whether a window's event is one the menus act on through the loop's input
- `tb_game_menus_result tb_game_menus_show(tb_game_menus *menus, tb_game_menus_screen screen)`: Show a screen, in place of the one shown
- `tb_game_menus_screen tb_game_menus_current(const tb_game_menus *menus)`: The screen shown
- `bool tb_game_menus_busy(const tb_game_menus *menus)`: Whether a change of screen is under way, fading out
- `tb_game_menus_result tb_game_menus_choose(tb_game_menus *menus, tb_game_menus_item item)`: Do what choosing an item does
- `tb_game_menus_result tb_game_menus_load_slot(menus, slot, backup)`: Load a slot
- `tb_game_menus_result tb_game_menus_save_slot(tb_game_menus *menus, const char *slot)`: Save in a slot
- `void tb_game_menus_refresh(tb_game_menus *menus)`: Look at the saves again
- `void tb_game_menus_set_pause_allowed(tb_game_menus *menus, bool allowed)`: Whether the pause menu may open on the loop's `ui_menu`
- `tb_widget tb_game_menus_screen_widget(const tb_game_menus *menus, tb_game_menus_screen screen)`: A screen's widget
- `tb_game_menus_result tb_game_menus_set_screen_widget(menus, screen, widget)`: Hand over a screen the game built itself, in code or from a file of its own, in place of the menus'
- `tb_game_menus_result tb_game_menus_reload(menus, screen, error)`: Build a screen again from its layout, the game's file or the engine's own, keeping what is shown and where...
- `void tb_game_menus_set_strings(tb_game_menus *menus, const char *const *strings, size_t count)`: Show the menus' text from another table
- `tb_options_menu *tb_game_menus_options(tb_game_menus *menus)`: The options menu beneath the options screen
- `size_t tb_game_menus_awaited_player(const tb_game_menus *menus)`: The player the reconnect prompt is shown for

### `badger/options_menu.h`

An options menu over the engine's settings: a screen of the retained GUI, laid out by a layout file, whose widgets are bound to the settings, with Apply, Revert, Defaults, Back, and the graphics device switched while the game runs.

- `const char *tb_options_menu_layout(size_t *length)`: The engine's own options screen
- `tb_options_menu *tb_options_menu_create(tb_gui *gui, const tb_options_menu_desc *desc)`: Make an options menu over a screen
- `void tb_options_menu_destroy(tb_options_menu *menu)`: Release a menu, unregistering its commands
- `void tb_options_menu_set_screen(tb_options_menu *menu, tb_widget screen)`: Take the screen once its file is loaded
- `void tb_options_menu_set_strings(tb_options_menu *menu, const tb_options_menu_strings *strings)`: Show the menu's text from another table
- `bool tb_options_menu_apply(tb_options_menu *menu)`: Give the settings the screen's changes
- `void tb_options_menu_revert(tb_options_menu *menu)`: Put the widgets back as the settings are
- `void tb_options_menu_restore_defaults(tb_options_menu *menu)`: Set the widgets to the settings' defaults
- `void tb_options_menu_back(tb_options_menu *menu)`: Go back: with changes not applied, ask first
- `bool tb_options_menu_switch_renderer(tb_options_menu *menu)`: Move the renderer to the next backend this build has, after the one it draws with
- `void tb_options_menu_show_bindings(tb_options_menu *menu, tb_gamepad_family family)`: Write the bindings' rows again, a pad's keys labelled for a family of gamepads
- `void tb_options_menu_update(tb_options_menu *menu)`: Show whether changes wait in the status line

### `badger/history.h`

A history of what a user did, to take back and to make again: the undo of a tool.

- `tb_history *tb_history_create(const tb_history_options *options)`: Make a history with nothing in it, saved as it is
- `void tb_history_destroy(tb_history *history)`: Release a history and every action in it
- `void tb_history_push(tb_history *history, const tb_history_action *action)`: Record an action whose edit is done
- `void tb_history_begin(tb_history *history, const char *name)`: Open a group
- `void tb_history_end(tb_history *history)`: Close the group opened last
- `void tb_history_seal(tb_history *history)`: End a gesture
- `bool tb_history_undo(tb_history *history)`: Take back the last step
- `bool tb_history_redo(tb_history *history)`: Make again the step taken back last
- `size_t tb_history_undo_count(const tb_history *history)`: How many steps there are to take back
- `size_t tb_history_redo_count(const tb_history *history)`: How many steps there are to make again
- `const char *tb_history_undo_name(const tb_history *history)`: The name of the step tb_history_undo() would take back
- `const char *tb_history_redo_name(const tb_history *history)`: The name of the step tb_history_redo() would make again
- `void tb_history_mark_saved(tb_history *history)`: Say that what is edited was saved as it is now
- `bool tb_history_saved(const tb_history *history)`: Whether what is edited is as it was last saved
- `void tb_history_clear(tb_history *history)`: Release every action

### `badger/ui.h`

An immediate-mode GUI: windows, layout, and widgets, drawn through the canvas, as Dear ImGui and microui are, in the engine's C.

- `tb_ui_theme tb_ui_theme_dark(void)`: The default theme
- `tb_ui_theme tb_ui_theme_light(void)`: A light theme
- `bool tb_ui_fonts_open(catalog, specs, fonts)`: Open fonts of a catalog for a theme
- `void tb_ui_fonts_close(tb_ui_fonts *fonts)`: Close fonts that tb_ui_fonts_open() opened
- `void tb_ui_theme_set_fonts(tb_ui_theme *theme, const tb_ui_fonts *fonts)`: Give a theme the fonts opened
- `void tb_ui_input_add_event(tb_ui_input *input, const tb_window_event *event)`: Add a window event to a frame's input
- `void tb_ui_input_next_frame(tb_ui_input *input)`: Begin the next frame's input
- `tb_ui *tb_ui_create(const tb_ui_options *options)`: Make an interface
- `void tb_ui_destroy(tb_ui *ui)`: Destroy an interface
- `void tb_ui_set_theme(tb_ui *ui, const tb_ui_theme *theme)`: Use another theme, from the next frame
- `const tb_ui_theme *tb_ui_get_theme(const tb_ui *ui)`: The theme in use
- `void tb_ui_begin_frame(tb_ui *ui, const tb_ui_input *input)`: Begin a frame
- `void tb_ui_end_frame(tb_ui *ui)`: End a frame
- `const tb_ui_command *tb_ui_commands(const tb_ui *ui, size_t *count)`: The commands of the frame that ended, in the order they were made
- `void tb_ui_draw(const tb_ui *ui, tb_renderer *renderer)`: Draw the frame that ended on a renderer's canvas
- `bool tb_ui_wants_mouse(const tb_ui *ui)`: Whether the interface takes the mouse
- `bool tb_ui_wants_keyboard(const tb_ui *ui)`: Whether the interface takes the keyboard
- `bool tb_ui_wants_text(const tb_ui *ui)`: Whether a text field is being edited
- `tb_cursor tb_ui_cursor(const tb_ui *ui)`: The cursor the mouse should show
- `void tb_ui_stats_of(const tb_ui *ui, tb_ui_stats *stats)`: How the frame that ended went
- `tb_text tb_ui_clipboard(tb_ui *ui)`: The text that Ctrl+V pastes
- `void tb_ui_set_clipboard(tb_ui *ui, tb_text text)`: Copy text to the clipboard
- `void tb_ui_set_clipboard_functions(tb_ui *ui, const tb_ui_clipboard_functions *functions)`: Give an interface a clipboard in place of its own
- `void tb_ui_use_system_clipboard(tb_ui *ui, tb_window_system *system)`: Have an interface copy to and paste from the system's clipboard, through a window system
- `bool tb_ui_clipboard_fell_back(const tb_ui *ui)`: Whether the last copy or paste could not use the clipboard the interface was given
- `tb_ui_id tb_ui_get_id(const tb_ui *ui, const char *label)`: The id a widget of a label has here
- `void tb_ui_push_id(tb_ui *ui, const char *name)`: Push an id made of text
- `void tb_ui_push_id_int(tb_ui *ui, int64_t value)`: Push an id made of a number
- `void tb_ui_pop_id(tb_ui *ui)`: Pop the id pushed last
- `bool tb_ui_begin_window(tb_ui *ui, const char *title, tb_canvas_rect rect, uint32_t flags)`: Begin a window, whose widgets come next
- `void tb_ui_end_window(tb_ui *ui)`: End the window begun last
- `tb_canvas_rect tb_ui_window_rect(const tb_ui *ui)`: Where the window being built is
- `void tb_ui_begin_panel(tb_ui *ui, const char *name, float height)`: Begin a panel
- `void tb_ui_end_panel(tb_ui *ui)`: End the panel begun last
- `void tb_ui_row(tb_ui *ui, size_t columns, const float *widths)`: Lay the widgets that follow in rows of columns, one widget a column, until the next call or the end of the...
- `void tb_ui_same_line(tb_ui *ui)`: Place the next widget on the line of the last, after it
- `void tb_ui_spacing(tb_ui *ui)`: Leave a line's spacing of space
- `void tb_ui_separator(tb_ui *ui)`: A line across the window, between groups of widgets
- `void tb_ui_indent(tb_ui *ui)`: Indent the widgets that follow by the theme's indent
- `void tb_ui_unindent(tb_ui *ui)`: Undo one tb_ui_indent()
- `void tb_ui_text(tb_ui *ui, const char *text)`: Text on a line of its own height as a field
- `void tb_ui_textf(tb_ui *ui, const char *format, ...)`: Text, formatted as tb_fmt_buffer() formats, up to 512 bytes
- `void tb_ui_textv(tb_ui *ui, const char *format, va_list arguments)`: tb_ui_textf() with its arguments in a `va_list`
- `void tb_ui_text_colored(tb_ui *ui, tb_vec4 color, const char *text)`: Text in a color of the caller's
- `void tb_ui_text_wrapped(tb_ui *ui, const char *text)`: Text wrapped at the window's width
- `void tb_ui_heading(tb_ui *ui, const char *text)`: Text in the heading font
- `void tb_ui_text_mono(tb_ui *ui, const char *text)`: Text in the monospace font, a line of its own height
- `void tb_ui_plot(ui, label, values, count, min, max, height)`: A graph of values joined by lines
- `void tb_ui_value(tb_ui *ui, const char *label, const char *value)`: A label and a value beside it
- `bool tb_ui_button(tb_ui *ui, const char *label)`: A button, as wide as its label
- `bool tb_ui_checkbox(tb_ui *ui, const char *label, bool *value)`: A box that is checked or not
- `bool tb_ui_radio(tb_ui *ui, const char *label, int32_t *value, int32_t option)`: One of a group of buttons of which one is chosen
- `bool tb_ui_selectable(tb_ui *ui, const char *label, bool selected)`: A line of a list that is chosen or not
- `bool tb_ui_slider_float(ui, label, value, min, max, format)`: A slider: a field filled to a value between two others
- `bool tb_ui_slider_int(tb_ui *ui, const char *label, int32_t *value, int32_t min, int32_t max)`: A slider of whole numbers
- `bool tb_ui_drag_float(ui, label, value, speed, min, max, format)`: A number dragged left and right
- `bool tb_ui_drag_int(ui, label, value, speed, min, max)`: A whole number dragged
- `bool tb_ui_combo(ui, label, selected, items, count)`: A combo: a field that shows one item of a list
- `bool tb_ui_text_field(tb_ui *ui, const char *label, char *buffer, size_t capacity)`: A field of one line of text the player edits
- `bool tb_ui_header(tb_ui *ui, const char *label, bool default_open)`: A header that opens and closes the widgets under it
- `bool tb_ui_tree_push(tb_ui *ui, const char *label, bool default_open)`: A node of a tree
- `void tb_ui_tree_pop(tb_ui *ui)`: End the children of the node opened last
- `void tb_ui_progress(tb_ui *ui, float fraction, const char *overlay)`: A bar filled to a fraction
- `bool tb_ui_color_swatch(tb_ui *ui, const char *label, tb_vec4 color)`: A swatch of a color
- `bool tb_ui_color_edit(tb_ui *ui, const char *label, tb_vec4 *color)`: A color's swatch and its four channels, each dragged from 0 to 1
- `void tb_ui_begin_table(ui, name, columns, headers, widths)`: Begin a table
- `void tb_ui_end_table(tb_ui *ui)`: End the table begun last
- `bool tb_ui_item_hovered(const tb_ui *ui)`: Whether the mouse is over the last widget
- `tb_ui_id tb_ui_last_id(const tb_ui *ui)`: The last widget's id
- `void tb_ui_focus_last(tb_ui *ui)`: Give the last widget the focus
- `void tb_ui_tooltip(tb_ui *ui, const char *text)`: Show a tooltip by the mouse when it has rested on the last widget for the theme's delay

## Sound

A file played in a call, and the mixer, sounds and devices beneath.

### `badger/audio.h`

Sound in one to three calls: a device and a mixer opened together, a file played by its path, music streamed from its file, and volumes that follow the settings.

- `tb_audio_result tb_audio_open(options, audio, report)`: Open the audio system, the default device and a mixer wired to it
- `void tb_audio_close(tb_audio *audio)`: Stop the device and release everything the facade opened
- `void tb_audio_update(tb_audio *audio, double seconds)`: Do a frame's work
- `void tb_audio_render(tb_audio *audio, float *samples, size_t frame_count)`: Pull frames from a facade opened offline
- `void tb_audio_get_status(const tb_audio *audio, tb_audio_status *status)`: What the facade is doing now
- `void tb_audio_get_error(const tb_audio *audio, tb_audio_error *error)`: Why the last call on a facade that failed did
- `tb_audio_result tb_audio_play(audio, path, options, voice)`: Play a sound file in one call
- `tb_audio_result tb_audio_play_at(audio, path, options, source, voice)`: Play a sound somewhere in a world
- `tb_audio_result tb_audio_move(audio, voice, source)`: Move what makes a sound
- `tb_audio_result tb_audio_set_listener(tb_audio *audio, const tb_spatial_listener *listener)`: Say who hears, from the next tb_audio_update()
- `tb_audio_result tb_audio_play_unit(audio, render, context, options, voice)`: Play sound that a program makes as it is asked for
- `bool tb_audio_release_unit(tb_audio *audio, const void *context)`: Ask for what tb_audio_play_unit() borrowed back, while the facade goes on
- `tb_audio_format tb_audio_get_format(const tb_audio *audio)`: What the facade renders
- `tb_audio_result tb_audio_preload(tb_audio *audio, const char *path)`: Decode a sound file into the cache without playing it
- `size_t tb_audio_unload(tb_audio *audio, const char *path)`: Let a cached sound go
- `tb_audio_result tb_audio_stop(tb_audio *audio, tb_mixer_voice voice, double fade_seconds)`: Stop a sound, after a fade to silence
- `tb_audio_result tb_audio_fade(tb_audio *audio, tb_mixer_voice voice, float gain, double seconds)`: Change a sound's gain, over a time
- `tb_audio_result tb_audio_play_music(audio, path, options)`: Make a track the current music
- `tb_audio_result tb_audio_stop_music(tb_audio *audio, double fade_seconds)`: Stop the music, after a fade to silence
- `tb_audio_result tb_audio_pause_music(tb_audio *audio, bool paused)`: Hold the current track where it is
- `tb_mixer_voice tb_audio_music_voice(const tb_audio *audio)`: The mixer's handle of the current track
- `void tb_audio_follow_settings(tb_audio *audio, const struct tb_engine_settings *settings)`: Follow the volumes of other settings
- `void tb_audio_set_focused(tb_audio *audio, bool focused)`: Say whether the application's window has the focus
- `void tb_audio_set_paused(tb_audio *audio, bool paused)`: Hold every sound of the paused categories where it is
- `tb_mixer_bus tb_audio_bus(tb_audio_category category)`: The mixer's bus of a category
- `tb_audio_result tb_audio_add_decoder(tb_audio *audio, const tb_audio_decoder *decoder)`: Add a format to those a facade reads
- `size_t tb_audio_decoder_count(const tb_audio *audio)`: How many decoders a facade has
- `const tb_audio_decoder *tb_audio_decoder_at(const tb_audio *audio, size_t index)`: A decoder by position, in the order they were added
- `const tb_audio_decoder *tb_audio_wav_decoder(void)`: The decoder of WAV files that every facade has unless `no_default_decoders` is set
- `tb_mixer *tb_audio_get_mixer(const tb_audio *audio)`: The mixer a facade plays on
- `tb_audio_device *tb_audio_get_device(const tb_audio *audio)`: The device a facade plays through
- `tb_audio_system *tb_audio_get_system(const tb_audio *audio)`: The audio system a facade's device is of
- `const char *tb_audio_result_name(tb_audio_result result)`: Name a result
- `const char *tb_audio_output_name(tb_audio_output output)`: Name an output

### `badger/mixer.h`

Mix prepared sounds into the float frames of an output device.

- `tb_mixer *tb_mixer_create(format, voice_limit, allocator)`: Create a mixer for an exact device format
- `void tb_mixer_destroy(tb_mixer *mixer)`: Release queued and playing voices
- `tb_sound_result tb_mixer_prepare_clip(mixer, sound, clip)`: Copy and convert a sound once into the mixer's sample rate and channel layout
- `bool tb_mixer_clip_destroy(tb_mixer_clip *clip)`: Release a clip when all queued and playing voices have finished with it
- `tb_mixer_voice tb_mixer_play(mixer, clip, desc)`: Play a prepared clip
- `tb_mixer_voice tb_mixer_crossfade(mixer, old, clip, desc, frames)`: Start a replacement at zero gain while fading the old voice to silence
- `bool tb_mixer_fade(tb_mixer *mixer, tb_mixer_voice voice, float gain, size_t frames)`: Set a voice's gain, optionally over a linear ramp
- `bool tb_mixer_stop(tb_mixer *mixer, tb_mixer_voice voice, size_t frames)`: Stop one voice, optionally after a fade to silence
- `bool tb_mixer_pause(tb_mixer *mixer, tb_mixer_voice voice, bool paused)`: Hold a voice where it is
- `bool tb_mixer_set_pan(tb_mixer *mixer, tb_mixer_voice voice, float pan)`: Change a voice's stereo balance at the next render block
- `bool tb_mixer_set_pitch(tb_mixer *mixer, tb_mixer_voice voice, float pitch)`: Change a voice's pitch at the next render block
- `void tb_mixer_set_bus_paused(tb_mixer *mixer, tb_mixer_bus bus, bool paused)`: Hold every voice of a bus
- `bool tb_mixer_bus_paused(const tb_mixer *mixer, tb_mixer_bus bus)`: Whether a bus is held by tb_mixer_set_bus_paused()
- `void tb_mixer_set_smoothing(tb_mixer *mixer, size_t frames)`: Say how long a change takes that would otherwise be a click
- `bool tb_mixer_set_place(tb_mixer *mixer, tb_mixer_voice voice, const tb_mixer_place *place)`: Change where a voice is heard, at the next render block
- `size_t tb_mixer_frame(const tb_mixer *mixer)`: How many frames have been rendered since the mixer was made, held voices or not
- `void tb_mixer_get_format(const tb_mixer *mixer, tb_audio_format *format)`: The rate and channels a mixer was created for
- `tb_mixer_stream *tb_mixer_stream_create(mixer, sample_rate, capacity_frames)`: Create a ring of frames for one feeder and one voice
- `bool tb_mixer_stream_destroy(tb_mixer_stream *stream)`: Release a stream once no queued or playing voice has it
- `size_t tb_mixer_stream_space(const tb_mixer_stream *stream)`: Frames that can be written now without being refused
- `size_t tb_mixer_stream_write(tb_mixer_stream *stream, const float *frames, size_t frame_count)`: Feed frames to a stream
- `void tb_mixer_stream_end(tb_mixer_stream *stream)`: Say that no more frames will come
- `void tb_mixer_stream_get_status(const tb_mixer_stream *stream, tb_mixer_stream_status *status)`: What a stream holds
- `tb_mixer_voice tb_mixer_play_stream(mixer, stream, desc)`: Play a stream on a voice
- `tb_mixer_voice tb_mixer_crossfade_stream(mixer, old, stream, desc, frames)`: tb_mixer_crossfade() to a stream
- `tb_mixer_unit *tb_mixer_unit_create(mixer, render, context)`: Make a unit of a function
- `bool tb_mixer_unit_destroy(tb_mixer_unit *unit)`: Release a unit that no voice and no bus has
- `tb_mixer_voice tb_mixer_play_unit(mixer, unit, desc)`: Play a unit on a voice, until it is stopped
- `bool tb_mixer_set_bus_unit(tb_mixer *mixer, tb_mixer_bus bus, tb_mixer_unit *unit)`: Put a unit on a bus, before its volume, in place of the one there
- `bool tb_mixer_voice_active(const tb_mixer *mixer, tb_mixer_voice voice)`: Check whether a handle still denotes a queued or playing voice
- `void tb_mixer_set_volume(tb_mixer *mixer, tb_mixer_bus bus, float gain)`: Change a volume at the next render block
- `void tb_mixer_apply_settings(mixer, settings, focused)`: Apply the engine's master and group levels on the control thread
- `void tb_mixer_render(void *context, float *samples, size_t frame_count, uint32_t channels)`: Audio-device render callback

### `badger/sound.h`

A sound in memory: frames of PCM samples at one rate, with their format, their channels, and the loops a sampler plays, made, read, changed, and destroyed.

- `tb_sound_result tb_sound_create(spec, frame_count, allocator, sound)`: Make a sound of silent frames
- `tb_sound_result tb_sound_create_copy(spec, samples, length, allocator, sound)`: Make a sound of a copy of the caller's samples
- `tb_sound_result tb_sound_create_borrowed(spec, samples, length, allocator, sound)`: Make a sound that reads the caller's samples in place
- `tb_sound *tb_sound_duplicate(const tb_sound *source, const tb_allocator *allocator)`: Make a copy of a sound
- `tb_sound *tb_sound_copy_range(source, first, count, allocator)`: Make a copy of a range of a sound's frames
- `void tb_sound_destroy(tb_sound *sound)`: Destroy a sound and release its memory
- `void tb_sound_get_spec(const tb_sound *sound, tb_sound_spec *spec)`: The sound's format, rate, channels and channel mask
- `size_t tb_sound_frame_count(const tb_sound *sound)`: Frames in the sound
- `size_t tb_sound_frame_size(const tb_sound *sound)`: Bytes of one frame
- `double tb_sound_duration(const tb_sound *sound)`: How long the sound plays, in seconds
- `bool tb_sound_owns_samples(const tb_sound *sound)`: Whether the sound owns its samples
- `const void *tb_sound_samples(const tb_sound *sound, size_t *length)`: Borrow the sound's interleaved samples
- `void *tb_sound_edit_samples(tb_sound *sound, size_t *length)`: Borrow the sound's interleaved samples
- `float tb_sound_get_sample(const tb_sound *sound, size_t frame, uint32_t channel)`: One sample
- `void tb_sound_set_sample(tb_sound *sound, size_t frame, uint32_t channel, float value)`: Set one sample from a float, rounded and clamped to the format
- `void tb_sound_read_frames(sound, first, count, samples, capacity)`: Read frames as interleaved floats, whatever the sound's format
- `void tb_sound_write_frames(sound, first, count, samples, length)`: Write frames from interleaved floats, rounded and clamped to the format
- `float tb_sound_peak(const tb_sound *sound)`: The largest magnitude of any sample
- `size_t tb_sound_loop_count(const tb_sound *sound)`: The number of loops the sound keeps
- `void tb_sound_get_loop(const tb_sound *sound, size_t index, tb_sound_loop *loop)`: One of the sound's loops
- `tb_sound_result tb_sound_add_loop(tb_sound *sound, const tb_sound_loop *loop)`: Add a loop after those the sound has
- `void tb_sound_clear_loops(tb_sound *sound)`: Remove every loop
- `tb_sound_result tb_sound_convert_format(tb_sound *sound, tb_sound_format format)`: Store the samples in another format
- `tb_sound_result tb_sound_convert_channels(sound, channels, channel_mask)`: Give the sound another number of channels
- `tb_sound_result tb_sound_resample(tb_sound *sound, uint32_t sample_rate)`: Play the sound at another rate, keeping its pitch and its length in time, through a filter that lets nothing...
- `void tb_sound_apply_gain(tb_sound *sound, float gain)`: Multiply every sample by a gain, clamping the integer formats
- `void tb_sound_fade(tb_sound *sound, size_t first, size_t count, float from_gain, float to_gain)`: Multiply a range of frames by a gain that moves in a straight line from `from_gain`, at the first frame
- `float tb_sound_normalize(tb_sound *sound, float peak)`: Scale every sample so the largest magnitude is `peak`
- `void tb_sound_reverse(tb_sound *sound)`: Play the frames backwards
- `void tb_sound_trim(tb_sound *sound, size_t first, size_t count)`: Keep only a range of frames
- `tb_sound_result tb_sound_append(tb_sound *sound, const tb_sound *other)`: Add a copy of another sound's frames after the sound's own
- `size_t tb_sound_format_size(tb_sound_format format)`: Bytes of one sample of a format
- `uint32_t tb_sound_default_channel_mask(uint32_t channels)`: The channel mask players assume for a count of channels with none
- `const char *tb_sound_result_name(tb_sound_result result)`: A short name of a result, such as "too large"

### `badger/wav.h`

WAV files (`.wav`): read into sounds (badger/sound.h), whole or a block of frames at a time, and written from them.

- `tb_wav_result tb_wav_read(bytes, length, allocator, sound, error)`: Read a WAV file from memory into a sound that owns its samples
- `tb_wav_result tb_wav_read_stream(stream, allocator, sound, error)`: Read a WAV file from a stream, from its position, into a sound
- `tb_wav_result tb_wav_load_file(vfs, path, allocator, sound, error)`: tb_wav_read_stream() of a file read through a VFS
- `tb_wav_result tb_wav_write(const tb_sound *sound, tb_stream *stream, tb_wav_error *error)`: Write a sound as a WAV file, at a stream's position
- `tb_wav_result tb_wav_reader_open(stream, allocator, reader, error)`: Read a WAV file's header from a stream, ready to decode its frames
- `void tb_wav_reader_info(const tb_wav_reader *reader, tb_wav_info *info)`: What the reader found
- `size_t tb_wav_reader_position(const tb_wav_reader *reader)`: The frame the next read decodes first
- `tb_wav_result tb_wav_reader_read(reader, samples, length, frames, error)`: Decode the next frames, in the format of the info's spec
- `tb_wav_result tb_wav_reader_seek(tb_wav_reader *reader, size_t frame, tb_wav_error *error)`: Move to a frame, such as a loop's start
- `void tb_wav_reader_close(tb_wav_reader *reader)`: Close a reader
- `tb_wav_result tb_wav_writer_open(stream, spec, allocator, writer, error)`: Begin a WAV file whose length is not known yet, at a stream's position
- `tb_wav_result tb_wav_writer_write(writer, samples, frames, error)`: Write the next frames, in the format of the spec
- `tb_wav_result tb_wav_writer_write_floats(writer, samples, frames, error)`: Write the next frames from floats
- `uint64_t tb_wav_writer_frame_count(const tb_wav_writer *writer)`: How many frames are written
- `tb_wav_result tb_wav_writer_finish(tb_wav_writer *writer, tb_wav_error *error)`: Say how long the file is
- `void tb_wav_writer_close(tb_wav_writer *writer)`: Release a writer, finished or not
- `const char *tb_wav_result_name(tb_wav_result result)`: A short name of a result, such as "malformed"

### `badger/audio_device.h`

Audio output devices: the speakers and headphones a game plays through, listed, opened, and fed samples by a function the device calls on its own thread.

- `tb_audio_device_result tb_audio_system_open(system, error)`: Connect to the platform's audio
- `void tb_audio_system_close(tb_audio_system *system)`: Close an audio system
- `void tb_audio_system_get_info(const tb_audio_system *system, tb_audio_system_info *info)`: What the system's backend is and can do
- `size_t tb_audio_system_list_devices(system, devices, capacity)`: List the output devices
- `tb_audio_device_result tb_audio_device_open(system, desc, device, error)`: Open an output device for playback, stopped
- `void tb_audio_device_close(tb_audio_device *device)`: Stop a device and close it
- `void tb_audio_device_start(tb_audio_device *device)`: Start calling the render function
- `void tb_audio_device_stop(tb_audio_device *device)`: Stop calling the render function
- `void tb_audio_device_get_format(const tb_audio_device *device, tb_audio_format *format)`: The rate and channels the device is fed
- `void tb_audio_device_get_latency(tb_audio_device *device, tb_audio_device_latency *latency)`: How far ahead of the speakers its samples are, now
- `bool tb_audio_device_next_event(tb_audio_device *device, tb_audio_device_event *event)`: Take the next thing that happened to the device
- `const char *tb_audio_device_result_name(tb_audio_device_result result)`: Name a result

## Music

Scores in MusicXML.

### `badger/musicxml.h`

MusicXML 4.0: scores read from files, strictly, and what is wrong with one that is not what the format allows.

- `tb_musicxml_result tb_musicxml_validate(document, allocator, error)`: Hold a document to the schema of MusicXML 4.0
- `tb_musicxml_result tb_musicxml_read(bytes, length, options, arena, score, error)`: Read a score from a file's bytes
- `const tb_xml_document *tb_musicxml_document(const tb_musicxml_score *score)`: The XML a score was read from
- `const tb_musicxml_info *tb_musicxml_info_of(const tb_musicxml_score *score)`: What a score says of itself
- `size_t tb_musicxml_part_count(const tb_musicxml_score *score)`: How many parts a score lists
- `void tb_musicxml_part_at(const tb_musicxml_score *score, size_t index, tb_musicxml_part *part)`: A part by position, in the order of the part list
- `const tb_musicxml_group *tb_musicxml_groups(const tb_musicxml_score *score, size_t *count)`: The groups of the parts of a score, in the order they begin
- `bool tb_musicxml_find_part(const tb_musicxml_score *score, tb_text id, size_t *index)`: Find a part by its ID
- `size_t tb_musicxml_measure_count(const tb_musicxml_score *score)`: How many measures a score has
- `void tb_musicxml_measure_at(score, part, index, measure)`: A measure of a part, found at once whatever its position
- `const tb_musicxml_note *tb_musicxml_notes(score, part, count)`: All the notes and rests of a part, in the order of time
- `bool tb_musicxml_is_for(tb_text times, uint32_t time)`: Whether what is for some times through the music only is for one of them
- `size_t tb_musicxml_find_note(const tb_musicxml_score *score, size_t part, tb_fraction time)`: Find the first note of a part that begins at a time or after it, by binary search
- `bool tb_musicxml_find_measure(const tb_musicxml_score *score, tb_fraction time, size_t *index)`: Find the measure a time is in, by binary search
- `bool tb_musicxml_written_length(tb_musicxml_note_type type, uint32_t dots, tb_fraction *length)`: How long a written note is, before a tuplet changes it
- `bool tb_musicxml_tied_length(score, part, note, length)`: How long a note sounds with all the notes it is tied to after it
- `const tb_musicxml_instrument *tb_musicxml_instruments(score, part, count)`: The instruments of a part, in the order of the file
- `const tb_musicxml_span *tb_musicxml_slurs(score, part, count)`: The slurs of a part, in the order they begin
- `const tb_musicxml_span *tb_musicxml_tuplets(score, part, count)`: The tuplets drawn in a part, in the order they begin
- `const tb_musicxml_sign *tb_musicxml_signs(score, part, count)`: The signs of a part, in the order of its notes
- `const tb_musicxml_lyric *tb_musicxml_lyrics(score, part, count)`: The lyrics of a part, in the order of its notes
- `const tb_musicxml_key *tb_musicxml_keys(score, part, count)`: The key signatures of a part, in the order of time
- `const tb_musicxml_time *tb_musicxml_times(score, part, count)`: The time signatures of a part, in the order of time
- `const tb_musicxml_clef *tb_musicxml_clefs(score, part, count)`: The clefs of a part, in the order of time, without those drawn in addition to another
- `const tb_musicxml_transposition *tb_musicxml_transpositions(score, part, count)`: The transpositions of a part, in the order of time
- `const tb_musicxml_key *tb_musicxml_key_at(score, part, staff, time)`: The key signature that holds on a staff at a time
- `tb_fraction tb_musicxml_alter_in_force(const tb_musicxml_score *score, size_t part, size_t note)`: Find how a note would be read if no accidental were printed at it
- `const tb_musicxml_time *tb_musicxml_time_at(score, part, staff, time)`: The time signature that holds on a staff at a time
- `const tb_musicxml_clef *tb_musicxml_clef_at(score, part, staff, time)`: The clef that holds on a staff at a time
- `const tb_musicxml_transposition *tb_musicxml_transposition_at(score, part, staff, time)`: The transposition that holds on a staff at a time
- `bool tb_musicxml_concert_pitch(note, transposition, pitch)`: Spell the pitch that a note sounds as
- `const tb_musicxml_chord *tb_musicxml_chords(score, part, count)`: The chord symbols of a part, in the order of time
- `const tb_musicxml_chord *tb_musicxml_chord_at(score, part, time)`: The chord symbol that holds at a time, found by halves
- `const char *tb_musicxml_chord_kind_name(tb_musicxml_chord_kind kind)`: Name a kind of chord as the format does
- `bool tb_musicxml_concert_letter(step, alter, transposition, pitch)`: Spell a letter that a transposed part writes
- `const tb_musicxml_mark *tb_musicxml_marks(score, part, count)`: The marks of a part, in the order of time
- `const char *tb_musicxml_mark_kind_name(tb_musicxml_mark_kind kind)`: Name a kind of mark
- `tb_musicxml_result tb_musicxml_unfold(score, allocator, arena, order, error)`: Follow a score's repeats, endings and jumps
- `const tb_musicxml_passage *tb_musicxml_passage_at(order, played, written)`: Find what is played at a time, by halves
- `tb_musicxml_result tb_musicxml_play(score, playing, allocator, arena, playback, error)`: Work out what sounds when a score is played
- `double tb_musicxml_seconds_at(const tb_musicxml_playback *playback, tb_fraction played)`: When something is played, in seconds, by its tempos
- `double tb_musicxml_played_at(const tb_musicxml_playback *playback, double seconds)`: How far the playing is at a time
- `size_t tb_musicxml_find_event(const tb_musicxml_playback *playback, double seconds)`: Find the first event that is struck at a time or after it, by halves
- `const char *tb_musicxml_result_name(tb_musicxml_result result)`: Name a result
- `const char *tb_musicxml_fault_name(tb_musicxml_fault fault)`: Name a fault

## Files and data

Files, paths, streams, archives, JSON, XML and the data model.

### `badger/vfs.h`

The virtual file system: one namespace of game files, made of mounted directories, archive files, and archives embedded in the executable, through which the engine opens every asset.

- `tb_vfs *tb_vfs_create(const tb_allocator *allocator)`: Create an empty VFS
- `void tb_vfs_destroy(tb_vfs *vfs)`: Destroy a VFS and release every mount
- `tb_vfs_result tb_vfs_mount(vfs, point, point_length, source, priority)`: Mount a source of one's own
- `tb_vfs_result tb_vfs_mount_directory(vfs, point, point_length, directory, priority)`: Mount a directory on disk, read live
- `tb_vfs_result tb_vfs_mount_archive_file(vfs, point, point_length, path, key, priority)`: Mount an archive file
- `tb_vfs_result tb_vfs_mount_archive_memory(vfs, point, point_length, bytes, length, key, priority)`: Mount an archive held in memory, such as one embedded in the executable
- `tb_vfs_result tb_vfs_mount_carried(vfs, point, point_length, archive, priority, problem, capacity)`: Mount the files that belong to a program, wherever its build put them
- `tb_vfs_result tb_vfs_open(vfs, name, length, allocator, stream)`: Open a file for reading, from the mount of highest priority that has it
- `tb_vfs_result tb_vfs_query(tb_vfs *vfs, const char *name, size_t length, tb_vfs_info *info)`: Tell whether a name exists
- `tb_vfs_result tb_vfs_list(vfs, directory, length, function, context)`: List a directory
- `const char *tb_vfs_result_name(tb_vfs_result result)`: A short name of a result, such as "not found"

### `badger/fs.h`

Allocator-aware whole-file helpers over the native file interface.

- `tb_fs_result tb_fs_read_file(path, allocator, maximum, output)`: Read until EOF, bounded by a caller's resource limit
- `tb_fs_result tb_fs_read_changed_file(path, allocator, maximum, options, output)`: Read a file that has just changed, trying again for a moment while it is out of reach
- `void tb_fs_buffer_free(tb_fs_buffer *buffer)`: Release and zero an owned buffer
- `tb_fs_result tb_fs_write_file(tb_path_view path, const void *bytes, size_t length)`: Create/truncate and write a complete binary file, then flush and close
- `tb_fs_result tb_fs_write_file_cached(tb_path_view path, const void *bytes, size_t length)`: Write a file as tb_fs_write_file() does, but leave the bytes in the system's cache
- `tb_fs_result tb_fs_replace_file(tb_path_view path, const void *bytes, size_t length)`: Replace a file after a complete write, flush
- `tb_fs_result tb_fs_replace_file_cached(tb_path_view path, const void *bytes, size_t length)`: Replace a file as tb_fs_replace_file() does, but leave the new bytes in the system's cache
- `tb_fs_result tb_fs_make_directories(tb_path_view path)`: Create missing directories, accepting directories already present
- `const char *tb_fs_result_name(tb_fs_result result)`: Name a result

### `badger/file.h`

Native synchronous binary files and directories.

- `tb_fs_result tb_file_open(tb_path_view path, unsigned flags, tb_file *file)`: Open a regular file
- `tb_fs_result tb_file_read(tb_file *file, void *bytes, size_t capacity, size_t *transferred)`: Read up to capacity bytes
- `tb_fs_result tb_file_write(tb_file *file, const void *bytes, size_t length, size_t *transferred)`: Write up to length bytes
- `tb_fs_result tb_file_read_at(file, offset, bytes, capacity, transferred)`: Read up to capacity bytes starting at an offset, without using the cursor
- `tb_fs_result tb_file_write_at(file, offset, bytes, length, transferred)`: Write up to length bytes starting at an offset, without using the cursor
- `tb_fs_result tb_file_seek(file, offset, origin, position)`: Seek a regular file
- `tb_fs_result tb_file_tell(tb_file *file, uint64_t *position)`: Read the cursor
- `tb_fs_result tb_file_size(tb_file *file, uint64_t *size)`: Query byte size without changing the cursor
- `tb_fs_result tb_file_flush(tb_file *file)`: Flush file data and metadata to the OS storage contract
- `tb_fs_result tb_file_try_lock(tb_file *file)`: Lock a file against every other handle that locks it, in this process or another, without waiting
- `tb_fs_result tb_file_close(tb_file *file)`: Close and zero a handle even when close reports an error
- `tb_fs_result tb_fs_query(tb_path_view path, tb_fs_info *info)`: Query a path without following its final symlink/reparse point
- `tb_fs_result tb_fs_make_directory(tb_path_view path)`: Create one directory
- `tb_fs_result tb_fs_remove(tb_path_view path)`: Remove one file/link
- `tb_fs_result tb_fs_rename(tb_path_view source, tb_path_view destination)`: Atomically rename within one filesystem, replacing an existing file
- `tb_fs_result tb_fs_set_read_only(tb_path_view path, bool read_only)`: Make a regular file read-only
- `tb_fs_result tb_directory_open(tb_path_view path, tb_directory *directory)`: Begin directory enumeration
- `tb_fs_result tb_directory_next(directory, name, capacity, required)`: Read the next name, excluding dot and dot-dot
- `tb_fs_result tb_directory_close(tb_directory *directory)`: Close and zero an iterator
- `tb_fs_result tb_fs_get_location(location, destination, capacity, required)`: Get an absolute UTF-8 base path without creating it
- `tb_fs_result tb_fs_temp_file(tb_path_view directory, char *path, size_t capacity, tb_file *file)`: Create a unique empty file in a supplied existing directory
- `tb_fs_result tb_fs_temp_directory(tb_path_view directory, char *path, size_t capacity)`: Create a unique empty directory, removed explicitly by its owner
- `tb_path_style tb_fs_native_style(void)`: Return this adapter's native path syntax

### `badger/path.h`

Pure UTF-8 path operations with explicit Windows or POSIX rules.

- `tb_path_view tb_path_from_string(const char *string)`: The view of a terminated string
- `tb_path_result tb_path_parse(tb_path_style style, tb_path_view input, tb_path_parts *parts)`: Split a path without allocating or normalizing it
- `tb_path_result tb_path_normalize(style, input, destination, capacity, required)`: Normalize separators and ordinary dot components
- `char *tb_path_normalize_new(allocator, style, input, result)`: Owned form of tb_path_normalize
- `tb_path_result tb_path_join(style, first, second, destination, capacity, required)`: Join and normalize
- `char *tb_path_join_new(allocator, style, first, second, result)`: Owned form of tb_path_join
- `tb_path_result tb_path_rooted_join(style, first, second, destination, capacity, required)`: Join a relative name below an absolute root
- `char *tb_path_rooted_join_new(allocator, style, first, second, result)`: Owned form of tb_path_rooted_join
- `tb_path_result tb_path_relative(style, first, second, destination, capacity, required)`: Make the second absolute path relative to the first absolute directory
- `char *tb_path_relative_new(allocator, style, first, second, result)`: Owned form of tb_path_relative
- `tb_path_result tb_path_replace_extension(style, first, second, destination, capacity, required)`: Replace the final extension with the second view
- `char *tb_path_replace_extension_new(allocator, style, first, second, result)`: Owned form of tb_path_replace_extension
- `tb_path_result tb_path_parent(style, input, destination, capacity, required)`: Return the lexical parent of a normalized path
- `char *tb_path_parent_new(allocator, style, input, result)`: Owned form of tb_path_parent
- `tb_path_result tb_path_to_native(style, input, destination, capacity, required)`: Normalize and replace separators with backslashes for Windows
- `char *tb_path_to_native_new(allocator, style, input, result)`: Owned form of tb_path_to_native
- `const char *tb_path_result_name(tb_path_result result)`: Name a result

### `badger/stream.h`

One interface for a source or a sink of bytes, whatever holds them.

- `tb_stream_result tb_stream_read(stream, bytes, capacity, transferred)`: Read up to `capacity` bytes
- `tb_stream_result tb_stream_write(stream, bytes, length, transferred)`: Write up to `length` bytes
- `tb_stream_result tb_stream_seek(stream, offset, origin, position)`: Move the position
- `tb_stream_result tb_stream_tell(tb_stream *stream, uint64_t *position)`: Report the position
- `tb_stream_result tb_stream_size(tb_stream *stream, uint64_t *size)`: Report the size in bytes
- `tb_stream_result tb_stream_read_at(stream, offset, bytes, capacity, transferred)`: Read up to `capacity` bytes at `offset`, without moving the position
- `tb_stream_result tb_stream_flush(tb_stream *stream)`: Pass written bytes on to where they are kept
- `tb_stream_result tb_stream_close(tb_stream *stream)`: Close a stream and release its state, then zero it
- `tb_stream_result tb_stream_read_exact(tb_stream *stream, void *bytes, size_t length)`: Read exactly `length` bytes, through as many reads as it takes
- `tb_stream_result tb_stream_read_exact_at(stream, offset, bytes, length)`: Read exactly `length` bytes at `offset`, without moving the position
- `tb_stream_result tb_stream_write_all(tb_stream *stream, const void *bytes, size_t length)`: Write all `length` bytes, through as many writes as it takes
- `tb_stream_result tb_stream_copy(source, destination, buffer, capacity, limit, copied)`: Copy from one stream to another until the source ends, through a buffer of the caller's
- `tb_stream_result tb_stream_copy_with(source, destination, options, outcome)`: Copy from one stream to another until the source ends
- `const char *tb_stream_result_name(tb_stream_result result)`: Name a result
- `void tb_stream_open_memory(bytes, length, allocator, stream)`: Open a stream that reads borrowed bytes
- `bool tb_stream_try_open_memory(bytes, length, allocator, stream)`: Open a stream that reads borrowed bytes
- `void tb_stream_open_buffer(const tb_allocator *allocator, tb_stream *stream)`: Open a stream that writes into memory it owns, growing as it goes
- `const unsigned char *tb_stream_buffer_bytes(const tb_stream *stream, size_t *length)`: Borrow the bytes of a stream from tb_stream_open_buffer()
- `tb_fs_result tb_stream_open_file(path, flags, allocator, stream)`: Open a file as a stream that owns its handle
- `tb_stream_result tb_stream_open_range(parent, offset, length, allocator, stream)`: Open a stream over a window of another
- `void tb_stream_open_standard(tb_stream_standard which, tb_stream *stream)`: Open one of the process's standard streams as a stream
- `bool tb_stream_standard_is_terminal(tb_stream_standard which)`: Whether a standard stream is an interactive terminal

### `badger/watcher.h`

A watched directory whose changes have settled: one change for a burst of events about one path.

- `tb_watch_result tb_watcher_open(directory, options, watcher)`: Start watching a directory for settled changes
- `void tb_watcher_close(tb_watcher *watcher)`: Stop watching
- `tb_watch_result tb_watcher_next(watcher, nanoseconds, change)`: Take the next settled change, waiting up to a time for one
- `size_t tb_watcher_pending_count(const tb_watcher *watcher)`: How many paths wait for their quiet period
- `bool tb_watcher_is_pending(const tb_watcher *watcher, const char *path)`: Whether a path has changed and has not settled yet
- `const char *tb_watcher_change_kind_name(tb_watcher_change_kind kind)`: Name a kind of change

### `badger/watch.h`

Directory watching: what changed beneath a directory, as events.

- `tb_watch_result tb_watch_open(directory, options, watch)`: Start watching a directory
- `void tb_watch_close(tb_watch *watch)`: Stop watching
- `tb_watch_result tb_watch_next(tb_watch *watch, uint64_t nanoseconds, tb_watch_event *event)`: Take the next event, waiting up to a time for one
- `const char *tb_watch_result_name(tb_watch_result result)`: Name a result
- `const char *tb_watch_event_kind_name(tb_watch_event_kind kind)`: Name a kind of event

### `badger/json.h`

JSON (RFC 8259): a reader that reports values as it parses, a document tree built from it in an arena, and a writer.

- `tb_json_reader *tb_json_reader_create(text, length, options, allocator)`: Create a reader of a text
- `void tb_json_reader_destroy(tb_json_reader *reader)`: Release a reader
- `tb_json_result tb_json_reader_next(tb_json_reader *reader, tb_json_token *token)`: Read the next event
- `void tb_json_reader_error(const tb_json_reader *reader, tb_json_error *error)`: Where and why the reader failed
- `size_t tb_json_unescape(const char *text, size_t length, char *output)`: Decode the escapes of a string or a key from the reader
- `bool tb_json_number_int64(const char *text, size_t length, int64_t *value)`: Read a number's text as a signed 64-bit integer, exactly
- `bool tb_json_number_uint64(const char *text, size_t length, uint64_t *value)`: Read a number's text as an unsigned 64-bit integer, exactly
- `bool tb_json_number_double(const char *text, size_t length, double *value)`: Read a number's text as the nearest double
- `tb_json_result tb_json_parse(text, length, options, arena, root, error)`: Parse a whole text into a document
- `tb_json_type tb_json_type_of(const tb_json_value *value)`: What a value is
- `size_t tb_json_offset_of(const tb_json_value *value)`: Where a value begins in the text it was parsed from
- `bool tb_json_as_bool(const tb_json_value *value, bool *out)`: A boolean's value
- `bool tb_json_as_int64(const tb_json_value *value, int64_t *out)`: A number as a signed 64-bit integer, exactly
- `bool tb_json_as_uint64(const tb_json_value *value, uint64_t *out)`: A number as an unsigned 64-bit integer, exactly
- `bool tb_json_as_double(const tb_json_value *value, double *out)`: A number as the nearest double
- `const char *tb_json_as_text(const tb_json_value *value, size_t *length)`: A number's text as written
- `size_t tb_json_count(const tb_json_value *value)`: Values in an array
- `const tb_json_value *tb_json_at(const tb_json_value *value, size_t index)`: A value of an array, by position
- `const tb_json_value *tb_json_member_at(value, index, key, key_length)`: A member of an object, by position in the text
- `const tb_json_value *tb_json_find(value, key, key_length)`: Find an object's member by key, in time logarithmic in its members
- `tb_json_writer *tb_json_writer_create(sink, style, allocator)`: Create a writer of one document
- `void tb_json_writer_destroy(tb_json_writer *writer)`: Release a writer, without writing what it holds
- `tb_json_result tb_json_write_null(tb_json_writer *writer)`: Write `null`
- `tb_json_result tb_json_write_bool(tb_json_writer *writer, bool value)`: Write `true` or `false`
- `tb_json_result tb_json_write_int64(tb_json_writer *writer, int64_t value)`: Write an integer, exactly
- `tb_json_result tb_json_write_uint64(tb_json_writer *writer, uint64_t value)`: Write an unsigned integer, exactly
- `tb_json_result tb_json_write_double(tb_json_writer *writer, double value)`: Write a double as the shortest text that reads back as the same double
- `tb_json_result tb_json_write_number_text(writer, text, length)`: Write a number's text as it is, after checking it is a JSON number
- `tb_json_result tb_json_write_string(tb_json_writer *writer, const char *text, size_t length)`: Write a string, escaping what JSON requires
- `tb_json_result tb_json_write_key(tb_json_writer *writer, const char *text, size_t length)`: Write the key of the next member of an object
- `tb_json_result tb_json_write_begin_array(tb_json_writer *writer)`: Begin an array
- `tb_json_result tb_json_write_end_array(tb_json_writer *writer)`: End the innermost array
- `tb_json_result tb_json_write_begin_object(tb_json_writer *writer)`: Begin an object
- `tb_json_result tb_json_write_end_object(tb_json_writer *writer)`: End the innermost object
- `tb_json_result tb_json_write_value(tb_json_writer *writer, const tb_json_value *value)`: Write a value of a document
- `tb_json_result tb_json_writer_finish(tb_json_writer *writer)`: Finish the document and pass the rest of it to the sink
- `const char *tb_json_result_name(tb_json_result result)`: Name a result

### `badger/xml.h`

XML 1.0 (fifth edition): a reader that reports markup as it parses, a document built from it in an arena, and a writer.

- `void tb_xml_locate_in(tb_text text, size_t offset, size_t *line, size_t *column)`: The line and the column of a place in a text
- `bool tb_xml_is_name(tb_text text)`: Whether a text is a name as XML has them
- `bool tb_xml_is_name_token(tb_text text)`: Whether a text is a name token (`NMTOKEN`)
- `tb_xml_result tb_xml_decode(bytes, length, max_length, arena, text, encoding, error)`: Make UTF-8 of a file's bytes
- `tb_xml_result tb_xml_reader_create(text, options, allocator, reader)`: Create a reader of a UTF-8 text
- `void tb_xml_reader_destroy(tb_xml_reader *reader)`: Release a reader
- `tb_xml_result tb_xml_reader_next(tb_xml_reader *reader, tb_xml_token *token)`: Read the next event
- `void tb_xml_reader_error(const tb_xml_reader *reader, tb_xml_error *error)`: Where and why the reader failed
- `size_t tb_xml_unescape(tb_text text, tb_xml_text_kind kind, char *output)`: Decode a text from the reader
- `tb_xml_result tb_xml_parse(bytes, length, options, arena, document, error)`: Parse a whole file into a document
- `tb_xml_node tb_xml_root(const tb_xml_document *document)`: The root element
- `size_t tb_xml_node_count(const tb_xml_document *document)`: How many nodes a document has
- `tb_xml_encoding tb_xml_encoding_of(const tb_xml_document *document)`: What encoding the file was in
- `bool tb_xml_doctype_of(const tb_xml_document *document, tb_xml_doctype *doctype)`: The document's DOCTYPE
- `tb_xml_kind tb_xml_kind_of(const tb_xml_document *document, tb_xml_node node)`: What a node is
- `tb_text tb_xml_name(const tb_xml_document *document, tb_xml_node node)`: The name of an element
- `tb_text tb_xml_text(const tb_xml_document *document, tb_xml_node node)`: The text of a node, decoded
- `tb_xml_node tb_xml_parent(const tb_xml_document *document, tb_xml_node node)`: The node that holds a node
- `tb_xml_node tb_xml_first(const tb_xml_document *document, tb_xml_node node)`: The first node in a node
- `tb_xml_node tb_xml_next(const tb_xml_document *document, tb_xml_node node)`: The node after a node, in the same element
- `tb_xml_node tb_xml_child(const tb_xml_document *document, tb_xml_node node, tb_text name)`: The first element of a name in a node
- `tb_xml_node tb_xml_next_named(const tb_xml_document *document, tb_xml_node node, tb_text name)`: The next element of a name after a node, in the same element
- `size_t tb_xml_attribute_count(const tb_xml_document *document, tb_xml_node node)`: How many attributes a node has
- `void tb_xml_attribute_at(document, node, index, name, value)`: An attribute by position, in the order written
- `bool tb_xml_find_attribute(document, node, name, value)`: Find an attribute by name
- `size_t tb_xml_locate(document, node, line, column)`: Where a node begins in the text
- `tb_xml_result tb_xml_writer_create(sink, style, allocator, writer)`: Create a writer of one document, in UTF-8
- `void tb_xml_writer_destroy(tb_xml_writer *writer)`: Release a writer, without writing what it holds
- `tb_xml_result tb_xml_write_declaration(tb_xml_writer *writer)`: Write `<?xml version="1.0" encoding="UTF-8"?>`
- `tb_xml_result tb_xml_write_doctype(tb_xml_writer *writer, const tb_xml_doctype *doctype)`: Write a DOCTYPE
- `tb_xml_result tb_xml_write_begin(tb_xml_writer *writer, tb_text name)`: Begin an element
- `tb_xml_result tb_xml_write_attribute(tb_xml_writer *writer, tb_text name, tb_text value)`: Write an attribute of the element just begun, before anything that it holds
- `tb_xml_result tb_xml_write_text(tb_xml_writer *writer, tb_text text)`: Write text inside the innermost element, escaped
- `tb_xml_result tb_xml_write_end(tb_xml_writer *writer)`: End the innermost element
- `tb_xml_result tb_xml_write_element(tb_xml_writer *writer, tb_text name, tb_text text)`: Write a whole element that holds only text
- `tb_xml_result tb_xml_write_comment(tb_xml_writer *writer, tb_text text)`: Write a comment
- `tb_xml_result tb_xml_write_instruction(tb_xml_writer *writer, tb_text target, tb_text text)`: Write a processing instruction
- `tb_xml_result tb_xml_write_node(writer, document, node)`: Write a node of a document
- `tb_xml_result tb_xml_write_document(tb_xml_writer *writer, const tb_xml_document *document)`: Write a whole document
- `tb_xml_result tb_xml_writer_finish(tb_xml_writer *writer)`: Finish the document
- `const char *tb_xml_result_name(tb_xml_result result)`: Name a result

### `badger/data.h`

The data model's files: a registry of typed records, and documents read, checked, migrated and written by it.

- `tb_data_registry *tb_data_registry_create(const tb_allocator *allocator)`: Create an empty registry
- `void tb_data_registry_destroy(tb_data_registry *registry)`: Release a registry, its types and formats
- `tb_data_result tb_data_register_engine(tb_data_registry *registry)`: Register the engine's formats, `badger-project` and `badger-scene`, their struct types
- `tb_data_result tb_data_define_type(registry, info, type)`: Register a type, without fields
- `tb_data_result tb_data_add_field(tb_data_type *type, const tb_data_field_info *info)`: Add a field to a type, after the fields it has
- `tb_data_result tb_data_remove_type(tb_data_registry *registry, const char *name)`: Remove a type
- `tb_data_result tb_data_define_format(registry, info)`: Register a format
- `tb_data_result tb_data_remove_format(tb_data_registry *registry, const char *name)`: Remove a format and its migrations
- `tb_data_result tb_data_add_migration(registry, format, from, function, context)`: Register the migration of a format from one version to the next
- `const tb_data_type *tb_data_find_type(const tb_data_registry *registry, const char *name)`: A type by name
- `size_t tb_data_type_count(const tb_data_registry *registry)`: Types registered
- `const tb_data_type *tb_data_type_at(const tb_data_registry *registry, size_t index)`: A type by position, in the order of names
- `void tb_data_type_describe(const tb_data_type *type, tb_data_type_info *info)`: What a type is
- `size_t tb_data_field_count(const tb_data_type *type)`: Fields of a type
- `void tb_data_field_describe(const tb_data_type *type, size_t index, tb_data_field_info *info)`: A field of a type, in the order they were added
- `tb_data_diagnostics *tb_data_diagnostics_create(void)`: Create an empty list
- `void tb_data_diagnostics_destroy(tb_data_diagnostics *diagnostics)`: Release a list
- `void tb_data_diagnostics_clear(tb_data_diagnostics *diagnostics)`: Empty a list
- `size_t tb_data_diagnostics_count(const tb_data_diagnostics *diagnostics)`: Diagnostics in a list
- `size_t tb_data_diagnostics_errors(const tb_data_diagnostics *diagnostics)`: Errors in a list
- `size_t tb_data_diagnostics_warnings(const tb_data_diagnostics *diagnostics)`: Warnings in a list
- `void tb_data_diagnostics_at(diagnostics, index, diagnostic)`: A diagnostic by position
- `void tb_data_diagnostics_add(diagnostics, severity, file_name, reason, detail)`: Add a diagnostic of a file as a whole, such as one that cannot be read
- `void tb_data_diagnostics_add_at(diagnostics, severity, node, reason, detail)`: Add a diagnostic at a value of a document
- `tb_data_result tb_data_load(registry, text, length, options, document, diagnostics)`: Load a file from its text
- `tb_data_result tb_data_load_file(registry, vfs, path, options, document, diagnostics)`: tb_data_load() of a file read through a VFS
- `tb_data_result tb_data_document_create(registry, format, document)`: A new document of a format, every value its default
- `void tb_data_document_destroy(tb_data_document *document)`: Release a document
- `tb_data_result tb_data_check_document(document, options, diagnostics)`: Check a document again
- `tb_data_result tb_data_save(const tb_data_document *document, tb_stream *sink)`: Write a document as its file, deterministically
- `const char *tb_data_document_format(const tb_data_document *document)`: The format of a document
- `int64_t tb_data_document_file_version(const tb_data_document *document)`: The version a document's file was written in, before any migration
- `tb_data_node *tb_data_root(tb_data_document *document)`: The root object, without `format` and `version`
- `tb_data_result tb_data_write_schema(registry, format, sink)`: Write the JSON Schema (2020-12) of a format
- `tb_data_shape tb_data_node_shape(const tb_data_node *node)`: What a node holds
- `bool tb_data_node_field(const tb_data_node *node, tb_data_field_info *info)`: The field a node is the value of, once checked
- `const tb_data_type *tb_data_node_type(const tb_data_node *node)`: The struct or component type of an object node, once checked
- `bool tb_data_node_defaulted(const tb_data_node *node)`: Whether the file left a node out
- `size_t tb_data_node_path(const tb_data_node *node, char *buffer, size_t capacity)`: The JSON path of a node, `$.actors.ship.components["light#rim"]`
- `bool tb_data_bool(const tb_data_node *node)`: A boolean, or false for any other shape
- `int64_t tb_data_int(const tb_data_node *node)`: A number as an integer
- `double tb_data_float(const tb_data_node *node)`: A number as a double
- `const char *tb_data_string(const tb_data_node *node, size_t *length)`: A string, with a NUL after it
- `bool tb_data_floats(const tb_data_node *node, double *values, size_t count)`: The numbers of an array
- `size_t tb_data_count(const tb_data_node *node)`: Values in an array
- `tb_data_node *tb_data_at(const tb_data_node *node, size_t index)`: A value of an array
- `const char *tb_data_key_at(const tb_data_node *node, size_t index)`: The key of an object's member, by position
- `tb_data_node *tb_data_get(const tb_data_node *node, const char *key)`: An object's member by key
- `tb_data_node *tb_data_find(tb_data_node *node, const char *path)`: A node at a path of keys and indexes from another, separated by `.`
- `void tb_data_set_null(tb_data_node *node)`: Make a node null
- `void tb_data_set_bool(tb_data_node *node, bool value)`: Make a node a boolean
- `void tb_data_set_int(tb_data_node *node, int64_t value)`: Make a node an integer
- `void tb_data_set_float(tb_data_node *node, double value)`: Make a node a double
- `void tb_data_set_string(tb_data_node *node, const char *text, size_t length)`: Make a node a string
- `void tb_data_set_floats(tb_data_node *node, const double *values, size_t count)`: Make a node an array of numbers
- `void tb_data_set_array(tb_data_node *node)`: Make a node an empty array
- `void tb_data_set_object(tb_data_node *node)`: Make a node an empty object
- `tb_data_node *tb_data_append(tb_data_node *node)`: Add a null value to the end of an array
- `tb_data_node *tb_data_put(tb_data_node *node, const char *key)`: An object's member by key, added as null at the end when it has none
- `void tb_data_remove_at(tb_data_node *node, size_t index)`: Remove an object's member
- `bool tb_data_remove(tb_data_node *node, const char *key)`: Remove an object's member by key
- `bool tb_data_rename(tb_data_node *node, const char *from, const char *to)`: Rename an object's member, keeping its place and value
- `void tb_data_move(tb_data_node *from, tb_data_node *to)`: Move a value to another place
- `void tb_data_set_copy(tb_data_node *node, const tb_data_node *source)`: Make a node a copy of another
- `void tb_data_check_error(check, node, reason, detail)`: Report an error at a node
- `void tb_data_check_warning(check, node, reason, detail)`: Report a warning at a node
- `void tb_data_check_as(tb_data_check *check, tb_data_node *object, const tb_data_type *type)`: Check an object against a type
- `const tb_data_registry *tb_data_check_registry(const tb_data_check *check)`: The registry of a check
- `tb_data_stage tb_data_check_stage(const tb_data_check *check)`: The stage a check is for
- `bool tb_data_member_get(member, object, index, value)`: Read one element of a member out of a structure
- `bool tb_data_member_set(member, object, index, value)`: Write one element of a member into a structure
- `const char *tb_data_member_check(const tb_data_member *member, const tb_data_value *value)`: Whether a member takes a value
- `void tb_data_member_keep(const tb_data_member *member, tb_data_value *value)`: Bring a value's numbers within a member's range
- `tb_data_result tb_data_struct_defaults(members, count, object, error)`: Set every member of a structure to its default
- `bool tb_data_struct_equal(members, count, left, right)`: Whether two structures hold the same in every member of the table
- `tb_data_result tb_data_struct_check(members, count, object, error)`: Check a structure against its table
- `tb_data_result tb_data_struct_write_json(members, count, object, writer, error)`: Write a structure as one JSON object, a key for each member in the table's order, into a document being...
- `tb_data_result tb_data_struct_read_json(members, count, object, value, error)`: Read a structure from a JSON object of a parsed document
- `tb_data_result tb_data_struct_save(members, count, object, sink, error)`: Write a structure as a JSON file's text, indented
- `tb_data_result tb_data_struct_load(members, count, object, text, length, name, error)`: Read a structure from a JSON file's text
- `tb_data_result tb_data_struct_save_file(path, members, count, object, error)`: Save a structure to a file in one call
- `tb_data_result tb_data_struct_load_file(path, members, count, object, error)`: Load a structure from a file in one call
- `tb_data_result tb_data_add_members(type, members, count)`: Register a table's members as the fields of a type, after the fields it has
- `tb_data_result tb_data_struct_to_node(members, count, object, node, error)`: Fill an object of a document from a structure
- `tb_data_result tb_data_struct_from_node(members, count, object, node, error)`: Read a structure from an object of a document
- `bool tb_data_make_id(char buffer[TB_DATA_ID_LENGTH + 1])`: Make a new random ID for an actor or a scene
- `bool tb_data_is_id(const char *text)`: Whether a text is an ID
- `const char *tb_data_kind_name(tb_data_kind kind)`: The name of a kind
- `const char *tb_data_result_name(tb_data_result result)`: Name a result

### `badger/package.h`

Packages: the engine's own archive of cooked assets, compressed and optionally obfuscated, read at offsets from many threads at once.

- `void tb_package_key_from_password(const char *password, uint8_t key[TB_PACKAGE_KEY_SIZE])`: The key that a password gives
- `bool tb_package_key_from_hex(const char *text, size_t length, uint8_t key[TB_PACKAGE_KEY_SIZE])`: The key that a key file holds
- `tb_package_result tb_package_open(source, key, options, allocator, package)`: Open a package
- `void tb_package_close(tb_package *package)`: Close a package and clear its key
- `size_t tb_package_count(const tb_package *package)`: The number of entries
- `void tb_package_entry_at(const tb_package *package, size_t index, tb_package_entry *entry)`: Describe an entry
- `bool tb_package_find(const tb_package *package, const char *name, size_t length, size_t *index)`: Find an entry by its name, compared byte for byte
- `tb_package_result tb_package_open_entry(package, index, allocator, stream)`: Open a stream of an entry's data, restored and decompressed
- `tb_package_result tb_package_writer_create(sink, key, allocator, writer)`: Create a writer
- `void tb_package_writer_destroy(tb_package_writer *writer)`: Destroy a writer, finished or not
- `tb_package_result tb_package_add(writer, name, name_length, bytes, size, level)`: Add an entry, whole
- `tb_package_result tb_package_writer_finish(tb_package_writer *writer)`: Finish the package
- `const char *tb_package_result_name(tb_package_result result)`: A short name of a result, such as "wrong key"

### `badger/zip.h`

ZIP archives: opened from a stream that reads at offsets, entries found by index or name and read as streams, and written in order to any stream, stored or deflated, with ZIP64 when it is needed.

- `tb_zip_result tb_zip_open(source, options, allocator, archive)`: Open an archive
- `void tb_zip_close(tb_zip_archive *archive)`: Close an archive
- `size_t tb_zip_count(const tb_zip_archive *archive)`: The number of entries
- `void tb_zip_entry_at(const tb_zip_archive *archive, size_t index, tb_zip_entry *entry)`: Describe an entry
- `bool tb_zip_find(const tb_zip_archive *archive, const char *name, size_t length, size_t *index)`: Find an entry by its name
- `tb_zip_result tb_zip_open_entry(archive, index, allocator, stream)`: Open a stream of an entry's data, decompressed
- `tb_zip_writer *tb_zip_writer_create(tb_stream *sink, const tb_allocator *allocator)`: Create a writer of an archive
- `void tb_zip_writer_destroy(tb_zip_writer *writer)`: Destroy a writer, finished or not
- `tb_zip_result tb_zip_write_entry(tb_zip_writer *writer, const tb_zip_entry *entry, int level)`: Begin an entry
- `tb_zip_result tb_zip_write_data(tb_zip_writer *writer, const void *bytes, size_t length)`: Write some of the current file's data
- `tb_zip_result tb_zip_writer_finish(tb_zip_writer *writer)`: Finish the archive
- `const char *tb_zip_result_name(tb_zip_result result)`: A short name of a result, such as "malformed"

### `badger/tar.h`

TAR archives, read and written in order through streams: POSIX ustar and pax, and GNU's long names.

- `tb_tar_reader *tb_tar_reader_create(source, options, allocator)`: Create a reader of an archive
- `void tb_tar_reader_destroy(tb_tar_reader *reader)`: Destroy a reader
- `tb_tar_result tb_tar_reader_next(tb_tar_reader *reader, tb_tar_entry *entry)`: Move to the next entry, skipping whatever of the current entry's data was not read
- `tb_tar_result tb_tar_reader_read(reader, bytes, capacity, transferred)`: Read the current entry's data
- `void tb_tar_reader_open_data(tb_tar_reader *reader, tb_stream *stream)`: Open a stream of the current entry's data
- `uint64_t tb_tar_reader_offset(const tb_tar_reader *reader)`: Where the reader is in the archive
- `tb_tar_writer *tb_tar_writer_create(tb_stream *sink, const tb_allocator *allocator)`: Create a writer of an archive
- `void tb_tar_writer_destroy(tb_tar_writer *writer)`: Destroy a writer, finished or not
- `tb_tar_result tb_tar_write_entry(tb_tar_writer *writer, const tb_tar_entry *entry)`: Begin an entry
- `tb_tar_result tb_tar_write_data(tb_tar_writer *writer, const void *bytes, size_t length)`: Write some of the current file's data
- `tb_tar_result tb_tar_writer_finish(tb_tar_writer *writer)`: Finish the archive
- `const char *tb_tar_result_name(tb_tar_result result)`: A short name of a result, such as "malformed"

### `badger/deflate.h`

DEFLATE compression and decompression (RFC 1951), in zlib (RFC 1950) and gzip (RFC 1952) framing or raw.

- `tb_inflater *tb_inflater_create(tb_deflate_format format, const tb_allocator *allocator)`: Create an inflater for streams of one format
- `tb_inflater *tb_inflater_try_create(tb_deflate_format format, const tb_allocator *allocator)`: Create an inflater as tb_inflater_create() does
- `void tb_inflater_destroy(tb_inflater *inflater)`: Release an inflater
- `void tb_inflater_reset(tb_inflater *inflater)`: Forget the current stream, its progress and any failure
- `tb_deflate_result tb_inflater_run(inflater, input, input_length, input_used, output, output_capacity, output_written)`: Decompress as much as the input and the room for output allow
- `bool tb_inflater_finished(const tb_inflater *inflater)`: Whether the whole stream, its checksum included, has been decoded and every byte of it written out
- `tb_deflate_result tb_inflate(format, input, input_length, output, capacity, written)`: Decompress one whole stream into a buffer, in one call
- `tb_stream_result tb_inflate_open_stream(source, format, allocator, stream)`: Open a stream that decompresses another as it is read
- `tb_deflater *tb_deflater_create(format, level, allocator)`: Create a deflater for streams of one format
- `void tb_deflater_destroy(tb_deflater *deflater)`: Release a deflater
- `void tb_deflater_reset(tb_deflater *deflater)`: Forget the current stream and start a new one, of the same format and level
- `tb_deflate_result tb_deflater_run(deflater, input, input_length, input_used, output, output_capacity, output_written, flush)`: Compress as much as the input and the room for output allow
- `bool tb_deflater_finished(const tb_deflater *deflater)`: Whether the stream has been finished and every byte of it written out
- `size_t tb_deflate_bound(size_t input_length)`: The most bytes tb_deflate() can write for an input of a length, in any format and at any level
- `tb_deflate_result tb_deflate(format, level, input, input_length, output, capacity, written)`: Compress bytes into one whole stream, in one call
- `tb_stream_result tb_deflate_open_stream(sink, format, level, allocator, stream)`: Open a stream that compresses what is written to it into another
- `const char *tb_deflate_result_name(tb_deflate_result result)`: Name a result

### `badger/base64.h`

Base64 (RFC 4648): bytes as text, and text back to bytes.

- `tb_base64_result tb_base64_encoded_size(size_t length, unsigned flags, size_t *size)`: The exact length of the text for `length` bytes
- `size_t tb_base64_decoded_size_bound(size_t text_length)`: The most bytes `text_length` characters can decode to
- `tb_base64_result tb_base64_encode(bytes, length, flags, text, capacity, written)`: Encode bytes as text
- `tb_base64_result tb_base64_decode(text, length, flags, bytes, capacity, written, error_offset)`: Decode text into bytes
- `tb_base64_result tb_base64_encode_alloc(bytes, length, flags, allocator, text, text_length)`: Encode bytes as text in memory of its own
- `tb_base64_result tb_base64_decode_alloc(text, length, flags, allocator, bytes, byte_length, error_offset)`: Decode text into bytes in memory of their own
- `const char *tb_base64_result_name(tb_base64_result result)`: Name a result

### `badger/block_compression.h`

Block compression of images: the formats that graphics hardware samples as they are, at a byte a texel, a quarter of what plain RGBA takes.

- `size_t tb_block_compressed_size(uint32_t width, uint32_t height)`: Bytes an image takes compressed
- `void tb_block_compress(format, pixels, width, height, row_pitch, blocks, size)`: Compress an image
- `bool tb_block_decompress(format, blocks, size, width, height, pixels, row_pitch)`: Read an image back from its blocks

### `badger/checksum.h`

CRC-32 and Adler-32: the checksums of ZIP, gzip, PNG, and zlib.

- `uint32_t tb_crc32(const void *bytes, size_t length)`: The CRC-32 of some bytes
- `uint32_t tb_crc32_update(uint32_t crc, const void *bytes, size_t length)`: Continue a CRC-32 over more bytes
- `uint32_t tb_adler32(const void *bytes, size_t length)`: The Adler-32 of some bytes
- `uint32_t tb_adler32_update(uint32_t adler, const void *bytes, size_t length)`: Continue an Adler-32 over more bytes

### `badger/sha256.h`

SHA-256 (FIPS 180-4) and HMAC-SHA256 (RFC 2104).

- `void tb_sha256_init(tb_sha256_state *hash)`: Start a hash
- `void tb_sha256_update(tb_sha256_state *hash, const void *bytes, size_t length)`: Add bytes to a hash
- `void tb_sha256_final(tb_sha256_state *hash, uint8_t digest[TB_SHA256_SIZE])`: Finish a hash and clear its state
- `void tb_sha256(const void *bytes, size_t length, uint8_t digest[TB_SHA256_SIZE])`: The SHA-256 of some bytes
- `void tb_hmac_sha256_init(tb_hmac_sha256_state *mac, const void *key, size_t key_length)`: Start an HMAC
- `void tb_hmac_sha256_update(tb_hmac_sha256_state *mac, const void *bytes, size_t length)`: Add bytes to an HMAC
- `void tb_hmac_sha256_final(tb_hmac_sha256_state *mac, uint8_t result[TB_SHA256_SIZE])`: Finish an HMAC and clear its state
- `void tb_hmac_sha256(key, key_length, bytes, length, result)`: The HMAC-SHA256 of some bytes under a key

### `badger/chacha20.h`

The ChaCha20 stream cipher (RFC 8439), from any byte of its keystream.

- `void tb_chacha20_block(key, counter, nonce, output)`: One block of keystream
- `void tb_chacha20_xor(key, nonce, offset, input, output, length)`: XOR bytes with the keystream from a byte offset in it
- `tb_stream_result tb_chacha20_open_stream(inner, key, nonce, allocator, stream)`: Open a stream that XORs another stream's bytes with a keystream as they pass, in either direction

## Saved games

Slots that survive a crash, and saves as documents.

### `badger/save.h`

Saved games: named slots written so that a crash, a full disk or a damaged file never costs a player more than the last save, and the documents, autosaves and background writes a game makes of them.

- `tb_save_result tb_save_store_open(const tb_save_store_options *options, tb_save_store **store)`: Open a store
- `void tb_save_store_close(tb_save_store *store)`: Close a store
- `const char *tb_save_store_directory(const tb_save_store *store)`: The directory a store's files are in
- `tb_save_result tb_save_write(store, slot, record, info)`: Write a slot's save, in one step, keeping the save it replaces as the slot's backup
- `tb_save_result tb_save_read(tb_save_store *store, const char *slot, tb_save_data *data)`: Read a slot's save
- `tb_save_result tb_save_read_backup(tb_save_store *store, const char *slot, tb_save_data *data)`: Read a slot's backup, the save before its newest, whatever state the newest is in
- `void tb_save_data_free(tb_save_data *data)`: Release a save that was read
- `tb_save_result tb_save_query(tb_save_store *store, const char *slot, tb_save_info *info)`: A slot's header, without keeping its body
- `size_t tb_save_list(tb_save_store *store, tb_save_info *infos, size_t capacity)`: List the store's slots, the newest first
- `tb_save_result tb_save_delete(tb_save_store *store, const char *slot)`: Remove a slot's save and its backup
- `tb_save_result tb_save_copy(tb_save_store *store, const char *from, const char *to)`: Copy a slot's save to another slot
- `bool tb_save_slot_valid(const char *slot)`: Whether a text is a slot's name
- `const char *tb_save_result_name(tb_save_result result)`: Name a result
- `tb_save_result tb_save_games_open(const tb_save_games_options *options, tb_save_games **games)`: Open a game's saves
- `void tb_save_games_close(tb_save_games *games)`: Finish the writes under way, then close the saves and their store
- `tb_save_store *tb_save_games_store(tb_save_games *games)`: The store beneath
- `tb_save_result tb_save_games_save(games, slot, document, note)`: Save a document in a slot
- `tb_save_result tb_save_games_load(games, slot, document, info, diagnostics)`: Load a slot's save as a document
- `tb_save_result tb_save_games_save_struct(games, slot, members, count, object, note)`: Save a C structure in a slot, in one call
- `tb_save_result tb_save_games_load_struct(games, slot, members, count, object, info, diagnostics)`: Load a slot's save into a C structure, in one call
- `tb_save_result tb_save_games_autosave(games, document, note, info)`: Save a document in the autosave rotation
- `tb_save_result tb_save_games_continue(tb_save_games *games, tb_save_info *info)`: The save a "Continue" button loads
- `tb_save_result tb_save_games_begin_save(games, slot, document, note, ticket)`: Start saving a document
- `bool tb_save_games_poll(tb_save_games *games, tb_save_ticket ticket, tb_save_result *result)`: Whether a write that was begun has finished

## Background work

Jobs, threads, and being told to stop.

### `badger/jobs.h`

The job system: a pool of worker threads, and the jobs they run.

- `tb_jobs *tb_jobs_create(const tb_jobs_options *options)`: Start a pool of worker threads
- `void tb_jobs_destroy(tb_jobs *jobs)`: Finish every job, stop the workers
- `size_t tb_jobs_worker_count(const tb_jobs *jobs)`: How many worker threads a scheduler has
- `tb_job tb_jobs_submit(tb_jobs *jobs, const tb_job_description *description)`: Submit a job, waiting for room when the scheduler is full
- `tb_jobs_result tb_jobs_try_submit(jobs, description, job)`: Submit a job
- `tb_job tb_jobs_run(tb_jobs *jobs, tb_job_function *function, void *argument)`: Submit a foreground job with no dependencies
- `bool tb_jobs_is_finished(tb_jobs *jobs, tb_job job)`: Whether a job has finished
- `void tb_jobs_wait(tb_jobs *jobs, tb_job job)`: Return when a job has finished, running other jobs meanwhile
- `bool tb_jobs_wait_for(tb_jobs *jobs, tb_job job, uint64_t nanoseconds)`: Wait for a job for a limited time, running other jobs meanwhile
- `void tb_jobs_wait_all(tb_jobs *jobs)`: Return when no job is unfinished, running jobs meanwhile
- `bool tb_jobs_wait_all_for(tb_jobs *jobs, uint64_t nanoseconds)`: Wait for a limited time until no job is unfinished, running jobs meanwhile
- `bool tb_jobs_cancel(tb_jobs *jobs, tb_job job)`: Ask a job to stop
- `bool tb_job_is_cancel_requested(void)`: Whether the job that the calling thread is running has been asked to stop
- `void tb_job_report(tb_job_status status, int64_t value)`: Say how the job that the calling thread is running ended
- `void tb_jobs_get_counts(const tb_jobs *jobs, tb_jobs_counts *counts)`: Count the work a scheduler holds
- `const char *tb_jobs_result_name(tb_jobs_result result)`: Name a result
- `const char *tb_job_status_name(tb_job_status status)`: Name a status
- `void tb_jobs_for(jobs, count, grain, function, argument)`: Run the iterations of a loop on every thread

### `badger/cancel.h`

Cancellation tokens: how work that takes long is told to stop, by whoever started it, from any thread.

- `tb_cancel *tb_cancel_create(const tb_cancel_options *options)`: Make a token that is not cancelled
- `void tb_cancel_destroy(tb_cancel *token)`: Release a token
- `bool tb_cancel_request(tb_cancel *token, tb_cancel_reason reason)`: Cancel a token
- `bool tb_cancel_is_cancelled(const tb_cancel *token)`: Whether a token is cancelled
- `tb_cancel_reason tb_cancel_reason_of(const tb_cancel *token)`: Why a token was cancelled
- `bool tb_cancel_wait(tb_cancel *token, uint64_t nanoseconds)`: Wait until a token is cancelled
- `tb_shutdown_result tb_cancel_create_for_shutdown(options, token)`: Make a token that is cancelled
- `const char *tb_cancel_reason_name(tb_cancel_reason reason)`: Name a reason

### `badger/shutdown.h`

Being asked to stop: the interrupt of Ctrl+C, a request to terminate, a terminal that hung up or a console that was closed, and a session that is ending, told to a program that then stops in its own time.

- `tb_shutdown_result tb_shutdown_acquire(void)`: Begin to be told of requests to stop, in place of being ended by them
- `void tb_shutdown_release(void)`: Give the interface up
- `tb_shutdown_reason tb_shutdown_requested(void)`: Whether the program was asked to stop
- `size_t tb_shutdown_request_count(void)`: How many requests have come since the interface was acquired or tb_shutdown_clear() was called
- `tb_shutdown_reason tb_shutdown_wait(uint64_t nanoseconds)`: Wait until the program is asked to stop
- `void tb_shutdown_request(tb_shutdown_reason reason)`: Ask the program itself to stop
- `void tb_shutdown_clear(void)`: Forget every request so far
- `void tb_shutdown_set_limit(size_t requests)`: Say how many requests of the system's are taken before one is given back to it
- `tb_shutdown_result tb_shutdown_listen(tb_shutdown_listener *listener, void *context)`: Have a function called for each request as it is delivered
- `void tb_shutdown_unlisten(tb_shutdown_listener *listener, void *context)`: Stop a function from being called
- `const char *tb_shutdown_reason_name(tb_shutdown_reason reason)`: Name a reason
- `const char *tb_shutdown_result_name(tb_shutdown_result result)`: Name a result

### `badger/thread.h`

Threads, mutexes, and condition variables.

- `void tb_thread_create(tb_thread *thread, tb_thread_function *entry, void *argument)`: Start a thread that runs `entry(argument)`
- `void tb_thread_create_with_options(thread, options, entry, argument)`: Start a thread with a name, a stack size
- `void tb_thread_join(tb_thread *thread)`: Wait for a thread to end
- `uint64_t tb_thread_current_id(void)`: Identify the calling thread
- `size_t tb_thread_current_name(char *buffer, size_t capacity)`: Read the calling thread's name
- `bool tb_thread_can_be_confined(void)`: Whether a thread can be confined to some processors here
- `size_t tb_thread_current_processor(void)`: The processor that the calling thread is running on, by its place in the list of tb_system_list_processors()
- `void tb_mutex_lock(tb_mutex *mutex)`: Take a mutex, waiting until no other thread holds it
- `bool tb_mutex_try_lock(tb_mutex *mutex)`: Take a mutex if no thread holds it, without waiting
- `void tb_mutex_unlock(tb_mutex *mutex)`: Give up a mutex
- `void tb_condition_wait(tb_condition *condition, tb_mutex *mutex)`: Give up a mutex and wait to be woken, then take the mutex again
- `bool tb_condition_wait_for(tb_condition *condition, tb_mutex *mutex, uint64_t nanoseconds)`: Wait to be woken
- `void tb_condition_wake_one(tb_condition *condition)`: Wake one of the threads waiting on a condition, if any is
- `void tb_condition_wake_all(tb_condition *condition)`: Wake every thread waiting on a condition
- `void tb_semaphore_signal(tb_semaphore *semaphore, size_t count)`: Add signals to a semaphore, waking threads that wait for them
- `void tb_semaphore_wait(tb_semaphore *semaphore)`: Take one signal from a semaphore, waiting until there is one
- `bool tb_semaphore_try_wait(tb_semaphore *semaphore)`: Take one signal from a semaphore if there is one, without waiting
- `bool tb_semaphore_wait_for(tb_semaphore *semaphore, uint64_t nanoseconds)`: Take one signal from a semaphore, waiting for a limited time
- `void tb_thread_local_create(tb_thread_local *local, tb_thread_local_destructor *destructor)`: Make a place for a value of each thread
- `void tb_thread_local_destroy(tb_thread_local *local)`: Give a place for thread-local values back to the system
- `void *tb_thread_local_get(const tb_thread_local *local)`: Get the calling thread's value
- `void tb_thread_local_set(const tb_thread_local *local, void *value)`: Set the calling thread's value
- `void tb_thread_relax(void)`: Tell the processor that the calling thread is waiting in a loop
- `void tb_thread_yield(void)`: Give up the rest of the calling thread's turn to another thread that is ready to run, if there is one

### `badger/frame_memory.h`

Memory that lives for a frame or a few, allocated from any thread without contention and released all at once.

- `tb_frame_memory *tb_frame_memory_create(const tb_frame_memory_options *options)`: Create frame memory, in its first frame
- `void tb_frame_memory_destroy(tb_frame_memory *memory)`: Destroy frame memory and every arena in it
- `void tb_frame_memory_begin(tb_frame_memory *memory)`: Start the next frame, releasing the memory of the frame whose arenas it reuses
- `uint64_t tb_frame_memory_frame(const tb_frame_memory *memory)`: The number of the current frame
- `tb_arena *tb_frame_memory_arena(tb_frame_memory *memory)`: The calling thread's arena for the current frame
- `void *tb_frame_memory_alloc(tb_frame_memory *memory, size_t size, size_t alignment)`: Allocate from the calling thread's arena for the current frame

## A game's rules

Mathematics, shapes, collisions and random numbers.

### `badger/math.h`

Vectors, quaternions and matrices for 3D and 2D games.

- `float tb_radians(float degrees)`: Degrees in radians
- `float tb_degrees(float radians)`: Radians in degrees
- `float tb_clamp(float value, float minimum, float maximum)`: `value` limited to `[minimum, maximum]`
- `float tb_lerp(float from, float to, float t)`: The point a fraction `t` of the way from `from` to `to`
- `float tb_smoothstep(float edge0, float edge1, float value)`: A smooth step from 0, at or below `edge0`
- `float tb_wrap_angle(float radians)`: The same angle, from −π to π
- `bool tb_nearly_equal(float a, float b, float tolerance)`: Whether two floats differ by at most `tolerance`, scaled by the larger magnitude when that is above 1
- `tb_vec2 tb_vec2_add(tb_vec2 a, tb_vec2 b)`: `a + b`
- `tb_vec2 tb_vec2_sub(tb_vec2 a, tb_vec2 b)`: `a − b`
- `tb_vec2 tb_vec2_scale(tb_vec2 a, float scale)`: Each component of `a` times `scale`
- `tb_vec2 tb_vec2_mul(tb_vec2 a, tb_vec2 b)`: Each component of `a` times the same of `b`
- `tb_vec2 tb_vec2_negate(tb_vec2 a)`: `−a`
- `float tb_vec2_dot(tb_vec2 a, tb_vec2 b)`: The dot product
- `float tb_vec2_length_squared(tb_vec2 a)`: The squared length
- `float tb_vec2_length(tb_vec2 a)`: The length
- `float tb_vec2_distance(tb_vec2 a, tb_vec2 b)`: The distance between two points
- `tb_vec2 tb_vec2_normalize(tb_vec2 a)`: `a` with length 1
- `tb_vec2 tb_vec2_lerp(tb_vec2 from, tb_vec2 to, float t)`: The point a fraction `t` of the way from `from` to `to`
- `tb_vec2 tb_vec2_min(tb_vec2 a, tb_vec2 b)`: The smaller of each component
- `tb_vec2 tb_vec2_max(tb_vec2 a, tb_vec2 b)`: The larger of each component
- `bool tb_vec2_nearly_equal(tb_vec2 a, tb_vec2 b, float tolerance)`: Whether every component is tb_nearly_equal()
- `tb_vec3 tb_vec3_add(tb_vec3 a, tb_vec3 b)`: `a + b`
- `tb_vec3 tb_vec3_sub(tb_vec3 a, tb_vec3 b)`: `a − b`
- `tb_vec3 tb_vec3_scale(tb_vec3 a, float scale)`: Each component of `a` times `scale`
- `tb_vec3 tb_vec3_mul(tb_vec3 a, tb_vec3 b)`: Each component of `a` times the same of `b`
- `tb_vec3 tb_vec3_negate(tb_vec3 a)`: `−a`
- `float tb_vec3_dot(tb_vec3 a, tb_vec3 b)`: The dot product
- `tb_vec3 tb_vec3_cross(tb_vec3 a, tb_vec3 b)`: The cross product, by the right-hand rule
- `float tb_vec3_length_squared(tb_vec3 a)`: The squared length
- `float tb_vec3_length(tb_vec3 a)`: The length
- `float tb_vec3_distance(tb_vec3 a, tb_vec3 b)`: The distance between two points
- `tb_vec3 tb_vec3_normalize(tb_vec3 a)`: `a` with length 1
- `tb_vec3 tb_vec3_lerp(tb_vec3 from, tb_vec3 to, float t)`: The point a fraction `t` of the way from `from` to `to`
- `tb_vec3 tb_vec3_min(tb_vec3 a, tb_vec3 b)`: The smaller of each component
- `tb_vec3 tb_vec3_max(tb_vec3 a, tb_vec3 b)`: The larger of each component
- `bool tb_vec3_nearly_equal(tb_vec3 a, tb_vec3 b, float tolerance)`: Whether every component is tb_nearly_equal()
- `tb_vec4 tb_vec4_from_vec3(tb_vec3 a, float w)`: `a` with a fourth component
- `tb_vec3 tb_vec3_from_vec4(tb_vec4 a)`: The first three components of `a`
- `tb_vec4 tb_vec4_add(tb_vec4 a, tb_vec4 b)`: `a + b`
- `tb_vec4 tb_vec4_sub(tb_vec4 a, tb_vec4 b)`: `a − b`
- `tb_vec4 tb_vec4_scale(tb_vec4 a, float scale)`: Each component of `a` times `scale`
- `tb_vec4 tb_vec4_mul(tb_vec4 a, tb_vec4 b)`: Each component of `a` times the same of `b`
- `tb_vec4 tb_vec4_negate(tb_vec4 a)`: `−a`
- `float tb_vec4_dot(tb_vec4 a, tb_vec4 b)`: The dot product
- `float tb_vec4_length_squared(tb_vec4 a)`: The squared length
- `float tb_vec4_length(tb_vec4 a)`: The length
- `float tb_vec4_distance(tb_vec4 a, tb_vec4 b)`: The distance between two points
- `tb_vec4 tb_vec4_normalize(tb_vec4 a)`: `a` with length 1
- `tb_vec4 tb_vec4_lerp(tb_vec4 from, tb_vec4 to, float t)`: The point a fraction `t` of the way from `from` to `to`
- `tb_vec4 tb_vec4_min(tb_vec4 a, tb_vec4 b)`: The smaller of each component
- `tb_vec4 tb_vec4_max(tb_vec4 a, tb_vec4 b)`: The larger of each component
- `bool tb_vec4_nearly_equal(tb_vec4 a, tb_vec4 b, float tolerance)`: Whether every component is tb_nearly_equal()
- `tb_quat tb_quat_identity(void)`: The rotation that turns nothing
- `tb_quat tb_quat_mul(tb_quat a, tb_quat b)`: The rotation by `b`, then by `a`
- `tb_quat tb_quat_conjugate(tb_quat a)`: The conjugate
- `float tb_quat_dot(tb_quat a, tb_quat b)`: The dot product
- `tb_quat tb_quat_normalize(tb_quat a)`: `a` with length 1
- `tb_vec3 tb_quat_rotate(tb_quat q, tb_vec3 v)`: `v` turned by the unit quaternion `q`
- `bool tb_quat_nearly_equal(tb_quat a, tb_quat b, float tolerance)`: Whether two unit quaternions are nearly the same rotation
- `tb_quat tb_quat_from_axis_angle(tb_vec3 axis, float angle)`: The rotation by `angle` radians about `axis`, counterclockwise when seen from the axis's end
- `tb_quat tb_quat_slerp(tb_quat from, tb_quat to, float t)`: The rotation a fraction `t` of the way from `from` to `to`, at a steady angular speed and along the shorter...
- `tb_quat tb_quat_nlerp(tb_quat from, tb_quat to, float t)`: A cheaper blend than tb_quat_slerp(), the normalized linear blend along the shorter way round
- `tb_quat tb_quat_from_mat3(tb_mat3 rotation)`: The rotation of a rotation matrix
- `tb_mat3 tb_mat3_identity(void)`: The matrix that changes nothing
- `tb_mat3 tb_mat3_mul(tb_mat3 a, tb_mat3 b)`: `a * b`: the transform by `b`, then by `a`
- `tb_vec3 tb_mat3_transform(tb_mat3 m, tb_vec3 v)`: `m * v`
- `tb_mat3 tb_mat3_transpose(tb_mat3 m)`: The transpose
- `float tb_mat3_determinant(tb_mat3 m)`: The determinant
- `bool tb_mat3_inverse(tb_mat3 m, tb_mat3 *inverse)`: The inverse of `m`, in `*inverse`
- `tb_mat3 tb_mat3_from_quat(tb_quat rotation)`: The rotation matrix of a unit quaternion
- `tb_mat3 tb_mat3_from_mat4(tb_mat4 m)`: The upper-left 3×3 part of `m`
- `bool tb_mat3_normal(tb_mat4 model, tb_mat3 *normal)`: The matrix that transforms normals for the transform `model`
- `tb_mat4 tb_mat4_identity(void)`: The matrix that changes nothing
- `tb_mat4 tb_mat4_mul(tb_mat4 a, tb_mat4 b)`: `a * b`: the transform by `b`, then by `a`
- `tb_vec4 tb_mat4_transform(tb_mat4 m, tb_vec4 v)`: `m * v`
- `tb_vec3 tb_mat4_transform_point(tb_mat4 m, tb_vec3 p)`: The point `p` moved by `m`
- `tb_vec3 tb_mat4_transform_direction(tb_mat4 m, tb_vec3 d)`: The direction `d` turned and scaled by `m`, without its translation
- `void tb_mat4_transform_many(tb_mat4 m, const tb_vec4 *vectors, tb_vec4 *results, size_t count)`: `m * vectors[i]` for each of `count` vectors, into `results`
- `void tb_mat4_transform_points(tb_mat4 m, const tb_vec3 *points, tb_vec3 *results, size_t count)`: tb_mat4_transform_point() for each of `count` points, into `results`
- `tb_mat4 tb_mat4_transpose(tb_mat4 m)`: The transpose
- `float tb_mat4_determinant(tb_mat4 m)`: The determinant
- `bool tb_mat4_inverse(tb_mat4 m, tb_mat4 *inverse)`: The inverse of `m`, in `*inverse`
- `tb_mat4 tb_mat4_translation(tb_vec3 offset)`: The transform that moves points by `offset`
- `tb_mat4 tb_mat4_scaling(tb_vec3 scale)`: The transform that scales each axis by the same of `scale`
- `tb_mat4 tb_mat4_rotation(tb_quat rotation)`: The transform that turns by the unit quaternion `rotation`
- `tb_mat4 tb_mat4_from_trs(tb_vec3 translation, tb_quat rotation, tb_vec3 scale)`: The transform of an object
- `bool tb_mat4_look_at(tb_vec3 eye, tb_vec3 target, tb_vec3 up, tb_mat4 *view)`: A camera's view matrix
- `tb_mat4 tb_mat4_perspective(float vertical_fov, float aspect, float near_plane, float far_plane)`: A perspective projection
- `tb_mat4 tb_mat4_orthographic(left, right, bottom, top, near_plane, far_plane)`: An orthographic projection

### `badger/geometry.h`

Planes, boxes, spheres, rays and view frustums: the shapes that culling, picking and physics queries test against one another.

- `tb_plane tb_plane_from_point_normal(tb_vec3 point, tb_vec3 normal)`: The plane through `point` facing `normal`
- `bool tb_plane_from_points(tb_vec3 a, tb_vec3 b, tb_vec3 c, tb_plane *plane)`: The plane through three points, facing the side from which they turn counterclockwise
- `float tb_plane_signed_distance(tb_plane plane, tb_vec3 point)`: How far `point` is in front of `plane`
- `tb_aabb tb_aabb_from_points(const tb_vec3 *points, size_t count)`: The smallest box that holds `count` points
- `tb_aabb tb_aabb_union(tb_aabb a, tb_aabb b)`: The smallest box that holds both boxes
- `bool tb_aabb_contains_point(tb_aabb box, tb_vec3 point)`: Whether `point` is in the box or on its surface
- `bool tb_aabb_overlaps(tb_aabb a, tb_aabb b)`: Whether two boxes share a point, touching included
- `tb_vec3 tb_aabb_center(tb_aabb box)`: The box's center
- `tb_vec3 tb_aabb_extents(tb_aabb box)`: Half the box's size on each axis
- `tb_aabb tb_aabb_transform(tb_aabb box, tb_mat4 m)`: The smallest box aligned with the axes that holds `box` after the affine transform `m`
- `bool tb_sphere_contains_point(tb_sphere sphere, tb_vec3 point)`: Whether `point` is in the sphere or on its surface
- `bool tb_sphere_overlaps(tb_sphere a, tb_sphere b)`: Whether two spheres share a point, touching included
- `bool tb_sphere_overlaps_aabb(tb_sphere sphere, tb_aabb box)`: Whether a sphere and a box share a point, touching included
- `tb_vec3 tb_ray_at(tb_ray ray, float t)`: The point `origin + t * direction`
- `bool tb_ray_intersect_plane(tb_ray ray, tb_plane plane, float *t)`: Where the ray first meets `plane`, from either side
- `bool tb_ray_intersect_aabb(tb_ray ray, tb_aabb box, float *t)`: Where the ray enters `box`
- `bool tb_ray_intersect_sphere(tb_ray ray, tb_sphere sphere, float *t)`: Where the ray enters `sphere`
- `tb_frustum tb_frustum_from_matrix(tb_mat4 view_projection)`: The frustum of a camera, from the product of its projection and view matrices (math.h's conventions), in the...
- `bool tb_frustum_contains_point(const tb_frustum *frustum, tb_vec3 point)`: Whether `point` is in the frustum or on its surface
- `tb_containment tb_frustum_test_sphere(const tb_frustum *frustum, tb_sphere sphere)`: Where `sphere` is, relative to the frustum, tested against each plane alone
- `tb_containment tb_frustum_test_aabb(const tb_frustum *frustum, tb_aabb box)`: Where `box` is, relative to the frustum

### `badger/collision2d.h`

Collision queries in 2D: whether two shapes overlap and by how much, where a ray or a moving box first meets one, a grid of tiles queried the same ways, a broad phase that finds which boxes are near which, and the step that moves a character's box and slides it along what it meets.

- `tb_aabb2d tb_aabb2d_from_rect(float x, float y, float width, float height)`: The box with its minimum corner at `x`, `y`, of a size
- `tb_aabb2d tb_aabb2d_from_center(tb_vec2 center, tb_vec2 half_size)`: The box around a point, half a size each way
- `tb_aabb2d tb_aabb2d_translate(tb_aabb2d box, tb_vec2 by)`: A box moved
- `tb_aabb2d tb_aabb2d_union(tb_aabb2d a, tb_aabb2d b)`: The smallest box that holds both boxes
- `bool tb_aabb2d_contains_point(tb_aabb2d box, tb_vec2 point)`: Whether `point` is in the box or on its edge
- `bool tb_aabb2d_overlaps(tb_aabb2d a, tb_aabb2d b)`: Whether two boxes share a point, touching included
- `tb_shape2d tb_shape2d_box(tb_aabb2d box)`: A box as a shape
- `tb_shape2d tb_shape2d_circle(tb_vec2 center, float radius)`: A circle as a shape
- `tb_shape2d tb_shape2d_capsule(tb_vec2 a, tb_vec2 b, float radius)`: A capsule as a shape
- `tb_shape2d tb_shape2d_polygon(const tb_vec2 *points, size_t count)`: A convex polygon as a shape
- `bool tb_polygon2d_is_convex(const tb_vec2 *points, size_t count)`: Whether points are the corners of a convex polygon, in order around it
- `tb_aabb2d tb_shape2d_bounds(const tb_shape2d *shape)`: The smallest box that holds a shape
- `bool tb_shape2d_overlaps(const tb_shape2d *a, const tb_shape2d *b)`: Whether two shapes share a point, touching included
- `bool tb_shape2d_contact(const tb_shape2d *a, const tb_shape2d *b, tb_contact2d *contact)`: How two shapes overlap
- `bool tb_shape2d_raycast(const tb_shape2d *shape, tb_ray2d ray, float max_t, tb_ray2d_hit *hit)`: Where a ray first meets a shape, no farther than `max_t` along it
- `bool tb_aabb2d_sweep(tb_aabb2d box, tb_vec2 motion, tb_aabb2d target, tb_sweep2d_hit *hit)`: Where a box moving in a straight line first meets another box
- `uint8_t tb_tiles2d_flags_at(const tb_tiles2d *tiles, int32_t column, int32_t row)`: What a cell holds
- `bool tb_tiles2d_cell_of(const tb_tiles2d *tiles, tb_vec2 point, tb_tile2d_cell *cell)`: The cell a point is in
- `tb_aabb2d tb_tiles2d_cell_bounds(const tb_tiles2d *tiles, int32_t column, int32_t row)`: The box of a cell
- `size_t tb_tiles2d_query(tiles, box, cells, capacity)`: The solid cells a box shares area with
- `bool tb_tiles2d_raycast(tiles, ray, max_t, hit, cell)`: Where a ray first meets a solid cell
- `bool tb_tiles2d_sweep(tiles, box, motion, hit, cell)`: Where a moving box first meets a solid cell
- `tb_broadphase2d *tb_broadphase2d_create(const tb_broadphase2d_desc *desc)`: Make an empty broad phase
- `void tb_broadphase2d_destroy(tb_broadphase2d *broadphase)`: Destroy a broad phase and release its memory
- `void tb_broadphase2d_clear(tb_broadphase2d *broadphase)`: Take every box out, keeping the memory for the next ones
- `void tb_broadphase2d_insert(tb_broadphase2d *broadphase, size_t id, tb_aabb2d bounds)`: Put a box in
- `size_t tb_broadphase2d_count(const tb_broadphase2d *broadphase)`: The boxes put in since it was cleared
- `size_t tb_broadphase2d_query(broadphase, region, ids, capacity)`: The boxes that share a point with a region, touching included
- `size_t tb_broadphase2d_pairs(broadphase, pairs, capacity)`: Every two boxes that share a point, touching included
- `void tb_move_and_slide2d(desc, result)`: Move a box as far as it goes

### `badger/rng.h`

Random numbers that can be repeated: the same seed gives the same numbers, on every platform.

- `void tb_rng_seed(tb_rng *rng, uint64_t seed)`: Seed a generator
- `bool tb_rng_seed_from_system(tb_rng *rng, uint64_t *seed)`: Seed a generator from the operating system
- `uint64_t tb_rng_next(tb_rng *rng)`: The next 64 random bits
- `uint32_t tb_rng_next_u32(tb_rng *rng)`: The next 32 random bits
- `uint64_t tb_rng_below(tb_rng *rng, uint64_t bound)`: A random integer in `[0, bound)`, every value equally likely
- `int64_t tb_rng_between(tb_rng *rng, int64_t minimum, int64_t maximum)`: A random integer in `[minimum, maximum]`, both ends included, every value equally likely
- `float tb_rng_float(tb_rng *rng)`: A random float in `[0, 1)`: one of the 2^24 multiples of 2^-24 below 1, every one equally likely
- `double tb_rng_double(tb_rng *rng)`: A random double in `[0, 1)`: one of the 2^53 multiples of 2^-53 below 1, every one equally likely
- `float tb_rng_float_between(tb_rng *rng, float minimum, float maximum)`: A random float between two values
- `void tb_rng_jump(tb_rng *rng)`: Advance a generator by 2^128 numbers at once
- `tb_rng tb_rng_split(tb_rng *rng)`: Make a generator for parallel work, whose numbers do not overlap with the parent's or with those of other...

## Console programs

Arguments, streams, a terminal, logging and an exit code.

### `badger/cli.h`

Command lines: options, arguments, subcommands, and their help.

- `tb_cli_result tb_cli_parse(program, count, arguments, outcome)`: Read a command line into the variables that a program declares
- `void tb_cli_write_help(const tb_cli_outcome *outcome, tb_fmt_sink *sink, void *context)`: Write the help of the command an outcome is about
- `void tb_cli_write_help_colored(outcome, sink, context, colored)`: Write the help as tb_cli_write_help() does, colored when `colored` is true
- `void tb_cli_write_usage(const tb_cli_outcome *outcome, tb_fmt_sink *sink, void *context)`: Write the usage line of the command an outcome is about
- `bool tb_cli_is_help(const char *argument)`: Whether an argument is one of the spellings of help
- `int tb_cli_finish(const tb_cli_outcome *outcome)`: Write what a parse that did not succeed calls for
- `int tb_cli_finish_to(outcome, output, output_context, error, error_context)`: Write what a parse that did not succeed calls for
- `int tb_cli_finish_with(const tb_cli_outcome *outcome, const tb_cli_streams *streams)`: Write what a parse that did not succeed calls for
- `int tb_cli_run(program, count, arguments, context)`: Parse a command line and run the command it chooses
- `bool tb_cli_write_completion(program, shell, sink, context)`: Emit a shell completion registration for the command tree
- `const char *tb_cli_result_name(tb_cli_result result)`: Name a result

### `badger/command.h`

A program of commands, `badger <command> <arguments>...`, with its commands in a registry.

- `tb_command_registry *tb_command_registry_create(void)`: Make a registry that holds the built-in commands, `help` and `version`
- `void tb_command_registry_destroy(tb_command_registry *registry)`: Release a registry
- `tb_command_result tb_command_register(tb_command_registry *registry, const tb_command *command)`: Add a command
- `tb_command_result tb_command_unregister(tb_command_registry *registry, const char *name)`: Remove a command
- `const tb_command *tb_command_find(const tb_command_registry *registry, const char *name)`: Find a command by name
- `size_t tb_command_count(const tb_command_registry *registry)`: The number of commands registered
- `const tb_command *tb_command_at(const tb_command_registry *registry, size_t index)`: A command, in the order of their names
- `int tb_command_main(registry, program, count, arguments, io)`: Run a program of commands
- `void tb_command_write_help(registry, program, sink, context)`: Write the program's help
- `size_t tb_command_print(const tb_command_call *call, const char *format, ...)`: Write to a call's output, formatted as tb_fmt_print() does
- `size_t tb_command_print_error(const tb_command_call *call, const char *format, ...)`: Write to a call's error stream, formatted as tb_fmt_print() does
- `bool tb_command_read_line(call, buffer, capacity, length)`: Read a line of input
- `void tb_command_flush(const tb_command_call *call)`: Make what was written so far reach the user, before a question waits for an answer
- `bool tb_command_colors(const tb_command_call *call, tb_process_stream stream)`: Whether a stream of a call is colored
- `void tb_command_error(const tb_command_call *call, const char *format, ...)`: Write an error as a command's errors are written
- `void tb_command_diagnostic(const tb_command_call *call, const char *format, ...)`: Write diagnostics in their one shape (decision 0010), `file:line:column: severity: message [rule]`, formatted...
- `int tb_command_usage_error(const tb_command_call *call, const char *format, ...)`: Report a wrong command line that the command found itself, such as two options that cannot go together
- `int tb_command_finish(const tb_command_call *call, const tb_cli_outcome *outcome)`: Finish a parse of a command's own command line that did not succeed
- `tb_cli_option tb_command_args_option(const char *const **arguments, size_t *count)`: Declare `--args`, the terminator after which every argument is the program's, word for word (badger/cli.h's...
- `bool tb_command_check_args(const tb_command_call *call, const tb_cli_command *command)`: Refuse what may only come after `--args`
- `const char *tb_command_result_name(tb_command_result result)`: Name a result

### `badger/process.h`

The running process: its command-line arguments, as UTF-8; its standard streams, read and written; where its standard output and standard error go; its working directory; and the other programs it runs.

- `bool tb_process_get_arguments(int count, char **values, tb_arguments *arguments)`: Get the process's command-line arguments as UTF-8
- `void tb_process_release_arguments(tb_arguments *arguments)`: Release what tb_process_get_arguments() made
- `bool tb_process_write_output_to(const char *path)`: Send the process's standard output and standard error to a file
- `bool tb_process_write(tb_process_stream stream, const void *bytes, size_t length)`: Write bytes of UTF-8 to standard output or standard error
- `bool tb_process_read_input(void *bytes, size_t capacity, size_t *length)`: Read bytes of standard input
- `size_t tb_process_current_directory(char *buffer, size_t capacity)`: The process's current working directory
- `bool tb_process_set_current_directory(const char *path)`: Make a directory the process's current working directory
- `bool tb_process_input_is_terminal(void)`: Whether standard input is an interactive terminal
- `bool tb_process_output_is_terminal(void)`: Whether standard output is an interactive terminal
- `bool tb_process_error_is_terminal(void)`: Whether standard error is an interactive terminal
- `bool tb_process_is_discarded(tb_process_stream stream)`: Whether what is written to a standard stream is lost
- `bool tb_process_enable_escapes(tb_process_stream stream)`: Make a standard stream that is a terminal show escape sequences, such as the colors of badger/color.h, rather...
- `tb_process_status tb_process_run(const tb_process_command *command, tb_process_outcome *outcome)`: Run another program and wait for it to end
- `void tb_process_outcome_release(tb_process_outcome *outcome)`: Release what an outcome holds
- `const char *tb_process_status_name(tb_process_status status)`: Name a status

### `badger/message_box.h`

A message in the operating system's own box, with one button: what a program can still show when it has no window.

- `tb_message_box_result tb_message_box_show(desc, error)`: Show a message in the system's own box
- `bool tb_message_box_tell_failure(const char *program, const char *message)`: Tell a user that a program failed, where nothing else can

### `badger/environment.h`

The process's environment variables: read, set, removed and listed, as UTF-8 on every platform.

- `tb_environment_result tb_environment_get(name, buffer, capacity, length)`: Read a variable into a buffer of the caller's
- `tb_environment_result tb_environment_get_string(allocator, name, value)`: Read a variable into a string it allocates
- `tb_environment_result tb_environment_set(const char *name, const char *value)`: Set a variable, replacing what it held
- `tb_environment_result tb_environment_unset(const char *name)`: Remove a variable
- `tb_environment_result tb_environment_visit(tb_environment_visitor *visit, void *context)`: Call a function for each variable of the environment, in the order the system keeps them
- `const char *tb_environment_result_name(tb_environment_result result)`: Name a result

### `badger/log.h`

Logging on Python's model: named loggers in a hierarchy, numeric levels with a registry of custom ones, and handlers with formats of their own.

- `tb_log *tb_log_get(const char *name)`: Find the logger of a name, making it and its ancestors if needed
- `const char *tb_log_name(const tb_log *log)`: The logger's whole name, `"root"` for the root
- `tb_log_result tb_log_set_level(tb_log *log, tb_log_level level)`: Set a logger's own threshold
- `tb_log_level tb_log_level_of(tb_log *log)`: The logger's own threshold
- `tb_log_level tb_log_effective_level(const tb_log *log)`: The threshold that applies
- `bool tb_log_is_enabled(const tb_log *log, tb_log_level level)`: Whether a record of a level would pass the logger's threshold
- `tb_log_result tb_log_set_propagate(tb_log *log, bool propagate)`: Turn propagation to the parent's handlers on or off
- `bool tb_log_propagates(tb_log *log)`: Whether the logger's records go on to its parent
- `tb_log_result tb_log_add_handler(tb_log *log, tb_log_handler *handler)`: Attach a handler to a logger
- `tb_log_result tb_log_remove_handler(tb_log *log, tb_log_handler *handler)`: Detach a handler, dropping the logger's reference to it
- `tb_log_result tb_log_clear_handlers(tb_log *log)`: Detach every handler of a logger
- `size_t tb_log_handler_count(tb_log *log)`: How many handlers the logger itself has, not counting its ancestors'
- `tb_log_result tb_log_set_fields(tb_log *log, const tb_log_field *fields, size_t count)`: Set the fields a logger carries
- `size_t tb_log_field_count(tb_log *log)`: How many fields the logger itself carries, not counting its ancestors'
- `tb_log_field tb_log_field_text(const char *key, const char *text)`: A field of text that is terminated
- `tb_log_field tb_log_field_integer(const char *key, int64_t value)`: A field of a signed whole number
- `tb_log_field tb_log_field_unsigned(const char *key, uint64_t value)`: A field of an unsigned whole number, such as a size
- `tb_log_field tb_log_field_number(const char *key, double value)`: A field of a real number, of any value
- `tb_log_field tb_log_field_boolean(const char *key, bool value)`: A field of true or false
- `tb_log_result tb_log_fields_check(const tb_log_field *fields, size_t count)`: Whether fields are ones a call or a logger accepts
- `tb_log_result tb_log_format(log, level, file, line, fields, field_count, format, ...)`: Format a message and give it
- `tb_log_result tb_log_vformat(log, level, file, line, fields, field_count, format, arguments)`: tb_log_format() with a `va_list`
- `tb_log_result tb_log_write(log, level, file, line, message, length, fields, field_count)`: Give a message of known bytes, not a format
- `tb_log_result tb_log_add_level(tb_log_level level, const char *name)`: Register a level of the program's own
- `const char *tb_log_level_name(tb_log_level level)`: The registered name of a level
- `bool tb_log_level_named(const char *name, tb_log_level *level)`: The level registered with a name
- `tb_log_handler *tb_log_handler_create_console(void)`: Make a handler that writes a console record to the stream its level calls for
- `tb_log_handler *tb_log_handler_create_stderr(void)`: Make a handler that writes to standard error, a line at a time
- `tb_log_handler *tb_log_handler_create_stdout(void)`: Make a handler that writes to standard output
- `tb_log_result tb_log_handler_open_file(path, options, handler)`: Make a handler that writes to a file it opens
- `tb_log_result tb_log_handler_rotate(tb_log_handler *handler)`: Rotate a file handler's file now, whatever its size
- `tb_log_handler *tb_log_handler_create(write, flush, context)`: Make a handler that calls a function with each record
- `void tb_log_handler_release(tb_log_handler *handler)`: Drop the caller's reference to a handler
- `tb_log_result tb_log_handler_set_level(tb_log_handler *handler, tb_log_level level)`: Set a handler's threshold
- `tb_log_level tb_log_handler_level(tb_log_handler *handler)`: A handler's threshold
- `tb_log_result tb_log_handler_set_format(tb_log_handler *handler, const char *format)`: Set a handler's format
- `size_t tb_log_handler_format(tb_log_handler *handler, char *buffer, size_t capacity)`: Copy a handler's format into a buffer
- `tb_log_result tb_log_handler_set_formatter(tb_log_handler *handler, tb_log_formatter formatter)`: Choose how a handler turns a record into a line
- `tb_log_result tb_log_handler_set_formatter_function(handler, function, context)`: Give a handler a formatter of the program's own
- `tb_log_formatter tb_log_handler_formatter(tb_log_handler *handler)`: Which formatter a handler has
- `tb_log_result tb_log_handler_set_styler(handler, styler, context)`: Set the function that styles a handler's `{level}`
- `tb_log_result tb_log_handler_flush(tb_log_handler *handler)`: Flush a handler now
- `size_t tb_log_handler_failures(tb_log_handler *handler)`: How many times a handler has failed to write a record
- `bool tb_log_format_is_valid(const char *format)`: Whether a format is one tb_log_handler_set_format() accepts
- `size_t tb_log_format_record(format, record, buffer, capacity)`: Write a record in a format
- `size_t tb_log_format_record_json(const tb_log_record *record, char *buffer, size_t capacity)`: Write a record as one JSON object
- `size_t tb_log_format_record_logfmt(const tb_log_record *record, char *buffer, size_t capacity)`: Write a record as `key=value` pairs with a space between
- `tb_log_result tb_log_shutdown(void)`: Flush every handler, free every logger and the fields it carried
- `const char *tb_log_result_name(tb_log_result result)`: Name a result

### `badger/terminal.h`

Terminals: the console a command-line program runs in, read as decoded keys, text, pastes, mouse reports, resizes and focus changes, and written as UTF-8 with VT sequences.

- `tb_terminal_result tb_terminal_open(options, terminal, error)`: Open the terminal of the process's standard input and output
- `void tb_terminal_open_virtual(options, terminal)`: Make a virtual terminal
- `void tb_terminal_close(tb_terminal *terminal)`: Close a terminal
- `bool tb_terminal_is_virtual(const tb_terminal *terminal)`: Whether a terminal is virtual
- `tb_terminal_result tb_terminal_enter_raw(tb_terminal *terminal, tb_terminal_error *error)`: Put a terminal in raw mode
- `void tb_terminal_leave_raw(tb_terminal *terminal)`: Put back the mode a terminal had before tb_terminal_enter_raw()
- `bool tb_terminal_is_raw(const tb_terminal *terminal)`: Whether a terminal is in raw mode
- `void tb_terminal_size_of(tb_terminal *terminal, tb_terminal_size *size)`: A terminal's size now
- `tb_terminal_result tb_terminal_read(terminal, nanoseconds, event, error)`: Read the next event, waiting up to a time for one
- `tb_terminal_result tb_terminal_write(terminal, bytes, length, error)`: Write bytes to a terminal, at once
- `void tb_terminal_feed(tb_terminal *terminal, const void *bytes, size_t length)`: Give a virtual terminal input
- `void tb_terminal_end_input(tb_terminal *terminal)`: End a virtual terminal's input
- `void tb_terminal_resize_virtual(tb_terminal *terminal, const tb_terminal_size *size)`: Set a virtual terminal's size
- `const char *tb_terminal_output(const tb_terminal *terminal, size_t *length)`: What has been written to a virtual terminal since it was made
- `void tb_terminal_clear_output(tb_terminal *terminal)`: Forget what has been written to a virtual terminal
- `const char *tb_terminal_result_name(tb_terminal_result result)`: Name a result
- `const char *tb_terminal_key_name(tb_terminal_key key)`: Name a key

### `badger/screen.h`

A terminal's screen as a grid of cells to draw into, as curses has: text with styles and colors, in windows, written to the terminal as only what changed.

- `tb_terminal_result tb_screen_open(terminal, options, screen, error)`: Open a screen on a terminal, the terminal's size, blank
- `void tb_screen_close(tb_screen *screen)`: Close a screen
- `void tb_screen_size_of(const tb_screen *screen, tb_terminal_size *size)`: The size of a screen
- `tb_screen_colors tb_screen_colors_of(const tb_screen *screen)`: The colors a screen draws with, automatic resolved
- `void tb_screen_resize(tb_screen *screen, const tb_terminal_size *size)`: Give a screen a new size, after the terminal said it changed
- `void tb_screen_invalidate(tb_screen *screen)`: Draw the whole screen at the next flush, not only what changed
- `tb_screen_window tb_screen_window_of(tb_screen *screen)`: The window of the whole screen
- `tb_screen_window tb_screen_window_sub(parent, column, row, columns, rows)`: A window inside another, cut to fit inside it
- `void tb_screen_fill(const tb_screen_window *window, const tb_screen_style *style)`: Fill a window with spaces of a style
- `uint32_t tb_screen_put_text(window, column, row, style, text, length)`: Draw text on a row of a window
- `void tb_screen_show_cursor(const tb_screen_window *window, uint32_t column, uint32_t row)`: Show the cursor at a cell of a window, from the next flush
- `void tb_screen_hide_cursor(tb_screen *screen)`: Hide the cursor, from the next flush
- `void tb_screen_cell(screen, column, row, text, style)`: What a cell of a screen holds
- `tb_terminal_result tb_screen_flush(tb_screen *screen, tb_terminal_error *error)`: Write to the terminal what changed since the last flush, in one write
- `tb_screen_colors tb_screen_colors_from(no_color, colorterm, term, wt_session)`: The colors the environment says the terminal shows
- `tb_screen_colors tb_screen_colors_from_environment(void)`: tb_screen_colors_from() of the process's environment

### `badger/cells.h`

Text in a terminal's cells: how many cells a character takes, and where the characters a user sees as one begin and end.

- `unsigned tb_cells_of_scalar(uint32_t scalar)`: The cells a character takes
- `unsigned tb_cells_next_grapheme(const char *bytes, size_t length, size_t offset, size_t *next)`: The grapheme that starts at a byte offset
- `size_t tb_cells_previous_grapheme(const char *bytes, size_t length, size_t offset)`: The start of the grapheme that ends at a byte offset
- `size_t tb_cells_of_text(const char *bytes, size_t length)`: The cells a text takes, the sum of its graphemes'

### `badger/line_editor.h`

A line editor, as readline is: a prompt, an entry edited with Emacs's keys, a history to recall and search, and completion, on a terminal.

- `void tb_line_editor_create(const tb_line_editor_options *options, tb_line_editor **editor)`: Make a line editor
- `void tb_line_editor_destroy(tb_line_editor *editor)`: Destroy a line editor
- `tb_line_result tb_line_editor_read(editor, terminal, prompt, line, length, error)`: Read an entry from a terminal, edited as the file's comment says
- `tb_line_result tb_line_editor_read_plain(editor, reader, context, line, length)`: Read a line plainly
- `tb_edit_buffer *tb_line_editor_buffer(const tb_line_editor *editor)`: The buffer the editor edits
- `tb_line_history *tb_line_editor_history(const tb_line_editor *editor)`: The history the editor recalls
- `tb_completion *tb_line_editor_completion(const tb_line_editor *editor)`: The completion Tab uses
- `tb_keymap *tb_line_editor_keymap(const tb_line_editor *editor)`: The editor's own keymap
- `tb_edit_context *tb_line_editor_context(const tb_line_editor *editor)`: The edit context the keys act on
- `bool tb_keystroke_from_terminal(const tb_terminal_event *event, tb_keystroke *key)`: The keystroke of a terminal's key event
- `const char *tb_line_result_name(tb_line_result result)`: Name a result

### `badger/color.h`

Color in console text: one policy that decides, for standard output and standard error each, whether to color, and styled writing that falls back to plain bytes where it does not.

- `bool tb_color_decide(tb_color_when when, const tb_color_facts *facts)`: The policy
- `bool tb_color_for(tb_color_when when, tb_process_stream stream)`: Decide for one of the process's standard streams
- `void tb_color_set_when(tb_color_when when)`: Set the process's policy
- `tb_color_when tb_color_get_when(void)`: The process's policy
- `bool tb_color_enabled(tb_process_stream stream)`: Whether the process colors one of its standard streams
- `const char *tb_color_when_name(tb_color_when when)`: The name `--color` gives a choice
- `const char *tb_color_style_escape(tb_color_style style)`: The escape sequence that starts a style
- `size_t tb_color_write(sink, context, colored, style, format, ...)`: Write formatted text in a style
- `size_t tb_color_vwrite(sink, context, colored, style, format, arguments)`: tb_color_write() with its arguments in a `va_list`
- `size_t tb_color_print(tb_process_stream stream, tb_color_style style, const char *format, ...)`: Write formatted text in a style to a standard stream, through tb_fmt_print() or tb_fmt_print_error(), colored...
- `void tb_color_write_diagnostic(sink, context, colored, text, length)`: Write lines in the one shape of a diagnostic (decision 0010), `PLACE: SEVERITY: MESSAGE [RULE]`, colored
- `void tb_color_write_diff(sink, context, colored, diff, length)`: Write a unified diff, colored

### `badger/progress.h`

Progress of long work, shown where a person is watching: one line on a terminal, redrawn in place, with how far the work is, how fast it goes and how long is left; plain lines at a slower pace where the output is a log; or nothing.

- `void tb_progress_begin(tb_progress *progress, const tb_progress_options *options)`: Begin to show progress, where and how the options say
- `tb_progress_mode tb_progress_begin_standard(progress, options, stream, otherwise)`: Begin to show progress on a standard stream of the process
- `void tb_progress_update(tb_progress *progress, uint64_t done)`: Say how far the work is
- `void tb_progress_finish(tb_progress *progress)`: End the progress of work that was done
- `void tb_progress_cancel(tb_progress *progress)`: End the progress of work that was given up

## Editing and the REPL

Text a user types, its history, keys and completion, and the Ruby REPL on a terminal or in a GUI.

### `badger/edit_buffer.h`

An edit buffer: text a user types, edited at a cursor, with a kill ring, undo and redo, and the change since it was last drawn.

- `void tb_edit_buffer_create(const tb_edit_buffer_options *options, tb_edit_buffer **buffer)`: Make an empty edit buffer, its cursor at 0
- `void tb_edit_buffer_destroy(tb_edit_buffer *buffer)`: Destroy an edit buffer, its text, its kill ring and its undo
- `tb_text tb_edit_buffer_text(const tb_edit_buffer *buffer)`: The text
- `size_t tb_edit_buffer_length(const tb_edit_buffer *buffer)`: The text's length
- `size_t tb_edit_buffer_cursor(const tb_edit_buffer *buffer)`: Where the cursor is
- `bool tb_edit_buffer_is_boundary(const tb_edit_buffer *buffer, size_t offset)`: Whether a position is a code point's boundary
- `void tb_edit_buffer_set_cursor(tb_edit_buffer *buffer, size_t offset)`: Put the cursor at a position
- `size_t tb_edit_buffer_boundary(buffer, offset, unit, direction)`: Where a move from a position would land, without moving
- `bool tb_edit_buffer_move(tb_edit_buffer *buffer, tb_edit_unit unit, tb_edit_direction direction)`: Move the cursor by a unit
- `bool tb_edit_buffer_move_line(tb_edit_buffer *buffer, tb_edit_direction direction)`: Move the cursor to the line before or after, at the same column in cells
- `tb_edit_result tb_edit_buffer_insert(tb_edit_buffer *buffer, tb_text text)`: Insert text at the cursor
- `tb_edit_result tb_edit_buffer_overwrite(tb_edit_buffer *buffer, tb_text text)`: Type text over what is at the cursor
- `tb_edit_result tb_edit_buffer_replace(buffer, begin, end, text)`: Replace a range with text
- `tb_edit_result tb_edit_buffer_set_text(tb_edit_buffer *buffer, tb_text text)`: Replace the whole text
- `void tb_edit_buffer_clear(tb_edit_buffer *buffer)`: Empty the buffer and forget its undo
- `bool tb_edit_buffer_delete(buffer, unit, direction)`: Delete from the cursor by a unit, without keeping what was deleted
- `bool tb_edit_buffer_kill(tb_edit_buffer *buffer, tb_edit_unit unit, tb_edit_direction direction)`: Kill from the cursor by a unit
- `bool tb_edit_buffer_kill_range(tb_edit_buffer *buffer, size_t begin, size_t end)`: Kill a range
- `bool tb_edit_buffer_copy(tb_edit_buffer *buffer, size_t begin, size_t end)`: Keep a range in the kill ring without deleting it
- `bool tb_edit_buffer_yank(tb_edit_buffer *buffer)`: Insert the newest kill at the cursor
- `bool tb_edit_buffer_yank_pop(tb_edit_buffer *buffer)`: Replace what the last yank inserted with the next older kill, round the ring
- `size_t tb_edit_buffer_kill_count(const tb_edit_buffer *buffer)`: How many kills the ring holds
- `tb_text tb_edit_buffer_kill_at(const tb_edit_buffer *buffer, size_t index)`: A kill of the ring
- `bool tb_edit_buffer_undo(tb_edit_buffer *buffer)`: Take back the last step of undo
- `bool tb_edit_buffer_redo(tb_edit_buffer *buffer)`: Make again the last step taken back
- `void tb_edit_buffer_seal(tb_edit_buffer *buffer)`: End the step of undo that is being made
- `void tb_edit_buffer_begin_group(tb_edit_buffer *buffer)`: Start a group
- `void tb_edit_buffer_end_group(tb_edit_buffer *buffer)`: End a group that tb_edit_buffer_begin_group() started
- `size_t tb_edit_buffer_line_count(const tb_edit_buffer *buffer)`: How many lines the text is
- `size_t tb_edit_buffer_line_of(const tb_edit_buffer *buffer, size_t offset)`: The line a position is on
- `size_t tb_edit_buffer_line_start(const tb_edit_buffer *buffer, size_t line)`: Where a line starts
- `size_t tb_edit_buffer_line_end(const tb_edit_buffer *buffer, size_t line)`: Where a line ends
- `size_t tb_edit_buffer_column(const tb_edit_buffer *buffer, size_t offset)`: The column of a position
- `void tb_edit_buffer_take_change(tb_edit_buffer *buffer, tb_edit_change *change)`: Say what changed since the last call
- `void tb_edit_buffer_set_highlighter(buffer, highlighter, user)`: Give the buffer a highlighter
- `size_t tb_edit_buffer_styles(buffer, begin, end, spans, capacity)`: The styles of a part of the text, from the highlighter, checked
- `const char *tb_edit_result_name(tb_edit_result result)`: Name a result

### `badger/line_history.h`

A line history: the lines a user entered, to recall and to search, as a shell's or a REPL's.

- `void tb_line_history_create(const tb_line_history_options *options, tb_line_history **history)`: Make an empty history
- `void tb_line_history_destroy(tb_line_history *history)`: Destroy a history and its entries
- `tb_line_history_result tb_line_history_add(history, text, time)`: Add a line as the newest entry, letting the oldest go when the history is full
- `size_t tb_line_history_count(const tb_line_history *history)`: How many entries the history holds
- `size_t tb_line_history_capacity(const tb_line_history *history)`: The most entries the history holds
- `tb_line_history_entry tb_line_history_at(const tb_line_history *history, size_t index)`: An entry
- `void tb_line_history_clear(tb_line_history *history)`: Forget every entry
- `size_t tb_line_history_find(history, query, from, direction, matching, offset)`: Find the nearest entry that matches a query, from a position, one way
- `void tb_line_history_encode(const tb_line_history *history, tb_text_builder *output)`: Write the history as text, an entry a line
- `size_t tb_line_history_decode(tb_line_history *history, tb_text text, size_t *refused)`: Add the entries of a text that tb_line_history_encode() wrote, the oldest first
- `tb_fs_result tb_line_history_load_file(history, path, refused)`: Add the entries of a file
- `tb_fs_result tb_line_history_save_file(const tb_line_history *history, const char *path)`: Write the history to a file
- `const char *tb_line_history_result_name(tb_line_history_result result)`: Name a result
- `void tb_line_search_create(const tb_allocator *allocator, tb_line_search **search)`: Make an incremental search
- `void tb_line_search_destroy(tb_line_search *search)`: Destroy a search
- `void tb_line_search_start(search, history, direction)`: Start a search again
- `bool tb_line_search_type(tb_line_search *search, const tb_line_history *history, tb_text text)`: Add text to the query
- `bool tb_line_search_again(search, history, direction)`: Find the next match of the same query, past the one matched now, one way
- `bool tb_line_search_erase(tb_line_search *search)`: Take back the last step, tb_line_search_type() or tb_line_search_again()
- `tb_text tb_line_search_query(const tb_line_search *search)`: What is searched for
- `size_t tb_line_search_index(const tb_line_search *search)`: The entry matched now
- `size_t tb_line_search_offset(const tb_line_search *search)`: Where the query is in the entry matched now
- `bool tb_line_search_failed(const tb_line_search *search)`: Whether the last step found nothing
- `tb_line_history_direction tb_line_search_direction(const tb_line_search *search)`: Which way the search goes

### `badger/keymap.h`

Keystrokes and keymaps: keys as values, sequences of them bound to named actions, and the resolving of keys as they come.

- `bool tb_keystroke_equal(const tb_keystroke *left, const tb_keystroke *right)`: Whether two keystrokes are the same key
- `bool tb_keystroke_parse(text, keys, capacity, count, error_offset)`: Read a sequence of keystrokes from its text
- `void tb_keystroke_format(const tb_keystroke *keys, size_t count, tb_text_builder *output)`: Write a sequence of keystrokes as text
- `void tb_keymap_create(const tb_keymap_options *options, tb_keymap **keymap)`: Make an empty keymap
- `void tb_keymap_destroy(tb_keymap *keymap)`: Destroy a keymap, its actions and its bindings
- `tb_keymap_result tb_keymap_define(tb_keymap *keymap, const tb_keymap_action *action)`: Define an action
- `bool tb_keymap_undefine(tb_keymap *keymap, const char *name)`: Undefine an action
- `const tb_keymap_action *tb_keymap_find(const tb_keymap *keymap, const char *name)`: Find an action by name
- `size_t tb_keymap_action_count(const tb_keymap *keymap)`: How many actions are defined
- `const tb_keymap_action *tb_keymap_action_at(const tb_keymap *keymap, size_t index)`: An action, in the order they were first defined
- `tb_keymap_result tb_keymap_bind(keymap, keys, count, action, error)`: Bind a sequence to an action
- `tb_keymap_result tb_keymap_bind_text(keymap, keys, action, error)`: Bind a sequence written as text
- `bool tb_keymap_unbind(tb_keymap *keymap, const tb_keystroke *keys, size_t count)`: Unbind a sequence
- `size_t tb_keymap_binding_count(const tb_keymap *keymap)`: How many sequences are bound
- `void tb_keymap_binding_at(const tb_keymap *keymap, size_t index, tb_keymap_binding *binding)`: A binding, in the order the sequences were first bound
- `const tb_keymap_action *tb_keymap_lookup(keymap, keys, count)`: The action a whole sequence is bound to
- `tb_keymap_outcome tb_keymap_feed(keymap, state, key, match)`: Feed a key
- `void tb_keymap_invoke(const tb_keymap_match *match, void *target)`: Call the action a match found
- `void tb_keymap_write_help(const tb_keymap *keymap, tb_text_builder *output)`: Write a help listing
- `const char *tb_keymap_result_name(tb_keymap_result result)`: Name a result

### `badger/completion.h`

Completion: the word at a cursor, candidates for it from sources a program registers, matched and ranked, chosen among, and put in place of the word in an edit buffer.

- `size_t tb_completion_word_spaced(tb_text text, size_t cursor, void *user)`: Find the word as a shell does
- `size_t tb_completion_word_identifier(tb_text text, size_t cursor, void *user)`: Find the word as an identifier
- `void tb_completion_create(const tb_completion_options *options, tb_completion **completion)`: Make a completion with no sources
- `void tb_completion_destroy(tb_completion *completion)`: Destroy a completion, its sources and its candidates
- `tb_completion_result tb_completion_add_source(completion, source)`: Register a source
- `bool tb_completion_remove_source(tb_completion *completion, const char *name)`: Unregister a source
- `size_t tb_completion_source_count(const tb_completion *completion)`: How many sources are registered
- `const tb_completion_source *tb_completion_source_at(completion, index)`: A source, in the order registered
- `size_t tb_completion_begin(tb_completion *completion, tb_text text, size_t cursor)`: Begin completing
- `bool tb_completion_add(tb_completion *completion, const tb_completion_candidate *candidate)`: Add a candidate, from a source
- `void tb_completion_set_start(tb_completion *completion, size_t start)`: Say, from a source, that the candidates replace the text from an earlier start
- `size_t tb_completion_update(tb_completion *completion, tb_text text, size_t cursor)`: Match the candidates the sources gave against the word as typed further, without asking the sources again
- `void tb_completion_cancel(tb_completion *completion)`: End completing, leaving any text as it is
- `bool tb_completion_is_active(const tb_completion *completion)`: Whether completing is begun
- `size_t tb_completion_count(const tb_completion *completion)`: How many candidates match the word
- `size_t tb_completion_total(const tb_completion *completion)`: How many candidates the sources gave, matching or not, duplicates dropped
- `const tb_completion_candidate *tb_completion_at(const tb_completion *completion, size_t index)`: A matching candidate, in rank order
- `tb_completion_kind tb_completion_kind_at(const tb_completion *completion, size_t index)`: How a matching candidate matched
- `size_t tb_completion_start(const tb_completion *completion)`: Where the text the candidates replace starts
- `tb_text tb_completion_word(const tb_completion *completion)`: The word the candidates are matched against
- `tb_text tb_completion_common(const tb_completion *completion)`: The longest text every matching candidate's text begins with, at a code point's boundary
- `size_t tb_completion_selected(const tb_completion *completion)`: The selected candidate
- `void tb_completion_select(tb_completion *completion, size_t index)`: Select a candidate
- `size_t tb_completion_select_next(tb_completion *completion)`: Select the next candidate
- `size_t tb_completion_select_previous(tb_completion *completion)`: Select the candidate before
- `bool tb_completion_accept(tb_completion *completion, tb_edit_buffer *buffer)`: Put the selected candidate
- `bool tb_completion_insert_common(tb_completion *completion, tb_edit_buffer *buffer)`: Put the text every matching candidate begins with in place of the word, when it is longer than the word
- `void tb_completion_layout_of(completion, width, max_rows, page, descriptions, layout)`: Lay the matching candidates out in columns as wide as their widest display text, down then across, a page at...
- `size_t tb_completion_layout_item(const tb_completion_layout *layout, size_t row, size_t column)`: The candidate at a row and a column of a page
- `const char *tb_completion_result_name(tb_completion_result result)`: Name a result

### `badger/edit_actions.h`

The standard actions of a line editor, and Emacs's keys for them: an edit buffer, a line history and a completion driven by keys, for any front end to draw.

- `void tb_edit_context_create(const tb_edit_context_options *options, tb_edit_context **context)`: Make an edit context over a buffer, recalling the newest entry first
- `void tb_edit_context_destroy(tb_edit_context *context)`: Destroy a context
- `void tb_edit_context_reset(tb_edit_context *context)`: Begin a new entry
- `tb_edit_signal tb_edit_context_key(context, keymap, state, key)`: Handle a key
- `tb_edit_signal tb_edit_context_paste(tb_edit_context *context, tb_text text)`: Insert pasted text at the cursor
- `void tb_edit_context_signal(tb_edit_context *context, tb_edit_signal signal)`: Raise a signal, from an action
- `tb_edit_buffer *tb_edit_context_buffer(const tb_edit_context *context)`: The buffer a context edits
- `void tb_edit_context_shown(const tb_edit_context *context, tb_text *text, size_t *cursor)`: What a front end draws
- `const tb_line_search *tb_edit_context_search(const tb_edit_context *context)`: The search under way
- `size_t tb_edit_context_history_index(const tb_edit_context *context)`: Which entry of the history is recalled
- `bool tb_edit_context_is_overwriting(const tb_edit_context *context)`: Whether typing replaces what is under the cursor
- `void tb_edit_actions_define(tb_keymap *keymap)`: Define every standard action in a keymap, each acting on the #tb_edit_context it is invoked with
- `void tb_edit_actions_bind_emacs(tb_keymap *keymap)`: Define the standard actions
- `const char *tb_edit_signal_name(tb_edit_signal signal)`: Name a signal

### `badger/window_keys.h`

Keystrokes from a window: its key events and the text it types made into the #tb_keystroke values a keymap takes, as tb_keystroke_from_terminal() makes them of a terminal's keys, so that a GUI's line editor, a GUI REPL and a terminal's are driven by the same keymaps and edit actions (badger/edit_actions.h).

- `bool tb_window_keys_down(keys, key, modifiers, keystroke)`: The keystroke of a key that went down
- `size_t tb_window_keys_text(keys, text, keystrokes, capacity)`: The keystrokes of text a window typed
- `size_t tb_window_keys_feed(keys, event, keystrokes, capacity)`: The keystrokes of a window event

### `badger/ruby_repl.h`

The Ruby REPL: Ruby typed an entry at a time, evaluated in a script state, and its value printed, with Emacs's keys, a history kept in a file, completion of Ruby's names, colors, and entries of several lines.

- `tb_script_result tb_ruby_repl_create(const tb_ruby_repl_options *options, tb_ruby_repl **repl)`: Make a REPL
- `void tb_ruby_repl_destroy(tb_ruby_repl *repl)`: Destroy a REPL
- `int tb_ruby_repl_run(tb_ruby_repl *repl, tb_terminal *terminal, tb_terminal_error *error)`: Read and evaluate entries from a terminal until the input ends, Ctrl+D on an empty entry
- `int tb_ruby_repl_run_plain(tb_ruby_repl *repl, tb_line_reader *reader, void *context)`: Read and evaluate entries from a pipe or a file
- `tb_edit_signal tb_ruby_repl_key(tb_ruby_repl *repl, const tb_keystroke *key)`: Hand the REPL a keystroke
- `bool tb_ruby_repl_submit(tb_ruby_repl *repl, tb_text entry)`: Evaluate an entry as Enter does, but not from the buffer
- `bool tb_ruby_repl_add_command(tb_ruby_repl *repl, const tb_ruby_repl_command *command)`: Add a command
- `void tb_ruby_repl_write(tb_ruby_repl *repl, tb_script_stream stream, tb_text text)`: Write to the REPL's console
- `void tb_ruby_repl_end(tb_ruby_repl *repl, int status)`: End the REPL
- `bool tb_ruby_repl_ended(const tb_ruby_repl *repl)`: Whether the REPL has ended
- `int tb_ruby_repl_exit_status(const tb_ruby_repl *repl)`: The exit status the REPL ended with
- `const char *tb_ruby_repl_prompt(const tb_ruby_repl *repl, size_t line)`: The prompt for a line of the entry being typed
- `tb_script_session *tb_ruby_repl_session(const tb_ruby_repl *repl)`: The session the entries run in
- `tb_edit_buffer *tb_ruby_repl_buffer(const tb_ruby_repl *repl)`: The REPL's edit buffer
- `tb_edit_context *tb_ruby_repl_context(const tb_ruby_repl *repl)`: The REPL's edit context, over its buffer, history and completion
- `tb_line_history *tb_ruby_repl_history(const tb_ruby_repl *repl)`: The REPL's history
- `tb_completion *tb_ruby_repl_completion(const tb_ruby_repl *repl)`: The REPL's completion, whose source "ruby" gives Ruby's names
- `tb_keymap *tb_ruby_repl_keymap(const tb_ruby_repl *repl)`: The REPL's keymap
- `size_t tb_ruby_repl_word(tb_text text, size_t cursor, void *user)`: Find the word before a cursor as Ruby's names are written

### `badger/ruby_repl_view.h`

The Ruby REPL in a GUI: a transcript of what was entered and printed, over a field Ruby is typed in, with the REPL's keys, completion, history and colors, and entries run on a thread of their own.

- `tb_script_result tb_ruby_repl_view_create(parent, options, view)`: Make a view in a widget
- `void tb_ruby_repl_view_destroy(tb_ruby_repl_view *view)`: Destroy a view
- `tb_widget tb_ruby_repl_view_widget(const tb_ruby_repl_view *view)`: The widget a view is
- `tb_widget tb_ruby_repl_view_input(const tb_ruby_repl_view *view)`: The input: the widget to give the focus to
- `tb_widget tb_ruby_repl_view_transcript(const tb_ruby_repl_view *view)`: The transcript, a read-only text box
- `tb_ruby_repl *tb_ruby_repl_view_repl(const tb_ruby_repl_view *view)`: The view's REPL
- `tb_edit_signal tb_ruby_repl_view_key(tb_ruby_repl_view *view, const tb_keystroke *key)`: Hand the view a keystroke
- `void tb_ruby_repl_view_paste(tb_ruby_repl_view *view, tb_text text)`: Paste text into the input
- `void tb_ruby_repl_view_poll(tb_ruby_repl_view *view)`: Take what the view's thread wrote into the transcript
- `bool tb_ruby_repl_view_running(tb_ruby_repl_view *view)`: Whether an entry is running
- `bool tb_ruby_repl_view_reading(tb_ruby_repl_view *view)`: Whether the entry running waits for a line
- `void tb_ruby_repl_view_interrupt(tb_ruby_repl_view *view)`: Interrupt the entry running
- `bool tb_ruby_repl_view_wait(tb_ruby_repl_view *view, double seconds)`: Wait until no entry runs
- `bool tb_ruby_repl_view_ended(const tb_ruby_repl_view *view, int *status)`: Whether the REPL has ended, by `exit`, `.exit`
- `bool tb_ruby_repl_view_wants_escape(tb_ruby_repl_view *view)`: Whether Escape is the view's
- `void tb_ruby_repl_view_default_palette(bool dark, tb_vec4 *palette)`: The view's own palette

## The toolchain

What the `badger` command line is made of.

### `badger/host.h`

The host: an application that shows the scenes registered with it on a home screen, plays the one the player chooses, and gives every scene the same shell of pause, options, return home and exit, with fades between them.

- `tb_renderer *tb_host_context_renderer(tb_host_context *context)`: The renderer
- `tb_window *tb_host_context_window(tb_host_context *context)`: The window
- `tb_window_system *tb_host_context_window_system(tb_host_context *context)`: The window's system
- `tb_settings *tb_host_context_settings(tb_host_context *context)`: The settings registry
- `const tb_engine_settings *tb_host_context_engine_settings(tb_host_context *context)`: The engine's settings, by field
- `tb_mixer *tb_host_context_mixer(tb_host_context *context)`: The mixer the host plays to the audio device, opened at the first call
- `void tb_host_context_release_clip(tb_host_context *context, tb_mixer_clip *clip)`: Give the host a clip of the mixer to destroy once no voice plays it
- `tb_gamepad_system *tb_host_context_gamepads(tb_host_context *context)`: The gamepads, polled by the host once a frame
- `const tb_font_catalog *tb_host_context_fonts(tb_host_context *context)`: The fonts of the engine's catalog
- `tb_vfs *tb_host_context_files(tb_host_context *context)`: The scene's files
- `const tb_host_entry *tb_host_context_entry(tb_host_context *context)`: The scene's entry
- `const tb_host_launch *tb_host_context_launch(tb_host_context *context)`: What the host's command line asked of the scenes
- `const char *tb_host_context_name(const tb_host_context *context)`: The host's name
- `void tb_host_context_set_camera(tb_host_context *context, const tb_camera *camera)`: The camera the frame is drawn from
- `void tb_host_context_set_clear(tb_host_context *context, tb_vec4 color)`: The color behind everything
- `void tb_host_context_set_whole_window(tb_host_context *context, bool whole)`: Lay the scene out as a tool is, in logical pixels over the whole window
- `void tb_host_context_log(tb_host_context *context, const char *format, ...)`: Write a line to standard output, after "<host>: <scene>: ", such as "badger: lighting: "
- `void tb_host_context_return_home(tb_host_context *context)`: Go back to the home screen, after this frame
- `tb_gui *tb_host_context_create_gui(tb_host_context *context)`: A GUI made as the host makes its own
- `void tb_host_context_draw_gui(tb_host_context *context, tb_gui *gui, const tb_host_time *time)`: Lay out and draw a GUI made by tb_host_context_create_gui() over the scene's viewport
- `void tb_host_context_destroy_gui(tb_host_context *context, tb_gui *gui)`: Destroy a GUI made by tb_host_context_create_gui()
- `void tb_host_settings_add(tb_settings *settings, tb_host_settings *host)`: Add the `demo` family and its settings to a registry
- `int tb_host_run(const tb_host_options *options)`: Open a window as the settings describe it, a renderer on it, the shell and the game loop
- `int tb_host_main(const tb_host_program *program, int count, char **values)`: A host application's main
- `int tb_host_play(const tb_host_game *game, int count, char **values)`: A game's main

### `badger/host_kit.h`

The host's kit for developer scenes: what the engine's developer demos draw with, and the adapter that makes each a scene of the host (badger/host.h).

- `bool tb_host_kit_shapes_create(tb_host_kit *kit, void **state)`: A kit scene's create for the shapes
- `void tb_host_kit_shapes_draw(tb_host_kit *kit, void *state, const tb_host_kit_frame *frame)`: A kit scene's draw for the shapes, lit, at the frame's time
- `void tb_host_kit_shapes_destroy(tb_host_kit *kit, void *state)`: A kit scene's destroy for the shapes
- `bool tb_host_kit_shader(kit, path, source, entry, stage, shader)`: Make a shader for the device's backend from HLSL in memory
- `tb_rhi_graphics_pipeline_desc tb_host_kit_pipeline_desc(const tb_host_kit *kit)`: A graphics pipeline's description that draws in the renderer's scene pass
- `bool tb_host_kit_pipeline(kit, path, source, desc, pipeline)`: A pipeline from one source's MainVS and MainPS, the shaders released

### `badger/tool.h`

A command-line tool project, run: its `main.rb` loaded and its `main(args)` called (decisions 0009 and 0010); and its tests run.

- `int tb_tool_run(const tb_tool_options *options)`: Run a tool project
- `int tb_tool_run_package(const tb_tool_package_options *options)`: Run a tool from its package
- `int tb_tool_test(const tb_tool_test_options *options)`: Run a tool project's tests

### `badger/build.h`

A tool project shipped as one native program: what `badger build` does (decision 0022, docs/badger-build.md).

- `int tb_build_run(const tb_build_options *options)`: Build a tool project to ship
- `const char *tb_build_host_target(void)`: The host's target

### `badger/project_build.h`

A project in C built, run, tested and packaged: what `badger build`, `badger run`, `badger test`, `badger package` and `badger upgrade` do in one (decisions 0056 and 0059, docs/projects.md).

- `int tb_project_build(const tb_project_build_options *options, char **program)`: Build a project's program and its tests
- `int tb_project_run(options, arguments, argument_count)`: Build a project, then run its program and wait for it to end
- `int tb_project_test(options, tests)`: Build a project, then run its tests
- `int tb_project_upgrade(const tb_project_build_options *options)`: Move a project to another engine than the one it is built with
- `int tb_project_package(const tb_project_package_options *options, char **archive)`: Package a project's program for people to download and run on systems like this one

### `badger/project_new.h`

A new project, planned and written: every value it needs, the defaults derived from what is given, each checked, and the files of its fixed layout written at once (decision 0010, `docs/badger-new.md`).

- `tb_project_plan *tb_project_plan_create(const tb_project_plan_options *options)`: Make a plan with every field at its default
- `void tb_project_plan_destroy(tb_project_plan *plan)`: Release a plan
- `bool tb_project_plan_set(plan, field, value, message, capacity)`: Give a field a value, checked by its rule
- `const char *tb_project_plan_get(tb_project_plan *plan, tb_project_field field)`: A field's value
- `bool tb_project_plan_given(const tb_project_plan *plan, tb_project_field field)`: Whether a field was given a value
- `bool tb_project_plan_check(plan, field, message, capacity)`: Check a field's value as it stands, a derived one included
- `bool tb_project_plan_check_destination(tb_project_plan *plan, char *message, size_t capacity)`: Check where the project is to be made
- `bool tb_project_plan_reuses_repository(tb_project_plan *plan)`: Whether the destination holds a repository already
- `bool tb_project_plan_makes_repository(tb_project_plan *plan)`: Whether the plan makes a repository
- `tb_project_repository tb_project_plan_repository(plan, message, capacity)`: What the plan does about a repository
- `size_t tb_project_plan_files(tb_project_plan *plan, const char **names, size_t capacity)`: The files a plan writes, relative to its directory, in the order they are written
- `void tb_project_plan_set_examples(tb_project_plan *plan, bool examples)`: Leave the examples out
- `bool tb_project_plan_examples(const tb_project_plan *plan)`: Whether the plan writes the examples
- `const char *tb_project_plan_file_text(tb_project_plan *plan, const char *name)`: The text a plan writes into one of its files
- `tb_project_write_result tb_project_plan_write(plan, message, capacity)`: Write the project
- `tb_project_publish_result tb_project_plan_publish(plan, message, capacity)`: Put a project that was written on its forge
- `const char *tb_project_field_flag(tb_project_field field)`: A field's flag
- `const char *tb_project_field_label(tb_project_field field)`: A field's label
- `bool tb_project_field_asked(tb_project_field field)`: Whether a field is asked for when it was not given
- `const char *tb_project_type_summary(const char *type)`: The type's description

### `badger/naming.h`

The names a project is known by, made sane from a display name: its binary and directory, its reverse-DNS identifier and its module path (decision 0010, `docs/badger-new.md`).

- `tb_name_result tb_name_check_binary(const char *name)`: Check a binary name
- `tb_name_result tb_name_binary_from(const char *display, char *buffer, size_t capacity)`: Derive a binary name from a display name
- `bool tb_name_binary_for(const char *display, const char *type, char *buffer, size_t capacity)`: Derive a binary name from any display name whatever, by one rule that anyone can work out
- `bool tb_name_display_from_directory(const char *directory, char *buffer, size_t capacity)`: Derive a display name from a directory's name
- `tb_name_result tb_name_handle_from(const char *publisher, char *buffer, size_t capacity)`: Derive a handle
- `tb_name_result tb_name_identifier(handle, binary, buffer, capacity)`: Make an identifier, `io.github.<handle>.<binary, lowercase>`
- `tb_name_result tb_name_module(handle, binary, buffer, capacity)`: Make a module path, `github.com/<handle>/<binary, lowercase>`
- `tb_name_result tb_name_namespace(const char *binary, char *buffer, size_t capacity)`: Make the project's Ruby namespace, the constant every class of it lives under (decision 0011), from its...
- `tb_name_result tb_name_check_identifier(const char *identifier)`: Check an identifier
- `tb_name_result tb_name_check_module(const char *module)`: Check a module path, by Go's rules for a fetchable path, all lowercase
- `const char *tb_name_result_name(tb_name_result result)`: Say what a result means

### `badger/license.h`

Licenses named by SPDX identifiers, checked, with suggestions for one mistyped.

- `tb_license_result tb_license_check(const char *license)`: Check a license
- `size_t tb_license_suggest(const char *license, const char **suggestions, size_t capacity)`: The identifiers nearest one that is not known
- `size_t tb_license_count(void)`: The number of identifiers known
- `const char *tb_license_at(size_t index)`: An identifier known, in order
- `const char *tb_license_result_name(tb_license_result result)`: Say what a result means

### `badger/semver.h`

Semantic versions, rigidly checked: `MAJOR.MINOR.PATCH`, with an optional pre-release and build, as Semantic Versioning 2.0.0 defines them.

- `tb_semver_result tb_semver_parse(const char *text, tb_semver *version, size_t *error_at)`: Read a semantic version
- `bool tb_semver_is_valid(const char *text)`: Whether text is a semantic version
- `int tb_semver_compare(const tb_semver *left, const tb_semver *right)`: Order two versions by precedence
- `const char *tb_semver_result_name(tb_semver_result result)`: Say what a result means

### `badger/engine_version.h`

Which engine a project is built with, as its manifest's `engine` and `badger`'s `--engine` say it: the newest release, one release, one commit, or a directory that has one.

- `tb_engine_version tb_engine_version_read(const char *text)`: Read what text says of an engine

### `badger/vcs.h`

Version control, through backends: a function table for each system, chosen by name, as `badger new --vcs` chooses one.

- `tb_vcs_registry *tb_vcs_registry_create(void)`: Make a registry that holds the built-in backends, `git` and `none`
- `void tb_vcs_registry_destroy(tb_vcs_registry *registry)`: Release a registry
- `void tb_vcs_register(tb_vcs_registry *registry, const tb_vcs_backend *backend)`: Add a backend
- `const tb_vcs_backend *tb_vcs_find(const tb_vcs_registry *registry, const char *name)`: Find a backend by name
- `size_t tb_vcs_count(const tb_vcs_registry *registry)`: The number of backends
- `const tb_vcs_backend *tb_vcs_at(const tb_vcs_registry *registry, size_t index)`: A backend, in the order they were registered
- `const tb_vcs_backend *tb_vcs_git(void)`: The built-in git backend
- `const tb_vcs_backend *tb_vcs_none(void)`: The built-in backend that makes no repository

### `badger/forge.h`

A forge: a service that hosts repositories, as GitHub does, as a table of what a new project asks of one.

- `const tb_forge *tb_forge_github(void)`: The built-in forge, GitHub, through `gh` found on PATH

### `badger/dependencies.h`

A project's dependencies on packages: read from its manifest, versioned by git tags, fetched into a cache, chosen by minimal version selection, pinned in `badger.lock`, and checked against a checksum of their source (decision 0036).

- `const char *tb_dependencies_result_name(tb_dependencies_result result)`: Name a result
- `void tb_dependencies_manifest_from_document(document, manifest)`: Read a manifest's packages from a project document of the data model (`badger-project`)
- `tb_dependencies_result tb_dependencies_manifest_read(registry, text, length, file_name, manifest, diagnostics)`: Read a manifest from the text of a `project.json`
- `void tb_dependencies_manifest_release(tb_dependency_manifest *manifest)`: Release what a manifest holds
- `tb_dependencies_result tb_dependencies_manifest_set(document, dependency)`: Add a dependency to a project document
- `bool tb_dependencies_manifest_remove(tb_data_document *document, const char *module)`: Take a dependency out of a project document, from every scope
- `bool tb_dependencies_tag_version(const char *tag, const char *directory, tb_semver *version)`: Whether a tag is a version of a package
- `bool tb_dependencies_tag_name(directory, version, buffer, capacity)`: The tag of a version of a package
- `tb_dependencies_result tb_dependencies_split_module(module, source, repository, repository_capacity, directory, directory_capacity, message, message_capacity)`: Split a module path into its repository and the package's directory in it
- `bool tb_dependencies_repository_url(const char *repository, char *buffer, size_t capacity)`: The URL `badger` fetches a repository from
- `tb_dependency_git *tb_dependencies_git_create(const tb_vcs_backend *backend, const char *store)`: Make a source that runs the developer's own `git` through a version-control backend
- `void tb_dependencies_git_destroy(tb_dependency_git *git)`: Release a git source
- `const tb_dependency_source *tb_dependencies_git_source(tb_dependency_git *git)`: A git source's table
- `tb_dependency_memory *tb_dependencies_memory_create(void)`: Make an empty source in memory
- `void tb_dependencies_memory_destroy(tb_dependency_memory *memory)`: Release a source in memory
- `void tb_dependencies_memory_add_file(memory, repository, commit, path, text, executable)`: Put a file into a repository at a commit, making both when they are new
- `void tb_dependencies_memory_add_tag(memory, repository, tag, commit)`: Tag a commit of a repository
- `size_t tb_dependencies_memory_calls(const tb_dependency_memory *memory)`: How many times the source has been asked anything
- `const tb_dependency_source *tb_dependencies_memory_source(tb_dependency_memory *memory)`: A source in memory's table
- `void tb_dependencies_hash_content(bytes, length, digest)`: Hash a file's bytes for a checksum, the same on every platform
- `tb_dependencies_result tb_dependencies_checksum_files(files, count, checksum)`: The checksum of a package's files
- `tb_dependencies_result tb_dependencies_checksum_directory(directory, executable, context, checksum, message, message_capacity)`: The checksum of a directory's files
- `tb_dependencies_result tb_dependencies_select(root, graph, options, selection, message, capacity)`: Select a version of every package a root needs
- `void tb_dependencies_selection_destroy(tb_dependency_selection *selection)`: Release a selection
- `size_t tb_dependencies_selection_count(const tb_dependency_selection *selection)`: Packages selected
- `const tb_dependency_selected *tb_dependencies_selection_at(selection, index)`: A package selected, in the order of module paths
- `const tb_dependency_selected *tb_dependencies_selection_find(selection, module)`: A package selected, by module path
- `tb_dependency_lock *tb_dependencies_lock_create(void)`: Make an empty lock
- `void tb_dependencies_lock_destroy(tb_dependency_lock *lock)`: Release a lock
- `void tb_dependencies_lock_put(tb_dependency_lock *lock, const tb_dependency_locked *package)`: Pin a package
- `bool tb_dependencies_lock_remove(tb_dependency_lock *lock, const char *module)`: Take a package out of a lock
- `size_t tb_dependencies_lock_count(const tb_dependency_lock *lock)`: Packages pinned
- `const tb_dependency_locked *tb_dependencies_lock_at(lock, index)`: A package pinned, in the order of module paths
- `const tb_dependency_locked *tb_dependencies_lock_find(lock, module)`: A package pinned, by module path
- `bool tb_dependencies_lock_equal(const tb_dependency_lock *left, const tb_dependency_lock *right)`: Whether two locks pin the same packages to the same versions, commits, checksums, kinds and links
- `tb_dependencies_result tb_dependencies_lock_read(text, length, lock, message, capacity)`: Read a lock from its text
- `tb_dependencies_result tb_dependencies_lock_write(lock, sink)`: Write a lock as its file
- `tb_dependencies_result tb_dependencies_home(char *buffer, size_t capacity)`: Where `badger` keeps what it has for its user
- `tb_dependencies_result tb_dependencies_cache_find(cache, repository, commit, tree, capacity)`: Find a commit's tree of a repository in the cache
- `tb_dependencies_result tb_dependencies_cache_fill(cache, source, repository, commit, tree, capacity, message, message_capacity)`: Put a commit's tree of a repository into the cache, from a source, unless it is there already
- `tb_dependencies_result tb_dependencies_cache_checksum(cache, repository, commit, directory, checksum, message, message_capacity)`: The checksum of a package whose commit is in the cache, from the bytes there and the executable files the...
- `tb_dependencies_result tb_dependencies_cache_verify(cache, repository, commit, directory, expected, message, message_capacity)`: Check a package in the cache against the checksum a lock holds for it
- `tb_dependencies_result tb_dependencies_resolve(directory, options, resolution, message, capacity)`: Leave a project resolved
- `void tb_dependencies_resolution_destroy(tb_dependencies_resolution *resolution)`: Release a resolution
- `size_t tb_dependencies_resolution_count(const tb_dependencies_resolution *resolution)`: Packages of a resolution, those removed from the lock included
- `const tb_dependency_resolved *tb_dependencies_resolution_at(resolution, index)`: A package of a resolution, in the order of module paths
- `bool tb_dependencies_resolution_lock_written(const tb_dependencies_resolution *resolution)`: Whether the resolution wrote the lock, because it changed

### `badger/doc.h`

Documentation of a project's Ruby, as `go doc` gives Go's: an index of what the project declares, each with its doc comment, looked up by name, and rendered for a terminal or as JSON.

- `tb_doc_index *tb_doc_index_create(void)`: Make an empty index
- `void tb_doc_index_destroy(tb_doc_index *index)`: Release an index, its entries and their strings
- `void tb_doc_index_set_project(tb_doc_index *index, const tb_doc_project *project)`: Say who the project is
- `const tb_doc_project *tb_doc_index_project(const tb_doc_index *index)`: Who the project is
- `tb_doc_result tb_doc_index_add_source(index, file, source, length)`: Read one Ruby source into the index
- `tb_doc_result tb_doc_index_load_project(tb_doc_index *index, const char *directory)`: Read a project into the index
- `size_t tb_doc_index_count(const tb_doc_index *index)`: How many entries the index has
- `const tb_doc_entry *tb_doc_index_at(const tb_doc_index *index, size_t position)`: One entry, in the order the files were read and, in each, the order of the source
- `size_t tb_doc_index_problem_count(const tb_doc_index *index)`: How many files the index could not read
- `const tb_doc_problem *tb_doc_index_problem_at(const tb_doc_index *index, size_t position)`: One file the index could not read
- `tb_doc_lookup_result tb_doc_lookup(index, query, include_unexported, candidates, capacity, count)`: Find what a query names, in go doc's forms
- `char *tb_doc_render_project(index, options, length)`: Render the project's summary
- `char *tb_doc_render_entry(index, entry, options, length)`: Render one entry
- `char *tb_doc_render_source(const tb_doc_index *index, const tb_doc_entry *entry, size_t *length)`: Render an entry's source
- `char *tb_doc_render_json(const tb_doc_index *index, bool include_unexported, size_t *length)`: Render the index as JSON
- `const char *tb_doc_kind_name(tb_doc_kind kind)`: Name a kind for a message or JSON
- `const char *tb_doc_result_name(tb_doc_result result)`: Name a result for a log or a message, such as "syntax error"

### `badger/ruby_format.h`

The Ruby formatter: Ruby source in one fixed layout and one spelling of each thing, as gofmt does for Go, and the style rules that it cannot fix, reported.

- `tb_ruby_format_result tb_ruby_format_source(file, source, length, output)`: Format Ruby source
- `void tb_ruby_format_destroy(tb_ruby_format_output *output)`: Release an output, its text and its diagnostics
- `const char *tb_ruby_format_text(const tb_ruby_format_output *output, size_t *length)`: The output's text
- `bool tb_ruby_format_changed(const tb_ruby_format_output *output)`: Whether the text differs from the source, byte for byte
- `size_t tb_ruby_format_diagnostic_count(const tb_ruby_format_output *output)`: How many diagnostics the output has
- `const tb_ruby_format_diagnostic *tb_ruby_format_diagnostic_at(output, index)`: One diagnostic, in the order of the text
- `const char *tb_ruby_format_result_name(tb_ruby_format_result result)`: Name a result for a log or a message, such as "syntax error"
- `char *tb_ruby_format_diff(path, before, before_length, after, after_length, length)`: Write a unified diff of two texts
- `bool tb_ruby_format_selects(const char *path)`: Whether the format applies to a file, by its path relative to a project's root
- `tb_fs_result tb_ruby_format_tree(root, options, report)`: Format every Ruby file of a project's tree
- `size_t tb_ruby_format_report_count(const tb_ruby_format_report *report)`: How many files a report holds
- `const tb_ruby_format_file *tb_ruby_format_report_file(report, index)`: One file of a report, in order of path
- `void tb_ruby_format_report_destroy(tb_ruby_format_report *report)`: Release a report and its files

## The foundation

Memory, containers, text and the platform, under everything else.

### `badger/language.h`

What C and C++ spell differently, spelled once.

### `badger/memory.h`

The engine's memory allocation functions.

- `void *tb_malloc(size_t size)`: Allocate uninitialized memory
- `void *tb_calloc(size_t count, size_t size)`: Allocate a zero-filled array
- `void *tb_realloc(void *memory, size_t size)`: Change the size of a block, moving it if necessary
- `void *tb_realloc_array(void *memory, size_t count, size_t size)`: Change the size of an array, checking the element arithmetic
- `void tb_free(void *memory)`: Release a block
- `void *tb_try_malloc(size_t size)`: Allocate uninitialized memory
- `void *tb_try_calloc(size_t count, size_t size)`: Allocate a zero-filled array
- `void *tb_try_realloc(void *memory, size_t size)`: Change the size of a block
- `void *tb_try_realloc_array(void *memory, size_t count, size_t size)`: Change the size of an array
- `void *tb_aligned_alloc(size_t alignment, size_t size)`: Allocate uninitialized memory at a chosen alignment
- `void *tb_try_aligned_alloc(size_t alignment, size_t size)`: Allocate aligned memory
- `void tb_aligned_free(void *memory)`: Release a block from tb_aligned_alloc() or tb_try_aligned_alloc()
- `size_t tb_memory_allocation_count(void)`: Number of blocks currently allocated and not yet freed
- `size_t tb_memory_allocations_made(void)`: Number of blocks allocated since the process started, whether or not they were freed since
- `void tb_memory_get_original_functions(tb_memory_functions *functions)`: Get the engine's built-in memory functions
- `void tb_memory_get_functions(tb_memory_functions *functions)`: Get the memory functions currently in use
- `bool tb_memory_set_functions(const tb_memory_functions *functions)`: Replace the memory functions used by every allocation in the engine
- `void tb_memory_set_failure_handler(tb_memory_failure_handler *handler, void *context)`: Replace what happens when a fail-fast allocation cannot be satisfied

### `badger/allocator.h`

An allocator that is passed to the object that uses it.

- `tb_allocator tb_allocator_heap(void)`: The engine's allocation functions (memory.h) as an allocator
- `tb_allocator tb_allocator_resolve(const tb_allocator *allocator)`: Copy an allocator
- `void *tb_allocator_alloc(const tb_allocator *allocator, size_t size, size_t alignment)`: Allocate uninitialized memory from an allocator
- `void *tb_allocator_calloc(allocator, count, size, alignment)`: Allocate a zero-filled array from an allocator
- `void *tb_allocator_realloc(allocator, memory, old_size, new_size, alignment)`: Change the size of a block, moving it if necessary
- `void tb_allocator_free(allocator, memory, size, alignment)`: Release a block
- `void tb_allocator_free_array(allocator, memory, count, size, alignment)`: Release an array from tb_allocator_calloc()
- `void *tb_allocator_try_alloc(const tb_allocator *allocator, size_t size, size_t alignment)`: Allocate uninitialized memory
- `void *tb_allocator_try_calloc(allocator, count, size, alignment)`: Allocate a zero-filled array
- `void *tb_allocator_try_realloc(allocator, memory, old_size, new_size, alignment)`: Change the size of a block

### `badger/arena.h`

Arena allocation: objects that share a lifetime, released together.

- `tb_arena *tb_arena_create_reserved(size_t reserve_size)`: Reserve a contiguous arena and commit pages only as needed
- `tb_arena *tb_arena_try_create_reserved(size_t reserve_size)`: Fallible form of tb_arena_create_reserved
- `void tb_arena_set_commit_retention(tb_arena *arena, size_t bytes)`: Set the committed-byte retention limit for the next reset
- `size_t tb_arena_reserved_size(const tb_arena *arena)`: Return reserved virtual bytes including bookkeeping and the guard page
- `size_t tb_arena_committed_size(const tb_arena *arena)`: Return committed bytes including bookkeeping, excluding the guard page
- `tb_arena *tb_arena_create(size_t chunk_size)`: Create an arena that grows
- `tb_arena *tb_arena_try_create(size_t chunk_size)`: Create an arena that grows
- `tb_arena *tb_arena_create_fixed(void *buffer, size_t size)`: Create an arena inside a buffer
- `void tb_arena_destroy(tb_arena *arena)`: Destroy an arena and release every object allocated from it
- `void *tb_arena_alloc(tb_arena *arena, size_t size, size_t alignment)`: Allocate uninitialized memory from an arena
- `void *tb_arena_calloc(tb_arena *arena, size_t count, size_t size, size_t alignment)`: Allocate a zero-filled array from an arena
- `void *tb_arena_try_alloc(tb_arena *arena, size_t size, size_t alignment)`: Allocate uninitialized memory
- `void *tb_arena_try_calloc(tb_arena *arena, size_t count, size_t size, size_t alignment)`: Allocate a zero-filled array
- `void tb_arena_reset(tb_arena *arena)`: Release every object in an arena and keep its memory for reuse
- `tb_arena_mark tb_arena_get_mark(const tb_arena *arena)`: Remember the arena's current position
- `void tb_arena_rewind(tb_arena *arena, tb_arena_mark mark)`: Release every object allocated since a mark was taken
- `tb_allocator tb_arena_allocator(tb_arena *arena)`: Get an allocator (allocator.h) that allocates from an arena
- `size_t tb_arena_capacity(const tb_arena *arena)`: Bytes the arena holds for objects, in use or not, across every chunk
- `size_t tb_arena_remaining(const tb_arena *arena)`: Bytes left in the chunk the arena is filling

### `badger/pool.h`

A pool: objects of one size, allocated and freed one at a time in constant time.

- `tb_pool *tb_pool_create(const tb_pool_options *options)`: Create an empty pool
- `void tb_pool_destroy(tb_pool *pool)`: Destroy a pool, every object in it
- `void *tb_pool_alloc(tb_pool *pool)`: Allocate an object
- `void *tb_pool_try_alloc(tb_pool *pool)`: Allocate an object
- `void tb_pool_free(tb_pool *pool, void *object)`: Free an object, making its slot available to the next allocation
- `void tb_pool_reset(tb_pool *pool)`: Free every object in a pool at once
- `size_t tb_pool_count(const tb_pool *pool)`: The number of live objects
- `size_t tb_pool_capacity(const tb_pool *pool)`: The number of objects the pool's blocks hold, live or not

### `badger/memory_debug.h`

Memory functions that check how memory is used.

- `void tb_memory_debug_get_functions(tb_memory_functions *functions)`: Get the checking functions
- `bool tb_memory_debug_set_underlying(const tb_memory_functions *functions)`: Choose the functions that the checking functions allocate with
- `bool tb_memory_debug_reset(void)`: Forget everything that has been counted and numbered
- `const char *tb_memory_debug_set_label(const char *label)`: Label the blocks that the calling thread allocates from now on
- `tb_memory_debug_site tb_memory_debug_set_site(tb_memory_debug_site site)`: Set the source location for subsequent allocations on this thread
- `void tb_memory_debug_visit(tb_memory_debug_visitor *visitor, void *context)`: Call a function for every block that is allocated, oldest first
- `void tb_memory_debug_get_statistics(tb_memory_debug_statistics *statistics)`: Get the counts
- `void tb_memory_debug_report(void)`: Write what is allocated to stderr
- `void tb_memory_debug_set_handler(tb_memory_debug_handler *handler, void *context)`: Replace what happens when the checking functions find a fault
- `void tb_memory_debug_check(void)`: Look at the guard bytes of every allocated block
- `void tb_memory_debug_watch(uint64_t number)`: Stop the process when the block with a number is allocated

### `badger/virtual_memory.h`

Native address-space reservations and page commitment.

- `tb_vm_info tb_vm_get_info(void)`: Query page geometry
- `tb_vm_result tb_vm_reserve(size_t size, tb_vm_region *region)`: Reserve inaccessible address space, rounded up to whole pages
- `tb_vm_result tb_vm_commit(tb_vm_region *region, size_t offset, size_t size)`: Make a regular reservation's pages readable/writable
- `tb_vm_result tb_vm_decommit(tb_vm_region *region, size_t offset, size_t size)`: Discard contents and revoke access while retaining the address range
- `tb_vm_result tb_vm_release(tb_vm_region *region)`: Release an entire region and zero it on success
- `tb_vm_result tb_vm_allocate_large(size_t size, tb_vm_region *region)`: Reserve and commit explicit large pages in one operation
- `const char *tb_vm_result_name(tb_vm_result result)`: Name a result

### `badger/array.h`

A dynamic array: elements of one type, stored contiguously, growing as needed.

- `tb_array *tb_array_create(allocator, element_size, element_alignment)`: Create an empty array
- `tb_array *tb_array_copy(const tb_array *array, const tb_allocator *allocator)`: Create an array with the same elements as another
- `void tb_array_destroy(tb_array *array)`: Destroy an array and release its storage
- `size_t tb_array_length(const tb_array *array)`: Number of elements in the array
- `size_t tb_array_capacity(const tb_array *array)`: Number of elements the array can hold before it must grow
- `size_t tb_array_element_size(const tb_array *array)`: Bytes per element
- `void tb_array_reserve(tb_array *array, size_t capacity)`: Make room for at least `capacity` elements without changing the length
- `bool tb_array_try_reserve(tb_array *array, size_t capacity)`: Make room for at least `capacity` elements
- `void tb_array_resize(tb_array *array, size_t length)`: Change the number of elements
- `void tb_array_clear(tb_array *array)`: Remove every element and keep the storage for reuse
- `void tb_array_shrink_to_fit(tb_array *array)`: Give back the storage the array is not using
- `void *tb_array_at(const tb_array *array, size_t index)`: Get a pointer to an element
- `void *tb_array_data(const tb_array *array)`: Get a pointer to the first element of the contiguous storage
- `void tb_array_get(const tb_array *array, size_t index, void *element)`: Copy an element out of the array
- `void tb_array_put(tb_array *array, size_t index, const void *element)`: Overwrite an element
- `void *tb_array_push(tb_array *array, const void *element)`: Add an element at the end
- `void tb_array_append(tb_array *array, const void *elements, size_t count)`: Add several elements at the end
- `void tb_array_pop(tb_array *array, void *element)`: Remove the last element
- `void *tb_array_insert(tb_array *array, size_t index, const void *element)`: Add an element at an index, moving the elements from there on up by one
- `void tb_array_remove(tb_array *array, size_t index, void *element)`: Remove an element and keep the others in order
- `void tb_array_remove_unordered(tb_array *array, size_t index, void *element)`: Remove an element by moving the last element into its place
- `void *tb_array_at_sized(const tb_array *array, size_t index, size_t element_size)`: tb_array_at() with a check of the element size
- `void *tb_array_data_sized(const tb_array *array, size_t element_size)`: tb_array_data() with a check of the element size
- `void *tb_array_push_sized(tb_array *array, size_t element_size)`: Add an element at the end without initializing it

### `badger/list.h`

An intrusive doubly linked list: the links live inside the elements.

- `void tb_list_init(tb_list *list)`: Make a list empty
- `void tb_list_push_front(tb_list *list, tb_list_link *link)`: Add an element at the front of a list
- `void tb_list_push_back(tb_list *list, tb_list_link *link)`: Add an element at the back of a list
- `void tb_list_insert_before(tb_list_link *position, tb_list_link *link)`: Add an element just before another
- `void tb_list_insert_after(tb_list_link *position, tb_list_link *link)`: Add an element just after another
- `void tb_list_remove(tb_list_link *link)`: Remove an element from the list it is in, in constant time
- `tb_list_link *tb_list_pop_front(tb_list *list)`: Remove and return the front element
- `tb_list_link *tb_list_pop_back(tb_list *list)`: Remove and return the back element
- `bool tb_list_link_is_linked(const tb_list_link *link)`: Whether a link is in a list
- `bool tb_list_is_empty(const tb_list *list)`: Whether a list has no elements
- `size_t tb_list_length(const tb_list *list)`: Number of elements in a list, found by counting them
- `tb_list_link *tb_list_first(const tb_list *list)`: The front element
- `tb_list_link *tb_list_last(const tb_list *list)`: The back element
- `tb_list_link *tb_list_next(const tb_list *list, const tb_list_link *link)`: The element after another
- `tb_list_link *tb_list_previous(const tb_list *list, const tb_list_link *link)`: The element before another
- `size_t tb_list_to_array(const tb_list *list, tb_list_link **links, size_t capacity)`: Copy the links of a list into an array, front to back
- `void tb_list_append(tb_list *list, tb_list *other)`: Move every element of one list to the back of another, in constant time and keeping their order
- `void tb_list_reverse(tb_list *list)`: Reverse the order of the elements

### `badger/ring.h`

A ring: a sequence that grows and shrinks at both ends.

- `tb_ring *tb_ring_create(allocator, element_size, element_alignment)`: Create an empty ring
- `void tb_ring_destroy(tb_ring *ring)`: Destroy a ring and release its storage
- `size_t tb_ring_length(const tb_ring *ring)`: Number of elements in the ring
- `size_t tb_ring_capacity(const tb_ring *ring)`: Number of elements the ring can hold before it must grow
- `size_t tb_ring_element_size(const tb_ring *ring)`: Bytes per element
- `void tb_ring_reserve(tb_ring *ring, size_t capacity)`: Make room for at least `capacity` elements without changing the length
- `bool tb_ring_try_reserve(tb_ring *ring, size_t capacity)`: Make room for at least `capacity` elements
- `void tb_ring_shrink_to_fit(tb_ring *ring)`: Give back the storage the ring is not using
- `void tb_ring_clear(tb_ring *ring)`: Remove every element and keep the storage for reuse
- `void *tb_ring_push_back(tb_ring *ring, const void *element)`: Add an element at the back, after the last one
- `void *tb_ring_push_front(tb_ring *ring, const void *element)`: Add an element at the front, before the first one
- `void tb_ring_pop_back(tb_ring *ring, void *element)`: Remove the back element
- `void tb_ring_pop_front(tb_ring *ring, void *element)`: Remove the front element
- `void *tb_ring_at(const tb_ring *ring, size_t index)`: Get a pointer to an element
- `void tb_ring_get(const tb_ring *ring, size_t index, void *element)`: Copy an element out of the ring
- `void tb_ring_put(tb_ring *ring, size_t index, const void *element)`: Overwrite an element
- `void *tb_ring_insert(tb_ring *ring, size_t index, const void *element)`: Add an element at an index
- `void tb_ring_remove(tb_ring *ring, size_t index, void *element)`: Remove an element and keep the others in order
- `void tb_ring_rotate_left(tb_ring *ring, size_t count)`: Rotate the elements toward the front
- `void tb_ring_rotate_right(tb_ring *ring, size_t count)`: Rotate the elements toward the back
- `void *tb_ring_at_sized(const tb_ring *ring, size_t index, size_t element_size)`: tb_ring_at() with a check of the element size
- `void *tb_ring_push_back_sized(tb_ring *ring, size_t element_size)`: Add an element at the back without initializing it
- `void *tb_ring_push_front_sized(tb_ring *ring, size_t element_size)`: Add an element at the front without initializing it

### `badger/table.h`

A hash table: values found by key in constant time on average.

- `tb_table *tb_table_create(allocator, capacity_hint, hash, equal)`: Create an empty table
- `tb_table *tb_table_try_create(allocator, capacity_hint, hash, equal)`: Create an empty table as tb_table_create() does
- `tb_table *tb_table_copy(const tb_table *table, const tb_allocator *allocator)`: Create a table with the same entries as another
- `void tb_table_destroy(tb_table *table)`: Destroy a table
- `uint64_t tb_table_string_hash(const void *key)`: Hash function for keys that are NUL-terminated strings
- `bool tb_table_string_equal(const void *left, const void *right)`: Equality function for keys that are NUL-terminated strings
- `size_t tb_table_length(const tb_table *table)`: Number of entries in the table
- `void *tb_table_put(tb_table *table, const void *key, void *value)`: Store a value under a key, replacing any value already there
- `void *tb_table_get(const tb_table *table, const void *key)`: Get the value stored under a key
- `bool tb_table_find(const tb_table *table, const void *key, tb_table_entry *entry)`: Look a key up
- `bool tb_table_contains(const tb_table *table, const void *key)`: Whether a key is in the table
- `bool tb_table_remove(tb_table *table, const void *key, tb_table_entry *entry)`: Remove a key and its value
- `void tb_table_clear(tb_table *table)`: Remove every entry and keep the storage for reuse
- `void tb_table_visit(tb_table *table, tb_table_visitor *visitor, void *context)`: Call a function for every entry, in no particular order
- `size_t tb_table_to_array(const tb_table *table, tb_table_entry *entries, size_t capacity)`: Copy the entries of a table into an array, in no particular order
- `bool tb_table_next(const tb_table *table, size_t *cursor, tb_table_entry *entry)`: Step through the entries one at a time, in no particular order
- `void tb_table_reserve(tb_table *table, size_t capacity)`: Make room for at least `capacity` entries without growing again
- `bool tb_table_try_reserve(tb_table *table, size_t capacity)`: Make room for at least `capacity` entries
- `void tb_table_shrink_to_fit(tb_table *table)`: Give back the storage the table is not using
- `size_t tb_table_capacity(const tb_table *table)`: Number of entries the table can hold before it must grow

### `badger/set.h`

An unordered set: which things are members, answered in constant time.

- `tb_set *tb_set_create(allocator, capacity_hint, hash, equal)`: Create an empty set
- `tb_set *tb_set_copy(const tb_set *set, const tb_allocator *allocator)`: Create a set with the same members as another
- `void tb_set_destroy(tb_set *set)`: Destroy a set
- `uint64_t tb_set_string_hash(const void *member)`: Hash function for members that are NUL-terminated strings
- `bool tb_set_string_equal(const void *left, const void *right)`: Equality function for members that are NUL-terminated strings
- `size_t tb_set_length(const tb_set *set)`: Number of members in the set
- `bool tb_set_contains(const tb_set *set, const void *member)`: Whether something is a member of the set
- `bool tb_set_find(const tb_set *set, const void *member, const void **stored)`: Look a member up
- `bool tb_set_put(tb_set *set, const void *member)`: Add a member
- `bool tb_set_remove(tb_set *set, const void *member, const void **stored)`: Remove a member
- `void tb_set_clear(tb_set *set)`: Remove every member and keep the storage for reuse
- `void tb_set_visit(tb_set *set, tb_set_visitor *visitor, void *context)`: Call a function for every member, in no particular order
- `bool tb_set_next(const tb_set *set, size_t *cursor, const void **member)`: Step through the members one at a time, in no particular order
- `size_t tb_set_to_array(const tb_set *set, const void **members, size_t capacity)`: Copy the members of a set into an array, in no particular order
- `bool tb_set_equal(const tb_set *left, const tb_set *right)`: Whether two sets have the same members
- `bool tb_set_is_subset(const tb_set *left, const tb_set *right)`: Whether every member of `left` is also a member of `right`
- `bool tb_set_is_proper_subset(const tb_set *left, const tb_set *right)`: Whether `left` is a subset of `right` and `right` has a member more
- `tb_set *tb_set_union(const tb_set *left, const tb_set *right, const tb_allocator *allocator)`: The members of either set
- `tb_set *tb_set_intersection(left, right, allocator)`: The members of both sets
- `tb_set *tb_set_difference(left, right, allocator)`: The members of `left` that are not members of `right`
- `tb_set *tb_set_symmetric_difference(left, right, allocator)`: The members of exactly one of the sets
- `void tb_set_reserve(tb_set *set, size_t capacity)`: Make room for at least `capacity` members without growing again
- `bool tb_set_try_reserve(tb_set *set, size_t capacity)`: Make room for at least `capacity` members
- `void tb_set_shrink_to_fit(tb_set *set)`: Give back the storage the set is not using
- `size_t tb_set_capacity(const tb_set *set)`: Number of members the set can hold before it must grow

### `badger/bit.h`

A bit vector: a fixed number of bits with set operations.

- `tb_bit *tb_bit_create(const tb_allocator *allocator, size_t length)`: Create a bit vector with every bit clear
- `tb_bit *tb_bit_copy(const tb_bit *bits, const tb_allocator *allocator)`: Create a bit vector with the same length and bits as another
- `void tb_bit_destroy(tb_bit *bits)`: Destroy a bit vector
- `size_t tb_bit_length(const tb_bit *bits)`: Number of bits in the vector
- `size_t tb_bit_count(const tb_bit *bits)`: Number of bits that are set
- `bool tb_bit_get(const tb_bit *bits, size_t index)`: Read one bit
- `bool tb_bit_put(tb_bit *bits, size_t index, bool value)`: Write one bit
- `void tb_bit_set(tb_bit *bits, size_t begin, size_t end)`: Set every bit in a range
- `void tb_bit_clear(tb_bit *bits, size_t begin, size_t end)`: Clear every bit in a range
- `void tb_bit_flip(tb_bit *bits, size_t begin, size_t end)`: Invert every bit in a range
- `size_t tb_bit_find_set(const tb_bit *bits, size_t from)`: Find the first set bit at or after a position
- `size_t tb_bit_find_clear(const tb_bit *bits, size_t from)`: Find the first clear bit at or after a position
- `bool tb_bit_next_set(const tb_bit *bits, tb_bit_cursor *cursor, size_t *index)`: Step through the set bits of a vector, from the lowest to the highest
- `void tb_bit_visit(const tb_bit *bits, tb_bit_visitor *visitor, void *context)`: Call a function for every bit, from the first to the last
- `bool tb_bit_equal(const tb_bit *left, const tb_bit *right)`: Whether two vectors have the same bits set
- `bool tb_bit_is_subset(const tb_bit *left, const tb_bit *right)`: Whether every bit set in `left` is also set in `right`
- `bool tb_bit_is_proper_subset(const tb_bit *left, const tb_bit *right)`: Whether `left` is a subset of `right` and `right` has a bit more
- `void tb_bit_union(tb_bit *bits, const tb_bit *other)`: Union: also set every bit that is set in `other`
- `void tb_bit_intersection(tb_bit *bits, const tb_bit *other)`: Intersection
- `void tb_bit_difference(tb_bit *bits, const tb_bit *other)`: Difference
- `void tb_bit_symmetric_difference(tb_bit *bits, const tb_bit *other)`: Symmetric difference

### `badger/atom.h`

Atoms: strings stored once, so that equal strings are the same pointer.

- `tb_atom_table *tb_atom_table_create(const tb_allocator *allocator)`: Create an empty table
- `tb_atom_table *tb_atom_table_create_shared(const tb_allocator *allocator)`: Create an empty table that any number of threads may use at once
- `void tb_atom_table_destroy(tb_atom_table *table)`: Destroy a table and every atom in it
- `size_t tb_atom_table_count(const tb_atom_table *table)`: Number of distinct atoms in a table
- `const char *tb_atom_new(tb_atom_table *table, const char *bytes, size_t length)`: Intern a range of bytes
- `const char *tb_atom_string(tb_atom_table *table, const char *string)`: Intern a NUL-terminated string
- `const char *tb_atom_int(tb_atom_table *table, long long value)`: Intern the decimal form of an integer, such as `"-42"`
- `const char *tb_atom_find(const tb_atom_table *table, const char *bytes, size_t length)`: Look for an atom without creating it
- `size_t tb_atom_length(const char *atom)`: Number of bytes in an atom, not counting its terminator
- `uint64_t tb_atom_hash(const char *atom)`: The hash of an atom's bytes

### `badger/sort.h`

Sorting arrays, and finding a place in a sorted one.

- `void tb_sort(elements, count, size, compare, context)`: Sort an array in place
- `void tb_sort_stable(elements, count, size, compare, context, allocator)`: Sort an array, keeping equal elements in the order they had
- `size_t tb_sort_lower_bound(elements, count, size, key, compare, context)`: Find where a key belongs in a sorted array

### `badger/hash.h`

Hash functions for the keys of hashed collections.

- `uint64_t tb_hash_bytes(const void *bytes, size_t length)`: Hash a range of bytes with XXH64, the 64-bit function of xxHash, seeded with zero
- `uint64_t tb_hash_string(const char *string)`: Hash a NUL-terminated string, not including its terminator
- `uint64_t tb_hash_u64(uint64_t value)`: Hash a 64-bit integer
- `uint64_t tb_hash_pointer(const void *pointer)`: Hash a pointer by its address

### `badger/str.h`

Operations on C strings: searching, comparing, and building new ones.

- `size_t tb_str_length(const char *string)`: Number of bytes in a string, not counting its terminator
- `int tb_str_compare(const char *left, const char *right)`: Compare two strings byte by byte
- `bool tb_str_equal(const char *left, const char *right)`: Whether two strings have the same bytes
- `bool tb_str_starts_with(const char *string, const char *prefix)`: Whether a string begins with another
- `bool tb_str_ends_with(const char *string, const char *suffix)`: Whether a string ends with another
- `bool tb_str_matches_at(const char *string, size_t position, const char *pattern)`: Whether a pattern occurs in a string at a position
- `size_t tb_str_find_char(const char *string, size_t begin, size_t end, char character)`: Find the first occurrence of a byte in a range
- `size_t tb_str_rfind_char(const char *string, size_t begin, size_t end, char character)`: Find the last occurrence of a byte in a range
- `size_t tb_str_find_any(const char *string, size_t begin, size_t end, const char *set)`: Find the first byte in a range that is one of a set
- `size_t tb_str_rfind_any(const char *string, size_t begin, size_t end, const char *set)`: Find the last byte in a range that is one of a set
- `size_t tb_str_find(const char *string, size_t begin, size_t end, const char *pattern)`: Find the first occurrence of a pattern that lies wholly in a range
- `size_t tb_str_rfind(const char *string, size_t begin, size_t end, const char *pattern)`: Find the last occurrence of a pattern that lies wholly in a range
- `size_t tb_str_span(const char *string, size_t begin, size_t end, const char *set)`: Measure the run of bytes from a set at the start of a range
- `size_t tb_str_rspan(const char *string, size_t begin, size_t end, const char *set)`: Measure the run of bytes from a set at the end of a range
- `char *tb_str_dup(const tb_allocator *allocator, const char *string)`: Copy a string
- `char *tb_str_sub(const tb_allocator *allocator, const char *string, size_t begin, size_t end)`: Copy a part of a string
- `char *tb_str_cat(const tb_allocator *allocator, const char *left, const char *right)`: Join two strings end to end
- `char *tb_str_join(allocator, strings, count, separator)`: Join any number of strings
- `char *tb_str_repeat(const tb_allocator *allocator, const char *string, size_t count)`: Make a string of several copies of another, end to end
- `char *tb_str_reverse(const tb_allocator *allocator, const char *string)`: Make a string with the bytes of another in reverse order
- `char *tb_str_map(allocator, string, from, to)`: Make a string with each byte of a set replaced by its counterpart
- `void tb_str_free(const tb_allocator *allocator, char *string)`: Release a string built by one of the functions above

### `badger/text.h`

Text: a string as a length and a pointer to bytes that do not change.

- `tb_text tb_text_from_cstr(const char *string)`: The text of a C string, without its terminator
- `tb_text tb_text_make(const char *bytes, size_t length)`: The text of `length` bytes
- `tb_text tb_text_sub(tb_text text, size_t begin, size_t end)`: A part of a text
- `tb_text tb_text_trim(tb_text text, tb_text set)`: A text without the bytes of a set at its start and at its end
- `int tb_text_compare(tb_text left, tb_text right)`: Compare two texts byte by byte
- `bool tb_text_equal(tb_text left, tb_text right)`: Whether two texts have the same length and bytes
- `bool tb_text_starts_with(tb_text text, tb_text prefix)`: Whether a text begins with another
- `bool tb_text_ends_with(tb_text text, tb_text suffix)`: Whether a text ends with another
- `bool tb_text_matches_at(tb_text text, size_t position, tb_text pattern)`: Whether a pattern occurs in a text at a position
- `int tb_text_compare_ascii_case(tb_text left, tb_text right)`: Compare two texts byte by byte
- `bool tb_text_equal_ascii_case(tb_text left, tb_text right)`: Whether two texts are equal once their ASCII letters are folded to small ones
- `size_t tb_text_find_char(tb_text text, size_t begin, size_t end, char character)`: Find the first occurrence of a byte in a range
- `size_t tb_text_rfind_char(tb_text text, size_t begin, size_t end, char character)`: Find the last occurrence of a byte in a range
- `size_t tb_text_find_any(tb_text text, size_t begin, size_t end, tb_text set)`: Find the first byte in a range that is one of the bytes of `set`
- `size_t tb_text_rfind_any(tb_text text, size_t begin, size_t end, tb_text set)`: Find the last byte in a range that is one of the bytes of `set`
- `size_t tb_text_find(tb_text text, size_t begin, size_t end, tb_text pattern)`: Find the first occurrence of a pattern that lies wholly in a range
- `size_t tb_text_rfind(tb_text text, size_t begin, size_t end, tb_text pattern)`: Find the last occurrence of a pattern that lies wholly in a range
- `size_t tb_text_span(tb_text text, size_t begin, size_t end, tb_text set)`: Measure the run of bytes from a set at the start of a range
- `size_t tb_text_rspan(tb_text text, size_t begin, size_t end, tb_text set)`: Measure the run of bytes from a set at the end of a range
- `bool tb_text_cut(tb_text text, tb_text separator, tb_text *before, tb_text *after)`: Cut a text in two at the first occurrence of a separator
- `tb_text_splitter tb_text_split(tb_text text, tb_text separator)`: Start splitting a text at every occurrence of a separator
- `bool tb_text_split_next(tb_text_splitter *splitter, tb_text *part)`: Take the next part of a split
- `tb_text tb_text_copy(const tb_allocator *allocator, tb_text text)`: Copy the bytes of a text
- `char *tb_text_to_cstr(const tb_allocator *allocator, tb_text text)`: Copy a text into a new C string
- `tb_text tb_text_cat(const tb_allocator *allocator, tb_text left, tb_text right)`: Join two texts end to end
- `tb_text tb_text_join(allocator, texts, count, separator)`: Join any number of texts
- `tb_text tb_text_repeat(const tb_allocator *allocator, tb_text text, size_t count)`: Make a text of `count` copies of another, end to end
- `tb_text tb_text_reverse(const tb_allocator *allocator, tb_text text)`: Make a text with the bytes of another in reverse order
- `tb_text tb_text_map(const tb_allocator *allocator, tb_text text, tb_text from, tb_text to)`: Make a text with each byte of a set replaced by its counterpart
- `tb_text tb_text_replace(allocator, text, pattern, replacement, limit)`: Make a text with occurrences of a pattern replaced
- `tb_text tb_text_lower(const tb_allocator *allocator, tb_text text)`: Make a text with its ASCII capital letters made small
- `tb_text tb_text_upper(const tb_allocator *allocator, tb_text text)`: Make a text with its ASCII small letters made capital
- `void tb_text_free(const tb_allocator *allocator, tb_text text)`: Release the bytes of a text made by one of the functions above
- `void tb_text_register_format(void)`: Register the `%T` conversion with the formatter (fmt.h)

### `badger/utf8.h`

Strict Unicode scalar conversion and navigation over bounded ranges.

- `bool tb_utf8_decode(bytes, length, offset, scalar, next)`: Decode one scalar at a byte offset, without checking earlier bytes
- `size_t tb_utf8_encoded_size(uint32_t scalar)`: Return the encoded byte count
- `size_t tb_utf8_encode(uint32_t scalar, char *destination, size_t capacity)`: Encode one scalar without a terminator
- `bool tb_utf8_validate(const char *bytes, size_t length, size_t *error)`: Validate a complete range
- `bool tb_utf8_count(const char *bytes, size_t length, size_t *count)`: Count scalars in a complete range
- `bool tb_utf8_offset(const char *bytes, size_t length, size_t index, size_t *offset)`: Find the byte offset of a zero-based scalar index
- `bool tb_utf8_previous(bytes, length, offset, scalar, previous)`: Decode the scalar immediately before a byte boundary
- `bool tb_utf8_boundary(const char *bytes, size_t length, size_t offset, size_t *boundary)`: Find the nearest scalar boundary at or before an arbitrary byte offset
- `bool tb_utf8_to_utf16(bytes, length, destination, capacity, written)`: Convert a complete UTF-8 range to native-endian UTF-16 code units
- `bool tb_utf8_from_utf16(units, length, destination, capacity, written)`: Convert native-endian UTF-16 to UTF-8 with no appended terminator

### `badger/fmt.h`

Formatted output: printf-style formatting that writes anywhere and can be taught new conversions.

- `size_t tb_fmt_write(tb_fmt_sink *sink, void *context, const char *format, ...)`: Format to a function that accepts bytes
- `size_t tb_fmt_vwrite(tb_fmt_sink *sink, void *context, const char *format, va_list arguments)`: tb_fmt_write() with its arguments in a `va_list`
- `size_t tb_fmt_buffer(char *buffer, size_t size, const char *format, ...)`: Format into a buffer
- `size_t tb_fmt_vbuffer(char *buffer, size_t size, const char *format, va_list arguments)`: tb_fmt_buffer() with its arguments in a `va_list`
- `char *tb_fmt_string(const tb_allocator *allocator, const char *format, ...)`: Format into a new string
- `char *tb_fmt_vstring(const tb_allocator *allocator, const char *format, va_list arguments)`: tb_fmt_string() with its arguments in a `va_list`
- `size_t tb_fmt_print(const char *format, ...)`: Format to standard output
- `size_t tb_fmt_vprint(const char *format, va_list arguments)`: tb_fmt_print() with its arguments in a `va_list`
- `size_t tb_fmt_print_error(const char *format, ...)`: Format to standard error
- `size_t tb_fmt_vprint_error(const char *format, va_list arguments)`: tb_fmt_print_error() with its arguments in a `va_list`
- `bool tb_fmt_flush(void)`: Deliver everything printed so far to standard output and standard error
- `bool tb_fmt_flush_error(void)`: Flush standard error and report its sticky error state independently of stdout
- `tb_fmt_conversion *tb_fmt_register(char conversion, tb_fmt_conversion *function)`: Add, replace
- `void tb_fmt_put(tb_fmt_output *output, const char *bytes, size_t length)`: Write bytes from a conversion
- `void tb_fmt_put_padded(output, spec, bytes, length)`: Write bytes from a conversion, padded with spaces to the width of its spec and justified as its spec asks

### `badger/decimal.h`

Exact conversion between `double` and text: the shortest text that reads back as the same value, and reading text into the nearest value.

- `const char *tb_decimal_result_name(tb_decimal_result result)`: Name a result for a log or a message
- `tb_decimal_result tb_decimal_shortest(double value, char *buffer, size_t size, size_t *required)`: Write the shortest text that reads back as exactly the same value
- `tb_decimal_result tb_decimal_parse(const char *text, size_t length, double *value)`: Read text as the nearest `double`

### `badger/fraction.h`

Exact fractions: thirds and sevenths that add up without drift.

- `bool tb_fraction_make(int64_t numerator, int64_t denominator, tb_fraction *result)`: Make a fraction of two numbers, in lowest terms
- `bool tb_fraction_from_text(tb_text text, tb_fraction *result)`: Read a decimal number
- `bool tb_fraction_add(tb_fraction left, tb_fraction right, tb_fraction *result)`: Add two fractions
- `bool tb_fraction_subtract(tb_fraction left, tb_fraction right, tb_fraction *result)`: Take one fraction from another
- `bool tb_fraction_multiply(tb_fraction left, tb_fraction right, tb_fraction *result)`: Multiply two fractions
- `bool tb_fraction_divide(tb_fraction left, tb_fraction right, tb_fraction *result)`: Divide one fraction by another
- `int tb_fraction_compare(tb_fraction left, tb_fraction right)`: Compare two fractions, exactly and whatever their size
- `double tb_fraction_to_double(tb_fraction fraction)`: The nearest floating-point number

### `badger/size.h`

Arithmetic on object sizes and element counts that reports overflow.

- `bool tb_size_add(size_t left, size_t right, size_t *result)`: Add two sizes after checking for overflow
- `bool tb_size_multiply(size_t left, size_t right, size_t *result)`: Multiply two sizes after checking for overflow
- `bool tb_size_grow(size_t capacity, size_t required, size_t element_size, size_t *result)`: Choose the capacity of a buffer that has to hold more elements

### `badger/core.h`

Platform-independent core arithmetic.

- `bool tb_sum_i32(int32_t left, int32_t right, int32_t *result)`: Add two signed integers after checking for overflow

### `badger/ap.h`

Arbitrary-precision arithmetic: signed integers that grow as needed.

- `const char *tb_ap_result_name(tb_ap_result result)`: Name a result for a log or a message
- `tb_ap *tb_ap_from_i64(const tb_allocator *allocator, int64_t value)`: Make a value from a signed native integer
- `tb_ap *tb_ap_from_u64(const tb_allocator *allocator, uint64_t value)`: Make a value from an unsigned native integer
- `tb_ap_result tb_ap_from_string(allocator, text, length, base, value)`: Make a value from text
- `tb_ap *tb_ap_copy(const tb_ap *x, const tb_allocator *allocator)`: Make a copy of a value
- `void tb_ap_free(tb_ap *x)`: Release a value, giving its memory back to its allocator
- `bool tb_ap_to_i64(const tb_ap *x, int64_t *value)`: Convert a value to a signed native integer
- `bool tb_ap_to_u64(const tb_ap *x, uint64_t *value)`: Convert a value to an unsigned native integer
- `tb_ap_result tb_ap_to_string(x, base, buffer, size, required)`: Write a value as text
- `size_t tb_ap_string_size(const tb_ap *x, unsigned base)`: A buffer size that holds the text of a value, sign and terminator included
- `void tb_ap_format(tb_fmt_output *output, const tb_fmt_spec *spec, va_list *arguments)`: A conversion for the formatter (fmt.h) that writes a value in decimal
- `tb_ap *tb_ap_neg(const tb_ap *x)`: -x
- `tb_ap *tb_ap_add(const tb_ap *x, const tb_ap *y)`: x + y
- `tb_ap *tb_ap_sub(const tb_ap *x, const tb_ap *y)`: x - y
- `tb_ap *tb_ap_mul(const tb_ap *x, const tb_ap *y)`: x * y
- `tb_ap *tb_ap_div_floor(const tb_ap *x, const tb_ap *y)`: x / y, rounded toward negative infinity
- `tb_ap *tb_ap_mod_floor(const tb_ap *x, const tb_ap *y)`: The remainder that goes with tb_ap_div_floor()
- `tb_ap *tb_ap_pow(const tb_ap *x, const tb_ap *y, const tb_ap *p)`: x to the power y
- `tb_ap *tb_ap_shift_left(const tb_ap *x, size_t bits)`: x * 2^bits
- `tb_ap *tb_ap_shift_right(const tb_ap *x, size_t bits)`: x / 2^bits, rounded toward negative infinity
- `tb_ap *tb_ap_add_i64(const tb_ap *x, int64_t y)`: x + y
- `tb_ap *tb_ap_sub_i64(const tb_ap *x, int64_t y)`: x - y
- `tb_ap *tb_ap_mul_i64(const tb_ap *x, int64_t y)`: x * y
- `tb_ap *tb_ap_div_floor_i64(const tb_ap *x, int64_t y)`: x / y, rounded toward negative infinity
- `int64_t tb_ap_mod_floor_i64(const tb_ap *x, int64_t y)`: x - y * floor(x / y)
- `int tb_ap_compare(const tb_ap *x, const tb_ap *y)`: Compare two values
- `int tb_ap_compare_i64(const tb_ap *x, int64_t y)`: tb_ap_compare() with a native integer
- `int tb_ap_sign(const tb_ap *x)`: The sign of a value

### `badger/xp.h`

Extended-precision arithmetic: unsigned integers of a fixed number of digits, in arrays that the caller supplies.

- `const char *tb_xp_result_name(tb_xp_result result)`: Name a result for a log or a message
- `unsigned tb_xp_add(n, z, x, y, carry)`: Add: z = x + y + carry
- `unsigned tb_xp_sub(n, z, x, y, borrow)`: Subtract: z = x - y - borrow
- `unsigned tb_xp_neg(size_t n, tb_xp_digit *z, const tb_xp_digit *x, unsigned carry)`: Complement and add
- `unsigned tb_xp_sum(size_t n, tb_xp_digit *z, const tb_xp_digit *x, tb_xp_digit y)`: Add a single digit
- `unsigned tb_xp_diff(size_t n, tb_xp_digit *z, const tb_xp_digit *x, tb_xp_digit y)`: Subtract a single digit
- `void tb_xp_mul(tb_xp_digit *z, size_t n, const tb_xp_digit *x, size_t m, const tb_xp_digit *y)`: Multiply: z = x * y
- `tb_xp_digit tb_xp_product(size_t n, tb_xp_digit *z, const tb_xp_digit *x, tb_xp_digit y)`: Multiply by a single digit
- `void tb_xp_div(n, q, x, m, y, r, scratch)`: Divide: q = x / y and r = x % y, rounding the quotient down
- `tb_xp_digit tb_xp_quotient(size_t n, tb_xp_digit *z, const tb_xp_digit *x, tb_xp_digit y)`: Divide by a single digit
- `int tb_xp_compare(size_t n, const tb_xp_digit *x, const tb_xp_digit *y)`: Compare two numbers of the same length
- `void tb_xp_shift_left(size_t n, tb_xp_digit *z, const tb_xp_digit *x, size_t bits)`: Shift left
- `void tb_xp_shift_right(size_t n, tb_xp_digit *z, const tb_xp_digit *x, size_t bits)`: Shift right
- `size_t tb_xp_length(size_t n, const tb_xp_digit *x)`: The significant length of a number
- `bool tb_xp_from_u64(size_t n, tb_xp_digit *z, uint64_t value)`: Set a number from a native integer
- `bool tb_xp_to_u64(size_t n, const tb_xp_digit *x, uint64_t *value)`: Convert a number to a native integer
- `tb_xp_result tb_xp_from_string(n, z, text, length, base)`: Set a number from its digits as text
- `tb_xp_result tb_xp_to_string(n, x, base, scratch, buffer, size, required)`: Write a number as text
- `size_t tb_xp_string_size(size_t n, unsigned base)`: A buffer size that holds the text of any number of `n` digits

### `badger/random.h`

Random bytes from the operating system, fit for keys and nonces.

- `bool tb_random_bytes(void *bytes, size_t length)`: Fill a buffer with random bytes from the operating system

### `badger/platform.h`

Native platform service interfaces.

- `uint64_t tb_platform_clock_nanoseconds(void)`: Read the monotonic clock, in nanoseconds
- `int64_t tb_platform_utc_nanoseconds(void)`: Read the time of day, in nanoseconds since 1970-01-01T00:00:00 UTC
- `void tb_platform_sleep(uint64_t nanoseconds)`: Stop the calling thread for a length of time
- `void tb_platform_wait_until(uint64_t deadline)`: Wait until the clock reaches a reading
- `void tb_platform_abort(void)`: End the process abnormally, at once
- `void tb_platform_write_error(const void *bytes, size_t length)`: Write bytes to the standard error stream with the system's own call, taking no lock of the C library's and...
- `size_t tb_platform_atomic_size_add(tb_platform_atomic_size *atomic, size_t amount)`: Add to an atomic value as one indivisible step
- `size_t tb_platform_atomic_size_subtract(tb_platform_atomic_size *atomic, size_t amount)`: Subtract from an atomic value as one indivisible step
- `size_t tb_platform_atomic_size_load(const tb_platform_atomic_size *atomic)`: Read an atomic value
- `void tb_platform_atomic_size_store(tb_platform_atomic_size *atomic, size_t value)`: Write an atomic value
- `size_t tb_platform_atomic_size_exchange(tb_platform_atomic_size *atomic, size_t value)`: Write an atomic value and learn what it replaced
- `bool tb_platform_atomic_size_compare_exchange(atomic, expected, desired)`: Write an atomic value only if it still holds what the caller last saw
- `uint32_t tb_platform_atomic_u32_load(const tb_platform_atomic_u32 *atomic)`: Read an atomic value
- `void tb_platform_atomic_u32_store(tb_platform_atomic_u32 *atomic, uint32_t value)`: Write an atomic value
- `uint32_t tb_platform_atomic_u32_exchange(tb_platform_atomic_u32 *atomic, uint32_t value)`: Write an atomic value and learn what it replaced
- `bool tb_platform_atomic_u32_compare_exchange(atomic, expected, desired)`: Write an atomic value only if it still holds what the caller last saw
- `void *tb_platform_atomic_pointer_load(const tb_platform_atomic_pointer *atomic)`: Read an atomic pointer
- `void tb_platform_atomic_pointer_store(tb_platform_atomic_pointer *atomic, void *value)`: Write an atomic pointer
- `void *tb_platform_atomic_pointer_exchange(tb_platform_atomic_pointer *atomic, void *value)`: Write an atomic pointer and learn what it replaced
- `bool tb_platform_atomic_pointer_compare_exchange(atomic, expected, desired)`: Write an atomic pointer only if it still holds what the caller last saw

### `badger/system.h`

What the machine offers the process, and what runs on it: its processors and how busy they are, its memory, its processes, the operating system, and what the process itself uses.

- `const char *tb_system_result_name(tb_system_result result)`: Name a result
- `void tb_system_get_processors(tb_system_processors *processors)`: Count the processors that the process may run on
- `tb_system_result tb_system_list_processors(processors, capacity, count)`: List the logical processors that the process may run on
- `tb_system_result tb_system_get_processor_times(tb_system_processor_times *times)`: Read how long all the machine's processors together have spent on each kind of work
- `tb_system_result tb_system_list_processor_times(times, capacity, count)`: Read how long each of the machine's logical processors has spent on each kind of work
- `tb_system_result tb_system_get_memory(tb_system_memory *memory)`: Read how much physical memory the machine has
- `tb_system_result tb_system_get_process_usage(tb_system_process_usage *usage)`: Read what this process uses
- `tb_system_result tb_system_list_processes(processes, capacity, count)`: List the processes that run on the machine
- `tb_system_result tb_system_get_os(tb_system_os *os)`: Read the operating system's name and version
- `tb_system_result tb_system_get_uptime(uint64_t *nanoseconds)`: Read how long ago the system started, in nanoseconds

### `badger/library.h`

Shared libraries loaded at run time, and the functions and data they export.

- `tb_library_result tb_library_open(name, search, library, error)`: Load a shared library
- `void tb_library_close(tb_library *library)`: Close a library that tb_library_open() opened
- `tb_library_result tb_library_find_function(library, name, function, error)`: Find a function that a library exports
- `tb_library_result tb_library_find_data(library, name, data, error)`: Find a variable or other datum that a library exports
- `tb_library_result tb_library_bind(library, bindings, count, error)`: Find a table of functions at once
- `const char *tb_library_result_name(tb_library_result result)`: Name a result

### `badger/stack.h`

The call stack of a thread: where it is, and how it got there.

- `size_t tb_stack_capture(void **frames, size_t capacity, size_t skip)`: Capture the call stack of the calling thread
- `void tb_stack_describe(const void *address, tb_stack_location *location)`: Say what an address is part of

### `badger/assert.h`

Developer assertions: build-time checks and debug-only invariants.

- `void tb_assert_set_handler(tb_assert_handler *handler, void *context)`: Replace what happens when an assertion fails
- `void tb_assert_fail(expression, message, file, line, function)`: Report a failed assertion and never return
- `bool tb_assert_library_enabled(void)`: Report whether the engine library itself was built with assertions

### `badger/fatal.h`

The one way the engine ends the process when it cannot go on.

- `void tb_fatal_set_handler(tb_fatal_handler *handler, void *context)`: Replace what happens when the engine meets a fatal condition
- `void tb_fatal(const char *format, ...)`: Report a condition that the program cannot go on from
- `void tb_fatal_message(const char *message)`: Report a fatal condition whose message is already a string
- `void tb_fatal_with_stack(const char *message, void *const *frames, size_t frame_count)`: Report a fatal condition with a call stack the caller captured
- `void tb_fatal_write(const tb_fatal_report *report)`: Write a report to stderr

### `badger/crash.h`

Report the crashes that the system raises, with the call stack, as the engine reports its own fatal conditions.

- `void tb_crash_catch(void)`: Report every crash the system raises from now on, then end the process
- `void tb_crash_report_abort(int signal_number)`: Report abort() as a crash
- `bool tb_crash_write_dumps(const char *directory)`: Also write a crash dump when a crash is reported, where the platform has them

### `badger/exclusive.h`

Room for the debug check that one thread at a time changes an object, for public structures whose caller serializes their use.

## Other headers

Headers that tools/c_cheatsheet.py does not place in a group yet.

### `badger/band.h`

A band: instruments that play a piece together, and that can be played live.

- `const char *tb_band_result_name(tb_band_result result)`: The name of a result
- `tb_band_result tb_band_create(const tb_band_options *options, tb_band **band)`: Make a band with no parts
- `void tb_band_destroy(tb_band *band)`: Release a band that nothing renders any more
- `tb_instrument_types *tb_band_types(const tb_band *band)`: The kinds of instruments and effects a band knows
- `tb_band_result tb_band_add(band, name, instrument, part)`: Add a part that plays an instrument of the catalog
- `tb_band_result tb_band_add_preset(band, name, preset, part)`: Add a part that plays a preset
- `tb_band_result tb_band_set_instrument(band, part, number, preset)`: Give a part the instrument of a number
- `size_t tb_band_part_count(const tb_band *band)`: How many parts there are
- `const char *tb_band_part_name(const tb_band *band, size_t part)`: What a part is called
- `tb_instrument *tb_band_instrument(const tb_band *band, size_t part, uint32_t number)`: An instrument of a part
- `bool tb_band_set_parameter(tb_band *band, size_t part, const char *name, float value)`: Move a parameter of every instrument of a part that has it
- `void tb_band_set_gain(tb_band *band, size_t part, float gain)`: How loud a part is, beside what its instrument is
- `void tb_band_set_pan(tb_band *band, size_t part, float pan)`: Which side a part is on
- `bool tb_band_send(tb_band *band, size_t part, const tb_music_event *event)`: Play a part by hand
- `void tb_band_listen(tb_band *band, size_t part, tb_midi_input *input, tb_midi_map *map)`: Let a part listen to a MIDI port
- `tb_band_result tb_band_play(tb_band *band, const tb_sequence *piece)`: Play a piece from its beginning, in place of the one there was
- `tb_band_result tb_band_change(tb_band *band, const tb_sequence *piece)`: Change the piece where it is
- `tb_sequencer *tb_band_sequencer(const tb_band *band)`: What plays the piece
- `tb_band_result tb_band_make_graph(const tb_band *band, tb_sound_graph **graph)`: Make the graph that a band of these parts is usually mixed with
- `tb_band_result tb_band_set_graph(tb_band *band, const tb_sound_graph *graph)`: Mix the parts with a graph
- `tb_sound_rack *tb_band_rack(const tb_band *band)`: The graph at work
- `void tb_band_render(void *context, float *output, size_t frames, uint32_t channels)`: Render the next frames, interleaved
- `void tb_band_process(band, outputs, output_count, frames)`: Render the next frames into each output of the band's graph
- `void tb_band_get_status(const tb_band *band, tb_band_status *status)`: What a band is doing

### `badger/band_export.h`

A piece rendered to WAV files, with no audio device and as fast as the processor can.

- `const char *tb_band_export_result_name(tb_band_export_result result)`: The name of a result
- `tb_band_export_result tb_band_export(band, piece, path, options, report)`: Export a piece to a WAV file
- `tb_band_export_result tb_band_export_to(band, piece, streams, stream_count, options, report)`: Export a piece to streams
- `tb_band_result tb_band_add_stems(const tb_band *band, tb_sound_graph *graph)`: Give a graph an output for each part that it has a channel of, `stem_0` and on

### `badger/dsp.h`

Signal processing, a block of samples at a time: oscillators, noise, envelopes, low-frequency oscillators, filters, delay lines, ramps, and the arithmetic of buffers.

- `double tb_dsp_sine(double turns)`: The sine of a phase in turns
- `float tb_dsp_note_frequency(float note)`: The frequency of a note of the tempered scale with A at 440 Hz
- `float tb_dsp_gain(float decibels)`: The amplitude of a level in decibels
- `float tb_dsp_decibels(float gain)`: The level of an amplitude
- `float tb_dsp_beat_frequency(float beats, float tempo)`: How many times a second something happens that lasts some beats
- `void tb_dsp_clear(float *samples, size_t count)`: Write silence
- `void tb_dsp_mix(float *to, const float *from, float gain, size_t count)`: Add a signal to another, at a gain
- `void tb_dsp_scale(float *samples, float gain, size_t count)`: Scale a signal
- `void tb_dsp_multiply(float *samples, const float *by, size_t count)`: Multiply a signal by another
- `float tb_dsp_dot(const float *left, const float *right, size_t count)`: The sum of the products of two signals
- `float tb_dsp_peak(const float *samples, size_t count)`: The greatest distance from silence
- `size_t tb_dsp_clean(float *samples, size_t count)`: Make what is not finite silence
- `void tb_dsp_mix_channel(frames, channels, channel, from, gain, count)`: Put a signal of one channel in a channel of interleaved frames, adding to what is there
- `void tb_oscillator_render(oscillator, desc, rate, scale, shift, samples, count)`: Write a wave, its corners and steps rounded so that little of it folds back below half the sample rate
- `void tb_noise_start(tb_noise *noise, uint32_t seed)`: Begin a noise
- `void tb_noise_render(tb_noise *noise, tb_noise_color color, float *samples, size_t count)`: Write noise, from -1 to 1
- `void tb_envelope_start(tb_envelope *envelope, const tb_envelope_desc *desc, float rate)`: Begin an envelope, from the level it has
- `void tb_envelope_release(tb_envelope *envelope, const tb_envelope_desc *desc, float rate)`: Let an envelope go
- `size_t tb_envelope_render(envelope, desc, rate, samples, count)`: Write an envelope
- `void tb_ramp_set(tb_ramp *ramp, float value)`: Put a ramp at a value
- `void tb_ramp_to(tb_ramp *ramp, float target, size_t frames)`: Send a ramp to a value
- `void tb_ramp_render(tb_ramp *ramp, float *samples, size_t count)`: Write a ramp
- `void tb_ramp_apply(tb_ramp *ramp, float *samples, size_t count)`: Multiply a signal by a ramp
- `void tb_lfo_start(tb_lfo *lfo, float phase, uint32_t seed)`: Put a low-frequency oscillator at a phase
- `void tb_lfo_render(lfo, wave, frequency, rate, samples, count)`: Write a slow movement
- `void tb_filter_render(filter, desc, rate, scale, from, samples, count)`: Filter a signal
- `void tb_delay_line_init(tb_delay_line *line, float *samples, size_t capacity)`: Make a line of silence
- `void tb_delay_line_write(tb_delay_line *line, float sample)`: Add a sample
- `float tb_delay_line_read(const tb_delay_line *line, size_t delay)`: A sample of some whole frames ago
- `float tb_delay_line_read_between(const tb_delay_line *line, double delay)`: A sample from between frames, by the cubic through the four about it

### `badger/event_processor.h`

Changes notes on their way to an instrument: an arpeggiator, a transposer, one of your own.

- `const char *tb_event_processor_result_name(tb_event_processor_result result)`: A result's name
- `tb_event_processor_types *tb_event_processor_types_create(const tb_allocator *allocator)`: Make a registry with the engine's types in it
- `void tb_event_processor_types_destroy(tb_event_processor_types *types)`: Release a registry
- `tb_event_processor_result tb_event_processor_types_add(types, type)`: Add a type
- `tb_event_processor_result tb_event_processor_types_remove(types, name)`: Remove a type
- `const tb_event_processor_type *tb_event_processor_types_find(types, name)`: Find a type
- `size_t tb_event_processor_types_count(const tb_event_processor_types *types)`: How many types there are
- `const tb_event_processor_type *tb_event_processor_types_at(types, index)`: A type by its place
- `tb_event_processor *tb_event_processor_create(type, values, allocator)`: Make a processor
- `void tb_event_processor_destroy(tb_event_processor *processor)`: Release a processor
- `size_t tb_event_processor_find(const tb_event_processor *processor, const char *name)`: Find a parameter by its name
- `void tb_event_processor_set(tb_event_processor *processor, size_t index, float value)`: Set a parameter, from the next block on
- `float tb_event_processor_get(const tb_event_processor *processor, size_t index)`: What a parameter is
- `void tb_event_processor_bypass(tb_event_processor *processor, bool bypassed)`: Pass events through as they are
- `void tb_event_processor_reset(tb_event_processor *processor)`: Forget what it was given, from the next block on
- `const tb_music_event *tb_event_processor_run(processor, clock, events, event_count, frames, given_count)`: Work on a block
- `size_t tb_event_processor_dropped(const tb_event_processor *processor)`: How many events found no room in their block since it was made
- `bool tb_event_processor_give(tb_event_processor *processor, const tb_music_event *event)`: Give an event, from a type's `process`
- `const tb_event_processor_type *tb_event_processor_type_arpeggiator(void)`: Plays the notes that are held one after another, in time
- `const tb_event_processor_type *tb_event_processor_type_transposer(void)`: Moves notes up or down

### `badger/frame_generator.h`

Frame generation: frames shown between the rendered ones, made on the GPU from what the renderer knows of both.

- `const tb_frame_generator *tb_frame_generator_dlss(void)`: NVIDIA DLSS Frame Generation

### `badger/graphics_presets.h`

Graphics presets: one choice that trades the picture for the frame rate.

- `const tb_graphics_preset *tb_graphics_presets(size_t *count)`: The engine's own presets, from the fastest to the best looking
- `uint32_t tb_graphics_preset_frame_rate(uint32_t wanted, uint32_t refresh_millihertz)`: The rate nearest a wanted one that a display shows evenly, each frame for as many of its refreshes as the last
- `void tb_graphics_preset_values(preset, engine, device, refresh_millihertz, values)`: Which settings a preset sets
- `void tb_graphics_preset_apply(preset, engine, device, refresh_millihertz)`: Set the settings a preset sets, in the runtime layer
- `size_t tb_graphics_preset_for_device(const tb_rhi_device_info *info)`: Which of the engine's presets a program had better begin with on a device, before its player chooses
- `void tb_graphics_preset_begin(preset, engine, device, refresh_millihertz)`: Begin with a preset
- `size_t tb_graphics_preset_current(presets, count, engine, device, refresh_millihertz)`: Which preset the settings are

### `badger/instrument.h`

Instruments: kinds of synthesis in a registry, presets that are data, and instances that turn musical events into sound.

- `const char *tb_instrument_result_name(tb_instrument_result result)`: The name of a result
- `tb_instrument_types *tb_instrument_types_create(const tb_allocator *allocator)`: Make a registry with the engine's types in it
- `void tb_instrument_types_destroy(tb_instrument_types *types)`: Release a registry
- `tb_instrument_result tb_instrument_types_add(types, type)`: Add a type
- `tb_instrument_result tb_instrument_types_remove(tb_instrument_types *types, const char *name)`: Remove a type
- `const tb_instrument_type *tb_instrument_types_find(types, name)`: Find a type
- `size_t tb_instrument_types_count(const tb_instrument_types *types)`: How many types there are
- `const tb_instrument_type *tb_instrument_types_at(const tb_instrument_types *types, size_t index)`: A type by its place
- `tb_effect_types *tb_instrument_types_effects(tb_instrument_types *types)`: The effects that presets may name
- `tb_instrument_result tb_instrument_preset_create(types, type, allocator, preset)`: Make a preset of one layer, each parameter as it is unless set
- `tb_instrument_result tb_instrument_preset_load(types, bytes, length, allocator, preset, error)`: Read a preset
- `tb_instrument_result tb_instrument_preset_save(preset, sink)`: Write a preset as JSON, every parameter in the order of its table
- `tb_instrument_result tb_instrument_preset_cook(preset, sink)`: Write a preset in its compact form
- `void tb_instrument_preset_destroy(tb_instrument_preset *preset)`: Release a preset
- `tb_instrument_preset *tb_instrument_preset_duplicate(preset, allocator)`: Copy a preset
- `const char *tb_instrument_preset_name(const tb_instrument_preset *preset)`: What a preset is called
- `void tb_instrument_preset_rename(tb_instrument_preset *preset, const char *name)`: Name a preset
- `tb_instrument_result tb_instrument_preset_add_layer(preset, types, type, name, zone)`: Add a layer to a preset
- `size_t tb_instrument_preset_layers(const tb_instrument_preset *preset)`: How many layers a preset has
- `const tb_instrument_type *tb_instrument_preset_layer(preset, layer, zone)`: The type and the notes of a layer
- `tb_instrument_result tb_instrument_preset_add_sample(preset, layer, sample)`: Give a layer a sample of 16-bit sound
- `tb_instrument_result tb_instrument_preset_add_effect(preset, types, type, name)`: Add an effect
- `tb_instrument_result tb_instrument_preset_replace_effect(preset, types, effect, type)`: Put an effect of another type in the place of one, under its name, each parameter as it is unless set
- `void tb_instrument_preset_remove_effect(tb_instrument_preset *preset, size_t effect)`: Take an effect out
- `size_t tb_instrument_preset_effects(const tb_instrument_preset *preset)`: How many effects a preset has
- `const tb_effect_type *tb_instrument_preset_effect(preset, effect, name)`: An effect's type and name
- `size_t tb_instrument_preset_parameter_count(const tb_instrument_preset *preset)`: How many parameters a preset has
- `const tb_sound_parameter *tb_instrument_preset_parameter(preset, index, part)`: Describe a parameter
- `size_t tb_instrument_preset_find(const tb_instrument_preset *preset, const char *name)`: Find a parameter by its name
- `float tb_instrument_preset_get(const tb_instrument_preset *preset, size_t index)`: The value of a parameter
- `void tb_instrument_preset_set(tb_instrument_preset *preset, size_t index, float value)`: Set a parameter
- `tb_instrument_result tb_instrument_create(preset, rate, allocator, instrument)`: Make an instrument of a preset
- `void tb_instrument_destroy(tb_instrument *instrument)`: Release an instrument that nothing renders any more
- `void tb_instrument_render(instrument, events, event_count, left, right, frames)`: Render some frames
- `size_t tb_instrument_find_playing(tb_instrument *instrument, const char *name)`: Find a parameter by its name, in the preset that the next block is rendered with
- `bool tb_instrument_send(tb_instrument *instrument, const tb_music_event *event)`: Send an event from the controlling thread
- `const tb_instrument_preset *tb_instrument_get_preset(const tb_instrument *instrument)`: The preset an instrument was given
- `bool tb_instrument_set(tb_instrument *instrument, size_t index, float value)`: Move a parameter
- `tb_instrument_result tb_instrument_replace(instrument, preset)`: Give an instrument another preset while it plays
- `void tb_instrument_reset(tb_instrument *instrument)`: End every note at once
- `size_t tb_instrument_latency(const tb_instrument *instrument)`: How late an instrument sounds because of its effects
- `void tb_instrument_get_status(const tb_instrument *instrument, tb_instrument_status *status)`: What an instrument is doing
- `const tb_instrument_type *tb_instrument_type_subtractive(void)`: Two waves, a third an octave below and noise, through a filter
- `const tb_instrument_type *tb_instrument_type_plucked(void)`: A string that is plucked
- `const tb_instrument_type *tb_instrument_type_drum(void)`: A skin that is struck
- `const tb_instrument_type *tb_instrument_type_cymbal(void)`: A plate of metal
- `const tb_instrument_type *tb_instrument_type_sampler(void)`: Small recordings that a layer carries
- `const tb_instrument_type *tb_instrument_type_c64(void)`: A voice of the Commodore 64
- `const tb_instrument_type *tb_instrument_type_gameboy(void)`: A voice of the Game Boy, a pulse, a wave or noise
- `const tb_instrument_type *tb_instrument_type_nes(void)`: A voice of the Nintendo Entertainment System, a pulse, a triangle, noise or a stepped recording
- `const tb_instrument_type *tb_instrument_type_snes(void)`: A voice of the Super Nintendo, a small recording as it kept them
- `const tb_instrument_type *tb_instrument_type_genesis(void)`: The FM of the Sega Genesis, four operators in eight arrangements
- `const tb_instrument_type *tb_instrument_type_psg(void)`: The squares and noise of the Sega Genesis and the Master System
- `const tb_instrument_type *tb_instrument_type_opl(void)`: The FM of MS-DOS sound cards, two or four operators of eight waves
- `const tb_instrument_type *tb_instrument_type_pc_speaker(void)`: The speaker of early PCs

### `badger/instrument_catalog.h`

The instruments that come with the engine: guitars, a bass, drums, keys, synthesizers and the chips of old machines.

- `size_t tb_instrument_catalog_count(void)`: How many instruments the catalog has
- `tb_instrument_catalog_entry tb_instrument_catalog_at(size_t index)`: An instrument of the catalog, by its number
- `bool tb_instrument_catalog_find(const char *name, size_t *index)`: Find an instrument by its name
- `const char *tb_instrument_catalog_of_program(uint32_t program)`: The instrument of the catalog that is nearest to a program of General MIDI
- `tb_instrument_result tb_instrument_catalog_load(types, name, allocator, preset)`: Make a preset of an instrument of the catalog

### `badger/latency.h`

Low latency: how soon a frame shows the input it was made from.

- `const tb_latency_reducer *tb_latency_reflex(void)`: NVIDIA Reflex

### `badger/midi.h`

MIDI 1.0 messages: read from the bytes of a port, and written as them.

- `bool tb_midi_parser_take(parser, byte, time, message)`: Take the next byte that came
- `size_t tb_midi_encode(const tb_midi_message *message, uint8_t *bytes, size_t room)`: Write a message as bytes, its first byte always among them
- `tb_midi_message tb_midi_note_on(uint8_t channel, uint8_t key, uint8_t velocity)`: A key is pressed
- `tb_midi_message tb_midi_note_off(uint8_t channel, uint8_t key)`: A key is let go
- `tb_midi_message tb_midi_control(uint8_t channel, uint8_t controller, uint8_t value)`: A controller moves
- `tb_midi_message tb_midi_bend(uint8_t channel, uint16_t value)`: The pitch wheel moves
- `const char *tb_midi_kind_name(tb_midi_kind kind)`: What a kind is called

### `badger/midi_file.h`

Standard MIDI Files, read as sequences (badger/sequence.h) and written from them.

- `tb_sequence_result tb_midi_file_read(bytes, length, allocator, sequence, error)`: Read a file
- `tb_sequence_result tb_midi_file_write(sequence, sink, lost)`: Write a file of format 1

### `badger/midi_map.h`

Makes musical events of MIDI messages, so that a keyboard plays an instrument.

- `tb_midi_map *tb_midi_map_create(options, allocator)`: Make a map
- `void tb_midi_map_destroy(tb_midi_map *map)`: Release a map
- `void tb_midi_map_bind(map, controller, parameter, low, high)`: Let a controller move a parameter, in place of what it did
- `void tb_midi_map_unbind(tb_midi_map *map, uint8_t controller)`: Let a controller do what it does by itself again
- `size_t tb_midi_map_take(map, message, frame, events, room)`: Take a message
- `size_t tb_midi_map_reset(tb_midi_map *map, uint32_t frame, tb_music_event *events, size_t room)`: Let go of every note and put every control at rest

### `badger/midi_port.h`

MIDI ports: the keyboards, controllers and synthesizers that are plugged in, and virtual ones that a program makes for itself.

- `tb_midi_result tb_midi_system_open(allocator, system, error)`: Open the ports of this computer
- `tb_midi_system *tb_midi_system_create(backend, native, allocator)`: Make a system of a backend
- `void tb_midi_system_close(tb_midi_system *system)`: Close a system
- `size_t tb_midi_system_list(system, direction, ports, room)`: Say which ports there are
- `tb_midi_result tb_midi_input_open(system, id, input, error)`: Open an input
- `void tb_midi_input_close(tb_midi_input *input)`: Close an input
- `bool tb_midi_input_take(tb_midi_input *input, tb_midi_message *message)`: Take the next message that came
- `bool tb_midi_input_check(tb_midi_input *input)`: See whether an input's device is there
- `size_t tb_midi_input_lost(const tb_midi_input *input)`: How many bytes were lost, since nothing took them in time
- `tb_midi_result tb_midi_output_open(system, id, output, error)`: Open an output
- `void tb_midi_output_close(tb_midi_output *output)`: Close an output
- `tb_midi_result tb_midi_output_send(tb_midi_output *output, const tb_midi_message *message)`: Send a message, now
- `bool tb_midi_output_check(tb_midi_output *output)`: See whether an output's device is there
- `tb_midi_system *tb_midi_system_create_virtual(const tb_allocator *allocator)`: Make a system of virtual ports
- `bool tb_midi_virtual_add(tb_midi_system *system, tb_midi_direction direction, const char *name)`: Plug in a virtual port
- `bool tb_midi_virtual_remove(system, direction, name)`: Unplug a virtual port
- `bool tb_midi_virtual_play(system, name, message)`: Play a virtual input
- `bool tb_midi_virtual_hear(tb_midi_system *system, const char *name, tb_midi_message *message)`: Hear what was sent to a virtual output
- `const char *tb_midi_result_name(tb_midi_result result)`: What a result is called

### `badger/music_event.h`

Musical events: what a player does to an instrument, and when.

- `tb_music_event tb_music_note_on(uint32_t frame, uint32_t id, float note, float velocity)`: A note begins
- `tb_music_event tb_music_note_off(uint32_t frame, uint32_t id)`: A note is let go
- `tb_music_event tb_music_control(uint32_t frame, tb_music_event_kind kind, float value)`: An event that is a kind and a value, of the whole instrument
- `tb_music_event tb_music_parameter(uint32_t frame, uint32_t index, float value)`: A parameter moves
- `const char *tb_articulation_name(tb_articulation articulation)`: The name of an articulation

### `badger/musicxml_write.h`

Scores written as MusicXML 4.0: one that was read, or one that a program has made or changed.

- `tb_musicxml_result tb_musicxml_write(score, file, sink)`: Write a score that was read
- `void tb_musicxml_draft_of(score, arena, draft)`: Take a score as a draft
- `tb_musicxml_result tb_musicxml_write_draft(draft, file, sink, error)`: Write a draft as a score

### `badger/pack.h`

Directories and files packed into one package (badger/package.h): the assets of a program, compressed, and obfuscated where a key is given, in one file that a VFS mounts (badger/vfs.h).

- `bool tb_pack_write(const tb_pack_options *options, tb_stream *sink, tb_pack_report *report)`: Pack files into a stream
- `bool tb_pack_write_file(options, path, report)`: Pack files into a file
- `int tb_project_pack(const tb_project_pack_options *options)`: Pack directories and files into one package

### `badger/project_release.h`

A project's version released: tagged by its developer, and its packages published by the machines that made them.

- `int tb_project_release(const tb_project_release_options *options, char **tag)`: Tag the version that a project's manifest says
- `int tb_project_release_check(const tb_project_release_options *options, const char *tag)`: Whether a tag is the one of the version a project's manifest says
- `int tb_project_release_publish(options, tag, url)`: Make a forge's release of a tag that it has, out of the project's packages in `out/dist`

### `badger/regex.h`

Regular expressions over UTF-8 text, matched in time linear in the text, whatever the pattern.

- `tb_regex_result tb_regex_compile(allocator, pattern, options, regex, error)`: Compile a pattern
- `void tb_regex_destroy(tb_regex *regex)`: Release a compiled pattern
- `size_t tb_regex_group_count(const tb_regex *regex)`: The groups of a pattern, the whole match, group 0, included
- `size_t tb_regex_group_index(const tb_regex *regex, tb_text name)`: The number of the group of a name
- `tb_text tb_regex_group_name(const tb_regex *regex, size_t group)`: The name of a group
- `tb_text tb_regex_pattern(const tb_regex *regex)`: The text a pattern was compiled from
- `const char *tb_regex_result_name(tb_regex_result result)`: The name of a result
- `tb_regex_matcher *tb_regex_matcher_create(const tb_allocator *allocator, const tb_regex *regex)`: Make the state for matching one pattern on one thread
- `void tb_regex_matcher_destroy(tb_regex_matcher *matcher)`: Release a matcher
- `bool tb_regex_find(matcher, input, start, groups, group_count)`: Find the leftmost match at or after an offset
- `bool tb_regex_span_found(tb_regex_span span)`: Whether a group took part in a match
- `tb_text tb_regex_span_text(tb_text input, tb_regex_span span)`: The text of a span
- `tb_regex_iterator tb_regex_iterate(tb_regex_matcher *matcher, tb_text input)`: Begin going over every match of a text, in order and apart
- `bool tb_regex_next(tb_regex_iterator *iterator, tb_regex_span *groups, size_t group_count)`: The next match
- `tb_regex_result tb_regex_replace(output, matcher, input, replacement, limit, count, error)`: Append a text to a builder with its matches replaced
- `bool tb_regex_search(regex, input, groups, group_count)`: Find the leftmost match, without a matcher of the caller's

### `badger/resampler.h`

Read a signal between its samples, at any speed, and work on one at a multiple of its rate.

- `tb_resampler *tb_resampler_create(tb_resampler_quality quality, const tb_allocator *allocator)`: Make a resampler
- `void tb_resampler_destroy(tb_resampler *resampler)`: Release a resampler
- `size_t tb_resampler_reach(const tb_resampler *resampler, double step)`: How many samples on each side of a place it reads
- `float tb_resampler_at(resampler, samples, count, position, step)`: What a signal is at a place
- `void tb_resampler_render(resampler, from, length, position, step, samples, count)`: Read a signal at a speed
- `void tb_oversampler_init(tb_oversampler *oversampler, unsigned factor)`: Make an oversampler that holds silence
- `unsigned tb_oversampler_factor(const tb_oversampler *oversampler)`: What it multiplies the rate by
- `size_t tb_oversampler_latency(const tb_oversampler *oversampler)`: How late a signal is after going up and down again
- `void tb_oversampler_up(oversampler, from, samples, count)`: Take a signal up
- `void tb_oversampler_down(oversampler, from, samples, count)`: Bring a signal down, without what its rate cannot hold

### `badger/rhi_native.h`

The graphics API's own objects behind the RHI's handles, for code that calls the API itself: a vendor's library, or a feature the RHI does not have.

- `bool tb_rhi_native_device_of(tb_rhi_device *device, tb_rhi_native_device *native)`: A device's own objects
- `void *tb_rhi_native_texture(tb_rhi_device *device, tb_rhi_texture texture)`: The object behind a texture
- `uint32_t tb_rhi_native_state(tb_rhi_device *device, tb_rhi_state state)`: What the graphics API calls a state of the RHI
- `void *tb_rhi_cmd_begin_native(tb_rhi_command_list *list)`: Begin recording a list's commands through the graphics API
- `void tb_rhi_cmd_end_native(tb_rhi_command_list *list)`: Go back to recording through the RHI
- `bool tb_rhi_device_hook_swap_chains(tb_rhi_device *device, const tb_rhi_swap_chain_hook *hook)`: Put a vendor's library in front of a device's swap chains

### `badger/rhi_rays.h`

Acceleration structures: what the GPU traces rays through.

- `void tb_rhi_acceleration_sizes(device, desc, sizes)`: How much memory a structure takes
- `tb_rhi_result tb_rhi_acceleration_create(device, desc, acceleration, error)`: Make a structure, empty until it is built
- `void tb_rhi_acceleration_destroy(tb_rhi_device *device, tb_rhi_acceleration acceleration)`: Destroy a structure, once the GPU has finished with it
- `uint32_t tb_rhi_acceleration_index(tb_rhi_device *device, tb_rhi_acceleration acceleration)`: The index by which shaders find a top structure
- `void tb_rhi_ray_instances_write(device, buffer, offset, instances, count)`: Write instances to a buffer
- `void tb_rhi_cmd_build_accelerations(list, builds, count)`: Build structures on the GPU, in any order and at once
- `void tb_rhi_cmd_acceleration_barrier(tb_rhi_command_list *list)`: Have what comes after wait for every build before

### `badger/score.h`

A score played by instruments: what a musician makes of what is written.

- `tb_musicxml_result tb_score_perform(score, options, allocator, sequence, error)`: Make a piece of a score
- `bool tb_score_is_kit(const tb_musicxml_score *score, size_t part)`: Whether a part is a drum kit
- `const char *tb_score_instrument(const tb_musicxml_score *score, size_t part, size_t instrument)`: The instrument of the catalog (badger/instrument_catalog.h) that is nearest to what a score asks for, by the...
- `tb_band_result tb_score_add_parts(band, score, choose, user)`: Give a band a part for each part of a score
- `tb_band_export_result tb_score_export(score, path, options, report)`: Render a score to a WAV file

### `badger/sequence.h`

A piece of music as data: tracks of notes and changes, and the time that they are in.

- `const char *tb_sequence_result_name(tb_sequence_result result)`: A result's name
- `tb_fraction tb_sequence_time(int64_t numerator, int64_t denominator)`: A time of a whole number over another
- `tb_sequence *tb_sequence_create(const tb_allocator *allocator)`: Make an empty piece
- `void tb_sequence_destroy(tb_sequence *sequence)`: Release a piece
- `tb_sequence *tb_sequence_duplicate(const tb_sequence *sequence, const tb_allocator *allocator)`: Copy a piece
- `tb_sequence_result tb_sequence_add_track(tb_sequence *sequence, const char *name, size_t *track)`: Add a track
- `size_t tb_sequence_track_count(const tb_sequence *sequence)`: How many tracks there are
- `const char *tb_sequence_track_name(const tb_sequence *sequence, size_t track)`: A track's name
- `tb_sequence_result tb_sequence_add_note(sequence, track, note)`: Add a note
- `size_t tb_sequence_note_count(const tb_sequence *sequence, size_t track)`: How many notes a track has
- `tb_sequence_note tb_sequence_note_at(const tb_sequence *sequence, size_t track, size_t index)`: A note of a track, in the order that they were added
- `void tb_sequence_remove_note(tb_sequence *sequence, size_t track, size_t index)`: Take a note out
- `tb_sequence_result tb_sequence_parameter(sequence, track, name, number)`: Give a parameter of whatever plays a track a number
- `size_t tb_sequence_parameter_count(const tb_sequence *sequence, size_t track)`: How many parameters a track names
- `const char *tb_sequence_parameter_name(sequence, track, number)`: A parameter's name
- `void tb_sequence_bind_parameter(sequence, track, number, index)`: Say what a parameter is to the instrument that plays a track
- `tb_sequence_result tb_sequence_add_change(sequence, track, change)`: Add a change
- `size_t tb_sequence_change_count(const tb_sequence *sequence, size_t track)`: How many changes a track has
- `tb_sequence_change tb_sequence_change_at(sequence, track, index)`: A change of a track, in the order that they were added
- `void tb_sequence_remove_change(tb_sequence *sequence, size_t track, size_t index)`: Take a change out
- `tb_sequence_result tb_sequence_set_tempo(sequence, at, quarters_per_minute)`: Set the tempo from a time on, in place of one set at that very time
- `size_t tb_sequence_tempo_count(const tb_sequence *sequence)`: How many tempos there are
- `tb_sequence_tempo tb_sequence_tempo_at(const tb_sequence *sequence, size_t index)`: A tempo, in the order of their times
- `tb_sequence_result tb_sequence_set_meter(sequence, at, beats, unit)`: Set the time signature from a time on, in place of one set at that very time
- `size_t tb_sequence_meter_count(const tb_sequence *sequence)`: How many time signatures there are
- `tb_sequence_meter tb_sequence_meter_at(const tb_sequence *sequence, size_t index)`: A time signature, in the order of their times
- `tb_fraction tb_sequence_bar_start(const tb_sequence *sequence, uint32_t bar)`: When a bar begins
- `tb_sequence_result tb_sequence_set_swing(sequence, at, pair, share)`: Swing notes from a time on, in place of what was set at that very time
- `size_t tb_sequence_swing_count(const tb_sequence *sequence)`: How many swings are set
- `tb_sequence_swing tb_sequence_swing_at(const tb_sequence *sequence, size_t index)`: A swing, in the order of their times
- `tb_sequence_result tb_sequence_set_order(sequence, spans, count)`: Say in what order its parts are played
- `size_t tb_sequence_order_count(const tb_sequence *sequence)`: How many parts its order has
- `tb_sequence_span tb_sequence_order_at(const tb_sequence *sequence, size_t index)`: A part of its order
- `tb_sequence_result tb_sequence_set_end(tb_sequence *sequence, tb_fraction end)`: Say where it ends
- `tb_fraction tb_sequence_end(const tb_sequence *sequence)`: Where it ends
- `tb_sequence_result tb_sequence_save(const tb_sequence *sequence, tb_stream *sink)`: Write a piece as JSON
- `tb_sequence_result tb_sequence_load(text, length, allocator, sequence, error)`: Read a piece from JSON

### `badger/sequencer.h`

Plays a sequence: turns musical time into events at the very frames where they belong.

- `tb_sequence_result tb_sequencer_create(sequence, rate, allocator, sequencer)`: Make a player
- `void tb_sequencer_destroy(tb_sequencer *sequencer)`: Release a player that nothing advances any more
- `tb_sequence_result tb_sequencer_replace(tb_sequencer *sequencer, const tb_sequence *sequence)`: Play another sequence
- `bool tb_sequencer_play(tb_sequencer *sequencer)`: Play on from where it is, from the next step
- `bool tb_sequencer_pause(tb_sequencer *sequencer)`: Stop where it is
- `bool tb_sequencer_seek(tb_sequencer *sequencer, double quarters)`: Go to another place, playing or not
- `bool tb_sequencer_loop(tb_sequencer *sequencer, double from, double to)`: Play a part round and round, without a gap
- `bool tb_sequencer_end_loop(tb_sequencer *sequencer)`: Play on past the end of what was looped
- `bool tb_sequencer_set_speed(tb_sequencer *sequencer, double speed)`: Play faster or slower, at the same pitch
- `double tb_sequencer_position(const tb_sequencer *sequencer)`: Where it was at the end of the last step
- `bool tb_sequencer_is_playing(const tb_sequencer *sequencer)`: Whether it was playing at the end of the last step
- `double tb_sequencer_duration(const tb_sequencer *sequencer, double *quarters)`: How long it is
- `size_t tb_sequencer_advance(tb_sequencer *sequencer, size_t frames)`: Go on by some frames
- `tb_music_clock tb_sequencer_clock(const tb_sequencer *sequencer)`: Musical time in the step just made
- `const tb_music_event *tb_sequencer_events(sequencer, track, count)`: What happens on a track in the step just made

### `badger/sound_effect.h`

Effects: what changes a sound, each with parameters that are described, and a registry to add to.

- `const char *tb_effect_result_name(tb_effect_result result)`: The name of a result
- `tb_effect_types *tb_effect_types_create(const tb_allocator *allocator)`: Make a registry with the engine's types in it
- `void tb_effect_types_destroy(tb_effect_types *types)`: Release a registry
- `tb_effect_result tb_effect_types_add(tb_effect_types *types, const tb_effect_type *type)`: Add a type
- `tb_effect_result tb_effect_types_remove(tb_effect_types *types, const char *name)`: Remove a type
- `const tb_effect_type *tb_effect_types_find(const tb_effect_types *types, const char *name)`: Find a type
- `size_t tb_effect_types_count(const tb_effect_types *types)`: How many types there are
- `const tb_effect_type *tb_effect_types_at(const tb_effect_types *types, size_t index)`: A type by its place
- `tb_effect_result tb_effect_create(type, rate, values, allocator, effect)`: Make an effect
- `void tb_effect_destroy(tb_effect *effect)`: Release an effect
- `size_t tb_effect_find(const tb_effect *effect, const char *name)`: Find a parameter by its name
- `bool tb_effect_set(tb_effect *effect, size_t index, float value)`: Move a parameter
- `float tb_effect_get(const tb_effect *effect, size_t index)`: Where a parameter goes
- `void tb_effect_bypass(tb_effect *effect, bool bypassed)`: Let sound through as it is
- `void tb_effect_process(effect, left, right, key_left, key_right, frames)`: Change some frames
- `size_t tb_effect_latency(const tb_effect *effect)`: How late what leaves an effect is
- `float tb_effect_tail(const tb_effect *effect)`: How long an effect sounds after what enters it ends
- `void tb_effect_reset(tb_effect *effect)`: Forget every sound
- `const tb_effect_type *tb_effect_type_compressor(void)`: What is loud is made softer
- `const tb_effect_type *tb_effect_type_limiter(void)`: Nothing leaves it above its ceiling
- `const tb_effect_type *tb_effect_type_gate(void)`: What is soft is made silent
- `const tb_effect_type *tb_effect_type_equalizer(void)`: Two shelves, two bands and two cuts
- `const tb_effect_type *tb_effect_type_filter(void)`: One filter that may sweep
- `const tb_effect_type *tb_effect_type_distortion(void)`: A waveshaper, from warm to broken
- `const tb_effect_type *tb_effect_type_amplifier(void)`: A guitar amplifier without its speaker
- `const tb_effect_type *tb_effect_type_cabinet(void)`: The speaker and its box
- `const tb_effect_type *tb_effect_type_crusher(void)`: Fewer bits and fewer samples
- `const tb_effect_type *tb_effect_type_delay(void)`: Echoes: `delay`
- `const tb_effect_type *tb_effect_type_reverb(void)`: A room: `reverb`
- `const tb_effect_type *tb_effect_type_chorus(void)`: Several of a sound, each a little off
- `const tb_effect_type *tb_effect_type_flanger(void)`: A sound and its near echo, sweeping
- `const tb_effect_type *tb_effect_type_phaser(void)`: Notches that sweep
- `const tb_effect_type *tb_effect_type_tremolo(void)`: Loudness that comes and goes, on both sides or from side to side

### `badger/sound_graph.h`

Routing: where each sound goes, through which effects, and into what.

- `const char *tb_sound_graph_result_name(tb_sound_graph_result result)`: The name of a result
- `tb_sound_graph *tb_sound_graph_create(const tb_allocator *allocator)`: Make a graph with one node
- `void tb_sound_graph_destroy(tb_sound_graph *graph)`: Release a graph
- `tb_sound_graph *tb_sound_graph_duplicate(graph, allocator)`: Copy a graph
- `tb_sound_graph_result tb_sound_graph_add(graph, kind, name)`: Add an input, a bus or an output
- `tb_sound_graph_result tb_sound_graph_add_effect(graph, types, type, name)`: Add an effect
- `tb_sound_graph_result tb_sound_graph_connect(graph, connection)`: Connect two nodes
- `tb_sound_graph_result tb_sound_graph_send(graph, from, to, level)`: Connect two nodes
- `tb_sound_graph_result tb_sound_graph_add_channel(graph, types, name, effects, effect_count, into)`: Add a mixer's channel
- `tb_sound_graph_result tb_sound_graph_remove(tb_sound_graph *graph, const char *name)`: Take a node out
- `tb_sound_graph_result tb_sound_graph_disconnect(graph, from, to, key)`: Take a connection out
- `size_t tb_sound_graph_nodes(const tb_sound_graph *graph)`: How many nodes there are
- `tb_sound_node_kind tb_sound_graph_node(graph, node, name, type)`: A node
- `size_t tb_sound_graph_connections(const tb_sound_graph *graph)`: How many connections there are
- `tb_sound_connection tb_sound_graph_connection(const tb_sound_graph *graph, size_t connection)`: A connection
- `size_t tb_sound_graph_parameter_count(const tb_sound_graph *graph)`: How many parameters a graph has, of its nodes and connections in the order that they were added
- `const tb_sound_parameter *tb_sound_graph_parameter(graph, index, part)`: Describe a parameter
- `size_t tb_sound_graph_find(const tb_sound_graph *graph, const char *name)`: Find a parameter by its name
- `float tb_sound_graph_get(const tb_sound_graph *graph, size_t index)`: The value of a parameter
- `void tb_sound_graph_set(tb_sound_graph *graph, size_t index, float value)`: Set a parameter
- `tb_sound_graph_result tb_sound_graph_load(types, text, length, allocator, graph, error)`: Read a graph
- `tb_sound_graph_result tb_sound_graph_save(const tb_sound_graph *graph, tb_stream *sink)`: Write a graph as JSON
- `tb_sound_graph_result tb_sound_rack_create(graph, rate, allocator, rack)`: Put a graph to work
- `void tb_sound_rack_destroy(tb_sound_rack *rack)`: Release a rack that nothing processes any more
- `void tb_sound_rack_process(rack, events, event_count, inputs, input_count, outputs, output_count, frames)`: Process some frames
- `size_t tb_sound_rack_inputs(const tb_sound_rack *rack)`: How many inputs the graph has that the last block was processed with
- `const tb_sound_graph *tb_sound_rack_get_graph(const tb_sound_rack *rack)`: The graph a rack was given
- `bool tb_sound_rack_set(tb_sound_rack *rack, size_t index, float value)`: Move a parameter
- `tb_sound_graph_result tb_sound_rack_replace(tb_sound_rack *rack, const tb_sound_graph *graph)`: Give a rack another graph while it works
- `void tb_sound_rack_reset(tb_sound_rack *rack)`: Forget every sound
- `size_t tb_sound_rack_latency(const tb_sound_rack *rack)`: How late every output is
- `void tb_sound_rack_get_status(const tb_sound_rack *rack, tb_sound_rack_status *status)`: What a rack is doing

### `badger/sound_parameter.h`

What can be set of an instrument or an effect: its name, its unit, its range and what it is when nobody sets it.

- `size_t tb_sound_parameter_find(parameters, count, name, length)`: Find a parameter by its name
- `float tb_sound_parameter_keep(const tb_sound_parameter *parameter, float value)`: The nearest value that a parameter takes
- `bool tb_sound_parameter_choice(parameter, name, length, value)`: The number of a choice
- `const char *tb_sound_unit_name(tb_sound_unit unit)`: What to write after a value
- `bool tb_sound_values_get(const tb_sound_values *values, const char *name, float *value)`: Read a value of an older file
- `bool tb_sound_values_set(tb_sound_values *values, const char *name, float value)`: Set a value, adding it if it is not there
- `bool tb_sound_values_remove(tb_sound_values *values, const char *name)`: Take a value out

### `badger/spatial_audio.h`

What distance, direction and movement make of a sound: how loud each side hears it, and how its pitch shifts.

- `bool tb_spatial_source_valid(const tb_spatial_source *source)`: Whether a source is one that can be placed
- `bool tb_spatial_listener_valid(const tb_spatial_listener *listener)`: Whether a listener is one that can hear
- `float tb_spatial_attenuation(const tb_spatial_source *source, float distance)`: How loud a source is at a distance
- `tb_mixer_place tb_spatial_place(listener, source, channels)`: Where a source is heard

### `badger/text_builder.h`

A text builder: an owned string that grows as text is appended to it.

- `void tb_text_builder_init(tb_text_builder *builder, const tb_allocator *allocator)`: Make an empty builder that takes its bytes from an allocator
- `void tb_text_builder_release(tb_text_builder *builder)`: Release a builder's bytes and leave it empty
- `void tb_text_builder_reserve(tb_text_builder *builder, size_t additional)`: Make room for at least `additional` more bytes
- `bool tb_text_builder_try_reserve(tb_text_builder *builder, size_t additional)`: Make room for at least `additional` more bytes
- `void tb_text_builder_append(tb_text_builder *builder, tb_text text)`: Append the bytes of a text
- `void tb_text_builder_append_byte(tb_text_builder *builder, char byte)`: Append one byte
- `bool tb_text_builder_append_scalar(tb_text_builder *builder, uint32_t scalar)`: Append the UTF-8 encoding of a Unicode scalar
- `size_t tb_text_builder_append_format(tb_text_builder *builder, const char *format, ...)`: Append formatted text
- `size_t tb_text_builder_append_vformat(builder, format, arguments)`: Append formatted text
- `size_t tb_text_builder_replace(builder, pattern, replacement, limit)`: Replace occurrences of a pattern, in place
- `void tb_text_builder_truncate(tb_text_builder *builder, size_t length)`: Shorten the text to a length, keeping the capacity
- `tb_text tb_text_builder_text(const tb_text_builder *builder)`: The text a builder holds
- `const char *tb_text_builder_cstr(const tb_text_builder *builder)`: The text a builder holds
- `tb_text tb_text_builder_finish(tb_text_builder *builder)`: Hand the text to the caller as a tb_text
- `char *tb_text_builder_finish_cstr(tb_text_builder *builder, size_t *length)`: Hand the text to the caller as a C string

### `badger/upscaler.h`

Upscalers: what makes a frame of the output's resolution from one drawn smaller, and the frames before it.

- `const tb_upscaler *tb_upscaler_dlss(void)`: NVIDIA DLSS Super Resolution
- `const tb_upscaler *tb_upscaler_metalfx(void)`: Apple MetalFX's temporal scaler

### `badger/vt.h`

VT sequences, written into a text builder: the cursor moved, shown or hidden, parts of a line or the screen erased, and styles set, for a program that draws on a terminal's main screen a part at a time.

- `void tb_vt_cursor_to(tb_text_builder *output, size_t row, size_t column)`: Move the cursor to a cell
- `void tb_vt_cursor_up(tb_text_builder *output, size_t rows)`: Move the cursor up
- `void tb_vt_cursor_down(tb_text_builder *output, size_t rows)`: Move the cursor down
- `void tb_vt_cursor_forward(tb_text_builder *output, size_t columns)`: Move the cursor right
- `void tb_vt_cursor_back(tb_text_builder *output, size_t columns)`: Move the cursor left
- `void tb_vt_cursor_column(tb_text_builder *output, size_t column)`: Move the cursor to a column of its row
- `void tb_vt_show_cursor(tb_text_builder *output, bool visible)`: Show or hide the cursor
- `void tb_vt_erase_line(tb_text_builder *output, tb_vt_erase part)`: Erase part of the cursor's line
- `void tb_vt_erase_screen(tb_text_builder *output, tb_vt_erase part)`: Erase part of the screen
- `void tb_vt_style(tb_text_builder *output, const tb_screen_style *style, tb_screen_colors colors)`: Set a style, from the terminal's default
- `void tb_vt_reset_style(tb_text_builder *output)`: Go back to the terminal's default style
