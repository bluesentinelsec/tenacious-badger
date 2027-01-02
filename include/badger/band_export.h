/** @file band_export.h
 * @brief A piece rendered to WAV files, with no audio device and as fast as the processor can.
 *
 * @code
 * tb_band_export_report report = TB_ZERO;
 * if (tb_band_export(band, piece, "song.wav", NULL, &report) != TB_BAND_EXPORT_OK)
 * {
 *     tb_log_error(log, "%s", report.message);
 * }
 * @endcode
 *
 * What is written is what a device would be given: the same band renders it, block by block, with
 * its instruments, its graph and its effects. Nothing here knows how to make a sound.
 *
 * - **Two layers.** tb_band_export() is the productivity layer: it makes files. Its primitive is
 *   tb_band_export_to(), which writes to streams, and that one's are tb_band_process() and
 *   #tb_wav_writer, for a program that renders something else.
 * - **The tail is kept.** After the last note the band goes on until it has died away: until it is
 *   silent, or has been below -100 dB for two seconds.
 * - **Stems.** Each output of the band's graph can be a file of its own. tb_band_add_stems() gives
 *   a graph an output for each part.
 * - **Whole or not at all.** Files are made beside where they go, and put there once all of them
 *   are finished. Where it fails or is cancelled, what was there before is there still.
 * - **The same each time.** A band that has just been made renders the same samples of the same
 *   piece, on one build and one kind of processor.
 *
 * @par Threading
 * Stage-owned: an export is both sides of its band, and nothing else may render or control that
 * meanwhile. It may be on any thread, as a job is. A #tb_cancel may be requested from any thread.
 */
#ifndef TB_BAND_EXPORT_H
#define TB_BAND_EXPORT_H

#include "badger/band.h"
#include "badger/cancel.h"
#include "badger/sound.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What happened, or why not. */
typedef enum tb_band_export_result
{
    TB_BAND_EXPORT_OK,            /**< Every file is whole and in its place. */
    TB_BAND_EXPORT_INVALID,       /**< A format or a channel count that no WAV file has here. */
    TB_BAND_EXPORT_BUSY,          /**< As #TB_BAND_BUSY: another piece was given and not begun. */
    TB_BAND_EXPORT_TOO_LARGE,     /**< Past what a band plays, or the 4 GiB of a WAV file. */
    TB_BAND_EXPORT_CANCELLED,     /**< It was asked to stop, and did. */
    TB_BAND_EXPORT_OUTPUT_FAILED, /**< A file could not be made, written or put in its place. */
    TB_BAND_EXPORT_NO_MEMORY      /**< There is no memory for the name of a file. */
} tb_band_export_result;

/** @brief The name of a result. @param result One. @return As `"ok"`; static, never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_band_export_result_name(tb_band_export_result result);

/** @brief Seconds that a tail may go on for unless it is said otherwise. */
#define TB_BAND_EXPORT_TAIL 30.0
/** @brief Of #tb_band_export_options::most_tail: none at all. */
#define TB_BAND_EXPORT_NO_TAIL (-1.0)
/** @brief Bytes of the message of #tb_band_export_report. */
#define TB_BAND_EXPORT_MESSAGE_SIZE 256

/** @brief Be told how far an export is. @param user As it was given. @param done From 0 to 1 over
 * the piece; 1 through its tail. */
typedef void tb_band_export_progress(void *user, double done);

/** @brief How a piece is exported. Start from #TB_BAND_EXPORT_OPTIONS_INIT. */
typedef struct tb_band_export_options
{
    /** What a sample is: S16, S24 or F32 mostly. The rate is the band's own. */
    tb_sound_format format;
    uint32_t channels; /**< 2; or 1 for the middle of both sides; more have silence past two. */
    /** The most seconds after the piece, which ends before them once all has died away; 0 for
     * #TB_BAND_EXPORT_TAIL. With #TB_BAND_EXPORT_NO_TAIL it is exactly as long as the piece, as a
     * loop has to be, and what still sounds is cut. */
    double most_tail;
    bool
        with_stems; /**< A file for every output of the band's graph, and not the master's alone. */
    /** 8 and 16 bits are rounded as they come, and not with the noise of half a step that keeps
     * what is very quiet from turning to buzz. */
    bool no_dither;
    const tb_cancel *cancel; /**< What may stop it; borrowed; or NULL. It looks each block. */
    tb_band_export_progress *on_progress; /**< Told after each block, on the exporting thread. */
    void *user;                           /**< Given to `on_progress`. */
} tb_band_export_options;

/** @brief The options of an export unless it is told otherwise: 24 bits in stereo, with its tail.
 */
#define TB_BAND_EXPORT_OPTIONS_INIT {TB_SOUND_FORMAT_S24, 2, 0.0, false, false, NULL, NULL, NULL}

/** @brief What an export made, or why it did not. */
typedef struct tb_band_export_report
{
    tb_band_export_result result; /**< As the function returned. */
    uint64_t frames;              /**< Of each file. */
    double seconds;               /**< The same, in time. */
    double tail;                  /**< Seconds of it that are after the piece. */
    float peak;       /**< The loudest sample of the master: over 1 is past full scale. */
    uint64_t clipped; /**< Samples of the master past full scale, which whole numbers
                         cannot hold: turn it down, or give the graph a limiter. */
    size_t files;     /**< How many were written. */
    char message[TB_BAND_EXPORT_MESSAGE_SIZE]; /**< What failed, for a log; "" on OK. */
} tb_band_export_report;

/**
 * @brief Export a piece to a WAV file, and its stems to files beside it.
 *
 * The master goes to `path`. Of `song.wav`, the stems are `song-1-bass.wav` and on, each with the
 * number and the name of its part; and `song-room.wav` of an output called `room`.
 * @param band Required. It is played from the beginning of the piece, at the speed it is written
 * in, as tb_band_play() does; best of a band that has just been made, so that nothing of before is
 * heard. Where it fails or is cancelled the piece is left paused.
 * @param piece Required.
 * @param path Where, as UTF-8; required. Its directory is there already. A file there is replaced.
 * @param options NULL for #TB_BAND_EXPORT_OPTIONS_INIT.
 * @param[out] report Optional; what was made, or why not.
 * @return OK; INVALID; BUSY; TOO_LARGE, for the piece before anything is rendered; CANCELLED;
 * OUTPUT_FAILED; or NO_MEMORY.
 */
TB_API tb_band_export_result tb_band_export(tb_band *band, const tb_sequence *piece,
                                            const char *path, const tb_band_export_options *options,
                                            tb_band_export_report *report);

/**
 * @brief Export a piece to streams: the primitive that tb_band_export() is made of.
 * @param band As tb_band_export(). @param piece Required.
 * @param streams Each a WAV file's: the master's first, and then that of each output in the order
 * of the graph. Able to seek; borrowed for the call; one may be NULL, for an output that is not
 * wanted. `with_stems` is not looked at.
 * @param stream_count How many; 1 for the master alone.
 * @param options NULL for #TB_BAND_EXPORT_OPTIONS_INIT. @param[out] report Optional.
 * @return As tb_band_export(), but for NO_MEMORY. Unless it is OK, what is in the streams is no
 * whole file.
 */
TB_API tb_band_export_result tb_band_export_to(tb_band *band, const tb_sequence *piece,
                                               tb_stream *const *streams, size_t stream_count,
                                               const tb_band_export_options *options,
                                               tb_band_export_report *report);

/**
 * @brief Give a graph an output for each part that it has a channel of, `stem_0` and on, and one
 * for its room, as tb_band_make_graph() names them. A part is heard there after its own effects and
 * its fader, and before the whole's.
 * @param band Required. @param graph Required; changed, and then given to tb_band_set_graph().
 * @return OK; INVALID where the graph has an output of such a name; or TOO_LARGE.
 */
TB_API tb_band_result tb_band_add_stems(const tb_band *band, tb_sound_graph *graph);

#endif
