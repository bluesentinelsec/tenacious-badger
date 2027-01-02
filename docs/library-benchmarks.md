# The library benchmarks

What the library is held to, what proves each benchmark, and how each
stands. [AGENTS.md](../AGENTS.md#the-library-benchmarks) says why they
exist and how they are kept; decision
[0035](decisions/0035-library-benchmarks.md) records them. They are not the
performance benchmarks that `tb_bench` times ([benchmarks](benchmarks.md)),
though some of them are measured with it.

The library must build, with no `badger` host, no studio and no Ruby: a
command-line utility, a daemon, a desktop application, a 2D game, a 3D
game, an editor, and a framework of a developer's own made from its
primitives.

## How to read this page

Each benchmark has a letter, as the author gave them. Each row says what
must be true, what proves it, and how it stands:

- **Met**: a test that runs with the suite proves it.
- **Partial**: some of it is proven, or it is possible and nothing proves
  it. The row says what is missing, and links its issue.
- **Not met**: it cannot be done today.
- **Waits**: it needs a decision that is the author's
  ([open questions](../AGENTS.md#open-questions)).

A row is changed by the pull request that changes how it stands. The work
is tracked in #666.

## The score

The benchmarks give a score out of 100, by these weights. A category's
points are the share of its rows that are met, with a partial row counting
half.

| Category | Weight | Rows that count |
| --- | --- | --- |
| Correctness and reliability | 20 | The suite, the sanitizers and the analyzers on every platform; N, K's soak |
| Primitive API quality | 15 | A, B, R, S, T, the standards of ownership, errors, conventions and threading |
| Productivity API quality | 20 | The productivity targets, D, O |
| Composability and customization | 15 | C, E, the three ways |
| Performance | 10 | The performance rows |
| Portability and independent consumption | 10 | A, the examples on three platforms |
| Documentation and consistency | 5 | P, Q |
| Extensibility and compatibility | 5 | L, M, N |

The score is worked out when the first milestone's proofs are in place: a
number before then would be an impression, which is what the benchmarks
exist to replace.

Whatever it scores, the library fails outright while any of these is true:

| Hard failure | How it stands |
| --- | --- |
| The library requires the host executable | Not so: consumers link `badger` or `badger_static` alone (`consumers.static`, the installed-SDK checks in CI) |
| The productivity layer cannot be used on its own | Not so for the runner and the GUI; the pause and options screens are the host's today (O) |
| A primitive is out of reach beneath the productivity layer | Not so where measured; nothing yet proves it for every subsystem (E) |
| A default cannot be replaced without giving up the others | **So today**: the runner's timing, input and rendering are replaced only by leaving the runner (C) |
| A core operation requires Ruby | Not so |
| A native consumer must include a private header | Not so for what consumers do today; the host's screens are not public (#479, #480) |
| An ownership or error contract is ambiguous | Not measured for every function (Q) |
| An important capability can be tested only by launching the studio | Not so: demos' logic and windows are tested without one; the same must hold of examples |

## API quality

### The standards

| Standard | How it stands |
| --- | --- |
| Independent consumption | Met: a console program and one with a window, static and shared, against the installed SDK; a game and a tool that `badger new` makes, built, tested and run against an installed badger on each desktop platform (`tools/verify_install.py`); a program in C++ includes every public header (`cpp.*`), and MSVC, GCC and Clang build the whole project as C++ and pass its tests (`TB_BUILD_AS_CPP`); a Python program resolves every export (A) |
| Primitive independence | Met for a window, a file, a thread, an image, a GPU buffer and the data model, each a program that links only what it names; a simulation with no window runs and still links the window system (B) |
| Productivity independence | Partial: the runner and the GUI need neither the command line nor the studio; the pause and options screens are the host's (O) |
| Composability | Partial: the layers mix in the tree's own tests; no test compares them (E) |
| No hidden dependencies | Partial: no subsystem starts audio, jobs, file logging or Ruby behind a caller, and a console program on primitives holds no window, GPU backend, GUI or Ruby, checked (`holds_only_what_it_calls`). A game loop links the window system (#675); a console program on the runner links every front, because a description with no profile means a window (#676); a device on the null backend links the platform's other backends (#677) |
| Explicit ownership | Partial: about four in ten of the functions that return a pointer or a handle say in their own comment who releases it (Q) |
| Controllable defaults | Partial: settings and callbacks; a game's menus are replaced a layout, an item, a question, a string or a choice at a time (`game_menus.replace_*`); the runner's loop, input and frame are not replaced (C) |
| Error transparency | Partial: 48 result types with names, by one convention. `gui.h` has 195 functions that return `bool` for more than one reason, and `tb_app_run()` gives an exit code with its reason on standard error alone |
| Consistent conventions | Partial: descriptions are `_desc`, `_options`, `_config` and `_spec`; lifecycles are `create`/`destroy` and `open`/`close`; a failure's detail comes four ways |
| Thread safety | Met for the statement: every public function has one, checked in the suite. Not judged for truth |
| Runtime extensibility | Met for profiles, widget kinds, looks, data types and formats, behaviors, commands and audio decoders: each is added at run time (M). There is no registry of image decoders or importers (#671) |
| Hot reload | Partial (N) |
| ABI honesty | Met before 1.0.0: a consumer and a module compare one ABI version and are refused with a reason; a running program asks the library its version; every exported function is listed (L) |
| Documentation | Partial (P, Q): every function's comment is checked for its parameters, result, failure and ownership, with 107 findings left; the reference is not built by CI |
| Testability | Met in the tree: the GUI, the loop, the runner and the demos' windows are tested with no window and no GPU. A consumer tests its own code with the framework the SDK carries, `badger/test.h`, as `tests/consumers/static` does in CI. The golden-image comparison is not installed |

### A. The independent consumer

Three programs outside the library consume it: a C17 console program, a C17
graphical program, and a Python program through `ctypes`. None changes the
tree, copies an engine source, includes a private header or needs the host.
The C programs pass with the shared library and with the static one.

| What | Proof | Stands |
| --- | --- | --- |
| A console program, static and shared, against an installed SDK | `consumers.static`, `tests/consumers/shared`, `tests/consumers/foundation`, and the `hello`, `minimal_console` and `file_transform` [examples](examples.md) built alone (`tools/build_examples.py`), in CI on every platform | Met |
| A graphical program, static and shared, against an installed SDK | `examples/window`: its own window, renderer, GUI and loop, with the SDK's shader libraries beside it (`badger_target_shaders()`); `examples.window.*`, built alone by `tools/build_examples.py`, and `shared.fetch_content_window*` by FetchContent. It opens a window where CI has a display, and runs its logic where it has none | Met |
| A program that is one file, against an installed SDK and by FetchContent | `examples/carried_files`, whose files are packed and linked into it (`badger_target_files()`), and `shared.fetch_content_carried_files`, which carries the shader libraries too; and a whole game, `demo_program.foundry_is_one_file`, played alone in an empty directory | Met |
| A Python program reaching the public interfaces | `ffi.python_calls_the_library_and_finds_every_function`, in CI against the installed SDK: every function the headers export resolves by name, and eight modules are called for real. 70 functions are `static inline` and out of its reach (59 of `math.h`, 11 of `gui.h`) | Met |

### B. Primitive isolation

Every primitive works with only its documented prerequisites.

A test of the tree that links the whole library and happens not to call
another subsystem does not prove isolation. A program that links only what
it names does.

| A developer can | Proof | Stands |
| --- | --- | --- |
| Open a window without a Ruby VM | `examples.isolation_window.*`, and its static program holds no Ruby | Met |
| Read a file without the application runner | `tests/consumers/foundation`, against the installed SDK | Met |
| Start a thread without a renderer | `examples.isolation_thread.*`, holding no window, RHI, renderer, GUI or Ruby | Met |
| Decode an image without a GPU device | `examples.isolation_image.*`, holding the same none | Met |
| Make a GPU buffer without a scene | `examples.isolation_buffer.*`, on the null backend; it links the platform's other backends (#677) | Met |
| Use the data model without a project | `examples.isolation_data.*`, holding the same none | Met |
| Play an instrument without a sound device | `examples.isolation_instrument.*`, holding no device, mixer, MIDI port, window, renderer, GUI, loop or Ruby | Met |
| Run a simulation with no window | `examples.isolation_simulation.runs_with_no_window`; the loop links the window system all the same (#675) | Partial |
| Link a console program that holds no windowing, GPU backend or Ruby | `examples.<name>.holds_only_what_it_calls` (`tools/check_static_contents.py`) for `hello`, `minimal_console`, `file_transform` and the isolation programs, on primitives. A console program on the runner holds every front (#676) | Partial |

### C. The escape hatches

A developer on the runner (`tb_app_run`) replaces one default and keeps the
rest.

| Replaced | Stands |
| --- | --- |
| The frame's timing | Not met: the loop takes a clock (`tb_game_loop_options`), and the runner passes none |
| The input mapping | Partial: the loop's contexts are cleared and loaded; the runner cannot be given an input, or told to make none |
| A render pass | Partial: the `draw` callback and `tb_renderer_draw_custom()` record inside the scene's pass; no pass of a caller's own, with its targets and its place in the frame |
| A subsystem's allocator | Partial: the VFS, JSON, scripts, fonts, terminals, packages, containers and decoders take one, and so do the GUI and the immediate interface, the mixer and the audio facade, jobs, the input, and the data registry with its documents and scenes (`*_allocator.*`, `subsystem_allocators.subsystems_with_an_allocator_each_keep_their_memory_apart`). The mixer, the facade, jobs and the input take nothing from the heap; the GUI and the interface take one block, the frame's arena; the data model's arenas, which hold most of a document, stay on the heap (#737). Settings (#738), the renderer, the RHI and windows (#736) take none |
| Where resources are loaded from | Partial: a VFS mounts a source of the application's (`tb_vfs_source_functions`); the runner keeps its VFS to itself |

### L. ABI and maturity

| What | Proof | Stands |
| --- | --- | --- |
| A module of another ABI is refused with a reason | `tests/module`: one ABI version, `TB_ABI_VERSION`, and the runtime's identity; `module_registry.a_module_of_the_abi_before_is_refused` | Met |
| A consumer asks the library its version while it runs | `badger/runtime.h`: `core_runtime.*`, `examples.hello.says_the_version`, and from Python | Met |
| A removed or renamed public symbol is seen in review | `docs/api-symbols.txt`, compared with the headers by `ffi.api_symbols_self_test` and the Python check | Met |
| Every public API has a maturity, said in one place | [AGENTS.md](../AGENTS.md), principle 16, and `badger/runtime.h`: all are experimental until 1.0.0 | Met |
| A client built against one SDK runs on a newer compatible library | Not asked before 1.0.0 | Waits for 1.0.0 |

### M. Registry extensibility

A native module from outside the tree adds an entry to each registry, with
no change to the core, linked statically and loaded dynamically.

| Entry added | Proof | Stands |
| --- | --- | --- |
| An application profile | `module_registry.*`, `consumers.static_module`, `module_shared.*` | Met |
| A GUI widget kind, a look | `module_kit.*`, `module_kit_shared.*`, `gui_registry.*`: added, used, and taken back, refused while a widget of the kind exists or the GUI is drawn by the look | Met |
| A component type | `module_kit.*`: the type found, a scene that carries it loaded, its behavior run on the stack; `module_removal.*` | Met |
| A serializer | A format of the data model and its migration: `module_kit.*`, `module_removal.a_format_is_removed_with_its_migrations`. An image format cannot be added: nothing registers its decoder (#671) | Partial |
| An audio decoder | `tb_audio_add_decoder()`: `audio.a_decoder_of_the_callers_own_is_registered_and_used`; not yet lent to a module through its host | Met |
| A command | `module_kit.*`, run through `tb_command_main()` with its streams given; `examples.module.runs_the_modules_command` | Met |
| A module built against an installed SDK | `examples/module`, static and dynamic, built alone by `tools/build_examples.py` on every platform | Met |

### N. Hot reload

| Replaced while running | Proof | Stands |
| --- | --- | --- |
| A shader | | Not met: nothing in the renderer watches or reloads one |
| A GUI layout file | `gui_watch.a_watched_file_is_loaded_again_when_it_changes`, by polling | Met |
| A GUI theme | `gui_theme_file.watched_files_load_again_as_they_change`, by polling | Met |
| A native module | `module_kit.*`, `module_kit_shared.*`: reloaded twice by `tb_module_registry_reload()` while its GUI runs, its kinds and looks taken back, nothing left allocated; no state is carried over (#672) | Partial |
| An asset | | Not met: there is no asset system |
| A script | | Not met |
| A file changed on disk is noticed without polling | `platform_watch.*`, `core_watcher.*`, `settings_watch.*` | Met for directories and settings files; the GUI's watches still poll (#712) |

### Q. Documentation consistency

| What | Proof | Stands |
| --- | --- | --- |
| Every public function states its threading contract | `tools/check_contracts.py`, in the suite: 2,720 functions (one it does not read: #723) | Met |
| Every public function has a comment with its purpose | `source_checks.api_docs`: all 2,721, kept so by the check | Met |
| Every parameter and result is documented | `tools/check_api_docs.py`, with a ratchet (`tools/api_docs_baseline.txt`): 58 findings left, 53 of them in `app.h`, `game_loop.h` and `options_menu.h`, which were being reshaped (#723) | Partial |
| Every public function states ownership, lifetime, errors and preconditions where it has them | The same check: 646 of 672 functions that give a pointer or a handle say whose it is; failure is checked for results and pointers; preconditions are not checked. An audit of 250 of the 1,376 rewritten comments against their sources found none false by the comment's fault and eight incomplete (#741); 21 older comments name no result (#740). Eight functions are left unsaid until their behavior is decided (#722) | Partial |
| A function of one layer names its counterpart | | Partial: `app.h`, `gui.h`, `canvas.h`, `sprite.h`, `input.h`, `camera2d.h`, `collision2d.h`, `fade.h`, `audio.h`, `mixer.h`, `save.h` and `data.h` do |

### R. A competent string library

Strings are what nearly every program handles, so they are held to the
standard of a string library of their own: views and owned strings, strict
UTF-8, the operations programs need, measured speed, and contracts that are
proven. [Strings](strings.md) is the reference, and decision
[0038](decisions/0038-string-library-benchmarks.md) records the benchmark.

| What | Proof | Stands |
| --- | --- | --- |
| 1. Views that borrow, an owned string that grows, C strings on demand, the zero value valid | `text.h`, `text_builder.h`, `str.h`; `core_text_builder.the_zero_builder_is_empty_and_ready_on_the_heap`, `.growth_is_geometric_so_appending_is_linear`, `.finishing_hands_over_exactly_the_bytes_of_the_text`, `.a_builder_in_an_arena_is_released_with_the_arena` | Met |
| 2. UTF-8: validation with the offset of the error, counting, decoding and encoding, walking both ways, no silent replacement, a fast path, exhaustive tests | `utf8.h`; `core_utf8.*`: every scalar round-trips, random bytes against a byte grammar, every bad byte at every position of 0 to 80 bytes, and random texts against a decoder of one scalar at a time; `core_utf8_kernels.*` holds the SIMD kernel to its contract | Met |
| 3. Compare (also ignoring ASCII case), find and rfind, find any and not any, slices, concatenation, replace (once, `n` times, all; in place in a builder), split and join as views, ASCII case, hashing | `core_text.*`, with references for each: `random_replacements_agree_with_a_replacement_one_byte_at_a_time`, `split_then_join_gives_the_text_back`, `random_searches_agree_with_searches_one_byte_at_a_time`, `random_comparisons_ignoring_case_agree_with_folding_one_byte_at_a_time`, and the builder's `random_replacements_in_place_agree_with_making_a_new_text` | Met |
| 4. Measured at 16 B to 1 MiB against `memchr`, `strlen`, `strstr`, `memcmp`, `memcpy` and a scalar loop: ASCII validation and search within 1.5 to 2 times `memchr`, other UTF-8 within 3 to 4 times the ASCII path, appends amortized | `tb_bench strings`. ASCII validation is faster than `memchr`, a search within 3% of it, and appends are amortized (at most 15 growths for 100,000 appends). Other UTF-8 is 15 times the ASCII path and 8.5 times `memchr` on NEON, and x64 is not yet measured (#770); slower cases are in #771 | Partial |
| 5. Failure and contracts: allocation failure forced, sizes checked for overflow, every function's threading contract, immutable texts read by many threads | `core_text_builder.try_reserve_reports_what_reserve_would_end_the_process_for`, `.a_builder_that_cannot_grow_ends_the_process`, `core_text.splitting_and_replacing_the_empty_text_violate_the_contract` (a replacement too large for memory is refused before it allocates), the contract traps; `core_thread_safety.every_thread_can_read_one_text_and_build_its_own`; `source_checks.contracts` | Met |
| 6. A builder and a formatter over an arena, UTF-16 conversion, and a console program on the string library that needs no window, GPU or Ruby | `tb_text_builder_append_format`, `tb_utf8_to_utf16`; `examples/text_search`, with `examples.text_search.holds_only_what_it_calls` | Met |

### S. A competent regex library

Regular expressions are held to the standard of a regex library of their
own: exactly the safe subset of the syntax, matched in time linear in the
text, on the string library's views, with contracts that are proven.
[Regular expressions](regex.md) is the reference, and decision
[0039](decisions/0039-regex-library.md) records the benchmark.

| What | Proof | Stands |
| --- | --- | --- |
| 1. The syntax: literals, alternation, greedy and lazy counted repetition, classes and their escapes, anchors, groups of every kind, bounded lookahead, `\p{...}` and scripts, case-insensitive, multiline and dot-all; and the refusal at compile time, with offset, length and reason, of backreferences, recursion, subroutine calls, conditionals, lookbehind and unbounded lookahead | `regex.h`; `core_regex.*`: a table for each kind of syntax, `every_unsafe_or_unknown_form_is_refused_where_it_is_written` (51 refusals, each with its result, offset and length), `the_limits_are_reached_exactly_and_refused_one_past` (nesting 250, counts 1,000, groups 1,000, lookahead 256), `the_empty_pattern_and_the_empty_text_match_as_documented`. Bounded lookbehind is refused too, for the author to rule on (#775) | Met |
| 2. Matches on code-point boundaries; numbered and named groups, including those that did not take part; leftmost-first, empty matches and iteration documented; a matched view used with the string library | `core_regex.matches_over_two_three_and_four_byte_text_take_whole_characters`, `.groups_capture_by_number_and_by_name_and_may_not_take_part`, `.a_matched_view_is_used_directly_with_the_string_library`, `.random_patterns_match_as_a_backtracking_reference_does` (3,000 random patterns over 1- to 4-byte text, every group compared) | Met |
| 3. Linear time for every accepted pattern, measured at 16 B to 1 MiB: literals, classes, alternation, captures, lookahead, Unicode beside ASCII, compile time, adversarial patterns; beside `memchr`, `strstr`, a scalar loop and the system's `regexec` | `tb_bench regex`: the time per byte is the same at every size for every pattern, `(a*)*b` and `(?:a?){30}a{30}b` included (`core_regex.patterns_that_make_a_backtracker_exponential_finish_on_long_text` runs them on 64 KiB). A literal is as fast as `memchr`; `[0-9]+` is 4 times a byte loop; patterns with classes are 13 to 42 ns a byte, faster than macOS's `regexec` but not yet a DFA's speed (#774); x64 is not yet measured (#774) | Partial |
| 4. An immutable pattern shared by threads; reusable match state, so that matching allocates nothing; spans and `tb_text` views; the threading contract; an independent consumer | `core_regex.a_pattern_and_a_matcher_take_all_their_memory_from_their_allocators` (no allocation in 200 searches), `.one_matcher_is_reused_across_texts_and_searches`, `.a_matched_view_is_used_directly_with_the_string_library` (the text freed after the match); `core_thread_safety.every_thread_can_match_one_compiled_pattern`; `examples/regex_search`, built alone against the installed SDK | Met |
| 5. Errors with a location, nothing silent, no read past the input, no invalid UTF-8 returned, fail-fast allocation | Every result of `tb_regex_result` is tested; `core_regex.bytes_that_are_not_utf8_match_nothing_so_a_match_is_always_utf8`, `.random_texts_never_yield_a_match_that_splits_a_character` (random bytes, every match checked), `.running_out_of_memory_ends_the_program_as_every_allocation_does`, `.a_call_that_breaks_its_contract_is_caught`, under AddressSanitizer in CI | Met |
| 6. Unicode: no sequence split, the ASCII and Unicode policy of `\w \d \s \b` documented, `\p` tested, case-insensitive matching tested on ASCII and Unicode, vectors with U+FFFD and 4-byte sequences | `core_regex.the_word_classes_are_ascii_unless_the_unicode_flag_is_set`, `.unicode_properties_and_scripts_match_their_characters`, `.case_is_ignored_by_simple_unicode_folding_on_ascii_and_beyond` (k, K and KELVIN SIGN; σ, Σ and ς; ß and ẞ; Deseret); `core_unicode_data.*` holds the generated tables to their order | Met |

### T. The REPL primitives

A REPL, a line editor and a GUI's text field are made of the same parts:
text edited at a cursor, a history, keys bound to actions, and completion.
They are held to the standard of a readline of their own, made of primitives
that know no terminal. [Editing](editing.md) is the reference, and decision
[0040](decisions/0040-repl-primitives.md) records the benchmark. The Ruby
REPL built on them ([repl](repl.md)) is held to rows 8 and 9, which decision
[0041](decisions/0041-ruby-repl.md) records.

| What | Proof | Stands |
| --- | --- | --- |
| 1. A line editor's buffer: insert, delete, backspace and overwrite, by byte and code point; moves by character, word, line, buffer and column; a kill ring with kill, yank and yank-pop; bounded undo and redo; several lines; the region changed since it was drawn; syntax-coloring hooks; the buffer owns its text, views last until the next change, no globals | `edit_buffer.h`; `edit_buffer.*`: empty, one-line, several-line, ASCII and multi-byte text; `.undo_and_redo_restore_the_cursor`; `.thousands_of_random_edits` (5,000 random edits under the counting allocator, each change replayed on a copy drawn before it, then all undone and redone); `.the_change_since_drawing`; `.a_highlighters_ranges_are_checked`; the line editor drawn byte for byte (`terminal_line_editor.*`) | Met |
| 2. History: append, previous and next, jump to an entry; persistence as strings, with the file apart; incremental search both ways; times; a size with eviction; entries apart from the buffer | `line_history.h`; `line_history.*`: `.eviction_round_the_ring`, `.an_incremental_search`, `.searches_that_match_nothing`, `.encoding_round_trip`, `.files`, `.a_hundred_thousand_entries`; `edit_actions.recalling_restores_the_buffer_exactly` and `.searching_restores_or_takes` (the buffer and its cursor given back exactly); `tb_bench edit` at 10,000 and 100,000 entries | Met |
| 3. Key binding: a keystroke of characters, named keys, modifiers and sequences; a table of bindings to actions and callbacks; Emacs's defaults; rebinding while it runs; no terminal | `keymap.h`, `edit_actions.h`; `keymap.*`: `.sequences` (Escape, `C-x C-s`), `.conflicts_and_prefixes`, `.rebinding_while_it_runs`; `edit_actions.an_editor_driven_by_keys` (every edit by keys alone), `.actions_of_a_programs_own`; `terminal_line_editor.rebinding_keys` | Met |
| 4. Completion: pluggable prefix extraction; candidates from a list or a function, filtered and ranked; prefix and subsequence matching documented; display, description and tag; next, previous, accept (replacing the prefix) and cancel; a layout in columns or pages; providers; an explicit session object | `completion.h`; `completion.*`: `.finding_the_word`, `.a_word_function_and_a_wider_start`, `.matching_by_prefix`, `.matching_ignoring_case` (beyond ASCII), `.matching_a_subsequence`, `.accepting_and_cancelling`, `.a_custom_provider`, `.columns_and_pages`, `.a_hundred_thousand_candidates` (linear, counted); `edit_actions.completing_with_tab`, `.cycling_through_candidates` | Met |
| 5. A terminal: raw mode put back, keys read without blocking, the cursor placed, clearing, colors and attributes, resizes, partial updates | `terminal.h` (raw mode and its restore tested on a pseudo-terminal and a pseudoconsole, `platform_terminal_posix.*`, `platform_terminal_win32.*`), `vt.h` (`terminal_vt.*`: every sequence byte for byte, styles at 16, 256 and true colors and none), `terminal_vt.a_resize_redraws_the_line`, the line editor drawing only its own rows | Met |
| 6. Help from the primitives: bindings with actions' names and descriptions, completion sources, candidates with descriptions | `tb_keymap_write_help()`; `edit_actions.a_help_listing_from_the_primitives` builds one from the keymap, the sources and the candidates; `examples/mini_repl`'s `keys` command (`examples.mini_repl.lists_its_keys`) | Met |
| 7. Competent: a mini-REPL in a few dozen lines; explicit ownership; correct UTF-8; tested without a terminal; keystroke latency, large history search and large completion lists measured; the same primitives drive a terminal and a GUI REPL | `examples/mini_repl` (its wiring is `repl_open()` and `press()`), driven by keys with no terminal in its tests and by the line editor on one; `tb_bench edit`: a keystroke 0.34 µs in a line and 11.5 µs in 1 MiB, a key from the terminal to the line drawn 1.7 µs, history search 36 ns an entry, completion 116 to 201 ns a candidate. The same primitives drive a GUI REPL: `badger/ruby_repl_view.h` feeds the REPL's edit context the keystrokes `badger/window_keys.h` makes of a window's keys, tested through a GUI with no window (`ruby_repl_view.*`: typing and Enter, Tab and Ctrl+A, Ctrl+C with type-ahead, `gets`, a paste), and `examples/ruby_desktop` is a desktop application of one | Met |
| 8. A Ruby REPL on the primitives: expressions evaluated and their values shown, entries of several lines, a history, completion of Ruby's names; reachable through the C API; started by a `badger` command and an example; tested headless by feeding keys and checking what each entry gives | `ruby_repl.h` over `tb_script_session_*` (`script.h`); `badger repl`; `script_session.*` (locals kept, `_`, errors that count lines, whether an entry is whole, tokens, names, a receiver's members found without running it, `require` paths); `ruby_repl.*` by keys alone: `.typed_entries_are_evaluated_and_their_values_printed`, `.an_unfinished_entry_goes_on_to_a_new_line`, `.tab_completes_rubys_names`, `.completion_runs_nothing`, `.a_require_completes_the_directorys_scripts`, `.the_history_outlives_the_repl_in_its_file`, `.plain_input_is_read_an_entry_at_a_time`, and `.a_terminal_is_read_through_the_line_editor` on a virtual terminal; `host_command_repl.*` runs `badger repl --keys` in process; `examples/ruby_console` embeds it with a class defined in C, tested by keys. Ctrl+C does not yet stop a running entry (#783) | Met |
| 9. The REPL's cost measured, and no hidden dependency: no window, GPU or host; its state, history file and console the caller's to choose | `tb_bench repl`: an entry evaluated 1.4 µs through a session and 1.9 µs through the REPL, an entry's tokens 2 µs at 80 bytes and 93 µs at 4 KiB, a key with its colors 2 µs, Tab after a receiver 29 µs; `ruby_repl.a_callers_state_is_borrowed`; `examples/ruby_console` built alone against the installed SDK, `WITHOUT windowing rhi renderer gui` | Met |

## Productivity

### The productivity targets

Calls a developer makes on the productivity layer, with the primitive layer
beneath for full control. A target is a design aim: explicit, understandable
code is preferred to a clever one-liner.

| Task | Target | Today | Stands |
| --- | --- | --- | --- |
| Open a window | 1 to 3 | 1: `tb_app_run()` | Met |
| Load and display an image | 3 to 5 | 3: `tb_image_load()`, `tb_canvas_draw_image()`, `tb_image_destroy()` (`image_load.an_image_from_a_file_is_load_draw_destroy`) | Met |
| Play an audio file | 1 to 3 | 3: `tb_audio_open()`, `tb_audio_play()`, `tb_audio_close()` (`audio.plays_a_file_in_one_call_and_decodes_it_once`); the runner does not open it yet (#614) | Met |
| A mapped action from a key and a pad | 1 to 3 | 2: `tb_input_map_action()`, `tb_input_pressed()`; 3 with the call that gives the input (`input_quick.an_action_is_mapped_in_one_call_and_read_in_another`) | Met |
| A ticking application | One description | One, for a window; a program with a terminal or with no front has no tick | Partial |
| A GUI button | One declaration | One | Met |
| Save and load application state | 1 to 3 | Preferences through settings: 2. A structure: 3: `tb_data_struct_defaults()`, `tb_data_struct_load_file()`, `tb_data_struct_save_file()` (`data_struct.a_structure_is_saved_to_a_file_and_loaded_in_one_call_each`) | Met |
| Switch the rendering backend | One setting | One at start; while running, only the options menu switches | Partial |
| Start background work | One call | `tb_jobs_run()`; the runner hands out no scheduler | Met |
| Run a headless service | One description | One; a request to stop is a primitive (`shutdown.h`) that the runner does not yet follow | Partial |

### D. The minimal useful application

The smallest meaningful program of each profile, as an example, with its
lines and concepts counted.

| Profile | Proof | Stands |
| --- | --- | --- |
| Console: arguments, a file processed, errors, an exit code | `examples/minimal_console`, `examples.minimal_console.*`: 80 lines of code, 6 concepts, 2 releases by hand | Met |
| Desktop: a window, a GUI, input, a preference kept, a clean exit | | Not met: no example |
| Game: a display, a scene, mapped input, a simulation, a sprite, sound | | Not met: no example; about 250 lines of infrastructure today |

### P. Discoverability

| What | Proof | Stands |
| --- | --- | --- |
| A reference of the public C API | Doxygen, built by hand (`make doc`) | Partial: not built or published by CI |
| A cheat sheet of the C API | [`docs/c-cheatsheet.md`](c-cheatsheet.md), written from the headers by `tools/c_cheatsheet.py` and kept by `source_checks.c_cheatsheet` | Met |
| A minimal example for each major subsystem | `@code` in most headers, compiled by nothing | Partial |
| Examples of each layer, and a page on choosing one | | Not met |

## Capability

Each profile has a reference application, an example under `examples/`.

### F. Console application: a file transformation utility

| Capability | Stands |
| --- | --- |
| Argument parsing, configuration, logging, filesystem, streams of any size in bounded memory | Met in the library (`cli.h`, `command.h`, `log.h`, `fs.h`, `stream.h`) |
| Tested without spawning a process | Met in the library (`tb_command_main()` with its streams given) |
| Environment variables, the standard streams as streams | Met (`environment.h`, `tb_stream_open_standard()`; `platform_environment.*`, `examples.file_transform.pipes_carry_bytes_as_they_are`) |
| Errors with one structure across modules | Partial: each module has its results and their names; a copy says which stream failed |
| Cancellation, progress on a terminal | Met (`cancel.h`, `progress.h`; `core_cancel.*`, `core_progress.*`, `examples.file_transform.an_interrupt_leaves_no_partial_output`). A read that blocks is not interrupted (#689) |
| The reference application, and a file of several gigabytes in bounded memory | Met: `examples/file_transform`; `examples.file_transform.gigabytes_are_transformed_in_bounded_memory` puts 4 GiB and a byte through with under 256 KiB allocated |

### G. Desktop application: a text editor or a file browser

| Capability | Stands |
| --- | --- |
| Menus, tool bars, resizable layouts, dialogs, shortcuts, mouse, scrolling, text editing, themes, kept preferences, high DPI | Met in the library; proven by demos, which are the studio's |
| Docked panels, an asset browser, a 3D viewport in an editor | Met, by the level designer demo |
| Keyboard navigation and accessibility | Partial: roles and names for every widget; no bridge to the systems' assistive technology (#647) |
| The system's clipboard | Met in the library: `tb_clipboard_*` on Windows, macOS, X11 and Wayland, and `tb_gui_use_system_clipboard()`; `platform_clipboard.*`, `gui_system_clipboard.*`. Wayland's is unproven against a seat (#679); the runner and the demos are not handed it yet (#680) |
| Several windows | Not met: a renderer draws to one window (#632) |
| Input methods, right-to-left and shaped text | Not met |
| The reference application as an example | Not met: the text editor and the file browser are demos |

### H. Console GUI: a terminal system monitor

| Capability | Stands |
| --- | --- |
| Colors and styles, resizing, the terminal put back on every exit | Met |
| Keys, windows of a screen, a line of input | Partial: primitives, with no focus and no layout |
| Scrolling content, tables, widgets | Waits: the toolkit's shape is an open question (#610) |
| Updates on a timer | Not met: the runner waits for a key forever |
| The processor, memory and processes of the system | Met: `badger/system.h` (`platform_system.*`); what a monitor still lacks is #717 |
| The reference application | Not met |

### I. 2D game: a small platformer

| Capability | Stands |
| --- | --- |
| Input mapping; a pad that goes and comes back | Met |
| Sprites | Met: `tb_image_load()`, `tb_image_load_sheet()` (`image_load.*`) |
| Sprite animation | Met: `tb_sprite_player`, `tb_canvas_draw_sprite_frame()` (`sprite_player.*`, `canvas_frame.*`) |
| Cameras | Met: `tb_camera2d`, which follows, clamps, snaps and shakes (`camera2d*`); a turned camera's view does not turn (#699) |
| Audio | Partial: buses, clips, and a music stream with crossfades and counted underruns (`audio.music_*`, `audio_mixer_stream.*`); WAV alone (#703) |
| Scene transitions | Partial: a frame's fade and transition are the library's (`fade*`); a consumer without the host has no scene stack that uses them |
| Collision queries | Met in 2D: overlap, contact, rays and sweeps of boxes, circles, capsules and polygons, a grid of tiles, a broad phase, and move and slide (`collision2d*`); slopes are left out (#700) |
| Deterministic replay | Met: a recording in a file, checked against the input it was made for (`input_recording.*`, `kit_2d.a_platformer_plays_and_replays_from_a_saved_recording_to_the_same_place`); the game loop does not check it itself (#701) |
| Saved games | Partial: slots with backups, documents that migrate, autosaves and continue are the library's (`save_store.*`, `save_games.*`); the reference application does not use them yet |
| The reference application | Not met |

### J. 3D game: a third-person prototype

| Capability | Stands |
| --- | --- |
| Cameras, configurable quality, a backend switched with handles kept | Met |
| Meshes and materials, animated characters, lighting, scenes, profiling | Partial |
| Shadows, asset streaming, a model decoder | Not met |
| Collision | Waits: the scope of physics is an open question |
| The reference application | Not met |

### K. Daemon: a background asset-processing service

| Capability | Stands |
| --- | --- |
| Worker threads, headless running | Met |
| Task scheduling | Met: dependencies, two priorities, and jobs that are cancelled, delayed, repeated, bounded and report how they ended (`jobs_cancel.*`, `jobs_timers.*`, `jobs_bound.*`, `jobs_wait.*`, `jobs_outcome.*`) |
| Structured logging | Met: fields of keys and values, lines as text, JSON or `key=value`, and a file that rotates (`core_log_fields.*`, `core_log_file.*`) |
| Cancellation, a clean stop on a signal | Met as primitives (`cancel.h`, `shutdown.h`; `platform_shutdown.*`) |
| Filesystem watching, configuration reloaded | Met as primitives and one productivity call each: `badger/watch.h`, `badger/watcher.h`, `tb_settings_watch_file()` (`platform_watch.*`, `core_watcher.*`, `settings_watch.*`) |
| The reference application, and a soak under load | Partial: the job system is soaked (`jobs_soak.a_service_under_load_ends_clean_and_does_not_grow`); no reference application |

### O. The polished game

A small complete game on the productivity layer, whose developer wrote its
rules and no infrastructure.

| The library gives, unasked | Stands |
| --- | --- |
| Keyboard and gamepad menu navigation; display settings applied; a clean shutdown | Met (`game_menus.the_keys_and_the_mouse_work_the_menus_too`, `game_menus.a_whole_game_is_played_through_its_menus_by_a_gamepad`) |
| A pad that goes: the game pauses and waits | Met: the reconnect prompt names the player and what to press (`game_menus.the_reconnect_prompt_names_the_player_and_goes_when_they_are_back`) |
| An options menu | Met in the library: its layout is embedded, it is used alone with a GUI and the settings, its Graphics tab offers what can run (`options_graphics.what_cannot_run_is_not_offered`), and its Controls tab rebinds (`game_menus.the_options_screen_is_used_alone_with_a_gui_and_the_settings`, `game_menus.the_controls_tab_lists_the_games_bindings_and_rebinds_them`); the host keeps its own copy (#729) |
| Pause and resume | Met: the pause menu follows the loop (`game_menus.the_pause_menu_follows_the_loop_and_closes_three_ways`, `game_menus.a_loop_the_game_paused_itself_stays_paused`); the loop does not say who paused it (#730) |
| Audio settings applied | Partial: a field of `tb_audio_options`, applied each `tb_audio_update()` (`audio.follows_the_settings_volumes_each_update_until_told_not_to`); the runner does not open the facade (#614) |
| A main menu, saved games, a frame's transitions | Partial: `badger/game_menus.h` joins them (`game_menus.a_whole_game_is_played_through_its_menus_by_a_gamepad`, `game_menus.screens_change_through_the_fade_and_at_once_without_one`); no example game uses them and nothing has looked at them in a window (#733) |

## Composability

### E. Two implementations, one outcome

The same small application from primitives alone and on the productivity
layer, compared by a test that runs with the suite: what is drawn, its
state, its input, what it owns, how it fails, and its cost.

| What | Stands |
| --- | --- |
| Both draw through one primitive, and a frame is captured from either | Met in the library (`tb_canvas_*`, `tb_renderer_capture_next_frame()`) |
| Pixels with no GPU, to compare on any machine | Not met: the null backend draws nothing, and there is no software backend |
| The comparison | Not met |

### The same application three ways

The first benchmark. A small 2D game with a GUI, saved games and sound:
**A** from primitives alone; **B** on the productivity layer; **C** as B,
with its rendering, input mapping, resource loading and timing replaced.

| Measure | Wanted | Stands |
| --- | --- | --- |
| Behavior | The three alike | Not met: B and C cannot be written yet |
| Application code | B about half of A | |
| Steady-state cost | B within 5% of A | |
| Customization | C replaces each default alone | |
| Reuse | C keeps most of what B saved | |

## Performance

Measured with `tb_bench` and compared between builds; no frame rate is a
target.

| What | Stands |
| --- | --- |
| A change compared with its base in CI | Met: "Benchmarks against the base", which reports and never fails; and against a baseline kept for a machine (`compare_benchmarks.py --baseline`) |
| Median, 95th percentile, operations a second, peak memory, allocations | Met for every case; bytes, the heap's peak and what it kept with `--memory` (`benchmarks.the_statistics_give_the_known_answers`). GPU utilization is not measured (#688) |
| A primitive against the native call it wraps | Met for the mutex, clock, thread, file, virtual memory and the heap (`tb_bench native memory`). Overheads found: the heap 52% to 58% (#682), the clock 18% and virtual memory 11% (#683). GPU resources, command submission and events are not measured (#688) |
| The productivity layer against its primitive | Measured, not met (`tb_bench layers`): none of four pairs is within 5%. A canvas sprite costs four times its quad (#684); the input tick, the loop's step and a layout file are exceptions for the author to rule on (#687) |
| A GUI of 1,000 widgets; 100,000 small tasks | Met; a batch from one thread slows with every worker (#686) |
| 10,000 sprites; a registry of 10,000 entries; 100 MB serialized; 1 GB streamed; 10,000 assets | Measured (`tb_bench --scale`, `benchmarks.every_case_at_scale_runs`), with findings (#685): assets are files through the VFS, and the data model's document is 50 MB, since `tb_data_load()` stops at 64 MiB |
| Strings at 16 B to 1 MiB against the C library | Met for ASCII validation, search, comparison and appends; partial for other UTF-8 and unmeasured on x64 (R.4, #770, #771) |
| Regular expressions at 16 B to 1 MiB, linear on adversarial patterns | Met for linear time and literals (as fast as `memchr`); patterns with classes at 13 to 42 ns a byte await a lazy DFA, and x64 is unmeasured (S.3, #774) |
| 100,000 instances drawn | Partial: draws that are alike are instanced, 10,000 of them timed by `tb_bench scale_draws`; a frame's uploads hold about 85,000 |
| 100,000 and 1,000,000 entities | Waits: the ECS is an open question |

## The milestones

| Milestone | Proves | Stands |
| --- | --- | --- |
| 1. The library architecture | A, B, L, M, Q | A, L and M met but for a registry of decoders; B but for the loop and the runner; Q waits for the documentation sweep |
| 2. The productivity architecture | The targets, D, F, G, H, K | Not started |
| 3. Game development expertise | I, O | Not started |
| 4. The escape hatches | C, E, the three ways | Not started |
