# MIDI

MIDI 1.0: keyboards and controllers that play instruments, messages sent to synthesizers, and files.
Musical events (`badger/music_event.h`) know nothing of it. MIDI is one of the things they come from.

```
port (badger/midi_port.h)  →  message (badger/midi.h)  →  map (badger/midi_map.h)  →  instrument
file (badger/midi_file.h)  →  sequence (badger/sequence.h)
```

All of it is of the primitive layer, and each part is used alone.

## Messages

A `tb_midi_message` is a value: what it says, to which channel, which key or controller, how much,
and when it came. A `tb_midi_parser` makes messages of bytes, whatever those are. It knows first
bytes that are not sent again, messages that keep time and come between the bytes of others, and a
maker's own messages up to 256 bytes. What is cut short or means nothing is left out.
`tb_midi_encode()` writes a message as bytes.

## Playing an instrument

A `tb_midi_map` makes musical events of messages. Keys become notes. The pitch wheel, the modulation
wheel, volume, expression, the pedal and pressure become the events of those names, and a program
becomes a change of instrument, for a program to follow or not. Any controller can turn a knob
instead:

```c
const size_t cutoff = tb_instrument_preset_find(preset, "cutoff");
tb_midi_map_bind(map, 74, (uint32_t)cutoff, 200.0f, 8000.0f);
```

**A guitar** that sends each string on a channel of its own works as it is. A map hears every channel
unless it is told one, and gives each channel's bends to the notes of that channel alone. A note that
begins on a string that is bent already begins at the pitch it is bent to. How far the wheel goes is
2 semitones, unless the program says otherwise or the device does, as registered parameter 0.

## Ports

`tb_midi_system_open()` opens the ports of the computer: through winmm on Windows, ALSA's sequencer on
Linux and Core MIDI on macOS, each loaded as the program runs. A computer with no device has a system
with no ports. One with no MIDI at all says so with `TB_MIDI_UNAVAILABLE` and why. Windows starts its
MIDI service when it is first asked for ports, which may take seconds, so that is for when a program
starts.

Messages wait in a queue, which the thread that plays takes from without waiting. Each has the time
at which it came.

**A device that is unplugged** leaves its input open. `tb_midi_input_check()`, called about once a
second, notices, and opens the device again once it is back. As it goes, the input gives a reset, of
which a map makes the end of every note: nothing is left sounding.

**Virtual ports** are of a system that the program makes, with `tb_midi_system_create_virtual()`. It
plugs them in and out, plays their inputs and hears what was sent to their outputs. They are the same
on every platform and need no device, so what a program does with MIDI is tested without any.

**Ports of another kind**, over a network for one, are a `tb_midi_backend` of six functions.

## Files

`tb_midi_file_read()` reads a Standard MIDI File as a sequence, and `tb_midi_file_write()` writes one.
Times are exact both ways: a file is written with as many ticks in a quarter as its triplets and
sevenths need, up to the 32,767 that a file can have.

| In a file | In a sequence |
| --- | --- |
| A channel of a track | A track |
| Notes and how hard they are struck | Notes, and velocity from 0 to 1 |
| Tempos and time signatures | The same |
| Bend, pressure, modulation, pedal | Changes of those kinds |
| Volume and expression | Expression: the one times the other |
| Any other controller | A parameter named `cc74`, from 0 to 1, for a program to bind |
| A program | A change of instrument; 128 more on the channel of drums |
| The pressure of one key, a maker's own, text | Left out |

A sequence is written as it is performed: repeats are written out, and swing is in the times. MIDI has
no place for articulations, for pitches between two keys, or for parameters of other names, and
`tb_midi_file_write()` says how many it left out. Files of format 2 are refused.

## Cost

`tb_bench midi`, on the desktop that decision 0068 is measured on: 30 ns from a port to an
instrument's events, with nothing allocated; 110 ns to read a note of a file, and 230 ns to write
one.
