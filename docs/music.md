# Music

MusicXML is how notation programs exchange scores. `badger/musicxml.h` reads version 4.0 of it, in
the steps issue [#999](https://github.com/bluesentinelsec/tenacious-badger/issues/999) lists
([decision 0067](decisions/0067-musicxml.md)). What exists today reads a score's structure: whether
it is what the format allows, its parts, its measures, what it says of itself, and its notes in
exact time, with the keys, time signatures, clefs and transpositions that hold for them, the
ties, slurs and tuplets that join them, the chord symbols over them, the marks that say where to go
and how fast, the order the score is played in, and what sounds when.

## Reading a score

`tb_musicxml_read` takes the bytes of a `.musicxml`, `.xml` or `.mxl` file, and tells which it is
from the bytes.

```c
const tb_musicxml_score *score = NULL;
tb_musicxml_error error = {0};

if (tb_musicxml_read(bytes, length, NULL, arena, &score, &error) == TB_MUSICXML_OK)
{
    const tb_musicxml_info *info = tb_musicxml_info_of(score);
    tb_fmt_print("%.*s: %zu parts, %zu measures\n", (int)info->title.length, info->title.bytes,
                 tb_musicxml_part_count(score), tb_musicxml_measure_count(score));
}
```

- **Parts** are in the order of the score's part list, whatever the order of their music.
  `tb_musicxml_find_part` finds one by its ID.
- **Measures** are numbered from 0 by position. `tb_musicxml_measure_at` finds one at once, and gives
  the number that is printed, which need be no number, and whether it counts: a pickup's does not.
- **Partwise and timewise** scores read alike. Each part and measure names the element its music is
  in.
- **Nothing is lost.** `tb_musicxml_document` is the XML beneath, with all the file holds.
- **A score is immutable**, lives in the arena it was read into, and is read by any number of threads.

An `.mxl` file is an archive whose container names the score. What the archive holds is measured
against the limit before it is taken out.

### Groups of parts

`tb_musicxml_groups` gives the groups that a score joins its parts in, such as the winds of a band:
the first part and how many there are, a name, the brace or bracket before them, and whether their
barlines go through. Groups may hold groups, and the outer one comes first.

## Notes in time

`tb_musicxml_notes` gives all the notes and rests of a part as one array, in the order of time.

```c
size_t count = 0;
const tb_musicxml_note *notes = tb_musicxml_notes(score, part, &count);

for (size_t index = 0; index < count; index++)
{
    /* notes[index].onset and .duration are in quarter notes, exactly. */
}
```

- **Time is exact.** It is in quarter notes, as fractions ([`badger/fraction.h`](../include/badger/fraction.h)):
  an eighth of a triplet lasts 1/3, and three of them last 1. Nothing is rounded, however long the
  score is. `tb_fraction_to_double` is for playback.
- **What is written is apart from what lasts.** `duration` counts in time. `type`, `dots` and the
  tuplet's ratio are what is drawn, and `tb_musicxml_written_length` says how long that would be.
  `alter` is the pitch; `accidental` is the sign that is printed.
- **Voices, staves and chords** are told by each note's `voice`, `staff` and `is_chord`. Notes that
  begin together are in the file's order, so a grace note comes before the note it leads to.
- **A measure is as long as its longest part**, whatever its time signature says, so pickups and
  irregular measures need no special case. One that no part has music in lasts what its time
  signature says.
- **What a note is played on** is its `instrument`, a position among `tb_musicxml_instruments`: the
  part's only one, or the drum it names, with the MIDI the file suggests for each.
- **A tremolo** is the note's `tremolo` and how many strokes it has. The note stays one note.
- **Finding by time** is a binary search: `tb_musicxml_find_note` and `tb_musicxml_find_measure`.

A part that never gives its `divisions` has one to a quarter note, as notation programs take it. A
note that joins a chord where there is none, and a `backup` to before its measure began, are
invalid. Some programs read past the second; here it would put notes at the wrong time unsaid.

## Ties, slurs and tuplets

A file writes one voice after another, so an end may come before its beginning. These are joined once
the notes are in the order of time.

- **A tie** makes one sound of two notes. `tied_to` and `tied_from` are the positions of the notes on
  either side, and `tb_musicxml_tied_length` is how long the whole sounds. To play a part, strike the
  notes without a `tied_from`. A tie goes to a note of the same sound that begins as the first ends:
  in the same voice if it can, in another if not, and whatever the letter, so an A sharp is tied to
  a B flat. A note of a broken chord may be held past the others, into the chord that follows.
- **A slur** is a curve over notes that are each struck. `tb_musicxml_slurs` gives each one's first
  and last note. No slur is ever a tie.
- **A tuplet** is a bracket and a number to draw, and `tb_musicxml_tuplets` gives its first and last
  note. How long its notes last is in their `duration`, exactly, and a note's ratio is that of all the
  tuplets it is in.

**What lacks an end is kept, and is no error.** A tie or a slur into a second ending has no beginning
beside it, and one left to ring has no end. A note still says `begins_tie` or `ends_tie`, and a span
has `TB_MUSICXML_NO_NOTE` for the end it lacks, so a program that wants them all whole can look.

## Signs and lyrics

`tb_musicxml_signs` gives what is written at the notes of a part: articulations, ornaments, fingerings
and other techniques, a note's own dynamics, arpeggios, slides, fermatas and accidentals above. Each
has the position of its note, a family to draw or play it by, and the name that the format gives it,
as `staccato` or `trill-mark`. What it says is its `text`: the finger of a fingering, the number of a
string. A line over several notes, as of a trill, has a sign at each end.

`tb_musicxml_lyrics` gives what is sung, a syllable at a time, with its verse and its place in the
word, from which hyphens are drawn. Two syllables sung on one note are two lyrics, and the second says
`is_elided`. To show one verse, take the lyrics whose `verse` it is.

Both are in the order of the notes, so that one walk beside the notes finds all that is at each.

## Keys, time signatures, clefs and transposition

Each is a change that holds from its time on. `tb_musicxml_keys`, `tb_musicxml_times`,
`tb_musicxml_clefs` and `tb_musicxml_transpositions` list a part's, in the order of time.
`tb_musicxml_key_at` and its like find the one that holds on a staff at a time.

- **For one staff or all.** A change whose `place.staff` is 0 is for every staff of the part.
- **A key says what it alters**, letter by letter, whether it is of the circle of fifths or a list of
  its own. A note's `alter` already has the key and the accidentals in it, as the format requires.
- **Whether a note needs an accidental** is whether its `alter` is another than
  `tb_musicxml_alter_in_force`: what the key and the measure so far would have it read as.
- **A time signature says how long a measure is**: 7/2 quarter notes for 3+2+2/8, or for 2/4 + 3/8.
- **What sounds is beside what is written.** A B flat trumpet's written D has a `step` of `D` and a
  `sounding` of 60, middle C's number in MIDI, as a fraction, so quarter tones are exact.
  `tb_musicxml_concert_pitch` spells it: `C`.

A concert score's `for-part`, which says how a transposed part is to be made from it, changes nothing
here. It stays in the document.

A part may have 64 staves. A time signature that does not count in whole numbers is unsupported.

## Chord symbols

`tb_musicxml_chords` gives the chord symbols of a part, in the order of time, and
`tb_musicxml_chord_at` the one that holds at a time. Nobody need read `G7(b9)/B` letter by letter:

```c
size_t count = 0;
const tb_musicxml_chord *chords = tb_musicxml_chords(score, part, &count);
```

| Field | Of `G7(b9)/B` |
| --- | --- |
| `root_step`, `root_alter` | `G`, 0 |
| `kind` | `TB_MUSICXML_CHORD_DOMINANT` |
| `degrees` | one: add 9, altered by -1 |
| `bass_step`, `bass_alter` | `B`, 0 |
| `tones` | 1, 3, 5, 7 and 9, at 0, 4, 7, 10 and 13 semitones above the root |
| `place`, `length` | when it begins, and how long it is until the next |
| `kind_text` | what the file would have printed for the kind: `7` |

- **The tones have the degrees in them.** What is altered takes the place of the kind's own, what is
  added comes beside it, and what is left out is gone. An altered degree that the kind lacks is
  added, since programs write the b9 of a `G7` so. Two alterations of one degree are both there, as
  in `C7alt`. The bass is not among them.
- **An 11th or a 13th chord has every tone below it**, as the format says, though a player leaves
  some out.
- **Chords need no notes.** They may come several to a measure, over rests, or ahead of the beat.
- **A diagram** is how a chord is fingered on a guitar: `diagram` has the grid and a note for each
  string that is played, with its fret, its finger and the ends of a barre.
- **A polychord is a stack**: chords of one place, whose `stack` counts from 0.
- **Roots are as written.** `tb_musicxml_concert_letter` spells one as it sounds: an alto
  saxophone's `A7` is a `C7`.
- **Some kinds have no tones**: `none`, which is `N.C.`, and those that name a use, such as
  `Neapolitan` and `pedal`. Roman numerals and Nashville numbers are given as they are written, with
  no root worked out from the key.

## Form, tempo and other marks

`tb_musicxml_marks` gives what a part says between its notes, in the order of time. Each mark has a
`kind`, a `place`, and the fields its kind has a use for.

| Kinds | What they say |
| --- | --- |
| `REPEAT_START`, `REPEAT_END` | Repeat barlines. `count` is how often the music is played in all |
| `ENDING_START`, `ENDING_END` | First and second endings. `times` is which times each is for |
| `SEGNO`, `CODA`, `DA_CAPO`, `DAL_SEGNO`, `TO_CODA`, `FINE` | Jumps, and where they go. `text` is the name that pairs them |
| `TEMPO`, `SWING` | How to play from here on: quarter notes a minute, and the ratio of two eighths or 16ths |
| `METRONOME`, `REHEARSAL`, `WORDS`, `FERMATA` | What is printed: `♩. = 80`, `A`, `Medium swing`, a hold over a barline |
| `LOUDNESS`, `DYNAMICS` | How loud to play, as a percentage of a forte; and `mf` as it is printed |
| `WEDGE`, `PEDAL`, `OCTAVE_SHIFT`, `DASHES`, `BRACKET` | Lines over the staff: hairpins, the pedal, an 8va. Each has a mark at either end |
| `OTHER` | Anything else that is drawn. `name` says what: `eyeglasses`, `harp-pedals`, `symbol` |
| `MULTIPLE_REST`, `MEASURE_REPEAT_*`, `BEAT_REPEAT_*`, `SLASHES_*` | Measures drawn in short. The notes beneath are in the score as ever |

- **What is played and what is printed are two things**, as the format has them. `D.S. al Coda` is
  words to draw, and a jump only where the file says so beside them. Words are never guessed at.
- **A line has two ends**, and a mark is one of them: `end` says which. The ends of one line have
  the same kind and the same `number`, which tells it from others that are drawn at the same time.
- **Notes under an 8va have the pitch that is meant.** The line is for who prints them lower.
- **A mark may be for some times through only**, which are its `times`. So may a note, a tie and a
  lyric, and `tb_musicxml_is_for` says of any of them whether it is for one.
- **A note has its own**: `has_fermata`, and the `notehead` it is drawn with, such as the `slash` of
  a written rhythm.

## The order a score is played in

A score is kept as it is written. `tb_musicxml_unfold` follows its repeats, endings and jumps, and
says in which order the music is played, as passages that are each played straight on:

```c
tb_musicxml_order order = {0};
if (tb_musicxml_unfold(score, NULL, arena, &order, &error) == TB_MUSICXML_OK)
{
    tb_fraction written = {0};
    const tb_musicxml_passage *passage = tb_musicxml_passage_at(&order, played, &written);
}
```

A passage has the time it is `played`, where in the score it has its `start` and `end`, and which
`time` its music comes round: the verse that is sung to it. Notes, chords and keys are found by the
written time, as ever.

- **A repeat** goes back to the nearest start that no other has taken, so repeats may be inside
  repeats. One without a start goes back to the end of the repeat before, or to the beginning.
- **An ending** is played the times its number says. A first ending alone leads, the second time, to
  the music after it.
- **A da capo or a dal segno** is taken once, when the repeats before it are done. What was repeated
  before is then played once, with its last ending, unless the file says otherwise.
- **To coda and fine** count only after that. Any jump may say which times it is for instead.
- **The marks of all parts count**, each once: one part may have the jumps of all.

**An order that leads nowhere is refused, and the score is not.** An ending without its end, or a dal
segno without a segno, is `TB_MUSICXML_FAULT_REPEAT` from `tb_musicxml_unfold`, with its measure.
Everything else of such a score can still be read.

## Playing a score

`tb_musicxml_play` works out what sounds: every note that is struck, in order, in seconds.

```c
tb_musicxml_playback playback = {0};
if (tb_musicxml_play(score, NULL, NULL, arena, &playback, &error) == TB_MUSICXML_OK)
{
    size_t next = tb_musicxml_find_event(&playback, from_seconds);
    while (next < playback.event_count && playback.events[next].seconds < until_seconds)
    {
        strike(&playback.events[next]);
        next++;
    }
}
```

**It is done once, before the music begins.** Reading the events allocates nothing and takes no lock,
so an audio callback may do it. An event names its part and its note, and so its voice, staff,
measure and pitch. `tb_musicxml_played_at` and `tb_musicxml_passage_at` lead from the seconds back to
the place in the score, for a cursor that follows the music.

- **Order** is that of `tb_musicxml_unfold`, and each event says which time its music comes round.
- **Tempo** is what the file says to play at, or the number of a metronome mark. It is 120 where
  there is neither, or what `tb_musicxml_playing` says.
- **Ties** are one event, into a second ending too. A note that a repeat comes back to is struck.
- **What is for some times through only** is played those times: a note of the second verse, a tie
  that the last time alone has.
- **Swing** moves what begins or ends on the off-beat, a quarter as much as an eighth, so that an
  anticipated note stays with the others. Tuplets and shorter notes are left alone, and
  `is_straight` turns it off.
- **Grace notes last nothing**, and come before the note they lead to. How long to dwell on them, on
  a fermata, or how loud to play, is the program's to say.

Time is kept as fractions until the last step, so that nothing drifts however long the score is.

## A score played by instruments

[`badger/score.h`](../include/badger/score.h) makes of a score what a [band](bands.md) plays:

```c
tb_sequence *piece = NULL;
if (tb_score_perform(score, NULL, NULL, &piece, NULL) == TB_MUSICXML_OK)
{
    tb_score_add_parts(band, score, NULL, NULL);
    tb_band_play(band, piece);
    tb_sequence_destroy(piece);
}
```

`tb_score_perform` works out what a musician adds to what is written. Each part is a track of the
[piece](sequences.md), in the order of the score, and each group below is turned off by itself in
`tb_score_options`:

| Written | Played |
| --- | --- |
| Dynamics, hairpins, `sfz`, `fp`, accents; and what a file says of one note | How hard notes are struck. A hairpin goes to the dynamic that follows it, or a step further |
| Staccato and its like | How much of its length a note is held |
| Slurs, hammer-ons, pull-offs | Joined notes, where one is played at a time and the instrument is not struck as a piano is |
| Slides, harmonics, stopped notes, `x` heads, heads in parentheses | Articulations: slide, harmonic, mute, ghost |
| Bends, pre-bends and releases; scoops, plops, doits and falls | Bends of the part |
| Trills, mordents, turns | The notes around, by the key signature, in 32nds |
| Tremolos, of one note or two | As many notes as their strokes say |
| Spread chords | From the lowest note up, or down |
| Grace notes | Just before the beat |
| Fermatas | Half the tempo for the note |
| The pedal | The pedal |

`tb_score_add_parts` gives each part the instrument of [the catalog](synthesis.md) nearest to what
the score asks for: by the sound it names, or its MIDI program, or its name. A function of the
program's own chooses others, for the same piece. A drum is the one that its MIDI note says, or its
name, or else its place on the staff.

`tb_score_export` does all of it and writes the sound to a file, with no audio device:

```c
tb_score_export(score, "tune.wav", NULL, &report);
```

Its options are those of each step, and [a band's export](bands.md#to-a-file) says what the file holds.

Not played yet: dynamics within a note that is held, accidentals over ornaments, caesuras, and a
fermata over a barline.

## Writing a score

`badger/musicxml_write.h` writes scores as MusicXML 4.0, as `.musicxml` text or as an `.mxl` archive.

**A score that was read** is written back whole by `tb_musicxml_write()`, with its layout and all that
badger does not read:

```c
tb_musicxml_write(score, TB_MUSICXML_FILE_COMPRESSED, &file);
```

**A draft** is a score that a program owns: arrays of the same structures that reading gives. Take one
of a score and change it, or fill one in:

```c
tb_musicxml_note notes[] = {
    {.step = 'C', .octave = 4, .duration = {1, 1}},
    {.step = 'E', .octave = 4, .onset = {1, 1}, .duration = {3, 1}},
};
tb_musicxml_measure measure = {.length = {4, 1}};
tb_musicxml_draft_part part = {.name = TB_TEXT("Voice"), .notes = notes, .note_count = 2};
tb_musicxml_draft draft = {.parts = &part, .part_count = 1, .measures = &measure, .measure_count = 1};
tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &file, &error);
```

- **Times are exact**, as they are read. Divisions, `backup`, `forward` and the order of elements are
  worked out. A note that says nothing of how it is drawn is drawn as it lasts: three quarters as a
  dotted half.
- **Fields are what is written.** What no field holds (beams, stems, placements, the steps of a bend)
  is copied from the element that a thing was read from, while the draft has its `source`. Without it
  such things are left out, and what cannot be written without them is refused.
- **Nothing wrong is written.** The text is read again, strictly, before any of it is passed on. An
  error says what is wrong and where.

A draft has what badger reads of a score and no more: the layout of pages and systems, figured bass,
the drawing of a barline that has no repeat, ending or fermata, and what the file tells a synthesizer
are left out. A program that opens the score draws it by its own rules, beams included. Notation is written from notation: a piece that was only
recorded, or played as MIDI, has no spelling or voices to write, and none are guessed.

## What a part must be

Beyond the schema, each part must be in the part list, and come once. Parts with different counts of
measures are unsupported.

## Checking a score

`tb_musicxml_validate` is the primitive beneath. It holds a document that
[`badger/xml.h`](serialization.md#xml) parsed to the W3C's schema: every element, its place and how
often it comes, every attribute, and every value.

```c
if (tb_musicxml_validate(document, NULL, &error) != TB_MUSICXML_OK)
{
    tb_fmt_print_error("%zu:%zu: %s: %s; expected %s\n", error.line, error.column,
                       error.element, error.reason, error.expected);
}
```

Of a note whose step is `H`, that prints:

```
18:20: step: the element may not have this value; expected `A`, `B`, `C`, `D`, `E`, `F`, `G`
```

The first thing wrong is reported, with:

- a **fault**, a code whose meaning never changes (`tb_musicxml_fault`, and its name by
  `tb_musicxml_fault_name`), for a program to act on;
- a **reason** in words, for a person;
- the offset, line and column of the element;
- the element, the attribute and the value it is about;
- the ID of the part and the number of the measure it is in;
- what may be there instead.

**Invalid is not unsupported.** `TB_MUSICXML_INVALID` means the schema refuses the score.
`TB_MUSICXML_UNSUPPORTED` means the score is or may be right and asks for what is not read here:
a version later than 4.0, an opus, an XLink prefix other than `xlink`, or a type given in the
document (`xsi:type`).

**What is checked**

- Scores by part and by measure, of versions 1.0 to 4.0. The schema of 4.0 was made to accept the
  earlier ones.
- IDs: that none is used twice, and that a reference has an element to refer to.
- Presentation (positions, fonts, colors) as strictly as notes. What is right is never refused
  because nothing uses it.

An address (`xs:anyURI`) may be any text, as the schema's own rules have it.

**Memory and threads.** The check never recurses and keeps nothing. It allocates only to hold the
score's IDs, from the allocator it is given. It is thread-safe. Running out of memory is
`TB_MUSICXML_NO_MEMORY`, for an `.mxl` archive too, and a read that fails leaves its arena as it was.

## Speed and memory

Reading takes about 10 microseconds a measure of a lead sheet, of eight notes and a chord symbol, and
playing it about two more: a song is read in well under a millisecond, and 1,000 measures in about 10.
A score keeps about four times the size of its file, in its arena, and what reading borrows besides is
given back. `tb_bench musicxml` measures it.

Finding a measure by its position is immediate, and finding a note, a chord, a passage or an event by
time is a search by halves. None of them allocates.

Damaged files are part of the tests: bytes and whole lines of scores are changed at random, and each
is read or refused with a reason. Any number of threads may read scores, and one score, at once.

## What of the format is given

[The elements of MusicXML](musicxml-elements.md) lists all 442 of MusicXML 4.0: which function gives
each, or that it is left in the document, and why. Nothing is refused for being unusual. What is left
in the document is mostly how a page looks, and what a synthesizer or a listening program is told.

## The schema's tables

The schema is not in the repository. `tools/generate_musicxml_tables.py` reads it and writes
`src/music/musicxml_tables.c` and `src/music/musicxml_names.h`. The content of each type becomes a
deterministic automaton: a state for each place among an element's children, with a move for each
child that may come next. The moves of the state a score is at are what an error says was expected.

To write them again, get `musicxml.xsd`, `xlink.xsd` and `xml.xsd` of the tag `v4.0` from
[the W3C's repository](https://github.com/w3c/musicxml), run the tool with `--schema` and the
directory they are in, and format what it writes.
