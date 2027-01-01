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
