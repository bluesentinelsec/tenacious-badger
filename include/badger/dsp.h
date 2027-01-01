/** @file dsp.h
 * @brief Signal processing, a block of samples at a time: oscillators, noise, envelopes,
 * low-frequency oscillators, filters, delay lines, ramps, and the arithmetic of buffers.
 *
 * **This is the primitive layer of synthesis.** Each part is a small structure its caller keeps
 * wherever it likes, and functions that move it on and write samples. Nothing here allocates,
 * locks, opens a device or knows of instruments; what is made of these parts is a program's own
 * instrument or effect, or one of the engine's.
 *
 * @code
 * // Half a second of a plucked, filtered saw at 48 kHz.
 * tb_oscillator oscillator = TB_ZERO;
 * tb_envelope envelope = TB_ZERO;
 * tb_filter filter = TB_ZERO;
 * const tb_oscillator_desc wave = {.wave = TB_WAVE_SAWTOOTH, .frequency = 220.0f};
 * const tb_envelope_desc shape = {.decay = 0.4f, .curve = 4.0f};
 * const tb_filter_desc low = {.kind = TB_FILTER_LOW_PASS, .frequency = 1200.0f, .resonance = 2.0f};
 * tb_envelope_start(&envelope, &shape, 48000.0f);
 * tb_oscillator_render(&oscillator, &wave, 48000.0f, NULL, NULL, samples, 24000);
 * tb_filter_render(&filter, &low, 48000.0f, NULL, samples, samples, 24000);
 * tb_envelope_render(&envelope, &shape, 48000.0f, gains, 24000);
 * tb_dsp_multiply(samples, gains, 24000);
 * @endcode
 *
 * **Signals** are arrays of floats, one channel each, nominally in -1 to 1. An input may be the
 * same array as the output, and never overlaps it otherwise. A parameter that another signal moves
 * takes an array with a value for each frame, or NULL to stay as it is.
 *
 * **Blocks.** The size of a block changes nothing: the same frames asked for in blocks of any sizes
 * are the same bits. A program may ask for none.
 *
 * **Numbers.** A parameter out of its range is taken as the nearest in it, and one that is not a
 * number as the least. What is not finite in an input becomes silence and never stays in a filter.
 * States too small to hear become zero, so that silence costs no more than sound. The same build on
 * the same kind of machine gives the same samples.
 *
 * @par Threading
 * Functions of numbers alone are thread-safe. The others are externally synchronized on the
 * structures and arrays they are given; different ones are independent. All of them may be called
 * in an audio callback.
 */
#ifndef TB_DSP_H
#define TB_DSP_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @name Numbers
 * @{ */

/** @brief The lowest sample rate the parts here take, in frames a second. */
#define TB_DSP_MIN_RATE 1000.0f
/** @brief The highest, which leaves room for oversampling eight times at 96 kHz. */
#define TB_DSP_MAX_RATE 768000.0f

/** @brief The sine of a phase in turns, to about nine digits: faster than the C library's, and the
 * same on every machine. @param turns Any finite number; 0.25 is the top.
 * @return From -1 to 1. */
TB_API double tb_dsp_sine(double turns);

/** @brief The frequency of a note of the tempered scale with A at 440 Hz.
 * @param note Its number, as MIDI counts: 69 is that A, 60 is middle C. Fractions are between
 * notes.
 * @return Hertz. */
TB_API float tb_dsp_note_frequency(float note);

/** @brief The amplitude of a level in decibels. @param decibels 0 is 1, -6 is about a half.
 * @return A factor; 0 for -120 and below. */
TB_API float tb_dsp_gain(float decibels);

/** @brief The level of an amplitude. @param gain A factor.
 * @return Decibels; -120 for silence. */
TB_API float tb_dsp_decibels(float gain);

/** @brief How many times a second something happens that lasts some beats.
 * @param beats Its length, more than 0. @param tempo Beats a minute, more than 0.
 * @return Hertz, which a low-frequency oscillator or a delay follows a tempo by; 0 for a length or
 * a tempo that is not above 0. */
TB_API float tb_dsp_beat_frequency(float beats, float tempo);
/** @} */

/** @name Buffers
 * @{ */

/** @brief Write silence. @param samples Required for more than no frames. @param count Frames. */
TB_API void tb_dsp_clear(float *samples, size_t count);

/** @brief Add a signal to another, at a gain. @param to Added to. @param from Read.
 * @param gain A factor. @param count Frames. */
TB_API void tb_dsp_mix(float *to, const float *from, float gain, size_t count);

/** @brief Scale a signal. @param samples Changed. @param gain A factor. @param count Frames. */
TB_API void tb_dsp_scale(float *samples, float gain, size_t count);

/** @brief Multiply a signal by another, as an envelope or a ring modulator does.
 * @param samples Changed. @param by Read. @param count Frames. */
TB_API void tb_dsp_multiply(float *samples, const float *by, size_t count);

/** @brief The sum of the products of two signals: what a filter with a list of weights is made of.
 * @param left Read. @param right Read. @param count How many of each.
 * @return The sum, of four running side by side, so that it is the same on every processor. */
TB_API float tb_dsp_dot(const float *left, const float *right, size_t count);

/** @brief The greatest distance from silence. @param samples Read. @param count Frames.
 * @return 0 for none; samples that are not numbers are passed over. */
TB_API float tb_dsp_peak(const float *samples, size_t count);

/** @brief Make what is not finite silence. @param samples Changed. @param count Frames.
 * @return How many samples were not finite. */
TB_API size_t tb_dsp_clean(float *samples, size_t count);

/** @brief Put a signal of one channel in a channel of interleaved frames, adding to what is there.
 * @param frames Interleaved. @param channels Samples in a frame, more than `channel`.
 * @param channel Which. @param from Read. @param gain A factor. @param count Frames. */
TB_API void tb_dsp_mix_channel(float *frames, size_t channels, size_t channel, const float *from,
                               float gain, size_t count);
/** @} */

/** @name Oscillators
 * @{ */

/** @brief The shape of a wave, from -1 to 1. */
typedef enum tb_wave
{
    TB_WAVE_SINE,     /**< From 0, rising. */
    TB_WAVE_TRIANGLE, /**< From 0, rising. */
    TB_WAVE_SAWTOOTH, /**< From -1, rising to 1 and falling at once. */
    TB_WAVE_SQUARE    /**< 1 for the duty cycle and -1 after it. */
} tb_wave;

/** @brief What an oscillator sounds. */
typedef struct tb_oscillator_desc
{
    tb_wave wave;    /**< Its shape. */
    float frequency; /**< Hertz, from 0. At half the sample rate and above it is silent. */
    float duty; /**< Of a square: the share of a turn that is high, 0.01 to 0.99; 0 is a half. */
} tb_oscillator_desc;

/** @brief Where an oscillator is. Zero is the beginning of its wave. */
typedef struct tb_oscillator
{
    double phase; /**< In turns, from 0 up to 1. */
} tb_oscillator;

/** @brief Write a wave, its corners and steps rounded so that little of it folds back below half
 * the sample rate. At 48 kHz, what folds back below 10 kHz is at least 74 dB under a wave of up to
 * 4.4 kHz. Above 10 kHz more does, and the rounding takes 2.5 dB from what is there: oversample
 * where that is heard.
 * @param oscillator Required; moved on. @param desc Required. @param rate Frames a second.
 * @param scale Factors of the frequency, one a frame, or NULL: vibrato, a bend, a slide.
 * @param shift Turns added to the phase, one a frame, or NULL: phase modulation, which is what FM
 * synthesizers do. A wave other than a sine is not rounded while it is shifted.
 * @param[out] samples Written. @param count Frames. */
TB_API void tb_oscillator_render(tb_oscillator *oscillator, const tb_oscillator_desc *desc,
                                 float rate, const float *scale, const float *shift, float *samples,
                                 size_t count);

/** @brief The color of noise. */
typedef enum tb_noise_color
{
    TB_NOISE_WHITE, /**< As much in each hertz. */
    TB_NOISE_PINK   /**< As much in each octave: 3 dB less an octave up. */
} tb_noise_color;

/** @brief Where a noise is. Zero is the noise of seed 0. */
typedef struct tb_noise
{
    uint32_t state; /**< Of the numbers it makes. */
    double pink[7]; /**< Of the filter that colors them. */
} tb_noise;

/** @brief Begin a noise. @param noise Required. @param seed Which: the same seed is the same noise.
 */
TB_API void tb_noise_start(tb_noise *noise, uint32_t seed);

/** @brief Write noise, from -1 to 1. @param noise Required; moved on. @param color White or pink.
 * @param[out] samples Written. @param count Frames. */
TB_API void tb_noise_render(tb_noise *noise, tb_noise_color color, float *samples, size_t count);
/** @} */

/** @name Envelopes
 * @{ */

/** @brief How a sound rises, falls, holds and ends. Times are in seconds, from 0 to 600. */
typedef struct tb_envelope_desc
{
    float delay;   /**< Before it rises. */
    float attack;  /**< From where it is to 1. */
    float hold;    /**< At 1. */
    float decay;   /**< From 1 to the level it is held at. */
    float sustain; /**< That level, 0 to 1. At 0 the envelope ends when it has decayed. */
    float release; /**< From where it is to 0, once it is let go. */
    /** How bent the decay and the release are: 0 is a straight line, and 5 falls about as a string
     * or a room does. 0 to 20. The attack is straight. */
    float curve;
} tb_envelope_desc;

/** @brief What an envelope is doing. */
typedef enum tb_envelope_stage
{
    TB_ENVELOPE_IDLE,    /**< Silent: not begun, or ended. */
    TB_ENVELOPE_DELAY,   /**< Waiting to rise. */
    TB_ENVELOPE_ATTACK,  /**< Rising. */
    TB_ENVELOPE_HOLD,    /**< At the top. */
    TB_ENVELOPE_DECAY,   /**< Falling to where it is held. */
    TB_ENVELOPE_SUSTAIN, /**< Held until it is let go. */
    TB_ENVELOPE_RELEASE  /**< Falling to silence. */
} tb_envelope_stage;

/** @brief Where an envelope is. Zero is idle. Read `stage` and `level`; the rest is its own. */
typedef struct tb_envelope
{
    tb_envelope_stage stage; /**< What it does. */
    double level;            /**< The last value it gave. */
    double target;           /**< Where the stage ends. */
    double factor;           /**< What takes the level a frame on, */
    double step;             /**< with this added. */
    uint32_t left;           /**< Frames left of the stage. */
} tb_envelope;

/** @brief Begin an envelope, from the level it has: a note struck again does not click. Zero the
 * structure first to begin from silence.
 * @param envelope Required. @param desc Required. @param rate Frames a second. */
TB_API void tb_envelope_start(tb_envelope *envelope, const tb_envelope_desc *desc, float rate);

/** @brief Let an envelope go: it falls to silence from where it is. Nothing happens to one that is
 * idle or falling already. @param envelope Required. @param desc Required.
 * @param rate Frames a second. */
TB_API void tb_envelope_release(tb_envelope *envelope, const tb_envelope_desc *desc, float rate);

/** @brief Write an envelope. Each stage lasts its time to the frame, and ends exactly where it
 * should.
 * @param envelope Required; moved on. @param desc Required. @param rate Frames a second.
 * @param[out] samples Written. @param count Frames.
 * @return Frames before it ended: `count` while it goes on. Those after are 0. */
TB_API size_t tb_envelope_render(tb_envelope *envelope, const tb_envelope_desc *desc, float rate,
                                 float *samples, size_t count);

/** @brief A value on its way to another in a straight line, as a volume moves without a click. */
typedef struct tb_ramp
{
    double value;  /**< Where it is. */
    double target; /**< Where it goes. */
    double step;   /**< What a frame adds. */
    size_t left;   /**< Frames until it is there. */
} tb_ramp;

/** @brief Put a ramp at a value. @param ramp Required. @param value Where it stays. */
TB_API void tb_ramp_set(tb_ramp *ramp, float value);

/** @brief Send a ramp to a value. @param ramp Required. @param target Where to.
 * @param frames How long it takes; 0 is at once. */
TB_API void tb_ramp_to(tb_ramp *ramp, float target, size_t frames);

/** @brief Write a ramp. @param ramp Required; moved on. @param[out] samples Written.
 * @param count Frames. */
TB_API void tb_ramp_render(tb_ramp *ramp, float *samples, size_t count);

/** @brief Multiply a signal by a ramp. @param ramp Required; moved on. @param samples Changed.
 * @param count Frames. */
TB_API void tb_ramp_apply(tb_ramp *ramp, float *samples, size_t count);
/** @} */

/** @name Low-frequency oscillators
 * @{ */

/** @brief The shape of a slow movement, from -1 to 1. */
typedef enum tb_lfo_wave
{
    TB_LFO_SINE,     /**< From 0, rising. */
    TB_LFO_TRIANGLE, /**< From 0, rising. */
    TB_LFO_RISE,     /**< From -1 to 1, and back at once. */
    TB_LFO_FALL,     /**< From 1 to -1, and back at once. */
    TB_LFO_SQUARE,   /**< 1, then -1. */
    TB_LFO_RANDOM    /**< Another value each turn, held through it. */
} tb_lfo_wave;

/** @brief Where a low-frequency oscillator is. Zero is the beginning, of seed 0. */
typedef struct tb_lfo
{
    double phase;    /**< In turns, from 0 up to 1. */
    uint32_t random; /**< Of the values of #TB_LFO_RANDOM. */
} tb_lfo;

/** @brief Put a low-frequency oscillator at a phase, as a note or a bar that begins does.
 * @param lfo Required. @param phase Turns. @param seed Of its random values. */
TB_API void tb_lfo_start(tb_lfo *lfo, float phase, uint32_t seed);

/** @brief Write a slow movement: corners and steps are left sharp.
 * @param lfo Required; moved on. @param wave Its shape.
 * @param frequency Hertz, from 0 to half the rate: tb_dsp_beat_frequency() follows a tempo.
 * @param rate Frames a second. @param[out] samples Written. @param count Frames. */
TB_API void tb_lfo_render(tb_lfo *lfo, tb_lfo_wave wave, float frequency, float rate,
                          float *samples, size_t count);
/** @} */

/** @name Filters
 * @{ */

/** @brief What a filter lets through. Each has a slope of 12 dB an octave; two in a row have 24. */
typedef enum tb_filter_kind
{
    TB_FILTER_LOW_PASS,  /**< What is below its frequency. */
    TB_FILTER_HIGH_PASS, /**< What is above it. */
    TB_FILTER_BAND_PASS, /**< What is near it, at a gain of 1 there. */
    TB_FILTER_NOTCH,     /**< All but what is near it. */
    TB_FILTER_ALL_PASS,  /**< All, with its phase turned: a phaser's stage. */
    TB_FILTER_PEAK,      /**< All, with what is near it louder or softer by `gain`. */
    TB_FILTER_LOW_SHELF, /**< All, with what is below it louder or softer. */
    TB_FILTER_HIGH_SHELF /**< All, with what is above it louder or softer. */
} tb_filter_kind;

/** @brief What a filter does. */
typedef struct tb_filter_desc
{
    tb_filter_kind kind; /**< What it lets through. */
    float frequency;     /**< Hertz, from 1 to 0.49 of the sample rate. */
    /** How sharp it is at its frequency, its Q: 0.1 to 50, and 0 is 0.7071, which has no peak. A
     * low or a high pass is louder there by this factor. */
    float resonance;
    float gain; /**< Decibels, -60 to 60, of a peak or a shelf. */
} tb_filter_desc;

/** @brief What a filter remembers. Zero is silence. */
typedef struct tb_filter
{
    double band; /**< Of its first integrator. */
    double low;  /**< Of its second. */
} tb_filter;

/** @brief Filter a signal. It stays stable at every setting, and however fast its frequency moves.
 * @param filter Required; moved on. @param desc Required. @param rate Frames a second.
 * @param scale Factors of the frequency, one a frame, or NULL: an envelope or a wah.
 * @param from Read. @param[out] samples Written; may be `from`. @param count Frames. */
TB_API void tb_filter_render(tb_filter *filter, const tb_filter_desc *desc, float rate,
                             const float *scale, const float *from, float *samples, size_t count);
/** @} */

/** @name Delay lines
 * @{ */

/** @brief The last samples of a signal, in memory its caller gives. */
typedef struct tb_delay_line
{
    float *samples;  /**< The caller's, for as long as the line is used. */
    size_t capacity; /**< Samples it holds. */
    size_t next;     /**< Where the next is written. */
} tb_delay_line;

/** @brief Make a line of silence. @param line Required.
 * @param samples Required; written by the line, and the caller's to release after it.
 * @param capacity Samples there, at least 4: the longest delay and 3 more. */
TB_API void tb_delay_line_init(tb_delay_line *line, float *samples, size_t capacity);

/** @brief Add a sample. @param line Required. @param sample Written; silence if it is not finite.
 */
TB_API void tb_delay_line_write(tb_delay_line *line, float sample);

/** @brief A sample of some whole frames ago. @param line Required.
 * @param delay 1 for the last one written, up to the capacity.
 * @return The sample. */
TB_API float tb_delay_line_read(const tb_delay_line *line, size_t delay);

/** @brief A sample from between frames, by the cubic through the four about it: what a delay that
 * moves reads by. @param line Required. @param delay From 2 to the capacity less 2.
 * @return The sample. */
TB_API float tb_delay_line_read_between(const tb_delay_line *line, double delay);
/** @} */

#endif
