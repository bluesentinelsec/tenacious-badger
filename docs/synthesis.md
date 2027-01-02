# Synthesis

How a program makes sound, instead of playing what was recorded. The engine is being built in the
order of decision [0068](decisions/0068-the-sound-engine.md), and
[the scorecard](sound-benchmarks.md) says how far it is. Playing files is in [audio](audio.md).

Nothing on this page opens a device. A program that makes a sound into an array needs no window, no
mixer and no score.

## Signal processing

[`badger/dsp.h`](../include/badger/dsp.h) is the primitive layer: small structures its caller
keeps, and functions that move them on and write a block of samples.

| Part | What it makes | Calls |
| --- | --- | --- |
| Oscillator | A sine, triangle, sawtooth or square, with a duty cycle; its frequency or its phase moved by another signal, which is vibrato and FM | `tb_oscillator_render` |
| Noise | White or pink, the same for the same seed | `tb_noise_start`, `tb_noise_render` |
| Envelope | Delay, attack, hold, decay, sustain and release, straight or bent | `tb_envelope_start`, `tb_envelope_release`, `tb_envelope_render` |
| Ramp | A value that moves to another without a click | `tb_ramp_to`, `tb_ramp_render`, `tb_ramp_apply` |
| Low-frequency oscillator | A slow movement, begun where a note or a bar begins | `tb_lfo_start`, `tb_lfo_render` |
| Filter | Low, high and band pass, notch, all pass, peak and shelves, its frequency moved by another signal | `tb_filter_render` |
| Delay line | The last samples of a signal, read between frames | `tb_delay_line_write`, `tb_delay_line_read_between` |
| Buffers | Mixed, scaled, multiplied, measured and cleaned | `tb_dsp_mix` and its kin |

What holds for all of them:

- **The size of a block changes nothing.** The same frames come out, to the bit, in blocks of any
  sizes, so a device's buffer never changes what is heard.
- **A frequency is a parameter and a signal.** An array of factors, one a frame, is vibrato, a bend
  or an envelope of a filter. Mix envelopes and slow oscillators into it with the buffer functions.
- **Nothing runs away.** A parameter out of range is taken as the nearest in it, and a sample that
  is no number is silence. A filter keeps none of it.
- **Waves are rounded.** A sawtooth or a square drawn sample by sample holds tones that are not its
  own. These round each step over four samples. At 48 kHz, what is left below 10 kHz is at least
  74 dB under a wave of up to 4.4 kHz.

## Rates

[`badger/resampler.h`](../include/badger/resampler.h) changes how fast a signal is read.

- **A resampler** finds what a signal is between its samples. `tb_resampler_render` reads one at any
  speed, which is how a sampler plays a note other than the one recorded, and takes out what the
  speed cannot hold. It is a table that any number of voices share. `tb_sound_resample` does it to a
  whole sound.
- **An oversampler** takes a signal to 2, 4 or 8 times its rate and back. A distortion makes new
  tones, and those above half the rate would be heard as others: made at a higher rate, they are
  filtered out instead. It makes the signal late by a whole number of frames, which
  `tb_oversampler_latency` tells.

| Quality | Samples about a place | A 440 Hz tone is off by | For |
| --- | --- | --- | --- |
| Fast | 16 | less than 0.4% | many voices at once |
| Good | 32 | less than 0.03% | music and instruments |
| Best | 64 | less than 0.01% | files |

## Instruments

[`badger/instrument.h`](../include/badger/instrument.h) plays notes. Three things are kept apart:

| | What it is | Who makes it |
| --- | --- | --- |
| Type | A way of making a note's sound: a table of functions and one of parameters | The engine, or a program in C: one file and one registration |
| Preset | An instrument as data: layers, each of a type with its parameters set | Anyone, in JSON or in code |
| Instrument | A preset being played: voices, bends, glides, vibrato, the pedal, gains | `tb_instrument_create` |

[`badger/music_event.h`](../include/badger/music_event.h) is what an instrument is told: notes,
bends, pressure, the wheel, the pedal and parameters that move, each at a frame. Whatever writes
them, a sequencer, a keyboard or a game, no instrument knows.

### The engine's types

| Type | What it is |
| --- | --- |
| `subtractive` | Two oscillators, one of them up to seven out of tune with each other, a square an octave below, noise, drive, a filter with an envelope and a slow oscillator |
| `plucked` | A string as a physical model: what plucks it and where, how it loses its tones, a pickup or a hollow body |
| `drum` | A skin whose note falls, with noise for a snare's wires, a stick or a brush |
| `cymbal` | A plate of metal, as up to 64 tones that ring, and the wash that swells after a strike |
| `sampler` | Small recordings that a layer carries, each for some notes, with loops |
| `c64` | The Commodore 64: triangle, sawtooth, a pulse whose width moves, noise; a second oscillator that syncs or rings; a filter |
| `gameboy` | The Game Boy: four pulses, waves of 32 steps, noise of two lengths |
| `nes` | The Nintendo Entertainment System: four pulses, a triangle of 32 steps, noise of two lengths, recordings told as steps |
| `snes` | The Super Nintendo: a small recording in blocks of 4 bits a sample, read by a soft curve |
| `genesis` | The Sega Genesis's FM: four operators in eight arrangements |
| `psg` | The Genesis's and the Master System's squares and noise |
| `opl` | MS-DOS sound cards' FM: two or four operators of eight waves |
| `pc_speaker` | The speaker of early PCs |

A program lists them, with the name, unit, range and normal value of every parameter, through
`tb_instrument_types_at`.

#### Strings, drums and metal

`plucked` is a wave that runs along a string and back, and loses a little on each turn.

- **Where it is plucked and heard is in its tone.** `pick_position` and `pickup_position` take away the
  tones that have a node there, as on a guitar.
- **A harder note is brighter**, by `hardness_velocity`, because what plucks it is on it for less time.
- **How a note is played is an articulation of its event.** `TB_ARTICULATION_MUTE` lays a palm on the
  string, `TB_ARTICULATION_GHOST` stops it at once, and `TB_ARTICULATION_HARMONIC` touches it in the
  middle. Legato, slides, bends and vibrato move the length of the string that sounds.
- **`feedback`** keeps a note sounding as a loud amplifier does, at a level that it cannot pass.
- **It is in tune to 2 cents** from a bass's low B to a guitar's last fret, at 44.1, 48 and 96 kHz,
  however stiff or dull it is.

A layer of any type sounds to its end, though its note is let go, when its `one_shot` is on: for a
drum that is made of another type. A `drum` always does. A `cymbal` does too, unless its `release` says that
a hand or a foot closes it. Its tones are where its `character` puts them, so that every strike is of
one cymbal, and no two strikes are the same.

A `sampler` plays what its layer carries, and a small wave of the engine's own when it carries nothing.
Keep a recording for about every octave: one that is read more than twice as fast as it was recorded
folds its highs back.

#### The chips

These make sound as the chips did: each from its own steps, shift registers, operators or blocks, which
the tests hold to what is documented of them. They are not emulators, and none has the limits of its
machine: a chip plays up to 64 notes at once, at any rate, with bends, and through any effects. What
each does unlike its machine is written at the top of its source.

- **A step of a wave folds nothing back.** What falls between two frames is drawn with the tones that
  the rate has room for.
- **Fast chords** are `arpeggio_1`, `arpeggio_2` and `arpeggio_rate`, and lasers and drums are `slide`
  and `slide_time`, as those machines' programs made them.
- **`authentic_pitch`** has a chip that divides a clock as far out of tune as it was. It is off unless
  asked for.
- **FM is set by operator**: `level_1` is how loud the first is, or how far it pushes others. Times to
  fall are for the whole range of 96 dB.
- **`snes`, and `delta` of `nes`, play samples** that the layer carries, and a small wave of the
  engine's own when it carries none.

### The catalog

The engine comes with instruments to begin with, as presets in
[`resources/instruments`](../resources/instruments) that are part of the library.
`tb_instrument_catalog_load(types, "jazz-guitar", NULL, &preset)` makes one
([`badger/instrument_catalog.h`](../include/badger/instrument_catalog.h)), and a program that never
calls it carries none of them.

| Family | Instruments |
| --- | --- |
| `guitars` | `jazz-guitar`, `clean-guitar`, `acoustic-guitar`, `overdriven-guitar`, `lead-guitar`, `bass-guitar` |
| `keys` | `piano`, `electric-piano` |
| `synths` | `fusion-lead`, `warm-pad`, `synth-bass` |
| `drums` | `jazz-drums` |
| `chips` | Leads, basses, drums and more of the `c64-`, `gameboy-`, `nes-`, `snes-`, `genesis-` and `opl-` kinds, and `pc-speaker` |

- **Drums are where General MIDI has them**: the kick is 36, the snare 38, hi-hats 42, 44 and 46, toms
  41 to 50, the crash 49 and the ride 51, with its bell at 53. `jazz-drums` also has a cross-stick at
  37 and brushes at 39 and 40. `snes-drums` has no toms, no crash and no ride.
- **Guitars have an amplifier by name.** `amp.gain` takes `overdriven-guitar` from clean to heavy, and
  `tb_instrument_preset_replace_effect` puts another in its place.
- **Nothing in it was recorded.** The few presets that carry small recordings have them from
  `tools/make_sampled_presets.py`, which works each out.
- **To add one, add its file** to a family's directory. Nothing else names it.

### A preset

```json
{
  "format": "badger-instrument",
  "version": 1,
  "name": "Warm lead",
  "parameters": {"volume": -8, "mode": "legato", "glide": 0.06},
  "layers": [
    {
      "type": "subtractive",
      "type_version": 1,
      "parameters": {"wave_1": "sawtooth", "unison": 3, "cutoff": 1400, "attack": 0.03}
    }
  ]
}
```

- **What is left out is as it is unless set.** What is misspelled, out of range or of another kind is
  refused, with its line, its place (`layers[0].parameters.cutoff`) and what was expected.
- **A layer has notes, velocities and a name of its own**, so a drum kit is one preset:
  `"notes": [42, 42]`, `"fixed_note": 90`, and `"choke": 1` for a hi-hat that closes another. Its
  parameters are then found by `closed.decay`.
- **A layer may carry small samples** (`"samples"`, 16 bits in Base64), for a type that plays them.
  None of them needs any.
- **An older file is brought up to date** by its type's `migrate`, a version at a time. A newer one
  is refused.
- **Cooked, it is a few hundred bytes.** `tb_instrument_preset_cook` writes the compact form, which
  `tb_instrument_preset_load` reads as it does JSON, and which sounds the same to the bit.
  A compact file is for the version of the type it was cooked with: it is cooked again from its JSON.

#### Its effects

What the layers sound may go through up to 16 effects, one after another, which are part of the
preset: a guitar is its strings, its amplifier and its speaker.

```json
"effects": [
  { "name": "amp", "type": "amplifier", "parameters": { "gain": 0.8, "stages": 3 } },
  { "type": "cabinet" },
  { "name": "echo", "type": "delay", "parameters": { "bypass": true } }
]
```

An effect without a name has its type's. Its parameters are found and moved as a layer's are
(`amp.gain`), and `bypass` is one that each has. Expression is before the effects, as a guitar's own
volume is before its amplifier, and the instrument's volume and pan are after them.
`tb_instrument_preset_replace_effect` puts another amplifier before the same speaker.
`tb_instrument_latency` says how late the effects make an instrument, and its status says when
nothing sounds any more, echoes included.

### What an instrument promises

- **Blocks change nothing.** An event takes effect at its frame, and the same events give the same
  samples in blocks of any sizes.
- **It renders in real time.** Rendering allocates nothing, takes no lock and reads no file. Another
  thread sends it events and moves its parameters, through a queue of 256.
- **A full instrument is predictable.** When every voice sounds, the quietest note that was let go is
  cut short, and if none was, the oldest. What is cut short fades in 5 ms.
- **One note at a time, if it is asked for.** `mono` strikes each note, and the key still held under
  one that is let go. `legato` moves the note that sounds. A note may ask for either by itself, with
  its articulation.
- **A preset is replaced while it plays.** With the same layers and voices, the notes that sound go
  on and take the new parameters. Otherwise they ring out as they were, and new notes are the new
  preset's.
- **A fault stays in its voice.** What a type writes that is no number, or is far too loud, is ended
  and counted in the status.

### A type of a program's own

```c
static const tb_instrument_type organ = {
    .name = "organ", .label = "Organ", .version = 1,
    .parameters = drawbars, .parameter_count = 9,
    .voice_size = sizeof(organ_voice),
    .start = organ_start, .release = organ_release, .render = organ_render,
};
tb_instrument_types_add(types, &organ);
```

`render` is told the pitch of every frame, with bends, glide and vibrato in it, and writes at most 32
frames. What it works out less often than every frame it works out when `since_tick` is 0, so that
blocks still change nothing.

## Effects

[`badger/sound_effect.h`](../include/badger/sound_effect.h) changes stereo sound. As with
instruments, a **type** is a table of functions and one of parameters, in a registry that a program
adds to, and an **effect** is one of a type at work.

```c
tb_effect *room = NULL;
tb_effect_create(tb_effect_type_reverb(), 48000.0f, NULL, NULL, &room);
tb_effect_set(room, tb_effect_find(room, "decay"), 2.5f);
tb_effect_process(room, left, right, NULL, NULL, frames);
```

| Type | What it does |
| --- | --- |
| `compressor` | Turns down what is loud: threshold, ratio, knee, attack, release, makeup, mix; it may listen to a key |
| `limiter` | Lets nothing above its threshold; it looks 1.5 ms ahead, and is that late |
| `gate` | Silences what is soft; it may listen to a key |
| `equalizer` | A low and a high shelf, two bands with their width, and two cuts |
| `filter` | One filter that stands, sweeps, or opens as the player plays harder |
| `distortion` | Five shapes, with drive, tone and level, at up to 8 times the rate |
| `amplifier` | A guitar amplifier: one to four valves, tone controls, and a power stage that gives way |
| `cabinet` | The speaker and its box, which an amplifier needs after it |
| `crusher` | Fewer bits and fewer samples |
| `delay` | Echoes, filtered as they repeat, in place or from side to side |
| `reverb` | A room: size, decay, damping, predelay, motion, width, mix |
| `chorus`, `flanger`, `phaser`, `tremolo` | What a slow oscillator moves |

What holds for all of them:

- **The size of a block changes nothing**, and a parameter that is set moves there smoothly.
- **Latency is reported** (`tb_effect_latency`), and an effect that is bypassed is as late as one
  that is not, so that nothing beside it is put out of step.
- **A tail is reported** (`tb_effect_tail`). Once it has ended and nothing enters, an effect rests,
  and costs next to nothing.
- **Nothing runs away**, at any setting and any rate. What is no number becomes silence.
- **Processing allocates nothing and waits for nothing.**

What bends a wave makes new tones, and those above half the rate would fold back as tones that
belong to nothing. `distortion` and `amplifier` work at 4 times the rate unless `quality` says
otherwise; at 1 they fold, cost least and are not late.

None of these is a model of one machine. The amplifier is a guitar amplifier's parts in their order,
and the cabinet is a speaker's shape made with six filters, not a recording of one.

## Routing

[`badger/sound_graph.h`](../include/badger/sound_graph.h) says where each sound goes. A **graph** is
a mixer as data: inputs, effects, buses and outputs, and the connections between them. A **rack** is
a graph at work.

```c
static const char *const strip[] = {"equalizer", "compressor"};
tb_sound_graph *graph = tb_sound_graph_create(NULL);
tb_sound_graph_add_channel(graph, types, "lead", strip, 2, "master");
tb_sound_graph_add_effect(graph, types, "reverb", "room");
tb_sound_graph_send(graph, "lead", "room", -12.0f);
tb_sound_graph_send(graph, "room", "master", 0.0f);

tb_sound_rack *rack = NULL;
tb_sound_rack_create(graph, 48000.0f, NULL, &rack);
tb_sound_rack_process(rack, NULL, 0, inputs, 1, outputs, 1, frames);
```

| To have | Do |
| --- | --- |
| A chain | Connect one effect to the next |
| A parallel path | Connect one node to two, and both to a third |
| An effect that several share | Connect each of them to it, by as much as it sends |
| A side chain | Connect with `key` |
| A stem | Add an output, and connect to it too |
| An echo that passes through effects | Connect back with `delay` |

`tb_sound_graph_add` and `tb_sound_graph_connect` are the primitives.
`tb_sound_graph_add_channel` is the productivity layer: a mixer's channel in one call, made of them.

Parameters are found by name: `"lead.level"`, `"room.decay"`, and `"lead>room.level"` for how much
goes that way. `tb_sound_rack_set` moves one while the rack works, and an event moves one at its
frame.

As a file, a graph is:

```json
{
  "format": "badger-sound-graph",
  "version": 1,
  "nodes": [
    {"name": "master", "kind": "output"},
    {"name": "lead", "kind": "input", "parameters": {"pan": -0.25}},
    {"name": "room", "kind": "effect", "type": "reverb", "parameters": {"decay": 2.5, "mix": 1}}
  ],
  "connections": [
    {"from": "lead", "to": "master"},
    {"from": "lead", "to": "room", "level": -12},
    {"from": "room", "to": "master"}
  ]
}
```

What a rack promises:

- **A loop without a delay is refused** when it is connected or read, with its place in the file. One
  with a delay is held to 12 dB above full scale, so that it cannot run away.
- **What parts arrives together.** An effect that is late has whatever runs beside it wait, and every
  output is as late as the latest, which `tb_sound_rack_latency` tells.
- **A graph is replaced while it sounds.** What comes in moves to the new one within 5 ms, and what
  rings in the old one rings out.
- **The size of a block changes nothing**, and what is silent costs next to nothing.
- **Processing allocates nothing and waits for nothing.**

A shared reverb or delay has its `mix` at 1, since the sound itself has a way of its own.
