# Lead sheets

Three short tunes written for these tests, under the project's own license. They are laid out as
notation programs write them, and each holds a few of the things a fake book is full of:

| File | What is in it |
| --- | --- |
| `swing_with_endings.musicxml` | A pickup, swung eighths, a triplet, a tie over the beat, altered and added degrees, a first and a second ending |
| `segno_and_coda.musicxml` | 3/4 for a trumpet in B flat, a tie over the bar line, a suspended seventh, D.S. al Coda, a change of tempo, a fermata |
| `rhythm_chart.musicxml` | No chord, a rest of two measures, slashes with a rhythm, a repeated measure, chords over a bass, D.C. al Fine, a tempo from a metronome mark alone |

What must be read of each is beside it, in `<name>.events.txt`. Those were worked out by hand from the
music, not written by the parser; when a test and one of them disagree, go back to the music.

Times and lengths are in quarter notes:

- `chord <when written> <length> <root><semitones altered> <kind> /<bass> <semitones of its tones>...`
- `passage <from> <to> time <which>`
- `tempo <when played> <quarter notes a minute>`
- `note <when played> <length> <MIDI number it sounds at>`
- `milliseconds <of the whole>`
