Tenacious Badger 0.14.1 makes programs start on older Linux distributions. It is a development
release: any interface may still change before 1.0.0. Nothing in it breaks what was written for
0.14.0.

- **Programs start on older Linux distributions.** `badger`, its library and what
  `badger package` makes needed the glibc of the machine they were built on, 2.43 on GitHub's.
  They need 2.34, which Ubuntu 22.04, Debian 12 and Red Hat 9 have. A program that calls a newer
  function of the C library still needs more, as one in C++ that calls `strtol` or `sscanf` needs
  2.38, and a package's `README.txt` says which its program does
  ([what a package holds](projects.md)).

A project whose `engine` is `latest` takes this with `badger upgrade`, and its next package has it.
Its workflows install the `badger` that `BADGER_VERSION` names, in
`.github/actions/badger/action.yml`: raise it to `0.14.1` there.

**Since 0.14.1**

- **XML is read.** `badger/xml.h` has a reader that reports markup as it parses, and a document in
  an arena, in UTF-8 or UTF-16, strict and safe with files nobody vouches for
  ([serialization](serialization.md#xml)).
- **XML is written**, by elements or from a document that was read: escaped, checked, compact or
  indented ([serialization](serialization.md#writing-xml)).
- **MusicXML is read, strictly.** `badger/musicxml.h` reads the parts, the instruments, the
  measures, the metadata and the notes of a `.musicxml` or `.mxl` file: in exact time, with the
  pitch that is written and the one that sounds, the keys, time signatures and clefs that hold, the
  ties, slurs and tuplets that join them, the signs and the lyrics at them, dynamics and hairpins,
  groups of parts, chord symbols by root, kind, degrees, bass and tones, repeats, endings, jumps,
  tempo and swing, the order the score is played in, and what sounds when, in seconds. It holds the
  score to the schema of MusicXML 4.0 and says what is wrong, where, and what was expected
  ([music](music.md)).
- **Sound is made, and not only played.** `badger/dsp.h` has oscillators, noise, envelopes, filters,
  delay lines and slow movements, for a program's own instruments and effects, with no device
  ([synthesis](synthesis.md)).
- **Instruments are data.** `badger/instrument.h` plays presets written in JSON, of kinds of synthesis
  that a program adds to with one registration: voices, layers, bends, glides, vibrato, the pedal,
  parameters that move, and a preset replaced while it plays. The first kind is a subtractive
  synthesizer. `badger/music_event.h` is how anything plays them.
- **Fifteen effects.** `badger/sound_effect.h` has a compressor, limiter, gate, equalizer, filter,
  distortion, guitar amplifier, cabinet, bit crusher, delay, reverb, chorus, flanger, phaser and
  tremolo, each with parameters that are described, and a registry for a program's own. A preset may
  have a chain of them, so that an instrument carries its amplifier, its speaker and its room.
- **Music is data.** `badger/sequence.h` holds a piece in exact time: notes, bends, pedals,
  parameters, changes of instrument, tempos, time signatures, swing and repeats, in C or as JSON.
  `badger/sequencer.h` plays it: every event at its frame, loops with no gap, and pauses and jumps
  that leave nothing sounding and arrive with everything as it is there. `badger/event_processor.h`
  has an arpeggiator and a transposer, and a registry for a program's own
  ([sequences](sequences.md)).
- **MIDI plays instruments.** A keyboard, a controller or a guitar with a channel for each string is
  opened on Windows, Linux and macOS, and opened again when it is plugged back in. Its messages
  become notes, bends and turns of any knob. Virtual ports do the same with no device, and Standard
  MIDI Files are read and written as sequences ([MIDI](midi.md)).
- **A band plays a piece.** `badger/band.h` puts instruments, a sequence, live notes, MIDI keyboards
  and a mix together in a few calls, and `tb_audio_play_unit` plays it, or any sound that a program
  makes itself, with nothing queued in between ([bands](bands.md)).
- **A key may be answered between frames.** A program that sets `prompt_events` has its window's
  events as they come, and not only as a frame begins: what a key plays is then heard without
  waiting for a frame ([applications](applications.md)).
- **MusicXML is written.** `badger/musicxml_write.h` writes a score that was read back as it was, and
  a draft, which is a score as arrays that a program fills in or changes, as `.musicxml` or `.mxl`.
  What it writes is checked against the schema first ([music](music.md#writing-a-score)).
- **Music is rendered to WAV files.** `tb_band_export` writes what a device would be given, faster
  than it plays, with the tails of its effects and, where asked, a file for each part;
  `tb_score_export` does it for a score in one call. `tb_wav_writer` writes any sound a block at a
  time ([bands](bands.md#to-a-file)).
- **The sound engine is measured at scale.** `tb_bench --scale scale_sound` renders what a full game
  or a large piece asks for, and says what each costs and whether a block would have been late
  ([benchmarks](benchmarks.md#workloads-at-scale)).
- **A game whose sound device is unplugged goes on.** While there is no device to play on, its
  sounds end when they would have. They kept their voices before, and were all heard at once when a
  device came back ([audio](audio.md)).
- **The instruments can be judged by ear.** `examples/listening` writes phrases for each to WAV files
  and a page that plays them. `python tools/sound_tour.py` runs every program of sound in turn. The
  piano and the acoustic guitar of the catalog are quieter, so that full chords are not cut off.
- **Programs to begin from.** `examples/headless_synth`, `chiptune` and `score_player` make music from
  an instrument's file, from code and from a score, `game_sound` is a game's use of sound,
  `instrument_workshop` is where instruments are made, and `synth_three_ways` is one synthesizer
  from primitives, on a band, and on a band with parts of its own ([examples](examples.md)).
- **A score is played by instruments.** `badger/score.h` performs a MusicXML score: dynamics,
  hairpins, articulations, slurs, bends, ornaments, tremolos, grace notes, fermatas and the pedal,
  by the instruments that it asks for or by others ([music](music.md#a-score-played-by-instruments)).
- **Sounds have places.** `tb_audio_play_at`, `tb_audio_move` and `tb_audio_set_listener` keep a
  sound where its source is, by distance, side and movement; `badger/spatial_audio.h` does the
  arithmetic for any mixer ([audio](audio.md)).
- **The mixer takes a program's own code**, as a voice that makes sound or on a bus that it changes
  (`tb_mixer_unit`), begins voices at an exact frame, and keeps the voices that matter when there
  are more sounds than voices (`priority`).
- **Pauses, volumes and pans no longer click**, and streamed music at another rate than the device's
  keeps its high tones. A steady voice costs a small part of what it did.
- **What to write instead:** a `tb_mixer_play_desc` made by hand needs
  `.place = TB_MIXER_PLACE_INIT`, as `TB_MIXER_PLAY_INIT` has it: without one it is refused. A program
  that relies on the facade's changes being at once sets `tb_audio_options::no_smoothing`.
- **Sound comes sooner on Windows when it is asked to.** `tb_audio_device_desc::period_frames` halves
  what is queued, and takes the shorter periods of drivers that have them
  ([audio](audio.md)).
- **A catalog of instruments.** `badger/instrument_catalog.h` has guitars, a bass, a piano, drums,
  synthesizers and the instruments of old machines, 38 in all, as part of the library.
- **Strings, drums and cymbals.** Instruments may be of the types `plucked`, a physical model of a
  guitar's or a bass's string, `drum`, `cymbal`, and `sampler` for small recordings.
- **The sound chips of old machines.** Instruments may be of the types `c64`, `gameboy`, `nes`,
  `snes`, `genesis`, `psg`, `opl` and `pc_speaker`, with no limit of notes and through any effects.
- **Routing.** `badger/sound_graph.h` is a mixer as data: inputs, buses, effects and outputs,
  connected with levels, side chains and delayed loops, and saved as JSON. Paths that part arrive
  together, more outputs are stems, and a graph is replaced while it sounds.
- **A sound at another rate keeps its tones.** `tb_sound_resample`, and with it every clip a mixer
  plays, goes through a filter, where it drew lines between samples and let tones fold back.
  `badger/resampler.h` has it for a program's own signals, and oversampling too.
- **Exact fractions.** `badger/fraction.h` holds thirds and sevenths without drift, and tells of
  overflow where it cannot.
- **A ZIP archive that runs out of memory says so.** `tb_zip_open` and `tb_zip_open_entry` return
  `TB_ZIP_NO_MEMORY`, `tb_stream_open_range` and `tb_inflate_open_stream` return
  `TB_STREAM_NO_MEMORY`, and a file of a mounted archive is `TB_VFS_NO_MEMORY`, where each ended the
  process. `tb_table_try_create`, `tb_inflater_try_create` and `tb_stream_try_open_memory` are new.
  `tb_package_open_entry` returns a `tb_package_result`, where it returned nothing: check it before
  reading the stream. `tb_package_open`, `tb_chacha20_open_stream` and the functions that mount a
  package or a ZIP archive report it too.
- **An archive of many directories is read right.** A directory's name could be copied from memory
  already given back, as the reader made room for it.

What was new in 0.14.0 is in
[its own notes](https://github.com/bluesentinelsec/tenacious-badger/releases/tag/v0.14.0).
