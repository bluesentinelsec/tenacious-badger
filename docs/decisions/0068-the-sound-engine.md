# 0068: The sound engine

**Date:** 2027-01-01

## Decision

The runtime makes sound as well as playing it: instruments, effects, a sequencer, MIDI and
rendering to a file, in C17 and with no dependency. The author gave the benchmarks it is held to
([the scorecard](../sound-benchmarks.md),
[#1025](https://github.com/bluesentinelsec/tenacious-badger/issues/1025)).

- **It needs no device.** The mixer, the instruments, the effects and the sequencer work with no
  audio hardware.
- **An instrument is a registered generator.** Synthesis, physical modeling and small samples stand
  behind one interface, and a program adds its own without a change to the engine.
- **An instrument is data first.** It is written as JSON, checked and migrated by the data model,
  and cooked to a compact binary form that sounds the same. No large library of samples is needed.
- **Effects are a graph.** The primitive layer routes freely; the productivity layer offers a chain
  and a mixer's channels. A loop in the graph goes through a delay or is refused.
- **Musical events are the common language.** MusicXML, MIDI and programs speak to instruments in
  them. Events know neither format.
- **Processors of events and of sound are two things.** An arpeggiator changes notes before they
  sound; a reverb changes sound. They have interfaces of their own.
- **Live and offline are one engine.** What is written to a WAV file goes through the code that is
  heard.
- **Every parameter can be automated**, unless it says it cannot.
- **Musical time is exact** until it becomes the number of a frame.
- **Chip instruments have a chip's character without its limits** on voices, rates or effects. They
  do not emulate hardware cycle by cycle, and say where they differ from it.
- **Each instrument is made the way that suits it.** Realism is not one method for all of them.
- **MIDI 1.0 comes first, on virtual ports.** MIDI 2.0 is later.
- **Scores are written from scores.** MusicXML is never guessed from sound.

## Reason

Games, multimedia programs and composition tools need the same thing: notes that start when they
should, on instruments a developer can add to. The test of the design is not the instruments it
ships with. It is whether a developer makes the next one without touching the engine.

## What it rules out

- An instrument, an effect or a sequencer that needs a device, a scene, Ruby or the studio.
- A second, simpler synthesizer for writing files.
- Large sample libraries as a requirement.
- A feedback loop with no delay in it.
