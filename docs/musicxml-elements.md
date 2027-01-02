# The elements of MusicXML 4.0

MusicXML 4.0 has 442 elements, and each is in one of the two tables below. All of them are held to
the schema when a score is read, and all are kept: whatever is not given by a function of its own is
in the document, which `tb_musicxml_document()` gives, at the `node` of the note, mark, sign or part
it belongs to. See [music](music.md).

`tools/check_musicxml_elements.py` holds this page to the code, and is a test of the suite. It fails
when an element is in neither table or in both, when a function named here is not in
[`badger/musicxml.h`](../include/badger/musicxml.h), when no test reads an element that is said to be
given, and when the code reads one that is said not to be.

## Given by a function

What these say is told apart, in numbers and exact time, so that no program need read XML: 261
elements. Of one that is given as a sign or as "what is drawn", its name, its place and its text are;
what it has inside is in the document.

| Function | Elements |
| --- | --- |
| `tb_musicxml_info_of()` | `score-partwise` `score-timewise` `work` `work-number` `work-title` `movement-number` `movement-title` `identification` `creator` `rights` `encoding` `encoding-date` `software` |
| `tb_musicxml_part_at()` | `part-list` `score-part` `part-name` `part-abbreviation` `part` |
| `tb_musicxml_groups()` | `part-group` `group-name` `group-abbreviation` `group-symbol` `group-barline` `group-time` |
| `tb_musicxml_instruments()` | `score-instrument` `instrument-name` `instrument-sound` `midi-instrument` `midi-channel` `midi-bank` `midi-program` `midi-unpitched` `volume` `pan` |
| `tb_musicxml_measure_at()` | `measure` |
| `tb_musicxml_notes()` | `note` `pitch` `step` `alter` `octave` `rest` `unpitched` `display-step` `display-octave` `chord` `grace` `cue` `duration` `backup` `forward` `divisions` `voice` `staff` `type` `dot` `accidental` `time-modification` `actual-notes` `normal-notes` `notehead` `instrument` `tie` `tied` `notations` |
| `tb_musicxml_slurs()` | `slur` |
| `tb_musicxml_tuplets()` | `tuplet` |
| `tb_musicxml_signs()`, articulations | `articulations` `accent` `strong-accent` `staccato` `tenuto` `detached-legato` `staccatissimo` `spiccato` `scoop` `plop` `doit` `falloff` `breath-mark` `caesura` `stress` `unstress` `soft-accent` `other-articulation` |
| `tb_musicxml_signs()`, ornaments | `ornaments` `trill-mark` `turn` `delayed-turn` `inverted-turn` `delayed-inverted-turn` `vertical-turn` `inverted-vertical-turn` `shake` `wavy-line` `mordent` `inverted-mordent` `schleifer` `tremolo` `haydn` `other-ornament` |
| `tb_musicxml_signs()`, techniques | `technical` `up-bow` `down-bow` `harmonic` `open-string` `thumb-position` `fingering` `pluck` `double-tongue` `triple-tongue` `stopped` `snap-pizzicato` `fret` `string` `hammer-on` `pull-off` `bend` `tap` `heel` `toe` `fingernails` `hole` `arrow` `handbell` `brass-bend` `flip` `smear` `open` `half-muted` `harmon-mute` `golpe` `other-technical` |
| `tb_musicxml_signs()`, the rest | `arpeggiate` `non-arpeggiate` `glissando` `slide` `fermata` `accidental-mark` `other-notation` |
| `tb_musicxml_signs()` and `tb_musicxml_marks()` | `dynamics` `p` `pp` `ppp` `pppp` `ppppp` `pppppp` `f` `ff` `fff` `ffff` `fffff` `ffffff` `mp` `mf` `sf` `sfp` `sfpp` `fp` `rf` `rfz` `sfz` `sffz` `fz` `n` `pf` `sfzp` `other-dynamics` |
| `tb_musicxml_lyrics()` | `lyric` `syllabic` `text` `elision` `extend` `laughing` `humming` |
| `tb_musicxml_keys()` | `attributes` `key` `fifths` `mode` `key-step` `key-alter` |
| `tb_musicxml_times()` | `time` `beats` `beat-type` `senza-misura` |
| `tb_musicxml_clefs()` | `clef` `sign` `line` `clef-octave-change` |
| `tb_musicxml_transpositions()` | `transpose` `diatonic` `chromatic` `octave-change` `double` |
| `tb_musicxml_chords()` | `harmony` `root` `root-step` `root-alter` `numeral` `numeral-root` `numeral-alter` `function` `kind` `inversion` `bass` `bass-step` `bass-alter` `degree` `degree-value` `degree-alter` `degree-type` `frame` `frame-strings` `frame-frets` `first-fret` `frame-note` `barre` `offset` |
| `tb_musicxml_marks()`, form | `barline` `repeat` `ending` `segno` `coda` `measure-style` `multiple-rest` `measure-repeat` `beat-repeat` `slash` |
| `tb_musicxml_marks()`, tempo | `sound` `swing` `straight` `first` `second` `swing-type` `swing-style` `metronome` `beat-unit` `beat-unit-dot` `beat-unit-tied` `per-minute` |
| `tb_musicxml_marks()`, what is drawn | `direction` `direction-type` `words` `rehearsal` `wedge` `pedal` `octave-shift` `dashes` `bracket` `symbol` `harp-pedals` `damp` `damp-all` `eyeglasses` `string-mute` `scordatura` `image` `principal-voice` `percussion` `accordion-registration` `staff-divide` `other-direction` |

## In the document

These are outside what the functions tell: 181 elements. They prevent no score from being read, and
change nothing that the functions say.

| What they are | Elements | Why they are left there |
| --- | --- | --- |
| Credits, and who made the file | `credit` `credit-type` `credit-words` `credit-symbol` `credit-image` `source` `relation` `encoder` `encoding-description` `supports` `miscellaneous` `miscellaneous-field` `footnote` `level` | Words on a page, and notes of editors. |
| Links, movements, and which print a part is for | `opus` `group` `link` `bookmark` `part-link` `instrument-link` `group-link` | Most lead to other files, which are the program's to open. |
| Page and system layout | `defaults` `scaling` `millimeters` `tenths` `page-layout` `page-height` `page-width` `page-margins` `left-margin` `right-margin` `top-margin` `bottom-margin` `system-layout` `system-margins` `system-distance` `top-system-distance` `system-dividers` `left-divider` `right-divider` `staff-layout` `staff-distance` `measure-layout` `measure-distance` `measure-numbering` `print` `appearance` `line-width` `note-size` `distance` `glyph` `other-appearance` `concert-score` | Where the program that wrote the file put things. Another lays its own pages out. |
| Fonts and displayed names | `music-font` `word-font` `lyric-font` `lyric-language` `part-name-display` `part-abbreviation-display` `group-name-display` `group-abbreviation-display` `display-text` `accidental-text` `instrument-abbreviation` `notehead-text` | Looks, and names set in several fonts. |
| How a note is engraved | `stem` `beam` `bar-style` | A program that draws works them out from the music, or reads them at the note's `node`. |
| Staves and tablature | `staves` `part-symbol` `instruments` `staff-details` `staff-type` `staff-lines` `line-detail` `staff-tuning` `tuning-step` `tuning-alter` `tuning-octave` `staff-size` `capo` | What a staff looks like. Tablature is read at the staff's node, and the `string` and `fret` of a note are signs. |
| Finer points of keys, times and clefs | `cancel` `key-octave` `key-accidental` `interchangeable` `time-relation` `directive` `part-clef` | How a change is printed, and the second of two time signatures that hold together. |
| A score in concert pitch | `for-part` `part-transpose` | What to move a part by when it is printed for its player. |
| Details of a beat or a tuplet | `normal-type` `normal-dot` `tuplet-actual` `tuplet-normal` `tuplet-number` `tuplet-type` `tuplet-dot` `slash-type` `slash-dot` `except-voice` | How a ratio or a slash is printed. What the ratio is, the notes have. |
| A tempo given by a rhythm | `metronome-arrows` `metronome-note` `metronome-type` `metronome-dot` `metronome-beam` `metronome-tied` `metronome-tuplet` `metronome-relation` | The mark is given, with no number: these are the notes it is printed with. |
| Details of a sign | `natural` `artificial` `base-pitch` `touching-pitch` `sounding-pitch` `bend-alter` `pre-bend` `release` `with-bar` `hole-type` `hole-closed` `hole-shape` `arrow-direction` `arrow-style` `arrowhead` `circular-arrow` `harmon-closed` | Children of a harmonic, a bend, a hole, an arrow and a mute, at the sign's `node`. |
| Details of a mark | `pedal-tuning` `pedal-step` `pedal-alter` `accord` `accordion-high` `accordion-middle` `accordion-low` `glass` `metal` `wood` `pitched` `membrane` `effect` `timpani` `beater` `stick` `stick-type` `stick-material` `stick-location` `other-percussion` | Children of harp pedals, scordatura, a registration and a percussion picture, at the mark's `node`. |
| Details of a lyric or a chord | `end-line` `end-paragraph` `numeral-key` `numeral-fifths` `numeral-mode` `bass-separator` | Where a verse breaks, the key a numeral is in when it is another, and what is between a chord and its bass. |
| Figured bass | `figured-bass` `figure` `prefix` `figure-number` `suffix` | A notation of chords of its own, with no root to tell. |
| Groups of notes, and analysis | `grouping` `feature` | What an analyst joined, by names of their own. |
| What a device is told | `midi-device` `midi-name` `elevation` `virtual-instrument` `virtual-library` `virtual-name` `instrument-change` `play` `ipa` `mute` `semi-pitched` `other-play` `ensemble` `solo` | Settings of a synthesizer. A change of sound in the middle of a part is one of them. |
| Listening to a player | `player` `player-name` `assess` `listen` `listening` `other-listen` `other-listening` `wait` `sync` | For a program that follows or marks a performance. |
