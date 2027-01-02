# Sequences

Music as data, and what plays it. `badger/sequence.h` holds a piece: tracks of notes and of changes,
with its tempos, time signatures, swing and repeats. `badger/sequencer.h` plays one: for each block
of sound it gives every track the events that happen in it, at their frames.
`badger/event_processor.h` changes those events on their way to an instrument.

All of it is of the primitive layer. None of it opens a device, holds an instrument or knows where a
piece came from: a program writes one in C, by hand as JSON, or from any source it reads.

```
sequence  →  sequencer  →  processors  →  instrument (badger/instrument.h)  →  rack, mixer, file
```

## Time

Every time in a piece is an exact fraction of quarter notes (`tb_fraction`), counted from the
beginning. Three triplets are a quarter, and a thousand bars of them end where they should. Only a
player turns time into seconds, by the tempos, and then into the number of a frame. It counts from
the last place it jumped to and never adds up what it has rounded, so a loop that is no whole number
of frames long stays in time however often it is played.

`tb_sequence_bar_start()` says when a bar begins, by the time signatures. They move no note.

### Swing

`tb_sequence_set_swing()` takes a pair (1 for two eighths, 1/2 for two sixteenths) and the share of it
that its first note has: 1/2 is straight, 2/3 a shuffle, and anything between is between. A note at
the half of a pair, or at halves of its halves, is moved to where the swing puts it, and so is its
end. A note at thirds or fifths is a tuplet and is played where it is written. The piece keeps what
was written: swing is set from a time on, and can be changed or taken back.

### Order

`tb_sequence_set_order()` says which parts are played, one after another: repeats, endings and jumps.
Each is played with the tempos that are written in it, and with its bends, pedals, parameters and
instruments as they are written there, whatever was played before. A note that is held across a jump
ends at the jump. One held across two parts that follow on is not cut.

Positions of a player count quarters *as performed*, repeats included.

## Changes

A change is a bend, pressure, expression, the modulation wheel, the pedal, a parameter or the
instrument. With a length, it goes from one value to another in steps of 5 ms, which instruments
smooth; the next change of the same thing ends it.

A piece names parameters (`amp.gain`) and does not know their numbers, which are an instrument's own.
What plays a track finds them and says so:

```c
const size_t index = tb_instrument_preset_find(preset, tb_sequence_parameter_name(piece, 0, 0));
tb_sequence_bind_parameter(piece, 0, 0, (uint32_t)index);
```

A track may as well play a rack (`badger/sound_graph.h`), whose parameters are moved by the same
events: that is how a mix is automated.

## Playing

A player has a thread that advances it and one that controls it. `tb_sequencer_play()`, `pause`,
`seek`, `loop`, `end_loop`, `set_speed` and `tb_sequencer_replace()` return at once and are obeyed at
the next step. Advancing allocates nothing and waits for nothing, so it may be an audio callback's.

`tb_sequencer_advance()` may go on by fewer frames than it was asked for: a step ends where the tempo
changes and where the player jumps, so that musical time is one straight line through it. Ask again
for the rest, as the example in the header does.

**Nothing hangs, and nothing is missing.** Wherever a player leaves a place, it lets go of its notes
and lifts the pedal. Wherever it arrives, by a jump, a loop or after a pause, it gives in this order
the instrument that plays there, a reset of bends and pedals, every change as it is there, and the
notes that are held there, which begin again.

A change of instrument is an event, `TB_MUSIC_INSTRUMENT`, and the caller has the instruments: from
that frame on, notes are for the one it numbers. Send a note's end to all of a track's instruments;
those that never had the note do nothing at it.

## Processors

A processor is to events what an effect is to sound. Types are in a registry, with parameters that
are described as an instrument's are; a program registers its own. The engine has two:

| Type | What it does | Parameters |
| --- | --- | --- |
| `arpeggiator` | Plays the notes that are held one after another | `rate` (notes in a quarter), `order` (up, down, up_down, played, random), `gate`, `octaves` |
| `transposer` | Moves notes up or down | `semitones`, `cents`, and the `lowest` and `highest` notes that it moves |

The arpeggiator keeps to the beat of the clock it is given while that runs
(`tb_sequencer_clock()`). With a clock that does not run, as when someone just plays a keyboard, the
first key is the beat.

A processor always has room to end a note that it began. In a block with too much in it, it is notes
that do not begin, and `tb_event_processor_dropped()` counts them.

## The file

```json
{
  "format": "badger-sequence",
  "version": 1,
  "tempos": [{"at": 0, "quarters_per_minute": 96}],
  "meters": [{"at": 0, "beats": 4, "unit": 4}],
  "swings": [{"at": 0, "pair": 1, "share": "2/3"}],
  "order": [{"from": 0, "to": 16}, {"from": 0, "to": 12}, {"from": 16, "to": 20}],
  "end": 20,
  "tracks": [
    {
      "name": "bass",
      "notes": [
        {"at": 0, "length": "3/2", "note": 40, "velocity": 0.8},
        {"at": "3/2", "length": "1/2", "note": 43, "velocity": 0.6, "articulation": "mute"}
      ],
      "changes": [
        {"at": 0, "kind": "instrument", "instrument": 1},
        {"at": 4, "length": 4, "kind": "parameter", "parameter": "amp.gain", "from": 0, "value": 6}
      ]
    }
  ]
}
```

A time is a whole number of quarters or a fraction as a text. Only `format` and `version` are
required. A file with anything wrong in it is refused whole, with the line, the column and what was
expected. What `tb_sequence_save()` writes reads back the same.

## What it costs

`tb_bench sequence` makes 100,000 events of 16 tracks ready and plays them in blocks of 256 frames.
On the reference desktop an event takes about 130 ns to make ready, off the thread that plays, and
about 18 ns to play.
