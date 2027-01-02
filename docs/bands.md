# Bands

[`badger/band.h`](../include/badger/band.h) puts [instruments](synthesis.md), a
[piece](sequences.md), live playing and a [mix](synthesis.md#routing) together. It is the
productivity layer of music: each of the four is used alone as well, and a band hands out its own.

```c
tb_audio *audio = NULL;
tb_band *band = NULL;
tb_audio_open(NULL, &audio, NULL);
const tb_band_options options = {.rate = (float)tb_audio_get_format(audio).sample_rate};
tb_band_create(&options, &band);
tb_band_add(band, "lead", "jazz-guitar", NULL);
tb_band_add(band, "bass", "bass-guitar", NULL);
tb_band_add(band, "drums", "jazz-drums", NULL);
tb_audio_play_unit(audio, tb_band_render, band, NULL, NULL);
tb_band_play(band, piece);
/* ... once a frame: tb_audio_update(audio, seconds); ... */
tb_audio_close(audio);      /* the sound first, */
tb_band_destroy(band);      /* and then what makes it */
```

| Task | Calls | Which |
| --- | --- | --- |
| Add an instrument | 1 | `tb_band_add` |
| Play a piece | 1 | `tb_band_play` |
| Hear it | 1 | `tb_audio_play_unit`, or `tb_band_render` into any buffer |
| Play a note by hand | 1 | `tb_band_send` |
| Play from a MIDI keyboard | 1 | `tb_band_listen` |
| Write a piece to a WAV file | 1 | `tb_band_export` |
| Pause, seek, loop, slow down | 1 | the calls of `tb_band_sequencer` |

## Parts

A part has a name, a volume and a side, and plays the track of its own number. It has one or more
instruments, each with a number, and one plays at a time.

- **A change of instrument** in a piece, or a MIDI program, picks the one of its number for the
  notes from there on. The one before keeps the notes it has until they end. All of them follow the
  wheel, the pedal and the volume, so that whichever plays next has them where they are.
- **A number that a part was not given** changes nothing, and is counted in the status.
- **A parameter in a piece has a name**, and each instrument that has one of that name moves its own.
  This holds over a preset that is replaced while the piece plays.

## Playing live

What is sent is heard in the next block, and nothing else is in between: a MIDI port that a part
listens to is read by the thread that renders. Live notes have numbers of their own, so that no key
ends a note of the piece. A part's wheel, pedal and volume are shared by both: give live playing a
part of its own where the piece moves those.

How soon a key is heard is three waits, one after the other:

| Wait | What keeps it short | On the machine the engine is developed on |
| --- | --- | --- |
| For the program to see the key | `tb_app_desc::prompt_events`: between frames too, and not only as one begins | 0.7 ms on average, and 8.4 ms without it at 60 frames a second |
| For the next block to begin | `tb_audio_options::period_frames`, 128 | 4.6 ms on average |
| For what is queued before the speakers | The same, as far as the device goes: its driver has the last word | 10 ms |

A MIDI keyboard that a part listens to has no first wait. The [`piano`](../examples/piano) example is
an instrument on the computer's keyboard made this way, which says in its window how long its last
key took.

## The mix

Without a graph the parts are added up. `tb_band_make_graph` makes the usual one, a channel for each
part, a room that they share and a limiter, for a program to change and to give to
`tb_band_set_graph`. The first input of a graph is part 0, and so on, whatever they are called. A
graph's outputs past `master` are stems, which `tb_band_process` writes. `tb_band_add_stems` gives a
graph one for each part, and one for the room.

## To a file

`tb_band_export` renders a piece to a WAV file, with no audio device and as fast as the processor
can:

```c
tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;  /* 24 bits, stereo, its tail */
tb_band_export_report report = {0};
options.with_stems = true;     /* song.wav, song-1-lead.wav, song-2-bass.wav, song-room.wav */
if (tb_band_export(band, piece, "song.wav", &options, &report) != TB_BAND_EXPORT_OK)
{
    tb_log_error(log, "%s", report.message);
}
```

- **It is what a device would hear**, sample for sample: the same band renders both.
- **The same each time.** A band that has just been made renders the same file of the same piece, on
  one build and one kind of processor.
- **The tail is kept**, until all has died away (two seconds below -100 dB) or for as long as `most_tail` allows. A loop has to
  be as long as its piece: ask for `TB_BAND_EXPORT_NO_TAIL`.
- **Loud and quiet.** The report has the peak and how many samples were past full scale, which whole
  numbers clip. 8 and 16 bits are dithered, so that a fade ends in a little hiss and not in a buzz;
  silence stays silence.
- **Whole or not at all.** The files are made beside where they go and put there at the end. An
  export that fails, or that its `cancel` stops, leaves the old file as it was.
- **A piece past the 4 GiB of a WAV file** is refused before anything is rendered: at 24 bits in
  stereo and 48 kHz that is over four hours.

`tb_band_export_to` is the same to [streams](streams.md), and `tb_wav_writer` with `tb_band_process`
is what both are made of. A score goes to a file in one call, `tb_score_export`
([music](music.md#a-score-played-by-instruments)).

## What it costs

Rendering allocates nothing and waits for nothing. On the machine that the engine is developed on, a
part that plays three notes takes 1% to 3% of a core, its own effects included, and a part that
rests 0.1%.
