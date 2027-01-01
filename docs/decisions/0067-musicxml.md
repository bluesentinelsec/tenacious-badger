# 0067: MusicXML

**Date:** 2027-01-01

## Decision

The runtime reads MusicXML, in two layers: a document that loses nothing, and over it the
operations a sight-reading or a notation program needs. The author gave the benchmarks it is held
to, in five milestones ([#999](https://github.com/bluesentinelsec/tenacious-badger/issues/999)).

- **MusicXML 4.0 is the baseline**, and stays it until the author says otherwise.
- **Musical time is exact.** Durations and offsets are fractions. Seconds are made from them for
  playback only.
- **Written pitch, sounding pitch and the accidental shown are three things.**
- **Invalid and unsupported are two results.** A construct that is right and not supported yet is
  never called invalid.
- **Presentation never stops a parse.** What a score says of fonts, colors and positions is checked
  and, where nothing uses it, left alone.
- **The written score and the order it is played in are both kept.** The order is worked out when it
  is asked for, so that a repeat that makes no sense never stops a score from being read.
- **A repeat without a start goes back to the end of the one before it**, or to the beginning, as
  players read it. Words such as `D.C. al Fine` are drawn and never guessed at: a jump is what the
  file marks as one.
- **A chord symbol is given as its parts and its tones.** No program needs to read `G7(b9)`.
- **A tie or a slur without its other end is kept, and is no error.** Repeats and endings make them
  in right scores. The note says so, and a program may ask for more.
- **Parts have the same measures.** A score whose parts differ in how many they have is
  unsupported: nothing says which of them belong together.
- **It neither draws nor plays.** Notation and sound stand on it.
- **The schema is the W3C's, as tables.** A tool writes them from the official schema, so that no
  rule is copied by hand. The schema itself is not in the repository.

## Reason

A program that trains sight reading, and later one that edits notation, need scores from other
programs. A strict reader says what is wrong with a file where a lenient one shows wrong music.

## What it rules out

- Floating point as the time of a note.
- Guessing at a file that breaks the schema.
- A rule about the format written by hand where the schema has it.
