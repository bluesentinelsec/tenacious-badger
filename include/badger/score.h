/** @file score.h
 * @brief A score played by instruments: what a musician makes of what is written.
 *
 * @code
 * tb_sequence *piece = NULL;
 * if (tb_score_perform(score, NULL, NULL, &piece, NULL) == TB_MUSICXML_OK)
 * {
 *     tb_score_add_parts(band, score, NULL, NULL);   // an instrument of the catalog for each part
 *     tb_band_play(band, piece);
 *     tb_sequence_destroy(piece);
 * }
 * @endcode
 *
 * badger/musicxml.h says what a score holds, and badger/sequence.h holds what instruments play.
 * Neither knows the other: this is what goes from the one to the other. A program that has its own
 * instruments takes the piece alone, and one that has its own way to play a score makes its piece
 * from tb_musicxml_play().
 *
 * The piece is the score **as it is performed**: repeats are played out, ties are one note, swing
 * is in the times, and every pitch is the one that sounds. Track 0 is the score's part 0, and so
 * on. Where a note of it is in the score is found with tb_musicxml_passage_at().
 *
 * @par Threading
 * Every function here is thread-safe where its arguments are its caller's own: a score is only
 * read.
 */
#ifndef TB_SCORE_H
#define TB_SCORE_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/band.h"
#include "badger/band_export.h"
#include "badger/musicxml.h"
#include "badger/sequence.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief How a score is performed. All zero is as a musician reads it. */
typedef struct tb_score_options
{
    tb_musicxml_playing
        playing; /**< The tempo where the score gives none, and straight or swung. */
    /** Every note is as loud as another: no dynamics, hairpins or accents. */
    bool no_dynamics;
    /** Every note is struck and held as long as it is written: no staccato, slurs, slides, bends,
     * mutes or harmonics. */
    bool no_articulations;
    /** What is written small is not played out: no trills, mordents, turns, tremolos and spread
     * chords. Grace notes are played. */
    bool no_ornaments;
    bool no_fermatas; /**< A note under a fermata lasts no longer than another. */
    bool no_pedal;    /**< The pedal that is written is not used. */
} tb_score_options;

/**
 * @brief Make a piece of a score.
 *
 * - **How loud**: dynamics from `pppp` to `ffff`, hairpins between them, sudden ones such as `sfz`
 *   and `fp`, accents, and what a file says of a single note. Without any, a note is mezzo forte.
 * - **How long and how**: staccato and its like shorten a note. Slurred notes, hammer-ons and
 *   pull-offs are joined (#TB_ARTICULATION_LEGATO) where one is played at a time and the part's
 *   instrument is not one that is struck; slides, harmonics, stopped notes and ghost notes are
 *   articulations; and bends, scoops, falls and doits bend.
 * - **What is not written out**: trills, mordents, turns and tremolos, in 32nds or as their strokes
 *   say; spread chords; and grace notes, just before the beat.
 * - **The whole**: tempos, time signatures, the pedal, and fermatas, which double their note.
 *
 * @param score Required.
 * @param options NULL for all of it.
 * @param allocator Where the piece's memory comes from, copied; NULL is the engine's heap.
 * @param[out] sequence Required. The caller's on success, for tb_sequence_destroy(); NULL
 * otherwise.
 * @param[out] error Optional; what is wrong; result OK and reason "" when nothing is.
 * @return As tb_musicxml_play(); and TOO_LARGE too for what a sequence has no room for.
 * @par Errors Running out of memory for the piece ends the process.
 */
TB_API tb_musicxml_result tb_score_perform(const tb_musicxml_score *score,
                                           const tb_score_options *options,
                                           const tb_allocator *allocator, tb_sequence **sequence,
                                           tb_musicxml_error *error);

/** @brief Whether a part is a drum kit: one instrument whose notes are its drums, whatever the
 * score lists. @param score Required. @param part Below tb_musicxml_part_count().
 * @return Whether. */
TB_API bool tb_score_is_kit(const tb_musicxml_score *score, size_t part);

/**
 * @brief The instrument of the catalog (badger/instrument_catalog.h) that is nearest to what a
 * score asks for, by the sound it names, or else by its MIDI program, or else by its name.
 * @param score Required.
 * @param part Below tb_musicxml_part_count().
 * @param instrument Which of tb_musicxml_instruments(), as a change of instrument in the part's
 * track numbers it. One that the part does not list is known by the part's name alone.
 * @return Its name, for tb_instrument_catalog_load(): static, never NULL; `piano` when nothing is
 * known.
 */
TB_API const char *tb_score_instrument(const tb_musicxml_score *score, size_t part,
                                       size_t instrument);

/**
 * @brief Choose what plays an instrument of a score, for tb_score_add_parts().
 * @param user As it was given. @param score The score. @param part Which part.
 * @param instrument Which of its instruments. @param usual What tb_score_instrument() says.
 * @return A name of the catalog, which outlives the call, such as `usual`. Never NULL.
 */
typedef const char *tb_score_choose(void *user, const tb_musicxml_score *score, size_t part,
                                    size_t instrument, const char *usual);

/**
 * @brief Give a band a part for each part of a score, with its name, its instruments, and the
 * volume and the side that the score has for it. This is the productivity layer; the primitive is
 * tb_band_add(), once for each part in its order.
 * @param band Required, with no parts yet.
 * @param score Required.
 * @param choose What plays each, or NULL for tb_score_instrument().
 * @param user Given to `choose`.
 * @return OK; INVALID where the band has parts; NOT_FOUND for a name that is not in the catalog;
 * or TOO_LARGE. The band is to be destroyed on failure.
 */
TB_API tb_band_result tb_score_add_parts(tb_band *band, const tb_musicxml_score *score,
                                         tb_score_choose *choose, void *user);

/** @brief How a score is exported. Zero-initialize it. */
typedef struct tb_score_export_options
{
    uint32_t rate;                      /**< Frames a second; 0 for 48000. */
    const tb_score_options *performing; /**< As tb_score_perform(); or NULL. */
    tb_score_choose *choose;            /**< As tb_score_add_parts(); or NULL. */
    void *user;                         /**< Given to `choose`. */
    const tb_band_export_options *file; /**< As tb_band_export(); or NULL. */
} tb_score_export_options;

/**
 * @brief Render a score to a WAV file: performed, played by the instruments that are nearest to its
 * parts, mixed in a room, and written, with no audio device. Of the productivity layer: it is
 * tb_score_perform(), tb_score_add_parts(), tb_band_make_graph() and tb_band_export(), which a
 * program calls itself to change what is between them.
 * @param score Required.
 * @param path Where, as tb_band_export().
 * @param options NULL for all of their usual.
 * @param[out] report Optional; what was made, or why not.
 * @return As tb_band_export(): OK, CANCELLED, OUTPUT_FAILED or NO_MEMORY; TOO_LARGE for a score of
 * more than a band plays; and INVALID for one that cannot be performed, for a rate, and for a name
 * that `choose` gives and the catalog has not.
 */
TB_API tb_band_export_result tb_score_export(const tb_musicxml_score *score, const char *path,
                                             const tb_score_export_options *options,
                                             tb_band_export_report *report);

#endif
