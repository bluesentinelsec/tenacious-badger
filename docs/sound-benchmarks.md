# The sound engine's benchmarks

What the sound engine is held to, what proves each benchmark, and how each stands. The author gave
them on 2027-01-01; decision [0068](decisions/0068-the-sound-engine.md) says what was decided with
them, and [#1025](https://github.com/bluesentinelsec/tenacious-badger/issues/1025) tracks the work.
How sound is used is in [audio](audio.md).

- **Met**: a test that runs with the suite proves it, and the row names it.
- **Partial**: some of it is proven. The row says what is missing.
- **Not met**: nothing proves it.

A demonstration that sounds convincing proves nothing here. A row is changed by the pull request
that changes how it stands. A priority is critical for the foundation and high for the first
release; where the author named none, it is high.

## The parts

Each part knows only those it is built on.

| Part | What it does | Must not know |
| --- | --- | --- |
| Devices (`platform`) | Native devices, callbacks and their events | Instruments, scores, the GUI |
| Mixing (`audio`) | Buffers, voices, routing, streams, places in space | Scores, MIDI hardware, scenes |
| Signal processing | Oscillators, filters, envelopes, modulation | Devices, instruments, the GUI |
| Effects | Processors of sound, and their graph | Instruments, scores |
| Instruments | Definitions, synthesis, voices | Devices, scores |
| Sequencer | Musical events, tempo, transport | Scores, hardware |
| MIDI | Messages, ports, files | Instruments, scores |
| Music | MusicXML, read and written | Devices, synthesis |

## API quality

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| API-01 | Independent consumption | External C17 program synthesizes audio using installed SDK | Critical | Met: `examples/headless_synth`, built against the installed SDK |
| API-02 | Primitive independence | Generate PCM without device, GUI, Ruby, or host | Critical | Met: the same program holds no window, renderer, GUI or Ruby |
| API-03 | Productivity independence | Play sounds using facade without studio or scenes | Critical | Met: `audio_unit.a_band_plays_on_the_music_volume_until_it_is_released`, with no scene, studio or command line |
| API-04 | Composability | Mix custom DSP with built-in instruments and effects | Critical | Met: `examples/synth_three_ways` plays an instrument of its own, written with DSP primitives, through the engine's sequencer, voices and echo, and mixes the parts itself |
| API-05 | Explicit ownership | Counting allocator validates resource lifetimes | Critical | Met: every allocation goes back to a counting allocator in the tests of bands, instruments, mixers and the facade |
| API-06 | Error transparency | Invalid operations return actionable errors | Critical | Met: every result has a name and every refusal a reason, with a file's line and column: `band.refuses_what_it_cannot_do_and_says_which`, `instrument_preset.what_is_wrong_is_told_with_its_place`, `sequence_file.what_is_wrong_is_refused_with_its_place`, `audio.a_file_that_cannot_be_played_says_why`, `band_export.what_cannot_be_written_says_why` |
| API-07 | Thread contracts | Every public function documents permitted threads | Critical | Met: every public function states its contract, and a check holds every header to it (`tools/check_contracts.py`) |
| API-08 | Runtime registration | Register a new instrument without editing core code | Critical | Met: `instrument` tests register a type from outside |
| API-09 | Hot reload | Replace instrument data while playback continues | High | Met: `instrument.a_preset_is_replaced_while_it_plays` |
| API-10 | Stable handles | Instrument and voice handles survive supported resource replacement | High | Met: the handle stays; the same test |
| API-11 | ABI validation | Reject incompatible modules with diagnostic | High | Met: a module that brings instruments is a native module as any other: `module_registry.a_module_of_the_abi_before_is_refused`, `module_runtime.a_module_of_another_copy_of_the_runtime_is_refused` |
| API-12 | C17 portability | MSVC, GCC, Clang builds | Critical | Met: CI builds and tests the engine with MSVC, GCC and Clang, warnings being errors |
| API-13 | C++ compatibility | Public headers and source compile under required C++ configurations | High | Met: CI compiles the whole engine, its tests and its headers as C++ too |
| API-14 | FFI compatibility | Python ctypes calls audio primitives | High | Met: Python writes a piece and renders it |
| API-15 | Independent allocation | Audio subsystem accepts its own allocator | Critical | Met: `instrument.rendering_allocates_nothing`, `band.rendering_allocates_nothing_and_everything_is_given_back`, on a counting allocator |
| API-16 | No hidden initialization | Instrument creation does not initialize unrelated systems | Critical | Met: `examples/isolation` (`isolation_instrument`), whose static program holds no device, mixer, MIDI port, window, renderer, GUI, loop or Ruby |
| API-17 | Configurable defaults | Replace any facade policy independently | Critical | Met: a band's types, allocator, rate, graph, player and instruments are each replaced alone (`band` tests), and `examples/synth_three_ways` replaces the oscillator and the mix and keeps the rest |
| API-18 | Data migration | Versioned instrument definitions migrate correctly | High | Met: `instrument_preset.an_older_file_is_brought_up_to_date` |
| API-19 | Documentation | Doxygen and examples cover every public operation | High | Met: `tools/check_api_docs.py` finds nothing missing from the audio headers; seven programs under `examples/` |
| API-20 | Shared/static parity | Identical audio results from both library variants | High | Met: `examples.synth_three_ways.sounds_the_same_from_either_library` compares the files that the two write |

## Real-time audio

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| RT-01 | Allocation-free callback | Zero allocations during processing | Critical | Met: `band.rendering_allocates_nothing_and_everything_is_given_back`, `instrument.rendering_allocates_nothing`, and `audio_callback` tests, whose allocator refuses one that renders; none in any workload of `tb_bench scale_sound` |
| RT-02 | Nonblocking callback | No blocking mutexes, waits, or filesystem calls | Critical | Met: `audio_callback.a_band_renders_in_the_middle_of_whatever_controls_it` and the same of a mixer: blocks are rendered on one thread while it is in the middle of a change, which would wait for ever for any lock |
| RT-03 | Bounded processing | Processing completes within buffer deadline | Critical | Met: no block of a workload that is named below was late (`tb_bench scale_sound`, [benchmarks](benchmarks.md#workloads-at-scale)); the slowest of each is there too |
| RT-04 | Stable playback | No underruns under defined reference workloads | Critical | Met: the same, for 20 seconds of blocks each, rendered without a device; `audio.music_is_fed_on_a_worker_when_given_a_scheduler` for what is streamed |
| RT-05 | Thread-safe commands | Game thread can schedule audio without data races | Critical | Met: `band.is_controlled_while_another_thread_renders_it`, and the like for instruments, graphs, mixers and sequencers |
| RT-06 | Independent timing | Audio remains stable during variable game FPS | Critical | Met: `audio_device.a_game_that_stutters_is_not_heard`: the same samples at 190 frames a second and when it drops to two |
| RT-07 | Device recovery | Recover from supported device changes | High | Met: each platform's backend moves a stream to the device there is; `audio_device.sounds_go_on_while_the_device_is_lost` for when there is none |
| RT-08 | Sample-rate conversion | Correct playback across supported sample rates | High | Met: `audio_mixer_stream.a_stream_at_another_rate_is_the_same_sound`, `resampler` tests |
| RT-09 | Voice management | Predictable voice allocation and stealing | High | Met: `audio_mixer.important_sounds_keep_their_voices`, `instrument` tests |
| RT-10 | Streaming | Bounded-memory playback of long audio | High | Met: `audio.music_is_streamed_from_its_file_and_repeats` |
| RT-11 | Silence optimization | Idle voices consume negligible processing time | High | Met: an instrument that rests takes 6 ns a frame, and 64 of them 2% of a core (`tb_bench band`) |
| RT-12 | Deterministic offline mode | Repeated renders produce identical samples on the same build/platform | Critical | Met: two new bands render the same file |

## DSP foundation

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| DSP-01 | Sine oscillator | Correct frequency and phase | High | Met: `dsp` tests |
| DSP-02 | Sawtooth oscillator | Correct waveform and bounded aliasing | High | Met: `dsp` tests measure what folds back |
| DSP-03 | Square/pulse oscillator | Configurable duty cycle | High | Met: `dsp` tests |
| DSP-04 | Triangle oscillator | Correct waveform | High | Met: `dsp` tests |
| DSP-05 | Noise generators | Deterministic seeded output | High | Met: `dsp` tests |
| DSP-06 | ADSR envelopes | Correct attack, decay, sustain, release | High | Met: `dsp` tests check each stage to the frame |
| DSP-07 | Filters | Low-pass, high-pass, band-pass | High | Met: `dsp` tests measure the response |
| DSP-08 | Resonance | Stable behavior at supported parameter extremes | High | Met: `dsp` tests at every extreme |
| DSP-09 | LFO | Multiple waveforms and synchronization | High | Met: `dsp` tests; `tb_dsp_beat_frequency` follows a tempo |
| DSP-10 | Modulation | Parameters controllable by other signals | High | Met: `dsp` tests of frequency, phase and cutoff |
| DSP-11 | Oversampling | Optional per processor or instrument | High | Met: `tb_oversampler`, by `resampler` tests |
| DSP-12 | Resampling | Verified frequency and amplitude behavior | High | Met: `resampler` tests of frequency, level and what folds back |
| DSP-13 | Denormal handling | No pathological CPU slowdown | High | Met: `dsp` tests; what is too small to hear becomes zero |
| DSP-14 | Numerical safety | No unintended NaN/Inf propagation | High | Met: `dsp` tests |
| DSP-15 | SIMD | Optimized implementations compared against scalar reference | High | Met: `tb_dsp_dot` is held to plain C, to the bit, by a `resampler` test |
| DSP-16 | Block independence | Equivalent output across supported processing block sizes | High | Met: `dsp` tests, to the bit |

## Instruments

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| INS-01 | Custom C instrument | New implementation registers without modifying mixer | Critical | Met: `instrument` tests register one of their own |
| INS-02 | Data-driven instrument | New preset created without compiling C | Critical | Met: `instrument_preset` tests load JSON |
| INS-03 | Multiple synthesis types | Different generators coexist in one session | Critical | Met: `instrument_type` and `instrument.layers_answer_to_their_notes_and_choke_each_other` |
| INS-04 | Parameter discovery | Parameters expose names, ranges, units, defaults | Critical | Met: `tb_sound_parameter`, by `instrument_preset` tests |
| INS-05 | Polyphony | Multiple simultaneous notes | Critical | Met: `instrument` tests |
| INS-06 | Monophonic mode | Legato and retrigger behavior configurable | High | Met: `instrument.one_note_at_a_time_strikes_or_moves` |
| INS-07 | Pitch bend | Continuous pitch control | High | Met: `instrument.players_bend_and_shake_notes` |
| INS-08 | Velocity response | Velocity changes sound as configured | High | Met: `instrument.loudness_follows_velocity_expression_and_pan` |
| INS-09 | Expression | Modulation, aftertouch, articulation controls | High | Met: `instrument` tests of the wheel, expression, slides and the pedal |
| INS-10 | Preset serialization | Save/load produces equivalent behavior | Critical | Met: `instrument.every_form_of_a_preset_sounds_the_same`, to the bit |
| INS-11 | Hot reload | Preset changes without restarting application | High | Met: `instrument.a_preset_is_replaced_while_it_plays` |
| INS-12 | State preservation | Active voices follow documented reload policy | High | Met: the same test; the policy is in [synthesis](synthesis.md) |
| INS-13 | Version migration | Older preset loads through registered migration | High | Met: `instrument_preset.an_older_file_is_brought_up_to_date` |
| INS-14 | Instrument isolation | One faulty instrument cannot corrupt another's state | Critical | Met: `instrument.a_faulty_one_leaves_the_others_as_they_are` |
| INS-15 | Voice limits | Predictable behavior at polyphony limit | High | Met: `instrument.a_note_without_room_takes_the_place_of_the_least_missed` |
| INS-16 | Offline rendering | Instrument works without hardware | Critical | Met: every `instrument` test runs with no device |
| INS-17 | Realtime safety | Instrument processing satisfies callback rules | Critical | Met: `instrument.rendering_allocates_nothing`; it takes no lock |
| INS-18 | Instrument replacement | Change sound without modifying musical events | Critical | Met: `instrument.a_preset_is_replaced_while_it_plays` |

## Instrument definitions

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| DATA-01 | Text definitions | Instrument can be authored entirely as data | High | Met: `instrument_preset` tests |
| DATA-02 | Binary cooking | Text definition converts to versioned binary | High | Met: `instrument_preset.what_is_written_reads_back_the_same` |
| DATA-03 | Round-trip correctness | Cooked instrument behaves equivalently | High | Met: `instrument.every_form_of_a_preset_sounds_the_same` |
| DATA-04 | Compact storage | Instrument size recorded and budget enforced | High | Met: `catalog.every_instrument_loads_and_is_small` |
| DATA-05 | No mandatory samples | Every synthesis backend supports sample-free operation | High | Met: `instrument_type` plays every type without a recording |
| DATA-06 | Optional samples | Small samples may be used when explicitly requested | High | Met: `sampler.recordings_play_at_their_pitch_round_their_loop` |
| DATA-07 | Asset reload | Changed definition reloads safely | High | Met: `instrument.a_preset_is_replaced_while_it_plays` |
| DATA-08 | Schema migration | Older definitions migrate through registry | High | Met: `instrument_preset.an_older_file_is_brought_up_to_date` |
| DATA-09 | Diagnostics | Invalid parameter reports exact field and reason | High | Met: `instrument_preset.what_is_wrong_is_told_with_its_place` |
| DATA-10 | Standalone packaging | Instrument works from embedded or VFS assets | High | Met: the catalog is part of the library, and `tb_instrument_preset_load` takes the bytes of any file |

## Chip instruments

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| CHIP-01 | Platform-specific synthesis | Each family has its own generator model | High | Met: eight types, each a generator of its own, `tests/instruments/chip_test.c` |
| CHIP-02 | Unlimited modern polyphony | No mandatory historical channel limits | High | Met: 64 notes, `tests/instruments/chip_test.c` |
| CHIP-03 | Modern sample rates | Render at 44.1, 48, and 96 kHz | High | Met: `tests/instruments/chip_test.c` |
| CHIP-04 | Modern effects | Any chip instrument can use normal effects chains | High | Met: `tests/instruments/chip_test.c` |
| CHIP-05 | Parameter exposure | Chip-specific controls available through standard API | High | Met: every control is a parameter of its type |
| CHIP-06 | Preset portability | Definitions load on all supported platforms | High | Met: `tests/instruments/chip_test.c`; CI runs it on the three platforms |
| CHIP-07 | Determinism | Identical offline output on same build/platform | High | Met: `tests/instruments/chip_test.c` |
| CHIP-08 | Reference comparison | Compare characteristic waveforms against reference fixtures | High | Met: steps, registers, duties, loudness, FM and waves beside what is documented, `tests/instruments/chip_test.c` |
| CHIP-09 | Mixed synthesis | Chip and acoustic instruments play together | High | Met: `examples/chiptune` plays chips of five machines in one mix |
| CHIP-10 | Independent registration | Adding a chip family requires no mixer changes | High | Met: a file and a registration |

## Effects

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| FX-01 | Compressor | Threshold, ratio, attack, release, makeup gain | High | Met: `tests/effects/effect_test.c` |
| FX-02 | Reverb | Size/decay, damping, wet/dry | High | Met: `tests/effects/effect_test.c` |
| FX-03 | Phaser | Rate, depth, feedback, stages | High | Met: `tests/effects/effect_test.c` |
| FX-04 | Flanger | Rate, depth, feedback, wet/dry | High | Met: `tests/effects/effect_test.c` |
| FX-05 | Chorus | Rate, depth, voices, wet/dry | High | Met: `tests/effects/effect_test.c` |
| FX-06 | Delay | Time, feedback, filtering, wet/dry | High | Met: `tests/effects/effect_test.c` |
| FX-07 | Distortion | Drive, tone, output level | High | Met: `tests/effects/effect_test.c` |
| FX-08 | Equalizer | Frequency, gain, bandwidth | High | Met: `tests/effects/effect_test.c` |
| FX-09 | Limiter | Threshold, release | High | Met: `tests/effects/effect_test.c` |
| FX-10 | Arpeggiator | Rate, note order, gate, octave range | High | Met: `event_processor.the_arpeggiator_plays_in_each_order`, `event_processor.blocks_change_nothing_of_an_arpeggio` |

## Routing

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| ROUTE-01 | Linear chains | Multiple effects execute in defined order | High | Met: `tests/instruments/instrument_effect_test.c` |
| ROUTE-02 | Parallel paths | Signals can split and recombine | High | Met: `tests/effects/sound_graph_test.c` |
| ROUTE-03 | Auxiliary buses | Multiple instruments share effects | High | Met: `tests/effects/sound_graph_test.c` |
| ROUTE-04 | Sidechains | Processor receives independent control signal | High | Met: `tests/effects/sound_graph_test.c` |
| ROUTE-05 | Master bus | All output routes through configurable master | High | Met: every graph has the output `master`, `tests/effects/sound_graph_test.c` |
| ROUTE-06 | Bypass | Effects can be disabled without losing configuration | High | Met: bypass keeps every parameter, `tests/effects/effect_test.c` |
| ROUTE-07 | Hot replacement | Effects graph can change safely during playback | High | Met: `tests/effects/sound_graph_test.c`, and a preset's chain, `tests/instruments/instrument_effect_test.c` |
| ROUTE-08 | Cycle detection | Invalid instantaneous feedback loops rejected | High | Met: `tests/effects/sound_graph_test.c` |
| ROUTE-09 | Latency reporting | Each processor reports processing latency | High | Met: `tests/effects/effect_test.c` |
| ROUTE-10 | Tail handling | Reverb and delay tails continue after source stops | High | Met: `tests/effects/effect_test.c` |
| ROUTE-11 | Automation | Parameters change without clicks | High | Met: parameters move smoothly, and a sequence schedules them (`sequencer.a_slow_change_moves_in_steps_until_the_next`) |
| ROUTE-12 | Graph serialization | Save/load preserves routing and parameters | High | Met: `tests/effects/sound_graph_test.c` |

## Musical events and sequencing

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| SEQ-01 | Sample-accurate events | Notes begin at correct sample offsets | High | Met: `sequencer.every_event_is_at_its_frame_whatever_the_blocks` |
| SEQ-02 | Polyphony | Simultaneous notes retain independent state | High | Met: `sequencer.a_note_ends_before_the_next_of_its_key_begins`; each note has its own number, and its own bend in an instrument |
| SEQ-03 | Tempo changes | Correct timing across tempo map | High | Met: `sequencer.tempos_hold_from_where_they_are` |
| SEQ-04 | Swing | Configurable swing interpretation | High | Met: `sequencer.swing_moves_the_offbeats_and_leaves_tuplets` |
| SEQ-05 | Tuplets | Accurate rhythmic scheduling | High | Met: `sequencer.every_event_is_at_its_frame_whatever_the_blocks` plays triplets, and `sequencer.swing_moves_the_offbeats_and_leaves_tuplets` |
| SEQ-06 | Repeats | Correct performance order | High | Met: `sequencer.parts_are_played_in_their_order` |
| SEQ-07 | Looping | No unintended gaps at loop boundaries | High | Met: `sequencer.a_loop_has_no_gap_and_does_not_drift`, a thousand times round |
| SEQ-08 | Seeking | Correct note/controller state after seek | High | Met: `sequencer.a_jump_sets_everything_as_it_is_there` |
| SEQ-09 | Pause/resume | No stuck notes | High | Met: `sequencer.a_pause_lets_go_and_playing_on_takes_up_again`, `sequencer.commands_at_random_leave_nothing_sounding` |
| SEQ-10 | Instrument changes | Correct sound selection at event boundary | High | Met: `band.a_change_of_instrument_takes_the_notes_from_there_on` |
| SEQ-11 | Automation | Scheduled parameter changes | High | Met: `sequencer.a_slow_change_moves_in_steps_until_the_next` |
| SEQ-12 | Deterministic playback | Same events produce same offline result | High | Met: `sequencer.advancing_takes_no_memory_and_repeats_itself` |
| SEQ-13 | Event processors | Arpeggiators and transposers operate independently | High | Met: `event_processor.the_transposer_moves_notes_and_nothing_else`, `event_processor.types_are_registered_found_and_removed` |
| SEQ-14 | Musical time | Exact score-relative timing representation | High | Met: times are exact fractions (`sequence.keeps_what_it_is_given`) |

## MIDI

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| MIDI-01 | Virtual MIDI input | Inject messages without hardware | High | Met: `midi_port.a_virtual_keyboard_is_played_and_heard`, `midi_play` |
| MIDI-02 | Virtual MIDI output | Capture outgoing messages | High | Met: `midi_port.a_virtual_output_keeps_what_is_sent` |
| MIDI-03 | MIDI parsing | Correctly decode supported MIDI 1.0 messages | High | Met: `midi.every_message_is_written_and_read_back`, `midi.a_first_byte_need_not_be_sent_again`, `midi.any_bytes_are_taken` |
| MIDI-04 | MIDI encoding | Correctly serialize supported messages | High | Met: `midi.every_message_is_written_and_read_back` |
| MIDI-05 | Note mapping | MIDI note events drive instruments | High | Met: `midi_play.keys_sound_while_they_are_held`, `midi_map.keys_become_notes` |
| MIDI-06 | Controller mapping | CC messages control exposed parameters | High | Met: `midi_play.a_controller_turns_a_knob_of_the_instrument` |
| MIDI-07 | Pitch bend | Correct continuous pitch changes | High | Met: `midi_play.one_channel_bends_and_another_holds`, `midi_map.each_channel_bends_its_own_notes` |
| MIDI-08 | Timing | Preserve message timestamps | High | Met: `midi_port.a_virtual_keyboard_is_played_and_heard` |
| MIDI-09 | Port enumeration | Discover ports through backend interface | High | Met: `midi_port.the_ports_of_this_computer_are_listed_and_opened`, and the virtual ones |
| MIDI-10 | Port lifecycle | Open, close, reconnect | High | Met: `midi_port.a_device_that_goes_is_opened_again_when_it_is_back` |
| MIDI-11 | Device absence | No hardware required for virtual tests | High | Met: every `midi` test, which needs no device |
| MIDI-12 | Backend independence | Core MIDI tests run identically on all platforms | High | Met: the same `midi` tests run on Windows, Linux and macOS |
| MIDI-13 | Standard MIDI Files | Import/export supported event sequences | High | Met: `midi_file.a_file_becomes_a_sequence`, `midi_file.what_is_written_reads_back_the_same` |
| MIDI-14 | Round-trip correctness | Exported MIDI reimports with equivalent events | High | Met: `midi_file.what_is_written_reads_back_the_same` |

## MusicXML

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| XML-01 | Score playback | Parsed score produces musical events | High | Met: `score.notes_are_played_as_they_sound` |
| XML-02 | Multiple parts | Parts map to independently configurable instruments | High | Met: `score.a_band_is_made_for_a_score_and_plays_it`, `band` tests |
| XML-03 | Tempo | Tempo markings affect playback | High | Met: `score.tempos_and_time_signatures_are_the_scores`, `score.a_fermata_doubles_its_note` |
| XML-04 | Dynamics | Dynamic markings influence expression | High | Met: `score.a_dynamic_holds_until_the_next`, `score.a_hairpin_goes_to_what_follows_it`, `score.a_sudden_accent_is_of_its_note_alone` |
| XML-05 | Articulations | Supported articulations map to instrument controls | High | Met: `score.articulations_shorten_notes`, `score.slurred_notes_are_joined`, `score.a_guitarists_hands_are_heard`, `score.bends_bend` |
| XML-06 | Repeats | Correct playback sequence | High | Met: `score.a_repeat_is_played_out`, `musicxml_order` tests |
| XML-07 | Transposition | Correct sounding pitch | High | Met: `score.notes_are_played_as_they_sound` |
| XML-08 | Chord symbols | Structured harmony remains accessible | High | Met: `musicxml_chords` tests |
| XML-09 | Export | Musical document can be written as MusicXML | High | Met: `tb_musicxml_write()`, `tb_musicxml_write_draft()`; `musicxml_write.*`, of a score that was read and of one made from nothing |
| XML-10 | Round-trip | Supported score semantics survive export/import | High | Met: `musicxml_write.a_score_comes_back_the_same` compares everything that is read of a score, in both kinds of file; `musicxml_write.a_change_is_written` |
| XML-11 | Instrument substitution | Same score plays with different instrument catalog | High | Met: `score.a_band_is_made_for_a_score_and_plays_it` |
| XML-12 | Headless rendering | Score renders to WAV without audio device | High | Met: `tb_score_export` |

## WAV export

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| WAV-01 | 16-bit PCM | Correct RIFF/WAVE output | High | Met: read back, and by Python |
| WAV-02 | 24-bit PCM | Correct sample packing | High | Met: read back, and by Python |
| WAV-03 | 32-bit float | Correct floating-point output | High | Met: the samples a device is given |
| WAV-04 | Sample rates | Configurable output rates | High | Met: the band's rate, of any |
| WAV-05 | Channels | Mono, stereo, multichannel | High | Met: 1, 2 and 6 in tests |
| WAV-06 | Offline rendering | No audio device required | High | Met: `tb_band_export` |
| WAV-07 | Faster-than-real-time | Rendering not paced by wall clock | High | Met: as fast as the processor can |
| WAV-08 | Determinism | Identical input produces identical output | High | Met: the same file each time |
| WAV-09 | Stems | Export individual instrument/bus outputs | High | Met: a file for every output of the graph |
| WAV-10 | Tail handling | Effects tails included | High | Met: until all has died away |
| WAV-11 | Metadata | Correct format and duration information | High | Met: compared with the piece |
| WAV-12 | Large files | Correct handling or explicit format-limit errors | High | Met: refused before rendering, and by the writer |
| WAV-13 | Cancellation | Incomplete exports handled safely | High | Met: the old file stays, and nothing beside it |
| WAV-14 | Validation | Independent WAV reader verifies output | High | Met: Python reads what its own code exported |

## Sound in games

| | Benchmark | What proves it | Priority | Stands |
| --- | --- | --- | --- | --- |
| GAME-01 | One-call playback | Play a sound with minimal setup | High | Met: `audio.plays_a_file_in_one_call_and_decodes_it_once` |
| GAME-02 | Sound categories | Music, SFX, UI, dialogue | High | Met: `audio.a_category_is_a_bus_of_the_mixer_and_the_handle_is_the_mixers` |
| GAME-03 | Category volume | Independent controls | High | Met: `audio.follows_the_settings_volumes_each_update_until_told_not_to` |
| GAME-04 | 3D spatialization | Listener-relative positioning | High | Met: `spatial_audio.a_listener_that_turns_hears_the_world_turn`, `audio.a_sound_in_a_place_is_heard_from_there`; on two sides (#1026) |
| GAME-05 | Distance attenuation | Configurable attenuation curves | High | Met: `spatial_audio.every_curve_goes_from_full_to_nothing` |
| GAME-06 | Panning | Correct stereo placement | High | Met: `spatial_audio.a_sound_is_heard_on_the_side_it_is_on` |
| GAME-07 | Doppler | Optional velocity-dependent pitch | High | Met: `spatial_audio.movement_bends_the_pitch_as_in_air` |
| GAME-08 | Voice priority | Important sounds survive voice exhaustion | High | Met: `audio_mixer.important_sounds_keep_their_voices`, `audio.music_and_what_matters_outlast_a_crowd_of_sounds` |
| GAME-09 | Pause/resume | Configurable category behavior | High | Met: `audio.a_pause_holds_everything_but_the_interface`, `audio.a_pause_does_not_click` |
| GAME-10 | Scene transitions | Music can persist across scenes | High | Met: `game_sound_test`: the music goes on through a door, with its time |
| GAME-11 | Crossfading | Smooth transitions between tracks | High | Met: `audio.music_crossfades_to_the_next_track_over_seconds` |
| GAME-12 | Streaming | Long music plays without full-file loading | High | Met: `audio.music_is_streamed_from_its_file_and_repeats`, `audio.music_is_fed_on_a_worker_when_given_a_scheduler` |
| GAME-13 | Silent mode | Game audio progresses without a device | High | Met: `audio_device.without_a_device_it_runs_silent_and_says_so` |
| GAME-14 | Device loss | Recover without crashing | High | Met: `audio_device.sounds_go_on_while_the_device_is_lost` |
| GAME-15 | Settings persistence | Audio preferences survive restart | High | Met: `audio.a_players_volumes_are_kept_from_one_run_to_the_next` |
| GAME-16 | Custom mixer | Replace default routing without abandoning facade | High | Met: `audio_mixer_unit.a_bus_is_changed_by_the_unit_on_it` |

## Budgets

Measured by `tb_bench` and by tests, on the hardware we own.

| What | Target | Stands |
| --- | --- | --- |
| Internal format | 32-bit float | Met: everything between a voice and the device is float, summed in double |
| Rates | 44.1, 48 and 96 kHz; 48 kHz unless told otherwise | Met: `audio_callback.a_band_is_the_same_in_every_block_and_in_tune_at_every_rate`, `instrument_type.each_is_in_tune_at_every_rate` |
| Blocks | 64 to 2048 frames; 256 unless told otherwise | Met: the first of those, in blocks of 64 to 2048 frames: the same samples |
| Voices at once | 256 | Met: 256 of a mixer take 1% to 13% of a core (`tb_bench mixer`) |
| Instruments at once | 64 | Met: 64 of the catalog, with three notes each and their effects, take 56% of a core (`tb_bench scale_sound`) |
| Time to process a block | Below half of what the block lasts, in the worst case measured | Partial: on average every workload below takes less than a quarter; 64 whole instruments take 56%, and one block of theirs in 7,500 was late. The slowest block of the others, on a desktop that does other work, took from 17% to 84% of its time |
| Allocations and waits in the callback | None | Met: `band.rendering_allocates_nothing_and_everything_is_given_back`, `mixer` and `instrument` tests; nothing that renders takes a lock |
| A synthesized preset | Under 64 KB | Met: `catalog.every_instrument_loads_and_is_small` |
| A chip preset | Under 16 KB | Met: `catalog.every_instrument_loads_and_is_small` |
| The catalog | Under 10 MB, with no library of samples to fetch | Met: `catalog.every_instrument_loads_and_is_small` |

The workloads are 256 oscillators; 64 voices with filters and modulation; 128 chip voices; 32
modeled strings; 64 channels of three effects; 128 placed sources; 32 streams; 100,000 events; a
piece of five minutes rendered; and 1,000 presets loaded. `tb_bench scale_sound` runs them, and
gives the time, the worst block, the memory and the allocations of each: what they came to is in
[benchmarks](benchmarks.md#workloads-at-scale).

## The catalog

Each instrument has a phrase of its own, rendered by a test that checks pitch, envelope and its
articulations. Whether it sounds as it should is for a listener: `examples/listening` writes 35
phrases to WAV files, the same each time, with a page that plays them and says what to listen for.
A row is met once the author has listened and agreed.

| Instrument | What it must do | Stands |
| --- | --- | --- |
| Jazz guitar | Pluck, natural decay, a tone that follows velocity, damping, vibrato, legato, pickup and tone | Partial: `catalog.jazz_guitar_plays_a_melody_and_chords`; `examples/listening` writes its phrases to be judged, and nobody has judged them yet |
| Electric guitar, overdriven | Drive, sustain, pickup, vibrato, bends, palm muting, power chords; an amplifier and a cabinet that can be replaced | Partial: `catalog.an_overdriven_guitar_is_clean_or_dirty_by_its_amplifier`; `examples/listening` writes its phrases to be judged, and nobody has judged them yet |
| Lead guitar, distorted | More gain, sustained leads, legato, bends, vibrato, control of noise | Partial: `catalog.a_lead_guitar_sings_and_bends`; `examples/listening` writes its phrases to be judged, and nobody has judged them yet |
| Bass guitar, clean | Low end, pluck, fingers, mutes, slides, velocity, controlled decay | Partial: `catalog.a_bass_walks_with_every_note_apart`; `examples/listening` writes its phrases to be judged, and nobody has judged them yet |
| Jazz drums | Kick, snare, closed and open hi-hat, ride and its bell, crash, toms, cross-stick, brushes; choke groups | Partial: `catalog.drums_swing_together_and_a_closed_hat_chokes_an_open_one`; `examples/listening` writes its phrases to be judged, and nobody has judged them yet |
| Lead synthesizer, jazz fusion | A smooth, singing tone, bends, vibrato, legato, a moving filter, chorus and delay | Partial: `catalog.a_fusion_lead_moves_from_note_to_note_without_a_break`; `examples/listening` writes its phrases to be judged, and nobody has judged them yet |
| Commodore 64 | Pulse, saw, triangle, noise and its filter | Partial: `chip` and `catalog` tests, with presets of each; `examples/listening` writes their phrases to be judged, and nobody has judged them yet |
| Game Boy | Duty cycles, wave tables, noise | Partial: `chip` and `catalog` tests, with presets of each; `examples/listening` writes their phrases to be judged, and nobody has judged them yet |
| NES | Pulse, triangle, noise and DPCM | Partial: `chip` and `catalog` tests, with presets of each; `examples/listening` writes their phrases to be judged, and nobody has judged them yet |
| SNES | Small samples as its BRR kept them, with pitch modulation | Partial: `chip` and `catalog` tests, with presets of each; `examples/listening` writes their phrases to be judged, and nobody has judged them yet |
| Sega Genesis | Four-operator FM, and PSG voices | Partial: `chip` and `catalog` tests, with presets of each; `examples/listening` writes their phrases to be judged, and nobody has judged them yet |
| MS-DOS | The speaker, and two- and four-operator FM | Partial: `chip` and `catalog` tests, with presets of each; `examples/listening` writes their phrases to be judged, and nobody has judged them yet |

## The programs that prove it

Each uses the library as an outside project does.

| Program | What it proves | Stands |
| --- | --- | --- |
| Headless synthesizer | An instrument loaded, played and written to WAV | Met: `examples/headless_synth` |
| Chiptune composer | Chip instruments and effects together, an arrangement saved and loaded | Met: `examples/chiptune` |
| MusicXML player | A score played, rendered and written again | Met: `examples/score_player` |
| Game sound | Places in space, music, priorities, volumes, crossfades, pause, a device that goes | Met: `examples/game_sound` |
| Instrument workshop | Parameters shown and edited, notes played, presets reloaded, WAV written | Met: `examples/instrument_workshop` |
| One small synthesizer, three ways | From primitives, on the productivity layer, and with its oscillator and mixing replaced: the same music, about half the code, within 5% of the time | Met: `examples/synth_three_ways`. The three are within 0.1 dB of each other in every twentieth of a second, the second has 84 lines where the first has 171, and it costs 0.96 of its time (0.87% of a core); the third replaces the oscillator and the mix, and its test holds all three to this but the time, which the program prints |
