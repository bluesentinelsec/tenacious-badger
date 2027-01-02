/** @file resampler.h
 * @brief Read a signal between its samples, at any speed, and work on one at a multiple of its
 * rate.
 *
 * **These are primitives.** A **resampler** is a table of weights that any number of voices share:
 * it finds what a signal is at a place between its samples, as a sampler plays a note higher than
 * it was recorded, and as a file at one rate is made one at another. tb_sound_resample() does it to
 * a whole sound in one call. An **oversampler** takes a signal to 2, 4 or 8 times its rate and
 * back, for a distortion or an oscillator whose new tones would otherwise fold back.
 *
 * @code
 * tb_resampler *resampler = tb_resampler_create(TB_RESAMPLER_GOOD, NULL);
 * double position = 0.0;  // a fifth up, from a recording
 * tb_resampler_render(resampler, recording, length, &position, 1.4983, samples, 256);
 * @endcode
 *
 * @par Threading
 * A resampler never changes after it is made: any number of threads read with it. An oversampler
 * and the arrays are externally synchronized. All but tb_resampler_create() and
 * tb_resampler_destroy() may be called in an audio callback.
 */
#ifndef TB_RESAMPLER_H
#define TB_RESAMPLER_H

#include "badger/allocator.h"
#include "badger/api.h"

#include <stddef.h>

/** @brief How closely a resampler follows a signal, and how much it costs. */
typedef enum tb_resampler_quality
{
    TB_RESAMPLER_FAST, /**< 16 samples about each place: for many voices at once. */
    TB_RESAMPLER_GOOD, /**< 32: for music and instruments. */
    TB_RESAMPLER_BEST  /**< 64: for files. Passes 0.82 of half the rate, and folds back 85 dB less.
                        */
} tb_resampler_quality;

/** @brief A table of weights. Release with tb_resampler_destroy(). */
typedef struct tb_resampler tb_resampler;

/** @brief Make a resampler. One for a whole program is enough.
 * @param quality How close. @param allocator Where its memory comes from, copied; NULL is the
 * engine's heap. @return The caller's, never NULL; release it with tb_resampler_destroy().
 * @par Errors Running out of memory ends the process. */
TB_API tb_resampler *tb_resampler_create(tb_resampler_quality quality,
                                         const tb_allocator *allocator);

/** @brief Release a resampler. @param resampler One that nothing reads with, or NULL. */
TB_API void tb_resampler_destroy(tb_resampler *resampler);

/** @brief How many samples on each side of a place it reads. @param resampler Required.
 * @param step The speed it is read at, as tb_resampler_at() takes it.
 * @return Samples: more as the speed passes 1, since what would fold back is taken out. */
TB_API size_t tb_resampler_reach(const tb_resampler *resampler, double step);

/** @brief What a signal is at a place. @param resampler Required.
 * @param samples The signal; what is before it and after it is silence. @param count Its samples.
 * @param position The place, in samples from the first. @param step How many samples of it are read
 * for each written, 0 to 64: above 1, what the slower rate cannot hold is filtered out.
 * @return The value there. */
TB_API float tb_resampler_at(const tb_resampler *resampler, const float *samples, size_t count,
                             double position, double step);

/** @brief Read a signal at a speed. @param resampler Required. @param from The signal.
 * @param length Its samples. @param position Required; where to begin, and then where it came to.
 * @param step Samples of it for each written, 0 to 64. @param[out] samples Written.
 * @param count How many. */
TB_API void tb_resampler_render(const tb_resampler *resampler, const float *from, size_t length,
                                double *position, double step, float *samples, size_t count);

/** @brief The most an oversampler multiplies a rate by. */
#define TB_OVERSAMPLER_MOST 8u

/** @brief Takes a signal to a multiple of its rate and back. Made by tb_oversampler_init(); its
 * members are its own. */
typedef struct tb_oversampler
{
    unsigned stages;     /**< Times the rate is doubled. */
    size_t next_up[3];   /**< Where each stage writes next. */
    size_t next_down[3]; /**< The same on the way back. */
    float weights[32];   /**< Of its filter. */
    float up[3][64];     /**< What each stage was last given, twice over. */
    float even[3][64];   /**< The same on the way back. */
    float odd[3][32];    /**< The samples between those. */
    float held[3];       /**< What makes its delay a whole number of samples. */
} tb_oversampler;

/** @brief Make an oversampler that holds silence. @param oversampler Required.
 * @param factor 1, 2, 4 or 8: the greatest of them that is not above it. 1 changes nothing. */
TB_API void tb_oversampler_init(tb_oversampler *oversampler, unsigned factor);

/** @brief What it multiplies the rate by. @param oversampler Required. @return 1, 2, 4 or 8. */
TB_API unsigned tb_oversampler_factor(const tb_oversampler *oversampler);

/** @brief How late a signal is after going up and down again. @param oversampler Required.
 * @return Frames at the signal's own rate. */
TB_API size_t tb_oversampler_latency(const tb_oversampler *oversampler);

/** @brief Take a signal up. @param oversampler Required; moved on. @param from Read.
 * @param[out] samples Written: `count` times the factor. @param count Frames of `from`. */
TB_API void tb_oversampler_up(tb_oversampler *oversampler, const float *from, float *samples,
                              size_t count);

/** @brief Bring a signal down, without what its rate cannot hold.
 * @param oversampler Required; moved on. @param from Read: `count` times the factor.
 * @param[out] samples Written; may be `from`. @param count Frames written. */
TB_API void tb_oversampler_down(tb_oversampler *oversampler, const float *from, float *samples,
                                size_t count);

#endif
